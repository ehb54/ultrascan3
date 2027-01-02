//! \file test_us_astfem_rsa_threads.cpp
// test_us_astfem_rsa_threads.cpp - ASTFEM solves that share a process:
//  solves in threads must not share scratch storage, and a solve without a
//  loaded timestate must use the speed profile of its own experiment.
#include "qt_test_base.h"
#include "us3_test_io.h"
#include "us_astfem_math.h"
#include "us_astfem_rsa.h"
#include "us_constants.h"
#include "us_dataIO.h"
#include "us_model.h"
#include "us_settings.h"
#include "us_simparms.h"
#include "us_time_state.h"
#include <QDir>
#include <QFile>
#include <QStringList>
#include <QTemporaryDir>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

namespace
{
//! One single-speed experiment and one species, simulated without a loaded
//!  timestate
struct Experiment
{
      int    rpm;
      double hours;
      double sval;
      double dval;
      bool   fixed_grid;
};

// Speed step, scans and simulation parameters of an experiment;  no
//  timestate is loaded.  Channel 'A' (not a simulation):  the timestate
//  then derives the acceleration from the scans, as for measured data,
//  and a speed profile of another experiment changes the result.
void setup( const Experiment& exp, US_SimulationParameters& sp, US_DataIO::RawData& rdata )
{
   const int    nscans = 20;
   const double delay  = 240.0;
   const double durat  = exp.hours * 3600.0;

   sp                   = US_SimulationParameters();
   sp.simpoints         = 200;
   sp.radial_resolution = 0.005;
   sp.meniscus          = 5.8;
   sp.bottom            = 7.2;
   sp.bottom_position   = 7.2;
   sp.temperature       = NORMAL_TEMP;
   sp.sim               = true;
   sp.gridType          = exp.fixed_grid ? US_SimulationParameters::FIXED : US_SimulationParameters::MOVING;

   US_SimulationParameters::SpeedProfile& step = sp.speed_step[0];
   step.duration_hours                         = (int) exp.hours;
   step.duration_minutes                       = ( exp.hours - (int) exp.hours ) * 60.0;
   step.delay_hours                            = 0;
   step.delay_minutes                          = delay / 60.0;
   step.scans                                  = nscans;
   step.rotorspeed                             = exp.rpm;
   step.set_speed                              = exp.rpm;
   step.avg_speed                              = exp.rpm;
   step.acceleration                           = 400;
   step.acceleration_flag                      = true;

   rdata         = US_DataIO::RawData();
   rdata.type[0] = 'R';
   rdata.type[1] = 'A';
   memset( rdata.rawGUID, 0, sizeof( rdata.rawGUID ) );
   rdata.cell        = 1;
   rdata.channel     = 'A';
   rdata.description = "Synthetic";
   for ( double rr = sp.meniscus; rr <= sp.bottom + 1.0e-9; rr += sp.radial_resolution )
   {
      rdata.xvalues << rr;
   }

   for ( int ss = 0; ss < nscans; ss++ )
   {
      US_DataIO::Scan scan;
      scan.temperature = NORMAL_TEMP;
      scan.rpm         = exp.rpm;
      scan.seconds     = (double) qRound( delay + ( durat - delay ) * ( ss + 1 ) / nscans );
      scan.omega2t     = US_AstfemMath::calc_omega2t( 0.0, 0.0, 0.0, exp.rpm, step.acceleration, scan.seconds );
      scan.wavelength  = 280.0;
      scan.plateau     = 0.0;
      scan.delta_r     = sp.radial_resolution;
      scan.nz_stddev   = false;
      scan.rvalues.fill( 0.0, rdata.xvalues.size() );
      rdata.scanData << scan;
   }
   US_SimulationParameters::computeSpeedSteps( &rdata.scanData, sp.speed_step );
}

// The one-species model of an experiment
US_Model makeModel( const Experiment& exp )
{
   US_Model model;
   model.components.resize( 1 );
   US_Model::SimulationComponent& sc = model.components[0];
   sc.s                              = exp.sval;
   sc.D                              = exp.dval;
   sc.vbar20                         = TYPICAL_VBAR;
   sc.f_f0                           = 0.0;
   sc.mw                             = 0.0;
   sc.f                              = 0.0;
   sc.signal_concentration           = 1.0;
   return model;
}

// All values of simulation data, scan-major
QVector<double> values( US_DataIO::RawData& rdata )
{
   QVector<double> vals;
   for ( int ss = 0; ss < rdata.scanCount(); ss++ )
   {
      for ( int rr = 0; rr < rdata.pointCount(); rr++ )
      {
         vals << rdata.value( ss, rr );
      }
   }
   return vals;
}

// All simulated values of an experiment, scan-major;  rc, if given, gets
//  the return code of calculate()
QVector<double> simulate( const Experiment& exp, int* rc = nullptr )
{
   US_Model                model = makeModel( exp );
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setup( exp, sp, rdata );

   US_Astfem_RSA astfem( model, sp );
   astfem.set_debug_flag( 0 );
   const int status = astfem.calculate( rdata );
   if ( rc != nullptr )
   {
      *rc = status;
   }
   return values( rdata );
}

// Index of the first value that differs bitwise, or -1
int firstDifference( const QVector<double>& aa, const QVector<double>& bb )
{
   if ( aa.size() != bb.size() )
   {
      return 0;
   }
   for ( int ii = 0; ii < aa.size(); ii++ )
   {
      if ( std::memcmp( &aa[ii], &bb[ii], sizeof( double ) ) != 0 )
      {
         return ii;
      }
   }
   return -1;
}

// All simulated values of an experiment with a number of simulation points,
//  optionally on the simulation grid (radii and values)
QVector<double> solve( const Experiment& exp, int simpoints, bool simout = false )
{
   US_Model                model = makeModel( exp );
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setup( exp, sp, rdata );
   sp.simpoints = simpoints;

   US_Astfem_RSA astfem( model, sp );
   astfem.set_debug_flag( 0 );
   astfem.set_simout_flag( simout );
   EXPECT_EQ( astfem.calculate( rdata ), 0 );
   return rdata.xvalues + values( rdata );
}

// The result of solve() on a new thread, which has no storage of an earlier
//  solve
QVector<double> solveOnNewThread( const Experiment& exp, int simpoints, bool simout = false )
{
   QVector<double> result;
   std::thread     worker( [&]() { result = solve( exp, simpoints, simout ); } );
   worker.join();
   return result;
}

// Where a temporary timestate goes in this build variant
QString timestateBase()
{
#ifdef NO_DB
   return QDir::tempPath();
#else
   return US_Settings::tmpDir();
#endif
}

QStringList timestateDirs()
{
   return QDir( timestateBase() ).entryList( QStringList{ "us3-tmst-*" }, QDir::AllEntries | QDir::NoDotAndDotDot );
}

// Experiments with different speed profiles, both moving and fixed grids,
//  and a floating species (moving mesh to the left)
const std::vector<Experiment> experiments = {
   { 50000, 2.0, 4.0e-13, 6.0e-7, false },
   { 30000, 5.0, 4.0e-13, 6.0e-7, false },
   { 40000, 2.5, 7.0e-13, 4.0e-7, true },
   { 45000, 2.0, -2.0e-13, 5.0e-7, false },
};
} // namespace

