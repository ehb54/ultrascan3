//! \file us_gmp_import_calc.cpp
#include "us_gmp_import_calc.h"
#include "us_astfem_math.h"
#include "us_time_state.h"

#include <QFile>

#include <QtMath>

#include <algorithm>

void US_GmpImportCalc::readProtocol( const QString& xml, ProtocolInfo& info )
{
   QXmlStreamReader xmli( xml );
   while ( !xmli.atEnd() )
   {
      xmli.readNext();
      if ( !xmli.isStartElement() )
      {
         continue;
      }
      const QString ename = xmli.name().toString();
      if ( ename == "protocol" )
      {
         const QXmlStreamAttributes attr = xmli.attributes();
         info.protname                   = attr.value( "description" ).toString();
         info.protGUID                   = attr.value( "guid" ).toString();
         info.project                    = attr.value( "project" ).toString();
         info.projectID                  = attr.value( "projectid" ).toString().toInt();
         info.optimahost                 = attr.value( "optima_host" ).toString();
         info.investigator               = attr.value( "investigator" ).toString();
         info.temperature                = attr.value( "temperature" ).toString().toDouble();
      }
      else if ( ename == "rotor" )
      {
         readRotor( xmli, info );
      }
      else if ( ename == "cells" )
      {
         readCells( xmli, info );
      }
      else if ( ename == "solutions" )
      {
         readSolutions( xmli, info );
      }
      else if ( ename == "optics" )
      {
         readOptics( xmli, info );
      }
   }
}

bool US_GmpImportCalc::readRotor( QXmlStreamReader& xmli, ProtocolInfo& info )
{
   while ( !xmli.atEnd() )
   {
      const QString ename = xmli.name().toString();
      if ( xmli.isStartElement() )
      {
         if ( ename != "rotor" )
         {
            break;
         }
         const QXmlStreamAttributes attr = xmli.attributes();
         ProtocolRotor&             r    = info.ProtRotor;
         r.laboratory                    = attr.value( "laboratory" ).toString();
         r.rotor                         = attr.value( "rotor" ).toString();
         r.calibration                   = attr.value( "calibration" ).toString();
         r.labID                         = attr.value( "labid" ).toString().toInt();
         r.rotID                         = attr.value( "rotid" ).toString().toInt();
         r.calID                         = attr.value( "calid" ).toString().toInt();
         r.absID                         = attr.value( "absid" ).toString().toInt();
         r.labGUID                       = attr.value( "labguid" ).toString();
         r.rotGUID                       = attr.value( "rotguid" ).toString();
         r.calGUID                       = attr.value( "calguid" ).toString();
         r.absGUID                       = attr.value( "absguid" ).toString();
         r.operID                        = attr.value( "operid" ).toString().toInt();
         r.exptype                       = attr.value( "exptype" ).toString();
         r.instID                        = attr.value( "instid" ).toString().toInt();
      }
      else if ( xmli.isEndElement() && ename == "rotor" )
      {
         break;
      }
      xmli.readNext();
   }
   return !xmli.hasError();
}

bool US_GmpImportCalc::readCells( QXmlStreamReader& xmli, ProtocolInfo& info )
{
   info.ProtCells.cells_used.clear();
   while ( !xmli.atEnd() )
   {
      const QString ename = xmli.name().toString();
      if ( xmli.isStartElement() )
      {
         const QXmlStreamAttributes attr = xmli.attributes();
         if ( ename == "cells" )
         {
            info.ProtCells.ncell = attr.value( "total_holes" ).toString().toInt();
            info.ProtCells.nused = attr.value( "used_holes" ).toString().toInt();
         }
         else if ( ename == "cell" )
         {
            Cell cu;
            cu.cell        = attr.value( "id" ).toString().toInt();
            cu.centerpiece = attr.value( "centerpiece" ).toString();
            cu.windows     = attr.value( "windows" ).toString();
            cu.cbalance    = attr.value( "counterbalance" ).toString();
            if ( cu.cbalance.isEmpty() )
            {
               info.ProtCells.cells_used << cu;
            }
         }
      }
      const bool was_end = xmli.isEndElement();
      xmli.readNext();
      if ( was_end && ename == "cells" )
      {
         break;
      }
   }
   return !xmli.hasError();
}

