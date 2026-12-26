// The importer's fetch of an Optima artifact stored in the LIMS database, from a fake source.

#include "support/scripted_db.h"
#include "us_optima_artifact.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QTemporaryDir>

namespace
{
QString sha( const QByteArray& b )
{
   return QString::fromLatin1( QCryptographicHash::hash( b, QCryptographicHash::Sha256 ).toHex() );
}

const QString kRun      = "Mock-Respond-T01-LNP-UV1-12121432-run10";
const QString kIdentity = "optima:1:105:10";
const int     kAutoflow = 31;

// Lists and serves files; the listing is taken before any file is altered or removed
class FakeSource : public US_OptimaArtifact::Source
{
   public:
      QList<US_OptimaArtifact::FileEntry> listed;
      QMap<QString, QByteArray>           files;
      US_OptimaArtifact::Record           record;
      bool                                refuse{ false };
      QStringList                         requests;
      QString                             reference;

      FakeSource()
      {
         files[kRun + ".RI.2.A.280.auc"]  = QByteArray( 4000, 'a' );
         files[kRun + ".RI.2.B.280.auc"]  = QByteArray( 4000, 'b' );
         files[kRun + ".time_state.tmst"] = QByteArray( 1000, 't' );
         files[kRun + ".time_state.xml"]  = "<xml/>";
         QJsonArray manifest_files;
         for ( auto it = files.cbegin(); it != files.cend(); ++it )
         {
            listed << US_OptimaArtifact::FileEntry{ it.key(), it.value().size(), sha( it.value() ) };
            manifest_files << QJsonObject{ { "name", it.key() }, { "bytes", it.value().size() }, { "sha256", sha( it.value() ) } };
         }
         setManifest( QJsonObject{ { "format", "uslims-optima-artifact" },
                                   { "version", 1 },
                                   { "run_name", kRun },
                                   { "missing_triples", QJsonArray() },
                                   { "files", manifest_files } } );
      }

      void setManifest( const QJsonObject& manifest )
      {
         record.outcome        = "OK";
         record.autoflowID     = kAutoflow;
         record.manifest       = QJsonDocument( manifest ).toJson( QJsonDocument::Compact );
         record.manifestSha256 = sha( record.manifest );
         reference             = "optima-artifact://1/105/10/" + record.manifestSha256 + "/" + kRun;
      }

      bool artifact( const QString& identity, US_OptimaArtifact::Record& out, QString& ) override
      {
         requests << "artifact " + identity;
         out = record;
         return true;
      }

      bool list( int autoflowID, QList<US_OptimaArtifact::FileEntry>& out, QString& manifestSha256, QString& error ) override
      {
         requests << QString( "list %1" ).arg( autoflowID );
         manifestSha256 = record.manifestSha256;
         if ( refuse )
         {
            error = "NOT_PERMITTED";
            return false;
         }
         out = listed;
         return true;
      }

      bool content( int, const QString& name, QByteArray& body, QString& error ) override
      {
         requests << name;
         if ( !files.contains( name ) )
         {
            error = "NOT_FOUND";
            return false;
         }
         body = files.value( name );
         return true;
      }
};

bool emptyDir( const QString& path )
{
   return QDir( path ).entryList( QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden ).isEmpty();
}
} // namespace

TEST( US_OptimaArtifact, ParsesOnlyTheReferenceFormat )
{
   US_OptimaArtifact::Reference ref;
   const QString                digest = QString( 64, 'a' );
   ASSERT_TRUE( US_OptimaArtifact::parse( "optima-artifact://1/105/10/" + digest + "/run_1", ref ) );
   EXPECT_EQ( ref.instrumentID, 1 );
   EXPECT_EQ( ref.experimentID, 105 );
   EXPECT_EQ( ref.nativeRunID, 10 );
   EXPECT_EQ( ref.manifestSha256, digest );
   EXPECT_EQ( ref.runID, "run_1" );
   EXPECT_EQ( US_OptimaArtifact::identity( ref ), "optima:1:105:10" );

   EXPECT_TRUE( US_OptimaArtifact::isReference( "optima-artifact://x" ) );
   EXPECT_FALSE( US_OptimaArtifact::isReference( "/home/u/ultrascan/imports/run10" ) );
   EXPECT_FALSE( US_OptimaArtifact::parse( "optima-artifact://lims-a/1/105/10/" + digest + "/r", ref ) );
   EXPECT_FALSE( US_OptimaArtifact::parse( "optima-artifact://01/105/10/" + digest + "/r", ref ) );
   EXPECT_FALSE( US_OptimaArtifact::parse( "optima-artifact://2147483648/105/10/" + digest + "/r", ref ) );
   EXPECT_FALSE( US_OptimaArtifact::parse( "optima-artifact://1/105/10/" + digest.toUpper() + "/r", ref ) );
   EXPECT_FALSE( US_OptimaArtifact::parse( "optima-artifact://1/105/10/" + digest + "/r/", ref ) );
   EXPECT_FALSE( US_OptimaArtifact::parse( "optima-artifact://1/105/10/" + digest + "/a.b", ref ) );
}

