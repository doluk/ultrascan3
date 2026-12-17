//! \file us_math_bf.h
// UltraScan3: mathematics of the band forming experiment and its simulation.
//  The Bessel functions are provided by us_bessel.h (ported from
//  musl/FreeBSD/FDLIBM).

#ifndef US_MATH_BF_H
#define US_MATH_BF_H

#include "us_buffer.h"
#include "us_dataIO.h"
#include "us_extern.h"
#include "us_simparms.h"
#include <QtCore>
#include <array>
#include <memory>


#ifndef DbgLv
#define DbgLv(a) if(dbg_level>=a)qDebug() //!< debug-level-conditioned qDebug()
#endif

//! \brief A collection of mathematical routines related to the band forming experiment & simulation.
//! all function are static
class US_UTIL_EXTERN US_Math_BF final : public QObject {
   Q_OBJECT
   public:
      //! \brief Partition of a buffer's cosedimenting components into base,
      //!        equal-concentration, overlay excess, lower excess, and sedimenting groups.
      struct US_UTIL_EXTERN CosedPartition
      {
            QList<US_CosedComponent> base_comps;  //!< Lower-only non-diffusing/non-sedimenting (s == 0, D == 0)
            QList<US_CosedComponent> equal_comps; //!< Same concentration in overlay and lower layers (s == 0)
            QList<US_CosedComponent> upper_comps; //!< Overlay excess (s == 0) + uniform poly increments (conc=0, offset=c)
            QList<US_CosedComponent> lower_comps; //!< Lower excess or lower-only diffusing (s == 0, overlaying=false)
            QList<US_CosedComponent> sed_comps;   //!< Sedimenting excess components (s != 0)
            double                   base_density   = 0.0;
            double                   base_viscosity = 0.0;

            //! \brief True when any gradient component (overlay, lower, or uniform poly increment) contributes
            bool                     needs_codiff() const;
            //! \brief True when any gradient component has a spatial step (conc != 0) requiring eigenfunction expansion
            bool                     needs_eigenvalues() const;
      };

      //! \brief Order-independent split of raw components into overlay excess, lower excess, and equal-concentration maps.
      //!        Preserves all components regardless of s_coeff/d_coeff so GUI and solvers share one split rule.
      static void           split_cosed_layers( const QList<US_CosedComponent>&   comps,
                                                QMap<QString, US_CosedComponent>& upper_cosed,
                                                QMap<QString, US_CosedComponent>& lower_cosed,
                                                QMap<QString, US_CosedComponent>& equal_cosed );

      //! \brief Partition components into base, equal, upper/lower diffusive gradient, and sedimenting lists,
      //!        and compute base_density/base_viscosity without dividing increments by N or dividing by 0.
      static CosedPartition partition_cosed_components( const QList<US_CosedComponent>& comps );

      //! \brief Class to represent a solver using the secant method.
      //! \note The current implementation works fine for the roots with a change in the leading sign, it struggles with
      //! minima/maxima which are at the same time roots due to the method of choice. As a first step into solving that
      //! every grid point is checked if it is within epsilon to 0. But this can cause false result if multiple grid points
      //! around an actual root are within the epsilon tolerance.
      class US_UTIL_EXTERN Secant_Solver {
         public:
            //! \brief Constructor for Secant_Solver
            //! \param i_min_ The double value representing the lower interval border
            //! \param i_max_ The double value representing the upper interval border
            //! \param foo_   The function representing the left part of the equation, for which foo_(x) = 0 should be solved
            //! \param grid_res_ The double value representing the distance of two grid points, defaults to 0.01
            //! \param epsilon_ The double value representing the size of the epsilon slope around 0, defaults to 0.000001
            //! \param iter_max_ The integer value representing the maximum of iterations to find the root in a sub-interval,
            //! defaults to 20
            Secant_Solver(const double &i_min_, const double &i_max_, std::function<double(const double &)> foo_,
                          const double &grid_res_, const double &epsilon_, const int &iter_max_);

            //! \brief destructor for Secant_Solver
            ~Secant_Solver();

            const std::function<double(const double &)> func; //!< function to find roots for
            const double i_min; //!< lower border of the interval in which the roots are searched
            const double i_max; //!< upper border of the interval in which the roots are searched
            const int iter_max; //!< maximum of iterations to find a root in a sub-interval
            const double grid_res; //!< width of the sub-intervals
            const double epsilon; //!< maximum acceptable deviation from 0
            QVector<double> solutions; //!< QVector with the found roots of the function func

