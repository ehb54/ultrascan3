//! \file test_us_2dsa_analysis_control_gui.cpp
//! \brief The 2DSA analysis dialog keeps noise fitting off with Monte Carlo.
//!
//! Monte Carlo iterations fit no noise:  optimize_options() unchecks and
//! disables the noise boxes while Monte Carlo is checked.  The grid boxes
//! (Uniform Grid, Custom Grid) must not enable them again, or start() could
//! read Monte Carlo together with a noise flag.

#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QScopedPointer>
#include <QSignalBlocker>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <cstring>
#include <memory>
#include <vector>

#include "us3_gui_test_main.h"
#include "us_2dsa.h"
#include "us_analysis_control_2d.h"
#include "us_analyte.h"
#include "us_astfem_math.h"
#include "us_astfem_rsa.h"
#include "us_buffer.h"
#include "us_constants.h"
#include "us_dataIO.h"
#include "us_data_loader.h"
#include "us_settings.h"
#include "us_simparms.h"
#include "us_solution.h"
#include "us_solution_gui.h"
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
   ev.baseline   = 7.05;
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

// One run per way update() can find a triple's solution; only the first has a gradient
const QStringList kRunIDs = { "runGrad", "runNoSolNoBuf", "runBufNoSol", "runBadSol" };

bool              write_experiment( const QString& runID, const QString& elements )
{
   const QString dir = US_Settings::resultDir() + "/" + runID;
   QFile         file( dir + "/" + runID + ".RI.xml" );
   const QString xml = "<?xml version=\"1.0\"?>\n<US_Scandata>\n<experiment>\n" + elements + "</experiment>\n</US_Scandata>\n";
   return QDir().mkpath( dir ) && file.open( QIODevice::WriteOnly ) && file.write( xml.toUtf8() ) > 0;
}

// vbar of the gradient solution's analyte:  not TYPICAL_VBAR, so a kept value shows
constexpr double kGradientVbar = 0.55;

// The buffers, the solution and the experiment files that update() reads from local disk
QString          make_solution_files()
{
   const QString bufferDir = US_Settings::dataDir() + "/buffers";
   if ( !QDir().mkpath( bufferDir ) )
   {
      return "cannot make the buffer directory";
   }

   US_Buffer plain;
   plain.GUID        = US_Util::new_guid();
   plain.bufferID    = "1";
   plain.description = "Plain buffer";
   plain.density     = 0.998234;
   plain.viscosity   = 1.001940;

   US_CosedComponent comp;
   comp.GUID          = US_Util::new_guid();
   comp.name          = "OverlayGlycerol";
   comp.d_coeff       = 1.2e-5;
   comp.conc          = 0.1;
   comp.overlaying    = true;
   comp.dens_coeff[2] = 0.02;

   US_Buffer gradient   = plain;
   gradient.GUID        = US_Util::new_guid();
   gradient.bufferID    = "2";
   gradient.description = "Gradient buffer";
   gradient.cosed_component << comp;

   US_Solution::AnalyteInfo analyte;
   analyte.analyte.analyteGUID = US_Util::new_guid();
   analyte.analyte.description = "Gradient analyte";
   analyte.analyte.mw          = 50000.0;
   analyte.analyte.vbar20      = kGradientVbar;
   analyte.amount              = 1.0;

   US_Solution solution;
   solution.solutionGUID = US_Util::new_guid();
   solution.solutionDesc = "Gradient solution";
   solution.commonVbar20 = kGradientVbar;
   solution.buffer       = gradient;
   solution.analyteInfo << analyte;

   const QString bufferElement   = QString( "<buffer id=\"1\" guid=\"%1\" desc=\"%2\"/>\n" ).arg( plain.GUID, plain.description );
   const QString solutionElement = "<solution id=\"1\" guid=\"%1\" desc=\"Solution\"/>\n";

   // runNoSolNoBuf has no experiment file; the reader stops at a buffer element
   if ( !plain.writeToDisk( bufferDir + "/B0000001.xml" ) || !gradient.writeToDisk( bufferDir + "/B0000002.xml" ) ||
        !solution.saveToDisk() || !write_experiment( kRunIDs[0], solutionElement.arg( solution.solutionGUID ) ) ||
        !write_experiment( kRunIDs[2], bufferElement ) ||
        !write_experiment( kRunIDs[3], solutionElement.arg( US_Util::new_guid() ) + bufferElement ) )
   {
      return "cannot write the buffer, solution or experiment files";
   }

   return QString();
}

