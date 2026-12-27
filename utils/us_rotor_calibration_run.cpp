//! \file us_rotor_calibration_run.cpp
#include "us_rotor_calibration_run.h"
#include "ius_db2.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <tuple>

using C = US_RotorCalibrationCalc;
using O = US_GmpFitmenOutcome;
using R = US_GmpFitmenResult;

namespace
{
R refused( const QString& reason, const QString& message )
{
   return R::make( O::NotEligible, reason, message );
}

R failed( const QString& message )
{
   return R::make( O::Failed, "failed", message );
}

//! Up to \a max evenly spaced indexes of \a count, the last always included.
QVector<int> spaced( int count, int max )
{
   if ( max == 1 && count > 0 )
   {
      return { count - 1 };
   }
   QVector<int> ix;
   for ( int k = 0; k < qMin( count, max ); k++ )
   {
      const int i = count <= max ? k : qRound( double( k ) * ( count - 1 ) / ( max - 1 ) );
      if ( ix.isEmpty() || ix.last() != i )
      {
         ix << i;
      }
   }
   return ix;
}

//! A value for display, to 6 significant digits.
QJsonValue shown( double v )
{
   return std::isfinite( v ) ? QJsonValue( QString::number( v, 'g', 6 ).toDouble() ) : QJsonValue();
}

bool wholeNumber( const QJsonValue& v, int low, int high, int& out )
{
   if ( !v.isDouble() || v.toDouble() != double( v.toInt() ) || v.toInt() < low || v.toInt() > high )
   {
      return false;
   }
   out = v.toInt();
   return true;
}

bool onlyKeys( const QJsonObject& o, const QSet<QString>& known, QString& error )
{
   for ( const QString& key : o.keys() )
   {
      if ( !known.contains( key ) )
      {
         error = "unknown field " + key;
         return false;
      }
   }
   return true;
}

//! [lowest radius, highest radius, lowest intensity, highest intensity]
bool region( const QJsonValue& v, QRectF& out )
{
   const QJsonArray a = v.toArray();
   if ( !v.isArray() || a.size() != 4 )
   {
      return false;
   }
   for ( const QJsonValue& n : a )
   {
      if ( !n.isDouble() || !std::isfinite( n.toDouble() ) || std::fabs( n.toDouble() ) > 1.0e9 )
      {
         return false;
      }
   }
   out = QRectF( QPointF( a[0].toDouble(), a[2].toDouble() ), QPointF( a[1].toDouble(), a[3].toDouble() ) );
   return a[0].toDouble() < a[1].toDouble() && a[2].toDouble() < a[3].toDouble();
}

const QRegularExpression& triplePattern()
{
   static const QRegularExpression pattern( "^([1-9][0-9]?)\\.([A-H])\\.([0-9]{1,5})$" );
   return pattern;
}

void addText( QCryptographicHash& hash, const QString& text )
{
   const QByteArray bytes = text.toUtf8();
   hash.addData( QByteArray::number( bytes.size() ) + ":" + bytes );
}

QString exact( double v )
{
   return QString::number( v, 'g', 17 );
}

QString exact( const QRectF& r )
{
   return exact( r.left() ) + "," + exact( r.right() ) + "," + exact( r.top() ) + "," + exact( r.bottom() );
}
} // namespace

QStringList US_RotorCalibrationRequest::commands()
{
   return { "scans", "calculate" };
}

