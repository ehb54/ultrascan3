//! \file us_gmp_aggregate_version.cpp
#include "us_gmp_aggregate_version.h"

#include <QCryptographicHash>
#include <QRegularExpression>

const char* const US_GmpAggregateVersion::gmpReport = "gmpReport";

QList< US_GmpAggregateVersion::TableSpec > US_GmpAggregateVersion::gmpReportTables()
{
   // us3_row_version_tables.tsv, aggregate gmpReport.  The run's stages row is
   // a claim table: it is the run lock, not part of the version.
   return { { "autoflowGMPReport", "ID", "autoflowHistoryID" },
            { "autoflowGMPReportEsign", "ID", "autoflowID" },
            { "autoflowGMPReportEsignHistory", "ID", "autoflowID" } };
}

bool US_GmpAggregateVersion::bytes( const QString& aggregate, const QList< US_GmpAggregateTable >& tables,
                                    QByteArray& out, QString& error )
{
   static const QRegularExpression unsignedInt( "\\A(0|[1-9][0-9]*)\\z" );
   QByteArray                      b = "agg-v1\n" + aggregate.toUtf8() + "\n";
   for ( const US_GmpAggregateTable& t : tables )
   {
      b += t.name.toUtf8() + "\n" + QByteArray::number( t.rows.size() ) + "\n";
      for ( const QStringList& row : t.rows )
      {
         QByteArrayList fields;
         for ( const QString& v : row )
         {
            if ( v.isNull() )
            {
               fields << "0:";
               continue;
            }
            if ( !unsignedInt.match( v ).hasMatch() )
            {
               error = QString( "%1: not an unsigned integer: %2" ).arg( t.name, v );
               return false;
            }
            fields << QByteArray::number( v.size() ) + ":" + v.toLatin1();
         }
         b += fields.join( ',' ) + "\n";
      }
   }
   out = b;
   return true;
}

QByteArray US_GmpAggregateVersion::version( const QString& aggregate, const QList< US_GmpAggregateTable >& tables,
                                            QString& error )
{
   QByteArray b;
   if ( !bytes( aggregate, tables, b, error ) )
   {
      return QByteArray();
   }
   return QCryptographicHash::hash( b, QCryptographicHash::Sha256 ).toHex();
}
