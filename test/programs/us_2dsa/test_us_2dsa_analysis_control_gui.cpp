//! \file test_us_2dsa_analysis_control_gui.cpp
//! \brief The 2DSA analysis dialog keeps noise fitting off with Monte Carlo.
//!
//! Monte Carlo iterations fit no noise:  optimize_options() unchecks and
//! disables the noise boxes while Monte Carlo is checked.  The grid boxes
//! (Uniform Grid, Custom Grid) must not enable them again, or start() could
//! read Monte Carlo together with a noise flag.

#include <QCheckBox>
#include <QCoreApplication>
#include <QEventLoop>
#include <QScopedPointer>
#include <QTemporaryDir>
#include <QTimer>
#include <cstring>

#include "us3_gui_test_main.h"
#include "us_2dsa.h"
#include "us_analysis_control_2d.h"
#include "us_dataIO.h"
#include "us_simparms.h"
#include "us_solve_sim.h"
#include "us_util.h"
#include "us_worker_calcnorm.h"

namespace
{
// A flat velocity dataset:  the dialog reads its dimensions and settings only
QString make_dataset( const QString& work, US_SolveSim::DataSet& dset )
{
   const QString      runID    = "test2dsadlg";
   const QString      aucname  = runID + ".RI.1.A.260.auc";
   const QString      editname = runID + ".e1.RI.1.A.260.xml";

   US_DataIO::RawData raw;
   memcpy( raw.type, "RI", 2 );
   raw.cell        = 1;
   raw.channel     = 'A';
   raw.description = "2DSA dialog test data";
   US_Util::uuid_parse( "00000000-0000-4000-8000-000000002d5c", (uchar*) raw.rawGUID );
   for ( int rr = 0; rr <= 200; rr++ )
   {
      raw.xvalues << 5.95 + rr * 0.006;
   }
   for ( int ss = 0; ss < 30; ss++ )
   {
      US_DataIO::Scan scan;
      scan.temperature  = 20.0;
      scan.rpm          = 60000.0;
      scan.seconds      = 600.0 + 240.0 * ss;
      scan.omega2t      = 6.2832e3 * 6.2832e3 * ( scan.seconds - 100.0 );
      scan.wavelength   = 260.0;
      scan.plateau      = 0.0;
      scan.delta_r      = 0.006;
      scan.nz_stddev    = false;
      scan.interpolated = QByteArray( ( raw.xvalues.size() + 7 ) / 8, '\0' );
      scan.rvalues.fill( 0.1, raw.xvalues.size() );
      raw.scanData << scan;
   }

   US_DataIO::EditValues ev;
   ev.expType    = "Velocity";
   ev.runID      = runID;
   ev.cell       = "1";
   ev.channel    = "A";
   ev.wavelength = "260";
   ev.editGUID   = "00000000-0000-4000-8000-000000002d5d";
   ev.dataGUID   = US_Util::uuid_unparse( (uchar*) raw.rawGUID );
   ev.meniscus   = 5.905;
   ev.bottom     = 7.2;
   ev.rangeLeft  = 6.0;
   ev.rangeRight = 7.1;
   ev.plateau    = 7.0;
   ev.baseline   = 7.12;
   ev.ODlimit    = 1.5;

   if ( US_DataIO::writeRawData( work + "/" + aucname, raw ) != US_DataIO::OK ||
        US_DataIO::writeEdits( work + "/" + editname, ev ) != US_DataIO::OK ||
        US_DataIO::loadData( work, editname, dset.run_data ) != US_DataIO::OK )
   {
      return "cannot write or load the data files";
   }

   dset.simparams.initFromData( nullptr, dset.run_data, true );
   dset.viscosity       = 1.001940;
   dset.density         = 0.998234;
   dset.compress        = 0.0;
   dset.temperature     = 20.0;
   dset.vbar20          = 0.72;
   dset.vbartb          = 0.72;
   dset.s20w_correction = 1.0;
   dset.D20w_correction = 1.0;
   dset.solute_type     = 0;
   dset.manual          = false;
   return QString();
}

QCheckBox* checkbox( QWidget* dialog, const QString& text )
{
   for ( QCheckBox* box : dialog->findChildren<QCheckBox*>() )
   {
      if ( box->text() == text )
      {
         return box;
      }
   }

   return nullptr;
}
} // namespace

class US_2dsaAnalysisControlGuiTest : public QObject
{
      Q_OBJECT

   private slots:
      void initTestCase()
      {
         QVERIFY( work.isValid() );
         const QString error = make_dataset( work.path(), dset );
         QVERIFY2( error.isEmpty(), qPrintable( error ) );
      }

