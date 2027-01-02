//! \file test_us_astfem_sim_acceleration_gui.cpp
// "Simulate Rotor Acceleration" in us_astfem_sim: what a saved run records
// with and without it (ultrascan-tickets#1533).

#include "us3_gui_test_main.h"

#include "us_astfem_sim.h"
#include "us_constants.h"
#include "us_notify.h"
#include "us_sim_schedule.h"
#include "us_time_state.h"

#include <cmath>
#include <memory>

namespace
{
const double SVAL     = 1.0e-12; // s
const double DVAL     = 1.0e-7;  // cm^2/s
const double MENISCUS = 5.9;     // cm
const double BOTTOM   = 7.2;     // cm
const int    ACCEL    = 400;     // rpm/s

struct Step
{
      int rpm;
      int duration; // s
      int delay;    // s from the step's start to its one scan
};

double omegaSquared( double rpm )
{
   const double omega = rpm * M_PI / 30.0;
   return omega * omega;
}

// omega^2 t at each step's scan and end, with constant or ramped speed changes
void expectedOmega2t( const QVector<Step>& steps, bool ramp, QVector<double>& at_scan )
{
   double time  = 0.0;
   double w2t   = 0.0;
   double speed = 0.0;
   at_scan.clear();
   for ( const Step& step : steps )
   {
      at_scan << US_AstfemMath::calc_omega2t( w2t, speed, time, step.rpm, ACCEL, time + step.delay, ramp );
      w2t = US_AstfemMath::calc_omega2t( w2t, speed, time, step.rpm, ACCEL, time + step.duration, ramp );
      time += step.duration;
      speed = step.rpm;
   }
}

QString suffix( int rpm )
{
   return QString::asprintf( "-%06d", rpm );
}

// Radius where the concentration first reaches half of the plateau
double boundaryMidpoint( US_DataIO::RawData& data, double plateau )
{
   for ( int ii = 0; ii + 1 < data.xvalues.size(); ii++ )
   {
      const double low  = data.value( 0, ii );
      const double high = data.value( 0, ii + 1 );
      if ( data.xvalues[ii] > 5.95 && low < plateau / 2.0 && high >= plateau / 2.0 )
      {
         return data.xvalues[ii] + ( plateau / 2.0 - low ) / ( high - low ) * ( data.xvalues[ii + 1] - data.xvalues[ii] );
      }
   }
   return 0.0;
}

double readingAt( US_DataIO::RawData& data, double radius )
{
   int best = 0;
   for ( int ii = 1; ii < data.xvalues.size(); ii++ )
   {
      if ( std::abs( data.xvalues[ii] - radius ) < std::abs( data.xvalues[best] - radius ) )
      {
         best = ii;
      }
   }
   return data.value( 0, best );
}
} // namespace

class US_AstfemSimAccelerationTest : public QObject
{
      Q_OBJECT

   private slots:
      void initTestCase()
      {
         US_Settings::set_default_data_location_override( 2 );
         qApp->setProperty( US_Notify::HeadlessProperty, true );
         QVERIFY( dir.isValid() );

         US_Model model;
         model.components.resize( 1 );
         US_Model::SimulationComponent& component = model.components[0];
         component.s                              = SVAL;
         component.D                              = DVAL;
         component.vbar20                         = TYPICAL_VBAR;
         component.signal_concentration           = 1.0;
         QCOMPARE( model.write( dir.filePath( "model.xml" ) ), static_cast<int>( IUS_DB2::OK ) );
      }

      // The ticket's run: 50,000 rpm, one scan at 1200 s
      void singleSpeed_data()
      {
         QTest::addColumn<bool>( "ramp" );
         QTest::addColumn<double>( "boundary" );
         QTest::newRow( "unticked" ) << false << 6.0973;
         QTest::newRow( "ticked" ) << true << 6.0834;
      }

      void singleSpeed()
      {
         QFETCH( bool, ramp );
         QFETCH( double, boundary );
         const QVector<Step> steps{ { 50000, 1200, 1200 } };
         const QString       out = simulate( ramp ? "ramped" : "constant", steps, ramp );
         QVERIFY( !out.isEmpty() );

         QVector<double> w2t;
         expectedOmega2t( steps, ramp, w2t );
         US_DataIO::RawData data;
         QVERIFY( readScans( out, data ) );
         checkScan( data, w2t[0], 1200 );
         const double plateau = std::exp( -2.0 * SVAL * w2t[0] );
         const double middle  = boundaryMidpoint( data, plateau );
         qInfo() << "ramp" << ramp << "boundary midpoint" << middle << "cm";
         QVERIFY2( std::abs( middle - boundary ) < 2.0e-3, qPrintable( QString::number( middle ) ) );
         checkTimeState( out, steps, ramp );
      }

