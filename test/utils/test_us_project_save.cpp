//! \file test_us_project_save.cpp
// Typed NULL in the authenticated routine builder, and the atomic project save payload.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_db2.h"
#include "us_project.h"

#include <QJsonDocument>
#include <QJsonObject>

using ::testing::_;
using ::testing::Matcher;
using ::testing::Return;
using ::testing::StrictMock;

namespace
{
const QString kProject = "aaaaaaaa-1111-2222-3333-444444444444";
const QString kPerson  = "11111111-2222-3333-4444-555555555555";

QString call( const QStringList& arguments )
{
   return US_DB2::composeQuery( "CALL", arguments, kPerson, "pw" );
}

US_Project makeProject()
{
   US_Project p;
   p.projectGUID      = kProject;
   p.goals            = "goals";
   p.molecules        = "molecules";
   p.purity           = "95%";
   p.expense          = "expense";
   p.bufferComponents = "buffers";
   p.saltInformation  = "salt";
   p.AUC_questions    = "questions";
   p.expDesign        = "design";
   p.notes            = "notes";
   p.projectDesc      = "Lysozyme study";
   p.status           = "designed";
   return p;
}

QJsonObject parse( const QString& json )
{
   return QJsonDocument::fromJson( json.toUtf8() ).object();
}

Matcher<const QStringList&> anyArgs()
{
   return Matcher<const QStringList&>( _ );
}
} // namespace

TEST( UsDb2TypedNull, StringArgumentsComposeByteForByte )
{
   EXPECT_EQ( call( QStringList() << "p" << "a" << "b" ).toStdString(),
              "CALL p('11111111-2222-3333-4444-555555555555', 'pw', 'a', 'b')" );
   EXPECT_EQ( call( QStringList() << "p" << "O'Brien" << "C:\\x" ).toStdString(),
              "CALL p('11111111-2222-3333-4444-555555555555', 'pw', 'O\\'Brien', 'C:\\\\x')" );
}

TEST( UsDb2TypedNull, TheMarkerEmitsUnquotedNullAndTheWordStaysAString )
{
   EXPECT_EQ( call( QStringList() << "p" << "1" << IUS_DB2::nullArgument() << "x" ).toStdString(),
              "CALL p('11111111-2222-3333-4444-555555555555', 'pw', '1', NULL, 'x')" );
   EXPECT_EQ( call( QStringList() << "p" << "NULL" << QString( "" ) ).toStdString(),
              "CALL p('11111111-2222-3333-4444-555555555555', 'pw', 'NULL', '')" );
   EXPECT_FALSE( IUS_DB2::isNullArgument( IUS_DB2::nullArgument() + "x" ) );
}

TEST( UsProjectSavePayload, ACreateCarriesEveryField )
{
   US_Project  p       = makeProject();
   bool        changed = false;
   QString     error;
   const QJsonObject o = parse( p.buildSavePayload( 7, nullptr, changed, error ) );

   EXPECT_TRUE( changed );
   EXPECT_EQ( o["intent"].toString().toStdString(), "create" );
   EXPECT_EQ( o["owner_id"].toInt(), 7 );
   EXPECT_EQ( o["project_guid"].toString(), kProject );
   EXPECT_EQ( o.size(), 4 );
   const QJsonObject f = o["fields"].toObject();
   EXPECT_EQ( f.size(), 11 );
   EXPECT_EQ( f["goals"].toString().toStdString(), "goals" );
   EXPECT_EQ( f["buffer_components"].toString().toStdString(), "buffers" );
   EXPECT_EQ( f["salt_information"].toString().toStdString(), "salt" );
   EXPECT_EQ( f["auc_questions"].toString().toStdString(), "questions" );
   EXPECT_EQ( f["exp_design"].toString().toStdString(), "design" );
   EXPECT_EQ( f["description"].toString().toStdString(), "Lysozyme study" );
   EXPECT_EQ( f["status"].toString().toStdString(), "designed" );
}

TEST( UsProjectSavePayload, AnEmptyFieldIsSentAsEmptyText )
{
   US_Project p = makeProject();
   p.molecules.clear();
   bool    changed = false;
   QString error;
   const QJsonObject f = parse( p.buildSavePayload( 7, nullptr, changed, error ) )["fields"].toObject();
   ASSERT_TRUE( f.contains( "molecules" ) );
   EXPECT_TRUE( f["molecules"].isString() );
   EXPECT_TRUE( f["molecules"].toString().isEmpty() );
}

TEST( UsProjectSavePayload, AnEditSendsOnlyChangedFields )
{
   const US_Project stored = makeProject();
   US_Project       p      = makeProject();
   p.goals  = "new goals";
   p.status = "paid";
   bool    changed = false;
   QString error;
   const QJsonObject o = parse( p.buildSavePayload( 7, &stored, changed, error ) );

   EXPECT_TRUE( changed );
   EXPECT_EQ( o["intent"].toString().toStdString(), "edit" );
   const QJsonObject f = o["fields"].toObject();
   EXPECT_EQ( f.size(), 2 );
   EXPECT_EQ( f["goals"].toString().toStdString(), "new goals" );
   EXPECT_EQ( f["status"].toString().toStdString(), "paid" );
}

