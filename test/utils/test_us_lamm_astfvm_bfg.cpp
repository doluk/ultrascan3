//! \file test_us_lamm_astfvm_bfg.cpp
// How often the finite volume solver (US_LammAstfvm) builds the band-forming
//  gradient: its eigenvalues are the expensive part, so they are computed only
//  when needed and kept while the geometry and buffer stay the same
#include "qt_test_base.h"
#include "us_buffer.h"
#include "us_constants.h"
#include "us_dataIO.h"
#include "us_lamm_astfvm.h"
#include "us_math_bf.h"
#include "us_model.h"
#include "us_simparms.h"
#include <cmath>

namespace
{
// H2O overlaid on a D2O buffer, as in test_us_math_bf.cpp
const double BASE_DENS = 1.00599 + 1.93e-3 * 55.51;
const double BASE_VISC = 1.01960 + 4.50e-3 * 55.51;

const double MENISCUS  = 6.1;
const double BOTTOM    = 7.2;
const double RPM       = 50000.0;
const double TOLERANCE = 1.0e-10;

US_Buffer    overlayBuffer()
{
   US_CosedComponent h2o;
   h2o.name          = "H2O";
   h2o.conc          = 55.51;
   h2o.overlaying    = true;
   h2o.s_coeff       = 0.0;
   h2o.d_coeff       = 1.8e-5;
   h2o.vbar          = 1.0;
   h2o.dens_coeff[0] = BASE_DENS;
   h2o.visc_coeff[0] = BASE_VISC;
   h2o.dens_coeff[2] = -1.93e-3;
   h2o.visc_coeff[2] = -4.50e-3;

   US_CosedComponent base;
   base.name          = "D2O buffer";
   base.conc          = 1.0;
   base.overlaying    = false;
   base.s_coeff       = 0.0;
   base.d_coeff       = 0.0;
   base.vbar          = 1.0;
   base.dens_coeff[0] = BASE_DENS;
   base.visc_coeff[0] = BASE_VISC;

   US_Buffer buffer;
   buffer.density         = BASE_DENS;
   buffer.viscosity       = BASE_VISC;
   buffer.compressibility = 0.0;
   buffer.manual          = false;
   buffer.cosed_component = QList<US_CosedComponent>() << h2o << base;
   return buffer;
}

US_Model idealModel()
{
   US_Model::SimulationComponent solute;
   solute.name                 = "solute";
   solute.s                    = 2.0e-13;
   solute.D                    = 1.1e-6;
   solute.vbar20               = 0.72;
   solute.signal_concentration = 1.0;

   US_Model model;
   model.components << solute;
   return model;
}

// A band-forming run of one speed step, 600 s long.  Each solver gets its own
//  copy: calculate() adds the speed profile to the parameters it was given
US_SimulationParameters bandParameters()
{
   US_SimulationParameters sp;
   sp.meniscus          = MENISCUS;
   sp.bottom            = BOTTOM;
   sp.band_forming      = true;
   sp.band_volume       = 0.015;
   sp.cp_pathlen        = 1.2;
   sp.cp_angle          = 2.5;
   sp.meshType          = US_SimulationParameters::ASTFVM;
   sp.radial_resolution = 0.001;
   sp.temperature       = 20.0;
   sp.simpoints         = 100;
   sp.sim               = true;

   US_SimulationParameters::SpeedProfile& step = sp.speed_step[0];
   step.rotorspeed                             = static_cast<int>( RPM );
   step.duration_hours                         = 0;
   step.duration_minutes                       = 10.0;
   step.time_first                             = 100;
   step.time_last                              = 600;
   step.scans                                  = 3;
   step.acceleration                           = 400;
   step.acceleration_flag                      = false;
   return sp;
}

// Three empty scans, evenly spaced up to last_time, on 51 radial points
US_DataIO::RawData emptyRun( const double last_time )
{
   US_DataIO::RawData raw;
   for ( int ii = 0; ii <= 50; ii++ )
   {
      raw.xvalues << MENISCUS + ii * ( BOTTOM - MENISCUS ) / 50.0;
   }
   for ( int ss = 0; ss < 3; ss++ )
   {
      US_DataIO::Scan scan;
      scan.seconds     = last_time * ( ss + 1 ) / 3.0;
      scan.temperature = 20.0;
      scan.rpm         = RPM;
      scan.omega2t     = scan.seconds * pow( RPM * M_PI / 30.0, 2 );
      scan.rvalues.fill( 0.0, raw.xvalues.size() );
      raw.scanData << scan;
   }
   return raw;
}

// The same solution at every point, and not a vacuous one
::testing::AssertionResult sameSolution( const US_DataIO::RawData& actual, const US_DataIO::RawData& expected )
{
   if ( actual.scanData.size() != expected.scanData.size() || actual.xvalues.size() != expected.xvalues.size() )
   {
      return ::testing::AssertionFailure() << "grid " << actual.scanData.size() << " x " << actual.xvalues.size() << " instead of "
                                           << expected.scanData.size() << " x " << expected.xvalues.size();
   }
   double max_conc = 0.0;
   for ( int ss = 0; ss < expected.scanData.size(); ss++ )
   {
      for ( int ii = 0; ii < expected.xvalues.size(); ii++ )
      {
         const double got  = actual.scanData[ss].rvalues[ii];
         const double want = expected.scanData[ss].rvalues[ii];
         // negated so that a NaN fails too
         if ( !( fabs( got - want ) <= TOLERANCE ) )
         {
            return ::testing::AssertionFailure() << "scan " << ss << " point " << ii << ": " << got << " instead of " << want;
         }
         max_conc = qMax( max_conc, want );
      }
   }
   if ( max_conc <= 0.0 )
   {
      return ::testing::AssertionFailure() << "the expected solution holds no solute";
   }
   return ::testing::AssertionSuccess();
}
} // namespace

