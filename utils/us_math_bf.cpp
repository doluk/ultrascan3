//! \file us_math_bf.cpp
// Created by Lukas on 18.08.2022.
//
#include <cmath>
#include <utility>

#include "us_bessel.h"
#include "us_constants.h"
#include "us_math2.h"
#include "us_math_bf.h"
#include "us_settings.h"
#include <QMutex>
#include <QMutexLocker>
#include <algorithm>
#include <array>
#include <atomic>
#include <vector>

namespace {
// A new cache id for each gradient object and each set of eigenvalues; ids are
//  never reused, so a thread's cache cannot be taken for another gradient
quint64 next_cache_id() {
   static std::atomic<quint64> last_id{ 0 };
   return ++last_id;
}

quint64 bits( const double value ) {
   quint64 b;
   memcpy( &b, &value, sizeof( b ) );
   return b;
}

// A solute's density or viscosity increment at concentration c, from its
//  coefficients of sqrt(c), c, c^2, c^3 and c^4 (indices 1 to 5)
double solute_increment( const double* coeff, const double c, const double sqrt_c )
{
   return coeff[1] * sqrt_c + c * ( coeff[2] + c * ( coeff[3] + c * ( coeff[4] + c * coeff[5] ) ) );
}

// Add one gradient component at concentration c to a point of the gradient
void add_component( const US_CosedComponent& comp, const double c, double& dens, double& visc, double& conc )
{
   const double sqrt_c = sqrt( fabs( c ) );
   dens += solute_increment( comp.dens_coeff, c, sqrt_c );
   visc += solute_increment( comp.visc_coeff, c, sqrt_c );
   conc += c;
}

// True when the coefficients make the density or viscosity depend on the
//  concentration (indices 1 to 5; index 0 is the base buffer's value)
bool has_increment( const US_CosedComponent& comp )
{
   for ( int ii = 1; ii < 6; ii++ )
   {
      if ( comp.dens_coeff[ii] != 0.0 || comp.visc_coeff[ii] != 0.0 )
      {
         return true;
      }
   }
   return false;
}

// True when a component differs between the layers: it needs the expansion
bool has_step( const QList<US_CosedComponent>& comps )
{
   return std::any_of( comps.constBegin(), comps.constEnd(), []( const US_CosedComponent& comp ) { return comp.conc != 0.0; } );
}

// Size bounds of one thread's cache for one gradient
const int max_rows = 4096; // ~14 kB each with 1750 eigenvalues
const int n_slots  = 2;    // gradients cached per thread
} // namespace

bool US_Math_BF::CosedPartition::needs_codiff() const
{
   return !upper_comps.isEmpty() || !lower_comps.isEmpty();
}

bool US_Math_BF::CosedPartition::needs_eigenvalues() const
{
   return has_step( upper_comps ) || has_step( lower_comps );
}

// A component in both layers is, by name, an excess of the difference in the
//  layer that has more, on an offset of the concentration both have.  The
//  result does not depend on the order of the list.
void US_Math_BF::split_cosed_layers( const QList<US_CosedComponent>&   comps,
                                     QMap<QString, US_CosedComponent>& upper_cosed,
                                     QMap<QString, US_CosedComponent>& lower_cosed,
                                     QMap<QString, US_CosedComponent>& equal_cosed )
{
   upper_cosed.clear();
   lower_cosed.clear();
   equal_cosed.clear();

   QMap<QString, US_CosedComponent> upper_in;
   QMap<QString, US_CosedComponent> lower_in;
   for ( const US_CosedComponent& cc : comps )
   {
      ( cc.overlaying ? upper_in : lower_in )[cc.name] = cc;
   }

   for ( auto it = upper_in.constBegin(); it != upper_in.constEnd(); ++it )
   {
      if ( !lower_in.contains( it.key() ) )
      {
         US_CosedComponent cc    = it.value();
         cc.overlaying           = true;
         cc.concentration_offset = 0.0;
         upper_cosed[it.key()]   = cc;
      }
   }

   for ( auto it = lower_in.constBegin(); it != lower_in.constEnd(); ++it )
   {
      US_CosedComponent lo = it.value();
      if ( !upper_in.contains( it.key() ) )
      {
         lo.overlaying           = false;
         lo.concentration_offset = 0.0;
         lower_cosed[it.key()]   = lo;
         continue;
      }

      US_CosedComponent up = upper_in.value( it.key() );
      if ( std::fabs( up.conc - lo.conc ) < GSL_ROOT5_DBL_EPSILON )
      {
         US_CosedComponent eq    = ( has_increment( up ) && !has_increment( lo ) ) ? up : lo;
         eq.overlaying           = false;
         eq.concentration_offset = 0.0;
         equal_cosed[it.key()]   = eq;
      }
      else if ( up.conc > lo.conc )
      {
         up.overlaying           = true;
         up.concentration_offset = lo.conc;
         up.conc                 = up.conc - lo.conc;
         upper_cosed[it.key()]   = up;
      }
      else
      {
         lo.overlaying           = false;
         lo.concentration_offset = up.conc;
         lo.conc                 = lo.conc - up.conc;
         lower_cosed[it.key()]   = lo;
      }
   }
}

US_Math_BF::CosedPartition US_Math_BF::partition_cosed_components( const QList<US_CosedComponent>& comps )
{
   QMap<QString, US_CosedComponent> upper_cosed;
   QMap<QString, US_CosedComponent> lower_cosed;
   QMap<QString, US_CosedComponent> equal_cosed;
   split_cosed_layers( comps, upper_cosed, lower_cosed, equal_cosed );

   CosedPartition part;
   for ( const US_CosedComponent& cc : std::as_const( upper_cosed ) )
   {
      if ( cc.s_coeff != 0.0 )
      {
         part.sed_comps << cc;
      }
      else
      {
         part.upper_comps << cc;
      }
   }
   for ( const US_CosedComponent& cc : std::as_const( lower_cosed ) )
   {
      if ( cc.s_coeff != 0.0 )
      {
         part.sed_comps << cc;
      }
      else if ( cc.d_coeff == 0.0 && cc.concentration_offset == 0.0 )
      {
         part.base_comps << cc;
      }
      else
      {
         part.lower_comps << cc;
      }
   }
   for ( const US_CosedComponent& cc : std::as_const( equal_cosed ) )
   {
      if ( cc.s_coeff != 0.0 )
      {
         continue;
      }
      part.equal_comps << cc;
      if ( has_increment( cc ) )
      {
         // The same everywhere: a gradient entry without a step, on an offset
         US_CosedComponent uniform    = cc;
         uniform.overlaying           = true;
         uniform.concentration_offset = cc.conc;
         uniform.conc                 = 0.0;
         uniform.d_coeff              = 0.0;
         part.upper_comps << uniform;
      }
   }

   // Every component carries the base buffer's density and viscosity as
   //  coefficient 0: the base is their mean.  The increments of the other
   //  coefficients belong to the gradient
   const QList<US_CosedComponent>& base =
      !part.base_comps.isEmpty() ? part.base_comps : ( !part.equal_comps.isEmpty() ? part.equal_comps : comps );
   if ( !base.isEmpty() )
   {
      for ( const US_CosedComponent& cc : base )
      {
         part.base_density += cc.dens_coeff[0];
         part.base_viscosity += cc.visc_coeff[0];
      }
      part.base_density /= base.size();
      part.base_viscosity /= base.size();
   }
   return part;
}

//! One thread's caches for one gradient
struct US_Math_BF::Band_Forming_Gradient::ThreadCache {
   quint64 owner     = 0;   //!< cache_id of the gradient these belong to
   quint64 last_used = 0;   //!< for replacing the least recently used slot
   //! Eigenfunction values R(beta_i, x) for all eigenvalues, one row per exact radius
   QHash<quint64, QVector<double>> rows;
   //! Time weights per gradient component and eigenvalue, for (decay_t, decay_cut)
   QVector<double> decay_w;
   quint64 decay_t     = 0;
   quint64                         decay_cut   = 0;
   bool                            decay_valid = false;

   void reset( const quint64 id ) {
      owner = id;
      rows.clear();
      decay_w.clear();
      decay_valid = false;
   }
};

US_Math_BF::Band_Forming_Gradient::ThreadCache& US_Math_BF::Band_Forming_Gradient::thread_cache() const {
   // Per thread: no locking, and no thread ever writes another one's cache
   static thread_local ThreadCache caches[ n_slots ];
   static thread_local quint64 use_count = 0;
   use_count++;
   int oldest = 0;
   for ( int ii = 0; ii < n_slots; ii++ ) {
      if ( caches[ ii ].owner == cache_id ) {
         caches[ ii ].last_used = use_count;
         return caches[ ii ];
      }
      if ( caches[ ii ].last_used < caches[ oldest ].last_used ) {
         oldest = ii;
      }
   }
   caches[ oldest ].reset( cache_id );
   caches[ oldest ].last_used = use_count;
   return caches[ oldest ];
}

