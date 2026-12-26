//! \file scratch_db_fixture.h
// A live-test fixture: a scratch database made by the root CLI from the us3_sql checkout.
// Needs US3_TEST_DB_HOST, US3_TEST_DB_ROOT_PASSWORD and US3_TEST_SQL_DIR; skips without them.
#ifndef SCRATCH_DB_FIXTURE_H
#define SCRATCH_DB_FIXTURE_H

#include <gtest/gtest.h>

#include "us_db2.h"

#include <QProcess>
#include <QUuid>

#ifndef NO_DB
class ScratchDbFixture : public ::testing::Test
{
   protected:
      //! The scratch database name starts with this.
      virtual QString prefix() const = 0;
      //! Inserts the rows the test needs once the schema is loaded.
      virtual void    seed()
      {
      }
      //! Opens the test's connections once the rows exist.
      virtual void connect()
      {
      }
      //! Called before the scratch database is dropped.
      virtual void beforeDrop()
      {
      }

      void SetUp() override
      {
         host   = qEnvironmentVariable( "US3_TEST_DB_HOST" );
         rootPw = qEnvironmentVariable( "US3_TEST_DB_ROOT_PASSWORD" );
         sqlDir = qEnvironmentVariable( "US3_TEST_SQL_DIR" );
         mysql  = qEnvironmentVariable( "US3_TEST_MYSQL", "mysql" );
         if ( host.isEmpty() || rootPw.isEmpty() || sqlDir.isEmpty() )
         {
            GTEST_SKIP() << "US3_TEST_DB_HOST, US3_TEST_DB_ROOT_PASSWORD and US3_TEST_SQL_DIR not set";
         }

         dbName = prefix() + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 );
         ASSERT_TRUE( run( "", "CREATE DATABASE `" + dbName + "`" ) );
         created = true;
         ASSERT_TRUE( load( "us3.sql", "SET FOREIGN_KEY_CHECKS=0" ) );
         ASSERT_TRUE( load( "us3_procedures.sql" ) );
         ASSERT_TRUE( load( "us3_counter_reset.sql" ) );
         ASSERT_TRUE( load( "us3_row_version_triggers.sql" ) );

         seed();
         if ( HasFatalFailure() )
         {
            return;
         }
         connect();
      }

      void TearDown() override
      {
         beforeDrop();
         if ( created )
         {
            run( "", "DROP DATABASE IF EXISTS `" + dbName + "`" );
         }
      }

      bool run( const QString& database, const QString& sql )
      {
         QStringList   args    = mysql.split( ' ', Qt::SkipEmptyParts );
         const QString program = args.takeFirst();
         args << "-h" << host.section( ':', 0, 0 ) << "-P" << host.section( ':', 1, 1 ) << "-uroot" << ( "-p" + rootPw )
              << "--skip-ssl-verify-server-cert";
         if ( !database.isEmpty() )
         {
            args << database;
         }
         args << "-e" << sql;
         QProcess p;
         p.start( program, args );
         p.waitForFinished( 120000 );
         if ( p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0 )
         {
            ADD_FAILURE() << p.readAllStandardError().toStdString();
            return false;
         }
         return true;
      }

      bool load( const QString& file, const QString& init = QString() )
      {
         QStringList   args    = mysql.split( ' ', Qt::SkipEmptyParts );
         const QString program = args.takeFirst();
         args << "-h" << host.section( ':', 0, 0 ) << "-P" << host.section( ':', 1, 1 ) << "-uroot" << ( "-p" + rootPw )
              << "--skip-ssl-verify-server-cert";
         if ( !init.isEmpty() )
         {
            args << ( "--init-command=" + init );
         }
         args << dbName;
         QProcess p;
         p.setWorkingDirectory( sqlDir );
         p.setStandardInputFile( sqlDir + "/" + file );
         p.start( program, args );
         p.waitForFinished( 300000 );
         if ( p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0 )
         {
            ADD_FAILURE() << file.toStdString() << ": " << p.readAllStandardError().toStdString();
            return false;
         }
         return true;
      }

      QString scalar( const QString& sql )
      {
         db.rawQuery( sql );
         return db.next() ? db.value( 0 ).toString() : QString( "<no row>" );
      }

      US_DB2  db;
      QString host, rootPw, sqlDir, mysql, dbName;
      bool    created = false;
};
#endif
#endif
