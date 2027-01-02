//! \file test_us_2dsa_process.cpp
//! \brief Meniscus-scan models of US_2dsaProcess against separate fits.
//!
//! A meniscus scan fits one model per meniscus value, and requeue_tasks()
//! sets up every model after the first.  Each model must equal a separate fit
//! at its meniscus value, bit for bit, since the fits run in one thread.  The
//! data are simulated as test/mpi_analysis/us_mpi_testdata.cpp simulates them,
//! with time- and radially-invariant noise added.  The fits refine iteratively
//! and fit both noises, so a model that inherits the previous model's
//! refinement records, noise setting or task size limit differs.  Every model
//! must also start from the progress estimate that the first started from.

#include <QCoreApplication>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>
#include <cmath>
#include <cstring>

#include "us3_gui_test_main.h"
#include "us_2dsa_process.h"
#include "us_astfem_math.h"
#include "us_astfem_rsa.h"
#include "us_dataIO.h"
#include "us_lamm_astfvm.h"
#include "us_math2.h"
#include "us_model.h"
#include "us_noise.h"
#include "us_settings.h"
#include "us_simparms.h"
#include "us_solve_sim.h"
#include "us_util.h"

namespace
{
// Experiment and sample as in test/mpi_analysis/us_mpi_testdata.cpp, with
//  fewer scans and radial points
const double kRpm        = 60000.0;
const double kAccelRate  = 400.0; // rpm per second
const double kMeniscus   = 5.90;  // meniscus of the simulation
const double kEditMenis  = 5.905; // meniscus of the edit, the scan's center
const double kCpBottom   = 7.20;
const double kStretch0   = 0.0;
const double kStretch1   = 1.0e-12;
const double kDensity    = 0.998234;
const double kViscosity  = 1.001940;
const double kVbar20     = 0.72;
const double kRadiusLo   = 5.95;
const double kRadiusHi   = 7.15;
const double kRadiusStep = 0.012;
const int    kScans      = 12;
const double kSigma      = 0.004; // random noise
const double kTiAmp      = 0.02;  // time-invariant noise amplitude
const double kRiAmp      = 0.01;  // radially-invariant noise amplitude
const uint   kSeed       = 4242;

// Fit:  a 24 x 24 grid, up to three refinement iterations, both noises
const double kSLow        = 1.0;
const double kSHigh       = 10.0;
const double kKLow        = 1.0;
const double kKHigh       = 4.0;
const int    kGridS       = 24;
const int    kGridK       = 24;
const int    kMaxIters    = 3;
const int    kNoise       = 3; // time- and radially-invariant
const int    kMeniscusPts = 3;
const double kMeniscusRng = 0.03;
const int    kFitTimeout  = 600000; // ms

// What a fit returned for one of its models
struct FitModel
{
      QString            rounds; // refinement iterations
      US_Model           model;
      US_Noise           ti_noise;
      US_Noise           ri_noise;
      US_DataIO::RawData residuals;
};

// A fit's models, and the progress estimate each model started from
struct FitRun
{
      QList<FitModel> models;
      QList<int>      estimates;
};

double stretched_bottom()
{
   double stretch[2] = { kStretch0, kStretch1 };
   return US_AstfemMath::calc_bottom( kRpm, kCpBottom, stretch );
}

US_DataIO::RawData skeleton()
{
   US_DataIO::RawData raw;
   memcpy( raw.type, "RI", 2 );
   raw.cell        = 1;
   raw.channel     = 'A';
   raw.description = "2DSA process test data";
   US_Util::uuid_parse( "00000000-0000-4000-8000-000000002d5a", (uchar*) raw.rawGUID );

   const int npoints = qRound( ( kRadiusHi - kRadiusLo ) / kRadiusStep ) + 1;
   for ( int rr = 0; rr < npoints; rr++ )
   {
      raw.xvalues << kRadiusLo + rr * kRadiusStep;
   }

   const double omega = kRpm * M_PI / 30.0;
   const double t_acc = kRpm / kAccelRate;
   for ( int ss = 0; ss < kScans; ss++ )
   {
      US_DataIO::Scan scan;
      scan.temperature  = 20.0;
      scan.rpm          = kRpm;
      scan.seconds      = 600.0 + 480.0 * ss;
      scan.omega2t      = omega * omega * ( scan.seconds - 2.0 * t_acc / 3.0 );
      scan.wavelength   = 260.0;
      scan.plateau      = 0.0;
      scan.delta_r      = kRadiusStep;
      scan.nz_stddev    = false;
      scan.interpolated = QByteArray( ( npoints + 7 ) / 8, '\0' );
      scan.rvalues.fill( 0.0, npoints );
      raw.scanData << scan;
   }

   return raw;
}

// Builds the dataset as US_2dsa::prep_fit_dataset() does, from data files
//  written and loaded as us_mpi_testdata writes them and us_2dsa loads them
QString make_dataset( const QString& work, US_SolveSim::DataSet& dset )
{
   const QString         runID    = "test2dsa";
   const QString         aucname  = runID + ".RI.1.A.260.auc";
   const QString         editname = runID + ".e1.RI.1.A.260.xml";
   US_DataIO::RawData    raw      = skeleton();

   US_DataIO::EditValues ev;
   ev.expType    = "Velocity";
   ev.runID      = runID;
   ev.cell       = "1";
   ev.channel    = "A";
   ev.wavelength = "260";
   ev.editGUID   = "00000000-0000-4000-8000-000000002d5b";
   ev.dataGUID   = US_Util::uuid_unparse( (uchar*) raw.rawGUID );
   ev.meniscus   = kEditMenis;
   ev.bottom     = stretched_bottom();
   ev.rangeLeft  = 6.0;
   ev.rangeRight = 7.1;
   ev.plateau    = 7.0;
   ev.baseline   = 7.12;
   ev.ODlimit    = 1.5;

   US_DataIO::EditedData edata;
   if ( US_DataIO::writeRawData( work + "/" + aucname, raw ) != US_DataIO::OK ||
        US_DataIO::writeEdits( work + "/" + editname, ev ) != US_DataIO::OK ||
        US_DataIO::loadData( work, editname, edata ) != US_DataIO::OK )
   {
      return "cannot write or load the data files";
   }

   US_SimulationParameters sp;
   sp.initFromData( nullptr, edata, true );
   sp.rotorcoeffs[0]  = kStretch0;
   sp.rotorcoeffs[1]  = kStretch1;
   sp.bottom_position = kCpBottom;
   sp.bottom          = ( edata.bottom > 0.0 ) ? edata.bottom : stretched_bottom();
   sp.band_forming    = false;
   US_DataIO::RawData sdat;
   US_AstfemMath::initSimData( sdat, edata, 0.0 );
   if ( US_AstfemMath::timestate_from_speedsteps( sp, sdat ) < 0 )
   {
      return "cannot make the timestate";
   }
   sp.speedstepsFromSSprof();

   const double           avtemp = edata.average_temperature();
   US_Math2::SolutionData sd;
   sd.density   = kDensity;
   sd.viscosity = kViscosity;
   sd.manual    = false;
   sd.vbar20    = kVbar20;
   sd.vbar      = kVbar20;
   US_Math2::data_correction( avtemp, sd );

   // Three species (s 20,W, f/f0, signal), simulated in experiment space
   const double species[3][3] = { { 2.5, 1.25, 0.25 }, { 4.5, 1.6, 0.40 }, { 7.0, 2.1, 0.30 } };
   US_Model     model;
   for ( int ii = 0; ii < 3; ii++ )
   {
      US_Model::SimulationComponent comp;
      comp.s                    = species[ii][0] * 1.0e-13;
      comp.f_f0                 = species[ii][1];
      comp.vbar20               = kVbar20;
      comp.signal_concentration = species[ii][2];
      model.components << comp;
   }
   model.update_coefficients();
   for ( int ii = 0; ii < model.components.size(); ii++ )
   {
      model.components[ii].s /= sd.s20w_correction;
      model.components[ii].D /= sd.D20w_correction;
   }

   US_SimulationParameters sp_true = sp;
   sp_true.meniscus                = kMeniscus;
   US_DataIO::RawData simdat;
   US_AstfemMath::initSimData( simdat, edata, 0.0 );
   US_Astfem_RSA astfem( model, sp_true );
   astfem.calculate( simdat );

   // Data = simulation + random noise + time- and radially-invariant noise
   US_Math2::randomize( kSeed );
   for ( int ss = 0; ss < edata.scanCount(); ss++ )
   {
      const double rinoi = kRiAmp * ( (double) ( ( ss * 7 ) % 11 ) - 5.0 ) / 5.0;
      for ( int rr = 0; rr < edata.pointCount(); rr++ )
      {
         const double rad   = edata.radius( rr );
         const double tinoi = kTiAmp * ( 0.5 + 0.5 * sin( 2.0 * M_PI * ( rad - 6.0 ) / 0.37 ) );
         edata.setValue( ss, rr, simdat.value( ss, rr ) + tinoi + rinoi + US_Math2::box_muller( 0.0, kSigma ) );
      }
   }

   dset.requestID          = "test";
   dset.run_data           = edata;
   dset.simparams          = sp;
   dset.viscosity          = kViscosity;
   dset.density            = kDensity;
   dset.solution_rec.buffer.density   = kDensity;
   dset.solution_rec.buffer.viscosity = kViscosity;
   dset.solution_rec.buffer.manual    = false;
   dset.compress           = 0.0;
   dset.temperature        = avtemp;
   dset.vbar20             = kVbar20;
   dset.vbartb             = kVbar20;
   dset.s20w_correction    = sd.s20w_correction;
   dset.D20w_correction    = sd.D20w_correction;
   dset.rotor_stretch[0]   = kStretch0;
   dset.rotor_stretch[1]   = kStretch1;
   dset.centerpiece_bottom = kCpBottom;
   dset.zcoeffs[0]         = 0.0;
   dset.zcoeffs[1]         = 0.0;
   dset.zcoeffs[2]         = 0.0;
   dset.zcoeffs[3]         = 0.0;
   dset.solute_type        = 0;
   dset.manual             = false;
   return QString();
}

// Runs a fit in one thread, a meniscus scan or a separate fit at a given
//  meniscus value, and returns its models in order (none if it failed)
FitRun run_fit( const US_SolveSim::DataSet& base, bool scan, double meniscus = 0.0 )
{
   US_SolveSim::DataSet dset = base;
   if ( !scan )
   {
      dset.run_data.meniscus  = meniscus;
      dset.simparams.meniscus = meniscus;
   }
   QList<US_SolveSim::DataSet*> dsets;
   dsets << &dset;

   FitRun         run;
   US_2dsaProcess proc( dsets );
   QEventLoop     loop;
   bool           done        = false;
   bool           model_start = true;

   // Stage 0 ends a refinement iteration, 1 a scan model before the last,
   //  9 the fit;  anything else stops it
   QObject::connect( &proc,
                     &US_2dsaProcess::process_complete,
                     &loop,
                     [&]( int stage )
                     {
                        if ( stage == 1 || stage == 9 )
                        {
                           FitModel               fm;
                           US_DataIO::RawData     sim;
                           QMap<QString, QString> values;
                           proc.get_results( &sim, &fm.residuals, &fm.model, &fm.ti_noise, &fm.ri_noise );
                           proc.get_values( values );
                           fm.rounds = values["rf_iteration"];
                           run.models << fm;
                           model_start = true;
                        }
                        if ( stage != 0 && stage != 1 )
                        {
                           done = ( stage == 9 );
                           loop.quit();
                        }
                     } );

   // A model's first progress report gives the estimate it starts from
   QObject::connect( &proc,
                     &US_2dsaProcess::stage_complete,
                     &loop,
                     [&]( int, int total )
                     {
                        if ( model_start )
                        {
                           run.estimates << total;
                           model_start = false;
                        }
                     } );

   int nss = kGridS;
   int nks = kGridK;
   int ngr = US_Math2::best_grid_reps( nss, nks );
   proc.set_iters( kMaxIters, 0, scan ? kMeniscusPts : 0, 1.0e-12, kMeniscusRng, 0.0, ngr, scan ? 1 : 0 );
   proc.start_fit( kSLow, kSHigh, nss, kKLow, kKHigh, nks, ngr, 1, kNoise );
   QTimer::singleShot( kFitTimeout, &loop, &QEventLoop::quit );
   loop.exec();

   if ( !done )
   { // Timed out or stopped:  end any work before the processor goes
      proc.stop_fit();
      run.models.clear();
   }
   return run;
}

// The first difference between two models, or an empty string
QString difference( const FitModel& aa, const FitModel& bb )
{
   if ( aa.rounds != bb.rounds )
   {
      return QString( "refinement iterations %1 vs %2" ).arg( aa.rounds, bb.rounds );
   }

   const QVector<US_Model::SimulationComponent>& ca = aa.model.components;
   const QVector<US_Model::SimulationComponent>& cb = bb.model.components;
   if ( ca.size() != cb.size() )
   {
      return QString( "%1 vs %2 solutes" ).arg( ca.size() ).arg( cb.size() );
   }
   for ( int cc = 0; cc < ca.size(); cc++ )
   {
      if ( ca[cc].s != cb[cc].s || ca[cc].D != cb[cc].D || ca[cc].f_f0 != cb[cc].f_f0 ||
           ca[cc].signal_concentration != cb[cc].signal_concentration )
      {
         return QString( "solute %1: s %2 vs %3, f/f0 %4 vs %5, signal %6 vs %7" )
            .arg( cc + 1 )
            .arg( ca[cc].s, 0, 'g', 17 )
            .arg( cb[cc].s, 0, 'g', 17 )
            .arg( ca[cc].f_f0, 0, 'g', 17 )
            .arg( cb[cc].f_f0, 0, 'g', 17 )
            .arg( ca[cc].signal_concentration, 0, 'g', 17 )
            .arg( cb[cc].signal_concentration, 0, 'g', 17 );
      }
   }

   if ( aa.ti_noise.values != bb.ti_noise.values )
   {
      return "time-invariant noise";
   }
   if ( aa.ri_noise.values != bb.ri_noise.values )
   {
      return "radially-invariant noise";
   }

   if ( aa.residuals.scanData.size() != bb.residuals.scanData.size() )
   {
      return "residual scan count";
   }
   for ( int ss = 0; ss < aa.residuals.scanData.size(); ss++ )
   {
      if ( aa.residuals.scanData[ss].rvalues != bb.residuals.scanData[ss].rvalues )
      {
         return QString( "residuals of scan %1" ).arg( ss + 1 );
      }
   }

   return QString();
}
} // namespace