class TestUSLammAstfvmBfg : public QtTestBase
{
};

// calculate() builds the gradient table for the data it is given, so
//  set_buffer() without a gradient has no use for eigenvalues yet
TEST_F( TestUSLammAstfvmBfg, SetBufferWithoutPrebuiltGradientDoesNotEagerlyComputeDiscardedEigenvalues )
{
   US_Model                          model  = idealModel();
   const US_Buffer                   buffer = overlayBuffer();

   // Reference: a solver given a gradient made beforehand
   US_SimulationParameters           ref_sp  = bandParameters();
   US_DataIO::RawData                ref_dat = emptyRun( 600.0 );
   QList<US_CosedComponent>          comps   = buffer.cosed_component;

   US_Math_BF::Band_Forming_Gradient prebuilt(
      ref_sp.meniscus, ref_sp.bottom, ref_sp.band_volume, comps, ref_sp.cp_pathlen, ref_sp.cp_angle );
   prebuilt.get_eigenvalues();
   prebuilt.calculate_gradient( ref_sp, &ref_dat );

   US_LammAstfvm ref_astfvm( model, ref_sp );
   ref_astfvm.set_buffer( buffer, &prebuilt );
   ASSERT_EQ( ref_astfvm.calculate( ref_dat ), 0 );
   ASSERT_EQ( ref_astfvm.bandFormingGradient, &prebuilt );

   US_SimulationParameters sp     = bandParameters();
   US_DataIO::RawData      simdat = emptyRun( 600.0 );
   US_LammAstfvm           astfvm( model, sp );
   astfvm.set_buffer( buffer );

   EXPECT_TRUE( astfvm.bandFormingGradient == nullptr || astfvm.bandFormingGradient->eigenvalues.isEmpty() )
      << "set_buffer() computed " << astfvm.bandFormingGradient->eigenvalues.size() << " eigenvalues that calculate() throws away";

   ASSERT_EQ( astfvm.calculate( simdat ), 0 );
   ASSERT_NE( astfvm.bandFormingGradient, nullptr );
   EXPECT_FALSE( astfvm.bandFormingGradient->eigenvalues.isEmpty() );
   EXPECT_GT( astfvm.bandFormingGradient->dens_bfg_data.scanCount(), 1 );
   EXPECT_TRUE( sameSolution( simdat, ref_dat ) );
}