// Environment variables that set the system temporary directory
const char* const tmp_env_names[] = { "TMPDIR", "TMP", "TEMP" };

// The system temporary directory is shared with other test processes (ctest
//  --parallel), whose timestate directories come and go in it.  Each test
//  gets one of its own:  TMPDIR (Unix) and TMP/TEMP (Windows) are read by
//  QDir::tempPath() at every call.
class TestUSAstfemRsaThreads : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         tmpdir_ = std::make_unique<QTemporaryDir>( QDir::tempPath() + "/us3-astfem-test-XXXXXX" );
         ASSERT_TRUE( tmpdir_->isValid() );

         for ( const char* name : tmp_env_names )
         {
            ASSERT_TRUE( environment_.set( name, QFile::encodeName( tmpdir_->path() ) ) );
         }
         ASSERT_EQ( QDir( QDir::tempPath() ).canonicalPath(), QDir( tmpdir_->path() ).canonicalPath() );
      }

      void TearDown() override
      {
         EXPECT_TRUE( environment_.restore() );
         tmpdir_.reset();
         QtTestBase::TearDown();
      }

   private:
      std::unique_ptr<QTemporaryDir> tmpdir_;
      Us3EnvironmentGuard            environment_;
};

// A solve without a loaded timestate gets the speed profile of its own
//  experiment, also right after another experiment in the same process
//  (within the same second)
TEST_F( TestUSAstfemRsaThreads, TimestateIsPerExperiment )
{
   const Experiment&     aa    = experiments[0];
   const Experiment&     bb    = experiments[1];
   const QVector<double> alone = simulate( bb );
   ASSERT_GT( alone.size(), 0 );

   for ( int pass = 0; pass < 3; pass++ )
   {
      simulate( aa );
      const QVector<double> after = simulate( bb );
      EXPECT_EQ( firstDifference( after, alone ), -1 ) << "pass " << pass;
   }
}

