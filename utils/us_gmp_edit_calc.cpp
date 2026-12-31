//! \file us_gmp_edit_calc.cpp
#include "us_gmp_edit_calc.h"
#include "us_calc_run_checks.h"
#include "us_constants.h"
#include "us_hardware.h"
#include "us_math2.h"
#include "us_settings.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QXmlStreamWriter>

#include <cmath>

bool US_GmpEditCalc::flag( const QString& value )
{
   return !value.isEmpty() && ( value == "1" || value == "T" );
}

bool US_GmpEditCalc::readProfile( QXmlStreamReader& xmli, Profile& p )
{
   while ( !xmli.atEnd() )
   {
      const QString ename = xmli.name().toString();
      if ( xmli.isStartElement() )
      {
         const QXmlStreamAttributes attr = xmli.attributes();
         if ( ename == "channel_parms" )
         {
            if ( attr.hasAttribute( "load_volume" ) )
            {
               const QString channel   = attr.value( "channel" ).toString();
               const QString desc      = attr.value( "chandesc" ).toString();
               p.channelParms[channel] = QStringList{ attr.value( "load_volume" ).toString(), attr.value( "data_end" ).toString() };
               if ( attr.hasAttribute( "run" ) )
               {
                  p.channelsToAnalyse[desc] = flag( attr.value( "run" ).toString() );
               }
               if ( attr.hasAttribute( "abde_reference" ) )
               {
                  p.channelsAbdeRefs[channel] = attr.value( "abde_reference" ).toString().toInt() != 0;
               }
               if ( attr.hasAttribute( "wvl_edit" ) )
               {
                  p.tripleToEdit[desc] = attr.value( "wvl_edit" ).toString();
               }
               if ( attr.hasAttribute( "wvl_not_run" ) )
               {
                  p.triplesSkipAnalysis[desc] = attr.value( "wvl_not_run" ).toString();
               }
               if ( attr.hasAttribute( "scan_excl_begin" ) )
               {
                  p.channelScans[channel] = QStringList{ attr.value( "scan_excl_begin" ).toString(),
                                                         attr.value( "scan_excl_end" ).toString(),
                                                         attr.value( "scan_excl_nth" ).toString() };
               }
            }
         }
         else if ( ename == "job_2dsa" )
         {
            p.jobs.twoDsa = flag( attr.value( "run" ).toString() );
         }
         else if ( ename == "job_2dsa_fm" )
         {
            p.jobs.twoDsaFm = flag( attr.value( "run" ).toString() );
         }
         else if ( ename == "job_fitmen" || ename == "job_fitmen_auto" )
         {
            p.jobs.fitmen     = flag( attr.value( "run" ).toString() );
            p.jobs.fitmenAuto = attr.value( "interactive" ).toString().toInt() == 0;
         }
         else if ( ename == "job_2dsa_it" )
         {
            p.jobs.twoDsaIt      = flag( attr.value( "run" ).toString() );
            p.jobs.twoDsaItNoise = attr.value( "noise" ).toString();
         }
         else if ( ename == "job_2dsa_mc" )
         {
            p.jobs.twoDsaMc = flag( attr.value( "run" ).toString() );
         }
         else if ( ename == "p_pcsa" )
         {
            p.jobs.pcsa = flag( attr.value( "job_run" ).toString() );
         }
      }
      const bool was_end = xmli.isEndElement();
      xmli.readNext();
      if ( was_end && ename == "p_pcsa" )
      {
         break;
      }
   }
   return !xmli.hasError();
}

QString US_GmpEditCalc::channelKey( const QString& triple, const QString& dataSource )
{
   const QStringList parts = QString( triple ).replace( " / ", "/" ).replace( ".", "/" ).split( "/" );
   QString           key   = parts.value( 0 ).trimmed() + parts.value( 1 ).trimmed();
   if ( dataSource.contains( "DiskAUC:Absorbance" ) && key.contains( "S" ) )
   {
      key.replace( "S", "A" );
   }
   return key;
}

QStringList US_GmpEditCalc::channelEntry( const QMap<QString, QStringList>& map, const QString& channel )
{
   for ( auto it = map.constBegin(); it != map.constEnd(); ++it )
   {
      if ( channel.contains( it.key() ) )
      {
         return it.value();
      }
   }
   return QStringList();
}

QStringList US_GmpEditCalc::scanExclusion( const Profile& profile, const QString& channel )
{
   QStringList scans = channelEntry( profile.channelScans, channel );
   if ( scans.size() < 3 )
   {
      return QStringList{ "0", "0", "1" };
   }
   if ( scans[2] == "0" )
   {
      scans[2] = "1";
   }
   return scans;
}

