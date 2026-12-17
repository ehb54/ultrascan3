//! \file us_data_inventory.cpp
#include "us_data_inventory.h"
#include "us_model.h"
#include "us_noise.h"
#include "us_util.h"

namespace
{
const int kMaxQueriedRecords = 200; // above this, bulk procedures replace per-record queries

bool      queryOk( IUS_DB2* db, const QString& what, QString& error )
{
   int status = db->lastErrno();

   if ( status == IUS_DB2::OK || status == IUS_DB2::NOROWS )
   {
      return true;
   }

   error = QObject::tr( "%1 failed (status %2)" ).arg( what ).arg( status );
   return false;
}

bool refuse( QString& error )
{
   error = QObject::tr( "The requested data are not available." );
   return false;
}
}

bool US_DataInventory::runIDs( IUS_DB2*                    db,
                               const US_DataAccess::Actor& actor,
                               int                         investigatorID,
                               QStringList&                runIDs,
                               QString&                    error )
{
   runIDs.clear();
   error.clear();

   if ( !IUS_DB2::requireConnected( db, "run list", error ) )
   {
      return false;
   }

   if ( !US_DataAccess::mayList( actor, investigatorID ) )
   {
      return refuse( error );
   }

   QStringList query;
   query << "get_experiment_desc" << QString::number( investigatorID );
   db->query( query );

   if ( !queryOk( db, "run list", error ) )
   {
      return false;
   }

   while ( db->next() )
   {
      QString runID = db->value( 1 ).toString();

      if ( !runIDs.contains( runID ) )
      {
         runIDs << runID;
      }
   }

   return true;
}

bool US_DataInventory::triples( IUS_DB2*                    db,
                                const US_DataAccess::Actor& actor,
                                int                         investigatorID,
                                const QString&              runID,
                                QStringList&                triples,
                                QString&                    error )
{
   triples.clear();
   error.clear();

   if ( !IUS_DB2::requireConnected( db, "triple list", error ) )
   {
      return false;
   }

   if ( !US_DataAccess::mayList( actor, investigatorID ) )
   {
      return refuse( error );
   }

   QStringList query;
   query << "get_experiment_info_by_runID" << runID << QString::number( investigatorID );
   db->query( query );

   if ( !queryOk( db, "triple list", error ) )
   {
      return false;
   }

   if ( !db->next() )
   {
      return true; // no such run for this investigator
   }

   QString expID = db->value( 1 ).toString();

   query.clear();
   query << "get_rawDataIDs" << expID;
   db->query( query );

   if ( !queryOk( db, "triple list", error ) )
   {
      return false;
   }

   while ( db->next() )
   {
      QString fname = db->value( 2 ).toString().section( "/", -1, -1 );
      QString rrID  = fname.section( ".", 0, 0 );

      if ( rrID == runID )
      {
         QString triple = fname.section( ".", -4, -2 );

         if ( !triples.contains( triple ) )
         {
            triples << triple;
         }
      }
   }

   triples.sort();
   return true;
}

