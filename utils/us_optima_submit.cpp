//! \file us_optima_submit.cpp
#include "us_optima_submit.h"

#include <QObject>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QVector>
#include <QtDebug>

#include <cmath>

US_OptimaSubmit::ScanPlan US_OptimaSubmit::absorbancePlan( double duration, double interval, double intervalMin, int totalWvl )
{
   double interval_min;
   std::modf( intervalMin, &interval_min );

   ScanPlan plan;
   if ( interval > interval_min * totalWvl )
   {
      plan.count    = int( duration / interval );
      plan.interval = interval;
   }
   else
   {
      plan.count    = int( duration / ( interval_min * totalWvl ) );
      plan.interval = interval_min * totalWvl;
      plan.adjusted = true;
   }

   // Increase the scan interval if the scan count reaches 1500
   if ( plan.count >= 1500 )
   {
      plan.interval = int( duration / 1500 );
      plan.count    = 1500;
      plan.adjusted = true;
   }
   return plan;
}

US_OptimaSubmit::ScanPlan US_OptimaSubmit::interferencePlan( double duration, double interval, int interferenceChannels )
{
   // The fastest interference interval is 5 seconds per cell
   ScanPlan plan;
   if ( interval > 5 * ( interferenceChannels / 2 ) )
   {
      plan.count    = int( duration / interval );
      plan.interval = interval;
   }
   else
   {
      plan.count    = int( duration / ( 5 * ( interferenceChannels / 2 ) ) );
      plan.interval = 5 * ( interferenceChannels / 2 );
      plan.adjusted = true;
   }

   if ( plan.count >= 1500 )
   {
      plan.interval = int( duration / 1500 );
      plan.count    = 1500;
      plan.adjusted = true;
   }
   return plan;
}

QStringList US_OptimaSubmit::opticalProfiles( const US_RunProtocol::RunProtoOptics& optics )
{
   QStringList value;
   const QString notinst = QObject::tr( "(not installed)" );

   for ( int ii = 0; ii < optics.nochan; ii++ )
   {
      const QString scans[] = { optics.chopts[ii].scan1, optics.chopts[ii].scan2, optics.chopts[ii].scan3 };
      QString       pentry  = optics.chopts[ii].channel;
      int           noptis  = 0;

      for ( const QString& scan : scans )
      {
         if ( !scan.isEmpty() && ( scan != notinst ) )
         { // Checked optical system:  add to profile entry
            pentry += ( ":" + scan );
            noptis++;
         }
      }

      if ( noptis > 0 )
      {
         value << pentry;
      }
   }
   return value;
}

void US_OptimaSubmit::restoreScanIntervals( US_RunProtocol& protocol )
{
   int total_wvl = 0;
   for ( const auto& range : protocol.rpRange.chrngs )
   {
      if ( range.channel.contains( "sample" ) )
      {
         total_wvl += range.wvlens.count();
      }
   }

   for ( auto& step : protocol.rpSpeed.ssteps )
   {
      const int    count    = step.scancount;
      const double duration = step.duration;
      if ( count <= 0 || total_wvl == 0 ||
           absorbancePlan( duration, step.scanintv, step.scanintv_min, total_wvl ).count == count )
      {
         continue;
      }

      // The planned interval was in [stored, stored + 1) and gave the stored count
      const double stored = step.scanintv;
      const double lo     = qMax( stored, duration / ( count + 1 ) );
      const double hi     = qMin( stored + 1.0, duration / count );
      if ( !( lo < hi ) )
      {
         continue;
      }

      const auto   saved   = step;
      const double planned = ( lo + hi ) / 2.0;
      step.scanintv        = planned;
      double interval_min;
      std::modf( step.scanintv_min, &interval_min );
      if ( interval_min * total_wvl >= planned )
      {
         step.scanintv_min = planned / total_wvl;
      }

      const ScanPlan plan = absorbancePlan( duration, step.scanintv, step.scanintv_min, total_wvl );
      if ( plan.count != count || int( plan.interval ) != int( stored ) )
      {
         step = saved;
      }
   }
}