double US_GmpEditCalc::findMeniscus( US_DataIO::RawData& data, double rangeRight, double invert, bool simulated )
{
   const double start      = simulated ? kMeniscusStartSimulated : kMeniscusStart;
   const int    start_scan = int( 0.8 * data.scanData.size() );
   const int    end_scan   = data.scanData.size();
   if ( end_scan <= start_scan || data.xvalues.isEmpty() )
   {
      return 0.0;
   }
   const int indexLeft  = data.xindex( start );
   const int indexRight = data.xindex( start + ( rangeRight - start ) / 1.5 );
   double    sum        = 0.0;
   for ( int i = start_scan; i < end_scan; i++ )
   {
      const US_DataIO::Scan* s     = &data.scanData[i];
      double                 y_max = -1.0e99;
      double                 x_max = data.xvalues[indexLeft];
      for ( int j = indexLeft; j <= indexRight; j++ )
      {
         const double y = s->rvalues[j] * invert;
         if ( y > y_max )
         {
            y_max = y;
            x_max = data.xvalues[j];
         }
      }
      sum += x_max;
   }
   return sum / ( end_scan - start_scan );
}

US_GmpEditCalc::Geometry US_GmpEditCalc::channelGeometry( const QString& bottoms,
                                                          double         pathlength,
                                                          double         angle,
                                                          double         width,
                                                          const QString& shape,
                                                          const QString& channel )
{
   Geometry          g;
   const QStringList rows = bottoms.split( ':' );
   int               row  = 0;
   QString           error;
   if ( !US_AbstractCenterpiece::parse_channel( channel, row, error ) || row < 0 || row >= rows.size() )
   {
      return g;
   }
   g.bottom     = rows[row].toDouble();
   g.pathlength = pathlength;
   if ( shape == "rectangular" )
   {
      g.width = width;
   }
   else if ( shape != "circular" )
   {
      g.angle = angle;
   }
   return g;
}

double US_GmpEditCalc::volumeFromMeniscus( const Geometry& g, double stretch, double meniscus )
{
   return g.width > 0.0 ? 1000.0 * g.pathlength * g.width * ( g.bottom + stretch - meniscus )
                        : US_Calc::Gmp::loading_volume( g.bottom, stretch, meniscus, g.pathlength, g.angle );
}

double US_GmpEditCalc::meniscusFromVolume( const Geometry& g )
{
   if ( g.width > 0.0 )
   {
      return g.bottom - g.volume / ( 1000.0 * g.pathlength * g.width );
   }
   return sqrt( g.bottom * g.bottom - ( g.volume * 360 / ( 1000 * g.pathlength * g.angle * M_PI ) ) );
}

double US_GmpEditCalc::findMeniscusInterference( US_DataIO::RawData& data, double rangeRight, double invert, double meniscusStart )
{
   const int start_scan = int( 0.8 * data.scanData.size() );
   const int end_scan   = data.scanData.size();
   if ( end_scan <= start_scan || data.xvalues.isEmpty() || !( meniscusStart > 0.0 ) )
   {
      return 0.0;
   }
   const int indexLeft_fit = data.xindex( meniscusStart + ( rangeRight - meniscusStart ) * 0.5 );
   const int indexRight    = data.xindex( rangeRight );
   const int indexLeft     = data.xindex( meniscusStart );
   double    sum           = 0.0;
   int       found         = 0;
   for ( int i = start_scan; i < end_scan; i++ )
   {
      const US_DataIO::Scan* s     = &data.scanData[i];
      // The line through the ends of the outer half, and the largest deviation from it there
      const double           slope = ( s->rvalues[indexRight] * invert - s->rvalues[indexLeft_fit] * invert ) /
                           ( data.xvalues[indexRight] - data.xvalues[indexLeft_fit] );
      const double yint            = s->rvalues[indexRight] * invert - slope * data.xvalues[indexRight];
      double       y_max_deviation = -1.0e99;
      for ( int j = indexLeft_fit; j <= indexRight; j++ )
      {
         y_max_deviation = qMax( y_max_deviation, fabs( s->rvalues[j] * invert - ( slope * data.xvalues[j] + yint ) ) );
      }
      // Inwards from the range end, the first reading well off the line
      for ( int j = indexRight; j >= indexLeft; --j )
      {
         if ( fabs( s->rvalues[j] * invert - ( slope * data.xvalues[j] + yint ) ) > y_max_deviation * 1.5 )
         {
            sum += data.xvalues[j];
            found++;
            break;
         }
      }
   }
   return found > 0 ? sum / found : 0.0;
}