// The temporary timestate of a solve is not left behind
TEST_F( TestUSAstfemRsaThreads, TimestateFromSpeedstepsLeavesNoFiles )
{
   const QStringList       before = timestateDirs();

   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setup( experiments[0], sp, rdata );
   ASSERT_EQ( sp.tsobj, nullptr );

   EXPECT_GT( US_AstfemMath::timestate_from_speedsteps( sp, rdata ), 0 );
   ASSERT_NE( sp.tsobj, nullptr );
   EXPECT_GT( sp.tsobj->time_count(), 0 );
   EXPECT_EQ( sp.sim_speed_prof[0].rotorspeed, experiments[0].rpm );

   simulate( experiments[1] );
   EXPECT_EQ( timestateDirs(), before );
}

// Without a usable temporary directory, no timestate can be built:  the
//  helper reports it and leaves no speed profile, and a solve fails cleanly
//  (a new US_SimulationParameters has one default speed profile entry, which
//  must not be mistaken for a loaded profile)
TEST_F( TestUSAstfemRsaThreads, NoUsableTempDirFailsCleanly )
{
   // A directory cannot be made below a regular file
   QTemporaryDir holder;
   ASSERT_TRUE( holder.isValid() );
   const QVector<double> expected = solveOnNewThread( experiments[1], 200 );
   const QString         blocker  = holder.path() + "/not-a-dir";
   {
      QFile file( blocker );
      ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
   }
   const QString unusable = blocker + "/tmp";

   const QString saved_tmpdir = US_Settings::tmpDir();
   US_Settings::set_tmpDir( unusable );
   // The fallback uses QDir::tempPath(). Point it at the existing file itself:
   //  a missing TMPDIR gives an empty temp path, which falls back to "/" and
   //  is writable when the tests run as root.
   for ( const char* name : tmp_env_names )
   {
      qputenv( name, QFile::encodeName( blocker ) );
   }

   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setup( experiments[0], sp, rdata );
   EXPECT_EQ( US_AstfemMath::timestate_from_speedsteps( sp, rdata ), -1 );
   EXPECT_EQ( sp.sim_speed_prof.size(), 0 );

   int rc = 0;
   simulate( experiments[0], &rc );
   EXPECT_EQ( rc, -1 );

   US_Settings::set_tmpDir( saved_tmpdir ); // TearDown restores the environment

   // The failed solve leaves nothing behind for the next one on the thread
   EXPECT_EQ( firstDifference( solve( experiments[1], 200 ), expected ), -1 );
}

TEST_F( TestUSAstfemRsaThreads, MissingSystemTempPathNeverFallsBackToFilesystemRoot )
{
   const QString missing = US_Settings::workBaseDir() + "/missing/system-temp";
   ASSERT_FALSE( QFileInfo::exists( missing ) );
   // A regular file prevents the configured path from being created.
   const QString blocker = US_Settings::workBaseDir() + "/temp-blocker";
   ASSERT_TRUE( us3WriteTestFile( blocker, "blocker" ) );
   US_Settings::set_tmpDir( blocker + "/configured" );
   for ( const char* name : tmp_env_names )
   {
      ASSERT_TRUE( qputenv( name, QFile::encodeName( missing ) ) );
   }
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setup( experiments[0], sp, rdata );
   EXPECT_EQ( US_AstfemMath::timestate_from_speedsteps( sp, rdata ), -1 );
   EXPECT_TRUE( sp.sim_speed_prof.isEmpty() );
   EXPECT_FALSE( QFileInfo::exists( missing ) );
}