            //! \brief Finds the root in a given interval with the boundaries x1 and x2 within epsilon of the
            //! function func using the secant method
            //! \param x0 The lower boundary of the interval
            //! \param x1 The upper boundary of the interval
            //! \return A boolean if a root was found, which was appended to the solutions QVector
            bool solve(double &x0, double &x1);

            //! \brief Finds all roots in a given interval [i_min, i_max] within epsilon for the function func using
            //! the secant method and a grid resolution of grid_res
            //! \return A boolean if a root was found, which means the solutions QVector isn't empty
            bool solve_wrapper( );

         private:
            int dbg_level;
      };


      class US_UTIL_EXTERN Band_Forming_Gradient {
         public:
            double meniscus; //!< Meniscus position in cm
            double bottom; //!< Bottom position in cm
            double overlay_volume; //!< Overlay volume in mL
            double overlay_thickness; //!< Overlay layer thickness in cm
            double cp_pathlen;        //!< Pathlength of centerpiece in cm
            double cp_angle;          //!< Angle of centerpiece sector
            QList<US_CosedComponent> cosed_component; //!< Cosedimenting components
            bool is_empty;
            QString key;

            QList<US_CosedComponent> base_comps; //!< The cosedimenting components, which form the base of the buffer
            QList<US_CosedComponent> upper_comps; //!< The relative cosedimenting components in the upper part
            QList<US_CosedComponent> lower_comps; //!< The relative cosedimenting components in the lower part
            double base_density; //!< The density of the buffer base
            double base_viscosity; //!< The viscosity of the buffer base
            QVector<double> eigenvalues; //!< QVector with the found eigenvalues
            QVector<double> pre_calc_betas; //!< Map eigenvalues to their precalculated norm * Integral value
            US_DataIO::RawData dens_bfg_data; //!< Scan like data of the gradient density
            US_DataIO::RawData visc_bfg_data; //!< Scan like data of the gradient viscosity
            US_DataIO::RawData conc_bfg_data; //!< Scan like data of the gradient viscosity
            US_SimulationParameters simparms; //!< Simulation parameters
            //! \brief Create a band forming gradient
            //! \param m The double value representing the meniscus
            //! \param b The double value representing the bottom
            //! \param band_loading The double value representing the band loading volume in mL
            //! \param comps The cosedimenting components of the buffer
            //! \param pathlen The double value representing the path length of the cell in cm
            //! \param angle The double value representing the angle of the cell in degree
            Band_Forming_Gradient(double m, double b, double band_loading,
                                  QList<US_CosedComponent> &comps, double pathlen,
                                  double angle);
            Band_Forming_Gradient( const US_Math_BF::Band_Forming_Gradient &bfg );
            Band_Forming_Gradient();

            //! \brief Copy the gradient's state; this object keeps its own lock
            Band_Forming_Gradient& operator=( const Band_Forming_Gradient& bfg );

            bool operator== (const Band_Forming_Gradient&) const;

            inline bool operator!= (const Band_Forming_Gradient& bfg) const {return !operator==(bfg);};
            //! \brief Calculate the eigenvalues
            bool get_eigenvalues( );

            //! \brief Set the decay exponent D20 * beta^2 * dtime beyond which modes are left out
            //!        (default 50, exp(-50) ~ 2e-22); infinity or a value <= 0 keeps all modes
            void                   set_mode_cutoff( double exponent )
            {
               mode_cutoff = exponent;
            }

            //! \brief The decay exponent beyond which modes are left out
            double get_mode_cutoff() const
            {
               return mode_cutoff;
            }

            //! \brief The number of modes the expansion sums at time t and temperature T
            //!        (that of the slowest diffusing gradient component)
            int     active_modes( double t, double T ) const;

            //! \brief True when this gradient has any contributing component (overlay, lower, or uniform poly increment)
            bool    needs_gradient() const;
            //! \brief True when any active gradient component has a non-zero spatial step (conc != 0)
            bool    needs_eigenvalues() const;

            void load_data( const US_DataIO::RawData* dens, const US_DataIO::RawData* visc, const US_DataIO::RawData* conc);

            bool save_data(const QString& folder, const QString& file_key, IUS_DB2* db);

