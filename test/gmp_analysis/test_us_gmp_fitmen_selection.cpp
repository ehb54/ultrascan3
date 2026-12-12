//! \file test_us_gmp_fitmen_selection.cpp
#include "us_gmp_fitmen_selection.h"

#include <gtest/gtest.h>

namespace
{
QByteArray profile( double meniscus, double left )
{
   return QString( "<experiment>\n    <identification>\n        <editGUID value=\"g\"/>\n    </identification>\n"
                   "            <meniscus radius=\"%1\"/>\n            <data_range left=\"%2\" right=\"7.1\"/>\n"
                   "</experiment>\n" )
      .arg( meniscus, 0, 'f', 8 )
      .arg( left, 0, 'f', 8 )
      .toUtf8();
}

US_GmpFitmenEditRecord edit( int id, const QString& name, double left )
{
   US_GmpFitmenEditRecord e;
   e.editID   = id;
   e.filename = name;
   e.data     = profile( 5.9, left );
   e.info     = US_GmpFitmenEdit::read( e.data );
   return e;
}

//! A meniscus set of \a n rows centred near 5.86, its models in iteration order.
US_GmpFitmenInputs meniscusInputs( int n = 9 )
{
   US_GmpFitmenInputs in;
   in.requestID = 11;
   in.triple    = "1.A.260";
   QVector<US_GmpFitmenRow> rows;
   for ( int ii = 0; ii < n; ii++ )
   {
      const double m    = 5.82 + 0.01 * ii;
      const double rmsd = 0.004 + 0.5 * ( m - 5.86 ) * ( m - 5.86 );
      rows << US_GmpFitmenRow{ m, 0.0, rmsd * rmsd };
      US_GmpFitmenModel model;
      model.modelID  = 100 + ii;
      model.iterID   = QString( "i%1-m%2" ).arg( ii + 1, 2, 10, QChar( '0' ) ).arg( qRound( m * 10000 ) );
      model.meniscus = m;
      in.cleanupModels << model;
   }
   in.tableLines = US_GmpFitmenFit::tableLines( rows, false );
   in.table      = US_GmpFitmenFit::parse( in.tableLines );
   in.edits << edit( 1, "demo.e1.RI.1.A.260.xml", 5.95 ) << edit( 2, "demo.e1.RI.1.A.280.xml", 5.97 );
   return in;
}

US_GmpFitmenChoice meniscusAt( double m )
{
   US_GmpFitmenChoice c;
   c.hasMeniscus = true;
   c.meniscus    = m;
   return c;
}
} // namespace

TEST( US_GmpFitmenSelection, TheRecommendationIsSelectedAndKeepsTheNearestModel )
{
   const US_GmpFitmenInputs in = meniscusInputs();
   const auto               rv = US_GmpFitmenSelection::review( in, US_GmpFitmenSettings() );
   ASSERT_TRUE( rv.ok );
   EXPECT_EQ( rv.mode, "meniscus" );
   const auto d = US_GmpFitmenSelection::decide( in, rv, meniscusAt( rv.recommendedMeniscus ) );
   ASSERT_TRUE( d.ok ) << d.message.toStdString();
   EXPECT_EQ( d.action, "best fit selected" );
   EXPECT_TRUE( d.setMeniscus );
   EXPECT_FALSE( d.setBottom );
   EXPECT_EQ( d.retainedModelID, 104 );
   EXPECT_EQ( d.removeModelIDs.size(), 8 );
   EXPECT_EQ( d.cleanup, "removed" );
   ASSERT_EQ( d.edits.size(), 2 );
   EXPECT_TRUE( d.edits[ 1 ].contains( QString::asprintf( "<meniscus radius=\"%.5f\"/>", rv.recommendedMeniscus ).toUtf8() ) );
}

TEST( US_GmpFitmenSelection, AnotherValueIsModified )
{
   const US_GmpFitmenInputs in = meniscusInputs();
   const auto               rv = US_GmpFitmenSelection::review( in, US_GmpFitmenSettings() );
   const auto               d  = US_GmpFitmenSelection::decide( in, rv, meniscusAt( 5.83 ) );
   ASSERT_TRUE( d.ok );
   EXPECT_EQ( d.action, "modified" );
   EXPECT_EQ( d.retainedModelID, 101 );
}

TEST( US_GmpFitmenSelection, EveryEditsDataRangeIsCheckedBeforeAnyWrite )
{
   const US_GmpFitmenInputs in = meniscusInputs();
   const auto               rv = US_GmpFitmenSelection::review( in, US_GmpFitmenSettings() );
   const auto               d  = US_GmpFitmenSelection::decide( in, rv, meniscusAt( 5.96 ) );
   EXPECT_FALSE( d.ok );
   EXPECT_EQ( d.field, "meniscus" );
   EXPECT_TRUE( d.message.contains( "demo.e1.RI.1.A.260.xml" ) );
   EXPECT_TRUE( d.edits.isEmpty() );
}