double US_Math_BF::Band_Forming_Gradient::diffusion_scale( const double T ) {
   // D(T) / D(20 C) by Stokes-Einstein with the water model of
   //  US_Math2::data_correction():  (T / 293.15) * eta_w(20) / eta_w(T).
   //  eta_w(20) from the same model, so that D(20 C) is D20 exactly (the
   //  model gives 1.00157 cP, VISC_20W is 1.0016 cP)
   static const double visc_w20 = []() {
      double dens_w, visc_w;
      US_Math2::water_properties( 20.0, dens_w, visc_w );
      return visc_w;
   }();
   static thread_local double last_T     = -1.0;
   static thread_local double last_scale = 1.0;
   const double tc = ( T > 260.0 ) ? T - K0 : T;   // degrees C
   if ( tc != last_T ) {
      double dens_w, visc_w;
      US_Math2::water_properties( tc, dens_w, visc_w );
      last_scale = ( tc + K0 ) / K20 * visc_w20 / visc_w;
      last_T     = tc;
   }
   return last_scale;
}

double US_Math_BF::Band_Forming_Gradient::diffusion_time( const double t, const double T ) const {
   // The recorded temperature history, where calculate_gradient() made one
   const int nh = dtime_t.size();
   if ( nh > 0 && t <= dtime_t[ nh - 1 ] ) {
      if ( t <= dtime_t[ 0 ] ) {
         return dtime_S[ 0 ] * t / dtime_t[ 0 ];
      }
      // First recorded time >= t: dtime_t[0] < t <= dtime_t[nh-1] puts it in
      //  [1, nh-1] (upper_bound would give nh for t == the last time)
      const int jj = static_cast<int>( std::lower_bound( dtime_t.constBegin(), dtime_t.constEnd(), t )
                                       - dtime_t.constBegin() );
      const double ff = ( t - dtime_t[ jj - 1 ] ) / ( dtime_t[ jj ] - dtime_t[ jj - 1 ] );
      return dtime_S[ jj - 1 ] + ff * ( dtime_S[ jj ] - dtime_S[ jj - 1 ] );
   }
   // Otherwise (or beyond it) at the temperature given
   if ( nh > 0 ) {
      return dtime_S[ nh - 1 ] + diffusion_scale( T ) * ( t - dtime_t[ nh - 1 ] );
   }
   return diffusion_scale( T ) * t;
}

void US_Math_BF::Band_Forming_Gradient::ensure_eigenvalues()
{
   // One lock per gradient: lazy setups of different gradients do not wait for
   //  each other
   QMutexLocker locker( eigen_mutex.get() );
   if ( eigenvalues.isEmpty() )
   {
      get_eigenvalues();
   }
}

int US_Math_BF::Band_Forming_Gradient::modes_for( const double d_coeff, const double dtime ) const
{
   if ( eigenvalues.isEmpty() )
   {
      return 0;
   }
   if ( !( d_coeff * dtime > 0.0 ) || !std::isfinite( mode_cutoff ) || mode_cutoff <= 0.0 )
   {
      return static_cast<int>( eigenvalues.size() );
   }
   // The eigenvalues are sorted: keep those with d_coeff * dtime * beta^2 <= cutoff
   const double beta_max = std::sqrt( mode_cutoff / ( d_coeff * dtime ) );
   return static_cast<int>( std::upper_bound( eigenvalues.constBegin(), eigenvalues.constEnd(), beta_max ) -
                            eigenvalues.constBegin() );
}

int US_Math_BF::Band_Forming_Gradient::modes_at( const double dtime ) const
{
   if ( eigenvalues.isEmpty() )
   {
      return 0;
   }
   int       n_modes = 0;
   const int n_comp  = static_cast<int>( upper_comps.size() + lower_comps.size() );
   for ( int ci = 0; ci < n_comp; ci++ )
   {
      const US_CosedComponent& comp = gradient_comp( ci );
      if ( comp.conc != 0.0 )
      {
         n_modes = qMax( n_modes, modes_for( comp.d_coeff, dtime ) );
      }
   }
   return n_modes;
}

int US_Math_BF::Band_Forming_Gradient::active_modes( const double t, const double T ) const
{
   return modes_at( diffusion_time( t, T ) );
}

bool US_Math_BF::Band_Forming_Gradient::needs_gradient() const
{
   return !upper_comps.isEmpty() || !lower_comps.isEmpty();
}

bool US_Math_BF::Band_Forming_Gradient::needs_eigenvalues() const
{
   return has_step( upper_comps ) || has_step( lower_comps );
}

const US_CosedComponent& US_Math_BF::Band_Forming_Gradient::gradient_comp( const int ci ) const
{
   const int n_upper = static_cast<int>( upper_comps.size() );
   return ( ci < n_upper ) ? upper_comps[ci] : lower_comps[ci - n_upper];
}

double US_Math_BF::Band_Forming_Gradient::initial_conc( const US_CosedComponent& comp, const double x ) const
{
   // The component's excess is in the overlay or in the lower solution
   const bool in_overlay = !( x > meniscus + overlay_thickness );
   return ( comp.overlaying == in_overlay ) ? comp.conc + comp.concentration_offset : comp.concentration_offset;
}

US_Math_BF::Band_Forming_Gradient::Band_Forming_Gradient(const double m, const double b, const double band_loading,
                                                         QList<US_CosedComponent> &comps, const double pathlen,
                                                         const double angle) : meniscus(m), bottom(b),
                                                                               overlay_volume(band_loading),
                                                                               cp_pathlen(pathlen), cp_angle(angle),
                                                                               cosed_component(comps) {
   eigenvalues.clear();
   base_comps.clear();
   upper_comps.clear();
   lower_comps.clear();
   cache_id = next_cache_id();
   eigen_mutex       = std::make_shared<QMutex>();
   mode_cutoff       = 50.0;
   dbg_level = US_Settings::us_debug();
   base_density = 0.0;
   base_viscosity = 0.0;
   double base = sq(meniscus) + overlay_volume * 360.0 / (cp_angle * cp_pathlen * M_PI);
   overlay_thickness = sqrt(base) - meniscus;
   total_volume = M_PI * cp_pathlen * cp_angle / 360 * (sq(bottom) - sq(meniscus));
   lower_volume = M_PI * cp_pathlen * cp_angle / 360 * (sq(bottom) - sq(meniscus + overlay_thickness));
   Nx = 0;
   dt = 0.0;
   visc_bfg_data = US_DataIO::RawData();
   dens_bfg_data = US_DataIO::RawData();
   conc_bfg_data = US_DataIO::RawData();
   const US_Math_BF::CosedPartition part = US_Math_BF::partition_cosed_components( comps );
   base_comps                            = part.base_comps;
   upper_comps                           = part.upper_comps;
   lower_comps                           = part.lower_comps;
   base_density                          = part.base_density;
   base_viscosity                        = part.base_viscosity;
   DbgLv(1) << "Constructor BFG finished bc uc lc" << base_comps.count() << upper_comps.count() << lower_comps.count();
   DbgLv(1) << "Constructor BFG finished bd bv" << base_density << base_viscosity << cp_angle;

   is_empty = false;
}

US_Math_BF::Band_Forming_Gradient::Band_Forming_Gradient( const US_Math_BF::Band_Forming_Gradient &bfg ) {
   is_empty = bfg.is_empty;
   meniscus = bfg.meniscus;
   bottom = bfg.bottom;
   overlay_volume = bfg.overlay_volume;
   overlay_thickness = bfg.overlay_thickness;
   cp_pathlen = bfg.cp_pathlen;
   cp_angle = bfg.cp_angle;
   cosed_component = bfg.cosed_component;
   base_comps = bfg.base_comps;
   upper_comps = bfg.upper_comps;
   lower_comps = bfg.lower_comps;
   base_density = bfg.base_density;
   base_viscosity = bfg.base_viscosity;
   eigenvalues = bfg.eigenvalues;
   pre_calc_betas = bfg.pre_calc_betas;
   dens_bfg_data = bfg.dens_bfg_data;
   visc_bfg_data = bfg.visc_bfg_data;
   conc_bfg_data = bfg.conc_bfg_data;
   simparms = bfg.simparms;
   Nx = bfg.Nx;
   dt = bfg.dt;
   dbg_level = bfg.dbg_level;
   eig_J1b = bfg.eig_J1b;
   eig_Y1b = bfg.eig_Y1b;
   dtime_t = bfg.dtime_t;
   dtime_S = bfg.dtime_S;
   cache_id = next_cache_id();   // the caches are per thread and per id
   eigen_mutex       = std::make_shared<QMutex>();
   mode_cutoff       = bfg.mode_cutoff;
   total_volume = bfg.total_volume;
   lower_volume = bfg.lower_volume;
}