            //! \brief Check if the band forming gradient is suitable for the simulation
            //! \param n_meniscus The double value representing the new meniscus
            //! \param n_bottom The double value representing the new bottom
            //! \param n_overlay_volume The double value representing the new overlay volume
            //! \param n_cp_pathlen The double value representing the new path length of the cell
            //! \param n_cp_angle The double value representing the new angle of the cell
            //! \param n_cosed_component The new cosedimenting components
            //! \param n_maxTime The maximum time for the simulation
            //! \return A boolean if the band forming gradient is suitable
            bool is_suitable(double n_meniscus,
                             double n_bottom,
                             double n_overlay_volume,
                             double n_cp_pathlen,
                             double n_cp_angle,
                             const QList<US_CosedComponent>& n_cosed_component,
                             int n_maxTime);

            QString readGradientDataFromDB(const QString& load_key, QString &dir, IUS_DB2 *db) const;

            Band_Forming_Gradient(const US_SimulationParameters& sim_params, US_DataIO::EditedData* editedData, US_Buffer* buffer);


            //! \brief Given an Vector of eigenvalues the norm is calculated for a given internal radius meniscus and
            //! the external radius bottom
            //! \param beta The double value representing the eigenvalue
            double norm(const double &beta);

            //! \brief Calculate the eigenfunction for a given eigenvalue beta, external radius bottom and position x
            //! (x<= bottom)
            //! \param beta The index of the eigenvalue in array
            //! \param x    The double value representing the position r inside the cell
            double eigenfunction(const int &beta, const double &x);

            //! \brief Calculate the equilibrium concentration of a cosedimenting component
            //! \param cosed_comp The cosedimenting component to calculate for
            double calc_eq_comp_conc( const US_CosedComponent &cosed_comp) const;

            //! \brief Calculate the concentration of a given cosedimenting component at a given radius and a given time
            //! \param x The double value representing the radial position
            //! \param t The double value representing the point of time
            //! \param temp The double value representing the current temperature
            //! \param cosed_comp The cosedimenting component to calculate for
            double calc_comp_conc(const double &x, const double &t,const double &temp, const US_CosedComponent &cosed_comp);

            //! \brief Calculate the density/viscosity of the band forming gradient at a given radius x and a given point
            //! at time t
            //! \param N The number of elements in the arrays
            //! \param x The pointer to start of radial position array
            //! \param t The double value representing the point of time
            //! \param T The double value representing the experimental temperature
            //! \param Dens The pointer to the start of the Density array
            //! \param Visc The pointer to the start of the Viscosity array
            //! \return boolean flag for the success of the adjustment
            bool calc_dens_visc(int N, const double* x, const double &t, const double& T, double* Dens, double* Visc);

            bool adjust_sd(const double &x, const double &t, double& s, double& d, const double& T, const double& vbar);

            //! \brief Calculate the density/viscosity of the band forming gradient at a given radius x and a given point
            //! at time t
            //! \param x The double value representing the position
            //! \param t The double value representing the point of time
            //! \param T The double value representing the experimental temperature
            //! \param dens The double value representing the output density at the position and time
            //! \param visc The double value representing the output viscosity at the position and time
            //! \param conc The double value representing the output concentration at the position and time
            //! \return boolean flag for the success of the adjustment
            bool calc_dens_visc(const double &x, const double &t, const double& T, double &dens, double &visc, double& conc);

            bool calculate_gradient(US_SimulationParameters sim_params, US_DataIO::RawData* editedData);

            //! \brief Calculate the density/viscosity of the band forming gradient at a given radius x and a given point
            //! at time t
            //! \param N The number of elements in the arrays
            //! \param x The pointer to start of radial position array
            //! \param t The double value representing the point of time
            //! \param temp The double value representing the current temperature
            //! \param DensCosed The pointer to the start of the Density array
            //! \param ViscCosed The pointer to the start of the Viscosity array
            void interpolateCCodiff(int N, const double *x, double t, const double temp, double *DensCosed, double *ViscCosed);

            //! \brief Calculate the density/viscosity of the band forming gradient at a given radius x and a given point
            //! at time t
            //! \param N The number of elements in the arrays
            //! \param x The pointer to start of radial position array
            //! \param t The double value representing the point of time
            //! \param temp The double value representing the current temperature
            //! \param DensCosed The pointer to the start of the Density array
            //! \param ViscCosed The pointer to the start of the Viscosity array
            //! \param ConcCosed The pointer to the start of the Concentration array
            void interpolateCCodiff(int N, const double *x, double t, const double temp, double *DensCosed, double *ViscCosed, double *ConcCosed);

            double dt;

