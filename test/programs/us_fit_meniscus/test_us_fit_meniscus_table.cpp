//! \file test_us_fit_meniscus_table.cpp
// The fit-meniscus table reader (US_FitMeniscusTable::parse) and the rule for a usable 2nd order fit.
// In GMP a table that cannot be read exactly must fail the triple: no row may be dropped or shifted.

#include "us3_gui_test_main.h"

#include <limits>

#include "us_fit_meniscus_table.h"

using namespace US_FitMeniscusTable;

namespace
{
struct Parsed
{
      bool            ok = false;
      QVector<double> meni;
      QVector<double> bott;
      QVector<double> rmsd;
      QStringList     rows;
      QString         error;
};

Parsed read( const QString& text, bool strict = true )
{
   Parsed p;
   p.ok = parse( text, p.meni, p.bott, p.rmsd, p.rows, p.error, strict );
   return p;
}

QString joined( const QVector<double>& v )
{
   QStringList l;

   for ( double d : v )
   {
      l << QString::number( d );
   }

   return l.join( ' ' );
}
} // namespace

// The table must be refused, with nothing left over for the caller to use, and the error must contain 'needle'.
#define VERIFY_INVALID( text, needle )                                                                                             \
   do                                                                                                                              \
   {                                                                                                                               \
      const Parsed p_ = read( text );                                                                                              \
      QVERIFY2( !p_.ok, qPrintable( QString( text ) ) );                                                                           \
      QVERIFY( !p_.error.isEmpty() );                                                                                              \
      QVERIFY( p_.meni.isEmpty() );                                                                                                \
      QVERIFY( p_.bott.isEmpty() );                                                                                                \
      QVERIFY( p_.rmsd.isEmpty() );                                                                                                \
      QVERIFY( p_.rows.isEmpty() );                                                                                                \
      QVERIFY2( p_.error.contains( QString( needle ) ), qPrintable( p_.error ) );                                                  \
   } while ( 0 )

class US_FitMeniscusTableTest : public QObject
{
      Q_OBJECT

   private slots:
      // ---- valid tables --------------------------------------------------------------------------------------

      void twoColumns()
      {
         const Parsed p = read( "5.900000 1.000000e-02\n6.000000 5.000000e-03\n6.100000 4.000000e-03\n" );
         QVERIFY2( p.ok, qPrintable( p.error ) );
         QCOMPARE( p.meni.size(), 3 );
         QCOMPARE( p.rmsd.size(), 3 );
         QVERIFY( p.bott.isEmpty() ); // no bottom column: have3val is false
         QCOMPARE( p.meni[1], 6.0 );
         QCOMPARE( p.rmsd[1], 5.0e-3 );
         QCOMPARE( p.rows.size(), 3 );
         QCOMPARE( p.rows[0], QString( "  1 : 5.90000, 0.01000000" ) );
      }

      void threeColumns()
      {
         const Parsed p = read( "5.9 7.2 1.0e-02\n6.0 7.3 5.0e-03\n" );
         QVERIFY2( p.ok, qPrintable( p.error ) );
         QCOMPARE( p.meni.size(), 2 );
         QCOMPARE( p.bott.size(), 2 ); // as many bottoms as meniscus values
         QCOMPARE( p.rmsd.size(), 2 );
         QCOMPARE( p.bott[1], 7.3 );
         QCOMPARE( p.rmsd[1], 5.0e-3 );
         QCOMPARE( p.rows[1], QString( "  2 : 6.00000, 7.30000, 0.00500000" ) );
      }

      void optionalIndexColumn()
      {
         // An index in front of a 3-column row is read and ignored.
         const Parsed p = read( "1 5.9 7.2 1.0e-02\n2 6.0 7.3 5.0e-03\n  3 : 6.1, 7.4, 4.0e-03\n" );
         QVERIFY2( p.ok, qPrintable( p.error ) );
         QCOMPARE( p.meni.size(), 3 );
         QCOMPARE( p.meni[0], 5.9 );
         QCOMPARE( p.bott[2], 7.4 );
         QCOMPARE( p.rmsd[2], 4.0e-3 );
      }