      void twoSpeeds_data()
      {
         QTest::addColumn<bool>( "ramp" );
         QTest::newRow( "unticked" ) << false;
         QTest::newRow( "ticked" ) << true;
      }

      void twoSpeeds()
      {
         QFETCH( bool, ramp );
         const QVector<Step> steps{ { 30000, 600, 600 }, { 50000, 900, 900 } };
         const QString       out = simulate( ramp ? "ramped2" : "constant2", steps, ramp );
         QVERIFY( !out.isEmpty() );

         QVector<double> w2t;
         expectedOmega2t( steps, ramp, w2t );
         const QVector<int> seconds{ 600, 1500 };
         for ( int jd = 0; jd < steps.size(); jd++ )
         {
            const QString      speed_dir = out + suffix( steps[jd].rpm );
            US_DataIO::RawData data;
            QVERIFY( readScans( speed_dir, data ) );
            checkScan( data, w2t[jd], seconds[jd] );
            if ( jd == 1 )
            {
               checkBoundary( data, w2t[jd] );
            }
            checkTimeState( speed_dir, steps, ramp );
         }
      }

      // A schedule chains each step from the previous step's end, and telemetry
      // has the time state and the scan headers written a second time
      void scheduledRun_data()
      {
         QTest::addColumn<bool>( "telemetry" );
         QTest::newRow( "schedule" ) << false;
         QTest::newRow( "schedule and telemetry" ) << true;
      }

      void scheduledRun()
      {
         QFETCH( bool, telemetry );
         const QVector<Step> steps{ { 30000, 600, 300 }, { 50000, 900, 300 } };
         const QString       out = simulate( telemetry ? "telemetry" : "schedule", steps, false, true, telemetry );
         QVERIFY( !out.isEmpty() );

         QVector<double> w2t;
         expectedOmega2t( steps, false, w2t );
         const QVector<int> seconds{ 300, 900 };
         for ( int jd = 0; jd < steps.size(); jd++ )
         {
            const QString      speed_dir = out + suffix( steps[jd].rpm );
            US_DataIO::RawData data;
            QVERIFY( readScans( speed_dir, data ) );
            checkScan( data, w2t[jd], seconds[jd] );
            if ( jd == 1 )
            {
               checkBoundary( data, w2t[jd] );
            }
            checkTimeState( speed_dir, steps, false );
         }
      }

   private:
      QTemporaryDir dir;

      // Runs the simulator headless; returns the save directory, or empty
      QString simulate( const QString& name, const QVector<Step>& steps, bool ramp, bool schedule = false, bool telemetry = false )
      {
         US_SimulationParameters params;
         params.meniscus                    = MENISCUS;
         params.bottom                      = BOTTOM;
         params.simpoints                   = 1000;
         params.radial_resolution           = 0.001;
         params.temperature                 = NORMAL_TEMP;
         params.meshType                    = US_SimulationParameters::ASTFEM;
         params.gridType                    = US_SimulationParameters::MOVING;
         params.rnoise                      = 0.0;
         params.lrnoise                     = 0.0;
         params.tinoise                     = 0.0;
         params.rinoise                     = 0.0;
         params.baseline                    = 0.0;
         params.schedule.given              = schedule;
         params.schedule.slot               = 0;
         params.schedule.interval           = 0.0;
         params.telemetry.given             = telemetry;
         params.telemetry.seed              = 1;
         params.telemetry.rpm_jitter        = 0.0;
         params.telemetry.temperature_sd    = 0.0;
         params.telemetry.temperature_drift = 0.0;
         if ( schedule )
         {
            params.schedule.slot_seconds       = { 30.0 };
            params.schedule.wavelength_seconds = 1.0;
         }
         params.speed_step.clear();
         for ( const Step& step : steps )
         {
            US_SimulationParameters::SpeedProfile profile;
            profile.duration_hours    = 0;
            profile.duration_minutes  = step.duration / 60.0;
            profile.delay_hours       = 0;
            profile.delay_minutes     = step.delay / 60.0;
            profile.scans             = 1;
            profile.rotorspeed        = step.rpm;
            profile.acceleration      = ACCEL;
            profile.acceleration_flag = ramp;
            params.speed_step << profile;
         }

         const QString out = dir.filePath( name );
         US_SimCliArgs args;
         args.no_db     = true;
         args.errors_cl = true;
         args.close     = true;
         args.start     = true;
         args.model     = dir.filePath( "model.xml" );
         args.simparams = dir.filePath( name + ".simparams.xml" );
         args.save      = out;
         // The pile-up at the bottom would otherwise coarsen the stored readings
         args.od_limit  = 2.0;
         if ( params.save_simparms( args.simparams ) != 0 || !QDir().mkpath( out ) )
         {
            return QString();
         }

         US_Astfem_Sim simulator;
         return simulator.init_from_args( args ) == 0 ? out : QString();
      }

