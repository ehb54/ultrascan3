//! \file test_us_analysis_profile_run_report_gui.cpp
//! Loading profiles whose Run or Report boxes are off, and clicking the boxes by hand.
#include "run_report_clicks.h"
#include "us3_gui_test_main.h"
#include "us_analysis_profile.h"
#include <QCheckBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>

namespace
{
const int NCHAN = 3;

//! The values of the General tab that the Run and Report boxes change
struct Values
{
      QList<int> run;
      QList<int> report;
      QList<int> ref;
      QList<int> use;

      bool       operator==( const Values& other ) const
      {
         return run == other.run && report == other.report && ref == other.ref && use == other.use;
      }
};

QString text( const QList<int>& list )
{
   QStringList parts;
   for ( int value : list )
   {
      parts << QString::number( value );
   }
   return parts.join( "," );
}

QString text( const Values& values )
{
   return QString( "run %1 report %2 ref %3 use %4" )
      .arg( text( values.run ), text( values.report ), text( values.ref ), text( values.use ) );
}

US_RunProtocol make_protocol()
{
   US_RunProtocol protocol;
   protocol.protoname         = "Run and Report";
   protocol.protoGUID         = "13360000-0000-0000-0000-000000000001";
   protocol.rpAprof.aprofname = protocol.protoname;
   protocol.rpSolut.chsols.clear();
   protocol.rpOptic.chopts.clear();
   protocol.rpRange.chrngs.clear();
   const QStringList channels = { "1 / A", "1 / B", "2 / A" };
   for ( const QString& channel : channels )
   {
      US_RunProtocol::RunProtoSolutions::ChanSolu solution;
      solution.channel  = channel;
      solution.solution = "Sample";
      protocol.rpSolut.chsols << solution;

      US_RunProtocol::RunProtoOptics::OpticSys optics;
      optics.channel = channel;
      optics.scan1   = "UV/visible";
      protocol.rpOptic.chopts << optics;

      US_RunProtocol::RunProtoRanges::Ranges range;
      range.channel = channel;
      range.wvlens  = { 280.0 };
      protocol.rpRange.chrngs << range;
   }
   return protocol;
}

//! A profile window with one loaded protocol
class Window
{
   public:
      explicit Window( bool abde )
      {
         protocol                  = make_protocol();
         window.currProf.aprofname = protocol.protoname;
         window.abde_mode_aprofile = abde;
      }

      void load( const US_AnaProfile& profile )
      {
         window.currProf = profile;
         window.inherit_protocol( &protocol );
      }

      void load()
      {
         window.inherit_protocol( &protocol );
      }

      //! Leave the General tab, which saves it, and return to it, which loads it again
      Values save()
      {
         auto* tabs = window.findChild<QTabWidget*>();
         tabs->setCurrentIndex( 1 );
         const Values saved = values();
         tabs->setCurrentIndex( 0 );
         return saved;
      }

      Values values() const
      {
         const US_AnaProfile& profile = window.currProf;
         return { profile.analysis_run, profile.report_run, profile.ref_channels, profile.ref_use_channels };
      }

      //! Click a box, given as a name such as "1: Run"
      bool click( const QString& name )
      {
         auto* box = window.findChild<QCheckBox*>( name );
         if ( box == nullptr || !box->isEnabled() )
         {
            return false;
         }
         box->click();
         return true;
      }

      US_RunProtocol        protocol;
      US_AnalysisProfileGui window;
};
}

class US_AnalysisProfileRunReportTest : public QObject
{
      Q_OBJECT

   private slots:
      void initTestCase()
      {
         US_Settings::set_default_data_location( 2 );
         QVERIFY( QDir().mkpath( US_Settings::dataDir() + "/projects" ) );
      }

      void load_keeps_saved_values_data();
      void load_keeps_saved_values();
      void clicking_by_hand_data();
      void clicking_by_hand();
      void clicking_after_load_data();
      void clicking_after_load();
      void clicks_keep_a_chosen_reference();
      void panels_have_the_loaded_channels();
      void values_stay_with_their_channels_data();
      void values_stay_with_their_channels();
      void report_on_without_a_reference();
      void unusable_profile_keeps_the_one_shown();
      void saveEligibilityFollowsProtocolInputs();
      void timingChangesRequireReload_data();
      void timingChangesRequireReload();
      void renaming_the_protocol_keeps_the_edits();
      void a_reference_turned_back_on_gets_the_limit_of_the_others();
};