bool US_RotorCalibrationRequest::fromJson( const QString&              command,
                                           const QByteArray&           json,
                                           US_RotorCalibrationRequest& request,
                                           QString&                    error )
{
   request = US_RotorCalibrationRequest();
   if ( !commands().contains( command ) )
   {
      error = "unknown command " + command;
      return false;
   }
   request.command         = command;
   const QJsonDocument doc = QJsonDocument::fromJson( json );
   if ( !doc.isObject() )
   {
      error = "the request is not a JSON object";
      return false;
   }
   const QJsonObject o     = doc.object();
   const bool        scans = command == "scans";
   if ( !onlyKeys( o,
                   scans ? QSet<QString>{ "experiment_id", "scans_per_speed", "max_points" }
                         : QSet<QString>{ "experiment_id", "rotor", "regions", "mask" },
                   error ) )
   {
      return false;
   }
   if ( !wholeNumber( o.value( "experiment_id" ), 1, 2147483647, request.experimentID ) )
   {
      error = "experiment_id must be a positive integer";
      return false;
   }
   if ( scans )
   {
      if ( o.contains( "scans_per_speed" ) && !wholeNumber( o.value( "scans_per_speed" ), 1, 20, request.scansPerSpeed ) )
      {
         error = "scans_per_speed must be a whole number from 1 to 20";
         return false;
      }
      if ( o.contains( "max_points" ) && !wholeNumber( o.value( "max_points" ), 2, 5000, request.maxPoints ) )
      {
         error = "max_points must be a whole number from 2 to 5000";
         return false;
      }
      return true;
   }

   request.rotor = o.value( "rotor" ).toString();
   if ( request.rotor.trimmed().isEmpty() || request.rotor.size() > 200 || request.rotor.contains( '\n' ) ||
        request.rotor.contains( '\r' ) )
   {
      error = "rotor must be the rotor's name on one line";
      return false;
   }
   if ( o.contains( "regions" ) == o.contains( "mask" ) )
   {
      error = "give either regions or mask";
      return false;
   }
   const char* const rule = " must be [lowest radius, highest radius, lowest intensity, highest intensity]";
   if ( o.contains( "mask" ) )
   {
      request.isMask      = true;
      const QJsonObject m = o.value( "mask" ).toObject();
      if ( !onlyKeys( m, { "region", "dividers", "min_rpm" }, error ) )
      {
         return false;
      }
      if ( !region( m.value( "region" ), request.mask ) )
      {
         error = QString( "the mask's region" ) + rule;
         return false;
      }
      if ( !wholeNumber( m.value( "min_rpm" ), 0, 1000000, request.minRpm ) )
      {
         error = "min_rpm must be a whole number";
         return false;
      }
      const QJsonArray dividers = m.value( "dividers" ).toArray();
      if ( dividers.isEmpty() || dividers.size() >= C::kMaxEdges )
      {
         error = QString( "dividers must hold 1 to %1 radii" ).arg( C::kMaxEdges - 1 );
         return false;
      }
      for ( const QJsonValue& d : dividers )
      {
         if ( !d.isDouble() )
         {
            error = "dividers must be radii";
            return false;
         }
         request.dividers << d.toDouble();
      }
      return true;
   }

   const QJsonObject regions = o.value( "regions" ).toObject();
   if ( regions.isEmpty() || regions.size() > US_RotorCalibrationRun::kMaxTriples )
   {
      error = QString( "regions must name 1 to %1 triples" ).arg( US_RotorCalibrationRun::kMaxTriples );
      return false;
   }
   for ( const QString& name : regions.keys() )
   {
      const QJsonObject edges = regions.value( name ).toObject();
      if ( !triplePattern().match( name ).hasMatch() || edges.isEmpty() || !onlyKeys( edges, { "top", "bottom" }, error ) )
      {
         error = "regions must be {\"1.A.260\": {\"top\", \"bottom\"}}";
         return false;
      }
      C::Limit limit;
      for ( int e = 0; e < 2; e++ )
      {
         const char* const key = e == 0 ? "top" : "bottom";
         if ( !edges.contains( key ) )
         {
            continue;
         }
         if ( !region( edges.value( key ), limit.rect[e] ) )
         {
            error = QString( "the %1 region of %2" ).arg( key, name ) + rule;
            return false;
         }
         limit.used[e] = true;
      }
      request.regions.insert( name, limit );
   }
   return true;
}