class US_2dsaProcessTest : public QObject
{
      Q_OBJECT

   private slots:
      // The data, and the meniscus scan that both tests check
      void initTestCase()
      {
         QVERIFY( work.isValid() );
         const QString error = make_dataset( work.path(), base );
         QVERIFY2( error.isEmpty(), qPrintable( error ) );

         scan = run_fit( base, true );
         QCOMPARE( (int) scan.models.size(), kMeniscusPts );
      }

      // Each model's first iteration runs the same subgrids, so every model
      //  starts from the progress estimate of the first
      void scanModelsStartFromTheSameEstimate()
      {
         QCOMPARE( (int) scan.estimates.size(), kMeniscusPts );
         for ( int mm = 1; mm < kMeniscusPts; mm++ )
         {
            QCOMPARE( scan.estimates[mm], scan.estimates[0] );
         }
      }

      // Every model of the scan is the separate fit at its meniscus value
      void scanModelsEqualSeparateFits()
      {
         const double bmenis   = base.run_data.meniscus;
         const double mendelta = kMeniscusRng / (double) ( kMeniscusPts - 1 );
         for ( int mm = 0; mm < kMeniscusPts; mm++ )
         {
            // The meniscus value as US_2dsaProcess computes it for the scan
            const double menis  = ( bmenis - kMeniscusRng * 0.5 ) + ( (double) mm * mendelta );
            const FitRun single = run_fit( base, false, menis );
            QCOMPARE( (int) single.models.size(), 1 );

            // Both noises were fitted, and refinement iterated
            const FitModel& fit = single.models[0];
            QVERIFY( !fit.ti_noise.values.isEmpty() );
            QVERIFY( !fit.ri_noise.values.isEmpty() );
            QVERIFY( fit.rounds.toInt() >= 2 );

            const QString diff = difference( scan.models[mm], fit );
            QVERIFY2( diff.isEmpty(),
                      qPrintable( QString( "scan model %1 (meniscus %2) differs from the separate fit: %3" )
                                     .arg( mm + 1 )
                                     .arg( menis, 0, 'f', 5 )
                                     .arg( diff ) ) );
         }
      }

