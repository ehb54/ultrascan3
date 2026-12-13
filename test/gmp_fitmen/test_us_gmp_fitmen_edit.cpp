//! \file test_us_gmp_fitmen_edit.cpp
// The edit rewrite against US_FitMeniscus::edit_update's, copied below as it
// stands in us_fit_meniscus.cpp (single-triple branch; the all-wavelength
// loop repeats it per file).
#include "us_gmp_fitmen_edit.h"

#include <gtest/gtest.h>

#include <QIODevice>
#include <QStringList>
#include <QTextStream>

namespace
{
QByteArray oracle( const QByteArray& file, bool have3val, bool bott_fit, double mennew, double botnew )
{
   QByteArray  copy = file;
   QTextStream ts( &copy, QIODevice::ReadOnly );
   QString     edtext;
   while ( !ts.atEnd() )
      edtext += ts.readLine() + "\n";
   QString s_meni = QString::asprintf( "%.5f", mennew );
   QString s_bott = QString::asprintf( "%.5f", botnew );
   int     ixmlin = 0, ixmval = 0, ncmval = 0, ncmlin = 0;
   int     ixblin = 0, ixbval = 0, ncbval = 0, ncblin = 0;
   int     demval = 0, debval = 0;
   ixmlin         = edtext.indexOf( "<meniscus radius=" );
   ixmval         = edtext.indexOf( "=\"", ixmlin ) + 2;
   ncmval         = edtext.indexOf( "\"", ixmval + 1 ) - ixmval;
   ncmlin         = edtext.indexOf( ">", ixmlin ) - ixmlin + 1;
   ixblin         = edtext.indexOf( "<bottom radius=" );
   if ( ixblin > 0 )
   {
      ixbval = edtext.indexOf( "=\"", ixblin ) + 2;
      ncbval = edtext.indexOf( "\"", ixbval + 1 ) - ixbval;
      ncblin = edtext.indexOf( ">", ixblin ) - ixblin + 1;
   }
   demval = s_meni.length() - ncmval;
   debval = s_bott.length() - ncbval;
   if ( have3val )
   {
      edtext.replace( ixmval, ncmval, s_meni );
      ncmval += demval;
      ncmlin += demval;
      if ( ixbval > 0 )
      {
         ixbval += demval;
         edtext.replace( ixbval, ncbval, s_bott );
         ixblin += demval;
         ncbval += debval;
         ncblin += debval;
      }
      else
      {
         QString bline = QString( "\n            <bottom radius=\"" ) + s_bott + QString( "\"/>" );
         ixblin        = ixmlin + ncmlin;
         edtext.insert( ixblin, bline );
      }
   }
   else if ( !bott_fit )
   {
      edtext.replace( ixmval, ncmval, s_meni );
   }
   QByteArray  out;
   QTextStream tso( &out, QIODevice::WriteOnly );
   tso << edtext;
   tso.flush();
   return out;
}

QByteArray profile( bool withBottom, const char* eol = "\n", bool finalEol = true )
{
   QStringList lines{ "<?xml version=\"1.0\" encoding=\"UTF-8\"?>",
                      "<!DOCTYPE US_Edit>",
                      "<experiment type=\"Velocity\">",
                      "    <identification>",
                      "        <runid value=\"demo-run\"/>",
                      "        <editGUID value=\"0f4b2a10-1111-4222-8333-944455556666\"/>",
                      "    </identification>",
                      "    <run cell=\"1\" channel=\"A\" wavelength=\"260\">",
                      "        <parameters>",
                      "            <air_gap left=\"5.70000000\" right=\"5.80000000\" tolerance=\"0.03000000\"/>",
                      "            <meniscus radius=\"5.91234000\"/>" };
   if ( withBottom )
   {
      lines << "            <bottom radius=\"7.20000000\"/>";
   }
   lines << "            <data_range left=\"5.98000000\" right=\"7.10000000\"/>"
         << "        </parameters>"
         << "    </run>"
         << "</experiment>";
   QByteArray out = lines.join( eol ).toUtf8();
   if ( finalEol )
   {
      out += eol;
   }
   return out;
}
} // namespace

TEST( US_GmpFitmenEdit, ReadsMeniscusBottomRangeAndGuid )
{
   const US_GmpFitmenEditInfo a = US_GmpFitmenEdit::read( profile( true ) );
   ASSERT_TRUE( a.ok );
   EXPECT_DOUBLE_EQ( a.meniscus, 5.91234 );
   EXPECT_TRUE( a.hasBottom );
   EXPECT_DOUBLE_EQ( a.bottom, 7.2 );
   EXPECT_DOUBLE_EQ( a.dataLeft, 5.98 );
   EXPECT_EQ( a.editGUID, "0f4b2a10-1111-4222-8333-944455556666" );
   EXPECT_FALSE( US_GmpFitmenEdit::read( profile( false ) ).hasBottom );
   EXPECT_FALSE( US_GmpFitmenEdit::read( "<experiment/>" ).ok );
}

TEST( US_GmpFitmenEdit, RewriteMatchesTheDesktopByteForByte )
{
   struct Case
   {
      bool        bottomLine;
      const char* eol;
      bool        finalEol;
      bool        three;
      double      meniscus;
      double      bottom;
   };
   const Case cases[] = { { false, "\n", true, false, 5.9, 0.0 },        { true, "\n", true, false, 5.912345, 0.0 },
                          { false, "\r\n", false, false, 5.95, 0.0 },    { true, "\n", true, true, 5.91, 7.215 },
                          { false, "\n", true, true, 5.91, 7.215 },      { true, "\r\n", true, true, 5.9, 7.1 },
                          { false, "\n", false, true, 5.912344, 7.22226 } };
   for ( const Case& c : cases )
   {
      const QByteArray in = profile( c.bottomLine, c.eol, c.finalEol );
      QString          error;
      const QByteArray got = US_GmpFitmenEdit::rewrite( in, true, c.meniscus, c.three, c.bottom, error );
      EXPECT_EQ( got, oracle( in, c.three, false, c.meniscus, c.bottom ) ) << c.meniscus << " " << c.bottom;
      const US_GmpFitmenEditInfo after = US_GmpFitmenEdit::read( got );
      EXPECT_EQ( QString::number( after.meniscus, 'f', 5 ), QString::asprintf( "%.5f", c.meniscus ) );
      if ( c.three )
      {
         EXPECT_EQ( QString::number( after.bottom, 'f', 5 ), QString::asprintf( "%.5f", c.bottom ) );
      }
   }
}

TEST( US_GmpFitmenEdit, RewriteRefusesAProfileWithoutAMeniscus )
{
   QString error;
   EXPECT_TRUE( US_GmpFitmenEdit::rewrite( "<experiment/>\n", true, 5.9, false, 0.0, error ).isEmpty() );
   EXPECT_FALSE( error.isEmpty() );
}