US_Math_BF::Band_Forming_Gradient& US_Math_BF::Band_Forming_Gradient::operator=( const US_Math_BF::Band_Forming_Gradient& bfg )
{
   if ( this == &bfg )
   {
      return *this;
   }
   is_empty          = bfg.is_empty;
   key               = bfg.key;
   meniscus          = bfg.meniscus;
   bottom            = bfg.bottom;
   overlay_volume    = bfg.overlay_volume;
   overlay_thickness = bfg.overlay_thickness;
   cp_pathlen        = bfg.cp_pathlen;
   cp_angle          = bfg.cp_angle;
   cosed_component   = bfg.cosed_component;
   base_comps        = bfg.base_comps;
   upper_comps       = bfg.upper_comps;
   lower_comps       = bfg.lower_comps;
   base_density      = bfg.base_density;
   base_viscosity    = bfg.base_viscosity;
   eigenvalues       = bfg.eigenvalues;
   pre_calc_betas    = bfg.pre_calc_betas;
   dens_bfg_data     = bfg.dens_bfg_data;
   visc_bfg_data     = bfg.visc_bfg_data;
   conc_bfg_data     = bfg.conc_bfg_data;
   simparms          = bfg.simparms;
   Nx                = bfg.Nx;
   dt                = bfg.dt;
   dbg_level         = bfg.dbg_level;
   eig_J1b           = bfg.eig_J1b;
   eig_Y1b           = bfg.eig_Y1b;
   dtime_t           = bfg.dtime_t;
   dtime_S           = bfg.dtime_S;
   mode_cutoff       = bfg.mode_cutoff;
   total_volume      = bfg.total_volume;
   lower_volume      = bfg.lower_volume;
   cache_id          = next_cache_id(); // the caches are per thread and per id
   if ( !eigen_mutex )
   {
      eigen_mutex = std::make_shared<QMutex>();
   }
   return *this;
}

US_Math_BF::Band_Forming_Gradient::Band_Forming_Gradient(const US_SimulationParameters& sim_params,
                                                         US_DataIO::EditedData *editedData, US_Buffer *buffer):
   meniscus(sim_params.meniscus), bottom(sim_params.bottom),
   overlay_volume(sim_params.band_volume),
   cp_pathlen(sim_params.cp_pathlen), cp_angle(sim_params.cp_angle),
   cosed_component(buffer->cosed_component) {
   eigenvalues.clear();
   base_comps.clear();
   upper_comps.clear();
   lower_comps.clear();
   cache_id = next_cache_id();
   eigen_mutex                            = std::make_shared<QMutex>();
   mode_cutoff                            = 50.0;
   dbg_level = US_Settings::us_debug();
   base_density = 0.0;
   base_viscosity = 0.0;
   double base = sq(meniscus) + overlay_volume * 360.0 / (cp_angle * cp_pathlen * M_PI);
   overlay_thickness = sqrt(base) - meniscus;
   total_volume = M_PI * cp_pathlen * cp_angle / 360 * (sq(bottom) - sq(meniscus));
   lower_volume = M_PI * cp_pathlen * cp_angle / 360 * (sq(bottom) - sq(meniscus + overlay_thickness));
   Nx = 0;
   dt = 0.0;
   const US_Math_BF::CosedPartition part  = US_Math_BF::partition_cosed_components( buffer->cosed_component );
   base_comps                             = part.base_comps;
   upper_comps                            = part.upper_comps;
   lower_comps                            = part.lower_comps;
   base_density                           = part.base_density;
   base_viscosity                         = part.base_viscosity;
   DbgLv(1) << "Constructor BFG finished bc uc lc" << base_comps.count() << upper_comps.count() << lower_comps.count();
   DbgLv(1) << "Constructor BFG finished bd bv" << base_density << base_viscosity << cp_angle;

   is_empty = false;
   simparms = sim_params;
   // try to load the gradient data from the disk
   key = editedData->runID
         + "." + editedData->cell + "." + editedData->channel + "."
         +  QString::number(simparms.band_volume) + "." + buffer->bufferID +
         "." + QString::number(simparms.meniscus) + "." + QString::number(simparms.bottom);
   QDir        resultDir( US_Settings::resultDir() );
   QString dens_file = resultDir.filePath( key + ".dens.auc" );
   US_DataIO::RawData dens;
   US_DataIO::readRawData(dens_file, dens );
   QString visc_file = resultDir.filePath( key + ".visc.auc" );
   US_DataIO::RawData visc;
   US_DataIO::readRawData(dens_file, visc );
   QString conc_file = resultDir.filePath( key + ".conc.auc" );
   US_DataIO::RawData conc;
   US_DataIO::readRawData(dens_file, conc );
   if (dens.pointCount() == 0 || visc.pointCount() == 0 || conc.pointCount() == 0){
      is_empty = true;
   }
   else{
      load_data(&dens, &visc, &conc);
   }
}

QString US_Math_BF::Band_Forming_Gradient::readGradientDataFromDB(const QString& load_key,
                                                                  QString& dir,
                                                                  IUS_DB2* db ) const
{
   const QString runID = load_key.split('.')[0];
   const QString p_cell = load_key.split('.')[1];
   const QString channel = load_key.split('.')[2];
   QString experimentID;
   const QString bandVolume = load_key.split('.')[3];
   const QString bufferID = load_key.split('.')[4];
   const QString p_meniscus = load_key.split('.')[5];
   const QString p_bottom = load_key.split('.')[6];

   if (db != nullptr){
      QStringList q;
      q << "get_experiment_info_by_runID" << runID;
      db->query(q);
      if (db->next()){
         experimentID = QString::number(db->value(1).toInt());
      }
   }
   QStringList gradient_types = {"dens", "visc", "conc"};
      foreach (QString type, gradient_types) {
         QString filename = dir + "/" + load_key + "." + type + ".auc";
         // Get the rawDataID's that correspond to this experiment
         qDebug() << " rRDD: build raw list";
         QStringList q("get_gradientDataID_from_expcellchannelbuffer");
         q << experimentID << p_cell << channel << bandVolume << bufferID << p_meniscus << p_bottom << "0" << type;
         db->query(q);

         QStringList rawDataIDs;
         QStringList filenames;

         while (db->next()) {
            rawDataIDs << db->value(0).toString();
            filenames << db->value(2).toString();
         }

         if (rawDataIDs.size() < 1)
         {
            return ("There were no auc files found in the database.");
         }

         // Set a working directory and create it if necessary
         dir = US_Settings::resultDir() + "/" + runID;

         const QDir work(US_Settings::resultDir());
         if (!work.exists(runID))
         {
            if (!work.mkdir(runID))
            {
               return ("Could not create directory: " + dir);
            }
         }

         // Read the auc files to disk
         qDebug() << " rRDD: read BlobFromDB (loop)";
         QString error = QString("");
         for (int i = 0; i < rawDataIDs.size(); i++) {
            QString f = dir + "/" + filenames[i];
            const int readStatus = db->readBlobFromDB(f, QString("download_gradientData"),
                                                rawDataIDs[i].toInt());

            if (readStatus == IUS_DB2::DBERROR) {
               error += "Error processing file: " + f + "\n" +
                        "Could not open file or no data \n";
            } else if (readStatus != IUS_DB2::OK) {
               error += "Error returned processing file: " + f + "\n" +
                        db->lastError() + "\n";
            }
         }

         // If we can't even read the files, we should just stop here
         if (error != QString(""))
         {
            return (error);
         }


         if (error != QString(""))
         {
            return (error);
         }

         return ("");
      }
   return ("");
}

void US_Math_BF::Band_Forming_Gradient::load_data( const US_DataIO::RawData *dens, const US_DataIO::RawData *visc,
                                                  const US_DataIO::RawData *conc) {
   dens_bfg_data = *dens;
   visc_bfg_data = *visc;
   conc_bfg_data = *conc;
   is_empty = false;
   Nx = dens_bfg_data.pointCount();
   cache_id      = next_cache_id();
}


bool US_Math_BF::Band_Forming_Gradient::get_eigenvalues()
{
   const double    beta_min  = 0.01;
   const double    beta_step = 0.01;
   const int       n_grid    = 500000; // beta = 0.01, 0.02, ..., 5000.00
   const int       max_iter  = 20;
   QVector<double> roots;

   // One evaluation per grid point; each sign change is refined by the secant
   //  method, again with one evaluation per step
   double          x_prev = 0.0;
   double          f_prev = 0.0;
   for ( int ii = 0; ii < n_grid; ii++ )
   {
      const double x = beta_min + ii * beta_step;
      const double f = US_Math_BF::transcendental_equation( x, meniscus, bottom );
      if ( std::fabs( f ) < GSL_DBL_EPSILON && x > 0.0 )
      {
         roots << x; // a root on the grid
      }
      if ( f_prev * f < 0.0 )
      {
         double x0 = x_prev;
         double f0 = f_prev;
         double x1 = x;
         double f1 = f;
         for ( int nn = 0; nn < max_iter; nn++ )
         {
            const double x2 = x1 - ( x1 - x0 ) * f1 / ( f1 - f0 );
            if ( !( x2 > 0.0 ) )
            {
               break;
            }
            const double f2 = US_Math_BF::transcendental_equation( x2, meniscus, bottom );
            if ( !std::isfinite( f2 ) )
            {
               break;
            }
            if ( std::fabs( f2 ) <= GSL_DBL_EPSILON )
            {
               roots << x2;
               break;
            }
            if ( f2 == f1 )
            {
               break;
            }
            x0 = x1;
            f0 = f1;
            x1 = x2;
            f1 = f2;
         }
      }
      x_prev = x;
      f_prev = f;
   }

   // Sorted, and one root where two are closer than the grid can tell apart
   std::sort( roots.begin(), roots.end() );
   eigenvalues.clear();
   for ( const double root : roots )
   {
      if ( eigenvalues.isEmpty() || root - eigenvalues.last() >= beta_step + beta_step / 10.0 )
      {
         eigenvalues << root;
      }
   }

   const int n_eig = static_cast<int>( eigenvalues.size() );
   pre_calc_betas.resize( n_eig );
   eig_J1b.resize( n_eig );
   eig_Y1b.resize( n_eig );
   const double rd = meniscus + overlay_thickness;
   for ( int i = 0; i < n_eig; i++ )
   {
      const double beta = eigenvalues[ i ];
      double       J1b, Y1b, J1m, Y1m, J1rd, Y1rd;
      US_Bessel::j1y1( beta * bottom, J1b, Y1b );
      US_Bessel::j1y1( beta * meniscus, J1m, Y1m );
      US_Bessel::j1y1( beta * rd, J1rd, Y1rd );
      eig_J1b[ i ] = J1b;
      eig_Y1b[ i ] = Y1b;
      // norm * integral of the eigenfunction over the overlay layer, Eqs. (9)-(10)
      const double norm_val = ( M_PI * M_PI / 2.0 ) * sq( beta ) * sq( J1m ) / ( sq( J1m ) - sq( J1b ) );
      const double integral = ( rd * J1rd - meniscus * J1m ) * Y1b + J1b * ( meniscus * Y1m - rd * Y1rd );
      pre_calc_betas[i]     = 1.0 / beta * integral * norm_val;
   }
   cache_id = next_cache_id();   // values cached for the old eigenvalues are stale
   return !eigenvalues.isEmpty();
}

