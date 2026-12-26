// The importer's fetch of a published Optima artifact through the LIMS procedures, against a scratch database.
// The environment is described in support/scratch_db_fixture.h.

#include <gtest/gtest.h>

#include "support/scratch_db_fixture.h"

#include "us_optima_artifact.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

namespace
{
#ifndef NO_DB
const QString kPersonGuid = "00000000-0000-4000-8000-000000000002";
const QString kPersonPw   = "operator-pw";
const QString kRun        = "T10-ART-run1";
const int     kAutoflow   = 31;

QString       sha( const QByteArray& b )
{
   return QString::fromLatin1( QCryptographicHash::hash( b, QCryptographicHash::Sha256 ).toHex() );
}

class UsOptimaArtifactLive : public ScratchDbFixture
{
   protected:
      QString prefix() const override { return "us3_oart_"; }

      void seed() override
      {
         // Binary chunks with NUL bytes, the second file in two chunks
         auc = QByteArray( "AUC\0\x01\x02", 6 ) + QByteArray( 3000, '\0' ) + QByteArray( "end", 3 );
         xml = "<time_state/>";
         QJsonArray files{ QJsonObject{ { "name", kRun + ".RI.2.A.280.auc" }, { "bytes", auc.size() }, { "sha256", sha( auc ) } },
                           QJsonObject{ { "name", kRun + ".time_state.xml" }, { "bytes", xml.size() }, { "sha256", sha( xml ) } } };
         manifest  = QJsonDocument( QJsonObject{ { "format", "uslims-optima-artifact" },
                                                 { "version", 1 },
                                                 { "run_name", kRun },
                                                 { "missing_triples", QJsonArray() },
                                                 { "files", files } } )
                       .toJson( QJsonDocument::Compact );
         reference = "optima-artifact://1/105/10/" + sha( manifest ) + "/" + kRun;
         const QString af = QString::number( kAutoflow );
         ASSERT_TRUE( run( dbName,
                           "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, "
                           "gmpReviewerRole, userNamePAM ) VALUES ( 2, '" + kPersonGuid + "', 'a', 'b', 'a@example.org', MD5( '" +
                              kPersonPw + "' ), 1, 2, 'NONE', 'a' );"
                              "INSERT INTO autoflow ( ID, runName, status, invID, operatorID, dataPath, gmpRun ) VALUES ( " + af + ", '" +
                              kRun + "', 'EDITING', 2, 2, '" + reference + "', 'YES' );"
                              "INSERT INTO optimaArtifact ( artifactID, importIdentity, operationID, bindingID, instrumentID, autoflowID, "
                              "nativeExperimentID, nativeRunID, protocolRevision, inputSHA256, converterVersion, manifest, manifestSHA256, "
                              "dataPath, publishedBy, publishedAt ) VALUES ( 4, 'optima:1:105:10', '11111111-2222-4333-8444-555555555555', 1, 1, " +
                              af + ", 105, 10, 1, '" + QString( 64, 'c' ) + "', 'test', UNHEX( '" + manifest.toHex() + "' ), '" + sha( manifest ) +
                              "', '" + reference + "', 2, UTC_TIMESTAMP() );"
                              "INSERT INTO optimaArtifactFile VALUES ( 4, 0, '" + kRun + ".RI.2.A.280.auc', " + QString::number( auc.size() ) +
                              ", '" + sha( auc ) + "', 2 ), ( 4, 1, '" + kRun + ".time_state.xml', " + QString::number( xml.size() ) + ", '" +
                              sha( xml ) + "', 1 );"
                              "INSERT INTO optimaArtifactChunk VALUES ( 4, 0, 0, UNHEX( '" + auc.left( 1000 ).toHex() + "' ) ), ( 4, 0, 1, UNHEX( '" +
                              auc.mid( 1000 ).toHex() + "' ) ), ( 4, 1, 0, UNHEX( '" + xml.toHex() + "' ) )" ) );
      }

      void connect() override
      {
         QString error;
         ASSERT_TRUE( db.connectAuthenticated( host, dbName, "root", rootPw, kPersonGuid, kPersonPw, error ) ) << error.toStdString();
      }

      QByteArray auc, xml, manifest;
      QString    reference;
};

TEST_F( UsOptimaArtifactLive, FetchesAPublishedArtifactWithBinaryChunks )
{
   US_OptimaArtifact::DbSource source( &db );
   US_OptimaArtifact::Record   record;
   QString                     error;
   ASSERT_TRUE( source.artifact( "optima:1:105:10", record, error ) ) << error.toStdString();
   EXPECT_EQ( record.outcome, "OK" );
   EXPECT_EQ( record.autoflowID, kAutoflow );
   EXPECT_EQ( record.manifest, manifest );

   QList<US_OptimaArtifact::FileEntry> files;
   QString                             manifestSha;
   ASSERT_TRUE( source.list( kAutoflow, files, manifestSha, error ) ) << error.toStdString();
   ASSERT_EQ( files.size(), 2 );
   EXPECT_EQ( files[0].bytes, auc.size() );
   EXPECT_EQ( manifestSha, sha( manifest ) );

   QByteArray body;
   ASSERT_TRUE( source.content( kAutoflow, kRun + ".RI.2.A.280.auc", body, error ) ) << error.toStdString();
   EXPECT_EQ( body, auc );

   QTemporaryDir root;
   const auto    result = US_OptimaArtifact::fetch( reference, kAutoflow, source, root.path() );
   ASSERT_TRUE( result.ok ) << result.error.toStdString();
   QFile f( QDir( result.directory ).filePath( kRun + ".RI.2.A.280.auc" ) );
   ASSERT_TRUE( f.open( QIODevice::ReadOnly ) );
   EXPECT_EQ( f.readAll(), auc );
}
#endif
} // namespace