      void separatorsAndLineEndings()
      {
         const Parsed p = read( "5.9,\t1.0e-02\r\n\r\n 6.0   5.0e-03 \r\n" );
         QVERIFY2( p.ok, qPrintable( p.error ) );
         QCOMPARE( p.meni.size(), 2 );
      }

      void headerAndTitleLinesAreIgnored()
      {
         const Parsed p = read( "Meniscus   RMSD\n"
                                "Run 1207 2B\n"     // text with one number
                                "Date 2024 03 15\n" // text with three numbers, none a radius
                                "5.9 1.0e-02\n"
                                "6.0 5.0e-03\n" );
         QVERIFY2( p.ok, qPrintable( p.error ) );
         QCOMPARE( p.meni.size(), 2 );
         QVERIFY( p.bott.isEmpty() ); // the 3-number title must not decide the columns
      }

      void rowsOutsideTheRadiusRangeAreNotData()
      {
         const Parsed p = read( "9.5 1.0e-02\n5.9 1.0e-02\n3.0 2.0e-02\n6.0 5.0e-03\n" );
         QVERIFY2( p.ok, qPrintable( p.error ) );
         QCOMPARE( p.meni.size(), 2 );
         QCOMPARE( p.meni[0], 5.9 );
         QCOMPARE( p.meni[1], 6.0 );
      }

      void strayNumberIsNotData()
      {
         const Parsed p = read( "12\n5.9 1.0e-02\n6.0 5.0e-03\n" );
         QVERIFY2( p.ok, qPrintable( p.error ) );
         QCOMPARE( p.meni.size(), 2 );
      }

      void emptyOrHeaderOnlyTextIsValidButEmpty()
      {
         QVERIFY( read( "" ).ok );
         QVERIFY( read( "Meniscus RMSD\n" ).meni.isEmpty() );
      }

      // ---- NaN / Inf and missing values: the table is refused -------------------------------------------------

      void invalidTables_data()
      {
         QTest::addColumn<QString>( "text" );
         QTest::addColumn<QString>( "needle" ); // must be in the error

         // NaN / Inf: these rows used to be dropped, or shifted into a different layout
         QTest::newRow( "nan rmsd" ) << "5.9 1.0e-02\n6.0 nan\n6.1 4.0e-03\n"
                                     << "line 2";
         QTest::newRow( "nan bottom, 3 columns" ) << "5.9 7.2 1.0e-02\n6.0 nan 5.0e-03\n"
                                                  << "line 2";
         QTest::newRow( "nan meniscus" ) << "nan 1.0e-02\n6.0 5.0e-03\n"
                                         << "line 1";
         QTest::newRow( "non-finite in a text line" ) << "fit 6.0 nan\n5.9 1.0e-02\n"
                                                      << "non-finite";

         // missing values
         QTest::newRow( "lone radius" ) << "5.9 1.0e-02\n6.0\n6.1 4.0e-03\n"
                                        << "line 2";
         QTest::newRow( "lone radius first" ) << "5.9\n"
                                              << "missing";
         QTest::newRow( "missing rmsd, 3 columns" ) << "5.9 7.2 1.0e-02\n5.85 6.9\n6.0 7.3 5.0e-03\n"
                                                    << "line 2";
         QTest::newRow( "missing bottom, 3 columns" ) << "5.9 7.2 1.0e-02\n5.85 0.0008\n6.0 7.3 5.0e-03\n"
                                                      << "line 2";
         QTest::newRow( "missing radius, 3 columns" ) << "5.9 7.2 1.0e-02\n7.2 1.0e-02\n6.0 7.3 5.0e-03\n"
                                                      << "line 2";
         QTest::newRow( "missing value, indexed" ) << "1 5.9 7.2 1.0e-02\n2 5.85 6.9\n3 6.0 7.3 5.0e-03\n"
                                                   << "line 2";
         QTest::newRow( "missing value, indexed, last" ) << "1 5.9 7.2 1.0e-02\n2 6.0 7.3 5.0e-03\n3 6.1 7.4\n"
                                                         << "line 3";
         QTest::newRow( "extra value, 2 columns" ) << "5.9 1.0e-02\n6.0 5.0e-03 0.1\n"
                                                   << "line 2";
         QTest::newRow( "extra value, 3 columns" ) << "5.9 7.2 1.0e-02\n6.0 7.3 5.0e-03 1.0e-03 7\n"
                                                   << "line 2";
         QTest::newRow( "first row decides the columns" ) << "5.9 1.0e-02\n6.0 7.3 5.0e-03\n6.1 7.4 4.0e-03\n"
                                                          << "line 2";
         QTest::newRow( "index not an integer" ) << "1.5 5.9 7.2 1.0e-02\n"
                                                 << "index";
      }