QStringList US_GmpEditCalc::centerpieceNames( const QString& protocolXml, const QStringList& triples )
{
   QMap<QString, QString> cellToCenterpiece;
   QXmlStreamReader       xml( protocolXml );
   while ( !xml.atEnd() )
   {
      xml.readNext();
      if ( xml.isStartElement() && xml.name() == QLatin1String( "cell" ) )
      {
         const QXmlStreamAttributes a = xml.attributes();
         if ( a.hasAttribute( "centerpiece" ) )
         {
            cellToCenterpiece[a.value( "id" ).toString()] = a.value( "centerpiece" ).toString();
         }
      }
   }
   QStringList names;
   for ( const QString& t : triples )
   {
      const QString cell = t.split( "/" ).value( 0 );
      QString       name;
      for ( auto i = cellToCenterpiece.constBegin(); i != cellToCenterpiece.constEnd(); ++i )
      {
         if ( cell.contains( i.key() ) )
         {
            name = i.value();
            break;
         }
      }
      names << name;
   }
   return names;
}

US_GmpEditCalc::Finish US_GmpEditCalc::finish( US_DataIO::RawData& data,
                                               double              rangeLeft,
                                               double              rangeRight,
                                               double              plateau,
                                               bool                mwl )
{
   Finish    f;
   const int pt = data.xindex( rangeLeft );
   f.baseline   = data.xvalues[pt + 5];
   f.plateau    = ( plateau > 0.0 ) ? plateau : ( rangeRight - kPlateauOffset );
   if ( !mwl )
   {
      double sum = 0.0;
      for ( int jj = pt; jj < pt + 11; jj++ )
      {
         sum += data.scanData.last().rvalues[jj];
      }
      f.baselineOd = sum / 11.0;
   }
   else
   {
      f.plateau    = rangeRight - kPlateauOffset;
      f.baselineOd = 0.0;
   }
   return f;
}

QList<int> US_GmpEditCalc::excludedScans( int count, int begin, int end, int nth )
{
   QList<int> excludes;
   if ( nth < 1 )
   {
      nth = 1;
   }
   for ( int ii = 0; ii < count; ii++ )
   {
      // As us_edit: "after count - end", so an end of N drops N - 1 scans.
      if ( ii < begin || ii > count - end || ii % nth != 0 )
      {
         excludes << ii;
      }
   }
   return excludes;
}

QList<US_GmpEditCalc::TripleEdit> US_GmpEditCalc::automaticEdits( QVector<US_DataIO::RawData>& data,
                                                                  const QStringList&           triples,
                                                                  const QList<double>&         dataEnds,
                                                                  const QList<QStringList>&    exclusions,
                                                                  bool                         simulated,
                                                                  double&                      plateau )
{
   QList<TripleEdit> edits;
   for ( int trx = 0; trx < triples.size() && trx < data.size(); trx++ )
   {
      TripleEdit e;
      e.triple        = triples[trx];
      e.rangeRight    = dataEnds.value( trx );
      e.meniscus      = findMeniscus( data[trx], e.rangeRight, 1.0, simulated );
      e.rangeLeft     = e.meniscus + kRangeLeftOffset;
      const Finish f  = finish( data[trx], e.rangeLeft, e.rangeRight, plateau, false );
      plateau         = f.plateau;
      e.plateau       = f.plateau;
      e.baseline      = f.baseline;
      e.baselineOd    = f.baselineOd;
      e.scanExclusion = exclusions.value( trx, QStringList{ "0", "0", "1" } );
      asStored( e );
      edits << e;
   }
   return edits;
}

QList<US_GmpEditCalc::TripleEdit> US_GmpEditCalc::automaticInterferenceEdits( const QVector<US_DataIO::RawData>& data,
                                                                              const QStringList&                 triples,
                                                                              const QList<double>&               dataEnds,
                                                                              const QList<QStringList>&          exclusions,
                                                                              const QList<Geometry>&             geometries,
                                                                              double&                            plateau )
{
   QList<TripleEdit> edits;
   for ( int trx = 0; trx < triples.size() && trx < data.size(); trx++ )
   {
      TripleEdit e;
      e.triple             = triples[trx];
      e.interference       = true;
      e.rangeRight         = dataEnds.value( trx );
      US_DataIO::RawData d = data[trx];
      e.meniscus           = findMeniscusInterference( d, e.rangeRight, 1.0, meniscusFromVolume( geometries.value( trx ) ) );
      e.airGapLeft         = kAirGapLeft;
      e.airGapRight        = kAirGapRight;
      e.rangeLeft          = e.meniscus + kRangeLeftOffset;
      finishInterference( data[trx], e, plateau );
      plateau         = e.plateau;
      e.scanExclusion = exclusions.value( trx, QStringList{ "0", "0", "1" } );
      asStored( e );
      edits << e;
   }
   return edits;
}

