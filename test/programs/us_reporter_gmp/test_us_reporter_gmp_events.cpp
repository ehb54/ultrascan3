//! \file test_us_reporter_gmp_events.cpp
// The user interactions section of the GMP report, from the stored records to
// the text a reader sees.

#include "us3_gui_test_main.h"

#include <QSharedPointer>
#include <QTextDocument>

#include "scripted_db.h"
#include "us_reporter_gmp.h"
#include "us_session.h"

namespace
{
using SpeciesMap = QMap<QString, QStringList>;

// Private members, through explicit instantiation, for which access is not checked.
template <typename Tag, typename Tag::type Member> struct Reach
{
      friend typename Tag::type reach( Tag )
      {
         return Member;
      }
};

#define REACH( Name, Type, Member )                                                                                                \
   struct Name                                                                                                                     \
   {                                                                                                                               \
         using type = Type;                                                                                                        \
         friend type reach( Name );                                                                                                \
   };                                                                                                                              \
   template struct Reach<Name, &US_ReporterGMP::Member>

REACH( Assemble, void ( US_ReporterGMP::* )(), assemble_user_inputs_html );
REACH( Html, QString US_ReporterGMP::*, html_assembled );
REACH( StatusID, QString US_ReporterGMP::*, autoflowStatusID );
REACH( ExpType, QString US_ReporterGMP::*, expType );
REACH( ReadChannels, bool ( US_ReporterGMP::* )(), read_velmwl_channels );
REACH( Species, SpeciesMap US_ReporterGMP::*, velmwl_chan_species );
REACH( Models, SpeciesMap US_ReporterGMP::*, velmwl_chan_guids );
REACH( Profile2DSA, US_AnaProfile::AnaProf2DSA US_ReporterGMP::*, cAP2 );

const QString Typed = "a<b and c>d; 95%4 & <i>50%1</i>";
} // namespace

class TestReporterGmpEvents : public QObject
{
      Q_OBJECT

   private:
      Script            script;
      QVector<QVariant> status;

      static QString    entry( const QString& more )
      {
         return R"({"Person":[{"ID":"9","lname":"Last%2","fname":"F. G.","email":"f@x.org","level":"3"}],)" + more + "}";
      }

      QString report( const QString& expType )
      {
         script.rows["read_autoflow_status_record"] = { status };
         US_ReporterGMP window;
         window.*reach( StatusID() )                 = "77";
         window.*reach( ExpType() )                  = expType;
         ( window.*reach( Profile2DSA() ) ).job3auto = false;
         ( window.*reach( Html() ) ).clear();
         ( window.*reach( Assemble() ) )();
         QTextDocument document;
         document.setHtml( window.*reach( Html() ) );
         return document.toPlainText().simplified();
      }

   private slots:
      void init()
      {
         script = Script();
         status = QVector<QVariant>( 20 );
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>( new ScriptedProvider( script ) ) );
      }

      void cleanup()
      {
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>() );
      }

      void a_reason_may_contain_semicolons()
      {
         status[13] = R"({"3 / A / 280":"CANCELED, by Cy, Three; COMMENT, wrong buffer; repeat, by hand; 2026-08-08 08:08:08"})";
         const QString all = report( "VELOCITY" );
         QVERIFY2( all.endsWith( "Jobs Canceled for: 3 / A / 280, Jobs Canceled by: Cy, Three, "
                                 "Reason: COMMENT, wrong buffer; repeat, by hand, When: 2026-08-08 08:08:08 (UTC)" ),
                   qPrintable( all ) );
      }

      void every_event_of_a_triple_is_listed()
      {
         status[8]         = R"([{"2 / A / 280":"modified, by Ada, One; 2026-07-07 07:07:07"},)"
                             R"({"2 / A / 280":"best fit selected, by Bo, Two; 2026-07-08 07:07:07"}])";
         status[13]        = R"([{"3 / A / 280":"CANCELED, by Cy, Three; COMMENT, first; 2026-08-08 08:08:08"},)"
                             R"({"3 / A / 280":"CANCELED, by Di, Four; COMMENT, second; 2026-08-09 08:08:08"}])";
         const QString all = report( "VELOCITY" );
         QVERIFY2( all.contains( "Channel: 2 / A / 280, modified, by: Ada, One, at: 2026-07-07 07:07:07 (UTC) "
                                 "Channel: 2 / A / 280, best fit selected, by: Bo, Two, at: 2026-07-08 07:07:07 (UTC)" ),
                   qPrintable( all ) );
         QVERIFY2( all.contains( "Reason: COMMENT, first, When: 2026-08-08 08:08:08 (UTC) Jobs Canceled for: 3 / A / 280, "
                                 "Jobs Canceled by: Di, Four, Reason: COMMENT, second, When: 2026-08-09 08:08:08 (UTC)" ),
                   qPrintable( all ) );
      }

      void channels_and_species_are_in_number_order_in_any_locale()
      {
         script.rows["read_autoflowAnalysisVelMwl_record"] = {
            { R"({"10 / A":{"decision":"Accepted","models":{"S10":"ten","S2":"two"}},"2 / A":{"decision":"Rejected"}})", "", "{}" }
         };
         const QLocale locale;
         QLocale::setDefault( QLocale::c() );
         US_ReporterGMP window;
         const bool     read = ( window.*reach( ReadChannels() ) )();
         const QString  all  = report( "VELOCITY-MWL" );
         QLocale::setDefault( locale );
         QVERIFY( read );
         QCOMPARE( ( window.*reach( Species() ) ).value( "10A" ), ( QStringList{ "S2", "S10" } ) );
         QCOMPARE( ( window.*reach( Models() ) ).value( "10A" ), ( QStringList{ "two", "ten" } ) );
         QVERIFY2( all.contains( "2 / A: Rejected 10 / A: Approved" ), qPrintable( all ) );
      }

      void text_is_shown_as_it_was_typed()
      {
         const auto    with     = []( QString json ) { return json.replace( "TYPED", Typed ); };
         const QString comment  = with( entry( R"("Comment":"TYPED")" ) );
         status[0]              = with( entry( R"("Comment when SAVED":"TYPED","Dropped":[{"Triples":"TYPED"}])" ) );
         status[4]              = with( entry( R"("Comment when SAVED":"TYPED")" ) );
         status[9]              = comment;
         status[13]             = with( R"({"3 / A / 280":"CANCELED, by Cy, Three; COMMENT, TYPED; 2026-08-08 08:08:08"})" );
         status[14]             = comment;
         status[16]             = comment;
         status[18]             = comment;
         const QString velocity = report( "VELOCITY" );
         QVERIFY2( velocity.count( Typed ) == 6, qPrintable( velocity ) );
         QCOMPARE( velocity.count( "Name: Last%2, F. G. E-mail: f@x.org" ), 4 );
         for ( const char* type : { "ABDE", "VELOCITY-MWL" } )
         {
            const QString all = report( type );
            QVERIFY2( all.count( Typed ) == 6, qPrintable( all ) );
         }
      }
};

US3_GUI_TEST_MAIN( TestReporterGmpEvents )
#include "test_us_reporter_gmp_events.moc"
