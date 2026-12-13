//! \file test_oc_feed_writer.cpp
//! Feed files: layout, permissions, appends, the atomic head and removal of earlier epochs.
#include "oc_feed_writer.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <gtest/gtest.h>

using namespace US_OptimaConnector;

namespace
{
   QStringList lines( const QString& path )
   {
      QFile f( path );
      if ( !f.open( QIODevice::ReadOnly ) )
         return QStringList();
      return QString::fromUtf8( f.readAll() ).split( '\n', Qt::SkipEmptyParts );
   }
}

TEST( FeedWriter, LayoutAndAppends )
{
   QTemporaryDir dir;
   FeedWriter    w( dir.filePath( "feed" ) );
   QString       err;
   ASSERT_TRUE( w.startEpoch( 9, "9-77-1000-1", err ) ) << err.toStdString();
   ASSERT_TRUE( w.writeRadius( 9, "9-77-1000-1", "RI", "2/A/280", { 5.8, 5.9 }, err ) );
   ASSERT_TRUE( w.appendScans( 9, "9-77-1000-1", "RI", "2/A/280", { QJsonObject{ { "seq", 1 } } }, err ) );
   ASSERT_TRUE( w.appendScans( 9, "9-77-1000-1", "RI", "2/A/280", { QJsonObject{ { "seq", 2 } } }, err ) );
   ASSERT_TRUE( w.appendSystem( 9, "9-77-1000-1", { QJsonObject{ { "seq", 1 } } }, err ) );

   const QString epoch = dir.filePath( "feed/9/9-77-1000-1" );
   EXPECT_EQ( lines( epoch + "/scans/RI/2.A.280.jsonl" ).size(), 2 );
   EXPECT_EQ( lines( epoch + "/system.jsonl" ).size(), 1 );
   QFile radius( epoch + "/radius/RI/2.A.280.json" );
   ASSERT_TRUE( radius.open( QIODevice::ReadOnly ) );
   EXPECT_EQ( QJsonDocument::fromJson( radius.readAll() ).object().value( "radius" ).toArray().size(), 2 );

   const QFile::Permissions p = QFile::permissions( epoch + "/system.jsonl" );
   EXPECT_FALSE( p & QFile::ReadOther );
   EXPECT_TRUE( p & QFile::ReadGroup );
   EXPECT_FALSE( QFile::permissions( epoch ) & QFile::ExeOther );
}

TEST( FeedWriter, HeadReplacesEarlierEpochs )
{
   QTemporaryDir dir;
   FeedWriter    w( dir.filePath( "feed" ) );
   QString       err;
   w.startEpoch( 9, "e1", err );
   w.writeHead( 9, QJsonObject{ { "epoch", "e1" } }, err );
   EXPECT_TRUE( QDir( dir.filePath( "feed/9/e1" ) ).exists() );
   w.startEpoch( 9, "e2", err );
   ASSERT_TRUE( w.writeHead( 9, QJsonObject{ { "epoch", "e2" } }, err ) );
   EXPECT_FALSE( QDir( dir.filePath( "feed/9/e1" ) ).exists() );
   EXPECT_TRUE( QDir( dir.filePath( "feed/9/e2" ) ).exists() );
   QFile head( dir.filePath( "feed/9/head.json" ) );
   ASSERT_TRUE( head.open( QIODevice::ReadOnly ) );
   EXPECT_EQ( QJsonDocument::fromJson( head.readAll() ).object().value( "epoch" ).toString(), "e2" );
}

TEST( FeedWriter, UnsafeNamesAreRefused )
{
   QTemporaryDir dir;
   FeedWriter    w( dir.filePath( "feed" ) );
   QString       err;
   EXPECT_FALSE( w.startEpoch( 9, "../x", err ) );
   EXPECT_FALSE( w.startEpoch( 9, "..", err ) );
   w.startEpoch( 9, "e1", err );
   EXPECT_FALSE( w.appendScans( 9, "e1", "../RI", "2/A/280", { QJsonObject() }, err ) );
   EXPECT_FALSE( QFile::exists( dir.filePath( "feed/9/RI" ) ) );
}