      // ASTFVM co-sedimenting + co-diffusing buffer components are shared cleanly
      // through US_2dsaProcess -> WorkerThread2D -> US_SolveSim and keep 20,W units
      void astfvmCosedimentingFitAndReset()
      {
         US_SolveSim::DataSet dset   = base;
         dset.simparams.meshType     = US_SimulationParameters::ASTFVM;
         dset.simparams.gridType     = US_SimulationParameters::MOVING;
         dset.simparams.simpoints    = 100;
         dset.simparams.band_forming = true;
         dset.simparams.band_volume  = 0.015;
         dset.simparams.cp_pathlen   = 1.2;
         dset.simparams.cp_angle     = 2.5;
         dset.s20w_correction        = 1.25;
         dset.D20w_correction        = 0.85;

         // Sedimenting buffer component (exercises CosedData cache with non-empty GUID)
         US_CosedComponent sedComp;
         sedComp.GUID          = "00000000-0000-4000-8000-00000000c05e";
         sedComp.name          = "TestSalt";
         sedComp.s_coeff       = 2.0e-13;
         sedComp.d_coeff       = 1.0e-6;
         sedComp.vbar          = 0.50;
         sedComp.conc          = 0.5;
         sedComp.dens_coeff[0] = kDensity;
         sedComp.dens_coeff[2] = 0.04;
         sedComp.visc_coeff[0] = kViscosity;
         sedComp.visc_coeff[2] = 0.05;

         // Diffusing overlay buffer component (exercises Band_Forming_Gradient)
         US_CosedComponent diffComp;
         diffComp.name          = "OverlayGlycerol";
         diffComp.s_coeff       = 0.0;
         diffComp.d_coeff       = 1.2e-5;
         diffComp.vbar          = 0.70;
         diffComp.conc          = 0.15;
         diffComp.overlaying    = true;
         diffComp.dens_coeff[2] = 0.02;
         diffComp.visc_coeff[2] = 0.03;

         dset.solution_rec.buffer.cosed_component.clear();
         dset.solution_rec.buffer.cosed_component << sedComp << diffComp;

         // Simulate ground-truth signal in 20,W units using US_LammAstfvm
         US_Model                      truthModel;
         US_Model::SimulationComponent truthComp;
         truthComp.s                    = 4.5e-13;
         truthComp.f_f0                 = 1.5;
         truthComp.vbar20               = kVbar20;
         truthComp.signal_concentration = 0.5;
         truthModel.components << truthComp;
         truthModel.update_coefficients();

         US_DataIO::RawData simdat;
         US_AstfemMath::initSimData( simdat, dset.run_data, 0.0 );
         US_LammAstfvm astfvm( truthModel, dset.simparams );
         astfvm.set_buffer( dset.solution_rec.buffer, nullptr, nullptr );
         QCOMPARE( astfvm.calculate( simdat ), 0 );

         for ( int ss = 0; ss < dset.run_data.scanCount(); ss++ )
         {
            for ( int rr = 0; rr < dset.run_data.pointCount(); rr++ )
            {
               dset.run_data.setValue( ss, rr, simdat.value( ss, rr ) );
            }
         }

         QList<US_SolveSim::DataSet*> dsets;
         dsets << &dset;

         US_2dsaProcess proc( dsets );
         QEventLoop     loop;
         bool           done = false;
         FitModel       astfvmFit;
         QObject::connect( &proc,
                           &US_2dsaProcess::process_complete,
                           &loop,
                           [&]( int stage )
                           {
                              if ( stage == 9 )
                              {
                                 US_DataIO::RawData simOut;
                                 proc.get_results(
                                    &simOut, &astfvmFit.residuals, &astfvmFit.model, &astfvmFit.ti_noise, &astfvmFit.ri_noise );
                                 done = true;
                                 loop.quit();
                              }
                           } );

         proc.set_iters( 1, 0, 0, 1.0e-12, 0.0, 0.0, 1, 0 );
         proc.start_fit( 2.0, 7.0, 6, 1.2, 1.8, 3, 1, 2, 0 );
         QTimer::singleShot( kFitTimeout, &loop, &QEventLoop::quit );
         loop.exec();

         if ( !done )
         {
            proc.stop_fit();
            QFAIL( "ASTFVM co-sedimenting fit did not complete" );
         }

         QVERIFY( !astfvmFit.model.components.isEmpty() );
         double totalConc = 0.0;
         double weightedS = 0.0;
         for ( const auto& comp : astfvmFit.model.components )
         {
            QVERIFY( comp.s >= 1.5e-13 && comp.s <= 8.0e-13 );
            totalConc += comp.signal_concentration;
            weightedS += comp.s * comp.signal_concentration;
         }
         QVERIFY( totalConc > 0.1 );
         const double meanS20w = weightedS / totalConc;
         QVERIFY2( qAbs( meanS20w - 4.5e-13 ) < 1.0e-13,
                   qPrintable( QString( "Expected weighted s20,W near 4.5e-13, got %1" ).arg( meanS20w ) ) );

         double vari = 0.0;
         int    npts = 0;
         for ( int ss = 0; ss < astfvmFit.residuals.scanCount(); ss++ )
         {
            for ( int rr = 0; rr < astfvmFit.residuals.pointCount(); rr++ )
            {
               const double rv = astfvmFit.residuals.value( ss, rr );
               vari += rv * rv;
               npts++;
            }
         }
         vari /= static_cast<double>( qMax( 1, npts ) );
         QVERIFY2( vari < 1.0e-3, qPrintable( QString( "Expected low ASTFVM residual variance, got %1" ).arg( vari ) ) );

         // Switching to non-cosed ASTFEM via clear_data() + start_fit() resets gradient state cleanly
         proc.clear_data();
         dset.solution_rec.buffer.cosed_component.clear();
         dset.simparams.meshType     = US_SimulationParameters::ASTFEM;
         dset.simparams.band_forming = false;
         dset.s20w_correction        = base.s20w_correction;
         dset.D20w_correction        = base.D20w_correction;

         // Empty/non-cosed calculate_cosedimenting_component() guard is safe
         proc.calculate_cosedimenting_component();

         bool     resetDone = false;
         FitModel astfemFit;
         proc.disconnect();
         QObject::connect( &proc,
                           &US_2dsaProcess::process_complete,
                           &loop,
                           [&]( int stage )
                           {
                              if ( stage == 9 )
                              {
                                 US_DataIO::RawData simOut;
                                 proc.get_results(
                                    &simOut, &astfemFit.residuals, &astfemFit.model, &astfemFit.ti_noise, &astfemFit.ri_noise );
                                 resetDone = true;
                                 loop.quit();
                              }
                           } );

         proc.set_iters( 1, 0, 0, 1.0e-12, 0.0, 0.0, 1, 0 );
         proc.start_fit( 2.0, 7.0, 4, 1.2, 1.8, 2, 1, 1, 0 );
         QTimer::singleShot( kFitTimeout, &loop, &QEventLoop::quit );
         loop.exec();

         if ( !resetDone )
         {
            proc.stop_fit();
            QFAIL( "Post-reset ASTFEM fit did not complete" );
         }
         QVERIFY( !astfemFit.model.components.isEmpty() );
      }

