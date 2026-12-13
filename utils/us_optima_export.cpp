//! \file us_optima_export.cpp
#include "us_optima_export.h"
#include "us_xpn_data.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>

QString US_OptimaExport::runIdFor( const QString& experimentName, const QString& runId )
{
   QString new_runID = experimentName + "-run" + runId;

   if ( new_runID.length() > 60 )
   {
      int kchar = 60 - 4 - runId.length();
      new_runID = experimentName.left( kchar ) + "-run" + runId;
   }

   static const QRegularExpression rx( "[^A-Za-z0-9_-]" );
   int                             pos = 0;
   while ( ( pos = new_runID.indexOf( rx ) ) != -1 )
      new_runID.replace( pos, 1, "_" );

   return new_runID;
}

int US_OptimaExport::scanMask( bool absorbance, bool fluorescence, bool interference, bool wavelength )
{
   return ( absorbance ? 1 : 0 ) + ( fluorescence ? 2 : 0 ) + ( interference ? 4 : 0 ) + ( wavelength ? 8 : 0 );
}

QString US_OptimaExport::runType( const QString& optics )
{
   if ( optics == "Interference" )
      return "IP";
   if ( optics == "Fluorescence" )
      return "FI";
   if ( optics == "Wavelength" )
      return "WI";
   return "RI";
}

int US_OptimaExport::scanMaskFor( const QString& runType )
{
   int scanmask = 1;
   scanmask     = ( runType == "FI" ) ? 2 : scanmask;
   scanmask     = ( runType == "IP" ) ? 4 : scanmask;
   scanmask     = ( runType == "WI" ) ? 8 : scanmask;
   return scanmask;
}

void US_OptimaExport::selectOptics( int scanmask, int ascnRows, int iscnRows, QStringList& opsys )
{
   if ( scanmask == 1 || scanmask == 2 || scanmask == 4 || scanmask == 8 )
   {
      if ( opsys.count() == 0 )
      {
         if ( scanmask == 1 )
            opsys << "Absorbance";
         else if ( scanmask == 2 )
            opsys << "Fluorescence";
         else if ( scanmask == 4 )
            opsys << "Interference";
         else
            opsys << "Wavelength";
      }
   }
   else if ( ( scanmask & 1 ) != 0 ) // Combined runs, e.g. RI+IP is 5
   {
      QString runType2( "IP" );
      runType2               = ( ( scanmask & 2 ) != 0 ) ? "FI" : runType2;
      runType2               = ( ( scanmask & 8 ) != 0 ) ? "WI" : runType2;
      const QString drtype1  = "Absorbance";
      QString       drtype2  = "Interference";
      drtype2                = ( runType2 == "FI" ) ? "Fluorescence" : drtype2;
      drtype2                = ( runType2 == "WI" ) ? "Wavelength" : drtype2;

      if ( iscnRows == 0 )
      {
         if ( opsys.count() == 0 )
            opsys << drtype1;
      }
      else if ( ascnRows == 0 )
      {
         if ( opsys.count() == 0 )
            opsys << drtype2;
      }
      else if ( opsys.count() == 1 )
      {
         if ( opsys[0] == drtype1 )
            opsys << drtype2;
         else if ( opsys[0] == drtype2 )
            opsys << drtype1;
      }
      else if ( opsys.count() == 0 )
         opsys << drtype1 << drtype2;
   }
}

void US_OptimaExport::parseChromatic( const QString& chromoab, QVector<double>& lambda, QVector<double>& correction )
{
   lambda.clear();
   correction.clear();

   const QString chromoArrayString = chromoab.trimmed();
   if ( chromoArrayString.isEmpty() )
      return;

   const QStringList strl = chromoArrayString.split( QRegularExpression( "[\r\n\t ]+" ) );
   for ( QString str : strl )
   {
      str.remove( "(" );
      str.remove( ")" );
      lambda.push_back( double( str.split( "," )[0].trimmed().toFloat() ) );
      correction.push_back( double( str.split( "," ).value( 1 ).trimmed().toFloat() ) );
   }
}