// An ASTFVM data set whose buffer holds one overlaying component with this s and D
US_SolveSim::DataSet cosed_dataset( const US_SolveSim::DataSet& base, double s_coeff, double d_coeff )
{
   US_SolveSim::DataSet cosed          = base;
   cosed.simparams.meshType            = US_SimulationParameters::ASTFVM;
   cosed.simparams.gridType            = US_SimulationParameters::MOVING;
   cosed.simparams.simpoints           = 80;
   cosed.solution_rec.buffer.density   = 0.998234;
   cosed.solution_rec.buffer.viscosity = 1.001940;
   cosed.solution_rec.buffer.cosed_component.clear();

   US_CosedComponent comp;
   comp.GUID          = "00000000-0000-4000-8000-000000002d5e";
   comp.name          = "OverlayComponent";
   comp.s_coeff       = s_coeff;
   comp.d_coeff       = d_coeff;
   comp.vbar          = 0.6;
   comp.conc          = 0.1;
   comp.overlaying    = true;
   comp.dens_coeff[2] = 0.02;
   comp.visc_coeff[2] = 0.03;
   cosed.solution_rec.buffer.cosed_component << comp;
   return cosed;
}

// Run one work packet on nthrd calc-norm workers as calculate_norms() does;
// the result is empty if they did not all finish
QList<WorkPacketCN> run_calc_norms( WorkPacketCN workin, int nthrd )
{
   std::vector<std::unique_ptr<WorkerThreadCalcNorm>> workers;
   QEventLoop                                         loop;
   int                                                finished = 0;

   for ( int ii = 0; ii < nthrd; ii++ )
   {
      workers.push_back( std::make_unique<WorkerThreadCalcNorm>() );
      QObject::connect( workers.back().get(),
                        &WorkerThreadCalcNorm::work_complete,
                        &loop,
                        [&]( WorkerThreadCalcNorm* )
                        {
                           if ( ++finished == nthrd )
                           {
                              loop.quit();
                           }
                        } );
      workin.thrn  = ii + 1;
      workin.nthrd = nthrd;
      workers.back()->define_work( workin );
   }
   for ( const auto& worker : workers )
   {
      worker->start();
   }
   QTimer::singleShot( 50000, &loop, &QEventLoop::quit );
   loop.exec();

   QList<WorkPacketCN> results;
   for ( const auto& worker : workers )
   {
      worker->wait( 5000 );
      if ( finished == nthrd )
      {
         WorkPacketCN workout;
         worker->get_result( workout );
         results << workout;
      }
   }
   return results;
}

// Count the "solution could not be read" boxes that update() dismisses
int              unreadableWarnings = 0;
QtMessageHandler previousHandler    = nullptr;

void             countUnreadableWarnings( QtMsgType type, const QMessageLogContext& context, const QString& message )
{
   if ( message.contains( "dismissing" ) && message.contains( "could not be read" ) )
   {
      unreadableWarnings++;
   }
   previousHandler( type, context, message );
}

// Solutions that differ only in a sedimenting salt:  same density, viscosity and vbar
const QString          kPlainRun = "runSwitchPlain";
const QString          kSaltRun  = "runSwitchSalt";

// The GUIDs of the two solutions, by run ID
QMap<QString, QString> switchSolutions;