double US_Math_BF::Band_Forming_Gradient::norm(const double &beta) {
   const double J1m = bessel_J1( beta * meniscus );
   const double J1b = bessel_J1( beta * bottom );
   return ( sq(M_PI) / 2 * sq(beta) * sq(J1m) / ( sq(J1m) - sq(J1b) ) );
}

double US_Math_BF::Band_Forming_Gradient::eigenfunction(const int &beta, const double &x) {
   return eigenfunction_row( x )[ beta ];
}

const double* US_Math_BF::Band_Forming_Gradient::eigenfunction_row( const double x ) const {
   // Rows are keyed by the exact radius: the gradient table asks for the same
   //  radii at every time, so each row is computed once there.  The pointer
   //  stays valid until this thread's next lookup in this cache.
   ThreadCache& tc = thread_cache();
   const quint64 x_key = bits( x );
   const auto it = tc.rows.constFind( x_key );
   if ( it != tc.rows.constEnd() )
   {
      return it.value().constData();
   }
   // Bound the memory for callers with ever-new radii
   if ( tc.rows.size() >= max_rows ) {
      tc.rows.clear();
   }
   const int n_eig = eigenvalues.size();
   QVector<double> row( n_eig );
   double* rv = row.data();
   for ( int i = 0; i < n_eig; i++ ) {
      double j0, y0;
      US_Bessel::j0y0( eigenvalues[i] * x, j0, y0 );
      rv[i] = j0 * eig_Y1b[i] - y0 * eig_J1b[i];
   }
   return tc.rows.insert( x_key, row ).value().constData();
}

double US_Math_BF::Band_Forming_Gradient::calc_eq_comp_conc( const US_CosedComponent &cosed_comp) const {
   double init_volume;
   if (cosed_comp.overlaying) {
      init_volume = overlay_volume;
   } else {
      // calculate the volume of the lower section
      init_volume = lower_volume;
   }
   return init_volume * cosed_comp.conc / total_volume + cosed_comp.concentration_offset;
}

double US_Math_BF::Band_Forming_Gradient::calc_comp_conc(const double &x, const double &t, const double &temp,
                                                         const US_CosedComponent &cosed_comp) {
   const int n_comp = static_cast<int>( upper_comps.size() + lower_comps.size() );
   for ( int ci = 0; ci < n_comp; ci++ )
   {
      if ( gradient_comp( ci ) == cosed_comp )
      {
         return comp_conc( ci, x, t, temp );
      }
   }
   // Not a gradient component: the same expansion, without the weight cache
   if ( cosed_comp.conc == 0.0 )
   {
      return cosed_comp.concentration_offset;
   }
   if ( t < 1 )
   {
      return initial_conc( cosed_comp, x );
   }
   const double  eq_conc    = calc_eq_comp_conc( cosed_comp );
   const double  dtime      = diffusion_time( t, temp );
   const double  exp_factor = -cosed_comp.d_coeff * dtime;
   const int     n_modes    = modes_for( cosed_comp.d_coeff, dtime );
   const double* row        = eigenfunction_row( x );
   double        decay      = 0.0;
   for ( int i = 0; i < n_modes; i++ )
   {
      decay += pre_calc_betas[i] * row[i] * exp( exp_factor * sq( eigenvalues[i] ) );
   }
   return eq_conc + decay * ( cosed_comp.overlaying ? cosed_comp.conc : -cosed_comp.conc );
}

const double* US_Math_BF::Band_Forming_Gradient::decay_weights( const double dtime ) const
{
   // norm * overlay integral * exp(-D20 beta^2 dtime) depends on the diffusion
   //  time (and on the mode cutoff) only: one vector per gradient component, made
   //  once per dtime and used at every x
   ThreadCache&  tc      = thread_cache();
   const quint64 s_key   = bits( dtime );
   const quint64 cut_key = bits( mode_cutoff );
   const int     n_eig   = static_cast<int>( eigenvalues.size() );
   const int     n_comp  = static_cast<int>( upper_comps.size() + lower_comps.size() );
   if ( tc.decay_valid && s_key == tc.decay_t && cut_key == tc.decay_cut && tc.decay_w.size() == n_comp * n_eig )
   {
      return tc.decay_w.constData();
   }
   tc.decay_w.fill( 0.0, n_comp * n_eig );
   for ( int ci = 0; ci < n_comp; ci++ )
   {
      const US_CosedComponent& comp = gradient_comp( ci );
      if ( comp.conc == 0.0 )
      {
         continue; // uniform: nothing decays
      }
      const double exp_factor = -comp.d_coeff * dtime;
      const int    n_modes    = modes_for( comp.d_coeff, dtime );
      double*      w          = tc.decay_w.data() + ci * n_eig;
      for ( int i = 0; i < n_modes; i++ )
      {
         w[ i ] = pre_calc_betas[ i ] * exp( exp_factor * sq( eigenvalues[ i ] ) );
      }
   }
   tc.decay_t     = s_key;
   tc.decay_cut   = cut_key;
   tc.decay_valid = true;
   return tc.decay_w.constData();
}

double US_Math_BF::Band_Forming_Gradient::comp_conc( const int ci, const double x, const double t, const double temp ) const
{
   const US_CosedComponent& cosed_comp = gradient_comp( ci );
   if ( cosed_comp.conc == 0.0 )
   {
      return cosed_comp.concentration_offset;
   }
   if ( t < 1 )
   {
      return initial_conc( cosed_comp, x );
   }
   const int     n_eig   = static_cast<int>( eigenvalues.size() );
   const double  dtime   = diffusion_time( t, temp );
   const int     n_modes = modes_for( cosed_comp.d_coeff, dtime );
   // The row lookup can only clear the rows, not the weights: both pointers hold
   const double* row   = eigenfunction_row( x );
   const double* w       = decay_weights( dtime ) + ci * n_eig;
   double        decay   = 0.0;
   for ( int i = 0; i < n_modes; i++ )
   {
      decay += w[ i ] * row[ i ];
   }
   // The eigenfunctions integrate to zero over the cell: the lower solution's
   //  integral is the negative of the overlay's
   const double signed_conc = cosed_comp.overlaying ? cosed_comp.conc : -cosed_comp.conc;
   return calc_eq_comp_conc( cosed_comp ) + decay * signed_conc;
}

std::array<double, 3> US_Math_BF::Band_Forming_Gradient::component_sums( const double x, const double t, const double T ) const
{
   const double temp     = ( T > 260 ) ? T : T + K0;
   double       dens_inc = 0.0;
   double       visc_inc = 0.0;
   double       conc     = 0.0;
   const int    n_comp   = static_cast<int>( upper_comps.size() + lower_comps.size() );
   for ( int ci = 0; ci < n_comp; ci++ )
   {
      add_component( gradient_comp( ci ), comp_conc( ci, x, t, temp ), dens_inc, visc_inc, conc );
   }
   return std::array<double, 3>{ dens_inc, visc_inc, conc };
}

bool US_Math_BF::Band_Forming_Gradient::calc_dens_visc(
   const int N, const double* x, const double &t, const double &T, double* Dens, double* Visc) {
   // check if eigenvalues exist already
   if ( is_empty || ( needs_eigenvalues() && eigenvalues.isEmpty() ) )
   {
      return false;
   }
   // Dens and Visc hold the base buffer: add the gradient's increments
   for ( int i = 0; i < N; i++ ) {
      const std::array<double, 3> sums = component_sums( x[i], t, T );
      Dens[i] += sums[ 0 ];
      Visc[i] += sums[ 1 ];
   }
   return true;
}

