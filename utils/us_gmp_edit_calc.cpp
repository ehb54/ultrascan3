//! \file us_gmp_edit_calc.cpp
#include "us_gmp_edit_calc.h"

#include <QXmlStreamWriter>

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
               const QString channel = attr.value( "channel" ).toString();
               const QString desc    = attr.value( "chandesc" ).toString();
               p.channelParms[ channel ] = QStringList{ attr.value( "load_volume" ).toString(), attr.value( "data_end" ).toString() };
               if ( attr.hasAttribute( "run" ) )
                  p.channelsToAnalyse[ desc ] = flag( attr.value( "run" ).toString() );
               if ( attr.hasAttribute( "abde_reference" ) )
                  p.channelsAbdeRefs[ channel ] = attr.value( "abde_reference" ).toString().toInt() != 0;
               if ( attr.hasAttribute( "wvl_edit" ) )
                  p.tripleToEdit[ desc ] = attr.value( "wvl_edit" ).toString();
               if ( attr.hasAttribute( "wvl_not_run" ) )
                  p.triplesSkipAnalysis[ desc ] = attr.value( "wvl_not_run" ).toString();
               if ( attr.hasAttribute( "scan_excl_begin" ) )
                  p.channelScans[ channel ] = QStringList{ attr.value( "scan_excl_begin" ).toString(),
                                                           attr.value( "scan_excl_end" ).toString(),
                                                           attr.value( "scan_excl_nth" ).toString() };
            }
         }
         else if ( ename == "job_2dsa" )
            p.jobs.twoDsa = flag( attr.value( "run" ).toString() );
         else if ( ename == "job_2dsa_fm" )
            p.jobs.twoDsaFm = flag( attr.value( "run" ).toString() );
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
            p.jobs.twoDsaMc = flag( attr.value( "run" ).toString() );
         else if ( ename == "p_pcsa" )
            p.jobs.pcsa = flag( attr.value( "job_run" ).toString() );
      }
      const bool was_end = xmli.isEndElement();
      xmli.readNext();
      if ( was_end && ename == "p_pcsa" )
         break;
   }
   return !xmli.hasError();
}

QString US_GmpEditCalc::channelKey( const QString& triple, const QString& dataSource )
{
   const QStringList parts = QString( triple ).replace( " / ", "/" ).replace( ".", "/" ).split( "/" );
   QString           key   = parts.value( 0 ).trimmed() + parts.value( 1 ).trimmed();
   if ( dataSource.contains( "DiskAUC:Absorbance" ) && key.contains( "S" ) )
      key.replace( "S", "A" );
   return key;
}

QStringList US_GmpEditCalc::channelEntry( const QMap<QString, QStringList>& map, const QString& channel )
{
   for ( auto it = map.constBegin(); it != map.constEnd(); ++it )
   {
      if ( channel.contains( it.key() ) )
         return it.value();
   }
   return QStringList();
}

QStringList US_GmpEditCalc::scanExclusion( const Profile& profile, const QString& channel )
{
   QStringList scans = channelEntry( profile.channelScans, channel );
   if ( scans.size() < 3 )
      return QStringList{ "0", "0", "1" };
   if ( scans[ 2 ] == "0" )
      scans[ 2 ] = "1";
   return scans;
}

double US_GmpEditCalc::findMeniscus( US_DataIO::RawData& data, double rangeRight, double invert, bool simulated )
{
   const double start      = simulated ? kMeniscusStartSimulated : kMeniscusStart;
   const int    start_scan = int( 0.8 * data.scanData.size() );
   const int    end_scan   = data.scanData.size();
   if ( end_scan <= start_scan || data.xvalues.isEmpty() )
      return 0.0;
   const int indexLeft  = data.xindex( start );
   const int indexRight = data.xindex( start + ( rangeRight - start ) / 1.5 );
   double    sum        = 0.0;
   for ( int i = start_scan; i < end_scan; i++ )
   {
      const US_DataIO::Scan* s     = &data.scanData[ i ];
      double                 y_max = -1.0e99;
      double                 x_max = data.xvalues[ indexLeft ];
      for ( int j = indexLeft; j <= indexRight; j++ )
      {
         const double y = s->rvalues[ j ] * invert;
         if ( y > y_max )
         {
            y_max = y;
            x_max = data.xvalues[ j ];
         }
      }
      sum += x_max;
   }
   return sum / ( end_scan - start_scan );
}