// Qt5 reports a missing system temporary directory as an empty path; Qt6
// reports the path itself. Test the template choice directly so a regression
// fails with either Qt version, as any user.
TEST( TimestateDirTemplates, EmptyDirectoriesNeverYieldATemplateAtTheFilesystemRoot )
{
   EXPECT_TRUE( US_AstfemMath::timestate_dir_templates( "", "" ).isEmpty() );
   EXPECT_EQ( US_AstfemMath::timestate_dir_templates( "/configured", "" ), QStringList{ "/configured/us3-tmst-XXXXXX" } );
   EXPECT_EQ( US_AstfemMath::timestate_dir_templates( "", "/system" ), QStringList{ "/system/us3-tmst-XXXXXX" } );
}

TEST( TimestateDirTemplates, ConfiguredDirectoryIsTriedBeforeADistinctSystemDirectory )
{
   EXPECT_EQ( US_AstfemMath::timestate_dir_templates( "/configured", "/system" ),
              ( QStringList{ "/configured/us3-tmst-XXXXXX", "/system/us3-tmst-XXXXXX" } ) );
   EXPECT_EQ( US_AstfemMath::timestate_dir_templates( "/same", "/same" ), QStringList{ "/same/us3-tmst-XXXXXX" } );
}

TEST_F( TestUSAstfemRsaThreads, InvalidConfiguredTempUsesValidSystemDirectory )
{
   const QString systemTemp = QDir::tempPath();
   ASSERT_TRUE( QDir( systemTemp ).exists() );
   const QStringList before  = QDir( systemTemp ).entryList( { "us3-tmst-*" }, QDir::Dirs );
   const QString     blocker = US_Settings::workBaseDir() + "/configured-temp-blocker";
   ASSERT_TRUE( us3WriteTestFile( blocker, "blocker" ) );
   US_Settings::set_tmpDir( blocker + "/tmp" );
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setup( experiments[0], sp, rdata );
   EXPECT_GT( US_AstfemMath::timestate_from_speedsteps( sp, rdata ), 0 );
   EXPECT_FALSE( sp.sim_speed_prof.isEmpty() );
   EXPECT_EQ( QDir( systemTemp ).entryList( { "us3-tmst-*" }, QDir::Dirs ), before );
}

// A timestate whose definitions file is missing loads no speed profile:
//  the load reports failure rather than a count of zero steps
TEST_F( TestUSAstfemRsaThreads, TimestateWithoutDefinitionsFailsToLoad )
{
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setup( experiments[0], sp, rdata );

   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );
   const QString tmst = dir.path() + "/run.time_state.tmst";
   ASSERT_GT( US_AstfemMath::writetimestate( tmst, sp, rdata ), 0 );
   ASSERT_TRUE( QFile::remove( dir.path() + "/run.time_state.xml" ) );

   EXPECT_EQ( sp.simSpeedsFromTimeState( tmst ), -1 );
   EXPECT_EQ( sp.tsobj, nullptr );
   EXPECT_EQ( sp.sim_speed_prof.size(), 0 );
}

