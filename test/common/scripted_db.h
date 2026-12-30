//! \file scripted_db.h
// A database for tests that answers each query from a script.
#ifndef SCRIPTED_DB_H
#define SCRIPTED_DB_H

#include <QFile>
#include <QHash>
#include <QStringList>
#include <QVariant>
#include <QVector>

#include "ius_db_provider.h"
#include "us_db2.h"

// What the database holds: rows by query, and files by download.
struct Script
{
      using Rows = QVector<QVector<QVariant>>;

      QHash<QString, Rows>       rows;  // "procedure" or "procedure argument"
      QHash<QString, QByteArray> files; // "procedure id"
      QStringList                queries;
};

class ScriptedDb : public IUS_DB2
{
   public:
      explicit ScriptedDb( Script& script ) : script( script )
      {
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
         current.clear();
         row    = -1;
         status = NOROWS;
      }
      void query( const QStringList& query ) override
      {
         const QString all = query.join( ' ' );
         script.queries << all;
         current = script.rows.contains( all ) ? script.rows[all] : script.rows.value( query.value( 0 ) );
         row     = -1;
         status  = current.isEmpty() ? NOROWS : OK;
      }
      int statusQuery( const QString& ) override
      {
         return OK;
      }
      int statusQuery( const QStringList& ) override
      {
         return OK;
      }
      bool next() override
      {
         return ++row < current.size();
      }
      QVariant value( unsigned index ) override
      {
         return row >= 0 && row < current.size() ? current[row].value( int( index ) ) : QVariant();
      }
      bool isConnected() override
      {
         return true;
      }
      QString lastError() override
      {
         return QString();
      }
      int lastErrno() override
      {
         return status;
      }
      int lastServerErrno() // not in every version of the interface
      {
         return 0;
      }
      int lastInsertID() override
      {
         return -1;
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
      int writeBlobToDB( const QString&, const QString&, int ) override
      {
         return DBERROR;
      }
      int readBlobFromDB( const QString& path, const QString& procedure, int id ) override
      {
         const QString key = QString( "%1 %2" ).arg( procedure ).arg( id );
         if ( !script.files.contains( key ) )
         {
            return DBERROR;
         }
         QFile file( path );
         return file.open( QIODevice::WriteOnly ) && file.write( script.files[key] ) >= 0 ? OK : DBERROR;
      }
      void rawQuery( const QString& ) override
      {
      }
      int functionQuery( const QStringList& ) override
      {
         return OK;
      }
      int numRows() override
      {
         return int( current.size() );
      }
      QString lastDebug() override
      {
         return QString();
      }
      unsigned long mysqlEscapeString( QByteArray& to, QByteArray& from, unsigned long length ) override
      {
         to = from.left( int( length ) );
         return static_cast<unsigned long>( to.size() );
      }

   private:
      Script&      script;
      Script::Rows current;
      int          row    = -1;
      int          status = OK;
};

class ScriptedProvider : public IUS_DBProvider
{
   public:
      explicit ScriptedProvider( Script& script ) : script( script )
      {
      }
      std::unique_ptr<IUS_DB2> open() override
      {
         return std::unique_ptr<IUS_DB2>( new ScriptedDb( script ) );
      }

   private:
      Script& script;
};

#endif