bool US_Math_BF::Band_Forming_Gradient::adjust_sd(
   const double &x, const double &t, double &s, double &d, const double &T, const double &vbar) {
   // check if eigenvalues exist already
   if ( is_empty || ( needs_eigenvalues() && eigenvalues.isEmpty() ) )
   {
      return false;
   }
   const std::array<double, 3> sums = component_sums( x, t, T );
   // The gradient's values are at 20 C: scale them to T as US_Math2::
   //  data_correction() does a buffer's, and correct s and D from 20,w to T
   double dens_w, visc_w;
   const double tc = ( T > 260.0 ) ? T - K0 : T;
   US_Math2::water_properties( tc, dens_w, visc_w );
   const double density   = ( base_density + sums[ 0 ] ) * dens_w / DENS_20W;
   const double viscosity = ( base_viscosity + sums[ 1 ] ) * visc_w / VISC_20W;
   s = s * VISC_20W * (1 - vbar * density) / (1.0 - vbar * DENS_20W) / viscosity;
   d = d * VISC_20W / viscosity * ( tc + K0 ) / K20;
   return true;
}



bool US_Math_BF::Band_Forming_Gradient::calc_dens_visc(
   const double &x, const double &t, const double& T, double &dens, double &visc, double& conc) {
   // check if eigenvalues exist already
   if ( is_empty || ( needs_eigenvalues() && eigenvalues.isEmpty() ) )
   {
      return false;
   }
   const std::array<double, 3> sums = component_sums( x, t, T );
   dens = base_density + sums[ 0 ];
   visc = base_viscosity + sums[ 1 ];
   conc = sums[ 2 ];
   return true;
}

bool
US_Math_BF::Band_Forming_Gradient::calculate_gradient(
   US_SimulationParameters sim_params,US_DataIO::RawData* editedData) {

   simparms = std::move(sim_params);
   int bfg_idx = 1;
   QVector<double> x_values;
   // Limit the radial_resolution to 0.001
   int r_points               = static_cast<int>(( bottom - meniscus ) / 0.001 + 1);
   simparms.radial_resolution = (bottom - meniscus)/static_cast<double>(r_points - 1);
   for ( int ii = 0; ii < r_points; ii++ ) {
      x_values << meniscus + ii*simparms.radial_resolution;
   }
   visc_bfg_data.xvalues = x_values;
   visc_bfg_data.xvalues.detach();
   dens_bfg_data = visc_bfg_data;
   dens_bfg_data.xvalues.detach();
   conc_bfg_data = visc_bfg_data;
   conc_bfg_data.xvalues.detach();
   Nx = visc_bfg_data.pointCount();
   double duration = editedData->scanData.last().seconds;
   simparms.radial_resolution =
      ( visc_bfg_data.radius( Nx - 1 ) - visc_bfg_data.radius( 0 ) ) / static_cast<double>(Nx - 1);
   // The components forming the gradient, in either layer
   const QList<US_CosedComponent> gradient_comps = upper_comps + lower_comps;
   // Calculate dt
   double max_D = 0.0;
   for ( const US_CosedComponent& comp : gradient_comps )
   {
      if ( comp.conc != 0.0 )
      {
         max_D = qMax( max_D, comp.d_coeff );
      }
   }

   // Declares the scan structure and set the lower limit for dt to keep workload reasonable
   // (no diffusing gradient component: the profile stays the initial step,
   //  and the steps need a finite size all the same)
   dt = ( max_D > 0.0 ) ? qMax(simparms.radial_resolution*simparms.radial_resolution / 6 / max_D, 5.0) : 5.0;
   DbgLv(2) << "max D " << max_D << "; dt " << dt;
   dens_bfg_data.scanData.clear();
   visc_bfg_data.scanData.clear();
   conc_bfg_data.scanData.clear();
   int n_step = qCeil(duration/dt)+1;
   double runtime = 0.00001;
   // The diffusion time follows the recorded temperature; values cached for
   //  an earlier history are stale
   dtime_t.clear();
   dtime_S.clear();
   cache_id = next_cache_id();
   double prev_scale = 0.0;
   int scan_count = 1;
   double dt_scaling = 0.0;
   // CALCULATE VALUES
   for ( int ii = 0; ii < n_step; ii++ ) // iterate over all scans
   {
      // interpolate temperature
      while (bfg_idx < editedData->scanCount() - 1 && runtime > editedData->scanData[bfg_idx].seconds){
         bfg_idx ++;
      }
      double temp;
      double rpm;
      double omega2t;
      if (runtime > editedData->scanData[bfg_idx-1].seconds && runtime < editedData->scanData[bfg_idx].seconds)
      {
         // a is the fraction of the interval already past, so the later
         // scan takes it
         double a = (runtime-editedData->scanData[bfg_idx-1].seconds)/
                    (editedData->scanData[bfg_idx].seconds - editedData->scanData[bfg_idx-1].seconds);
         double b = (editedData->scanData[bfg_idx].seconds-runtime)/
                    (editedData->scanData[bfg_idx].seconds - editedData->scanData[bfg_idx-1].seconds);
         temp    = b * editedData->scanData[bfg_idx - 1].temperature + a * editedData->scanData[bfg_idx].temperature;
         rpm     = b * editedData->scanData[bfg_idx - 1].rpm + a * editedData->scanData[bfg_idx].rpm;
         omega2t = b * editedData->scanData[bfg_idx - 1].omega2t + a * editedData->scanData[bfg_idx].omega2t;
      }
      else
      {
         double m = (editedData->scanData[bfg_idx].temperature-editedData->scanData[bfg_idx-1].temperature)/
                    (editedData->scanData[bfg_idx].seconds-editedData->scanData[bfg_idx-1].seconds);
         double c = editedData->scanData[bfg_idx].temperature - (m * editedData->scanData[bfg_idx].seconds);
         temp = m * runtime + c;
         // Outside the scans the nearest scan's temperature: a line through
         //  two noisy readings (0.1 C steps) extrapolated over the minutes
         //  before the first scan could be off by a degree, D by ~3 %
         temp = ( runtime <= editedData->scanData.first().seconds )
                ? editedData->scanData.first().temperature
                : ( runtime >= editedData->scanData.last().seconds ? editedData->scanData.last().temperature : temp );
         double m2 = (editedData->scanData[bfg_idx].rpm-editedData->scanData[bfg_idx-1].rpm)/
                    (editedData->scanData[bfg_idx].seconds-editedData->scanData[bfg_idx-1].seconds);
         double c2 = editedData->scanData[bfg_idx].rpm - ( m2 * editedData->scanData[bfg_idx].seconds );
         rpm = m2 * runtime + c2;
         double m3 = (editedData->scanData[bfg_idx].omega2t-editedData->scanData[bfg_idx-1].omega2t)/
                    (editedData->scanData[bfg_idx].seconds-editedData->scanData[bfg_idx-1].seconds);
         double c3 = editedData->scanData[bfg_idx].omega2t - ( m3 * editedData->scanData[bfg_idx].seconds );
         omega2t = m3 * runtime + c3;
      }
      {  // Diffusion time to this runtime (trapezoid over the temperature)
         const double scale = diffusion_scale( temp );
         const double sval  = dtime_t.isEmpty()
                              ? scale * runtime
                              : dtime_S.last() + 0.5 * ( prev_scale + scale ) * ( runtime - dtime_t.last() );
         dtime_t << runtime;
         dtime_S << sval;
         prev_scale = scale;
      }
      // The scan starts as the base buffer without the gradient's components
      US_DataIO::Scan scan;
      scan.temperature = temp;
      scan.rpm         = rpm;
      scan.seconds     = runtime;
      scan.omega2t     = omega2t;
      scan.rvalues.fill( base_density, Nx );
      dens_bfg_data.scanData.append( scan );
      scan.rvalues.fill( base_viscosity, Nx );
      visc_bfg_data.scanData.append( scan );
      scan.rvalues.fill( 0.0, Nx );
      conc_bfg_data.scanData.append( scan );
      if (runtime > editedData->scanData.last().seconds){
         break;
      }
      else if (runtime > 5000){
         dt_scaling *= 1.05;
      }
      else if (runtime > 4000 ){
         dt_scaling *= 1.01;
      }
      else if (runtime > 3600){
         dt_scaling *= 1.005;
      }
      else if (runtime > 1800){
         dt_scaling *= 1.001;
      }
      else if (runtime > 1000){
         dt_scaling += dt*0.1;
      }else if (runtime > 300){
         dt_scaling += dt*0.05;
      }
      DbgLv( 3 ) << "BFG:CG: scan dt dt_scaling runtime" << scan_count << dt << dt_scaling << runtime;
      runtime += (dt + dt_scaling);
      scan_count++;
   }

   // The values.  Every radius is computed: an early stop on fixed thresholds
   //  (6 points with |c| < 0.01 M, or rho and eta within 1e-3 of the base) froze
   //  rho and eta at their last value, 4e-4 g/mL off
   const int     n_scan = static_cast<int>( dens_bfg_data.scanData.size() );
   const double* radii  = dens_bfg_data.xvalues.constData();
   const auto    add_at = [&]( const int ss, const int jj, const US_CosedComponent& comp, const double c )
   {
      add_component( comp,
                     c,
                     dens_bfg_data.scanData[ss].rvalues[jj],
                     visc_bfg_data.scanData[ss].rvalues[jj],
                     conc_bfg_data.scanData[ss].rvalues[jj] );
   };

   // Before 1 s: the initial step
   int first = 0;
   while ( first < n_scan && dens_bfg_data.scanData[first].seconds < 1 )
   {
      for ( const US_CosedComponent& comp : gradient_comps )
      {
         for ( int jj = 0; jj < Nx; jj++ )
         {
            add_at( first, jj, comp, initial_conc( comp, radii[jj] ) );
         }
      }
      first++;
   }

   if ( first < n_scan && !gradient_comps.isEmpty() )
   {
      const bool stepped = needs_eigenvalues();
      if ( stepped && eigenvalues.isEmpty() )
      {
         // Without eigenvalues there is no expansion: the equilibrium values
         for ( int ss = first; ss < n_scan; ss++ )
         {
            for ( const US_CosedComponent& comp : gradient_comps )
            {
               const double eq_conc = calc_eq_comp_conc( comp );
               for ( int jj = 0; jj < Nx; jj++ )
               {
                  add_at( ss, jj, comp, eq_conc );
               }
            }
         }
      }
      else
      {
         // The eigenfunctions at all radii, for the modes left at the first time
         //  (the most: the diffusion time only grows).  Local, so that it is
         //  freed once the table is done
         const int           n_modes_max = stepped ? modes_at( dtime_S[first] ) : 0;
         std::vector<double> R;
         if ( n_modes_max > 0 )
         {
            R.resize( static_cast<size_t>( Nx ) * n_modes_max );
            for ( int jj = 0; jj < Nx; jj++ )
            {
               double* row = R.data() + static_cast<size_t>( jj ) * n_modes_max;
               for ( int i = 0; i < n_modes_max; i++ )
               {
                  double j0, y0;
                  US_Bessel::j0y0( eigenvalues[i] * radii[jj], j0, y0 );
                  row[i] = j0 * eig_Y1b[i] - y0 * eig_J1b[i];
               }
            }
         }

         // The time weights are shared by all radii of a scan, so each point is
         //  one dot product per component
         std::vector<double> w( n_modes_max );
         for ( int ss = first; ss < n_scan; ss++ )
         {
            for ( const US_CosedComponent& comp : gradient_comps )
            {
               if ( comp.conc == 0.0 )
               {
                  // Uniform: the same at every radius and time
                  for ( int jj = 0; jj < Nx; jj++ )
                  {
                     add_at( ss, jj, comp, comp.concentration_offset );
                  }
                  continue;
               }
               const int    n_modes    = std::min( modes_for( comp.d_coeff, dtime_S[ss] ), n_modes_max );
               const double exp_factor = -comp.d_coeff * dtime_S[ss];
               for ( int i = 0; i < n_modes; i++ )
               {
                  w[i] = pre_calc_betas[i] * exp( exp_factor * sq( eigenvalues[i] ) );
               }
               const double eq_conc     = calc_eq_comp_conc( comp );
               const double signed_conc = comp.overlaying ? comp.conc : -comp.conc;
               for ( int jj = 0; jj < Nx; jj++ )
               {
                  const double* row   = R.data() + static_cast<size_t>( jj ) * n_modes_max;
                  double        decay = 0.0;
                  for ( int i = 0; i < n_modes; i++ )
                  {
                     decay += w[i] * row[i];
                  }
                  add_at( ss, jj, comp, eq_conc + decay * signed_conc );
               }
            }
         }
      }
   }

   DbgLv(1) << "Calculated BFG for" << Nx << "radial points and" <<scan_count<<"scans";
   DbgLv( 1 ) << "Eigenvalues" << eigenvalues.size();
   if ( dbg_level > 2 ) {
      DbgLv(3) << "#####################################";
      // calculate and print the integral of scan curves
      double c_min = 9e+14;
      double c_max = 0.0;
      double c_avg = 0.0;

      for ( int ii = 0; ii < conc_bfg_data.scanData.size(); ii++ ) {
         double csum = 0.0;
         double p_val = conc_bfg_data.scanData[ ii ].rvalues[ 0 ];

         for ( int jj = 1; jj < conc_bfg_data.scanData[ ii ].rvalues.size(); jj++ ) {
            double cval = conc_bfg_data.scanData[ ii ].rvalues[ jj ];
            csum += ( ( cval + p_val ) * 0.5 * (sq(conc_bfg_data.xvalues[jj])-sq(conc_bfg_data.xvalues[jj-1])));
            p_val = cval;
//if ( ii < 19  &&  ( (jj/100)*100 == jj || (jj+5)>nconc ) )
// DbgLv(3) << "   jj cval csum" << jj << cval << csum;
         }
         DbgLv(2) << "Scan" << ii + 1 << " Time " << conc_bfg_data.scanData[ ii ].seconds << "  Integral" << csum;
         c_min = (c_min < csum) ? c_min : csum;
         c_max = (c_max > csum) ? c_max : csum;
         c_avg += csum;
      }

      c_avg /= static_cast<double>(conc_bfg_data.scanData.size());
      double c_diff = c_max - c_min;
      double c_diff_percent = static_cast<double>(qRound( 10000.0 * c_diff / c_avg )) / 100.0;
      DbgLv(2) << "  Integral Min Max Mean" << c_min << c_max << c_avg;
      DbgLv(2) << "  ( range of" << c_diff << "=" << c_diff_percent << " percent of mean )";
   }
   is_empty = false;
   return false;
}