bool US_GmpImportCalc::readSolutions( QXmlStreamReader& xmli, ProtocolInfo& info )
{
   info.ProtSolutions.chsols.clear();
   while ( !xmli.atEnd() )
   {
      const QString ename = xmli.name().toString();
      if ( xmli.isStartElement() && ename == "solution" )
      {
         const QXmlStreamAttributes attr = xmli.attributes();
         ChanSolu                   cs;
         cs.channel    = attr.value( "channel" ).toString();
         cs.solution   = attr.value( "name" ).toString();
         cs.sol_id     = attr.value( "id" ).toString();
         cs.ch_comment = attr.value( "chan_comment" ).toString();
         info.ProtSolutions.chsols << cs;
      }
      const bool was_end = xmli.isEndElement();
      xmli.readNext();
      if ( was_end && ename == "solutions" )
      {
         break;
      }
   }
   return !xmli.hasError();
}

bool US_GmpImportCalc::readOptics( QXmlStreamReader& xmli, ProtocolInfo& info )
{
   info.ProtOptics.chopts.clear();
   while ( !xmli.atEnd() )
   {
      const QString ename = xmli.name().toString();
      if ( xmli.isStartElement() && ename == "optical_system" )
      {
         const QXmlStreamAttributes attr = xmli.attributes();
         ChanOptics                 co;
         co.channel        = attr.value( "channel" ).toString();
         const QString dt1 = attr.value( "scan1" ).toString();
         const QString dt2 = attr.value( "scan2" ).toString();
         if ( !dt1.isEmpty() )
         {
            co.data_type = dt2.isEmpty() ? "RI" : "combined";
         }
         else
         {
            co.data_type = dt2.isEmpty() ? "none" : "IP";
         }
         info.ProtOptics.chopts << co;
      }
      const bool was_end = xmli.isEndElement();
      xmli.readNext();
      if ( was_end && ename == "optics" )
      {
         break;
      }
   }
   return !xmli.hasError();
}

int US_GmpImportCalc::solutionIndex( const ProtocolInfo& info, const QString& name )
{
   QString channel = name.simplified();
   channel.replace( " ", "" );
   const QStringList parts = channel.split( "/" );
   const QString     want  = parts.value( 0 ) + " / " + parts.value( 1 );
   for ( int i = 0; i < info.ProtSolutions.chsols.size(); ++i )
   {
      if ( info.ProtSolutions.chsols[i].channel.startsWith( want ) )
      {
         return i;
      }
   }
   return 0;
}

int US_GmpImportCalc::holesPerCell( const ProtocolInfo& info, bool diskRun )
{
   const int cells = info.ProtCells.cells_used.size();
   const int sols  = info.ProtSolutions.chsols.size();
   if ( cells == 0 )
   {
      return 1;
   }
   int holes = sols / cells;
   if ( diskRun && sols > cells )
   {
      holes = 2;
   }
   return holes;
}

US_GmpImportCalc::TripleProtocol US_GmpImportCalc::tripleProtocol( const ProtocolInfo& info,
                                                                   const QStringList&  triples,
                                                                   int                 index,
                                                                   int                 holes )
{
   TripleProtocol tp;
   const int      sol = solutionIndex( info, triples.value( index ) );
   if ( sol < info.ProtSolutions.chsols.size() )
   {
      tp.solutionID = info.ProtSolutions.chsols[sol].sol_id.toInt();
      tp.comment    = info.ProtSolutions.chsols[sol].ch_comment;
   }
   const int cell = holes > 0 ? index / holes : index;
   if ( cell < info.ProtCells.cells_used.size() )
   {
      tp.centerpieceName = info.ProtCells.cells_used[cell].centerpiece;
   }
   return tp;
}