void US_GmpEditCalc::finishInterference( const US_DataIO::RawData& data, TripleEdit& e, double plateau )
{
   // Every scan is still included at this point of the desktop's edit.
   US_DataIO::RawData    d = data;
   US_DataIO::EditValues ev;
   ev.airGapLeft  = e.airGapLeft;
   ev.airGapRight = e.airGapRight;
   US_DataIO::adjust_interference( d, ev );
   ev.rangeLeft    = e.rangeLeft;
   ev.rangeRight   = e.rangeRight;
   ev.gapTolerance = kFringeTolerance;
   US_DataIO::calc_integral( d, ev );
   const Finish f = finish( d, e.rangeLeft, e.rangeRight, plateau, false );
   e.plateau      = f.plateau;
   e.baseline     = f.baseline;
   e.baselineOd   = f.baselineOd;
}

void US_GmpEditCalc::asStored( TripleEdit& e )
{
   for ( double* v :
         { &e.meniscus, &e.rangeLeft, &e.rangeRight, &e.plateau, &e.baseline, &e.baselineOd, &e.airGapLeft, &e.airGapRight } )
   {
      *v = QString::number( *v ).toDouble();
   }
}

QString US_GmpEditCalc::applyChange( US_DataIO::RawData& data, const Change& change, TripleEdit& e, QString& field )
{
   const int    points = data.xvalues.size();
   const double first  = points > 0 ? data.xvalues.first() : 0.0;
   const double last   = points > 0 ? data.xvalues.last() : 0.0;
   const auto   inside = [&]( double radius ) { return radius >= first && radius <= last; };
   const auto   cm     = []( double radius ) { return QString::number( radius, 'f', 3 ); };

   if ( change.hasMeniscus )
   {
      e.meniscus  = change.meniscus;
      e.rangeLeft = e.meniscus + kRangeLeftOffset;
   }
   if ( ( change.hasRangeLeft && !inside( change.rangeLeft ) ) || ( change.hasRangeRight && !inside( change.rangeRight ) ) )
   {
      field = change.hasRangeLeft && !inside( change.rangeLeft ) ? "data_left" : "data_right";
      return QString( "The data range must lie within the data: %1 to %2 cm" ).arg( cm( first ), cm( last ) );
   }
   if ( change.hasRangeLeft )
   {
      e.rangeLeft = QString::number( data.xvalues[data.xindex( change.rangeLeft )] ).toDouble();
      if ( e.rangeLeft <= e.meniscus )
      {
         field = "data_left";
         return QString( "The data start must be greater than the meniscus (%1 cm)" ).arg( cm( e.meniscus ) );
      }
   }
   if ( change.hasRangeRight )
   {
      e.rangeRight = QString::number( data.xvalues[data.xindex( change.rangeRight )] ).toDouble();
      e.plateau    = e.rangeRight - kPlateauOffset;
      if ( e.rangeRight - e.meniscus < kRangeMinimum )
      {
         field = "data_right";
         return QString( "The data end must be at least %1 cm past the meniscus (%2 cm)" )
            .arg( kRangeMinimum )
            .arg( cm( e.meniscus ) );
      }
   }
   if ( ( change.hasRangeLeft || change.hasRangeRight ) && data.xindex( e.rangeRight ) - data.xindex( e.rangeLeft ) < kRangePoints )
   {
      field = change.hasRangeRight ? "data_right" : "data_left";
      return QString( "The data range must be at least %1 points long" ).arg( kRangePoints );
   }
   if ( change.hasExcludes )
   {
      for ( int scan : change.excludes )
      {
         if ( scan < 0 || scan >= data.scanData.size() )
         {
            field = "excluded_scans";
            return QString( "There is no scan %1; the triple has scans 1 to %2" ).arg( scan + 1 ).arg( data.scanData.size() );
         }
      }
      if ( QSet<int>( change.excludes.begin(), change.excludes.end() ).size() >= data.scanData.size() )
      {
         field = "excluded_scans";
         return "At least one scan must be kept";
      }
   }
   if ( change.hasMeniscus || change.hasRangeLeft || change.hasRangeRight )
   {
      if ( data.xindex( e.rangeLeft ) + 11 > points )
      {
         field = change.hasRangeLeft ? "data_left" : "meniscus";
         return "The data range starts too close to the end of the data";
      }
      if ( e.interference )
      {
         finishInterference( data, e, e.plateau );
      }
      else
      {
         const Finish f = finish( data, e.rangeLeft, e.rangeRight, e.plateau, false );
         e.baseline     = f.baseline;
         e.baselineOd   = f.baselineOd;
      }
   }
   e.automatic = false;
   asStored( e );
   return QString();
}