      // The co-sedimenting data and the gradient the process shares are the ones the solver call
      // of a worker accepts, so no worker recomputes them
      void sharedCosedDataFitsTheSolverCall_data()
      {
         QTest::addColumn<bool>( "bandForming" );
         QTest::addColumn<int>( "kind" );
         const char* const kinds[] = { "mixed", "stepped", "offsetOnly", "manual" };
         for ( int kk = 0; kk < 4; kk++ )
         {
            QTest::newRow( qPrintable( QString( "%1-bandForming" ).arg( kinds[kk] ) ) ) << true << kk;
            QTest::newRow( qPrintable( QString( "%1-noBand" ).arg( kinds[kk] ) ) ) << false << kk;
         }
      }

      void sharedCosedDataFitsTheSolverCall()
      {
         QFETCH( bool, bandForming );
         QFETCH( int, kind );

         US_SolveSim::DataSet dset   = base;
         dset.simparams.meshType     = US_SimulationParameters::ASTFVM;
         dset.simparams.gridType     = US_SimulationParameters::MOVING;
         dset.simparams.simpoints    = 100;
         dset.simparams.band_forming = bandForming;
         dset.simparams.band_volume  = 0.015;
         dset.simparams.cp_pathlen   = 1.2;
         dset.simparams.cp_angle     = 2.5;

         US_CosedComponent sedComp;
         sedComp.GUID          = "00000000-0000-4000-8000-00000000c05e";
         sedComp.name          = "TestSalt";
         sedComp.s_coeff       = 2.0e-13;
         sedComp.d_coeff       = 1.0e-6;
         sedComp.vbar          = 0.50;
         sedComp.conc          = 0.5;
         sedComp.dens_coeff[0] = kDensity;
         sedComp.dens_coeff[2] = 0.04;
         sedComp.visc_coeff[0] = kViscosity;
         sedComp.visc_coeff[2] = 0.05;

         US_CosedComponent diffComp;
         diffComp.name          = "OverlayGlycerol";
         diffComp.d_coeff       = 1.2e-5;
         diffComp.vbar          = 0.70;
         diffComp.conc          = 0.15;
         diffComp.overlaying    = true;
         diffComp.dens_coeff[2] = 0.02;
         diffComp.visc_coeff[2] = 0.03;

         dset.solution_rec.buffer.cosed_component.clear();
         switch ( kind )
         {
            case 0: // sedimenting and diffusing components
               dset.solution_rec.buffer.cosed_component << sedComp << diffComp;
               break;
            case 1: // sedimenting component stepping between the layers
               sedComp.concentration_offset = 0.3;
               sedComp.conc                 = 0.2;
               sedComp.overlaying           = true;
               dset.solution_rec.buffer.cosed_component << sedComp << diffComp;
               break;
            case 2: // sedimenting component of equal concentration in both layers
               sedComp.concentration_offset = 0.4;
               sedComp.conc                 = 0.0;
               dset.solution_rec.buffer.cosed_component << sedComp;
               break;
            default: // manually entered buffer
               dset.solution_rec.buffer.manual = true;
               dset.solution_rec.buffer.cosed_component << sedComp << diffComp;
               break;
         }

         QList<US_SolveSim::DataSet*> dsets;
         dsets << &dset;
         US_2dsaProcess proc( dsets );
         proc.calculate_cosedimenting_component();
         QVERIFY2( proc.lastError().isEmpty(), qPrintable( proc.lastError() ) );

         // What the solver of a worker checks: its simulation parameters and buffer
         const US_SimulationParameters&  sp = dset.simparams;
         const US_Buffer&                bf = dset.solution_rec.buffer;
         const double                    te = dset.run_data.scanData.constLast().seconds;

         const US_LammAstfvm::CosedData* csd = proc.cosed_data();
         US3_QVERIFY( csd != nullptr );
         QVERIFY( csd->is_suitable( sp, bf, te ) );

         // The component is simulated with its full concentration, offset included
         if ( kind == 1 || kind == 2 )
         {
            QCOMPARE( csd->model.components.size(), 1 );
            QCOMPARE( csd->model.components[0].molar_concentration, kind == 1 ? 0.5 : 0.4 );
         }

         US_Math_BF::Band_Forming_Gradient* bfg  = proc.band_gradient();
         const US_Math_BF::CosedPartition   part = US_Math_BF::partition_cosed_components( bf.cosed_component );
         if ( part.needs_codiff() )
         {
            US3_QVERIFY( bfg != nullptr );
            QVERIFY( bfg->cosed_component == bf.cosed_component );
            QVERIFY( bfg->is_suitable( sp.meniscus,
                                       sp.bottom,
                                       sp.band_forming ? sp.band_volume : 0.0,
                                       sp.cp_pathlen,
                                       sp.cp_angle,
                                       bf.cosed_component,
                                       0 ) );
         }
      }