QVector<double> US_GmpImportCalc::referenceProfile( US_DataIO::RawData& ref, double start, double end, const QList<int>& excludes )
{
   QVector<double> profile;
   const int       size = ref.pointCount();
   for ( int ss = 0; ss < ref.scanCount(); ss++ )
   {
      const US_DataIO::Scan* scan  = &ref.scanData[ss];
      int                    rr    = 0;
      int                    count = 0;
      double                 sum   = 0.0;
      while ( rr < size && ref.radius( rr ) < start )
      {
         rr++;
      }
      while ( rr < size && ref.radius( rr ) < end )
      {
         sum += scan->rvalues[rr];
         count++;
         rr++;
      }
      profile << ( ( count > 0 && sum > 0 ) ? sum / count : 1.0 );
   }

   int lastGood = 0;
   int countBad = 0;
   for ( int ss = 0; ss < profile.size(); ss++ )
   {
      if ( excludes.contains( ss ) )
      {
         countBad++;
      }
      else if ( countBad > 0 )
      {
         const double avg = ( profile[lastGood] + profile[ss] ) / 2.0;
         for ( int rr = lastGood + 1; rr < ss; rr++ )
         {
            profile[rr] = avg;
         }
         countBad = 0;
      }
      else
      {
         lastGood = ss;
      }
   }
   return profile;
}

void US_GmpImportCalc::applyPseudoAbsorbance( const QVector<US_DataIO::RawData*>& data, const QVector<double>& profile )
{
   const int ndxmax = profile.size() - 1;
   for ( US_DataIO::RawData* d : data )
   {
      const int points = d->pointCount();
      for ( int ss = 0; ss < d->scanCount(); ss++ )
      {
         US_DataIO::Scan* scan  = &d->scanData[ss];
         const double     prval = profile[qMin( ss, ndxmax )];
         for ( int rr = 0; rr < points; rr++ )
         {
            double rvalue = scan->rvalues[rr];
            if ( rvalue < 1.0 )
            {
               rvalue = 1.0;
            }
            scan->rvalues[rr] = ( prval != 0.0 ) ? log10( prval / rvalue ) : 0.0;
         }
      }
   }
}

QString US_GmpImportCalc::intensityJson( const QVector<double>& profile )
{
   double sum = 0.0;
   for ( const double v : profile )
   {
      sum += v;
   }
   const double mean = sum / profile.size();
   return "{ \"Intensity\": \"" + QString::number( mean ) + "\"}";
}

QString US_GmpImportCalc::importStatusJson( const US_GmpEditCalc::Person&     person,
                                            bool                              automaticReference,
                                            const QString&                    comment,
                                            const QMap<QString, QString>&     dropped,
                                            const QMap<QString, QStringList>& droppedItems,
                                            const QStringList&                scanDifferences )
{
   QString json = "{ \"Person\": ";
   json += "[{";
   json += "\"ID\":\"" + QString::number( person.id ) + "\",";
   json += "\"fname\":\"" + person.fname + "\",";
   json += "\"lname\":\"" + person.lname + "\",";
   json += "\"email\":\"" + person.email + "\",";
   json += "\"level\":\"" + QString::number( person.level ) + "\"";
   json += "}],";
   json += "\"RefScan\": \"" + QString( automaticReference ? "automated" : "manual" ) + "\"";
   json += ", \"Comment when SAVED\": \"" + comment + "\"";
   if ( !dropped.isEmpty() )
   {
      json += ", \"Dropped\": [{";
      for ( auto it = dropped.constBegin(); it != dropped.constEnd(); ++it )
      {
         json += "\"" + it.key() + "\": \"" + it.value() + "\",";
      }
      json.chop( 1 );
      json += "}]";
   }
   if ( !droppedItems.isEmpty() )
   {
      json += ", \"DroppedItems\": [{";
      for ( auto it = droppedItems.constBegin(); it != droppedItems.constEnd(); ++it )
      {
         json += "\"" + it.key() + "\": \"" + it.value().join( ", " ) + "\",";
      }
      json.chop( 1 );
      json += "}]";
   }
   if ( !scanDifferences.isEmpty() )
   {
      json += ", \"ScanDifference\": [";
      for ( const QString& line : scanDifferences )
      {
         json += "\"" + line + "\",";
      }
      json.chop( 1 );
      json += "]";
   }
   json += "}";
   return json;
}