QMap<QString, QString> US_OptimaSubmit::protDevDetails( const QMap<QString, QString>& passed, const US_RunProtocol& protocol,
                                                        const QString& newDataPath )
{
   QMap<QString, QString> details = passed;

   details["protocolName"]   = protocol.protoname;
   details["experimentName"] = protocol.runname;
   details["label"]          = protocol.exp_label;
   details["gmpRun"]         = QString( "YES" );
   details["aprofileguid"]   = protocol.protoGUID;
   details["devRecord"]      = QString( "YES" );

   // Data from a disk source is edited in place; an instrument run is fetched again
   const bool disk   = details["dataSource"].contains( "dataDiskAUC" );
   details["status"] = disk ? QString( "EDITING" ) : QString( "LIVE_UPDATE" );
   details["dataPath"] = newDataPath;
   if ( disk )
   {
      details["experimentId"] = QString::number( 0 );
   }
   return details;
}

US_OptimaSubmit::US_OptimaSubmit( const QSqlDatabase& db ) : db( db )
{
}

bool US_OptimaSubmit::insertReturning( const QString& sql, int& id, QString& error )
{
   QSqlQuery query( db );
   if ( !query.prepare( sql ) )
   {
      qDebug() << query.lastError().text();
   }

   if ( !query.exec() )
   {
      error = "Create record error: " + query.lastError().text();
      return false;
   }
   query.next();
   id = query.value( 0 ).toInt();
   return true;
}

bool US_OptimaSubmitDryRun::insertReturning( const QString& sql, int& id, QString& )
{
   statements << sql;
   id = nextId++;
   return true;
}