bool US_DataInventory::scan( IUS_DB2*                    db,
                             const US_DataAccess::Actor& actor,
                             int                         investigatorID,
                             const QString&              runFilter,
                             const QString&              tripleFilter,
                             QVector<Record>&            out,
                             QString&                    error,
                             const Progress&             progress )
{
   out.clear();
   error.clear();

   if ( !IUS_DB2::requireConnected( db, "data inventory", error ) )
   {
      return false;
   }

   if ( !US_DataAccess::mayList( actor, investigatorID ) )
   {
      return refuse( error );
   }

   auto status = [&]( const QString& text )
   {
      if ( progress.status )
      {
         progress.status( text );
      }
   };
   auto stepTo = [&]( int maximum, int value )
   {
      if ( progress.step )
      {
         progress.step( maximum, value );
      }
   };

   const int              max_qrec = kMaxQueriedRecords;
   const QString          inv      = QString::number( investigatorID );
   QStringList            rawIDs;
   QStringList            edtIDs;
   QStringList            modIDs;
   QStringList            noiIDs;
   QStringList            modDescs;
   QStringList            query;
   QMap<QString, int>     edtMap;
   QMap<QString, QString> rawGUIDs;
   QString                dmyGUID = "00000000-0000-0000-0000-000000000000";
   QString                recID;
   QString                rawGUID;
   QString                contents;
   Record                 rec;
   int                    irecID;
   int                    istep = 0;
   int                    nstep = 1;

   stepTo( nstep, istep );
   status( QObject::tr( "Reading DataBase Data..." ) );

   rawIDs.clear();
   edtIDs.clear();
   modIDs.clear();
   noiIDs.clear();
   bool    rfilt = ( !runFilter.isEmpty() && runFilter != "ALL" );
   bool    tfilt = ( !tripleFilter.isEmpty() && tripleFilter != "ALL" );

   QString expID;
   QString expGUID;
   int     nraws = 0;
   int     nedts = 0;
   int     nmods = 0;
   int     nnois = 0;

   if ( rfilt )
   { // Count records when run/triple filtering
      query.clear();
      query << "get_experiment_info_by_runID" << runFilter << inv;
      db->query( query );
      if ( !queryOk( db, "data inventory", error ) )
      {
         out.clear();
         return false;
      }
      if ( !db->next() )
      {
         stepTo( 1, 1 );
         return true; // no such run for this investigator
      }
      expID   = db->value( 1 ).toString();
      expGUID = db->value( 2 ).toString();

      query.clear();
      query << "count_rawData_by_experiment" << expID;
      nraws = db->functionQuery( query );
      rawIDs.reserve( nraws );

      query.clear();
      query << "get_rawDataIDs" << expID;
      db->query( query );
      if ( !queryOk( db, "data inventory", error ) )
      {
         out.clear();
         return false;
      }
      nraws = 0;
      while ( db->next() )
      {
         QString rawID    = db->value( 0 ).toString();
         QString filename = db->value( 2 ).toString().replace( "\\", "/" );
         QString filebase = filename.section( "/", -1, -1 );
         QString triple   = filebase.section( ".", -4, -2 );
         if ( tfilt && triple != tripleFilter )
         {
            continue;
         }
         rawIDs << rawID;
         nraws++;
      }

      if ( nraws < max_qrec )
      {
         for ( int ii = 0; ii < nraws; ii++ )
         {
            QString rawID = rawIDs[ii];
            query.clear();
            query << "get_editedDataIDs" << rawID;
            db->query( query );
            if ( !queryOk( db, "data inventory", error ) )
            {
               out.clear();
               return false;
            }
            while ( db->next() )
            {
               QString edtID    = db->value( 0 ).toString();
               QString filename = db->value( 2 ).toString().replace( "\\", "/" );
               QString filebase = filename.section( "/", -1, -1 );
               QString triple   = filebase.section( ".", -4, -2 );
               if ( tfilt && triple != tripleFilter )
               {
                  continue;
               }
               edtIDs << edtID;
               nedts++;
            }
         }
      }

      else
      {
         query.clear();
         query << "all_editedDataIDs" << inv;
         db->query( query );
         if ( !queryOk( db, "data inventory", error ) )
         {
            out.clear();
            return false;
         }
         while ( db->next() )
         {
            QString edtID   = db->value( 0 ).toString();
            QString expIDed = db->value( 4 ).toString();
            if ( expIDed != expID )
            {
               continue;
            }
            QString filename = db->value( 2 ).toString().replace( "\\", "/" );
            QString filebase = filename.section( "/", -1, -1 );
            QString triple   = filebase.section( ".", -4, -2 );
            if ( tfilt && triple != tripleFilter )
            {
               continue;
            }
            edtIDs << edtID;
            nedts++;
         }
      }

      if ( nedts < max_qrec )
      {
         for ( int ii = 0; ii < nedts; ii++ )
         {
            QString edtID = edtIDs[ii];
            query.clear();
            query << "get_model_desc_by_editID" << inv << edtID;
            db->query( query );
            if ( !queryOk( db, "data inventory", error ) )
            {
               out.clear();
               return false;
            }
            while ( db->next() )
            {
               QString modID = db->value( 0 ).toString();
               modIDs << modID;
               nmods++;
            }
            query.clear();
            query << "get_noise_desc_by_editID" << inv << edtID;
            db->query( query );
            if ( !queryOk( db, "data inventory", error ) )
            {
               out.clear();
               return false;
            }
            while ( db->next() )
            {
               QString noiID = db->value( 0 ).toString();
               noiIDs << noiID;
               nnois++;
            }
         }
      }

      else
      {
         query.clear();
         query << "get_model_desc" << inv;
         db->query( query );
         if ( !queryOk( db, "data inventory", error ) )
         {
            out.clear();
            return false;
         }
         while ( db->next() )
         {
            QString modID = db->value( 0 ).toString();
            QString edtID = db->value( 6 ).toString();
            if ( edtIDs.contains( edtID ) )
            {
               modIDs << modID;
               nmods++;
            }
         }
         query.clear();
         query << "get_noise_desc" << inv;
         db->query( query );
         if ( !queryOk( db, "data inventory", error ) )
         {
            out.clear();
            return false;
         }
         while ( db->next() )
         {
            QString noiID = db->value( 0 ).toString();
            QString edtID = db->value( 2 ).toString();
            if ( edtIDs.contains( edtID ) )
            {
               noiIDs << noiID;
               nnois++;
            }
         }
      }
   }

   else
   { // Count records when not run/triple filtering
      query.clear();
      query << "count_rawData" << inv;
      nraws = db->functionQuery( query );

      query.clear();
      query << "count_editedData" << inv;
      nedts = db->functionQuery( query );

      query.clear();
      query << "count_models" << inv;
      nmods = db->functionQuery( query );

      query.clear();
      query << "count_noise" << inv;
      nnois = db->functionQuery( query );
   }

   nstep     = nraws + nedts + nmods + nnois;
   int incre = nraws + nedts;
   incre     = qMax( incre, 1 );
   incre     = ( nmods + nnois + incre - 1 ) / ( incre * 4 );
   incre     = qMax( incre, 1 );
   nstep += ( nraws + nedts ) * ( incre - 1 );
   nstep = qMax( nstep, 1 );
   istep = 0;
   stepTo( nstep, istep );

   if ( !rfilt )
   {
      rawIDs.reserve( nraws );
      edtIDs.reserve( nedts );
      modIDs.reserve( nmods );
      noiIDs.reserve( nnois );
   }

   modDescs.reserve( nmods );

   status( QObject::tr( "Reading Raws" ) );
   int  nqry    = rfilt ? rawIDs.size() : qMin( nraws, 1 );
   bool rfilt_q = rfilt && ( nqry < max_qrec );
   nqry         = rfilt_q ? nqry : qMin( nraws, 1 );

   for ( int jq = 0; jq < nqry; jq++ )
   {
      QString rawID;
      query.clear();
      if ( rfilt_q )
      {
         rawID = rawIDs[jq];
         query << "get_rawData" << rawID;
      }
      else
      {
         query << "all_rawDataIDs" << inv;
      }
      db->query( query );
      if ( !queryOk( db, "data inventory", error ) )
      {
         out.clear();
         return false;
      }

      while ( db->next() )
      { // Read Raw records
         recID            = db->value( 0 ).toString();
         QString label    = db->value( 1 ).toString();
         QString filename = db->value( 2 ).toString().replace( "\\", "/" );
         QString filebase = filename.section( "/", -1, -1 );
         QString runID    = filebase.section( ".", 0, 0 );
         QString triple   = filebase.section( ".", -4, -2 );

         if ( rfilt && runID != runFilter )
         {
            continue;
         }
         if ( tfilt && triple != tripleFilter )
         {
            continue;
         }

         QString experID;
         QString date;
         QString cksum;
         QString recsize;
         QString comment;

         if ( rfilt_q )
         {
            recID   = rawID;
            experID = db->value( 4 ).toString();
            date    = US_Util::toUTCDatetimeText( db->value( 7 ).toDateTime().toString( Qt::ISODate ), true );
            cksum   = db->value( 8 ).toString();
            recsize = db->value( 9 ).toString();
            rawGUID = db->value( 0 ).toString();
            comment = db->value( 3 ).toString();
         }

         else
         {
            experID = db->value( 3 ).toString();
            date    = US_Util::toUTCDatetimeText( db->value( 5 ).toDateTime().toString( Qt::ISODate ), true );
            cksum   = db->value( 6 ).toString();
            recsize = db->value( 7 ).toString();
            rawGUID = db->value( 9 ).toString();
            comment = db->value( 10 ).toString();
            expGUID = db->value( 11 ).toString();
         }

         rawGUIDs[recID] = rawGUID;
         irecID          = recID.toInt();
         QString subType = "";
         contents        = cksum + " " + recsize;

         if ( comment.isEmpty() )
         {
            comment = filename.section( ".", 0, -2 );
         }

         if ( !label.contains( "." ) )
         {
            label = filename.section( ".", 0, -2 );
         }

         if ( !rfilt )
         {
            rawIDs << recID;
         }


         rec.recordID    = irecID;
         rec.recType     = 1;
         rec.subType     = subType;
         rec.dataGUID    = rawGUID.simplified();
         rec.parentGUID  = expGUID.simplified();
         rec.parentID    = experID.toInt();
         rec.filename    = filename;
         rec.contents    = contents;
         rec.label       = label;
         rec.description = comment;
         rec.lastmodDate = date;

         if ( rec.dataGUID.length() != 36 || rec.dataGUID == dmyGUID )
         {
            rec.dataGUID = US_Util::new_guid();
         }

         rec.parentGUID = rec.parentGUID.length() == 36 ? rec.parentGUID : dmyGUID;

         out << rec;
         istep += incre;
         stepTo( nstep, istep );
      }
   }

   int kraw = rawIDs.size();
   if ( rfilt && kraw == 1 )
   {
      nstep /= qMax( nraws, 1 );
      stepTo( nstep, istep );
   }
   status( QObject::tr( "Reading Edits" ) );
   nqry    = rfilt ? edtIDs.size() : qMin( nedts, 1 );
   rfilt_q = rfilt && ( nqry < max_qrec );
   nqry    = rfilt_q ? nqry : qMin( nedts, 1 );

   for ( int jq = 0; jq < nqry; jq++ )
   {
      QString edtID;
      query.clear();
      if ( rfilt_q )
      {
         edtID = edtIDs[jq];
         query << "get_editedData" << edtID;
      }
      else
      {
         query << "all_editedDataIDs" << inv;
      }
      db->query( query );
      if ( !queryOk( db, "data inventory", error ) )
      {
         out.clear();
         return false;
      }

      while ( db->next() )
      { // Read Edit records
         QString label;
         QString filename;
         QString filebase;
         QString runID;
         QString triple;
         QString experID;
         QString date;
         QString cksum;
         QString recsize;
         QString comment;
         QString rawID;
         QString editGUID;

         if ( rfilt_q )
         {
            recID    = edtID;
            rawID    = db->value( 0 ).toString();
            editGUID = db->value( 1 ).toString();
            label    = db->value( 2 ).toString();
            filename = db->value( 3 ).toString().replace( "\\", "/" );
            filebase = filename.section( "/", -1, -1 );
            date     = US_Util::toUTCDatetimeText( db->value( 5 ).toDateTime().toString( Qt::ISODate ), true );
            comment  = db->value( 4 ).toString();
            cksum    = db->value( 6 ).toString();
            recsize  = db->value( 7 ).toString();
            runID    = filebase.section( ".", 0, 0 );
            triple   = filebase.section( ".", -4, -2 );
            if ( runID != runFilter )
            {
               continue;
            }
            if ( tfilt && triple != tripleFilter )
            {
               continue;
            }
         }
         else
         {
            recID    = db->value( 0 ).toString();
            label    = db->value( 1 ).toString();
            filename = db->value( 2 ).toString().replace( "\\", "/" );
            filebase = filename.section( "/", -1, -1 );
            rawID    = db->value( 3 ).toString();
            expID    = db->value( 4 ).toString();
            date     = US_Util::toUTCDatetimeText( db->value( 5 ).toDateTime().toString( Qt::ISODate ), true );
            cksum    = db->value( 6 ).toString();
            recsize  = db->value( 7 ).toString();
            editGUID = db->value( 9 ).toString();
            comment  = "";
            runID    = filebase.section( ".", 0, 0 );
            triple   = filebase.section( ".", -4, -2 );
            if ( rfilt && runID != runFilter )
            {
               continue;
            }
            if ( tfilt && triple != tripleFilter )
            {
               continue;
            }
         }

         irecID  = recID.toInt();
         rawGUID = rawGUIDs[rawID];

         if ( !rfilt )
         {
            edtIDs << recID;
         }

         QString subType = filebase.section( ".", 2, 2 );
         contents        = cksum + " " + recsize;

         rec.recordID    = irecID;
         rec.recType     = 2;
         rec.subType     = subType;
         rec.dataGUID    = editGUID.simplified();
         rec.parentGUID  = rawGUID.simplified();
         rec.parentID    = rawID.toInt();
         rec.filename    = filename;
         rec.contents    = contents;
         rec.description = ( comment.isEmpty() ) ? filebase.section( ".", 0, 2 ) : comment;
         rec.label       = rec.description;
         rec.lastmodDate = date;

         if ( rec.dataGUID.length() != 36 || rec.dataGUID == dmyGUID )
         {
            rec.dataGUID = US_Util::new_guid();
         }

         rec.parentGUID       = rec.parentGUID.simplified().length() == 36 ? rec.parentGUID.simplified() : dmyGUID;
         edtMap[rec.dataGUID] = rec.recordID; // save edit ID for GUID

         out << rec;
         istep += incre;
         stepTo( nstep, istep );
      }
   }

   const int   _M_LARGE_ = 65000; // Model large size indicating CUSTOMGRID
   QStringList tmodels;
   QList<int>  tmodnxs;
   status( QObject::tr( "Reading Models" ) );
   stepTo( nstep, istep );
   nqry    = rfilt ? edtIDs.size() : 1;
   rfilt_q = rfilt && ( nqry < max_qrec );
   nqry    = rfilt_q ? nqry : qMin( nedts, 1 );

   for ( int jq = 0; jq < nqry; jq++ )
   {
      query.clear();

      if ( rfilt_q )
      {
         query << "get_model_desc_by_editID" << inv << edtIDs[jq];
      }
      else
      {
         query << "get_model_desc" << inv;
      }

      db->query( query );
      if ( !queryOk( db, "data inventory", error ) )
      {
         out.clear();
         return false;
      }

      while ( db->next() )
      { // get model information from DB
         recID          = db->value( 0 ).toString();
         QString editID = db->value( 6 ).toString();
         if ( rfilt )
         {
            if ( !edtIDs.contains( editID ) )
            {
               continue;
            }
         }
         else
         {
            modIDs << recID;
         }

         irecID            = recID.toInt();
         QString modelGUID = db->value( 1 ).toString();
         QString descript  = db->value( 2 ).toString();
         modDescs << descript;

         if ( descript.length() == 80 )
         { // Truncated description?  save for later testing/replacement
            tmodels << recID;
            tmodnxs << out.size();
         }

         QString editGUID = db->value( 5 ).toString();
         QString date     = US_Util::toUTCDatetimeText( db->value( 7 ).toDateTime().toString( Qt::ISODate ), true );
         QString cksum    = db->value( 8 ).toString();
         QString recsize  = db->value( 9 ).toString();
         QString label    = descript.section( ".", 0, -2 );

         if ( label.length() > 40 )
         {
            label = label.left( 13 ) + "..." + label.right( 24 );
         }

         QString subType = descript.section( ".", -2, -2 ).section( "_", 2, 2 );

         if ( descript.contains( "CustomGrid" ) || ( !descript.contains( "_mc" ) && recsize.toInt() > _M_LARGE_ ) )
         {
            subType = "CUSTOMGRID";
         }

         else if ( subType.isEmpty() )
         {
            subType = "MANUAL";
         }

         contents        = cksum + " " + recsize;
         rec.recordID    = irecID;
         rec.recType     = 3;
         rec.subType     = subType;
         rec.dataGUID    = modelGUID.simplified();
         rec.parentGUID  = editGUID;
         rec.parentID    = edtMap[editGUID];
         rec.filename    = "";
         rec.contents    = contents;
         rec.label       = label;
         rec.description = descript;
         rec.lastmodDate = date;

         if ( rec.dataGUID.length() != 36 || rec.dataGUID == dmyGUID )
         {
            rec.dataGUID = US_Util::new_guid();
         }

         rec.parentGUID = rec.parentGUID.simplified().length() == 36 ? rec.parentGUID.simplified() : dmyGUID;

         out << rec;
         stepTo( nstep, ++istep );
      }
   }

   QStringList tnoises;
   QList<int>  tnoinxs;
   status( QObject::tr( "Reading Noises" ) );

   for ( int jq = 0; jq < nqry; jq++ )
   {
      query.clear();

      if ( rfilt_q )
      {
         query << "get_noise_desc_by_editID" << inv << edtIDs[jq];
      }
      else
      {
         query << "get_noise_desc" << inv;
      }

      db->query( query );
      if ( !queryOk( db, "data inventory", error ) )
      {
         out.clear();
         return false;
      }

      while ( db->next() )
      { // Get noise information from DB
         recID          = db->value( 0 ).toString();
         irecID         = recID.toInt();
         QString editID = db->value( 2 ).toString();
         if ( rfilt )
         {
            if ( !edtIDs.contains( editID ) )
            {
               continue;
            }
         }
         else
         {
            noiIDs << recID;
         }

         QString noiseGUID = db->value( 1 ).toString();
         QString modelID   = db->value( 3 ).toString();
         QString noiseType = db->value( 4 ).toString();
         QString modelGUID = db->value( 5 ).toString();
         QString date      = US_Util::toUTCDatetimeText( db->value( 6 ).toDateTime().toString( Qt::ISODate ), true );
         QString cksum     = db->value( 7 ).toString();
         QString recsize   = db->value( 8 ).toString();
         QString descript  = db->value( 9 ).toString();

         if ( descript.isEmpty() || descript.length() == 80 )
         {
            int jmod = modIDs.indexOf( modelID );
            if ( jmod >= 0 )
            {
               descript = modDescs.at( jmod );

               if ( descript.length() == 80 )
               { // Truncated description?  Save for later review/replace
                  tnoises << recID;
                  tnoinxs << out.size();
               }

               descript = descript.replace( ".model", "." + noiseType );
            }
         }

         contents      = cksum + " " + recsize;
         QString label = descript.section( ".", 0, -2 );

         if ( label.length() > 40 )
         {
            label = label.left( 13 ) + "..." + label.right( 24 );
         }

         rec.recordID    = irecID;
         rec.recType     = 4;
         rec.subType     = ( noiseType == "ti_noise" ) ? "TI" : "RI";
         rec.dataGUID    = noiseGUID.simplified();
         rec.parentGUID  = modelGUID.simplified();
         rec.parentID    = modelID.toInt();
         rec.filename    = "";
         rec.contents    = contents;
         rec.label       = label;
         rec.description = descript;
         rec.lastmodDate = date;

         if ( rec.dataGUID.length() != 36 || rec.dataGUID == dmyGUID )
         {
            rec.dataGUID = US_Util::new_guid();
         }

         rec.parentGUID = rec.parentGUID.simplified().length() == 36 ? rec.parentGUID.simplified() : dmyGUID;

         out << rec;
         stepTo( nstep, ++istep );
      }
   }

   for ( int ii = 0; ii < tmodels.size(); ii++ )
   { // Change truncated model descriptions
      recID    = tmodels[ii];
      int jdsc = tmodnxs[ii];
      rec      = out.at( jdsc );
      US_Model model1;
      if ( model1.load( recID, db ) != IUS_DB2::OK )
      {
         continue;
      }
      QString descript = model1.description;
      QString label    = descript.section( ".", 0, -2 );

      if ( label.length() > 40 )
      {
         label = label.left( 13 ) + "..." + label.right( 24 );
      }

      rec.description = descript;
      rec.label       = label;
      out.replace( jdsc, rec );
   }

   for ( int ii = 0; ii < tnoises.size(); ii++ )
   { // Change truncated noise descriptions
      recID    = tnoises[ii];
      int jdsc = tnoinxs[ii];
      rec      = out.at( jdsc );
      US_Noise noise1;
      if ( noise1.load( recID, db ) != IUS_DB2::OK )
      {
         continue;
      }
      QString descript = noise1.description;
      QString label    = descript.section( ".", 0, -2 );

      if ( label.length() > 40 )
      {
         label = label.left( 13 ) + "..." + label.right( 24 );
      }

      rec.description = descript;
      rec.label       = label;
      out.replace( jdsc, rec );
   }

   stepTo( nstep, nstep );
   status( QObject::tr( "Database Review Complete" ) );
   return true;
}