QString                make_switch_solutions()
{
   const QString bufferDir = US_Settings::dataDir() + "/buffers";

   US_Buffer     plain;
   plain.GUID        = US_Util::new_guid();
   plain.bufferID    = "3";
   plain.description = "Switch buffer";
   plain.density     = 0.998234;
   plain.viscosity   = 1.001940;

   US_CosedComponent salt;
   salt.GUID          = US_Util::new_guid();
   salt.name          = "SedimentingSalt";
   salt.s_coeff       = 1.0e-13;
   salt.d_coeff       = 1.5e-5;
   salt.vbar          = 0.3;
   salt.conc          = 0.5;
   salt.dens_coeff[2] = 0.04;
   salt.visc_coeff[2] = 0.15;

   US_Buffer salty   = plain;
   salty.GUID        = US_Util::new_guid();
   salty.bufferID    = "4";
   salty.description = "Salt buffer";
   salty.cosed_component << salt;

   US_Solution::AnalyteInfo analyte;
   analyte.analyte.analyteGUID = US_Util::new_guid();
   analyte.analyte.description = "Switch analyte";
   analyte.analyte.mw          = 50000.0;
   analyte.analyte.vbar20      = TYPICAL_VBAR;
   analyte.amount              = 1.0;

   if ( !QDir().mkpath( bufferDir ) || !plain.writeToDisk( bufferDir + "/B0000003.xml" ) ||
        !salty.writeToDisk( bufferDir + "/B0000004.xml" ) )
   {
      return "cannot write the buffer files";
   }

   for ( const auto& entry : { qMakePair( kPlainRun, plain ), qMakePair( kSaltRun, salty ) } )
   {
      US_Solution solution;
      solution.solutionGUID = US_Util::new_guid();
      solution.solutionDesc = entry.second.description + " solution";
      solution.commonVbar20 = TYPICAL_VBAR;
      solution.buffer       = entry.second;
      solution.analyteInfo << analyte;
      switchSolutions[entry.first] = solution.solutionGUID;
      const QString element        = QString( "<solution id=\"1\" guid=\"%1\" desc=\"Solution\"/>\n" ).arg( solution.solutionGUID );
      if ( !solution.saveToDisk() || !write_experiment( entry.first, element ) )
      {
         return "cannot write the solution or experiment files";
      }
   }

   return QString();
}

// The data set with the scans of a 5 S solute in the plain buffer
QString simulate_scans( US_SolveSim::DataSet& dset )
{
   US_Model model;
   model.components.resize( 1 );
   model.components[0].s                    = 5.0e-13;
   model.components[0].f_f0                 = 1.3;
   model.components[0].vbar20               = TYPICAL_VBAR;
   model.components[0].D                    = 0.0;
   model.components[0].mw                   = 0.0;
   model.components[0].signal_concentration = 1.0;
   if ( !model.update_coefficients() )
   {
      return "cannot complete the model";
   }

   US_DataIO::RawData sim;
   US_AstfemMath::initSimData( sim, dset.run_data, 0.0 );
   US_Astfem_RSA rsa( model, dset.simparams );
   if ( rsa.calculate( sim ) != 0 )
   {
      return "cannot simulate the scans";
   }
   for ( int ss = 0; ss < dset.run_data.scanCount(); ss++ )
   {
      for ( int rr = 0; rr < dset.run_data.pointCount(); rr++ )
      {
         dset.run_data.scanData[ss].rvalues[rr] = sim.value( ss, rr );
      }
   }

   return QString();
}

// Press the Solution button and, in its dialog, accept a solution or cancel
bool choose_solution( QPushButton* button, QString guid, bool accept )
{
   US_Solution solution;
   if ( solution.readFromDisk( guid ) != IUS_DB2::OK )
   {
      return false;
   }

   bool   answered = false;
   QTimer answer;
   QObject::connect( &answer,
                     &QTimer::timeout,
                     &answer,
                     [&]()
                     {
                        auto* gui = qobject_cast<US_SolutionGui*>( QApplication::activeModalWidget() );
                        if ( gui == nullptr )
                        {
                           return;
                        }
                        answer.stop();
                        answered = true;
                        if ( accept )
                        {
                           emit gui->updateSolutionGuiSelection( solution );
                           gui->accept();
                        }
                        else
                        {
                           gui->reject();
                        }
                     } );
   answer.start( 10 );
   button->click();

   return answered;
}

// What a fit and a norm plot with the open controls used and gave
struct FitOutcome
{
      QStringList                       components;
      US_SimulationParameters::MeshType mesh = US_SimulationParameters::ASTFEM;
      US_SimulationParameters::GridType grid = US_SimulationParameters::MOVING;
      QVector<double>                   fitted; // s, f/f0 and concentration of each solute
      QVector<double>                   norms;
};