         private:
            // Thread safety: one gradient may be shared by several threads (an
            //  ASTFVM solver per thread).  The object itself is only written by
            //  the constructors, get_eigenvalues() and calculate_gradient(),
            //  which run before it is shared (get_eigenvalues() also lazily,
            //  under a lock).  The caches below are per thread, keyed by
            //  cache_id, so concurrent lookups never write shared state.
            struct ThreadCache;
            //! This thread's cache for this gradient (one of a few per thread)
            ThreadCache& thread_cache() const;
            //! Unique per object and per set of eigenvalues: identifies the caches
            quint64 cache_id;
            //! Run get_eigenvalues() once, also when several threads ask at once
            void ensure_eigenvalues();
            //! Lock of ensure_eigenvalues(), one per object
            mutable std::shared_ptr<QMutex> eigen_mutex;
            //! Modes with D20 * beta^2 * dtime above this are left out
            double                          mode_cutoff;
            //! The number of modes of a component with d_coeff at diffusion time dtime
            int                             modes_for( double d_coeff, double dtime ) const;
            //! The largest modes_for() of the stepped gradient components at diffusion time dtime
            int                             modes_at( double dtime ) const;
            //! Temperature history of calculate_gradient(): times and diffusion times
            //!  S(t) = integral of diffusion_scale( T(t') ) dt' from 0 to t
            QVector<double> dtime_t;
            QVector<double> dtime_S;
            //! D(T) / D20 of a co-diffusing component: (T / 293.15) * eta_w(20) / eta_w(T),
            //!  both viscosities from US_Math2::water_properties(); 1 at 20 C
            static double diffusion_scale( double T );
            //! Diffusion time at t: the time at 20 C over which a component with D20
            //!  spreads as far as with D(T(t')) over [0, t].  From the temperature
            //!  history where there is one, otherwise at the constant T given.
            double diffusion_time( double t, double T ) const;
            QVector<double> eig_J1b; //!< J1(beta_i * bottom), one per eigenvalue
            QVector<double> eig_Y1b; //!< Y1(beta_i * bottom), one per eigenvalue
            double total_volume;
            double lower_volume;

            //! \brief The eigenfunction values of all eigenvalues at radius x, from the row cache
            const double* eigenfunction_row( double x ) const;

            //! \brief norm * overlay integral * exp(-D20 beta^2 dtime) for every gradient component
            //!        (rows of eigenvalues.size(), zero beyond the component's modes_for() and for
            //!        uniform components), cached per thread for the last dtime
            const double* decay_weights( double dtime ) const;

            //! \brief Gradient component ci: the upper_comps, followed by the lower_comps
            const US_CosedComponent&        gradient_comp( int ci ) const;

            //! \brief Concentration of a component at radius x in the initial, unmixed layers
            double                          initial_conc( const US_CosedComponent& comp, double x ) const;

            //! \brief Concentration of gradient component ci at (x, t)
            double comp_conc( int ci, double x, double t, double temp ) const;

            //! \brief The summed gradient-component contributions at (x, t, T): density and
            //!        viscosity increments (without the base buffer) and concentration
            std::array<double, 3>           component_sums( double x, double t, double T ) const;

            //! \brief calculate a bessel function of a given type for the input x
            //! \param bessel_type The string representing the type of the bessel function J0, J1, Y0, Y1
            //! \param x The double value representing the input value for the bessel function
            //! \return The double value representing the result of the bessel function
            static double bessel(const QString& bessel_type, double x);


            int     Nx;       // number of points in radial direction
            int     dbg_level;          // debug level

      };


      typedef std::function<double(const double &)> solver_func;


      static double bessel_J0(const double &);

      static double bessel_J1(const double &);

      static double bessel_Y0(const double &);

      static double bessel_Y1(const double &);

      //! \brief J0(x) and Y0(x) in one evaluation; Y0 is NaN for x <= 0
      static void                                   bessel_J0Y0( double x, double& j0, double& y0 );

      //! \brief J1(x) and Y1(x) in one evaluation; Y1 is NaN for x <= 0
      static void                                   bessel_J1Y1( double x, double& j1, double& y1 );

      //! \brief Given an x, the internal radius a and the external radius b, return the value of the function
      //! \param x    The double value x to calculate the function f(x)
      //! \param a    The double value representing the internal radius a from the cell (top)
      //! \param b    The double value representing the external radius b from the cell (bottom)
      static double                                 transcendental_equation( const double& x, const double& a, const double& b );
};

#endif