      // Non-cosed ASTFVM fits expect experimental-space (s, D) just like ASTFEM
      // and must still convert 20,W <-> experimental space in non-water buffers.
      void astfvmNonCosedBufferMatchesAstfemS20w()
      {
         US_SolveSim::DataSet dset          = base;
         const double         bufDensity    = 1.02;
         const double         bufViscosity  = 1.30;
         dset.density                       = bufDensity;
         dset.viscosity                     = bufViscosity;
         dset.solution_rec.buffer.density   = bufDensity;
         dset.solution_rec.buffer.viscosity = bufViscosity;
         dset.solution_rec.buffer.manual    = true;
         dset.solution_rec.buffer.cosed_component.clear();
         dset.manual = true;

         US_Math2::SolutionData sd;
         sd.density   = bufDensity;
         sd.viscosity = bufViscosity;
         sd.manual    = true;
         sd.vbar20    = kVbar20;
         sd.vbar      = US_Math2::adjust_vbar20( kVbar20, dset.temperature );
         US_Math2::data_correction( dset.temperature, sd );
         dset.s20w_correction = sd.s20w_correction;
         dset.D20w_correction = sd.D20w_correction;
         QVERIFY( qAbs( dset.s20w_correction - 1.0 ) > 0.2 );

         // Ground-truth single species at s20,W = 5.0 S simulated with ASTFEM in exp space
         US_Model                      truthModel;
         US_Model::SimulationComponent truthComp;
         truthComp.s                    = 5.0e-13;
         truthComp.f_f0                 = 1.5;
         truthComp.vbar20               = kVbar20;
         truthComp.signal_concentration = 0.6;
         truthModel.components << truthComp;
         truthModel.update_coefficients();
         truthModel.components[0].s /= sd.s20w_correction;
         truthModel.components[0].D /= sd.D20w_correction;

         US_DataIO::RawData simdat;
         US_AstfemMath::initSimData( simdat, dset.run_data, 0.0 );
         dset.simparams.meshType = US_SimulationParameters::ASTFEM;
         dset.simparams.gridType = US_SimulationParameters::MOVING;
         US_Astfem_RSA astfem( truthModel, dset.simparams );
         QCOMPARE( astfem.calculate( simdat ), 0 );

         for ( int ss = 0; ss < dset.run_data.scanCount(); ss++ )
         {
            for ( int rr = 0; rr < dset.run_data.pointCount(); rr++ )
            {
               dset.run_data.setValue( ss, rr, simdat.value( ss, rr ) );
            }
         }

         auto weightedMeanS = []( const US_Model& mdl )
         {
            double totC = 0.0;
            double sumS = 0.0;
            for ( const auto& comp : mdl.components )
            {
               totC += comp.signal_concentration;
               sumS += comp.s * comp.signal_concentration;
            }
            return ( totC > 0.0 ) ? ( sumS / totC ) : 0.0;
         };

         dset.simparams.meshType = US_SimulationParameters::ASTFEM;
         const FitRun femRun     = run_fit( dset, false, dset.run_data.meniscus );
         QCOMPARE( femRun.models.size(), 1 );

         dset.simparams.meshType = US_SimulationParameters::ASTFVM;
         dset.simparams.gridType = US_SimulationParameters::MOVING;
         const FitRun fvmRun     = run_fit( dset, false, dset.run_data.meniscus );
         QCOMPARE( fvmRun.models.size(), 1 );

         const double femMeanS = weightedMeanS( femRun.models[0].model );
         const double fvmMeanS = weightedMeanS( fvmRun.models[0].model );
         QVERIFY2( qAbs( femMeanS - 5.0e-13 ) < 0.6e-13,
                   qPrintable( QString( "Expected ASTFEM mean s20,W near 5.0e-13, got %1" ).arg( femMeanS ) ) );
         QVERIFY2( qAbs( fvmMeanS - 5.0e-13 ) < 0.6e-13,
                   qPrintable( QString( "Expected ASTFVM mean s20,W near 5.0e-13, got %1" ).arg( fvmMeanS ) ) );
         QVERIFY2( qAbs( fvmMeanS - femMeanS ) < 0.5e-13,
                   qPrintable( QString( "Non-cosed ASTFVM (%1) disagreed with ASTFEM (%2)" ).arg( fvmMeanS ).arg( femMeanS ) ) );
      }