TEST( US_OptimaArtifact, FetchPlacesVerifiedFilesUnderTheRunID )
{
   QTemporaryDir root;
   FakeSource    source;
   const auto    result = US_OptimaArtifact::fetch( source.reference, kAutoflow, source, root.path() );
   ASSERT_TRUE( result.ok ) << result.error.toStdString();
   EXPECT_EQ( result.directory, QDir( root.path() ).absoluteFilePath( kRun ) );
   EXPECT_EQ( QDir( result.directory ).entryList( QDir::Files, QDir::Name ), QStringList( source.files.keys() ) );
   QFile tmst( result.directory + "/" + kRun + ".time_state.tmst" );
   ASSERT_TRUE( tmst.open( QIODevice::ReadOnly ) );
   EXPECT_EQ( tmst.readAll(), source.files.value( kRun + ".time_state.tmst" ) );
   // No staging directory is left
   EXPECT_EQ( QDir( root.path() ).entryList( QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden ), QStringList( kRun ) );

   // A second fetch uses the files already there
   source.requests.clear();
   EXPECT_TRUE( US_OptimaArtifact::fetch( source.reference, kAutoflow, source, root.path() ).ok );
   EXPECT_EQ( source.requests, QStringList( { "artifact optima:1:105:10", "list 31" } ) );
}

TEST( US_OptimaArtifact, RefusedListWritesNothing )
{
   QTemporaryDir root;
   FakeSource    source;
   source.refuse     = true;
   const auto result = US_OptimaArtifact::fetch( source.reference, kAutoflow, source, root.path() );
   EXPECT_FALSE( result.ok );
   EXPECT_EQ( result.error, "NOT_PERMITTED" );
   EXPECT_TRUE( emptyDir( root.path() ) );
}

TEST( US_OptimaArtifact, MissingFileLeavesNothing )
{
   QTemporaryDir root;
   FakeSource    source;
   source.files.remove( kRun + ".time_state.xml" );
   const auto result = US_OptimaArtifact::fetch( source.reference, kAutoflow, source, root.path() );
   EXPECT_FALSE( result.ok );
   EXPECT_TRUE( result.error.contains( "NOT_FOUND" ) ) << result.error.toStdString();
   EXPECT_TRUE( emptyDir( root.path() ) );
}

TEST( US_OptimaArtifact, BadChecksumIsRefused )
{
   QTemporaryDir root;
   FakeSource    source;
   source.files[kRun + ".RI.2.A.280.auc"][10] = 'x';
   const auto result = US_OptimaArtifact::fetch( source.reference, kAutoflow, source, root.path() );
   EXPECT_FALSE( result.ok );
   EXPECT_TRUE( result.error.contains( "does not match" ) ) << result.error.toStdString();
   EXPECT_TRUE( emptyDir( root.path() ) );
}

TEST( US_OptimaArtifact, ArtifactRecordMustMatchTheRunAndReference )
{
   QTemporaryDir root;
   {
      FakeSource source;
      source.record.outcome = "NOT_PERMITTED";
      const auto result     = US_OptimaArtifact::fetch( source.reference, kAutoflow, source, root.path() );
      EXPECT_FALSE( result.ok );
      EXPECT_TRUE( result.error.contains( "NOT_PERMITTED" ) );
   }
   {
      FakeSource source;
      EXPECT_FALSE( US_OptimaArtifact::fetch( source.reference, kAutoflow + 1, source, root.path() ).ok );
   }
   {
      FakeSource source;
      source.record.manifest += " ";
      const auto result = US_OptimaArtifact::fetch( source.reference, kAutoflow, source, root.path() );
      EXPECT_FALSE( result.ok );
      EXPECT_TRUE( result.error.contains( "reference digest" ) );
   }
   {
      FakeSource source;
      source.listed.removeLast();
      const auto result = US_OptimaArtifact::fetch( source.reference, kAutoflow, source, root.path() );
      EXPECT_FALSE( result.ok );
      EXPECT_TRUE( result.error.contains( "not the manifest's files" ) );
   }
   EXPECT_TRUE( emptyDir( root.path() ) );
}