void
US_Math_BF::Band_Forming_Gradient::interpolateCCodiff(
   const int N, const double *x, const double t, const double temp, double *DensCosed, double *ViscCosed) {
   // check if the Gradient is properly initialized
   if ( is_empty || cosed_component.isEmpty() )
   {
      // there is nothing we can do
      return;
   }
   // check if there is already precalculated values are available, for this simparams has to be different
   // this can be checked by comparing the meshType as the default is ASTFEM and this could can only be invoked
   // from ASTFVM
   // (a table needs two scans to interpolate between)
   if ( simparms.meshType == US_SimulationParameters::ASTFEM || dens_bfg_data.scanData.size() < 2 )
   {
      // no precalculated data is available, calculate it manually; only this
      //  needs the eigenvalues
      if ( needs_eigenvalues() )
      {
         ensure_eigenvalues();
      }
      calc_dens_visc(N, x, t, temp, DensCosed, ViscCosed );
      return;
   }
   const auto* scanData = dens_bfg_data.scanData.constData();
   int scn = 2;

   double t0 = scanData[ scn - 2 ].seconds; // times of 1st 2 salt scans
   double t1 = scanData[ scn - 1 ].seconds;

   // Hoist scan count calculation outside the loop
   const int scanCount = dens_bfg_data.scanCount();
   // scanData[scn] exists while scn < scanCount; "- 1" here never reached the last scan
   while ((t1 < t) && scn < scanCount) {  // walk down salt scans until we are straddling desired time value
      t0 = t1;
      t1 = scanData[ scn ].seconds;
      scn++;
      DbgLv(3) << "BFG:interpolate:      0 t 1" << t0 << t << t1 << "  N s" << scn;
   }
   DbgLv(2) << "BFG:interpolate:   t0 t t1" << t0 << t << t1 << "  Nt scn" << scn;
   // Hoist loop-invariant time interpolation calculations
   const double t_diff = t1 - t0;
   const double et1 = qMin(qMax((t - t0) / t_diff, 0.0), 1.0);
   const double et0 = 1.0 - et1;

   // interpolate between xs[k-1] and xs[k]
   int k = 1;
   int m = k - 1;
   const double* radius = dens_bfg_data.xvalues.constData();
   double xs_k = radius[k];
   double xs_m = radius[m];
   const double* scn2dens = dens_bfg_data.scanData.at( scn - 2 ).rvalues.constData();
   const double* scn1dens = dens_bfg_data.scanData.at( scn - 1 ).rvalues.constData();
   const double* scn2visc = visc_bfg_data.scanData.at( scn - 2 ).rvalues.constData();
   const double* scn1visc = visc_bfg_data.scanData.at( scn - 1 ).rvalues.constData();
   const int Nx_limit = Nx - 1;   // the last grid point too

   for ( int jf = 0; jf < N; jf++ )      // loop for all x[jf]
   {
      const double xj = x[ jf ];
      while ( (xj > xs_k) && (k < Nx_limit) )
      {
         k++; // radial point
         xs_k = radius[k];
      }

      // linear interpolation
      m = k - 1;
      xs_m = radius[m];
      const double xs_diff = xs_k - xs_m;
      const double xik = qMin(qMax((xj - xs_m) / xs_diff, 0.0), 1.0);
      const double xim = 1.0 - xik;
      DbgLv(3) << "jf=" << jf << " k=" << k << " m=" << m << " xj=" << xj << " xs[k]" << radius[k]
               << " Nx=" << Nx << " xik=" << xik << " xim=" << xim;
      // interpolate linearly in both time and radius - optimize by caching intermediate values
      const double dens_interp_t0 = xim * scn2dens[m] + xik * scn2dens[k];
      const double dens_interp_t1 = xim * scn1dens[m] + xik * scn1dens[k];
      const double visc_interp_t0 = xim * scn2visc[m] + xik * scn2visc[k];
      const double visc_interp_t1 = xim * scn1visc[m] + xik * scn1visc[k];

      DensCosed[ jf ] += et0 * dens_interp_t0 + et1 * dens_interp_t1 - base_density;
      ViscCosed[ jf ] += et0 * visc_interp_t0 + et1 * visc_interp_t1 - base_viscosity;
   } // radius loop end
}