QString US_GmpEditCalc::describeChange( const Change& change, const TripleEdit& e )
{
   QStringList parts;
   if ( change.hasRangeLeft || change.hasRangeRight )
   {
      parts << QString( "data range %1 to %2 cm" ).arg( e.rangeLeft ).arg( e.rangeRight );
   }
   if ( change.hasExcludes )
   {
      const int count = QSet<int>( change.excludes.begin(), change.excludes.end() ).size();
      parts << QString( count == 1 ? "%1 scan excluded" : "%1 scans excluded" ).arg( count );
   }
   return parts.join( "; " );
}

QString US_GmpEditCalc::checkEdit( const TripleEdit& e )
{
   if ( e.meniscus == 0.0 )
   {
      return "The meniscus is not defined";
   }
   if ( e.rangeLeft == 0.0 || e.rangeRight == 9.0 )
   {
      return "The data range is not defined";
   }
   if ( e.plateau == 0.0 )
   {
      return "The plateau is not defined";
   }
   if ( e.baseline == 0.0 )
   {
      return "The baseline is not defined";
   }
   if ( e.meniscus >= e.rangeLeft )
   {
      return QString( "The meniscus (%1) extends into the data range (%2 to %3)" )
         .arg( e.meniscus )
         .arg( e.rangeLeft )
         .arg( e.rangeRight );
   }
   if ( e.plateau >= e.rangeRight )
   {
      return QString( "The plateau (%1) is outside of the data range (%2 to %3)" )
         .arg( e.plateau )
         .arg( e.rangeLeft )
         .arg( e.rangeRight );
   }
   return QString();
}

QByteArray US_GmpEditCalc::editXml( const EditFile& f )
{
   QByteArray       out;
   QXmlStreamWriter xml( &out );
   xml.setAutoFormatting( true );
   xml.writeStartDocument();
   xml.writeDTD( "<!DOCTYPE UltraScanEdits>" );
   xml.writeStartElement( "experiment" );
   xml.writeAttribute( "type", f.expType );
   xml.writeStartElement( "identification" );
   xml.writeStartElement( "runid" );
   xml.writeAttribute( "value", f.runID );
   xml.writeEndElement();
   xml.writeStartElement( "editGUID" );
   xml.writeAttribute( "value", f.editGUID );
   xml.writeEndElement();
   xml.writeStartElement( "rawDataGUID" );
   xml.writeAttribute( "value", f.rawGUID );
   xml.writeEndElement();
   xml.writeEndElement(); // identification

   const QStringList parts = f.triple.contains( " / " ) ? f.triple.split( " / " ) : f.triple.split( "." );
   xml.writeStartElement( "run" );
   xml.writeAttribute( "cell", parts.value( 0 ) );
   xml.writeAttribute( "channel", parts.value( 1 ) );
   xml.writeAttribute( "wavelength", parts.value( 2 ) );
   xml.writeStartElement( "excludes" );
   for ( const int scan : f.excludes )
   {
      xml.writeStartElement( "exclude" );
      xml.writeAttribute( "scan", QString::number( scan ) );
      xml.writeEndElement();
   }
   xml.writeEndElement(); // excludes

   const auto value = []( double v ) { return QString::number( v, 'f', 8 ); };
   xml.writeStartElement( "parameters" );
   xml.writeStartElement( "meniscus" );
   xml.writeAttribute( "radius", value( f.meniscus ) );
   xml.writeEndElement();
   xml.writeStartElement( "bottom" );
   xml.writeAttribute( "radius", value( f.bottom ) );
   xml.writeEndElement();
   if ( f.interference )
   {
      xml.writeStartElement( "air_gap" );
      xml.writeAttribute( "left", value( f.airGapLeft ) );
      xml.writeAttribute( "right", value( f.airGapRight ) );
      xml.writeAttribute( "tolerance", value( f.gapTolerance ) );
      xml.writeEndElement();
   }
   xml.writeStartElement( "data_range" );
   xml.writeAttribute( "left", value( f.rangeLeft ) );
   xml.writeAttribute( "right", value( f.rangeRight ) );
   xml.writeEndElement();
   xml.writeStartElement( "plateau" );
   xml.writeAttribute( "radius", value( f.plateau ) );
   xml.writeEndElement();
   xml.writeStartElement( "baseline" );
   xml.writeAttribute( "radius", value( f.baseline ) );
   xml.writeEndElement();
   xml.writeStartElement( "od_limit" );
   xml.writeAttribute( "value", value( f.odLimit ) );
   xml.writeEndElement();
   xml.writeEndElement(); // parameters

   if ( f.operations || f.removeSpikes || f.invert || f.floating )
   {
      xml.writeStartElement( "operations" );
      if ( f.removeSpikes )
      {
         xml.writeStartElement( "remove_spikes" );
         xml.writeEndElement();
      }
      if ( f.invert )
      {
         xml.writeStartElement( "invert" );
         xml.writeEndElement();
      }
      if ( f.floating )
      {
         xml.writeStartElement( "floating_data" );
         xml.writeEndElement();
      }
      xml.writeEndElement(); // operations
   }
   xml.writeEndElement(); // run
   xml.writeEndElement(); // experiment
   xml.writeEndDocument();
   return out;
}