bool US_RotorCalibrationRun::read( IUS_DB2& db, int experimentID, const QString& workDir, Data& data, R& result )
{
   data = Data();
   db.query( QStringList{ "get_rawDataIDs", QString::number( experimentID ) } );
   if ( db.lastErrno() == IUS_DB2::NOTPERMITTED )
   {
      result = refused( "not_permitted", "The signed-in person may not read this experiment's data" );
      return false;
   }
   if ( db.lastErrno() == IUS_DB2::NOROWS || db.lastErrno() == IUS_DB2::NO_EXPERIMENT )
   {
      result = refused( "no_data", "The experiment has no data in the database" );
      return false;
   }
   if ( db.lastErrno() != IUS_DB2::OK )
   {
      result = failed( "The experiment's data could not be listed: " + db.lastError() );
      return false;
   }
   struct File
   {
         int     id   = 0;
         int     cell = 0;
         QString channel;
         int     wavelength = 0;
         QString name;
   };
   QList<File>   files;
   QSet<QString> seen;
   while ( db.next() )
   {
      const QString                 filename = db.value( 2 ).toString();
      const QString                 name     = filename.section( '.', -4, -2 );
      const QRegularExpressionMatch m        = triplePattern().match( name );
      const QString                 type     = filename.section( '.', -5, -5 );
      if ( !m.hasMatch() || !filename.endsWith( ".auc" ) || seen.contains( name ) )
      {
         result = refused( "data", "The experiment's data files do not name one cell, channel and wavelength each" );
         return false;
      }
      if ( type != "RI" && type != "FI" )
      {
         result = refused(
            "data_type", "Only absorbance or fluorescence intensity data gives a rotor calibration; this experiment has " + type );
         return false;
      }
      seen << name;
      data.runID = filename.section( '.', 0, -6 );
      files << File{ db.value( 0 ).toInt(), m.captured( 1 ).toInt(), m.captured( 2 ), m.captured( 3 ).toInt(), name };
   }
   if ( files.isEmpty() )
   {
      result = refused( "no_data", "The experiment has no data in the database" );
      return false;
   }
   if ( files.size() > kMaxTriples )
   {
      result =
         refused( "too_large",
                  QString( "The experiment has %1 triples; at most %2 can be calibrated" ).arg( files.size() ).arg( kMaxTriples ) );
      return false;
   }
   std::sort( files.begin(),
              files.end(),
              []( const File& a, const File& b )
              { return std::tie( a.cell, a.channel, a.wavelength ) < std::tie( b.cell, b.channel, b.wavelength ); } );

   QCryptographicHash all( QCryptographicHash::Sha256 );
   qint64             bytes = 0;
   for ( int i = 0; i < files.size(); i++ )
   {
      const QString path = QDir( workDir ).filePath( QString( "%1.auc" ).arg( i ) );
      if ( db.readBlobFromDB( path, "download_aucData", files[i].id ) != IUS_DB2::OK )
      {
         QFile::remove( path );
         result = failed( QString( "The data of %1 could not be downloaded: " ).arg( files[i].name ) + db.lastError() );
         return false;
      }
      bytes += QFileInfo( path ).size();
      QFile              file( path );
      QCryptographicHash one( QCryptographicHash::Sha256 );
      const bool         hashed = bytes <= kMaxDataBytes && file.open( QIODevice::ReadOnly ) && one.addData( &file );
      file.close();
      US_DataIO::RawData raw;
      const int          status = hashed ? US_DataIO::readRawData( path, raw ) : US_DataIO::OK;
      QFile::remove( path );
      if ( bytes > kMaxDataBytes )
      {
         result = refused( "too_large", QString( "The experiment has more than %1 MB of data" ).arg( kMaxDataBytes / 1048576 ) );
         return false;
      }
      if ( !hashed || status != US_DataIO::OK )
      {
         result = failed( QString( "The data of %1 cannot be read: " ).arg( files[i].name ) + US_DataIO::errorString( status ) );
         return false;
      }
      if ( raw.cell != files[i].cell || QString( QChar( raw.channel ) ) != files[i].channel )
      {
         result = refused( "data", "The data of " + files[i].name + " is of another cell or channel" );
         return false;
      }
      addText( all, files[i].name );
      all.addData( one.result() );
      data.names << files[i].name;
      data.triples << raw;
   }
   data.sha256 = all.result().toHex();
   return true;
}

R US_RotorCalibrationRun::scans( const Data& data, const US_RotorCalibrationRequest& request )
{
   QJsonArray   triples;
   QVector<int> allSpeeds;
   for ( int t = 0; t < data.triples.size(); t++ )
   {
      const US_DataIO::RawData& d = data.triples[t];
      QMap<int, QVector<int>>   bySpeed;
      for ( int s = 0; s < d.scanData.size(); s++ )
      {
         bySpeed[static_cast<int>( d.scanData[s].rpm )] << s;
      }
      const QVector<int> points = spaced( d.xvalues.size(), request.maxPoints );
      QJsonArray         radius;
      for ( int p : points )
      {
         radius.append( shown( d.xvalues[p] ) );
      }
      QJsonArray view;
      for ( auto it = bySpeed.constBegin(); it != bySpeed.constEnd(); ++it )
      {
         if ( !allSpeeds.contains( it.key() ) )
         {
            allSpeeds << it.key();
         }
         for ( int k : spaced( it.value().size(), request.scansPerSpeed ) )
         {
            const int  s = it.value()[k];
            QJsonArray values;
            for ( int p : points )
            {
               values.append( p < d.scanData[s].rvalues.size() ? shown( d.scanData[s].rvalues[p] ) : QJsonValue() );
            }
            view.append( QJsonObject{ { "index", s }, { "rpm", it.key() }, { "values", values } } );
         }
      }
      triples.append( QJsonObject{ { "triple", data.names[t] },
                                   { "cell", d.cell },
                                   { "channel", QString( QChar( d.channel ) ) },
                                   { "wavelength", data.names[t].section( '.', 2 ).toInt() },
                                   { "scans", static_cast<int>( d.scanData.size() ) },
                                   { "points", static_cast<int>( d.xvalues.size() ) },
                                   { "scan_view", QJsonObject{ { "radius", radius }, { "scans", view } } } } );
   }
   std::sort( allSpeeds.begin(), allSpeeds.end() );
   QJsonArray speeds;
   for ( int s : allSpeeds )
   {
      speeds.append( s );
   }
   return R::make(
      O::Completed,
      "",
      "",
      { { "run_id", data.runID }, { "speeds", speeds }, { "triples", triples }, { "data_sha256", QString( data.sha256 ) } } );
}