      void monteCarloKeepsNoiseFittingOff()
      {
         QList<US_SolveSim::DataSet*>         dsets  = { &dset };
         bool                                 loadDB = false;
         QScopedPointer<US_AnalysisControl2D> dialog( new US_AnalysisControl2D( dsets, loadDB, nullptr ) );
         dialog->show();

         QCheckBox* ti = checkbox( dialog.data(), "Fit Time-Invariant Noise" );
         QCheckBox* ri = checkbox( dialog.data(), "Fit Radially-Invariant Noise" );
         QCheckBox* mc = checkbox( dialog.data(), "Monte Carlo Iterations" );
         QCheckBox* ug = checkbox( dialog.data(), "Uniform Grid" );
         QCheckBox* cg = checkbox( dialog.data(), "Custom Grid" );
         if ( ti == nullptr || ri == nullptr || mc == nullptr || ug == nullptr || cg == nullptr )
         {
            QFAIL( "The dialog has no checkbox with one of the expected labels" );
         }

         // What start() would read:  Monte Carlo together with a noise flag
         auto mc_with_noise = [&]() { return mc->isChecked() && ( ti->isChecked() || ri->isChecked() ); };

         QVERIFY( ug->isChecked() && !mc->isChecked() );
         QVERIFY( ti->isEnabled() && ri->isEnabled() );
         ti->click();
         QVERIFY( ti->isChecked() );

         // Monte Carlo unchecks and disables the noise boxes
         mc->click();
         QVERIFY( mc->isChecked() );
         QVERIFY( !ti->isChecked() && !ri->isChecked() );
         QVERIFY( !ti->isEnabled() && !ri->isEnabled() );

         // Neither grid box enables them again
         cg->click();
         QVERIFY( cg->isChecked() && !ug->isChecked() );
         QVERIFY( !ti->isEnabled() && !ri->isEnabled() );
         ti->click();
         QVERIFY( !mc_with_noise() );

         ug->click();
         QVERIFY( ug->isChecked() && !cg->isChecked() );
         QVERIFY( !ti->isEnabled() && !ri->isEnabled() );
         ri->click();
         QVERIFY( !mc_with_noise() );

         // Without Monte Carlo, both grids allow noise fitting again
         mc->click();
         QVERIFY( !mc->isChecked() );
         QVERIFY( ti->isEnabled() && ri->isEnabled() );
         ti->click();
         QVERIFY( ti->isChecked() );

         cg->click();
         QVERIFY( cg->isChecked() && !ug->isChecked() );
         QVERIFY( ti->isEnabled() && ri->isEnabled() );
         QVERIFY( ti->isChecked() );
      }

      void cosedimentingBufferSelectsAstfvmMesh()
      {
         US_SolveSim::DataSet emptyDset = dset;
         emptyDset.simparams.meshType   = US_SimulationParameters::ASTFEM;
         emptyDset.solution_rec.buffer.cosed_component.clear();
         QList<US_SolveSim::DataSet*> emptyDsets = { &emptyDset };
         bool                         loadDB     = false;
         {
            QScopedPointer<US_AnalysisControl2D> dialog( new US_AnalysisControl2D( emptyDsets, loadDB, nullptr ) );
            QCOMPARE( emptyDset.simparams.meshType, US_SimulationParameters::ASTFEM );
         }

         US_SolveSim::DataSet cosedDset = dset;
         cosedDset.simparams.meshType   = US_SimulationParameters::ASTFEM;
         cosedDset.simparams.gridType   = US_SimulationParameters::FIXED;
         US_CosedComponent comp;
         comp.name          = "OverlayGlycerol";
         comp.d_coeff       = 1.2e-5;
         comp.conc          = 0.1;
         comp.overlaying    = true;
         comp.dens_coeff[2] = 0.02;
         cosedDset.solution_rec.buffer.cosed_component << comp;
         QList<US_SolveSim::DataSet*> cosedDsets = { &cosedDset };
         {
            QScopedPointer<US_AnalysisControl2D> dialog( new US_AnalysisControl2D( cosedDsets, loadDB, nullptr ) );
            QCOMPARE( cosedDset.simparams.meshType, US_SimulationParameters::ASTFVM );
            QCOMPARE( cosedDset.simparams.gridType, US_SimulationParameters::MOVING );
         }
      }