US_OptimaSubmit::Result US_OptimaSubmit::submit( const Input& input )
{
   Result                                 result;
   const US_RunProtocol&                  proto   = *input.protocol;
   const US_RunProtocol::RunProtoSpeed&   rpSpeed = proto.rpSpeed;
   const US_RunProtocol::RunProtoRanges&  rpRange = proto.rpRange;
   const US_RunProtocol::RunProtoSolutions& rpSolut = proto.rpSolut;
   const QStringList&                     oprof   = input.opticalProfiles;

   const auto fail = [&result]( ErrorKind kind, const QString& table, const QString& message ) {
      result.kind    = kind;
      result.table   = table;
      result.message = message;
      return result;
   };

   // Stages and cells; a temperature equilibration delay adds a dummy stage 0
   const int nstages       = rpSpeed.nstep;
   const int tem_delay_sec = int( ( proto.temeq_delay ) * 60 );
   const int nstages_size  = tem_delay_sec ? nstages + 1 : nstages;
   const int ncells        = input.nholes;

   QVector<QVector<int>> AbsScanIds( nstages_size );
   QVector<QVector<int>> AbsRadialPath( nstages_size );
   QVector<int>          Total_wvl( nstages_size );
   for ( int i = 0; i < nstages_size; i++ )
   {
      AbsScanIds[i].fill( 0, ncells );
      AbsRadialPath[i].fill( 0, ncells );
      Total_wvl[i] = 0;
   }

   // Which cells are UV/visible and which interference
   const QString uvvis    = QObject::tr( "UV/visible" );
   const QString rayleigh = QObject::tr( "Rayleigh Interference" );

   int ncells_interference = 0;
   int nchannels_uvvis     = 0;
   for ( int kk = 0; kk < oprof.count(); kk++ )
   {
      if ( oprof[kk].contains( rayleigh ) )
         ++ncells_interference;

      if ( oprof[kk].contains( uvvis ) )
         ++nchannels_uvvis;
   }

   // Total wavelengths per stage, judged by the sample channel
   for ( int i = 0; i < nstages_size; i++ )
   {
      for ( int j = 0; j < ncells; j++ )
      {
         for ( int ii = 0; ii < rpRange.nranges; ii++ )
         {
            const QString channel = rpRange.chrngs[ii].channel;
            if ( channel.contains( "sample" ) && channel.startsWith( QString::number( j + 1 ) ) )
               Total_wvl[i] += rpRange.chrngs[ii].wvlens.count();
         }
      }
   }

   // Total duration
   int Total_duration = tem_delay_sec;
   for ( int i = ( tem_delay_sec ? 1 : 0 ); i < nstages_size; i++ )
   {
      const int curr = tem_delay_sec ? i - 1 : i;
      Total_duration += rpSpeed.ssteps[curr].duration;
      Total_duration += rpSpeed.ssteps[curr].delay_stage;
      Total_duration += rpSpeed.ssteps[curr].delay;
   }

   const QString schname( "AUC_schema" );

   // Absorbance INSERT
   const QString qrytab_abs = "\"" + schname + "\".\"AbsorbanceScanParameters\"";
   for ( int i = ( tem_delay_sec ? 1 : 0 ); i < nstages_size; i++ )
   {
      const int      curr = tem_delay_sec ? i - 1 : i;
      const double   duration_sec = rpSpeed.ssteps[curr].duration;
      const ScanPlan plan =
         absorbancePlan( duration_sec, rpSpeed.ssteps[curr].scanintv, rpSpeed.ssteps[curr].scanintv_min, Total_wvl[i] );
      const int ScanCount = plan.count;
      const int ScanInt   = plan.interval;
      result.scanCount    = ScanCount;

      for ( int j = 0; j < ncells; j++ )
      {
         bool has_absorbance = false;
         for ( int kk = 0; kk < oprof.count(); kk++ )
         {
            if ( oprof[kk].contains( uvvis ) && oprof[kk].section( ":", 0, 0 ).startsWith( QString::number( j + 1 ) ) )
            {
               has_absorbance = true;
               break;
            }
         }
         if ( !has_absorbance )
            continue;

         if ( ScanCount > 1500 )
         {
            result.optics = "UV/vis.";
            return fail( ScanLimit, qrytab_abs, QString::number( ScanCount ) );
         }

         int            nwavl = 0;
         QList<double>  wvl_list;
         double         lo_radi      = 0.0;
         double         hi_radi      = 0.0;
         bool           is_wvl_range = false;
         for ( int ii = 0; ii < rpRange.nranges; ii++ )
         {
            const QString channel = rpRange.chrngs[ii].channel;
            if ( channel.contains( "sample" ) && channel.startsWith( QString::number( j + 1 ) ) )
            {
               nwavl        = rpRange.chrngs[ii].wvlens.count();
               wvl_list     = rpRange.chrngs[ii].wvlens;
               lo_radi      = rpRange.chrngs[ii].lo_rad;
               hi_radi      = rpRange.chrngs[ii].hi_rad;
               is_wvl_range = true;
               break;
            }
         }
         if ( !is_wvl_range )
            continue;

         QString wvl_array              = "\'{";
         QString scan_inner_array       = "\'{";
         QString scan_outer_array       = "\'{";
         QString scan_steps_array       = "\'{";
         QString scan_starts_array      = "\'{";
         QString replicate_counts_array = "\'{";
         QString continuous_mode_array  = "\'{";
         QString scan_counts            = "\'{";
         QString scan_intervals         = "\'{";
         for ( int r = 0; r < nwavl; r++ )
         {
            wvl_array += QString::number( wvl_list[r] );
            scan_inner_array += QString::number( lo_radi );
            scan_outer_array += QString::number( hi_radi );
            scan_steps_array += QString::number( 10 );      // 10 um
            scan_starts_array += QString::number( 0 );      // control by scan interval
            replicate_counts_array += QString::number( 1 );
            continuous_mode_array += "t";
            scan_counts += QString::number( ScanCount );
            scan_intervals += QString::number( int( ScanInt ) );
            if ( r != nwavl - 1 )
            {
               wvl_array += ",";
               scan_inner_array += ",";
               scan_outer_array += ",";
               scan_steps_array += ",";
               scan_starts_array += ",";
               replicate_counts_array += ",";
               continuous_mode_array += ",";
               scan_counts += ",";
               scan_intervals += ",";
            }
         }
         wvl_array += "}\'";
         scan_inner_array += "}\'";
         scan_outer_array += "}\'";
         scan_steps_array += "}\'";
         scan_starts_array += "}\'";
         replicate_counts_array += "}\'";
         continuous_mode_array += "}\'";
         scan_counts += "}\'";
         scan_intervals += "}\'";

         // Both channels: RadialPath DEFAULT, so CellSectors 2
         const QString rad_path = "DEFAULT";
         const QString sql =
            QString( "INSERT INTO %1 (\"ContinuousMode\",\"ReplicateCounts\",\"ScanInnerLimits\",\"ScanOuterLimits\","
                     "\"ScanStarts\",\"ScanSteps\",\"ScanTypeFlag\",\"WavelengthCount\",\"Wavelengths\",\"ScanCounts\","
                     "\"ScanIntervals\",\"RadialPath\") VALUES (%2, %3, %4, %5, %6, %7, %8, %9, %10, %11, %12, %13) "
                     "RETURNING \"ScanId\"" )
               .arg( qrytab_abs )
               .arg( continuous_mode_array )
               .arg( replicate_counts_array )
               .arg( scan_inner_array )
               .arg( scan_outer_array )
               .arg( scan_starts_array )
               .arg( scan_steps_array )
               .arg( "\'I\'" )
               .arg( QString::number( nwavl ) )
               .arg( wvl_array )
               .arg( scan_counts )
               .arg( scan_intervals )
               .arg( rad_path );

         QString error;
         if ( !insertReturning( sql, AbsScanIds[i][j], error ) )
            return fail( Insert, qrytab_abs, error );

         if ( QString::compare( rad_path, "DEFAULT", Qt::CaseSensitive ) )
            AbsRadialPath[i][j] = 1;
      }
   }

   // Interference INSERT
   const QString         qrytab_inter = "\"" + schname + "\".\"InterferenceScanParameters\"";
   QVector<QVector<int>> InterScanIds( nstages_size );
   for ( int i = 0; i < nstages_size; ++i )
      InterScanIds[i].fill( 0, ncells );

   for ( int i = ( tem_delay_sec ? 1 : 0 ); i < nstages_size; i++ )
   {
      const int      curr = tem_delay_sec ? i - 1 : i;
      const ScanPlan plan =
         interferencePlan( rpSpeed.ssteps[curr].duration, rpSpeed.ssteps[curr].scanintv_int, ncells_interference );
      const int ScanCount = plan.count;
      const int ScanInt   = plan.interval;

      for ( int j = 0; j < ncells; j++ )
      {
         bool has_interference = false;
         for ( int ii = 0; ii < oprof.count(); ii++ )
         {
            if ( oprof[ii].contains( rayleigh ) && oprof[ii].section( ":", 0, 0 ).startsWith( QString::number( j + 1 ) ) )
            {
               has_interference = true;
               break;
            }
         }
         if ( !has_interference )
            continue;

         if ( ScanCount > 1500 )
         {
            result.optics = "Interference";
            return fail( ScanLimit, qrytab_inter, QString::number( ScanCount ) );
         }

         const QString sql = QString( "INSERT INTO %1 (\"ScanCount\",\"ScanInterval\") VALUES (%2, %3) RETURNING \"ScanId\"" )
                                .arg( qrytab_inter )
                                .arg( QString::number( ScanCount ) )
                                .arg( QString::number( int( ScanInt ) ) );

         QString error;
         if ( !insertReturning( sql, InterScanIds[i][j], error ) )
            return fail( Insert, qrytab_inter, error );
      }
   }

   // Cell INSERT: every stage, the dummy one included, and every hole
   const QString         qrytab_cell = "\"" + schname + "\".\"CellParameters\"";
   QVector<QVector<int>> CellIds( nstages_size );
   for ( int i = 0; i < nstages_size; ++i )
      CellIds[i].fill( 0, ncells );

   for ( int i = 0; i < nstages_size; i++ )
   {
      for ( int j = 0; j < ncells; j++ )
      {
         const QString cell_pos = QString::number( j + 1 );
         // The last hole is the counterbalance; one channel would be sector 1
         const int     cellsect    = ( j != ncells - 1 ) ? ( AbsRadialPath[i][j] ? 1 : 2 ) : 99;
         const QString cell_sector = QString::number( cellsect );

         // Solution and channel description
         QString solname = "\'Cell " + QString::number( j + 1 );
         for ( int ii = 0; ii < rpSolut.nschan; ii++ )
         {
            const QString channel_cell = rpSolut.chsols[ii].channel;
            QString       solution     = rpSolut.chsols[ii].ch_comment;
            solution.replace( "'", "" );

            if ( channel_cell.startsWith( QString::number( j + 1 ) ) )
            {
               if ( channel_cell.contains( "sample" ) )
                  solname += ": A: " + solution + "; ";

               if ( channel_cell.contains( "reference" ) )
                  solname += "B: " + solution;
            }
         }
         solname += "\'";

         const QString abs_scanid   = QString::number( AbsScanIds[i][j] );
         const QString inter_scanid = QString::number( InterScanIds[i][j] );
         QString       sql;

         if ( ( i == 0 && tem_delay_sec ) || ( !AbsScanIds[i][j] && !InterScanIds[i][j] ) )
         { // Dummy stage, or an active stage with no scans
            sql = QString( "INSERT INTO %1 (\"CellPosition\",\"CellSectors\",\"SampleName\") VALUES (%2, %3, %4) "
                           "RETURNING \"CellParamId\"" )
                     .arg( qrytab_cell )
                     .arg( cell_pos )
                     .arg( cell_sector )
                     .arg( solname );
         }
         else if ( AbsScanIds[i][j] && !InterScanIds[i][j] )
         {
            sql = QString( "INSERT INTO %1 (\"CellPosition\",\"CellSectors\",\"AbsorbanceScan\",\"AbsorbanceScanId\","
                           "\"SampleName\") VALUES (%2, %3, %4, %5, %6) RETURNING \"CellParamId\"" )
                     .arg( qrytab_cell )
                     .arg( cell_pos )
                     .arg( cell_sector )
                     .arg( "\'TRUE\'" )
                     .arg( abs_scanid )
                     .arg( solname );
         }
         else if ( !AbsScanIds[i][j] && InterScanIds[i][j] )
         {
            sql = QString( "INSERT INTO %1 (\"CellPosition\",\"CellSectors\",\"InterferenceScan\",\"InterferenceScanId\","
                           "\"SampleName\") VALUES (%2, %3, %4, %5, %6) RETURNING \"CellParamId\"" )
                     .arg( qrytab_cell )
                     .arg( cell_pos )
                     .arg( cell_sector )
                     .arg( "\'TRUE\'" )
                     .arg( inter_scanid )
                     .arg( solname );
         }
         else
         {
            sql = QString( "INSERT INTO %1 (\"CellPosition\",\"CellSectors\",\"AbsorbanceScan\",\"AbsorbanceScanId\","
                           "\"InterferenceScan\",\"InterferenceScanId\",\"SampleName\") VALUES (%2, %3, %4, %5, %6, %7, %8) "
                           "RETURNING \"CellParamId\"" )
                     .arg( qrytab_cell )
                     .arg( cell_pos )
                     .arg( cell_sector )
                     .arg( "\'TRUE\'" )
                     .arg( abs_scanid )
                     .arg( "\'TRUE\'" )
                     .arg( inter_scanid )
                     .arg( solname );
         }

         QString error;
         if ( !insertReturning( sql, CellIds[i][j], error ) )
            return fail( Insert, qrytab_cell, error );
      }
   }

   // Centrifuge run profile INSERT
   const QString qrytab_fuge = "\"" + schname + "\".\"CentrifugeRunProfile\"";
   QString       cellids     = "\'{";
   QString       stagedur    = "\'{";
   QString       stagestart  = "\'{";
   QString       stagerpm    = "\'{";
   QString       stageaccl   = "\'{";
   for ( int i = 0; i < nstages_size; i++ )
   {
      cellids += "{";
      for ( int j = 0; j < ncells; j++ )
      {
         cellids += QString::number( CellIds[i][j] );
         if ( j != ncells - 1 )
            cellids += ",";
      }
      cellids += "}";

      stagedur += QString::number( 0 );   // always 0
      stageaccl += QString::number( 0 );

      if ( i == 0 && tem_delay_sec )
      { // Dummy stage: the equilibration delay at no speed
         stagestart += QString::number( tem_delay_sec );
         stagerpm += QString::number( 0 );
      }
      else
      {
         const int curr = tem_delay_sec ? i - 1 : i;
         stagestart += QString::number( rpSpeed.ssteps[curr].delay_stage );
         stagerpm += QString::number( rpSpeed.ssteps[curr].speed );
      }

      if ( i != nstages_size - 1 )
      {
         cellids += ",";
         stagedur += ",";
         stagestart += ",";
         stagerpm += ",";
         stageaccl += ",";
      }
   }
   cellids += "}\'";
   stagedur += "}\'";
   stagestart += "}\'";
   stagerpm += "}\'";
   stageaccl += "}\'";

   const QString fuge_sql =
      QString( "INSERT INTO %1 (\"StageCellParameterIds\",\"StageDuration\",\"StageStart\",\"StageRPM\",\"Stages\","
               "\"SystemStatusInterval\",\"Temperature\",\"StageAccelRate\",\"HoldSpeedAfterFinal\") VALUES (%2, %3, %4, "
               "%5, %6, %7, %8, %9, %10) RETURNING \"FugeRunProfileId\"" )
         .arg( qrytab_fuge )
         .arg( cellids )
         .arg( stagedur )
         .arg( stagestart )
         .arg( stagerpm )
         .arg( QString::number( nstages_size ) )
         .arg( QString::number( 1 ) )
         .arg( QString::number( proto.temperature ) )
         .arg( stageaccl )
         .arg( "\'TRUE\'" );

   int     FugeProfileId = 0;
   QString error;
   if ( !insertReturning( fuge_sql, FugeProfileId, error ) )
      return fail( Insert, qrytab_fuge, error );

   // Experiment definition INSERT
   const QString qrytab_expdef = "\"" + schname + "\".\"ExperimentDefinition\"";
   const QString runname       = proto.runname;

   QString researcher_trimmed = proto.investigator.split( ':' ).value( 1 ).trimmed();
   researcher_trimmed.replace( QRegularExpression( "[^A-Za-z0-9_\\-, ]" ), "" );
   const QString researcher = "\'" + researcher_trimmed + "\'";

   const QString name         = "\'" + runname + "\'";
   QString       project_name = proto.project;
   project_name.replace( QRegularExpression( "[^A-Za-z0-9_-]" ), "_" );

   const QString exp_comments =
      "\'Run by " + researcher_trimmed + ": " + runname + " based on project " + project_name + "\'";

   const QString expdef_sql = QString( "INSERT INTO %1 (\"CellCount\",\"Comments\",\"FugeRunProfileId\",\"Name\","
                                       "\"Researcher\") VALUES (%2, %3, %4, %5, %6) RETURNING \"ExperimentId\"" )
                                 .arg( qrytab_expdef )
                                 .arg( QString::number( ncells ) )
                                 .arg( exp_comments )
                                 .arg( QString::number( FugeProfileId ) )
                                 .arg( name )
                                 .arg( researcher );

   int ExpDefId = 0;
   if ( !insertReturning( expdef_sql, ExpDefId, error ) )
      return fail( Insert, qrytab_expdef, error );

   // The details the run continues with
   QMap<QString, QString>& details = result.details;
   result.experimentId             = ExpDefId;
   details["experimentId"]         = QString::number( ExpDefId );
   details["experimentName"]       = runname;
   details["protocolName"]         = proto.protoname;

   int nwavl_tot = 0;
   for ( int kk = 0; kk < rpRange.nranges; kk++ )
      nwavl_tot += rpRange.chrngs[kk].wvlens.count();

   const QString n_if = QString::number( int( ncells_interference / 2 ) );
   if ( ncells_interference && !nwavl_tot )
   { // Interference only
      details["CellChNumber"] = n_if;
      details["TripleNumber"] = QString::number( 1 * int( ncells_interference / 2 ) );
   }
   else if ( !ncells_interference && nwavl_tot )
   { // Absorbance only
      details["CellChNumber"] = QString::number( nchannels_uvvis );
      details["TripleNumber"] = QString::number( nwavl_tot );
   }
   else if ( ncells_interference && nwavl_tot )
   { // Both
      details["CellChNumber"] = QString( "IP:" ) + n_if + QString( ",RI:" ) + QString::number( nchannels_uvvis );
      details["TripleNumber"] = QString( "IP:" ) + QString::number( 1 * int( ncells_interference / 2 ) ) + QString( ",RI:" ) +
                                QString::number( nwavl_tot );
   }

   details["duration"]     = QString::number( Total_duration );
   details["invID_passed"] = proto.investigator.split( ":" )[0];
   details["correctRadii"] = QString( "YES" );
   details["expAborted"]   = QString( "NO" );
   details["label"]        = proto.exp_label;
   details["gmpRun"]       = input.usmode ? "NO" : "YES";
   details["aprofileguid"] = proto.protoGUID;
   details["OptimaName"]   = proto.rpRotor.instrname;
   details["operatorID"]   = QString::number( proto.rpRotor.operID );

   if ( input.abdeMode )
      details["expType"] = "ABDE";
   else if ( input.velmwlMode )
      details["expType"] = "VELOCITY-MWL";
   else
      details["expType"] = "VELOCITY";

   return result;
}