void US_AnalysisProfileRunReportTest::load_keeps_saved_values_data()
{
   QTest::addColumn<bool>( "abde" );
   QTest::addColumn<QList<int>>( "run" );
   QTest::addColumn<QList<int>>( "report" );
   QTest::addColumn<QList<int>>( "ref" );
   QTest::addColumn<QList<int>>( "use" );

   for ( bool abde : { false, true } )
   {
      const QString mode = abde ? "abde " : "velocity ";
      for ( int off = 0; off < NCHAN; ++off )
      {
         QList<int> on;
         QList<int> none;
         for ( int ii = 0; ii < NCHAN; ++ii )
         {
            on << ( ii == off ? 0 : 1 );
            none << 0;
         }
         QList<int> all  = { 1, 1, 1 };
         QList<int> ref  = none;
         ref[off]        = 1;
         const QString n = QString::number( off );
         QTest::newRow( qPrintable( mode + "report off " + n ) ) << abde << all << on << ref << on;
         QTest::newRow( qPrintable( mode + "run off " + n ) ) << abde << on << on << ref << on;
         // As in a profile saved before the reference attributes existed
         QTest::newRow( qPrintable( mode + "report off, no reference " + n ) ) << abde << all << on << none << none;
         QTest::newRow( qPrintable( mode + "run off, no reference " + n ) ) << abde << on << on << none << none;
         // The use-reference exceeds half of the channels
         QList<int> one_on      = none;
         QList<int> refs        = { 1, 1, 1 };
         QList<int> use_two     = none;
         one_on[off]            = 1;
         refs[off]              = 0;
         refs[off == 2 ? 1 : 2] = 2;
         use_two[off]           = 2;
         QTest::newRow( qPrintable( mode + "two references for " + n ) ) << abde << one_on << one_on << refs << use_two;
      }
      QTest::newRow( qPrintable( mode + "all off" ) )
         << abde << QList<int>{ 0, 0, 0 } << QList<int>{ 0, 0, 0 } << QList<int>{ 1, 2, 3 } << QList<int>{ 0, 0, 0 };
      QTest::newRow( qPrintable( mode + "run off and report on" ) )
         << abde << QList<int>{ 1, 0, 1 } << QList<int>{ 1, 1, 0 } << QList<int>{ 0, 0, 1 } << QList<int>{ 1, 0, 0 };
      QTest::newRow( qPrintable( mode + "two references, the first one used" ) )
         << abde << QList<int>{ 1, 1, 1 } << QList<int>{ 0, 1, 0 } << QList<int>{ 1, 0, 2 } << QList<int>{ 0, 1, 0 };
   }
   QTest::newRow( "velocity all on" ) << false << QList<int>{ 1, 1, 1 } << QList<int>{ 1, 1, 1 } << QList<int>{ 0, 0, 0 }
                                      << QList<int>{ 0, 0, 0 };
   QTest::newRow( "velocity run off and all reports on" )
      << false << QList<int>{ 1, 0, 1 } << QList<int>{ 1, 1, 1 } << QList<int>{ 0, 0, 0 } << QList<int>{ 0, 0, 0 };
}

void US_AnalysisProfileRunReportTest::load_keeps_saved_values()
{
   QFETCH( bool, abde );
   QFETCH( QList<int>, run );
   QFETCH( QList<int>, report );
   QFETCH( QList<int>, ref );
   QFETCH( QList<int>, use );
   const Values expected{ run, report, ref, use };

   Window       plain( abde );
   plain.load();
   US_AnaProfile saved    = plain.window.currProf;
   saved.analysis_run     = run;
   saved.report_run       = report;
   saved.ref_channels     = ref;
   saved.ref_use_channels = use;

   Window loaded( abde );
   loaded.load( saved );
   QCOMPARE( text( loaded.values() ), text( expected ) );
   QCOMPARE( text( loaded.save() ), text( expected ) );
   QCOMPARE( text( loaded.values() ), text( expected ) );

   // Again in the same window
   loaded.load();
   QCOMPARE( text( loaded.values() ), text( expected ) );
   QCOMPARE( text( loaded.save() ), text( expected ) );
}

void US_AnalysisProfileRunReportTest::clicking_by_hand_data()
{
   QTest::addColumn<bool>( "abde" );
   QTest::addColumn<QStringList>( "clicks" );
   QTest::addColumn<QString>( "expected" );

   for ( const RunReportClicks& row : run_report_clicks() )
   {
      const QString mode = row.abde ? "abde " : "velocity ";
      QTest::newRow( qPrintable( mode + row.clicks.join( ", " ) ) ) << row.abde << row.clicks << row.expected;
   }
}