TEST( US_OptimaArtifact, UnsafeOrForeignManifestsAreRefused )
{
   QTemporaryDir root;
   FakeSource    source;
   source.setManifest( QJsonObject{ { "format", "uslims-optima-artifact" },
                                    { "version", 1 },
                                    { "run_name", kRun },
                                    { "files", QJsonArray{ QJsonObject{ { "name", "../x" }, { "bytes", 1 }, { "sha256", QString( 64, 'a' ) } } } } } );
   auto result = US_OptimaArtifact::fetch( source.reference, kAutoflow, source, root.path() );
   EXPECT_FALSE( result.ok );
   EXPECT_TRUE( result.error.contains( "invalid file entry" ) );

   source.setManifest( QJsonObject{ { "format", "uslims-optima-artifact" }, { "version", 1 }, { "run_name", "other-run9" } } );
   result = US_OptimaArtifact::fetch( source.reference, kAutoflow, source, root.path() );
   EXPECT_FALSE( result.ok );
   EXPECT_TRUE( result.error.contains( "other-run9" ) );
   EXPECT_TRUE( emptyDir( root.path() ) );
}

TEST( US_OptimaArtifact, DbSourceCallsTheProceduresAsThePerson )
{
   scripted_db::Script s;
   // The procedures return one result set each, read with resultQuery
   EXPECT_CALL( s.db, query( ::testing::A<const QStringList&>() ) ).Times( 0 );
   QVariantList        got;
   for ( int i = 0; i < 17; ++i )
      got << QVariant();
   got[0]  = "OK";
   got[7]  = 31;
   got[13] = QByteArray( "{}" );
   got[14] = QString( 64, 'b' );
   s.rows["optima_artifact_get"]                       = { got };
   s.rows[US_OptimaArtifact::DbSource::kListProcedure] = {
      { "OK", "", 4, QString( 64, 'b' ), 1, "r.time_state.xml", 6, QString( 64, 'a' ), 2 } };
   // Each read of the script answers the same chunk, so two chunks give it twice
   s.rows[US_OptimaArtifact::DbSource::kFileProcedure] = {
      { "OK", "", "r.time_state.xml", 0, 2, 6, QString( 64, 'a' ), QByteArray( "<\0/", 3 ) } };
   US_OptimaArtifact::DbSource         source( &s.db );
   US_OptimaArtifact::Record           record;
   QList<US_OptimaArtifact::FileEntry> files;
   QString                             error;
   ASSERT_TRUE( source.artifact( kIdentity, record, error ) );
   EXPECT_EQ( record.outcome, "OK" );
   EXPECT_EQ( record.autoflowID, 31 );
   EXPECT_EQ( record.manifest, "{}" );
   EXPECT_EQ( record.manifestSha256, QString( 64, 'b' ) );
   EXPECT_EQ( s.call( "optima_artifact_get" ), QStringList( { "optima_artifact_get", kIdentity, IUS_DB2::nullArgument() } ) );
   QString manifestSha;
   ASSERT_TRUE( source.list( 31, files, manifestSha, error ) );
   ASSERT_EQ( files.size(), 1 );
   EXPECT_EQ( files[0].name, "r.time_state.xml" );
   EXPECT_EQ( files[0].bytes, 6 );
   EXPECT_EQ( manifestSha, QString( 64, 'b' ) );
   EXPECT_EQ( s.call( US_OptimaArtifact::DbSource::kListProcedure ), QStringList( { US_OptimaArtifact::DbSource::kListProcedure, "31" } ) );

   QByteArray body;
   ASSERT_TRUE( source.content( 31, "r.time_state.xml", body, error ) );
   EXPECT_EQ( body, QByteArray( "<\0/<\0/", 6 ) );
   EXPECT_EQ( s.names().count( US_OptimaArtifact::DbSource::kFileProcedure ), 2 );
   EXPECT_EQ( s.sent.last(), QStringList( { US_OptimaArtifact::DbSource::kFileProcedure, "31", "r.time_state.xml", "1" } ) );

   // A refusal is a row with its outcome
   s.rows[US_OptimaArtifact::DbSource::kListProcedure] = { { "NOT_PERMITTED", "not yours" } };
   EXPECT_FALSE( source.list( 31, files, manifestSha, error ) );
   EXPECT_TRUE( error.contains( "NOT_PERMITTED" ) );

   s.failing << US_OptimaArtifact::DbSource::kListProcedure;
   EXPECT_FALSE( source.list( 31, files, manifestSha, error ) );
   EXPECT_TRUE( error.contains( "database said no" ) );
}