      static bool readScans( const QString& path, US_DataIO::RawData& data )
      {
         const QStringList files = QDir( path ).entryList( { "*.auc" }, QDir::Files );
         return files.size() == 1 && US_DataIO::readRawData( path + "/" + files.first(), data ) == US_DataIO::OK;
      }

      // The boundary has moved from the meniscus by exp( s w2t )
      static void checkBoundary( US_DataIO::RawData& data, double w2t )
      {
         const double middle = boundaryMidpoint( data, std::exp( -2.0 * SVAL * w2t ) );
         QVERIFY2( std::abs( middle - MENISCUS * std::exp( SVAL * w2t ) ) < 1.5e-3, qPrintable( QString::number( middle ) ) );
      }

      // One scan at its time, with its omega^2 t and the plateau that implies
      static void checkScan( US_DataIO::RawData& data, double w2t, int seconds )
      {
         QCOMPARE( data.scanCount(), 1 );
         QCOMPARE( static_cast<int>( data.scanData[0].seconds ), seconds );
         QVERIFY2( std::abs( data.scanData[0].omega2t - w2t ) < w2t * 1.0e-6,
                   qPrintable( QString( "%1 != %2" ).arg( data.scanData[0].omega2t ).arg( w2t ) ) );
         const double plateau = std::exp( -2.0 * SVAL * w2t );
         // The clip in simulate() keeps the .auc's 16-bit steps far below this
         QVERIFY2( std::abs( readingAt( data, 6.8 ) - plateau ) < 5.0e-4,
                   qPrintable( QString( "%1 != %2" ).arg( readingAt( data, 6.8 ) ).arg( plateau ) ) );
      }

      // The saved time state reads back as the run's speed steps
      static void checkTimeState( const QString& path, const QVector<Step>& steps, bool ramp )
      {
         const QStringList files = QDir( path ).entryList( { "*.time_state.tmst" }, QDir::Files );
         QCOMPARE( files.size(), 1 );
         const QString           tmst = path + "/" + files.first();

         US_SimulationParameters params;
         QCOMPARE( params.simSpeedsFromTimeState( tmst ), static_cast<int>( steps.size() ) );
         QCOMPARE( params.speedstepsFromSSprof(), static_cast<int>( steps.size() ) );
         for ( int jd = 0; jd < steps.size(); jd++ )
         {
            QCOMPARE( params.speed_step[jd].rotorspeed, steps[jd].rpm );
            QCOMPARE( params.speed_step[jd].acceleration_flag, ramp );
         }

         QVector<US_SimSchedule::Row> rows;
         QStringList                  keys;
         QStringList                  formats;
         QVERIFY( US_SimSchedule::readRows( tmst, rows, keys, formats ) );
         if ( ramp )
         {
            QCOMPARE( rows[0].raw_speed, 0.0 );
            return;
         }
         int    jd    = 0;
         int    start = 0;
         double w2t   = 0.0;
         for ( const auto& row : rows )
         {
            if ( jd + 1 < steps.size() && row.time > start + steps[jd].duration )
            {
               w2t += omegaSquared( steps[jd].rpm ) * steps[jd].duration;
               start += steps[jd].duration;
               jd++;
            }
            const double expected = w2t + omegaSquared( steps[jd].rpm ) * ( row.time - start );
            QCOMPARE( row.raw_speed, static_cast<double>( steps[jd].rpm ) );
            QVERIFY2( std::abs( row.omega2t - expected ) <= expected * 1.0e-6,
                      qPrintable( QString( "time %1: %2 != %3" ).arg( row.time ).arg( row.omega2t ).arg( expected ) ) );
         }
      }
};

US3_GUI_TEST_MAIN( US_AstfemSimAccelerationTest )

#include "test_us_astfem_sim_acceleration_gui.moc"
