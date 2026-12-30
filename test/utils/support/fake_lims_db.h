//! \file fake_lims_db.h
#ifndef FAKE_LIMS_DB_H
#define FAKE_LIMS_DB_H

#include "ius_db2.h"
#include <functional>

//! Scripted procedure results for read-path tests; it does not check permissions.
class FakeLimsDb : public IUS_DB2
{
   public:
      struct Result
      {
            int                 status = IUS_DB2::OK;
            QList<QVariantList> rows;
      };

      typedef std::function<Result( const QStringList& )> Procedure;

      QMap<QString, Procedure>                            procedures; //!< by procedure name
      QMap<QString, int>                                  counts;     //!< function results by name
      QList<QStringList>                                  calls;      //!< every procedure call, in order

      int                                                 callCount( const QString& name ) const
      {
         int n = 0;
         for ( const QStringList& c : calls )
         {
            if ( c.value( 0 ) == name )
            {
               n++;
            }
         }
         return n;
      }

      void query( const QStringList& args ) override
      {
         calls << args;
         result = Result();
         row    = -1;

         if ( procedures.contains( args.value( 0 ) ) )
         {
            result = procedures[args.value( 0 )]( args );
         }
         else
         {
            result.status = IUS_DB2::NOROWS;
         }

         errNo = result.status;
      }

      bool next() override
      {
         return ++row < result.rows.size();
      }

      QVariant value( unsigned index ) override
      {
         return result.rows.value( row ).value( static_cast<int>( index ) );
      }

      int functionQuery( const QStringList& args ) override
      {
         calls << args;
         return counts.value( args.value( 0 ), 0 );
      }

      bool isConnected() override
      {
         return true;
      }
      int lastErrno() override
      {
         return errNo;
      }
      QString lastError() override
      {
         return QString();
      }

      bool connect( const QString&, QString& ) override
      {
         return true;
      }
      bool connect( const QString&, const QString&, const QString&, const QString&, QString& ) override
      {
         return true;
      }
      bool transactionActive() const override
      {
         return false;
      }
      bool beginTransaction( QString& ) override
      {
         return true;
      }
      bool commitTransaction( QString& ) override
      {
         return true;
      }
      bool rollbackTransaction( QString& ) override
      {
         return true;
      }
      void query( const QString& ) override
      {
      }
      int statusQuery( const QString& ) override
      {
         return IUS_DB2::OK;
      }
      int statusQuery( const QStringList& ) override
      {
         return IUS_DB2::OK;
      }
      int lastInsertID() override
      {
         return 0;
      }
      bool test_db_connection( const QString&, const QString&, const QString&, const QString&, QString& ) override
      {
         return true;
      }
      bool test_secure_connection( const QString&,
                                   const QString&,
                                   const QString&,
                                   const QString&,
                                   const QString&,
                                   const QString&,
                                   QString& ) override
      {
         return true;
      }
      int writeBlobToDB( const QString&, const QString&, const int ) override
      {
         return IUS_DB2::OK;
      }
      int readBlobFromDB( const QString& filename, const QString& procedure, const int tableID ) override
      {
         blobCalls << QStringList{ filename, procedure, QString::number( tableID ) };
         if ( blobStatus != IUS_DB2::OK )
         {
            return blobStatus;
         }
         QFile f( filename );
         if ( !f.open( QIODevice::WriteOnly ) )
         {
            return IUS_DB2::DBERROR;
         }
         f.write( blobData.value( procedure + ":" + QString::number( tableID ) ) );
         return IUS_DB2::OK;
      }
      void rawQuery( const QString& ) override
      {
      }
      int numRows() override
      {
         return result.rows.size();
      }
      QString lastDebug() override
      {
         return QString();
      }
      unsigned long mysqlEscapeString( QByteArray&, QByteArray&, unsigned long ) override
      {
         return 0;
      }

      QList<QStringList>        blobCalls; //!< blob reads: file, procedure, id
      QMap<QString, QByteArray> blobData;  //!< "procedure:id" to bytes
      int                       blobStatus = IUS_DB2::OK;

   private:
      Result result;
      int    row   = -1;
      int    errNo = IUS_DB2::OK;
};

#endif