// Solves in threads that share one simparams with no timestate loaded (as
//  US_ThreadWorker does):  one of them builds the timestate, the
//  others use it, and all give the values of the same solve alone.  Without
//  the lock around the timestate build this aborts in 3 of 3 runs.
TEST_F( TestUSAstfemRsaThreads, SharedSimparamsWithoutTimestate )
{
   const Experiment&     exp      = experiments[0];
   const QVector<double> expected = simulate( exp );
   ASSERT_GT( expected.size(), 0 );

   for ( int pass = 0; pass < 40; pass++ )
   {
      US_SimulationParameters shared;
      US_DataIO::RawData      rdata;
      setup( exp, shared, rdata );
      ASSERT_EQ( shared.tsobj, nullptr );
      shared.sim = ( rdata.channel == 'S' ); // Set by the owner, as us_fematch does

      const int                       nthreads = 8;
      std::vector<US_DataIO::RawData> sims( nthreads, rdata );
      std::vector<int>                rcs( nthreads, 1 );
      std::vector<std::thread>        workers;
      for ( int tt = 0; tt < nthreads; tt++ )
      {
         workers.emplace_back(
            [tt, &exp, &shared, &sims, &rcs]()
            {
               US_Model      model = makeModel( exp );
               US_Astfem_RSA astfem( model, shared );
               astfem.set_debug_flag( 0 );
               rcs[tt] = astfem.calculate( sims[tt] );
            } );
      }
      for ( std::thread& worker : workers )
      {
         worker.join();
      }

      EXPECT_NE( shared.tsobj, nullptr );
      for ( int tt = 0; tt < nthreads; tt++ )
      {
         EXPECT_EQ( rcs[tt], 0 ) << "pass " << pass << " thread " << tt;
         EXPECT_EQ( firstDifference( values( sims[tt] ), expected ), -1 ) << "pass " << pass << " thread " << tt;
      }
   }
}

// Solves in threads, each of its own experiment and without a loaded
//  timestate, give the same values as the same solves one after another
TEST_F( TestUSAstfemRsaThreads, ThreadsMatchSerial )
{
   std::vector<QVector<double>> expected;
   for ( const Experiment& exp : experiments )
   {
      expected.push_back( simulate( exp ) );
      ASSERT_GT( expected.back().size(), 0 );
   }

   const int nrepeat = 3;
   const int nexps   = (int) experiments.size();
   for ( int pass = 0; pass < 2; pass++ )
   {
      std::vector<QVector<double>> results( nexps * nrepeat );
      std::vector<std::thread>     workers;
      for ( int tt = 0; tt < nexps * nrepeat; tt++ )
      {
         workers.emplace_back( [tt, nexps, &results]() { results[tt] = simulate( experiments[tt % nexps] ); } );
      }
      for ( std::thread& worker : workers )
      {
         worker.join();
      }

      for ( int tt = 0; tt < nexps * nrepeat; tt++ )
      {
         EXPECT_EQ( firstDifference( results[tt], expected[tt % nexps] ), -1 )
            << "pass " << pass << " thread " << tt << " experiment " << tt % nexps;
      }
   }
}

// A solve on the experiment grid keeps only the simulated scans around the
//  experiment scans, and ends after the last of them.  It must give the same
//  values as interpolating the complete simulation.
TEST_F( TestUSAstfemRsaThreads, KeptScansMatchTheCompleteSimulation )
{
   for ( const Experiment& exp : experiments )
   {
      for ( const bool use_time : { true, false } )
      {
         US_Model                model = makeModel( exp );
         US_SimulationParameters sp;
         US_DataIO::RawData      rdata;
         setup( exp, sp, rdata );
         US_DataIO::RawData      complete = rdata;

         US_AstfemMath::MfemData expdata;
         expdata.radius = rdata.xvalues;
         for ( const US_DataIO::Scan& scan : rdata.scanData )
         {
            US_AstfemMath::MfemScan escan;
            escan.time      = scan.seconds;
            escan.omega_s_t = scan.omega2t;
            escan.conc      = scan.rvalues;
            expdata.scan << escan;
         }

         US_Astfem_RSA fitted( model, sp );
         fitted.setTimeInterpolation( use_time );
         ASSERT_EQ( fitted.calculate( rdata ), 0 );

         US_Astfem_RSA simulated( model, sp );
         simulated.set_simout_flag( true );
         ASSERT_EQ( simulated.calculate( complete ), 0 );
         ASSERT_GT( complete.scanCount(), rdata.scanCount() );

         US_AstfemMath::MfemData simdata;
         simdata.radius = complete.xvalues;
         for ( const US_DataIO::Scan& scan : complete.scanData )
         {
            US_AstfemMath::MfemScan sscan;
            sscan.time      = scan.seconds;
            sscan.omega_s_t = scan.omega2t;
            sscan.conc      = scan.rvalues;
            ASSERT_EQ( sscan.conc.size(), simdata.radius.size() );
            simdata.scan << sscan;
         }
         ASSERT_EQ( US_AstfemMath::interpolate( expdata, simdata, use_time ), 0 );

         QVector<double> expected;
         for ( const US_AstfemMath::MfemScan& scan : expdata.scan )
         {
            expected << scan.conc;
         }
         EXPECT_GT( *std::max_element( expected.cbegin(), expected.cend() ), 0.5 );
         EXPECT_EQ( firstDifference( values( rdata ), expected ), -1 ) << exp.rpm << " rpm, use_time " << use_time;
      }
   }
}