TEST( UsProjectSavePayload, AnEditThatChangesNothingHasNoPayload )
{
   const US_Project stored = makeProject();
   const US_Project p      = makeProject();
   bool    changed = true;
   QString error;
   EXPECT_TRUE( p.buildSavePayload( 7, &stored, changed, error ).isEmpty() );
   EXPECT_FALSE( changed );
   EXPECT_TRUE( error.isEmpty() );
}

TEST( UsProjectSavePayload, AProjectWithoutAGuidOrWithAnUnknownStatusIsNotSent )
{
   US_Project p = makeProject();
   bool       changed = false;
   QString    error;
   p.projectGUID.clear();
   EXPECT_TRUE( p.buildSavePayload( 7, nullptr, changed, error ).isEmpty() );
   EXPECT_FALSE( error.isEmpty() );

   p = makeProject();
   p.status = "done";
   error.clear();
   EXPECT_TRUE( p.buildSavePayload( 7, nullptr, changed, error ).isEmpty() );
   EXPECT_FALSE( error.isEmpty() );
}

TEST( UsProjectSavePayload, NonAsciiTextIsEscaped )
{
   US_Project p = makeProject();
   p.notes = QString::fromUtf8( "caf\xC3\xA9 \xF0\x9F\x98\x80\nsecond \"line\"" );
   bool    changed = false;
   QString error;
   const QString json = p.buildSavePayload( 7, nullptr, changed, error );
   for ( const QChar c : json )
   {
      EXPECT_LT( c.unicode(), 0x80 );
   }
   EXPECT_EQ( parse( json )["fields"].toObject()["notes"].toString(), p.notes );
}

TEST( UsProjectSaveAtomic, ACreateSendsSqlNullForTheRevisionAndReadsTheRow )
{
   StrictMock<US_DB2_Mock> db;
   US_Project              p = makeProject();

   QStringList sent;
   EXPECT_CALL( db, resultQuery( anyArgs() ) ).WillOnce( [&]( const QStringList& a ) { sent = a; } );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "SAVED" ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "12" ) ) );
   EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( kProject ) ) );
   EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "1" ) ) );

   const US_Project::SaveResult r = p.saveAtomic( &db, 7 );

   ASSERT_EQ( sent.size(), 5 );
   EXPECT_EQ( sent[0].toStdString(), "save_project" );
   EXPECT_EQ( sent[1].toStdString(), "1" );
   EXPECT_TRUE( IUS_DB2::isNullArgument( sent[3] ) );
   EXPECT_EQ( parse( sent[4] )["intent"].toString().toStdString(), "create" );
   EXPECT_EQ( r.outcome.toStdString(), "SAVED" );
   EXPECT_TRUE( r.stored() );
   EXPECT_EQ( r.projectID, 12 );
   EXPECT_EQ( p.projectID, 12 );
   EXPECT_EQ( r.revision, 1u );
}

TEST( UsProjectSaveAtomic, ACreateWithoutAGuidGetsOne )
{
   StrictMock<US_DB2_Mock> db;
   US_Project              p = makeProject();
   p.projectGUID.clear();

   QStringList sent;
   EXPECT_CALL( db, resultQuery( anyArgs() ) ).WillOnce( [&]( const QStringList& a ) { sent = a; } );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( false ) );

   const US_Project::SaveResult r = p.saveAtomic( &db, 7 );

   EXPECT_EQ( r.outcome.toStdString(), "NO_RESULT" );
   EXPECT_FALSE( p.projectGUID.isEmpty() );
   EXPECT_EQ( parse( sent[4] )["project_guid"].toString(), p.projectGUID );
}

TEST( UsProjectSaveAtomic, AnEditSendsTheExpectedRevisionAndReportsStale )
{
   StrictMock<US_DB2_Mock> db;
   const US_Project        stored = makeProject();
   US_Project              p      = makeProject();
   p.notes = "changed";

   QStringList sent;
   EXPECT_CALL( db, resultQuery( anyArgs() ) ).WillOnce( [&]( const QStringList& a ) { sent = a; } );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "STALE_REVISION" ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant() ) );
   EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant() ) );
   EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant() ) );

   const US_Project::SaveResult r = p.saveAtomic( &db, 7, &stored, 4 );

   EXPECT_EQ( sent[3].toStdString(), "4" );
   EXPECT_EQ( r.outcome.toStdString(), "STALE_REVISION" );
   EXPECT_FALSE( r.stored() );
   EXPECT_EQ( r.projectID, 0 );
   EXPECT_EQ( p.projectID, 0 );
}

TEST( UsProjectSaveAtomic, AnUnchangedEditIsNotSubmitted )
{
   StrictMock<US_DB2_Mock> db;
   const US_Project        stored = makeProject();
   US_Project              p      = makeProject();

   EXPECT_EQ( p.saveAtomic( &db, 7, &stored, 4 ).outcome.toStdString(), "UNCHANGED" );
}

TEST( UsProjectSaveAtomic, AStatementFailureIsReportedWithoutReadingARow )
{
   StrictMock<US_DB2_Mock> db;
   US_Project              p = makeProject();

   EXPECT_CALL( db, resultQuery( anyArgs() ) );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::DBERROR ) );
   EXPECT_CALL( db, lastError() ).WillRepeatedly( Return( QString( "gone" ) ) );

   const US_Project::SaveResult r = p.saveAtomic( &db, 7 );

   EXPECT_EQ( r.outcome.toStdString(), "DB_ERROR" );
   EXPECT_EQ( r.detail.toStdString(), "gone" );
}