R US_RotorCalibrationRun::calculate( const Data& data, const US_RotorCalibrationRequest& request, const QDateTime& performed )
{
   C::Source          source{ request.rotor, data.runID, QString(), performed };
   C::Result          calibration;
   QString            problem;
   QCryptographicHash hash( QCryptographicHash::Sha256 );
   addText( hash, "rotor-calibration" );
   addText( hash, data.sha256 );
   addText( hash, request.rotor );
   if ( request.isMask )
   {
      QStringList wavelengths;
      for ( const QString& name : data.names )
      {
         wavelengths << name.section( '.', 2 );
      }
      source.wavelength          = wavelengths.join( ", " );
      QVector<double> boundaries = request.dividers;
      boundaries << request.mask.right();
      problem = C::maskProblem( data.triples, request.mask, boundaries, request.minRpm );
      if ( problem.isEmpty() )
      {
         calibration = C::fromMask( data.triples, request.mask, boundaries, request.minRpm, source );
      }
      addText( hash, "mask " + exact( request.mask ) + " " + QString::number( request.minRpm ) );
      for ( double d : request.dividers )
      {
         addText( hash, exact( d ) );
      }
   }
   else
   {
      QVector<C::Limit> limits( data.triples.size() );
      int               maxCell    = 0;
      int               maxChannel = 0;
      for ( int t = 0; t < data.triples.size(); t++ )
      {
         limits[t]  = request.regions.value( data.names[t] );
         maxCell    = qMax( maxCell, data.triples[t].cell );
         maxChannel = qMax( maxChannel, C::channelNumber( data.triples[t].channel ) );
      }
      for ( auto it = request.regions.constBegin(); it != request.regions.constEnd(); ++it )
      {
         if ( !data.names.contains( it.key() ) )
         {
            problem = "The run has no triple " + it.key() + ".";
         }
         addText( hash, it.key() );
         for ( int e = 0; e < 2; e++ )
         {
            addText( hash, it->used[e] ? exact( it->rect[e] ) : QString( "-" ) );
         }
      }
      if ( problem.isEmpty() )
      {
         problem = C::regionsProblem( data.triples, limits );
      }
      if ( problem.isEmpty() )
      {
         calibration = C::fromRegions( data.triples, limits, maxCell, maxChannel, source );
      }
   }
   if ( !problem.isEmpty() )
   {
      return R::make( O::Invalid, "regions", problem );
   }
   bool finite = calibration.fitted[0] && calibration.fitted[1];
   for ( double c : calibration.coef )
   {
      finite = finite && std::isfinite( c );
      addText( hash, exact( c ) );
   }
   if ( !finite )
   {
      return R::make( O::Invalid, "fit", "The data is inadequate for a fit of the stretch to the speed." );
   }

   QJsonArray stretches;
   for ( const C::Stretch& s : calibration.stretches )
   {
      stretches.append( QJsonObject{
         { "rpm", s.rpm }, { "stretch", s.value }, { "std_dev", s.stdDev }, { "fitted", calibration.stretch( s.rpm ) } } );
   }
   QJsonArray channels;
   for ( const C::Channel& c : calibration.channels )
   {
      const bool both = c.hasTop && c.hasBottom;
      channels.append( QJsonObject{ { "cell", c.cell },
                                    { "channel", QString( QChar( 'A' + c.channel - 1 ) ) },
                                    { "top", c.hasTop ? QJsonValue( c.top ) : QJsonValue() },
                                    { "bottom", c.hasBottom ? QJsonValue( c.bottom ) : QJsonValue() },
                                    { "length", both ? QJsonValue( c.bottom - c.top ) : QJsonValue() },
                                    { "center", both ? QJsonValue( c.top + ( c.bottom - c.top ) / 2.0 ) : QJsonValue() } } );
   }
   QJsonArray edges;
   for ( const C::Edge& e : calibration.edges )
   {
      edges.append( QJsonObject{ { "position", e.position }, { "std_dev", e.stdDev }, { "predicted", e.predicted } } );
   }
   return R::make( O::Completed,
                   "",
                   "",
                   { { "run_id", data.runID },
                     { "coefficients", QJsonArray{ calibration.coef[0], calibration.coef[1], calibration.coef[2] } },
                     { "stretches", stretches },
                     { "channels", channels },
                     { "edges", edges },
                     { "largest_misfit", calibration.largestMisfit() },
                     { "report", calibration.report },
                     { "version", QString( hash.result().toHex() ) } } );
}

R US_RotorCalibrationRun::run( IUS_DB2& db, const US_RotorCalibrationRequest& request, const QString& workDir )
{
   Data data;
   R    result;
   if ( !read( db, request.experimentID, workDir, data, result ) )
   {
      return result;
   }
   return request.command == "scans" ? scans( data, request ) : calculate( data, request, QDateTime::currentDateTime() );
}