      // start_fit() must enforce ASTFVM + MOVING when cosed_component is non-empty,
      // even if caller passed ASTFEM + FIXED.
      void startFitEnforcesAstfvmAndMovingForCosedBuffer()
      {
         US_SolveSim::DataSet dset   = base;
         dset.simparams.meshType     = US_SimulationParameters::ASTFEM;
         dset.simparams.gridType     = US_SimulationParameters::FIXED;
         dset.simparams.simpoints    = 80;
         dset.simparams.band_forming = true;
         dset.simparams.band_volume  = 0.015;
         dset.simparams.cp_pathlen   = 1.2;
         dset.simparams.cp_angle     = 2.5;

         US_CosedComponent diffComp;
         diffComp.name          = "OverlayGlycerol";
         diffComp.s_coeff       = 0.0;
         diffComp.d_coeff       = 1.2e-5;
         diffComp.vbar          = 0.70;
         diffComp.conc          = 0.15;
         diffComp.overlaying    = true;
         diffComp.dens_coeff[2] = 0.02;
         diffComp.visc_coeff[2] = 0.03;
         dset.solution_rec.buffer.cosed_component << diffComp;

         QList<US_SolveSim::DataSet*> dsets{ &dset };
         US_2dsaProcess               proc( dsets );
         QEventLoop                   loop;
         int                          finalStage = -1;
         QObject::connect( &proc,
                           &US_2dsaProcess::process_complete,
                           &loop,
                           [&]( int stage )
                           {
                              if ( stage == 9 || stage == 6 )
                              {
                                 finalStage = stage;
                                 loop.quit();
                              }
                           } );

         proc.set_iters( 1, 0, 0, 1.0e-12, 0.0, 0.0, 1, 0 );
         proc.start_fit( 2.0, 7.0, 4, 1.2, 1.8, 2, 1, 1, 0 );

         QCOMPARE( dset.simparams.meshType, US_SimulationParameters::ASTFVM );
         QCOMPARE( dset.simparams.gridType, US_SimulationParameters::MOVING );

         QTimer::singleShot( kFitTimeout, &loop, &QEventLoop::quit );
         loop.exec();
         QCOMPARE( finalStage, 9 );
      }