// With two rotor speeds, each step keeps the simulated scans around its own
//  experiment scans, and only the last step ends early.  So leaving scans out,
//  here the later ones of both steps, does not change those that stay.
TEST_F( TestUSAstfemRsaThreads, ScansDoNotDependOnOthersAtTwoSpeeds )
{
   for ( const bool fixed_grid : { true, false } )
   {
      for ( const bool use_time : { true, false } )
      {
         const Experiment        exp   = { 25000, 3.0, 6.0e-13, 5.0e-7, fixed_grid };
         US_Model                model = makeModel( exp );
         US_SimulationParameters sp;
         US_DataIO::RawData      all;
         setup( exp, sp, all );

         // The second step:  as many scans at a higher speed
         const int       nscans = all.scanCount();
         US_DataIO::Scan end    = all.scanData.last();
         for ( int ss = 0; ss < nscans; ss++ )
         {
            US_DataIO::Scan scan = all.scanData[ss];
            scan.rpm             = 45000;
            scan.seconds         = end.seconds + 300.0 + 400.0 * ss;
            scan.omega2t         = US_AstfemMath::calc_omega2t( end.omega2t, exp.rpm, end.seconds, scan.rpm, 400, scan.seconds );
            all.scanData << scan;
         }
         US_SimulationParameters::computeSpeedSteps( &all.scanData, sp.speed_step );
         ASSERT_EQ( sp.speed_step.size(), 2 );

         const QVector<int> kept = { 0, 5, 10, nscans, nscans + 4 };
         US_DataIO::RawData some = all;
         some.scanData.clear();
         for ( const int ss : kept )
         {
            some.scanData << all.scanData[ss];
         }

         // The second solve uses the speed steps and the timestate of the first
         US_Astfem_RSA astfem( model, sp );
         astfem.setTimeInterpolation( use_time );
         ASSERT_EQ( astfem.calculate( all ), 0 );
         ASSERT_EQ( astfem.calculate( some ), 0 );

         for ( int kk = 0; kk < kept.size(); kk++ )
         {
            const QVector<double>& expected = all.scanData[kept[kk]].rvalues;
            EXPECT_GT( *std::max_element( expected.begin(), expected.end() ), 0.5 );
            EXPECT_EQ( firstDifference( some.scanData[kk].rvalues, expected ), -1 )
               << "scan " << kept[kk] << ", fixed grid " << fixed_grid << ", use_time " << use_time;
         }
      }
   }
}

// A solve reuses the storage of the thread's earlier solve, whatever its size,
//  grid type or direction of sedimentation:  nothing of it may show
TEST_F( TestUSAstfemRsaThreads, ReusedStorageDoesNotChangeTheResult )
{
   struct Run
   {
         int  exp;
         int  simpoints;
         bool simout;
   };
   // Large before small and the other way around, fixed and both moving grids
   const std::vector<Run> runs = { { 2, 600, false }, { 0, 100, false }, { 1, 400, false }, { 3, 100, false }, { 0, 200, true },
                                   { 3, 600, false }, { 2, 100, false }, { 0, 200, false }, { 1, 100, false }, { 0, 200, false } };

   std::vector<QVector<double>> expected;
   for ( const Run& run : runs )
   {
      expected.push_back( solveOnNewThread( experiments[run.exp], run.simpoints, run.simout ) );
   }

   for ( size_t ii = 0; ii < runs.size(); ii++ )
   {
      const Run& run = runs[ii];
      EXPECT_EQ( firstDifference( solve( experiments[run.exp], run.simpoints, run.simout ), expected[ii] ), -1 ) << "run " << ii;
   }
}