      void calcNormFlagsFailedSimulation()
      {
         US_SolveSim::DataSet failDset                = dset;
         failDset.simparams.meshType                  = US_SimulationParameters::ASTFVM;
         failDset.simparams.gridType                  = US_SimulationParameters::MOVING;
         failDset.simparams.simpoints                 = 80;
         failDset.solution_rec.buffer.compressibility = 4.5e-5;

         US_CosedComponent comp;
         comp.name          = "OverlayGlycerol";
         comp.d_coeff       = 1.2e-5;
         comp.conc          = 0.1;
         comp.overlaying    = true;
         comp.dens_coeff[2] = 0.02;
         failDset.solution_rec.buffer.cosed_component << comp;

         WorkPacketCN workin;
         workin.thrn  = 1;
         workin.nthrd = 1;
         workin.amask =
            ( WorkerThreadCalcNorm::ATTR_S << 6 ) | ( WorkerThreadCalcNorm::ATTR_K << 3 ) | WorkerThreadCalcNorm::ATTR_V;
         workin.cff0 = 0.0;
         workin.dset = &failDset;
         workin.isolutes << US_Solute( 3.0e-13, 1.3, 0.0, 0.72, 0.0 );
         workin.nsolutes = workin.isolutes.size();

         WorkerThreadCalcNorm worker;
         QEventLoop           loop;
         bool                 finished = false;
         QObject::connect( &worker,
                           &WorkerThreadCalcNorm::work_complete,
                           &loop,
                           [&]( WorkerThreadCalcNorm* )
                           {
                              finished = true;
                              loop.quit();
                           } );
         worker.define_work( workin );
         worker.start();
         QTimer::singleShot( 60000, &loop, &QEventLoop::quit );
         loop.exec();
         worker.wait( 5000 );
         QVERIFY( finished );

         WorkPacketCN workout;
         worker.get_result( workout );
         QVERIFY( workout.failed );
         QVERIFY( workout.csolutes.isEmpty() );
      }

      void calcNormMakeGradientHandlesEmptyAndDiffusingBuffers()
      {
         QVERIFY( WorkerThreadCalcNorm::make_gradient( nullptr ) == nullptr );

         US_SolveSim::DataSet localDset = dset;
         localDset.simparams.meshType   = US_SimulationParameters::ASTFVM;
         localDset.solution_rec.buffer.cosed_component.clear();
         QVERIFY( WorkerThreadCalcNorm::make_gradient( &localDset ) == nullptr );

         localDset.simparams.band_forming        = true;
         localDset.simparams.band_volume         = 0.015;
         localDset.simparams.cp_pathlen          = 1.2;
         localDset.simparams.cp_angle            = 2.5;
         localDset.solution_rec.buffer.density   = 0.998234;
         localDset.solution_rec.buffer.viscosity = 1.001940;

         US_CosedComponent comp;
         comp.name          = "OverlayGlycerol";
         comp.d_coeff       = 1.2e-5;
         comp.conc          = 0.1;
         comp.overlaying    = true;
         comp.dens_coeff[2] = 0.02;
         comp.visc_coeff[2] = 0.03;
         localDset.solution_rec.buffer.cosed_component << comp;

         const auto bfg = WorkerThreadCalcNorm::make_gradient( &localDset );
         QVERIFY( bfg != nullptr );
         QVERIFY( !bfg->is_empty );
         QVERIFY( bfg->dens_bfg_data.scanCount() > 0 );
         QVERIFY( bfg->dens_bfg_data.scanData.last().seconds >= localDset.run_data.scanData.last().seconds );

         // Run a CalcNorm worker in ASTFVM mode sharing the precomputed gradient
         WorkPacketCN workin;
         workin.thrn  = 1;
         workin.nthrd = 1;
         workin.amask =
            ( WorkerThreadCalcNorm::ATTR_S << 6 ) | ( WorkerThreadCalcNorm::ATTR_K << 3 ) | WorkerThreadCalcNorm::ATTR_V;
         workin.cff0                = 0.0;
         workin.dset                = &localDset;
         workin.bandFormingGradient = bfg;
         workin.isolutes << US_Solute( 3.0e-13, 1.3, 0.0, 0.72, 0.0 ) << US_Solute( 5.0e-13, 1.6, 0.0, 0.72, 0.0 );
         workin.nsolutes = workin.isolutes.size();

         WorkerThreadCalcNorm worker;
         QEventLoop           loop;
         bool                 finished = false;
         QObject::connect( &worker,
                           &WorkerThreadCalcNorm::work_complete,
                           &loop,
                           [&]( WorkerThreadCalcNorm* )
                           {
                              finished = true;
                              loop.quit();
                           } );
         worker.define_work( workin );
         worker.start();
         QTimer::singleShot( 60000, &loop, &QEventLoop::quit );
         loop.exec();
         worker.wait( 5000 );
         QVERIFY( finished );

         WorkPacketCN workout;
         worker.get_result( workout );
         QCOMPARE( workout.csolutes.size(), 2 );
         QVERIFY( workout.csolutes[0].c > 0.0 );
         QVERIFY( workout.csolutes[1].c > 0.0 );
      }