      // A failed ASTFVM solve (co-sedimenting buffer combined with non-zero
      // compressibility) must abort and emit process_complete(6), not succeed with zeros.
      void failedAstfvmSolveAbortsFitCleanly()
      {
         US_SolveSim::DataSet dset                = base;
         dset.simparams.meshType                  = US_SimulationParameters::ASTFVM;
         dset.simparams.gridType                  = US_SimulationParameters::MOVING;
         dset.simparams.simpoints                 = 80;
         dset.solution_rec.buffer.compressibility = 4.5e-5;

         US_CosedComponent sedComp;
         sedComp.GUID          = "00000000-0000-4000-8000-00000000f001";
         sedComp.name          = "ConflictSalt";
         sedComp.s_coeff       = 2.0e-13;
         sedComp.d_coeff       = 1.0e-6;
         sedComp.vbar          = 0.50;
         sedComp.conc          = 0.5;
         sedComp.dens_coeff[0] = kDensity;
         sedComp.dens_coeff[2] = 0.04;
         sedComp.visc_coeff[0] = kViscosity;
         sedComp.visc_coeff[2] = 0.05;
         dset.solution_rec.buffer.cosed_component << sedComp;

         QList<US_SolveSim::DataSet*> dsets{ &dset };
         US_2dsaProcess               proc( dsets );
         QEventLoop                   loop;
         QList<int>                   stages;
         QObject::connect( &proc,
                           &US_2dsaProcess::process_complete,
                           &loop,
                           [&]( int stage )
                           {
                              stages << stage;
                              if ( stage != 0 && stage != 1 )
                              {
                                 loop.quit();
                              }
                           } );

         proc.set_iters( 1, 0, 0, 1.0e-12, 0.0, 0.0, 1, 0 );
         proc.start_fit( 2.0, 7.0, 4, 1.2, 1.8, 2, 1, 1, 0 );
         QTimer::singleShot( kFitTimeout, &loop, &QEventLoop::quit );
         loop.exec();

         QVERIFY( !stages.contains( 9 ) );
         QVERIFY( stages.contains( 6 ) );

         US_DataIO::RawData simOut;
         US_DataIO::RawData resOut;
         US_Model           mdlOut;
         QVERIFY( !proc.get_results( &simOut, &resOut, &mdlOut, nullptr, nullptr ) );
      }