QString US_OptimaExport::chromaticFor( const QJsonObject& request, const QJsonObject& instrument )
{
   if ( request.contains( "chromatic_aberration" ) )
      return request.value( "chromatic_aberration" ).toString();
   return instrument.value( "chromatic_aberration" ).toString();
}

void US_OptimaExport::applyCorrection( QVector<US_DataIO::RawData>& allData, const QVector<double>& r_radii,
                                       const QVector<double>& lambda, const QVector<double>& correction )
{
   const double rad_inc = 1e-5; // Radius precision
   const int    ntripl  = allData.count();
   if ( ntripl == 0 || correction.isEmpty() )
      return;
   const int npoint = allData[0].pointCount();

   // For each triple, step to its wavelength, correcting at each nonzero entry on the way
   for ( int jd = 0; jd < ntripl; jd++ )
   {
      int i = 0;
      while ( (int)lambda.at( i ) != (int)allData[jd].scanData[0].wavelength )
      {
         i++; // Wavelength index
         if ( i > 610 || i >= correction.size() )
            break;
         if ( correction.at( i ) != 0.0 )
         {
            for ( int jr = 0; jr < npoint; jr++ )
            {                                                 // Correct each radial point
               double radval = r_radii[jr] - correction.at( i ); // Corrected radius
               radval        = qRound( radval / rad_inc ) * rad_inc; // Rounded
               allData[jd].xvalues[jr] = radval;              // Replace radius
            }
         }
      }
   }
}

US_OptimaExport::Result US_OptimaExport::run( US_XpnData& xpn, const Options& options )
{
   Result result;
   result.correctRadii = options.correctRadii;

   result.connected = xpn.connect_data( options.host, options.port, options.dbname, options.user, options.password );
   if ( !result.connected )
   {
      result.readFailed = true;
      result.errors << QString( "Cannot connect to the Optima database %1:%2/%3" )
                          .arg( options.host ).arg( options.port ).arg( options.dbname );
      return result;
   }

   // The run's descriptor: ^RunId^ExpId^0^start^ExpName^ResName^abs^fl^int^wl^RunStatus
   QStringList runInfo;
   QString     runIdText = QString::number( options.runId );
   if ( xpn.scan_runs_auto( runInfo, runIdText ) < 0 )
   {
      result.readFailed = true;
      result.errors << QString( "The ExperimentRun table could not be read" );
      return result;
   }
   QString drDesc;
   for ( const QString& rDesc : runInfo )
   {
      const QString delim = rDesc.left( 1 );
      if ( rDesc.mid( 1 ).section( delim, 0, 0 ) == runIdText )
      {
         drDesc = rDesc;
         break;
      }
   }
   if ( drDesc.isEmpty() )
   {
      result.noData = true;
      result.errors << QString( "Run %1 has no ExperimentRun row with scans" ).arg( options.runId );
      return result;
   }
   result.found = true;

   const QString delim  = drDesc.left( 1 );
   const QString fRunId = drDesc.section( delim, 1, 1 );
   result.experimentId   = drDesc.section( delim, 2, 2 ).toInt();
   result.experimentName = drDesc.section( delim, 5, 5 );
   result.runStatus      = drDesc.section( delim, 11, 11 ).toInt();
   result.runName        = runIdFor( result.experimentName, fRunId );

   const QString sMasks   = drDesc.section( delim, 7, 10 );
   const int     scanmask = scanMask( sMasks.mid( 0, 1 ) == "1", sMasks.mid( 2, 1 ) == "1", sMasks.mid( 4, 1 ) == "1",
                                      sMasks.mid( 6, 1 ) == "1" );
   const int     iRunId   = fRunId.toInt();

   bool o_connected = true;
   xpn.import_data_auto( iRunId, scanmask, o_connected );
   if ( !o_connected )
   {
      result.readFailed = true;
      result.errors << QString( "The Optima database connection was lost while importing" );
      return result;
   }
   if ( xpn.countOf( "scan_rows" ) < 1 )
   {
      result.noData = true;
      return result;
   }

   QStringList opsys;
   selectOptics( scanmask, xpn.countOf( "ascn_rows" ), xpn.countOf( "iscn_rows" ), opsys );

   QVector<double> lambda;
   QVector<double> correction;
   parseChromatic( options.chromoab, lambda, correction );

   QDir().mkpath( options.outputDir );

   // The first optics is built from the import; another is reimported for its type first
   QVector<US_DataIO::RawData> allData;
   for ( int osx = 0; osx < opsys.count(); ++osx )
   {
      const QString rtype = runType( opsys[osx] );
      if ( osx > 0 )
         xpn.reimport_data( iRunId, scanMaskFor( rtype ) );
      xpn.set_run_values( result.runName, rtype );
      xpn.build_rawData( allData );
      if ( allData.isEmpty() )
      {
         result.errors << QString( "No %1 data were built" ).arg( rtype );
         continue;
      }
      const QVector<double> r_radii = allData[0].xvalues;

      if ( rtype != "IP" ) // No correction for interference data
      {
         if ( !correction.isEmpty() )
            applyCorrection( allData, r_radii, lambda, correction );
         else
            result.correctRadii = "NO";
      }

      xpn.export_auc_auto( allData, result.tmstampOK, options.outputDir );
      result.errors << xpn.export_errors();
      result.optics << rtype;
   }

   const QStringList written = QDir( options.outputDir ).entryList( QStringList( result.runName + ".*" ), QDir::Files, QDir::Name );
   result.files = written;
   return result;
}

