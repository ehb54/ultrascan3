//! \file test_us_run_events.cpp
#include "qt_test_base.h"
#include "us_run_events.h"

namespace
{
QStringList listed( const QString& json )
{
   QStringList list;
   for ( const US_RunEvents::Event& event : US_RunEvents::events( json ) )
   {
      list << QStringList{ event.subject, event.action, event.person, event.reason, event.time }.join( '|' );
   }
   return list;
}
} // namespace

TEST( RunEvents, ReadsTheStoredEntries )
{
   EXPECT_EQ( listed( R"({"2 / A":"modified, by Ada, One; 2026-07-07 07:07:07"})" ),
              QStringList{ "2 / A|modified|Ada, One|N/A|2026-07-07 07:07:07" } );
   EXPECT_EQ( listed( R"({"2 / A":"CANCELED, by Cy, Three; COMMENT, why; 2026-07-07 07:07:07"})" ),
              QStringList{ "2 / A|CANCELED|Cy, Three|COMMENT, why|2026-07-07 07:07:07" } );
}

TEST( RunEvents, KeepsTheWholeReason )
{
   EXPECT_EQ(
      listed( R"({"2 / A":"CANCELED, by Cy, Three; COMMENT, a; 2026-01-01 01:01:01; b, by hand;\nc; 2026-07-07 07:07:07"})" ),
      QStringList{ "2 / A|CANCELED|Cy, Three|COMMENT, a; 2026-01-01 01:01:01; b, by hand;\nc|2026-07-07 07:07:07" } );
}

TEST( RunEvents, SaysWhatIsNotStored )
{
   EXPECT_EQ(
      listed( R"({"a":"CANCELED, by Cy, Three","b":"CANCELED, by Cy; COMMENT, why","c":"modified","d":""})" ),
      ( QStringList{ "a|CANCELED|Cy, Three|N/A|N/A", "b|CANCELED|Cy|COMMENT, why|N/A", "c|modified||N/A|N/A", "d|||N/A|N/A" } ) );
}

TEST( RunEvents, ListsRepeatedEventsInTheOrderStored )
{
   EXPECT_EQ( listed( R"([{"b":"x, by 1"},{"a":"x, by 2"},{"b":"x, by 3"},{"a":"x, by 4"}])" ),
              ( QStringList{ "a|x|2|N/A|N/A", "a|x|4|N/A|N/A", "b|x|1|N/A|N/A", "b|x|3|N/A|N/A" } ) );
   EXPECT_TRUE( US_RunEvents::events( "" ).isEmpty() );
   EXPECT_TRUE( US_RunEvents::events( "[1,{" ).isEmpty() );
}

TEST( RunEvents, SplitsAPersonAtTheFirstFullStopOnly )
{
   const US_RunEvents::Person person = US_RunEvents::person( "12. Smith, J. R." );
   EXPECT_EQ( person.id, "12" );
   EXPECT_EQ( person.name, "Smith, J. R." );
   EXPECT_EQ( US_RunEvents::person( "12" ).name, "" );
}

TEST( RunEvents, HtmlSurvivesFurtherArguments )
{
   EXPECT_EQ( US_RunEvents::html( "a<b & 5%2" ), "a&lt;b &amp; 5&#37;2" );
   EXPECT_EQ( QString( "%1 %2" ).arg( US_RunEvents::html( "5%2" ) ).arg( "x" ), "5&#37;2 x" );
}

TEST( RunEvents, PutsNumbersInNumberOrder )
{
   const QStringList ordered = { "",        "2 / A", "2 / A / 280", "2 / B", "10 / A", "10 / a", "20000000000000000000 / A",
                                 "Protein", "S1",    "S02",         "s2",    "S10",    "S10a" };
   for ( int i = 0; i < ordered.size(); ++i )
   {
      for ( int j = 0; j < ordered.size(); ++j )
      {
         EXPECT_EQ( US_RunEvents::numberedLess( ordered[i], ordered[j] ), i < j )
            << qPrintable( ordered[i] ) << " and " << qPrintable( ordered[j] );
      }
   }
}