QString US_GmpEditCalc::editFileName( const QString& aucFileName, const QString& editLabel )
{
   const QString rpart = aucFileName.section( ".", 0, -6 );
   const QString tpart = aucFileName.section( ".", -5, -2 );
   return rpart + "." + editLabel + "." + tpart + ".xml";
}

QString US_GmpEditCalc::editLabel( const QString& utcStamp, int tripleIndex )
{
   return utcStamp + QString::number( tripleIndex );
}

QString US_GmpEditCalc::analysisJson( const Jobs& jobs, bool fmStage )
{
   QString json = "{\"to_process\":[";
   if ( jobs.twoDsa )
   {
      json += "\"2DSA\",";
   }
   if ( jobs.twoDsaFm && fmStage )
   {
      json += "\"2DSA_FM\",";
   }
   if ( jobs.fitmen )
   {
      json += jobs.fitmenAuto ? "\"FITMEN_AUTO\"," : "\"FITMEN\",";
   }
   if ( jobs.twoDsaIt )
   {
      json += "\"2DSA_IT\",";
   }
   if ( jobs.twoDsaMc )
   {
      json += "\"2DSA_MC\",";
   }
   if ( jobs.pcsa )
   {
      json += "\"PCSA\",";
   }
   json.chop( 1 );
   json += "]}";
   return json;
}

QList<US_GmpEditCalc::Request> US_GmpEditCalc::analysisRequests( const QStringList& tripleNames,
                                                                 const QString&     dataType,
                                                                 const Profile&     profile,
                                                                 const QString&     dataSource )
{
   QStringList triples;
   QStringList channels;
   for ( const QString& name : tripleNames )
   {
      const QStringList parts = name.split( "." );
      QString           t     = name;
      if ( dataType == "IP" )
      {
         t = parts.value( 0 ) + "." + parts.value( 1 ) + ".Interference";
      }
      triples << t;
      channels << parts.value( 0 ) + "." + parts.value( 1 );
   }
   channels.removeDuplicates();
   triples.removeDuplicates();

   const auto channelOf = [&]( const QString& triple ) { return channelKey( triple, dataSource ); };
   const auto toAnalyse = [&]( const QString& triple, const QString& opsys )
   {
      if ( profile.channelsToAnalyse.isEmpty() )
      {
         return true;
      }
      const QString channel = channelOf( triple );
      for ( auto it = profile.channelsToAnalyse.constBegin(); it != profile.channelsToAnalyse.constEnd(); ++it )
      {
         if ( it.key().contains( channel ) && it.key().contains( opsys ) && it.value() )
         {
            return true;
         }
      }
      return false;
   };
   const auto tripleToAnalyse = [&]( const QString& triple, const QString& opsys )
   {
      const QString channel = channelOf( triple );
      const QString wvl     = triple.split( "." ).value( 2 );
      for ( auto it = profile.triplesSkipAnalysis.constBegin(); it != profile.triplesSkipAnalysis.constEnd(); ++it )
      {
         if ( it.key().contains( channel ) && it.key().contains( opsys ) && it.value().contains( wvl ) )
         {
            return false;
         }
      }
      return true;
   };
   const auto editInfoForChannel = [&]( const QString& triple, const QString& opsys )
   {
      const QString channel = channelOf( triple );
      for ( auto it = profile.tripleToEdit.constBegin(); it != profile.tripleToEdit.constEnd(); ++it )
      {
         if ( it.key().contains( channel ) && it.key().contains( opsys ) && !it.value().isEmpty() )
         {
            return true;
         }
      }
      return false;
   };
   const auto toEditTriple = [&]( const QString& triple, const QString& opsys )
   {
      if ( profile.tripleToEdit.isEmpty() )
      {
         return true;
      }
      const QString channel = channelOf( triple );
      const QString wvl     = triple.split( "." ).value( 2 );
      for ( auto it = profile.tripleToEdit.constBegin(); it != profile.tripleToEdit.constEnd(); ++it )
      {
         if ( it.key().contains( channel ) && it.key().contains( opsys ) && it.value() == wvl )
         {
            return true;
         }
      }
      return false;
   };
   QList<Request>      requests;
   QMap<QString, bool> refSet;
   for ( const QString& channel : channels )
   {
      for ( const QString& triple : triples )
      {
         if ( !triple.contains( channel ) )
         {
            continue;
         }
         Request r;
         r.triple = triple;
         if ( triple.contains( "Interference" ) )
         {
            if ( !toAnalyse( triple, "Interf" ) || !tripleToAnalyse( triple, "Interf" ) )
            {
               continue;
            }
            r.json   = analysisJson( profile.jobs, true );
            r.stages = true;
         }
         else
         {
            if ( !toAnalyse( triple, "UV/vis" ) || !tripleToAnalyse( triple, "UV/vis" ) )
            {
               continue;
            }
            if ( !refSet.value( channel ) )
            {
               if ( editInfoForChannel( triple, "UV/vis" ) && !toEditTriple( triple, "UV/vis" ) )
               {
                  r.json = analysisJson( profile.jobs, false );
               }
               else
               {
                  r.json          = analysisJson( profile.jobs, true );
                  r.stages        = true;
                  refSet[channel] = true;
               }
            }
            else
            {
               r.json = analysisJson( profile.jobs, false );
            }
         }
         requests << r;
      }
   }
   return requests;
}