bool US_OptimaExport::handoffOptions( const QJsonObject& request, const QJsonObject& instrument, Options& options,
                                      QString& problem )
{
   problem.clear();
   const QJsonObject db = instrument.value( "optima_db" ).toObject();
   options.host         = db.value( "host" ).toString();
   options.port         = db.value( "port" ).toInt( 5432 );
   options.dbname       = db.value( "database" ).toString( "AUC_DATA_DB" );
   options.user         = db.value( "user" ).toString();
   options.password     = request.value( "optima_password" ).toString();
   options.runId        = request.value( "native_run_id" ).toInt();
   options.outputDir    = request.value( "staging_dir" ).toString();
   options.chromoab     = chromaticFor( request, instrument );
   if ( instrument.isEmpty() || options.host.isEmpty() || options.user.isEmpty() )
   {
      problem = QString( "the connector file gives no optima_db host and user for instrument %1" )
                   .arg( request.value( "instrument_id" ).toInt() );
      return false;
   }
   if ( options.password.isEmpty() )
   {
      problem = "the request carries no optima_password";
      return false;
   }
   return true;
}

bool US_OptimaExport::sameInstance( const QJsonObject& config, const QString& requestedId, QString& problem )
{
   problem.clear();
   const QString name = config.value( "instance" ).toString();
   const QString root = config.value( "plugin_state_root" ).toString();
   if ( name.isEmpty() || root.isEmpty() )
   {
      problem = "the connector file names no instance or plugin_state_root";
      return false;
   }
   QFile file( QDir( QDir( root ).filePath( name ) ).filePath( "instance-id" ) );
   if ( !file.open( QIODevice::ReadOnly ) )
   {
      problem = QString( "%1 cannot be read" ).arg( file.fileName() );
      return false;
   }
   const QString id = QString::fromLatin1( file.read( 200 ) ).trimmed();
   if ( id.isEmpty() || id != requestedId.trimmed() )
   {
      problem = QString( "the request is not for the instance in %1" ).arg( file.fileName() );
      return false;
   }
   return true;
}