      // Multi-threaded ASTFVM failure with processEvents() on message_update must
      // abort cleanly without dereferencing deleted workers or emitting stage 6 twice.
      void failedAstfvmSolveMultiThreadWithProcessEventsAbortsCleanly()
      {
         US_SolveSim::DataSet dset                = base;
         dset.simparams.meshType                  = US_SimulationParameters::ASTFVM;
         dset.simparams.gridType                  = US_SimulationParameters::MOVING;
         dset.simparams.simpoints                 = 80;
         dset.solution_rec.buffer.compressibility = 4.5e-5;

         US_CosedComponent sedComp;
         sedComp.GUID          = "00000000-0000-4000-8000-00000000f002";
         sedComp.name          = "ConflictSaltMT";
         sedComp.s_coeff       = 2.0e-13;
         sedComp.d_coeff       = 1.0e-6;
         sedComp.vbar          = 0.50;
         sedComp.conc          = 0.5;
         sedComp.dens_coeff[0] = kDensity;
         sedComp.dens_coeff[2] = 0.04;
         sedComp.visc_coeff[0] = kViscosity;
         sedComp.visc_coeff[2] = 0.05;
         dset.solution_rec.buffer.cosed_component << sedComp;

         QList<US_SolveSim::DataSet*> dsets{ &dset };
         US_2dsaProcess               proc( dsets );
         QEventLoop                   loop;
         QList<int>                   stages;
         QObject::connect(
            &proc, &US_2dsaProcess::message_update, &loop, []( const QString&, bool ) { QCoreApplication::processEvents(); } );
         QObject::connect( &proc,
                           &US_2dsaProcess::process_complete,
                           &loop,
                           [&]( int stage )
                           {
                              stages << stage;
                              if ( stage != 0 && stage != 1 )
                              {
                                 loop.quit();
                              }
                           } );

         // ngr=2 creates 4 initial subgrid tasks (sq(2)), starting 4 worker threads concurrently.
         proc.set_iters( 1, 0, 0, 1.0e-12, 0.0, 0.0, 2, 0 );
         proc.start_fit( 2.0, 7.0, 4, 1.2, 1.8, 4, 2, 4, 0 );
         if ( !stages.contains( 6 ) && !stages.contains( 9 ) )
         {
            QTimer::singleShot( kFitTimeout, &loop, &QEventLoop::quit );
            loop.exec();
         }
         QCoreApplication::processEvents();

         if ( !stages.contains( 6 ) && !stages.contains( 9 ) )
         {
            proc.stop_fit();
         }

         QVERIFY( !stages.contains( 9 ) );
         QCOMPARE( stages.count( 6 ), 1 );

         US_DataIO::RawData simOut;
         US_DataIO::RawData resOut;
         US_Model           mdlOut;
         QVERIFY( !proc.get_results( &simOut, &resOut, &mdlOut, nullptr, nullptr ) );
      }

      // Calling stop_fit() synchronously inside the message_update emitted by
      // queue_task() during process_job() ("Submitting first depth 1...") clears
      // c_solutes; process_job() must return immediately instead of crashing on
      // c_solutes[ depth ].clear().
      void reentrantStopDuringProcessJobEmitDoesNotCrash()
      {
         struct DebugSessionGuard
         {
               explicit DebugSessionGuard( const QStringList& entries )
               {
                  QStringList session = US_Settings::debug_text();
                  session << entries;
                  US_Settings::set_debug_text_session( session );
               }
               ~DebugSessionGuard()
               {
                  US_Settings::clear_debug_text_session();
               }
         };

         DebugSessionGuard    dbgGuard( QStringList{ QStringLiteral( "2DSA-MergePool=1" ) } );
         US_SolveSim::DataSet dset = base;
         dset.simparams.simpoints  = 80;

         QList<US_SolveSim::DataSet*> dsets{ &dset };
         US_2dsaProcess               proc( dsets );
         QEventLoop                   loop;
         QList<int>                   stages;
         bool                         stoppedOnEmit = false;

         QObject::connect( &proc,
                           &US_2dsaProcess::message_update,
                           &loop,
                           [&]( const QString& msg, bool )
                           {
                              if ( !stoppedOnEmit && msg.contains( QStringLiteral( "Submitting first depth 1" ) ) )
                              {
                                 stoppedOnEmit = true;
                                 proc.stop_fit();
                                 loop.quit();
                              }
                           } );
         QObject::connect( &proc,
                           &US_2dsaProcess::process_complete,
                           &loop,
                           [&]( int stage )
                           {
                              stages << stage;
                              if ( stage != 0 && stage != 1 )
                              {
                                 loop.quit();
                              }
                           } );

         proc.set_iters( 1, 0, 0, 1.0e-12, 0.0, 0.0, 2, 0 );
         proc.start_fit( 1.0, 10.0, 8, 1.0, 4.0, 8, 2, 1, 0 );
         if ( !stoppedOnEmit && !stages.contains( 6 ) && !stages.contains( 9 ) )
         {
            QTimer::singleShot( kFitTimeout, &loop, &QEventLoop::quit );
            loop.exec();
         }
         QCoreApplication::processEvents();

         if ( !stoppedOnEmit && !stages.contains( 6 ) && !stages.contains( 9 ) )
         {
            proc.stop_fit();
         }

         QVERIFY( stoppedOnEmit );
         QVERIFY( !stages.contains( 9 ) );

         US_DataIO::RawData simOut;
         US_DataIO::RawData resOut;
         US_Model           mdlOut;
         QVERIFY( !proc.get_results( &simOut, &resOut, &mdlOut, nullptr, nullptr ) );
      }

   private:
      QTemporaryDir        work;
      US_SolveSim::DataSet base;
      FitRun               scan;
};

US3_GUI_TEST_MAIN( US_2dsaProcessTest )

#include "test_us_2dsa_process.moc"