bool same_values( const QVector<double>& a, const QVector<double>& b )
{
   if ( a.size() != b.size() )
   {
      return false;
   }
   for ( int ii = 0; ii < a.size(); ii++ )
   {
      if ( qAbs( a[ii] - b[ii] ) > 1.0e-6 * qMax( qAbs( a[ii] ), qAbs( b[ii] ) ) )
      {
         return false;
      }
   }
   return true;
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
         const QString fileError = make_solution_files();
         QVERIFY2( fileError.isEmpty(), qPrintable( fileError ) );

         switchDset             = dset;
         const QString simError = simulate_scans( switchDset );
         QVERIFY2( simError.isEmpty(), qPrintable( simError ) );
         const QString swapError = make_switch_solutions();
         QVERIFY2( swapError.isEmpty(), qPrintable( swapError ) );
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

      // Tables are made only for a sedimenting component in an ASTFVM run, and a
      // failure to make them is reported
      void calcNormMakeCosedDataNeedsASedimentingComponent()
      {
         QString error = "stale";
         QVERIFY( WorkerThreadCalcNorm::make_cosed_data( nullptr, &error ) == nullptr );
         QVERIFY( error.isEmpty() );

         US_SolveSim::DataSet noComps = cosed_dataset( dset, 1.0e-13, 1.2e-5 );
         noComps.solution_rec.buffer.cosed_component.clear();
         QVERIFY( WorkerThreadCalcNorm::make_cosed_data( &noComps, &error ) == nullptr );
         QVERIFY( error.isEmpty() );

         US_SolveSim::DataSet diffusing = cosed_dataset( dset, 0.0, 1.2e-5 );
         QVERIFY( WorkerThreadCalcNorm::make_cosed_data( &diffusing, &error ) == nullptr );
         QVERIFY( error.isEmpty() );

         US_SolveSim::DataSet sedimenting = cosed_dataset( dset, 1.0e-13, 1.2e-5 );
         US_SolveSim::DataSet astfem      = sedimenting;
         astfem.simparams.meshType        = US_SimulationParameters::ASTFEM;
         QVERIFY( WorkerThreadCalcNorm::make_cosed_data( &astfem, &error ) == nullptr );
         QVERIFY( error.isEmpty() );

         const auto csd = WorkerThreadCalcNorm::make_cosed_data( &sedimenting, &error );
         QVERIFY2( csd != nullptr, qPrintable( error ) );
         QVERIFY( error.isEmpty() );
         QVERIFY( !csd->is_empty );
         QCOMPARE( csd->cosed_comp_data.size(), 1 );
         QVERIFY( csd->cosed_comp_data.first().scanCount() > 0 );

         US_SolveSim::DataSet multiSpeed = sedimenting;
         multiSpeed.simparams.speed_step << multiSpeed.simparams.speed_step.first();
         QVERIFY( WorkerThreadCalcNorm::make_cosed_data( &multiSpeed, &error ) == nullptr );
         QVERIFY( !error.isEmpty() );
      }

      void calcNormWorkersShareCosedData()
      {
         US_SolveSim::DataSet cosed = cosed_dataset( dset, 1.0e-13, 1.2e-5 );

         WorkPacketCN         workin{};
         workin.amask =
            ( WorkerThreadCalcNorm::ATTR_S << 6 ) | ( WorkerThreadCalcNorm::ATTR_K << 3 ) | WorkerThreadCalcNorm::ATTR_V;
         workin.cff0 = 0.0;
         workin.dset = &cosed;
         for ( double s_value : { 2.0e-13, 3.0e-13, 4.0e-13, 5.0e-13 } )
         {
            workin.isolutes << US_Solute( s_value, 1.3, 0.0, 0.72, 0.0 );
         }
         workin.nsolutes = workin.isolutes.size();

         // A worker given no tables makes its own
         const QList<WorkPacketCN> own = run_calc_norms( workin, 1 );
         QCOMPARE( own.size(), 1 );
         QVERIFY( !own[0].failed );
         QCOMPARE( own[0].csolutes.size(), workin.nsolutes );

         workin.cosedData = WorkerThreadCalcNorm::make_cosed_data( &cosed );
         QVERIFY( workin.cosedData != nullptr );

         // Workers read these through a non-const pointer:  a container still shared when
         // they start would be detached by several of them at once.  Check before they run.
         const auto& csd = workin.cosedData;
         QVERIFY( csd->is_suitable( cosed.simparams, cosed.solution_rec.buffer, cosed.run_data.scanData.constLast().seconds ) );
         QVERIFY( !csd->sa_data.scanData.isEmpty() );
         QVERIFY( csd->sa_data.scanData.isDetached() );
         QVERIFY( !csd->cosed_components.isEmpty() );
         QVERIFY( csd->cosed_components.isDetached() );

         const QList<WorkPacketCN> shared = run_calc_norms( workin, 2 );
         QCOMPARE( shared.size(), 2 );

         for ( const WorkPacketCN& workout : shared )
         {
            QVERIFY( !workout.failed );
            QCOMPARE( workout.csolutes.size(), 2 );
            for ( int ii = 0; ii < workout.csolutes.size(); ii++ )
            {
               QVERIFY( workout.csolutes[ii].c > 0.0 );
               QVERIFY( workout.csolutes[ii].c == own[0].csolutes[workout.solxs[ii]].c );
            }
         }

         // Tables that cannot be made fail the worker, which still completes
         workin.cosedData.reset();
         cosed.simparams.speed_step << cosed.simparams.speed_step.first();
         const QList<WorkPacketCN> failed = run_calc_norms( workin, 1 );
         QCOMPARE( failed.size(), 1 );
         QVERIFY( failed[0].failed );
         QVERIFY( failed[0].csolutes.isEmpty() );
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

      void updateDropsThePreviousTriplesSolution_data()
      {
         QTest::addColumn<int>( "row" );
         QTest::newRow( "no solution or buffer" ) << 1;
         QTest::newRow( "buffer without solution" ) << 2;
         QTest::newRow( "unreadable solution" ) << 3;
      }

      // A triple whose solution cannot be had must not keep the previous triple's gradient
      void updateDropsThePreviousTriplesSolution()
      {
         QFETCH( int, row );

         US_Settings::set_default_data_location_override( US_Disk_DB_Controls::Disk );
         US_2dsa mainw;
         US_Settings::clear_default_data_location_override();
         mainw.us_gmp_auto_mode = true; // update() dismisses its warning boxes

         for ( const QString& runID : kRunIDs )
         {
            US_DataIO::EditedData data = dset.run_data;
            data.runID                 = runID;
            data.baseline              = data.xvalues.last() - 0.05; // the plot averages points around it
            mainw.dataList << data;
            const QSignalBlocker blocker( mainw.lw_triples );
            mainw.lw_triples->addItem( runID );
         }
         mainw.allExcls.resize( mainw.dataList.size() );
         mainw.dataLoaded = true;
         mainw.exp_steps  = false;

         // What new_triple() does before it calls update()
         auto select = [&]( int index )
         {
            const QSignalBlocker blocker( mainw.lw_triples );
            mainw.lw_triples->setCurrentRow( index );
            mainw.edata = &mainw.dataList[index];
            mainw.sdata.scanData.clear();
            mainw.update( index );
         };

         select( 0 );
         QCOMPARE( mainw.solution_rec.buffer.cosed_component.size(), 1 );
         QCOMPARE( mainw.vbar, kGradientVbar );
         QVERIFY( mainw.prep_fit_dataset( 0 ) );
         QCOMPARE( mainw.dset.solution_rec.buffer.cosed_component.size(), 1 );
         QCOMPARE( mainw.dset.simparams.meshType, US_SimulationParameters::ASTFVM );
         QCOMPARE( mainw.dset.simparams.gridType, US_SimulationParameters::MOVING );

         unreadableWarnings = 0;
         previousHandler    = qInstallMessageHandler( countUnreadableWarnings );
         select( row );
         qInstallMessageHandler( previousHandler );
         QCOMPARE( unreadableWarnings, row == 3 ? 1 : 0 );
         QVERIFY( mainw.solution_rec.buffer.cosed_component.isEmpty() );
         QCOMPARE( mainw.le_solution->text(), QString( "( ***Undefined*** )" ) );
         QCOMPARE( mainw.vbar, TYPICAL_VBAR );
         QCOMPARE( mainw.le_vbar->text().toDouble(), TYPICAL_VBAR );
         QCOMPARE( mainw.solution_rec.commonVbar20, TYPICAL_VBAR );

         QVERIFY( mainw.prep_fit_dataset( row ) );
         QVERIFY( mainw.dset.solution_rec.buffer.cosed_component.isEmpty() );
         QVERIFY( mainw.dset.simparams.meshType != US_SimulationParameters::ASTFVM );
      }

      // Accepting another solution closes Fit Control; what is then fitted and plotted
      // is what a window that had that solution from the start gives
      void acceptedSolutionReplacesTheOpenFit_data()
      {
         QTest::addColumn<QString>( "from" );
         QTest::addColumn<QString>( "to" );
         QTest::newRow( "salt to plain" ) << kSaltRun << kPlainRun;
         QTest::newRow( "plain to salt" ) << kPlainRun << kSaltRun;
      }

      void acceptedSolutionReplacesTheOpenFit()
      {
         QFETCH( QString, from );
         QFETCH( QString, to );

         FitOutcome fresh;
         {
            std::unique_ptr<US_2dsa> reference = switch_window( to );
            QVERIFY( open_controls( *reference ) );
            QVERIFY( fit_and_plot_norms( *reference, fresh ) );
         }

         std::unique_ptr<US_2dsa> mainw = switch_window( from );
         QVERIFY( open_controls( *mainw ) );
         FitOutcome before;
         QVERIFY( fit_and_plot_norms( *mainw, before ) );
         // The two solutions must give different results, or this test shows nothing
         QVERIFY( before.components != fresh.components );
         QVERIFY( !same_values( before.fitted, fresh.fitted ) );
         QVERIFY( !same_values( before.norms, fresh.norms ) );

         QVERIFY( choose_solution( mainw->pb_solution, switchSolutions[to], true ) );
         QCoreApplication::sendPostedEvents( nullptr, QEvent::DeferredDelete );
         const bool closed    = mainw->analcd.isNull();
         const bool discarded = !mainw->pb_save->isEnabled() && !mainw->pb_view->isEnabled() && !mainw->pb_plt3d->isEnabled() &&
                                !mainw->pb_pltres->isEnabled() && mainw->models.isEmpty() && mainw->sdata.scanData.isEmpty() &&
                                mainw->findChildren<US_show_norm*>().isEmpty();

         // Use the controls that are open, opening them if they were closed
         if ( closed )
         {
            QVERIFY( open_controls( *mainw ) );
         }
         FitOutcome after;
         QVERIFY( fit_and_plot_norms( *mainw, after ) );
         qInfo() << "components" << ( after.components == fresh.components ) << "mesh" << ( after.mesh == fresh.mesh ) << "grid"
                 << ( after.grid == fresh.grid ) << "fitted" << same_values( after.fitted, fresh.fitted ) << "norms"
                 << same_values( after.norms, fresh.norms ) << "closed" << closed << "discarded" << discarded;
         QCOMPARE( after.components, fresh.components );
         QCOMPARE( after.mesh, fresh.mesh );
         QCOMPARE( after.grid, fresh.grid );
         QVERIFY( same_values( after.fitted, fresh.fitted ) );
         QVERIFY( same_values( after.norms, fresh.norms ) );
         QVERIFY( closed );
         QVERIFY( discarded );
      }

      void cancelledOrUnchangedSolutionKeepsTheFit()
      {
         std::unique_ptr<US_2dsa> mainw = switch_window( kSaltRun );
         QVERIFY( open_controls( *mainw ) );
         FitOutcome outcome;
         QVERIFY( fit_and_plot_norms( *mainw, outcome ) );
         US_AnalysisControl2D* controls = mainw->analcd;

         for ( bool accept : { false, true } )
         {
            const QString guid = switchSolutions[accept ? kSaltRun : kPlainRun];
            QVERIFY( choose_solution( mainw->pb_solution, guid, accept ) );
            QCoreApplication::sendPostedEvents( nullptr, QEvent::DeferredDelete );
            QCOMPARE( mainw->analcd.data(), controls );
            QVERIFY( mainw->pb_save->isEnabled() );
            QVERIFY( !mainw->sdata.scanData.isEmpty() );
            QCOMPARE( mainw->solution_rec.buffer.cosed_component.size(), 1 );
         }
      }

      // A solution accepted while a fit or a norm plot runs:  nothing of it arrives later
      void acceptedSolutionStopsRunningWork_data()
      {
         QTest::addColumn<int>( "when" );
         QTest::newRow( "during a fit" ) << 0;
         QTest::newRow( "from the fit's completion" ) << 1;
         QTest::newRow( "from events the fit processes" ) << 2;
         QTest::newRow( "during a norm plot" ) << 3;
      }

      void acceptedSolutionStopsRunningWork()
      {
         QFETCH( int, when );

         std::unique_ptr<US_2dsa> mainw = switch_window( kSaltRun );
         QVERIFY( open_controls( *mainw ) );
         QPointer<US_AnalysisControl2D> controls = mainw->analcd;

         bool                           accepted = false;
         int                            frames   = -1; // Event processing methods on the stack
         auto                           accept   = [&]()
         {
            if ( !accepted )
            {
               frames   = controls->pumping;
               accepted = choose_solution( mainw->pb_solution, switchSolutions[kPlainRun], true );
            }
         };

         if ( when == 0 )
         {
            controls->start();
            accept();
         }
         else if ( when == 1 || when == 2 )
         {
            // completed_process() reports full progress, processes events and then reads
            // the processor.  Accept from that report, or from an event handled there.
            connect( controls.data(),
                     &US_AnalysisControl2D::fit_progress_s,
                     mainw.get(),
                     [&]( int step, int total )
                     {
                        if ( step == total && step > 0 && controls->processor != nullptr &&
                             qobject_cast<US_2dsaProcess*>( sender() ) == nullptr && !mainw->pb_save->isEnabled() )
                        {
                           if ( when == 1 )
                           {
                              accept();
                           }
                           else
                           {
                              QTimer::singleShot( 0, mainw.get(), accept );
                           }
                        }
                     } );
            controls->start();
         }
         else
         {
            controls->calculate_norms();
            QVERIFY( !controls->findChildren<WorkerThreadCalcNorm*>().isEmpty() );
            accept();
         }

         QTRY_VERIFY_WITH_TIMEOUT( accepted, 120000 );
         QTRY_VERIFY( controls.isNull() );
         QVERIFY( when == 0 || when == 3 || frames > 0 );
         QTest::qWait( 2000 );
         QVERIFY( !mainw->pb_save->isEnabled() );
         QVERIFY( !mainw->pb_view->isEnabled() );
         QVERIFY( mainw->models.isEmpty() );
         QVERIFY( mainw->sdata.scanData.isEmpty() );
         QVERIFY( mainw->findChildren<US_show_norm*>().isEmpty() );
      }

      // Loading data replaces what an open Fit Control was prepared from
      void loadingDataClosesFitControl()
      {
         const QString runID  = dset.run_data.runID;
         const QString runDir = US_Settings::resultDir() + "/" + runID;
         QVERIFY( QDir().mkpath( runDir ) );
         for ( const QString& name : QDir( work.path() ).entryList( QDir::Files ) )
         {
            QFile::remove( runDir + "/" + name );
            QVERIFY( QFile::copy( work.filePath( name ), runDir + "/" + name ) );
         }
         const QString element = QString( "<solution id=\"1\" guid=\"%1\" desc=\"Solution\"/>\n" );
         QVERIFY( write_experiment( runID, element.arg( switchSolutions[kSaltRun] ) ) );
         // The loader lists velocity experiments only
         QFile experiment( runDir + "/" + runID + ".RI.xml" );
         QVERIFY( experiment.open( QIODevice::ReadWrite ) );
         QByteArray xml = experiment.readAll();
         xml.replace( "<experiment>", "<experiment type=\"velocity\">" );
         experiment.resize( 0 );
         experiment.seek( 0 );
         experiment.write( xml );
         experiment.close();

         std::unique_ptr<US_2dsa> mainw = switch_window( kSaltRun );
         QVERIFY( open_controls( *mainw ) );
         QPointer<US_AnalysisControl2D> controls = mainw->analcd;

         bool                           loaded = false;
         int                            tries  = 0;
         QTimer                         pick;
         connect( &pick,
                  &QTimer::timeout,
                  this,
                  [&]()
                  {
                     auto* loader = qobject_cast<US_DataLoader*>( QApplication::activeModalWidget() );
                     if ( loader == nullptr )
                     {
                        return;
                     }
                     auto* tree = loader->findChild<QTreeWidget*>();
                     if ( tree != nullptr && tree->topLevelItemCount() > 0 )
                     {
                        pick.stop();
                        loaded = true;
                        tree->setCurrentItem( tree->topLevelItem( 0 ) );
                        QMetaObject::invokeMethod( loader, "accepted" );
                     }
                     else if ( ++tries > 500 )
                     { // Nothing listed:  fail rather than wait
                        pick.stop();
                        loader->reject();
                     }
                  } );
         pick.start( 20 );
         mainw->load(); // the interactive path, as the Load Experiment button
         pick.stop();
         QVERIFY( loaded );
         QVERIFY( mainw->dataLoaded );

         QTRY_VERIFY( controls.isNull() );
         QVERIFY( mainw->analcd.isNull() );
      }

      // Each norm plot releases its workers, and with them the shared gradient tables
      void normPlotsReleaseTheirWorkers()
      {
         std::unique_ptr<US_2dsa> mainw = switch_window( kSaltRun );
         QVERIFY( open_controls( *mainw ) );
         US_AnalysisControl2D* controls = mainw->analcd;

         QVector<double>       first;
         for ( int plot = 0; plot < 3; plot++ )
         {
            QVERIFY( plot_norms( controls ) );
            QTest::qWait( 200 );
            QCOMPARE( controls->findChildren<WorkerThreadCalcNorm*>().size(), 0 );
            if ( plot == 0 )
            {
               first = norms_of( controls );
               QVERIFY( !first.isEmpty() );
            }
            QVERIFY( same_values( norms_of( controls ), first ) );
         }
      }

   private:
      // A main window with one triple whose experiment names this run's solution
      std::unique_ptr<US_2dsa> switch_window( const QString& runID )
      {
         US_Settings::set_default_data_location_override( US_Disk_DB_Controls::Disk );
         auto mainw = std::make_unique<US_2dsa>();
         US_Settings::clear_default_data_location_override();

         US_DataIO::EditedData data = switchDset.run_data;
         data.runID                 = runID;
         data.baseline              = data.xvalues.last() - 0.05;
         mainw->dataList << data;
         mainw->allExcls.resize( 1 );
         mainw->noiflags.fill( -1, 1 );
         mainw->tinoises.resize( 1 );
         mainw->rinoises.resize( 1 );
         mainw->dataLoaded = true;
         mainw->exp_steps  = false;

         const QSignalBlocker blocker( mainw->lw_triples );
         mainw->lw_triples->addItem( runID );
         mainw->lw_triples->setCurrentRow( 0 );
         mainw->edata            = &mainw->dataList[0];
         mainw->us_gmp_auto_mode = true; // update() dismisses any warning box
         mainw->update( 0 );
         mainw->us_gmp_auto_mode = false;
         mainw->pb_solution->setEnabled( true );
         return mainw;
      }

      // Open Fit Control with a small grid
      bool open_controls( US_2dsa& mainw )
      {
         mainw.open_fitcntl();
         US_AnalysisControl2D* controls = mainw.analcd;
         if ( controls == nullptr )
         {
            return false;
         }
         controls->ck_autoplt->setChecked( false );
         controls->ct_lolimits->setValue( 2.0 );
         controls->ct_uplimits->setValue( 8.0 );
         controls->ct_lolimitk->setValue( 1.2 );
         controls->ct_uplimitk->setValue( 1.4 );
         controls->ct_nstepss->setValue( 12 );
         controls->ct_nstepsk->setValue( 2 );
         controls->ct_thrdcnt->setValue( 2 );
         return true;
      }

      static QVector<double> norms_of( const US_AnalysisControl2D* controls )
      {
         QVector<double> norms;
         for ( const auto& component : controls->model2.components )
         {
            norms << component.signal_concentration;
         }
         return norms;
      }

      // "Plot Norm Grid", until its window shows
      bool plot_norms( US_AnalysisControl2D* controls )
      {
         const US_show_norm* previous = controls->analcd1;
         controls->calculate_norms();
         return QTest::qWaitFor( [&]() { return controls->analcd1 != previous; }, 120000 );
      }

      // "Start Fit" and "Plot Norm Grid" with the open controls
      bool fit_and_plot_norms( US_2dsa& mainw, FitOutcome& outcome )
      {
         US_AnalysisControl2D* controls = mainw.analcd;
         controls->start();
         if ( !QTest::qWaitFor( [&]() { return mainw.pb_save->isEnabled(); }, 120000 ) )
         {
            return false;
         }
         outcome            = FitOutcome();
         const auto& loaded = mainw.dset;
         for ( const auto& component : loaded.solution_rec.buffer.cosed_component )
         {
            outcome.components << component.name;
         }
         outcome.mesh = loaded.simparams.meshType;
         outcome.grid = loaded.simparams.gridType;
         for ( const auto& component : mainw.model.components )
         {
            outcome.fitted << component.s << component.f_f0 << component.signal_concentration;
         }
         if ( !plot_norms( controls ) )
         {
            return false;
         }
         outcome.norms = norms_of( controls );
         return !outcome.fitted.isEmpty() && !outcome.norms.isEmpty();
      }

      QTemporaryDir        work;
      US_SolveSim::DataSet dset;
      US_SolveSim::DataSet switchDset;
};

US3_GUI_TEST_MAIN( US_2dsaAnalysisControlGuiTest )

#include "test_us_2dsa_analysis_control_gui.moc"