// Longer data needs a longer table, but the solver's own gradient still has
//  the right geometry and buffer, so its eigenvalues stay valid
TEST_F( TestUSLammAstfvmBfg, ValidateBfgReusesOwnedGradientWhenTableNeedsExtension )
{
   US_Model                model  = idealModel();
   const US_Buffer         buffer = overlayBuffer();

   US_SimulationParameters sp        = bandParameters();
   US_DataIO::RawData      short_dat = emptyRun( 300.0 );
   US_LammAstfvm           astfvm( model, sp );
   astfvm.set_buffer( buffer );
   ASSERT_EQ( astfvm.calculate( short_dat ), 0 );

   const US_Math_BF::Band_Forming_Gradient* first_ptr = astfvm.bandFormingGradient;
   ASSERT_NE( first_ptr, nullptr );
   ASSERT_LT( first_ptr->dens_bfg_data.scanData.constLast().seconds, 600.0 ) << "the table needs no extension";

   US_DataIO::RawData long_dat = emptyRun( 600.0 );
   ASSERT_EQ( astfvm.calculate( long_dat ), 0 );

   EXPECT_EQ( astfvm.bandFormingGradient, first_ptr ) << "a new gradient, with its eigenvalues computed again";
   ASSERT_NE( astfvm.bandFormingGradient, nullptr );
   EXPECT_GE( astfvm.bandFormingGradient->dens_bfg_data.scanData.constLast().seconds, 600.0 );

   US_SimulationParameters fresh_sp  = bandParameters();
   US_DataIO::RawData      fresh_dat = emptyRun( 600.0 );
   US_LammAstfvm           fresh( model, fresh_sp );
   fresh.set_buffer( buffer );
   ASSERT_EQ( fresh.calculate( fresh_dat ), 0 );
   EXPECT_TRUE( sameSolution( long_dat, fresh_dat ) );
}

namespace
{
// A band-forming run of idealModel() in a buffer
int simulate( const US_Buffer& buffer, US_DataIO::RawData& data )
{
   US_Model                model = idealModel();
   US_SimulationParameters sp    = bandParameters();
   US_LammAstfvm           astfvm( model, sp );
   astfvm.set_buffer( buffer );
   return astfvm.calculate( data );
}

// Largest difference over all scans and radii.  NaN, which passes neither
//  EXPECT_LT nor EXPECT_GT, for unequal grids or a value that is not finite
double max_abs_diff( const US_DataIO::RawData& first, const US_DataIO::RawData& second )
{
   if ( first.scanData.size() != second.scanData.size() || first.xvalues.size() != second.xvalues.size() )
   {
      return std::nan( "" );
   }
   double max_diff = 0.0;
   for ( int ss = 0; ss < first.scanData.size(); ss++ )
   {
      for ( int ii = 0; ii < first.xvalues.size(); ii++ )
      {
         const double diff = fabs( first.scanData[ss].rvalues[ii] - second.scanData[ss].rvalues[ii] );
         if ( !std::isfinite( diff ) )
         {
            return std::nan( "" );
         }
         max_diff = qMax( max_diff, diff );
      }
   }
   return max_diff;
}

// Every value finite, and some solute in the cell
::testing::AssertionResult holdsSolute( const US_DataIO::RawData& data )
{
   double max_conc = 0.0;
   for ( int ss = 0; ss < data.scanData.size(); ss++ )
   {
      for ( int ii = 0; ii < data.xvalues.size(); ii++ )
      {
         const double conc = data.scanData[ss].rvalues[ii];
         if ( !std::isfinite( conc ) )
         {
            return ::testing::AssertionFailure() << "scan " << ss << " point " << ii << ": " << conc;
         }
         max_conc = qMax( max_conc, conc );
      }
   }
   if ( max_conc <= 0.0 )
   {
      return ::testing::AssertionFailure() << "the solution holds no solute";
   }
   return ::testing::AssertionSuccess();
}
} // namespace