QString US_GmpEditCalc::editStatusJson( const Person&                 person,
                                        const QString&                comment,
                                        const QMap<QString, bool>&    automatic,
                                        const QMap<QString, QString>& manualComments )
{
   // The text inside a JSON string
   const auto text = []( const QString& s )
   {
      const QString quoted = QString::fromUtf8( QJsonDocument( QJsonArray{ s } ).toJson( QJsonDocument::Compact ) );
      return quoted.mid( 2, quoted.size() - 4 );
   };
   QString json = "{ \"Person\": ";
   json += "[{";
   json += "\"ID\":\"" + QString::number( person.id ) + "\",";
   json += "\"fname\":\"" + text( person.fname ) + "\",";
   json += "\"lname\":\"" + text( person.lname ) + "\",";
   json += "\"email\":\"" + text( person.email ) + "\",";
   json += "\"level\":\"" + QString::number( person.level ) + "\"";
   json += "}],";
   json += "\"Comment when SAVED\": \"" + text( comment ) + "\",";
   json += "\"Meniscus\": ";
   json += "[{";
   for ( auto it = automatic.constBegin(); it != automatic.constEnd(); ++it )
   {
      json += "\"" + it.key() + "\":\"" + ( it.value() ? QString( "automated" ) : QString( "manual" ) );
      if ( !it.value() )
      {
         json += ", Comment: " + text( manualComments.value( it.key() ) ) + "\",";
      }
      else
      {
         json += "\",";
      }
   }
   json.chop( 1 );
   json += "}]";
   json += "}";
   return json;
}

namespace
{
QString indent( int spaces )
{
   return QString( spaces, ' ' );
}

QString tableRow( const QStringList& cells )
{
   return indent( 6 ) + "<tr><td>" + cells.join( "</td><td>" ) + "</td></tr>\n";
}

QString plural( int n, const QString& one, const QString& many )
{
   return QString::number( n ) + ( n == 1 ? one : many );
}
} // namespace

QString US_GmpEditCalc::datasetInfoFileName( const QString& editFileName )
{
   return "dsinfo." + editFileName.section( ".", -4, -2 ).replace( ".", "" ) + ".dataset_info.html";
}