US_GmpEditCalc::Finish US_GmpEditCalc::finish( US_DataIO::RawData& data, double rangeLeft, double rangeRight, double plateau,
                                               bool mwl )
{
   Finish    f;
   const int pt = data.xindex( rangeLeft );
   f.baseline   = data.xvalues[ pt + 5 ];
   f.plateau    = ( plateau > 0.0 ) ? plateau : ( rangeRight - kPlateauOffset );
   if ( !mwl )
   {
      double sum = 0.0;
      for ( int jj = pt; jj < pt + 11; jj++ )
         sum += data.scanData.last().rvalues[ jj ];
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
      nth = 1;
   for ( int ii = 0; ii < count; ii++ )
   {
      // As us_edit: "after count - end", so an end of N drops N - 1 scans.
      if ( ii < begin || ii > count - end || ii % nth != 0 )
         excludes << ii;
   }
   return excludes;
}

QList<US_GmpEditCalc::TripleEdit> US_GmpEditCalc::automaticEdits( QVector<US_DataIO::RawData>& data,
                                                                  const QStringList& triples, const QList<double>& dataEnds,
                                                                  const QList<QStringList>& exclusions, bool simulated,
                                                                  double& plateau )
{
   QList<TripleEdit> edits;
   for ( int trx = 0; trx < triples.size() && trx < data.size(); trx++ )
   {
      TripleEdit e;
      e.triple        = triples[ trx ];
      e.rangeRight    = dataEnds.value( trx );
      e.meniscus      = findMeniscus( data[ trx ], e.rangeRight, 1.0, simulated );
      e.rangeLeft     = e.meniscus + kRangeLeftOffset;
      const Finish f  = finish( data[ trx ], e.rangeLeft, e.rangeRight, plateau, false );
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

void US_GmpEditCalc::asStored( TripleEdit& e )
{
   for ( double* v : { &e.meniscus, &e.rangeLeft, &e.rangeRight, &e.plateau, &e.baseline, &e.baselineOd } )
      *v = QString::number( *v ).toDouble();
}

QString US_GmpEditCalc::checkEdit( const TripleEdit& e )
{
   if ( e.meniscus == 0.0 )
      return "The meniscus is not defined";
   if ( e.rangeLeft == 0.0 || e.rangeRight == 9.0 )
      return "The data range is not defined";
   if ( e.plateau == 0.0 )
      return "The plateau is not defined";
   if ( e.baseline == 0.0 )
      return "The baseline is not defined";
   if ( e.meniscus >= e.rangeLeft )
      return QString( "The meniscus (%1) extends into the data range (%2 to %3)" )
         .arg( e.meniscus ).arg( e.rangeLeft ).arg( e.rangeRight );
   if ( e.plateau >= e.rangeRight )
      return QString( "The plateau (%1) is outside of the data range (%2 to %3)" )
         .arg( e.plateau ).arg( e.rangeLeft ).arg( e.rangeRight );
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
      json += "\"2DSA\",";
   if ( jobs.twoDsaFm && fmStage )
      json += "\"2DSA_FM\",";
   if ( jobs.fitmen )
      json += jobs.fitmenAuto ? "\"FITMEN_AUTO\"," : "\"FITMEN\",";
   if ( jobs.twoDsaIt )
      json += "\"2DSA_IT\",";
   if ( jobs.twoDsaMc )
      json += "\"2DSA_MC\",";
   if ( jobs.pcsa )
      json += "\"PCSA\",";
   json.chop( 1 );
   json += "]}";
   return json;
}

QList<US_GmpEditCalc::Request> US_GmpEditCalc::analysisRequests( const QStringList& tripleNames, const QString& dataType,
                                                                 const Profile& profile, const QString& dataSource )
{
   QStringList triples;
   QStringList channels;
   for ( const QString& name : tripleNames )
   {
      const QStringList parts = name.split( "." );
      QString           t     = name;
      if ( dataType == "IP" )
         t = parts.value( 0 ) + "." + parts.value( 1 ) + ".Interference";
      triples << t;
      channels << parts.value( 0 ) + "." + parts.value( 1 );
   }
   channels.removeDuplicates();
   triples.removeDuplicates();

   const auto channelOf = [&]( const QString& triple ) { return channelKey( triple, dataSource ); };
   const auto toAnalyse = [&]( const QString& triple, const QString& opsys )
   {
      if ( profile.channelsToAnalyse.isEmpty() )
         return true;
      const QString channel = channelOf( triple );
      for ( auto it = profile.channelsToAnalyse.constBegin(); it != profile.channelsToAnalyse.constEnd(); ++it )
      {
         if ( it.key().contains( channel ) && it.key().contains( opsys ) && it.value() )
            return true;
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
            return false;
      }
      return true;
   };
   const auto editInfoForChannel = [&]( const QString& triple, const QString& opsys )
   {
      const QString channel = channelOf( triple );
      for ( auto it = profile.tripleToEdit.constBegin(); it != profile.tripleToEdit.constEnd(); ++it )
      {
         if ( it.key().contains( channel ) && it.key().contains( opsys ) && !it.value().isEmpty() )
            return true;
      }
      return false;
   };
   const auto toEditTriple = [&]( const QString& triple, const QString& opsys )
   {
      if ( profile.tripleToEdit.isEmpty() )
         return true;
      const QString channel = channelOf( triple );
      const QString wvl     = triple.split( "." ).value( 2 );
      for ( auto it = profile.tripleToEdit.constBegin(); it != profile.tripleToEdit.constEnd(); ++it )
      {
         if ( it.key().contains( channel ) && it.key().contains( opsys ) && it.value() == wvl )
            return true;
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
            continue;
         Request r;
         r.triple = triple;
         if ( triple.contains( "Interference" ) )
         {
            if ( !toAnalyse( triple, "Interf" ) || !tripleToAnalyse( triple, "Interf" ) )
               continue;
            r.json   = analysisJson( profile.jobs, true );
            r.stages = true;
         }
         else
         {
            if ( !toAnalyse( triple, "UV/vis" ) || !tripleToAnalyse( triple, "UV/vis" ) )
               continue;
            if ( !refSet.value( channel ) )
            {
               if ( editInfoForChannel( triple, "UV/vis" ) && !toEditTriple( triple, "UV/vis" ) )
               {
                  r.json = analysisJson( profile.jobs, false );
               }
               else
               {
                  r.json            = analysisJson( profile.jobs, true );
                  r.stages          = true;
                  refSet[ channel ] = true;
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

QString US_GmpEditCalc::editStatusJson( const Person& person, const QString& comment, const QMap<QString, bool>& automatic,
                                        const QMap<QString, QString>& manualComments )
{
   QString json = "{ \"Person\": ";
   json += "[{";
   json += "\"ID\":\"" + QString::number( person.id ) + "\",";
   json += "\"fname\":\"" + person.fname + "\",";
   json += "\"lname\":\"" + person.lname + "\",";
   json += "\"email\":\"" + person.email + "\",";
   json += "\"level\":\"" + QString::number( person.level ) + "\"";
   json += "}],";
   json += "\"Comment when SAVED\": \"" + comment + "\",";
   json += "\"Meniscus\": ";
   json += "[{";
   for ( auto it = automatic.constBegin(); it != automatic.constEnd(); ++it )
   {
      json += "\"" + it.key() + "\":\"" + ( it.value() ? QString( "automated" ) : QString( "manual" ) );
      if ( !it.value() )
         json += ", Comment: " + manualComments.value( it.key() ) + "\",";
      else
         json += "\",";
   }
   json.chop( 1 );
   json += "}]";
   json += "}";
   return json;
}