void US_AnalysisProfileRunReportTest::clicking_by_hand()
{
   QFETCH( bool, abde );
   QFETCH( QStringList, clicks );
   QFETCH( QString, expected );
   Window window( abde );
   window.load();
   for ( const QString& name : clicks )
   {
      QVERIFY2( window.click( name ), qPrintable( name ) );
   }
   // The profile is saved on leaving the tab, before any reload
   window.window.findChild<QTabWidget*>()->setCurrentIndex( 1 );
   QCOMPARE( text( window.values() ), expected );
}

void US_AnalysisProfileRunReportTest::clicking_after_load_data()
{
   QTest::addColumn<bool>( "abde" );
   QTest::addColumn<QString>( "first" );
   QTest::addColumn<QString>( "second" );

   for ( bool abde : { false, true } )
   {
      for ( int ii = 0; ii < NCHAN; ++ii )
      {
         // With every report on, an ABDE load clears the first B channel's Run box again
         if ( abde && ii == 1 )
         {
            continue;
         }
         for ( int jj = 0; jj < NCHAN; ++jj )
         {
            for ( const char* box : { ": Run", ": RunReport" } )
            {
               const QString first  = QString::number( ii ) + box;
               const QString second = QString::number( jj ) + box;
               QTest::newRow( qPrintable( QString( "%1 %2, %3" ).arg( abde ? "abde" : "velocity", first, second ) ) )
                  << abde << first << second;
            }
         }
      }
   }
}

//! Clicks, a save, a load in a new window and another click give what the clicks alone give
void US_AnalysisProfileRunReportTest::clicking_after_load()
{
   QFETCH( bool, abde );
   QFETCH( QString, first );
   QFETCH( QString, second );

   Window by_hand( abde );
   by_hand.load();
   QVERIFY( by_hand.click( first ) );
   Window saved( abde );
   saved.load();
   QVERIFY( saved.click( first ) );
   saved.window.findChild<QTabWidget*>()->setCurrentIndex( 1 );

   Window loaded( abde );
   loaded.load( saved.window.currProf );
   QCOMPARE( text( loaded.values() ), text( saved.values() ) );

   const bool clicked = by_hand.click( second );
   QCOMPARE( loaded.click( second ), clicked );
   by_hand.window.findChild<QTabWidget*>()->setCurrentIndex( 1 );
   loaded.window.findChild<QTabWidget*>()->setCurrentIndex( 1 );
   QCOMPARE( text( loaded.values() ), text( by_hand.values() ) );
}

//! A use-reference that was just chosen is not lost when a box is clicked
void US_AnalysisProfileRunReportTest::clicks_keep_a_chosen_reference()
{
   Window plain( true );
   plain.load();
   US_AnaProfile saved    = plain.window.currProf;
   saved.analysis_run     = { 1, 1, 1 };
   saved.report_run       = { 1, 0, 0 };
   saved.ref_channels     = { 0, 1, 2 };
   saved.ref_use_channels = { 2, 0, 0 };

   Window loaded( true );
   loaded.load( saved );
   auto* use = loaded.window.findChild<QSpinBox*>( "0: RefUseChan --chann_name--1A:UV/vis.:Sample" );
   QVERIFY( use != nullptr );
   use->setValue( 1 );
   QVERIFY( loaded.click( "1: Run" ) );
   loaded.window.findChild<QTabWidget*>()->setCurrentIndex( 1 );
   QCOMPARE( text( loaded.values() ), QString( "run 1,0,1 report 1,0,0 ref 0,1,2 use 1,0,0" ) );
}

void US_AnalysisProfileRunReportTest::panels_have_the_loaded_channels()
{
   Window            window( false );
   const QStringList channels = { "1A:UV/vis.:Sample", "1B:UV/vis.:Sample", "2A:UV/vis.:Sample" };
   window.load();
   for ( const char* panel : { "general", "2dsa", "pcsa" } )
   {
      QCOMPARE( window.window.childLValue( panel, "channels" ), channels );
   }
}