      // A gradient of stationary components that step between the layers gets its table, and
      // the gradient is the one the solver accepts (no overlay volume without band forming)
      void calcNormMakeGradientTabulatesStationaryStepsAndFitsTheSolver()
      {
         US_SolveSim::DataSet localDset  = dset;
         localDset.simparams.meshType    = US_SimulationParameters::ASTFVM;
         localDset.simparams.cp_pathlen  = 1.2;
         localDset.simparams.cp_angle    = 2.5;
         localDset.simparams.band_volume = 0.015;

         US_CosedComponent comp;
         comp.name          = "StationaryStep";
         comp.d_coeff       = 0.0;
         comp.conc          = 0.1;
         comp.overlaying    = true;
         comp.dens_coeff[2] = 0.02;
         comp.visc_coeff[2] = 0.03;
         localDset.solution_rec.buffer.cosed_component.clear();
         localDset.solution_rec.buffer.cosed_component << comp;

         localDset.simparams.band_forming = true;
         const auto stepped               = WorkerThreadCalcNorm::make_gradient( &localDset );
         QVERIFY( stepped != nullptr );
         QVERIFY( !stepped->is_empty );
         QVERIFY( stepped->dens_bfg_data.scanCount() > 0 );

         // Diffusing component without band forming: the solver builds its gradient for no overlay
         comp.d_coeff = 1.2e-5;
         localDset.solution_rec.buffer.cosed_component.clear();
         localDset.solution_rec.buffer.cosed_component << comp;
         localDset.simparams.band_forming = false;
         const auto plain                 = WorkerThreadCalcNorm::make_gradient( &localDset );
         if ( plain != nullptr )
         {
            const US_SimulationParameters& sp = localDset.simparams;
            QVERIFY( plain->is_suitable(
               sp.meniscus, sp.bottom, 0.0, sp.cp_pathlen, sp.cp_angle, localDset.solution_rec.buffer.cosed_component, 0 ) );
         }
      }

      void stageSixFailureEmitsDeferredCompleteOnce()
      {
         for ( int nspecies : { 0, 1 } )
         {
            const QString channel = ( nspecies == 0 ) ? QString( "1 / A" ) : QString( "1 / B" );
            US_2dsa       mainw;
            mainw.us_gmp_auto_mode      = true;
            mainw.chann_to_process_2dsa = channel;
            mainw.auto_triple_idx       = nspecies;
            mainw.auto_save_failed      = false;
            mainw.auto_complete_emitted = false;

            QList<US_SolveSim::DataSet*> dsets  = { &dset };
            bool                         loadDB = false;
            US_AnalysisControl2D         dialog( dsets, loadDB, &mainw );
            dialog.auto_mode = true;

            // Synchronous stage-6 failure happens BEFORE the caller connects QSignalSpy.
            dialog.completed_process( 6 );
            QVERIFY( mainw.auto_save_failed );
            QVERIFY( mainw.auto_complete_emitted );

            struct CompleteEvent
            {
                  QString channel;
                  bool    success;
                  int     nspecies;
            };
            QList<CompleteEvent> events;
            // twodsa_complete_s takes QString& (non-const ref), so capture via lambda rather than QSignalSpy
            QObject::connect( &mainw,
                              &US_2dsa::twodsa_complete_s,
                              &mainw,
                              [&]( QString& chann, bool success, int nspec ) { events.append( { chann, success, nspec } ); } );
            QCOMPARE( events.size(), 0 );

            QCoreApplication::processEvents();
            QCOMPARE( events.size(), 1 );
            QCOMPARE( events.at( 0 ).channel, channel );
            QCOMPARE( events.at( 0 ).success, false );
            QCOMPARE( events.at( 0 ).nspecies, nspecies );

            // Repeated failure calls and run_2dsa_auto() must not emit a duplicate signal.
            dialog.completed_process( 6 );
            mainw.analysis_done( -3 );
            mainw.run_2dsa_auto();
            QCoreApplication::processEvents();
            QCOMPARE( events.size(), 1 );
         }
      }

   private:
      QTemporaryDir        work;
      US_SolveSim::DataSet dset;
};

US3_GUI_TEST_MAIN( US_2dsaAnalysisControlGuiTest )

#include "test_us_2dsa_analysis_control_gui.moc"