      void invalidTables()
      {
         QFETCH( QString, text );
         QFETCH( QString, needle );
         VERIFY_INVALID( text, needle );
      }

      void nonFiniteSpellings_data()
      {
         QTest::addColumn<QString>( "token" );

         const char* bad[] = { "nan",     "NaN",     "NAN",    "-nan",  "+nan",     "nan(0x8000000000000)",
                               "inf",     "Inf",     "-inf",   "+INF",  "infinity", "-Infinity",
                               "1.#QNAN", "-1.#IND", "1.#INF", "1e999", "-1e999" };

         for ( const char* tok : bad )
         {
            QTest::newRow( tok ) << QString( tok );
         }
      }

      void nonFiniteSpellings()
      {
         QFETCH( QString, token );
         VERIFY_INVALID( QString( "5.9 1.0e-02\n6.0 %1\n" ).arg( token ), "non-finite" );
      }

      // ---- not strict (standalone window): a bad row is skipped, as it always was -------------------------------

      void standaloneSkipsABadRow_data()
      {
         QTest::addColumn<QString>( "text" );
         QTest::addColumn<QString>( "meniscus" ); // the rows that are kept, as "5.9 6.1"
         QTest::addColumn<bool>( "threeColumns" );

         QTest::newRow( "nan rmsd" ) << "5.9 1.0e-02\n6.0 nan\n6.1 4.0e-03\n"
                                     << "5.9 6.1" << false;
         QTest::newRow( "inf rmsd" ) << "5.9 1.0e-02\n6.0 -inf\n6.1 4.0e-03\n"
                                     << "5.9 6.1" << false;
         QTest::newRow( "nan meniscus" ) << "nan 1.0e-02\n6.0 5.0e-03\n"
                                         << "6" << false;
         QTest::newRow( "nan bottom" ) << "5.9 7.2 1.0e-02\n6.0 nan 5.0e-03\n6.1 7.4 4.0e-03\n"
                                       << "5.9 6.1" << true;
         QTest::newRow( "lone radius" ) << "5.9 1.0e-02\n6.0\n6.1 4.0e-03\n"
                                        << "5.9 6.1" << false;
         QTest::newRow( "missing rmsd, 3 columns" ) << "5.9 7.2 1.0e-02\n5.85 6.9\n6.1 7.4 4.0e-03\n"
                                                    << "5.9 6.1" << true;
         QTest::newRow( "missing bottom, 3 columns" ) << "5.9 7.2 1.0e-02\n5.85 0.0008\n6.1 7.4 4.0e-03\n"
                                                      << "5.9 6.1" << true;
         QTest::newRow( "extra value" ) << "5.9 1.0e-02\n6.0 5.0e-03 0.1\n6.1 4.0e-03\n"
                                        << "5.9 6.1" << false;
         QTest::newRow( "missing value, indexed" ) << "1 5.9 7.2 1.0e-02\n2 5.85 6.9\n3 6.1 7.4 4.0e-03\n"
                                                   << "5.9 6.1" << true;
         QTest::newRow( "index not an integer" ) << "1 5.9 7.2 1.0e-02\n1.5 6.0 7.3 5.0e-03\n3 6.1 7.4 4.0e-03\n"
                                                 << "5.9 6.1" << true;
         QTest::newRow( "first row bad, others decide" ) << "5.9 nan\n6.0 7.3 5.0e-03\n6.1 7.4 4.0e-03\n"
                                                         << "6 6.1" << true;
      }