// A solve that is stopped leaves nothing behind for the next one on the thread
TEST_F( TestUSAstfemRsaThreads, AStoppedSolveDoesNotChangeTheNextResult )
{
   const QVector<double>   expected = solveOnNewThread( experiments[1], 200 );
   US_Model                model    = makeModel( experiments[0] );
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setup( experiments[0], sp, rdata );

   for ( const bool simout : { false, true } )
   {
      US_Astfem_RSA astfem( model, sp );
      astfem.set_simout_flag( simout );
      astfem.setStopFlag( true );
      ASSERT_EQ( astfem.calculate( rdata ), 1 );
      EXPECT_EQ( firstDifference( solve( experiments[1], 200 ), expected ), -1 ) << "simout " << simout;
   }
}

// The caller owns a result:  a later solve on the thread must not change it,
//  and data that shares its readings with the input keeps them
TEST_F( TestUSAstfemRsaThreads, ResultsBelongToTheCaller )
{
   US_Model                model = makeModel( experiments[0] );
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setup( experiments[0], sp, rdata );
   const US_DataIO::RawData input = rdata;

   US_Astfem_RSA            astfem( model, sp );
   ASSERT_EQ( astfem.calculate( rdata ), 0 );
   US_DataIO::RawData    result = rdata; // Shares the readings
   const QVector<double> first  = values( rdata );
   ASSERT_GT( *std::max_element( first.cbegin(), first.cend() ), 0.5 );

   for ( const US_DataIO::Scan& scan : input.scanData )
   {
      EXPECT_EQ( scan.rvalues.count( 0.0 ), scan.rvalues.size() );
   }

   // The second solve adds to the readings of the first, in place where it can
   ASSERT_EQ( astfem.calculate( rdata ), 0 );
   ASSERT_EQ( astfem.calculate( rdata ), 0 );
   EXPECT_EQ( firstDifference( values( result ), first ), -1 );
}

#ifndef NO_DB
// A slot of a progress signal may run another solve on the same thread (a GUI
//  does, when it handles events).  Neither solve may disturb the other.
TEST_F( TestUSAstfemRsaThreads, SolveInsideAProgressSlotDisturbsNeither )
{
   for ( const int outer_exp : { 0, 2, 3 } )
   {
      // While the rotor accelerates and at constant speed
      for ( const int at_step : { 10, 130 } )
      {
         const Experiment&       outer          = experiments[outer_exp];
         const Experiment&       inner          = experiments[( outer_exp + 1 ) % experiments.size()];
         const QVector<double>   expected_outer = solveOnNewThread( outer, 200 );
         const QVector<double>   expected_inner = solveOnNewThread( inner, 300 );
         US_Model                model          = makeModel( outer );
         US_SimulationParameters sp;
         US_DataIO::RawData      rdata;
         setup( outer, sp, rdata );

         US_Astfem_RSA   astfem( model, sp );
         int             steps = 0;
         QVector<double> inner_result;
         QObject::connect( &astfem,
                           &US_Astfem_RSA::current_speed,
                           &astfem,
                           [&]( int )
                           {
                              if ( ++steps == at_step )
                              {
                                 inner_result = solve( inner, 300 );
                              }
                           } );
         ASSERT_EQ( astfem.calculate( rdata ), 0 );

         ASSERT_GE( steps, at_step );
         EXPECT_EQ( firstDifference( rdata.xvalues + values( rdata ), expected_outer ), -1 )
            << "outer " << outer_exp << " at step " << at_step;
         EXPECT_EQ( firstDifference( inner_result, expected_inner ), -1 ) << "inner of " << outer_exp << " at step " << at_step;
      }
   }
}