TEST( US_GmpFitmenSelection, LimitsAreTheDesktops )
{
   US_GmpFitmenInputs in = meniscusInputs();
   for ( US_GmpFitmenEditRecord& e : in.edits )
   {
      e.info.dataLeft = 9.0;
   }
   const auto rv = US_GmpFitmenSelection::review( in, US_GmpFitmenSettings() );
   EXPECT_EQ( US_GmpFitmenSelection::decide( in, rv, meniscusAt( 7.00001 ) ).field, "meniscus" );
   EXPECT_TRUE( US_GmpFitmenSelection::decide( in, rv, meniscusAt( 7.0 ) ).ok );
   US_GmpFitmenChoice both = meniscusAt( 5.9 );
   both.hasBottom          = true;
   EXPECT_EQ( US_GmpFitmenSelection::decide( in, rv, both ).field, "selection" );
}

TEST( US_GmpFitmenSelection, NothingIsRemovedWhenIterationsDoNotMapToRows )
{
   US_GmpFitmenInputs in = meniscusInputs();
   std::swap( in.cleanupModels[ 0 ].meniscus, in.cleanupModels[ 1 ].meniscus );
   const auto rv = US_GmpFitmenSelection::review( in, US_GmpFitmenSettings() );
   const auto d  = US_GmpFitmenSelection::decide( in, rv, meniscusAt( rv.recommendedMeniscus ) );
   ASSERT_TRUE( d.ok );
   EXPECT_EQ( d.cleanup, "not_one_to_one" );
   EXPECT_TRUE( d.removeModelIDs.isEmpty() );
   EXPECT_EQ( d.retainedModelID, 0 );

   US_GmpFitmenInputs bound = meniscusInputs();
   bound.boundExperiment    = true;
   EXPECT_EQ( US_GmpFitmenSelection::decide( bound, rv, meniscusAt( 5.86 ) ).cleanup, "bound_experiment" );
}

TEST( US_GmpFitmenSelection, CombinedFitClassifiesOnTheWrittenValues )
{
   US_GmpFitmenInputs       in;
   QVector<US_GmpFitmenRow> rows;
   for ( int im = 0; im < 3; im++ )
   {
      for ( int ib = 0; ib < 3; ib++ )
      {
         const double m = 5.90 + 0.01 * im, b = 7.10 + 0.01 * ib;
         const double r = 0.003 + ( m - 5.91 ) * ( m - 5.91 ) + 0.3 * ( b - 7.11 ) * ( b - 7.11 ) + 0.0001 * ( im + ib );
         rows << US_GmpFitmenRow{ m, b, r * r };
      }
   }
   in.tableLines = US_GmpFitmenFit::tableLines( rows, false );
   in.table      = US_GmpFitmenFit::parse( in.tableLines );
   in.edits << edit( 1, "demo.e1.RI.1.A.260.xml", 5.99 );
   const auto rv = US_GmpFitmenSelection::review( in, US_GmpFitmenSettings() );
   ASSERT_TRUE( rv.ok );
   EXPECT_EQ( rv.mode, "meniscus_bottom" );
   US_GmpFitmenChoice c;
   c.hasMeniscus = c.hasBottom = true;
   c.meniscus                  = rv.recommendedMeniscus + 4e-6;
   c.bottom                    = rv.recommendedBottom;
   const auto d                = US_GmpFitmenSelection::decide( in, rv, c );
   ASSERT_TRUE( d.ok );
   EXPECT_TRUE( d.setBottom );
   EXPECT_EQ( d.meniscus, rv.recommendedMeniscus );
   EXPECT_EQ( d.action, "best fit selected" );
   c.bottom = 6.9;
   EXPECT_EQ( US_GmpFitmenSelection::decide( in, rv, c ).field, "bottom" );
}

TEST( US_GmpFitmenSelection, VersionFollowsRowsAndSettings )
{
   US_GmpFitmenInputs in = meniscusInputs();
   in.modelKeys << "101:1" << "100:1";
   const QByteArray v = US_GmpFitmenSelection::version( in, US_GmpFitmenSettings() );
   EXPECT_EQ( v.size(), 64 );
   US_GmpFitmenSettings s3;
   s3.order = 3;
   EXPECT_NE( US_GmpFitmenSelection::version( in, s3 ), v );
   US_GmpFitmenInputs more = in;
   more.modelKeys << "102:1";
   EXPECT_NE( US_GmpFitmenSelection::version( more, US_GmpFitmenSettings() ), v );
   US_GmpFitmenInputs reordered = in;
   std::swap( reordered.modelKeys[ 0 ], reordered.modelKeys[ 1 ] );
   EXPECT_EQ( US_GmpFitmenSelection::version( reordered, US_GmpFitmenSettings() ), v );
}

TEST( US_GmpFitmenSelection, AuditTripleIsTheDesktops )
{
   EXPECT_EQ( US_GmpFitmenSelection::auditTriple( "1.A.260" ), "1 / A / 260" );
}