void US_AnalysisProfileRunReportTest::values_stay_with_their_channels_data()
{
   QTest::addColumn<QStringList>( "first" );
   QTest::addColumn<QStringList>( "second" );
   QTest::addColumn<QList<double>>( "expected" );

   // U is UV/vis., I is interference; the B channel of interference is not shown
   QTest::newRow( "interference removed" ) << QStringList{ "1 / A UI", "1 / B UI", "2 / A U" }
                                           << QStringList{ "1 / A U", "1 / B U", "2 / A U" } << QList<double>{ 400, 420, 430 };
   QTest::newRow( "hidden channel removed" ) << QStringList{ "1 / A UI", "1 / B I", "2 / A U" }
                                             << QStringList{ "1 / A U", "2 / A U" } << QList<double>{ 400, 420 };
   QTest::newRow( "one channel left" ) << QStringList{ "1 / A UI", "1 / B I", "2 / A UI", "2 / B I", "3 / A UI", "3 / B I" }
                                       << QStringList{ "1 / A U" } << QList<double>{ 400 };
   QTest::newRow( "same channels" ) << QStringList{ "1 / A UI", "1 / B UI", "2 / A U" }
                                    << QStringList{ "1 / A UI", "1 / B UI", "2 / A U" } << QList<double>{ 400, 410, 420, 430 };
}

void US_AnalysisProfileRunReportTest::values_stay_with_their_channels()
{
   QFETCH( QStringList, first );
   QFETCH( QStringList, second );
   QFETCH( QList<double>, expected );
   const auto set_channels = []( US_RunProtocol& protocol, const QStringList& channels )
   {
      protocol.rpSolut.chsols.clear();
      protocol.rpOptic.chopts.clear();
      protocol.rpRange.chrngs.clear();
      for ( const QString& channel : channels )
      {
         const QString                               scans = channel.section( " ", 3, 3 );
         US_RunProtocol::RunProtoSolutions::ChanSolu solution;
         solution.channel  = channel.section( " ", 0, 2 );
         solution.solution = "Sample";
         protocol.rpSolut.chsols << solution;
         US_RunProtocol::RunProtoOptics::OpticSys optics;
         optics.channel = solution.channel;
         optics.scan1   = scans.startsWith( "U" ) ? "UV/visible" : "Rayleigh Interference";
         optics.scan2   = scans == "UI" ? "Rayleigh Interference" : "";
         optics.scan3   = "";
         protocol.rpOptic.chopts << optics;
         US_RunProtocol::RunProtoRanges::Ranges range;
         range.channel = solution.channel;
         range.wvlens  = { 280.0 };
         protocol.rpRange.chrngs << range;
      }
   };

   Window window( false );
   set_channels( window.protocol, first );
   window.load();
   const int count = window.window.currProf.l_volumes.size();
   for ( int ii = 0; ii < count; ii++ )
   {
      auto* volume = window.window.findChild<QLineEdit*>( QString::number( ii ) + ": load_volume" );
      QVERIFY( volume != nullptr );
      volume->setText( QString::number( 400 + 10 * ii ) );
   }
   window.save();
   set_channels( window.protocol, second );
   window.load();
   QCOMPARE( window.window.currProf.l_volumes, expected );
   QVERIFY( window.window.profileUsableFor( window.protocol ) );
}

//! A channel whose Report is off can have no reference number, as in older profiles
void US_AnalysisProfileRunReportTest::report_on_without_a_reference()
{
   for ( bool abde : { false, true } )
   {
      Window plain( abde );
      plain.load();
      US_AnaProfile saved    = plain.window.currProf;
      saved.analysis_run     = { 1, 1, 1 };
      saved.report_run       = { 0, 1, 1 };
      saved.ref_channels     = { 0, 0, 0 };
      saved.ref_use_channels = { 0, 0, 0 };

      Window loaded( abde );
      loaded.load( saved );
      QVERIFY( loaded.click( "0: RunReport" ) );
      loaded.window.findChild<QTabWidget*>()->setCurrentIndex( 1 );
      QCOMPARE( text( loaded.values() ), QString( "run 1,1,1 report 1,1,1 ref 0,0,0 use 0,0,0" ) );
   }
}

void US_AnalysisProfileRunReportTest::unusable_profile_keeps_the_one_shown()
{
   Window window( false );
   window.load();
   const US_AnaProfile before = window.window.currProf;

   // An optic that is not installed comes before a usable one
   window.protocol.rpOptic.chopts[0].scan1 = "(not installed)";
   window.protocol.rpOptic.chopts[0].scan2 = "UV/visible";
   QStringList shown;
   QTimer      close;
   connect( &close,
            &QTimer::timeout,
            [&]
            {
               auto* message = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() );
               if ( message != nullptr )
               {
                  shown << message->text();
                  message->accept();
               }
            } );
   close.start( 10 );
   window.load();
   QCOMPARE( shown.size(), 1 );
   QVERIFY( !window.window.profileUsableFor( window.protocol ) );
   QVERIFY( window.window.currProf == before );
   QCOMPARE( window.window.currProf.chndescs, before.chndescs );
}