void
US_Math_BF::Band_Forming_Gradient::interpolateCCodiff(
   const int N, const double *x, const double t, const double temp,
   double *DensCosed, double *ViscCosed, double *ConcCosed) {
   // check if the Gradient is properly initialized
   if ( is_empty || cosed_component.isEmpty() )
   {
      // there is nothing we can do
      return;
   }
   // check if there is already precalculated values are available, for this simparams has to be different
   // this can be checked by comparing the meshType as the default is ASTFEM and this could can only be invoked
   // from ASTFVM
   // (a table needs two scans to interpolate between)
   if ( simparms.meshType == US_SimulationParameters::ASTFEM || dens_bfg_data.scanData.size() < 2 )
   {
      // no precalculated data is available, calculate it manually; as in the
      //  table path below, the arrays hold the base buffer and get the increments.
      //  Only this needs the eigenvalues
      if ( needs_eigenvalues() )
      {
         ensure_eigenvalues();
      }
      for ( int ii = 0; ii < N; ii++ )
      {
         const std::array<double, 3> sums = component_sums( x[ii], t, temp );
         DensCosed[ii] += sums[ 0 ];
         ViscCosed[ii] += sums[ 1 ];
         ConcCosed[ii] += sums[ 2 ];
      }
      return;
   }

   int scn = 2;
   const auto* scanData = dens_bfg_data.scanData.constData();
   double t0 = scanData[ scn - 2 ].seconds; // times of 1st 2 salt scans
   double t1 = scanData[ scn - 1 ].seconds;// index to the next scan to use

   // Hoist scan count calculation outside the loop
   const int scanCount = dens_bfg_data.scanCount();
   // scanData[scn] exists while scn < scanCount; "- 1" here never reached the last scan
   while ((t1 < t) && scn < scanCount) {  // walk down salt scans until we are straddling desired time value
      t0 = t1;
      t1 = scanData[ scn ].seconds;
      scn++;
      DbgLv(3) << "BFG:interpolate:      0 t 1" << t0 << t << t1 << "  N s" << scn;
   }
   DbgLv(2) << "BFG:interpolate:   t0 t t1" << t0 << t << t1 << "  Nt scn" << scn;
   // Hoist loop-invariant time interpolation calculations
   const double t_diff = t1 - t0;
   const double et1 = qMin(qMax((t - t0) / t_diff, 0.0), 1.0);
   const double et0 = 1.0 - et1;

   // interpolate between xs[k-1] and xs[k]
   int k = 1;
   int m = k - 1;
   const double* radius = dens_bfg_data.xvalues.constData();
   double xs_k = radius[k];
   double xs_m = radius[m];
   const double* scn2dens = dens_bfg_data.scanData.at( scn - 2 ).rvalues.constData();
   const double* scn1dens = dens_bfg_data.scanData.at( scn - 1 ).rvalues.constData();
   const double* scn2visc = visc_bfg_data.scanData.at( scn - 2 ).rvalues.constData();
   const double* scn1visc = visc_bfg_data.scanData.at( scn - 1 ).rvalues.constData();
   const double* scn2conc = conc_bfg_data.scanData.at( scn - 2 ).rvalues.constData();
   const double* scn1conc = conc_bfg_data.scanData.at( scn - 1 ).rvalues.constData();
   const int Nx_limit = Nx - 1;   // the last grid point too

   for ( int jf = 0; jf < N; jf++ )      // loop for all x[jf]
   {
      const double xj = x[ jf ];
      while ( xj > xs_k && k < Nx_limit )
      {
         k++; // radial point
         xs_k = radius[k];
      }

      // linear interpolation
      m = k - 1;
      xs_m = radius[m];
      const double xs_diff = xs_k - xs_m;
      const double xik = qMin(qMax((xj - xs_m) / xs_diff, 0.0), 1.0);
      const double xim = 1.0 - xik;
      DbgLv(3) << "jf=" << jf << " k=" << k << " m=" << m << " xj=" << xj << " xs[k]" << radius[k]
               << " Nx=" << Nx << " xik=" << xik << " xim=" << xim;
      // interpolate linearly in both time and radius - optimize by caching intermediate values
      const double dens_interp_t0 = xim * scn2dens[m] + xik * scn2dens[k];
      const double dens_interp_t1 = xim * scn1dens[m] + xik * scn1dens[k];
      const double visc_interp_t0 = xim * scn2visc[m] + xik * scn2visc[k];
      const double visc_interp_t1 = xim * scn1visc[m] + xik * scn1visc[k];
      const double conc_interp_t0 = xim * scn2conc[m] + xik * scn2conc[k];
      const double conc_interp_t1 = xim * scn1conc[m] + xik * scn1conc[k];

      DensCosed[ jf ] += et0 * dens_interp_t0 + et1 * dens_interp_t1 - base_density;
      ViscCosed[ jf ] += et0 * visc_interp_t0 + et1 * visc_interp_t1 - base_viscosity;
      ConcCosed[ jf ] += et0 * conc_interp_t0 + et1 * conc_interp_t1;
   } // radius loop end
}

US_Math_BF::Band_Forming_Gradient::Band_Forming_Gradient() {
   is_empty = true;
   meniscus = 0.0;
   bottom = 0.0;
   overlay_volume = 0.0;
   overlay_thickness = 0.0;
   cp_pathlen = 0.0;
   cp_angle = 0.0;
   cosed_component.clear();
   base_comps.clear();
   upper_comps.clear();
   lower_comps.clear();
   base_density = 0.0;
   base_viscosity = 0.0;
   eigenvalues.clear();
   pre_calc_betas.clear();
   dens_bfg_data = US_DataIO::RawData();
   visc_bfg_data = US_DataIO::RawData();
   conc_bfg_data = US_DataIO::RawData();
   simparms = US_SimulationParameters();
   Nx = 0;
   dt = 0;
   dbg_level = 1;
   cache_id = next_cache_id();
   eigen_mutex   = std::make_shared<QMutex>();
   mode_cutoff   = 50.0;
   total_volume = 0.0;
   lower_volume = 0.0;
}

bool US_Math_BF::Band_Forming_Gradient::operator==(const US_Math_BF::Band_Forming_Gradient & bfg) const {
   if (cosed_component != bfg.cosed_component ||
       meniscus != bfg.meniscus ||
       bottom != bfg.bottom ||
       abs(overlay_volume - bfg.overlay_volume) > GSL_ROOT5_DBL_EPSILON ||
       abs( cp_pathlen - bfg.cp_pathlen) > GSL_ROOT5_DBL_EPSILON ||
       abs( cp_angle - bfg.cp_angle) > GSL_ROOT5_DBL_EPSILON ||
       simparms.radial_resolution != bfg.simparms.radial_resolution ||
       simparms.temperature != bfg.simparms.temperature ||
       dens_bfg_data.scanData.constLast().seconds > bfg.dens_bfg_data.scanData.constLast().seconds)
   {
      return false;
   }
   return true;
}

bool US_Math_BF::Band_Forming_Gradient::save_data(const QString& folder, const QString& file_key, IUS_DB2* db ) {
   // first save local
   QStringList file_types;
   const QDir d( folder );
   const QString runID = file_key.split('.')[0];
   const QString cell = file_key.split('.')[1];
   const QString channel = file_key.split('.')[2];
   QString experimentID;
   const QString bandVolume = file_key.split('.')[3];
   const QString bufferID = file_key.split('.')[4];
   const QString p_meniscus = file_key.split('.')[5];
   const QString p_bottom = file_key.split('.')[6];

   if (db != nullptr){
      QStringList q;
      q << "get_experiment_info_by_runID" << runID;
      db->query(q);
      if (db->next()){
         experimentID = QString::number(db->value(1).toInt());
      }
   }

   file_types << "dens" << "visc" << "conc";
      foreach(QString type, file_types) {
         QString filename = file_key + "." + type + ".auc";
         US_DataIO::RawData* data;
         if (type == "dens") {
            data = &dens_bfg_data;
         } else if (type == "visc") {
            data = &visc_bfg_data;
         } else {
            data = &conc_bfg_data;
         }
         if ( data->scanData.empty() )
         {
            continue;
         }

         // Write the data

         QString wavelength_string = "";


         // Let's see if there is a triple guid already (from a previous save)
         // Otherwise the rawGUID characters should already be initialized to 0
         QString uuid_c = US_Util::uuid_unparse(
            reinterpret_cast<unsigned char*>(data->rawGUID) );

         if ( uuid_c == "00000000-0000-0000-0000-000000000000" )
         {
            // Calculate and save the guid for this triple
            uchar uuid[ 16 ];
            QString uuid_string = US_Util::new_guid();
            US_Util::uuid_parse( uuid_string, uuid );
            memcpy( data->rawGUID,   (char*) uuid, 16 );
         }

         // Create a copy of the current dataset so we can alter it
         US_DataIO::RawData  currentData     = *data;

         // Now recopy scans, except for excluded ones
         currentData.scanData.clear();
         QVector< US_DataIO::Scan > sourceScans = data->scanData;
         for (const auto & sourceScan : sourceScans)
         {
            currentData.scanData << sourceScan;  // copy this scan
         }

         // Now write altered dataset
         int status = US_DataIO::writeRawData( d.absoluteFilePath( filename ), currentData );

         if ( status !=  US_DataIO::OK )
         {
            break;
         }
         if (db != nullptr)  {
            QString error = QString( "" );
            const QString triple_uuid_c = US_Util::uuid_unparse(
               reinterpret_cast<unsigned char*>(data->rawGUID) );

            // We assume there are files because calling program checked

            // Read all data

            QStringList q;
            q.clear();
            q  << "new_gradientData"
               << triple_uuid_c
               << ""
               << type
               << filename      // needs to be base name only
               << ""
               << experimentID
               << bufferID
               << cell
               << channel
               << bandVolume
               << p_meniscus
               << p_bottom
               << QString::number( data->scanData.last().seconds )
               ;

            status = db->statusQuery( q );
            QString stat_error = db->lastError();
            const int rawDataID = db->lastInsertID();
//qDebug() << "cvio:WrRDB:  rawDataID" << rawDataID << "status" << status
// << "===" << stat_error << "===";

            if ( status == IUS_DB2::OK )
            {


               // We can also upload the auc data
               const int writeStatus = db->writeBlobToDB( folder + filename,
                                                    QString( "upload_gradientData" ), rawDataID );
//qDebug() << "cvio:WrRDB:   wrStat" << writeStatus;

               if ( writeStatus == IUS_DB2::DBERROR )
               {
                  error += "Error processing file:\n" +
                           folder + filename + "\n" +
                           db->lastError() + "\n" +
                           "Could not open file or no data \n";
               }

               else if ( writeStatus != IUS_DB2::OK )
               {
                  error += "Error returned processing file:\n" +
                           folder + filename + "\n" +
                           db->lastError() + "\n";
               }
            }

            else
            {
               error += "Error returned processing file:\n" +
                        folder + filename + "\n" +
                        db->lastError() + "\n";
//qDebug() << "cvio:WrRDB:  new_raw ERR" << error;
            }




//qDebug() << "cvio:WrRDB: OUT";

            return false;
         }
      }


   return true;
}