      void standaloneSkipsABadRow()
      {
         QFETCH( QString, text );
         QFETCH( QString, meniscus );
         QFETCH( bool, threeColumns );

         const Parsed p = read( text, false ); // no error, no failure: the window just uses the good rows
         QVERIFY( p.ok );
         QVERIFY( p.error.isEmpty() );
         QCOMPARE( joined( p.meni ), meniscus );
         QCOMPARE( p.rmsd.size(), p.meni.size() );
         QCOMPARE( p.bott.size(), threeColumns ? p.meni.size() : 0 ); // the columns stay consistent
         QCOMPARE( p.rows.size(), p.meni.size() );
      }

      void standaloneAndStrictAgreeOnAGoodTable()
      {
         const QString text = "5.9 7.2 1.0e-02\n6.0 7.3 5.0e-03\nMeniscus RMSD\n9.5 7.0 1.0\n";
         const Parsed  a    = read( text, true );
         const Parsed  b    = read( text, false );
         QVERIFY( a.ok && b.ok );
         QCOMPARE( a.meni, b.meni );
         QCOMPARE( a.bott, b.bott );
         QCOMPARE( a.rmsd, b.rmsd );
         QCOMPARE( a.rows, b.rows );
      }

      void strictIsTheDefault()
      {
         // GMP must never get the lenient reading by leaving the argument out.
         QVector<double> m, b, r;
         QStringList     rows;
         QString         error;
         QVERIFY( !parse( "5.9 1.0e-02\n6.0 nan\n", m, b, r, rows, error ) );
         QVERIFY( !error.isEmpty() );
      }

      void failureClearsEverythingReadSoFar()
      {
         // The rows before the bad one must not be left behind.
         const Parsed p = read( "5.9 1.0e-02\n6.0 5.0e-03\n6.1 nan\n" );
         QVERIFY( !p.ok );
         QVERIFY( p.meni.isEmpty() );
         QVERIFY( p.rmsd.isEmpty() );
         QVERIFY( p.rows.isEmpty() );
      }

      void errorNamesTheLineAndTheRow()
      {
         const Parsed p = read( "Meniscus RMSD\n5.9 1.0e-02\n6.0 nan\n" );
         QVERIFY( !p.ok );
         QVERIFY2( p.error.contains( "line 3" ), qPrintable( p.error ) );
         QVERIFY2( p.error.contains( "6.0 nan" ), qPrintable( p.error ) );
      }

      // ---- 2nd order fit --------------------------------------------------------------------------------------

      void onlyAnUpwardParabolaHasAMinimum()
      {
         const double inf = std::numeric_limits<double>::infinity();
         const double nan = std::numeric_limits<double>::quiet_NaN();

         QVERIFY( second_order_has_minimum( 2.5e-3 ) );
         QVERIFY( second_order_has_minimum( std::numeric_limits<double>::min() ) );

         // Opens downward: the vertex is the HIGHEST rmsd.
         QVERIFY( !second_order_has_minimum( -2.5e-3 ) );
         QVERIFY( !second_order_has_minimum( -std::numeric_limits<double>::min() ) );

         // A line, or no usable coefficient: no vertex at all.
         QVERIFY( !second_order_has_minimum( 0.0 ) );
         QVERIFY( !second_order_has_minimum( -0.0 ) );
         QVERIFY( !second_order_has_minimum( nan ) );
         QVERIFY( !second_order_has_minimum( inf ) );
         QVERIFY( !second_order_has_minimum( -inf ) );
      }

      void vertexOfTheAcceptedFitIsItsMinimum()
      {
         // y = c0 + c1 x + c2 x^2 with c2 > 0: the vertex -c1 / (2 c2) has the smallest y, as the callers use it.
         const double c0 = 3.0e-2, c1 = -1.2e-2, c2 = 1.0e-3;
         QVERIFY( second_order_has_minimum( c2 ) );
         const double xv = -c1 / ( 2.0 * c2 );
         const auto   y  = [&]( double x ) { return c0 + c1 * x + c2 * x * x; };
         QVERIFY( y( xv ) < y( xv - 0.5 ) );
         QVERIFY( y( xv ) < y( xv + 0.5 ) );

         // With c2 < 0 the same formula gives a vertex that is the maximum, which is what the rule keeps out.
         const double c2n = -c2;
         QVERIFY( !second_order_has_minimum( c2n ) );
         const double xvn = -c1 / ( 2.0 * c2n );
         const auto   yn  = [&]( double x ) { return c0 + c1 * x + c2n * x * x; };
         QVERIFY( yn( xvn ) > yn( xvn - 0.5 ) );
         QVERIFY( yn( xvn ) > yn( xvn + 0.5 ) );
      }

