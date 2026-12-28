//! \file us_gmp_fitmen_edit.cpp
#include "us_gmp_fitmen_edit.h"

#include <QIODevice>
#include <QTextStream>

namespace
{
//! Index and length of the value in the attribute that starts at \a tag.
bool attribute( const QString& text, const QString& tag, int& lineAt, int& valueAt, int& valueLen, int& lineLen )
{
   lineAt = text.indexOf( tag );
   if ( lineAt < 0 )
   {
      return false;
   }
   valueAt  = text.indexOf( "=\"", lineAt ) + 2;
   valueLen = text.indexOf( "\"", valueAt + 1 ) - valueAt;
   lineLen  = text.indexOf( ">", lineAt ) - lineAt + 1;
   return true;
}
} // namespace

QString US_GmpFitmenEdit::normalized( const QByteArray& xml )
{
   QByteArray  copy = xml;
   QTextStream ts( &copy, QIODevice::ReadOnly );
   QString     text;
   while ( !ts.atEnd() )
   {
      text += ts.readLine() + "\n";
   }
   return text;
}

US_GmpFitmenEditInfo US_GmpFitmenEdit::read( const QByteArray& xml )
{
   US_GmpFitmenEditInfo info;
   const QString        text = normalized( xml );
   int                  at, vat, vlen, llen;
   if ( !attribute( text, "<meniscus radius=", at, vat, vlen, llen ) )
   {
      info.error = "The edit profile has no meniscus";
      return info;
   }
   info.meniscus = text.mid( vat, vlen ).toDouble();
   if ( !attribute( text, "<data_range left=", at, vat, vlen, llen ) )
   {
      info.error = "The edit profile has no data range";
      return info;
   }
   info.dataLeft = text.mid( vat, vlen ).toDouble();
   if ( attribute( text, "<bottom radius=", at, vat, vlen, llen ) && at > 0 )
   {
      info.hasBottom = true;
      info.bottom    = text.mid( vat, vlen ).toDouble();
   }
   const int g = text.indexOf( "<editGUID" );
   if ( g >= 0 )
   {
      info.editGUID = text.mid( g ).section( '"', 1, 1 );
   }
   info.ok = true;
   return info;
}

QByteArray US_GmpFitmenEdit::rewrite( const QByteArray& xml,
                                      bool              setMeniscus,
                                      double            meniscus,
                                      bool              setBottom,
                                      double            bottom,
                                      QString&          error )
{
   QString       edtext = normalized( xml );
   const QString s_meni = QString::asprintf( "%.5f", meniscus );
   const QString s_bott = QString::asprintf( "%.5f", bottom );

   int           ixmlin = 0, ixmval = 0, ncmval = 0, ncmlin = 0;
   int           ixblin = 0, ixbval = 0, ncbval = 0;
   int           ixllin = 0, ixlval = 0, nclval = 0, nclln = 0;
   if ( !attribute( edtext, "<meniscus radius=", ixmlin, ixmval, ncmval, ncmlin ) )
   {
      error = "The edit profile has no meniscus";
      return QByteArray();
   }
   if ( !attribute( edtext, "<data_range left=", ixllin, ixlval, nclval, nclln ) )
   {
      error = "The edit profile has no data range";
      return QByteArray();
   }
   ixblin = edtext.indexOf( "<bottom radius=" );
   if ( ixblin > 0 )
   {
      ixbval = edtext.indexOf( "=\"", ixblin ) + 2;
      ncbval = edtext.indexOf( "\"", ixbval + 1 ) - ixbval;
   }
   const int demval = s_meni.length() - ncmval;
   const int debval = s_bott.length() - ncbval;
   Q_UNUSED( debval );

   const auto insertBottom = [&]()
   {
      const QString bline = QString( "\n            <bottom radius=\"" ) + s_bott + QString( "\"/>" );
      ixblin              = ixmlin + ncmlin;
      edtext.insert( ixblin, bline );
   };

   if ( setMeniscus && setBottom )
   {
      edtext.replace( ixmval, ncmval, s_meni );
      ncmlin += demval;
      if ( ixbval > 0 )
      {
         // As the desktop does: the bottom is taken to follow the meniscus.
         ixbval += demval;
         edtext.replace( ixbval, ncbval, s_bott );
      }
      else
      {
         insertBottom();
      }
   }
   else if ( setMeniscus )
   {
      edtext.replace( ixmval, ncmval, s_meni );
   }
   else if ( setBottom )
   {
      if ( ixbval > 0 )
      {
         edtext.replace( ixbval, ncbval, s_bott );
      }
      else
      {
         insertBottom();
      }
   }

   QByteArray  out;
   QTextStream tso( &out, QIODevice::WriteOnly );
   tso << edtext;
   tso.flush();
   return out;
}
