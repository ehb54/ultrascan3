//! \file us_species_2d.h
//! \brief Per-species analysis of a 2DSA fit:  how much of the signal of each
//!        fitted species is absorbed by the fitted TI/RI noise.
#ifndef US_SPECIES_2D_H
#define US_SPECIES_2D_H

#include <QtCore>
#include <atomic>
#include <functional>
#include <memory>

#include "us_extern.h"
#include "us_sim_cache.h"
#include "us_solute.h"
#include "us_solve_sim.h"

//! \brief The fitted species of a fit (task) and what is needed to simulate
//!        each of them again
struct US_Species2DInput
{
      QVector<US_Solute>                    solutes;   //!< Species, with concs.
      int                                   noisf = 0; //!< Noise flag (1 TI, 2 RI)
      std::shared_ptr<US_SolveSim::DataSet> dset;      //!< Data and simulation
                                                       //!<  parameters of the fit
      std::weak_ptr<US_SimCache>            simcache;  //!< Simulation cache of
                                                       //!<  the fit (if alive)

      //! \brief True if a species analysis can be done with this input
      bool                                  isValid() const
      {
         return !solutes.isEmpty() && dset != nullptr;
      }
};

//! \brief Numbers for one species;  see US_Species2D::analyze()
struct US_Species2DStats
{
      bool   valid        = false; //!< Flag: unit simulation was available
      double conc         = 0.0;   //!< Concentration c of the species
      double cancel_pct   = 0.0;   //!< Noise-cancellable part of the signal, %
      double signal_rms   = 0.0;   //!< RMS of the full signal c*a
      double cancel_rms   = 0.0;   //!< RMS of the part the noise cancels
      double visible_rms  = 0.0;   //!< RMS of the part that affects the fit
      double ti_rms       = 0.0;   //!< RMS of the species' TI noise share
      double ri_rms       = 0.0;   //!< RMS of the species' RI noise share
      double ti_rel       = 0.0;   //!< ti_rms relative to the fitted TI RMS
      double ri_rel       = 0.0;   //!< ri_rms relative to the fitted RI RMS
      double rmsd_without = 0.0;   //!< RMSD with the species removed (no refit)
};

//! \brief Noise elimination of a 2DSA fit as US_SolveSim does it
//!
//! Data are scan-major (all points of scan 0, then of scan 1, ...).  Noise
//! flag bit 1 is time-invariant (TI) noise, bit 2 is radially-invariant (RI).
namespace US_Species2D
{
//! \brief Remove the noise means from x in place:  with RI noise subtract
//!  each scan's mean over radius, then with TI noise subtract each
//!  radial point's mean over the scans.
void   center( QVector<double>& x, int nscans, int npoints, int noisf );

//! \brief Split y into its RI share (per-scan mean, if RI is fitted)
//!  and TI share (per-radius mean of the rest, if TI is fitted).
void   noise_shares( const QVector<double>& y, int nscans, int npoints, int noisf, QVector<double>& ti, QVector<double>& ri );

//! \brief Percent of the energy of a unit simulation that the noise
//!  fit can cancel:  100 * ( 1 - |center(a)|^2 / |a|^2 ).  NaN if a is
//!  empty or zero.
double cancel_percent( const QVector<double>& a, int nscans, int npoints, int noisf );

//! \brief RMS of a vector (0 if empty)
double rms( const QVector<double>& x );

//! \brief Numbers of one species
//! \param a      Unit-concentration simulation (scan-major)
//! \param conc   Concentration of the species
//! \param resid  Residuals of the fit (data - simulation - noises)
//! \param ti_fit Fitted TI noise (empty if none)
//! \param ri_fit Fitted RI noise (empty if none)
US_Species2DStats analyze( const QVector<double>& a,
                           double                 conc,
                           const QVector<double>& resid,
                           const QVector<double>& ti_fit,
                           const QVector<double>& ri_fit,
                           int                    nscans,
                           int                    npoints,
                           int                    noisf );

//! \brief Unit-concentration simulation of one species on the data grid
//!  (scan-major; empty on failure, e.g. when the simulation is too small)
//! \param dset   Data set (the call changes it only like a fit does)
//! \param sol    The species (as in the fit's solute list)
//! \param thrn   Thread number (for debug output)
//! \param cache  Simulation cache to use (or nullptr)
//! \param active Optional receiver of the solver object while it runs
QVector<double>   unit_simulation( US_SolveSim::DataSet&               dset,
                                   const US_Solute&                    sol,
                                   int                                 thrn,
                                   US_SimCache*                        cache,
                                   std::function<void( US_SolveSim* )> active = nullptr );

//! \brief Short label for a task's Y attribute given solute_type
QString           y_attr_label( int solute_type );

//! \brief Value of a solute's Y attribute given solute_type
double            y_attr_value( const US_Solute& sol, int solute_type );
}

//! \brief Thread that simulates species of a fit one by one (in parallel
//!        sub-threads) and finds their noise-cancellable percents
class US_SpeciesSim2D : public QThread
{
      Q_OBJECT

   public:
      //! \param dset    Data set of the fit (copied)
      //! \param solutes Species to simulate
      //! \param noisf   Noise flag of the fit
      //! \param keep    Flag: keep the unit simulations (else only percents)
      //! \param cache   Simulation cache to use (or null)
      //! \param parent  Parent object
      US_SpeciesSim2D( const US_SolveSim::DataSet&  dset,
                       const QVector<US_Solute>&    solutes,
                       int                          noisf,
                       bool                         keep,
                       std::shared_ptr<US_SimCache> cache,
                       QObject*                     parent = nullptr );

      //! \brief Destructor aborts and waits for the thread
      ~US_SpeciesSim2D() override;

      //! \brief Ask the thread to finish as soon as possible
      void                   request_abort();

      //! \brief Percent noise-cancellable, per species (NaN if not available)
      const QVector<double>& cancel_pct() const
      {
         return pcts;
      }

      //! \brief Unit simulations, per species (empty ones if not available
      //!  or not kept)
      const QVector<QVector<double>>& columns() const
      {
         return cols;
      }

      //! \brief Data scans count
      int scans() const
      {
         return nscans;
      }

      //! \brief Data radial points count
      int points() const
      {
         return npoints;
      }

      //! \brief True if the thread ended without an abort request
      bool completed() const
      {
         return !aborted.load();
      }

   signals:
      //! \brief Species done so far, of the total
      void progress( int, int );

   protected:
      void run() override;

   private:
      US_SolveSim::DataSet         dataset;
      QVector<US_Solute>           sols;
      int                          noisf;
      bool                         keepcols;
      std::shared_ptr<US_SimCache> simcache;
      int                          nscans;
      int                          npoints;
      QVector<double>              pcts;
      QVector<QVector<double>>     cols;
      std::atomic<bool>            aborted;
      QMutex                       actmutex;
      QList<US_SolveSim*>          actives;
};

#endif