      // ---- change of Fit Order after the GMP window is open (ultrascan-tickets#1216) --------------------------
      // RefitMonitor decides, once per fit, what the window does; the window calls it at startup and after each refit.

      void refitTableOfTheReviewIsValid()
      {
         // 12 points, i = 0..11, t = i / 5.5 - 1, radius = 6 + 0.5 t, rmsd = 0.01 + 0.001 ( t^2 - 1.5 t - 0.18 t^3 )
         QString text;

         for ( int ii = 0; ii < 12; ii++ )
         {
            const double t = ii / 5.5 - 1.0;
            text += QString( "%1 %2\n" )
                       .arg( 6.0 + 0.5 * t, 0, 'f', 6 )
                       .arg( 0.01 + 0.001 * ( t * t - 1.5 * t - 0.18 * t * t * t ), 0, 'f', 9 );
         }

         const Parsed p = read( text );
         QVERIFY2( p.ok, qPrintable( p.error ) );
         QCOMPARE( p.meni.size(), 12 );
      }

      void refitToFailedFitAsksEachTimeUntilStop()
      {
         RefitMonitor mon;
         mon.start( false );                                                // valid fit at startup
         QCOMPARE( mon.evaluate( false, false ), RefitMonitor::NOTHING );   // order 2
         QCOMPARE( mon.evaluate( true, false ), RefitMonitor::ASK_FAILED ); // order 9: failed fit
         QVERIFY( !mon.finished() );                                        // not final: the user can change the order
         QCOMPARE( mon.evaluate( false, false ), RefitMonitor::NOTHING );   // back at a usable order
         QCOMPARE( mon.evaluate( true, false ), RefitMonitor::ASK_FAILED ); // order 4 or 5: asks again
         mon.finish();                                                      // Stop: the signal is emitted once
         QVERIFY( mon.finished() );
         QCOMPARE( mon.evaluate( true, false ), RefitMonitor::NOTHING );
         QCOMPARE( mon.evaluate( false, true ), RefitMonitor::NOTHING );
      }

      void refitToExtrapolationAsksEachTime()
      {
         RefitMonitor mon;
         mon.start( false );
         QCOMPARE( mon.evaluate( false, true ), RefitMonitor::ASK_RANGE ); // order 3: outside the range
         QCOMPARE( mon.evaluate( false, true ), RefitMonitor::ASK_RANGE ); // every refit asks again
         QCOMPARE( mon.evaluate( false, false ), RefitMonitor::NOTHING );  // back inside the range
         QVERIFY( !mon.finished() );
      }

      void failedFitAtStartIsLeftToTheCaller()
      {
         RefitMonitor mon;
         mon.start( true ); // the caller checks bad_men_vals after the constructor
         QCOMPARE( mon.evaluate( true, false ), RefitMonitor::NOTHING );
         QVERIFY( mon.finished() );
         QCOMPARE( mon.evaluate( true, false ), RefitMonitor::NOTHING );
      }

      void stopEndsTheReporting()
      {
         RefitMonitor mon;
         mon.start( false );
         QCOMPARE( mon.evaluate( false, true ), RefitMonitor::ASK_RANGE );
         mon.finish(); // Stop pressed: the cancellation signal has been emitted
         QCOMPARE( mon.evaluate( true, false ), RefitMonitor::NOTHING );
         QCOMPARE( mon.evaluate( false, true ), RefitMonitor::NOTHING );
      }
};

US3_GUI_TEST_MAIN( US_FitMeniscusTableTest )

#include "test_us_fit_meniscus_table.moc"