// A connected receiver still gets the rotor speed of each time step (a
//  progress display does), and does not change the solution
TEST_F( TestUSAstfemRsaThreads, ReportsEachTimeStepToAReceiver )
{
   const Experiment&       exp      = experiments[0];
   const QVector<double>   expected = simulate( exp );
   US_Model                model    = makeModel( exp );
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setup( exp, sp, rdata );

   US_Astfem_RSA    astfem( model, sp );
   std::vector<int> speeds;
   QObject::connect( &astfem, &US_Astfem_RSA::current_speed, &astfem, [&speeds]( int speed ) { speeds.push_back( speed ); } );
   ASSERT_EQ( astfem.calculate( rdata ), 0 );

   // The rotor accelerates in 1-second steps, then stays at its speed
   const double accel    = sp.speed_step[0].acceleration;
   const auto   ramping  = std::count_if( speeds.begin(), speeds.end(), [&exp]( int speed ) { return speed < exp.rpm; } );
   const auto   constant = static_cast<std::ptrdiff_t>( speeds.size() ) - ramping;
   EXPECT_NEAR( static_cast<double>( ramping ), exp.rpm / accel, 1.0 );
   EXPECT_GE( constant, rdata.scanCount() );
   ASSERT_FALSE( speeds.empty() );
   EXPECT_LT( speeds.front(), 1000 );
   EXPECT_TRUE( std::is_sorted( speeds.begin(), speeds.end() ) );
   EXPECT_NEAR( speeds.back(), exp.rpm, 1 );
   EXPECT_EQ( firstDifference( values( rdata ), expected ), -1 );
}

// A movie that is stopped reports the time of the last completed step, not
//  that of the end of the acceleration or of the speed step
TEST_F( TestUSAstfemRsaThreads, AStoppedMovieReportsTheLastCompletedStep )
{
   const Experiment& exp = experiments[0];
   for ( const bool accel : { true, false } )
   {
      for ( const bool simout : { false, true } )
      {
         SCOPED_TRACE( QString( "accel %1, simout %2" ).arg( accel ).arg( simout ).toStdString() );
         US_Model                model = makeModel( exp );
         US_SimulationParameters sp;
         US_DataIO::RawData      rdata;
         setup( exp, sp, rdata );

         US_Astfem_RSA astfem( model, sp );
         astfem.set_movie_flag( true );
         astfem.set_simout_flag( simout );

         // The rotor accelerates in 1-second steps, for less than 150 seconds.
         //  The stop is seen after the step that follows the request.
         std::vector<double> times;
         int                 steps    = 0;
         int                 stop_at  = 0; // Steps done when the stop was asked for
         double              expected = 0.0;
         QObject::connect( &astfem, &US_Astfem_RSA::current_speed, &astfem, [&steps]( int ) { steps++; } );
         QObject::connect( &astfem,
                           &US_Astfem_RSA::new_time,
                           &astfem,
                           [&]( double time )
                           {
                              times.push_back( time );
                              if ( stop_at > 0 || ( accel ? times.size() < 5 : time < 500.0 ) )
                              {
                                 return;
                              }
                              stop_at  = steps;
                              expected = accel ? time + 1.0 : 2.0 * time - times[times.size() - 2];
                              astfem.setStopFlag( true );
                           } );
         ASSERT_EQ( astfem.calculate( rdata ), 1 );

         ASSERT_GT( stop_at, 0 );
         EXPECT_EQ( steps, stop_at + 1 );
         EXPECT_NEAR( times.back(), expected, 1.0e-9 );
         EXPECT_LT( times.back(), rdata.scanData.last().seconds );
         if ( accel )
         {
            EXPECT_EQ( times.back(), static_cast<double>( steps ) );
         }
      }
   }
}

// Without a stop, a movie ends at the end of the speed step
TEST_F( TestUSAstfemRsaThreads, AMovieEndsAtTheEndOfTheSpeedStep )
{
   US_Model                model = makeModel( experiments[0] );
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setup( experiments[0], sp, rdata );

   US_Astfem_RSA astfem( model, sp );
   astfem.set_movie_flag( true );
   double last = 0.0;
   QObject::connect( &astfem, &US_Astfem_RSA::new_time, &astfem, [&last]( double time ) { last = time; } );
   ASSERT_EQ( astfem.calculate( rdata ), 0 );
   EXPECT_GE( last, rdata.scanData.last().seconds );
}
#endif