// A component with the same concentration in both layers forms no gradient, but
//  it is still in the solution: it raises density and viscosity everywhere, as
//  much as if the buffer's own values held its share
TEST_F( TestUSLammAstfvmBfg, EqualConcentrationComponentAffectsAstfvmSimulation )
{
   const double      NACL_DENS = 0.006;  // 0.15 M * 0.04
   const double      NACL_VISC = 0.0015; // 0.15 M * 0.01

   US_CosedComponent tris;
   tris.name          = "Tris";
   tris.conc          = 0.02;
   tris.overlaying    = false;
   tris.s_coeff       = 0.0;
   tris.d_coeff       = 0.0;
   tris.vbar          = 1.0;
   tris.dens_coeff[0] = BASE_DENS;
   tris.visc_coeff[0] = BASE_VISC;

   US_CosedComponent nacl;
   nacl.name          = "NaCl";
   nacl.conc          = 0.15;
   nacl.overlaying    = false;
   nacl.s_coeff       = 0.0;
   nacl.d_coeff       = 1.5e-5;
   nacl.vbar          = 1.0;
   nacl.dens_coeff[0] = BASE_DENS;
   nacl.visc_coeff[0] = BASE_VISC;
   nacl.dens_coeff[2] = 0.04;
   nacl.visc_coeff[2] = 0.01;

   US_CosedComponent nacl_overlay = nacl;
   nacl_overlay.overlaying        = true;

   const US_Buffer buf_no_nacl = overlayBuffer();

   US_Buffer       buf_equal = overlayBuffer();
   buf_equal.cosed_component << tris << nacl << nacl_overlay;

   // NaCl folded into the base buffer instead of being listed
   US_Buffer buf_ref = overlayBuffer();
   buf_ref.density += NACL_DENS;
   buf_ref.viscosity += NACL_VISC;
   for ( US_CosedComponent& comp : buf_ref.cosed_component )
   {
      comp.dens_coeff[0] += NACL_DENS;
      comp.visc_coeff[0] += NACL_VISC;
   }

   US_DataIO::RawData dat_equal   = emptyRun( 600.0 );
   US_DataIO::RawData dat_ref     = emptyRun( 600.0 );
   US_DataIO::RawData dat_no_nacl = emptyRun( 600.0 );
   ASSERT_EQ( simulate( buf_equal, dat_equal ), 0 );
   ASSERT_EQ( simulate( buf_ref, dat_ref ), 0 );
   ASSERT_EQ( simulate( buf_no_nacl, dat_no_nacl ), 0 );
   ASSERT_TRUE( holdsSolute( dat_equal ) );
   ASSERT_TRUE( holdsSolute( dat_ref ) );
   ASSERT_TRUE( holdsSolute( dat_no_nacl ) );

   // not sameSolution()'s tolerance: the two buffers need not step alike
   EXPECT_LT( max_abs_diff( dat_equal, dat_ref ), 1.0e-5 ) << "NaCl in both layers differs from NaCl in the base buffer";
   EXPECT_GT( max_abs_diff( dat_equal, dat_no_nacl ), 1.0e-3 ) << "NaCl in both layers is ignored";
}

// A component in the lower layer alone diffuses up into the band, although no
//  overlay component diffuses
TEST_F( TestUSLammAstfvmBfg, LowerDiffusingComponentAffectsAstfvmSimulation )
{
   US_CosedComponent base;
   base.name          = "D2O buffer";
   base.conc          = 1.0;
   base.overlaying    = false;
   base.s_coeff       = 0.0;
   base.d_coeff       = 0.0;
   base.vbar          = 1.0;
   base.dens_coeff[0] = BASE_DENS;
   base.visc_coeff[0] = BASE_VISC;

   US_CosedComponent sucrose;
   sucrose.name          = "Sucrose";
   sucrose.conc          = 0.5;
   sucrose.overlaying    = false;
   sucrose.s_coeff       = 0.0;
   sucrose.d_coeff       = 4.5e-6;
   sucrose.vbar          = 0.61;
   sucrose.dens_coeff[0] = BASE_DENS;
   sucrose.visc_coeff[0] = BASE_VISC;
   sucrose.dens_coeff[2] = 0.13;
   sucrose.visc_coeff[2] = 0.25;

   US_Buffer buf_plain;
   buf_plain.density         = BASE_DENS;
   buf_plain.viscosity       = BASE_VISC;
   buf_plain.compressibility = 0.0;
   buf_plain.manual          = false;

   US_Buffer buf_lower       = buf_plain;
   buf_lower.cosed_component = QList<US_CosedComponent>() << base << sucrose;

   US_Model                model     = idealModel();
   US_SimulationParameters sp        = bandParameters();
   US_DataIO::RawData      dat_lower = emptyRun( 600.0 );
   US_LammAstfvm           astfvm_lower( model, sp );
   astfvm_lower.set_buffer( buf_lower );
   ASSERT_EQ( astfvm_lower.calculate( dat_lower ), 0 );

   US_DataIO::RawData dat_plain = emptyRun( 600.0 );
   ASSERT_EQ( simulate( buf_plain, dat_plain ), 0 );

   EXPECT_NE( astfvm_lower.bandFormingGradient, nullptr );
   if ( astfvm_lower.bandFormingGradient != nullptr )
   {
      EXPECT_FALSE( astfvm_lower.bandFormingGradient->eigenvalues.isEmpty() );
      EXPECT_GT( astfvm_lower.bandFormingGradient->dens_bfg_data.scanCount(), 1 );
   }

   EXPECT_TRUE( holdsSolute( dat_lower ) );
   EXPECT_TRUE( holdsSolute( dat_plain ) );
   EXPECT_GT( max_abs_diff( dat_lower, dat_plain ), 1.0e-3 ) << "the lower layer's sucrose is ignored";
}