QString US_GmpEditCalc::datasetInfoHtml( const DatasetReport&               r,
                                         const US_DataIO::RawData&          dd,
                                         const QVector<US_DataIO::RawData>& run )
{
   const QStringList parts      = r.triple.split( " / " );
   // The values as us_edit keeps them for the triple
   const QString     meniscus   = QString::number( r.edit.meniscus );
   const QString     rangeLeft  = QString::number( r.edit.rangeLeft );
   const QString     rangeRight = QString::number( r.edit.rangeRight );
   const QString     plateau    = QString::number( r.edit.plateau );
   const QString     baselineOd = QString::number( r.edit.baselineOd );

   QString           ss = "<?xml version=\"1.0\"?>\n";
   ss += "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Strict//EN\"\n";
   ss += "                      \"http://www.w3.org/TR/xhtml1/DTD/xhtml1-strict.dtd\">\n";
   ss += "<html xmlns=\"http://www.w3.org/1999/xhtml\" xml:lang=\"en\" lang=\"en\">\n";
   ss += "  <head>\n";
   ss += "    <title> US_Edit </title>\n";
   ss += "    <meta http-equiv=\"Content-Type\" content=\"text/html; charset=iso-8859-1\"/>\n";
   ss += "    <style type=\"text/css\" >\n";
   ss += "      td { padding-right: 1em; }\n";
   ss += "      body { background-color: white; }\n";
   ss += "    </style>\n";
   ss += "  </head>\n  <body>\n";
   ss += "    <h1>General Data Set Information</h1>\n";
   ss += indent( 4 ) + "<h2>Data Report for Run \"" + r.runID;
   ss += "\",<br/>\n" + indent( 4 ) + "&nbsp; Cell " + parts.value( 0 );
   ss += ", Channel " + parts.value( 1 );
   ss += ", Wavelength " + parts.value( 2 );
   ss += ",<br/>\n" + indent( 4 ) + "&nbsp; Edited Dataset " + r.editLabel + "</h2>\n";

   // Run details
   const int scans   = dd.scanData.size();
   double    sumTemp = 0.0;
   double    sumRpm  = 0.0;
   double    maxTemp = -1.0e99;
   double    minTemp = 1.0e99;
   for ( const US_DataIO::Scan& scan : dd.scanData )
   {
      sumTemp += scan.temperature;
      maxTemp = qMax( maxTemp, scan.temperature );
      minTemp = qMin( minTemp, scan.temperature );
      sumRpm += scan.rpm;
   }
   ss += "\n" + indent( 4 ) + "<h3>Detailed Run Information:</h3>\n" + indent( 4 ) + "<table>\n";
   ss += tableRow( { "Cell Description:", r.description } );
   ss += tableRow( { "Data Directory:", r.dataDirectory } );
   ss += tableRow( { "Average Rotor Speed:", QString::number( sumRpm / scans, 'f', 1 ) + " rpm" } );
   ss += tableRow( { "Average Temperature:", QString::number( sumTemp / scans, 'f', 1 ) + " " + MLDEGC } );
   ss += tableRow( { "Temperature Variation:",
                     maxTemp - minTemp <= US_Settings::tempTolerance() ? "Within tolerance" : "(!) OUTSIDE TOLERANCE (!)" } );
   const double correction = US_Math2::time_correction( run );
   ss += tableRow(
      { "Time Correction:",
        plural( (int) correction / 60, " minute ", " minutes " ) + plural( (int) correction % 60, " second", " seconds" ) } );
   const double duration = run.last().scanData.last().seconds;
   const int    hours    = (int) duration / 3600;
   ss += tableRow( { "Run Duration:",
                     plural( hours, " hour ", " hours " ) + plural( (int) duration / 60 - hours * 60, " minute ", " minutes " ) +
                        plural( (int) duration % 60, " second", " seconds" ) } );
   const QString type     = QString::fromLatin1( dd.type, 2 );
   QString       dataType = "Absorbance:";
   if ( type == "RI" || type == "WI" )
   {
      dataType = "Intensity:";
   }
   else if ( type == "IP" )
   {
      dataType = "Interference:";
   }
   else if ( type == "FI" )
   {
      dataType = "Fluorescence:";
   }
   ss += tableRow( { "Wavelength:", QString::number( qRound( dd.scanData.last().wavelength ) ) + " nm" } );
   ss += tableRow( { "Baseline " + dataType, baselineOd + " OD" } );
   ss += tableRow( { "Meniscus Position:", meniscus + " cm" } );
   ss += tableRow( { "Edited Data starts at:", rangeLeft + " cm" } );
   ss += tableRow( { "Edited Data stops at:", rangeRight + " cm " } );
   ss += tableRow( { "Plateau Position:", plateau + " cm" } );
   ss += indent( 4 ) + "</table>\n";

   // Scans at the plateau
   ss += "\n" + indent( 4 ) + "<h3>Scan Information:</h3>\n" + indent( 4 ) + "<table>\n";
   ss += tableRow( { "Scan", "Corrected Time", "Plateau Concentration", "Seconds", "Omega^2T", "Raw Speed" } );
   const int platx = US_DataIO::index( dd.xvalues, plateau.toDouble() );
   for ( int ii = 0; ii < scans; ii++ )
   {
      const US_DataIO::Scan& scan  = dd.scanData[ii];
      const int              ctime = (int) ( scan.seconds - correction );
      ss += tableRow( { QString::asprintf( "%4d", ii + 1 ),
                        QString::asprintf( "%4d min %2d sec", ctime / 60, ctime % 60 ),
                        QString::asprintf( "%.6f OD", scan.rvalues[platx] ),
                        QString::asprintf( "%5d", (int) scan.seconds ),
                        QString::asprintf( "%.5e", scan.omega2t ),
                        QString::asprintf( "%.1f", scan.rpm ) } );
   }
   ss += indent( 4 ) + "</table>\n";
   ss += indent( 2 ) + "</body>\n</html>\n";
   return ss;
}