void US_GmpImportCalc::runStatistics( const QVector<US_DataIO::RawData>& data,
                                      double                             speedResolution,
                                      QString&                           runTemp,
                                      QList<double>&                     rpms )
{
   double sum   = 0.0;
   double count = 0.0;
   rpms.clear();
   for ( const US_DataIO::RawData& raw : data )
   {
      for ( const US_DataIO::Scan& scan : raw.scanData )
      {
         sum += scan.temperature;
         const double rpm = qRound( scan.rpm / speedResolution ) * speedResolution;
         if ( !rpms.contains( rpm ) )
         {
            rpms << rpm;
         }
      }
      count += raw.scanData.size();
   }
   runTemp = QString::number( sum / count );
   std::sort( rpms.begin(), rpms.end() );
}

QString US_GmpImportCalc::tripleName( const US_DataIO::RawData& data )
{
   return QString::number( data.cell ) + " / " + QString( data.channel ) + " / " +
          QString::number( qRound( data.scanData[0].wavelength ) );
}

int US_GmpImportCalc::computedTimeState( QVector<US_DataIO::RawData>&                    data,
                                         US_SimulationParameters&                        simparams,
                                         QVector<US_SimulationParameters::SpeedProfile>& speedsteps,
                                         const QString&                                  tmstPath )
{
   US_SimulationParameters::computeSpeedSteps( data, speedsteps );
   simparams.speed_step = speedsteps;

   // One scan per distinct time, in time order
   US_DataIO::RawData       all;
   QVector<US_DataIO::Scan> scans;
   QVector<double>          times;
   for ( const US_DataIO::RawData& d : data )
   {
      for ( const US_DataIO::Scan& scan : d.scanData )
      {
         if ( !times.contains( scan.seconds ) )
         {
            scans << scan;
            times << scan.seconds;
         }
      }
   }
   std::sort(
      scans.begin(), scans.end(), []( const US_DataIO::Scan& a, const US_DataIO::Scan& b ) { return a.seconds < b.seconds; } );
   all.scanData = scans;
   US_AstfemMath::writetimestate( tmstPath, simparams, all );
   return speedsteps.size();
}

int US_GmpImportCalc::prepareTimeState( QVector<US_DataIO::RawData>&                    data,
                                        US_SimulationParameters&                        simparams,
                                        QVector<US_SimulationParameters::SpeedProfile>& speedsteps,
                                        const QString&                                  existing,
                                        int                                             rawScans,
                                        const QString&                                  computedPath,
                                        QString&                                        used )
{
   if ( !existing.isEmpty() && QFile::exists( existing ) )
   {
      US_TimeState ts;
      ts.open_read_data( existing, true );
      bool        constti = false;
      double      timeinc = 0.0;
      double      ftime   = 0.0;
      QStringList fkeys;
      QStringList ffmts;
      const int   ntimes  = ts.time_range( &constti, &timeinc, &ftime );
      const int   nvalues = ts.field_keys( &fkeys, &ffmts );
      bool        usable  = ntimes >= rawScans && fkeys.contains( "RawSpeed" ) && nvalues > 2;
      if ( constti )
      {
         usable = usable && ntimes > rawScans && timeinc > 0.0;
      }
      else
      {
         usable = usable && timeinc == 0.0 && fkeys.contains( "Time" );
      }
      if ( usable && US_SimulationParameters::ssProfFromTimeState( &ts, simparams.sim_speed_prof ) > 0 )
      {
         const int n = simparams.speedstepsFromSSprof();
         if ( n > 0 )
         {
            speedsteps = simparams.speed_step;
            used       = existing;
            return n;
         }
      }
      ts.close_read_data();
   }
   used = computedPath;
   return computedTimeState( data, simparams, speedsteps, computedPath );
}