void US_AnalysisProfileRunReportTest::saveEligibilityFollowsProtocolInputs()
{
   Window window( false );
   QVERIFY( !window.window.profileUsableFor( window.protocol ) );
   window.load();
   QVERIFY( window.window.profileUsableFor( window.protocol ) );

   window.protocol.rpRange.chrngs[0].wvlens = { 281.0 };
   QVERIFY( !window.window.profileUsableFor( window.protocol ) );
   window.load();
   QVERIFY( window.window.profileUsableFor( window.protocol ) );

   const US_RunProtocol previous     = window.protocol;
   window.protocol.protoGUID         = "saved-guid";
   window.protocol.protoname         = "saved-protocol";
   window.protocol.rpAprof.aprofGUID = window.protocol.protoGUID;
   window.protocol.rpAprof.aprofname = window.protocol.protoname;
   QVERIFY( !window.window.profileUsableFor( window.protocol ) );
   window.window.profileSavedAs( previous, window.protocol );
   QVERIFY( window.window.profileUsableFor( window.protocol ) );

   const US_AnaProfile before    = window.window.currProf;
   const auto          solutions = window.protocol.rpSolut;
   window.protocol.rpSolut.chsols.clear();
   window.load();
   QVERIFY( !window.window.profileUsableFor( window.protocol ) );
   QCOMPARE( window.window.currProf.chndescs, before.chndescs );

   window.protocol.rpSolut = solutions;
   window.load();
   QVERIFY( window.window.profileUsableFor( window.protocol ) );
}

void US_AnalysisProfileRunReportTest::timingChangesRequireReload_data()
{
   QTest::addColumn<double>( "stageDelayChange" );
   QTest::addColumn<int>( "scanCountChange" );
   QTest::addColumn<int>( "interferenceCountChange" );

   QTest::newRow( "stage delay" ) << 60.0 << 0 << 0;
   QTest::newRow( "UV-visible scan count" ) << 0.0 << 1 << 0;
   QTest::newRow( "interference scan count" ) << 0.0 << 0 << 1;
}

void US_AnalysisProfileRunReportTest::timingChangesRequireReload()
{
   QFETCH( double, stageDelayChange );
   QFETCH( int, scanCountChange );
   QFETCH( int, interferenceCountChange );

   Window window( false );
   window.load();
   QVERIFY( window.window.profileUsableFor( window.protocol ) );

   auto& step = window.protocol.rpSpeed.ssteps.first();
   step.delay_stage += stageDelayChange;
   step.scancount += scanCountChange;
   step.scancount_int += interferenceCountChange;
   QVERIFY( !window.window.profileUsableFor( window.protocol ) );

   window.load();
   QVERIFY( window.window.profileUsableFor( window.protocol ) );
}

//! The experiment program gives a protocol a new name and GUID when it is renamed
void US_AnalysisProfileRunReportTest::renaming_the_protocol_keeps_the_edits()
{
   Window window( false );
   window.load();
   const QString unedited = text( window.values() );
   QVERIFY( window.click( "1: RunReport" ) );
   const QString edited = text( window.save() );
   QVERIFY( edited != unedited );

   window.protocol.protoname = "renamed";
   window.protocol.protoGUID = "renamed-guid";
   QVERIFY( !window.window.profileUsableFor( window.protocol ) );
   window.load();
   QVERIFY( window.window.profileUsableFor( window.protocol ) );
   QCOMPARE( text( window.values() ), edited );

   // Another protocol's analysis profile does not get them
   window.protocol.rpAprof.aprofGUID = "other-profile";
   window.load();
   QCOMPARE( text( window.values() ), unedited );
}

void US_AnalysisProfileRunReportTest::a_reference_turned_back_on_gets_the_limit_of_the_others()
{
   Window window( true );
   window.load();
   QVERIFY( window.click( "0: RunReport" ) );
   QVERIFY( window.click( "2: RunReport" ) );
   QVERIFY( window.click( "0: RunReport" ) );

   // Channels 1B and 2A are the references left, so channel 1A's limit is 2
   auto* use = window.window.findChild<QSpinBox*>( "0: RefUseChan --chann_name--1A:UV/vis.:Sample" );
   QVERIFY( use != nullptr );
   QCOMPARE( use->maximum(), 2 );
   QCOMPARE( use->value(), 0 );
}

US3_GUI_TEST_MAIN( US_AnalysisProfileRunReportTest )
#include "test_us_analysis_profile_run_report_gui.moc"