bool US_Math_BF::Band_Forming_Gradient::is_suitable( const double n_meniscus, const double n_bottom,
                                                     const double n_overlay_volume,
                                                     const double n_cp_pathlen, const double n_cp_angle,
                                                     const QList<US_CosedComponent>& n_cosed_component,
                                                     const int n_maxTime ) {
   if ( is_empty || dens_bfg_data.scanData.isEmpty() ) {
      return false;
   }
   // Geometry to 1e-5 (cm, mL), well below a meniscus fit's grid step; the
   // overlay volume is ~1e-2 mL, so 4 decimals would not tell 10.0 from
   // 10.04 uL apart
   const double tol = 1.0e-5;
   if ( fabs(meniscus - n_meniscus) > tol ||
        fabs(bottom - n_bottom) > tol ||
        fabs(overlay_volume - n_overlay_volume) > tol * 1.0e-2 ||
        fabs(cp_pathlen - n_cp_pathlen) > tol ||
        fabs(cp_angle - n_cp_angle) > tol ||
        cosed_component != n_cosed_component ) {
      return false;
   }
   // The table must reach the last time the simulation needs
   if ( dens_bfg_data.scanData.constLast().seconds < n_maxTime ) {
      return false;
   }
   return true;
}

double US_Math_BF::Band_Forming_Gradient::bessel( const QString& bessel_type, const double x ) {
   // No cache: one keyed on a rounded argument returned values for the wrong
   //  argument, and the eigenfunction rows make an exact one unnecessary
   if ( bessel_type == QLatin1String( "J0" ) ) { return bessel_J0( x ); }
   if ( bessel_type == QLatin1String( "J1" ) ) { return bessel_J1( x ); }
   if ( bessel_type == QLatin1String( "Y0" ) ) { return bessel_Y0( x ); }
   if ( bessel_type == QLatin1String( "Y1" ) ) { return bessel_Y1( x ); }
   return 0.0;
}


US_Math_BF::Secant_Solver::Secant_Solver(const double &i_min_, const double &i_max_,
                                         std::function<double(const double &)> foo_ = [](const double &a) {
                                            return US_Math_BF::transcendental_equation(a, 1, 2);
                                         }, const double &grid_res_ = 0.01, const double &epsilon_ = 0.000001,
                                         const int &iter_max_ = 20) :
func(std::move(foo_)), i_min(i_min_), i_max(i_max_), iter_max(iter_max_), grid_res(grid_res_), epsilon(epsilon_) {
   solutions.clear();
   dbg_level = US_Settings::us_debug();
}


US_Math_BF::Secant_Solver::~Secant_Solver() {
   solutions.clear();
   DbgLv(3) << "destroyed Secant Solver";
}


bool US_Math_BF::Secant_Solver::solve(double &x0, double &x1) {
   DbgLv(4) << "called solve, x0=" << x0 << "x1=" << x1 << "\n";
   int n = 0;
   double x2, f2;
   do {
      const double f0 = func(x0);
      const double f1 = func(x1);

      if (f0 == f1) {
         DbgLv(3) << "Found nothing";
         return false;
      }

      x2 = x1 - (x1 - x0) * f1 / (f1 - f0);
      f2 = func(x2);
      DbgLv(5) << "n=" << n << "\nf(x0)=f(" << x0 << ")=" << f0 << "\n" << " f(x1)=f(" << x1 << ")=" << f1 << "\n"
               << " f(x2)=f(" << x2 << ")=" << f2 << "\n";
      x0 = x1;
      x1 = x2;

      n = n + 1;

   } while ((fabs(f2) >= epsilon) && n < iter_max); // repeat the loop until the convergence or
   // hitting iter_max

   // check if the loop end was convergence
   if (fabs(f2) <= epsilon) {
      // append solution to solutions vector
      if (!solutions.contains(x2)) {
         solutions << x2;
      }
      DbgLv(3) << "found solution x2=" << x2 << " f2=" << f2 << " n=" << n;
      return true;
   }
      // loop end was iter_max
   else DbgLv(3) << "found no solution " << "x0=" << x0 << " xm=" << x2 << " check=" << (fabs(x2 - x0) >= epsilon)
                 << " n=" << n << "\n";
   return false;
}

bool US_Math_BF::Secant_Solver::solve_wrapper() {
   // init iter variables
   double x0 = i_min;
   double x1 = i_min + grid_res;
   int n = 0;
   do {
      const double f0 = func( x0 );
      const double f1 = func( x1 );
      // check if func(x1) and func(x2) have different signs
      if ((f0 * f1) < 0) {
         solve(x0, x1);
      }
      if (((f0 * f1) > 0) && (fabs(f0) < epsilon)) {
         // append solution to solutions vector
         if (!solutions.contains(x0)) {
            solutions << x0;
         }
         DbgLv(3) << "found grid solution x0=" << x0 << " f0=" << f0;
      }
      if ((((f0 * f1) > 0) && (fabs(f1) < epsilon))) {
         // append solution to solutions vector
         if (!solutions.contains(x1) && x1 > 0.0) {
            solutions << x1;
         }
         DbgLv(3) << "found grid solution x1=" << x1 << " f1=" << f1;
      }
      n = qMax(n + 1, int(floor(x1 - i_min / grid_res) + 1));
      x0 = i_min + n * grid_res;
      x1 = i_min + (n + 1) * grid_res;
   } while (x1 < i_max);
   DbgLv(2) << "found Solutions " << solutions.length() << "\n";
   // sort solutions and clean them up, just in case
   std::sort(solutions.begin(),solutions.end());
   int length = solutions.count();
   int i = 0;
   while (i < length - 1){
      while(i+1<length && solutions.value(i+1)-solutions.value(i)<grid_res+grid_res/10){
         solutions.remove(i+1);
         length--;
      }
      i++;
   }
   DbgLv(2) << "found unique Solutions " << solutions.length() << "\n";
   if (solutions.isEmpty()) {
      return false;
   }
   return true;
}


double US_Math_BF::bessel_J0( const double& x )
{
   return US_Bessel::j0( x );
}

double US_Math_BF::bessel_J1( const double& x )
{
   return US_Bessel::j1( x );
}

double US_Math_BF::bessel_Y0( const double& x )
{
   if ( x <= 0.0 )
   {
      return NAN; // domain error
   }
   return US_Bessel::y0( x );
}

double US_Math_BF::bessel_Y1( const double& x )
{
   if ( x <= 0.0 )
   {
      return NAN; // domain error
   }
   return US_Bessel::y1( x );
}

void US_Math_BF::bessel_J0Y0( const double x, double& j0, double& y0 )
{
   US_Bessel::j0y0( x, j0, y0 );
   if ( x <= 0.0 )
   {
      y0 = NAN;
   }
}

void US_Math_BF::bessel_J1Y1( const double x, double& j1, double& y1 )
{
   US_Bessel::j1y1( x, j1, y1 );
   if ( x <= 0.0 )
   {
      y1 = NAN;
   }
}

double US_Math_BF::transcendental_equation( const double& x, const double& a, const double& b )
{
   double ja, ya, jb, yb;
   US_Bessel::j1y1( x * a, ja, ya );
   US_Bessel::j1y1( x * b, jb, yb );
   return ja * yb - jb * ya;
}
