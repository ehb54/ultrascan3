//! \file test_us_analyte_save.cpp
// The atomic analyte save request and its call.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_analyte_save.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <cmath>
#include <functional>

using ::testing::_;
using ::testing::Matcher;
using ::testing::Return;
using ::testing::StrictMock;

namespace
{
const QString kGuid = "aaaaaaaa-1111-2222-3333-444444444444";

US_Analyte    protein()
{
   US_Analyte a;
   a.analyteGUID       = kGuid;
   a.type              = US_Analyte::PROTEIN;
   a.sequence          = "ACDEFGHIK";
   a.description       = "Lysozyme";
   a.vbar20            = 0.7273;
   a.mw                = 14300.5;
   a.grad_form         = false;
   a.extinction[280.0] = 37970.0;
   return a;
}

US_Analyte dna()
{
   US_Analyte a     = protein();
   a.type           = US_Analyte::DNA;
   a.doubleStranded = true;
   a._3prime        = true;
   a.sodium         = 0.5;
   a.extinction.clear();
   a.extinction[260.0] = 1.25e4;
   a.extinction[230.5] = 0.125;
   return a;
}

QJsonObject parse( const QString& json )
{
   return QJsonDocument::fromJson( json.toUtf8() ).object();
}

QJsonObject build( const US_Analyte& a, const US_Analyte* stored, bool* changed = nullptr )
{
   bool          c = false;
   QString       error;
   const QString json = US_AnalyteSave::buildPayload( a, 7, stored, c, error );
   EXPECT_TRUE( error.isEmpty() ) << error.toStdString();
   if ( changed != nullptr )
   {
      *changed = c;
   }
   return parse( json );
}

Matcher<const QStringList&> anyArgs()
{
   return Matcher<const QStringList&>( _ );
}
} // namespace

TEST( UsAnalyteSaveFormat, DecimalTextIsExactAndFinite )
{
   EXPECT_EQ( US_AnalyteSave::formatDecimal( 0.1 ).toStdString(), "0.1" );
   EXPECT_EQ( US_AnalyteSave::formatDecimal( 0 ).toStdString(), "0" );
   EXPECT_EQ( US_AnalyteSave::formatDecimal( -0.0 ).toStdString(), "0" );
   EXPECT_EQ( US_AnalyteSave::formatDecimal( -2.5 ).toStdString(), "-2.5" );
   EXPECT_EQ( US_AnalyteSave::formatDecimal( 14300.5 ).toStdString(), "14300.5" );
   EXPECT_EQ( US_AnalyteSave::formatDecimal( 1e-300 ).toStdString(), "1e-300" );
   EXPECT_TRUE( US_AnalyteSave::formatDecimal( std::nan( "" ) ).isEmpty() );
   EXPECT_TRUE( US_AnalyteSave::formatDecimal( INFINITY ).isEmpty() );
}

TEST( UsAnalyteSaveFormat, ExtinctionTextMatchesTheStoredProfile )
{
   EXPECT_EQ( US_AnalyteSave::formatExtinction( 280 ).toStdString(), "280" );
   EXPECT_EQ( US_AnalyteSave::formatExtinction( 230.5 ).toStdString(), "230.5" );
   EXPECT_EQ( US_AnalyteSave::formatExtinction( 12500 ).toStdString(), "12500" );
   EXPECT_EQ( US_AnalyteSave::formatExtinction( -2.5 ).toStdString(), "-2.5" );
}

TEST( UsAnalyteSaveFormat, TheSpectrumSummaryIsTheFirstPair )
{
   EXPECT_EQ( US_AnalyteSave::spectrumSummary( dna() ).toStdString(), "230.5/0.125" );
   EXPECT_TRUE( US_AnalyteSave::spectrumSummary( US_Analyte() ).isEmpty() );
   US_Analyte zero;
   zero.extinction[280.0] = 0.0;
   EXPECT_TRUE( US_AnalyteSave::spectrumSummary( zero ).isEmpty() );
   US_Analyte refraction;
   refraction.refraction[589.0] = 1.5;
   EXPECT_EQ( US_AnalyteSave::spectrumSummary( refraction ).toStdString(), "589/1.5" );
}

TEST( UsAnalyteSaveCheck, TheNewAnalytePanelRules )
{
   EXPECT_TRUE( US_AnalyteSave::checkValues( protein() ).isEmpty() );
   const auto refused = []( const std::function<void( US_Analyte& )>& change )
   {
      US_Analyte a = protein();
      change( a );
      return !US_AnalyteSave::checkValues( a ).isEmpty();
   };
   EXPECT_TRUE( refused( []( US_Analyte& a ) { a.vbar20 = 0.0; } ) );
   EXPECT_TRUE( refused( []( US_Analyte& a ) { a.vbar20 = 2.01; } ) );
   EXPECT_TRUE( refused( []( US_Analyte& a ) { a.mw = 0.0; } ) );
   EXPECT_TRUE( refused( []( US_Analyte& a ) { a.mw = std::nan( "" ); } ) );
   EXPECT_FALSE( refused( []( US_Analyte& a ) { a.vbar20 = 2.0; } ) );
   // The vbar range is checked for a protein only
   EXPECT_FALSE( refused(
      []( US_Analyte& a )
      {
         a.type   = US_Analyte::DNA;
         a.vbar20 = 5.0;
      } ) );
}

TEST( UsAnalyteSavePayload, ACreateOfAProteinCarriesTheDesktopColumns )
{
   bool              changed = false;
   const QJsonObject p       = build( protein(), nullptr, &changed );

   EXPECT_TRUE( changed );
   EXPECT_EQ( p["intent"].toString().toStdString(), "create" );
   EXPECT_EQ( p["owner_id"].toInt(), 7 );
   EXPECT_EQ( p["analyte_guid"].toString(), kGuid );
   EXPECT_EQ( p.keys().size(), 5 );
   const QJsonObject f = p["fields"].toObject();
   EXPECT_EQ( f.keys(),
              ( QStringList{ "description", "gradient_forming", "molecular_weight", "sequence", "spectrum", "type", "vbar" } ) );
   EXPECT_EQ( f["type"].toString().toStdString(), "Protein" );
   EXPECT_EQ( f["vbar"].toString().toStdString(), "0.7273" );
   EXPECT_TRUE( f["vbar"].isString() );
   EXPECT_EQ( f["molecular_weight"].toString().toStdString(), "14300.5" );
   EXPECT_EQ( f["spectrum"].toString().toStdString(), "280/37970" );
   EXPECT_EQ( f["gradient_forming"].toInt( -1 ), 0 );
   const QJsonArray ext = p["extinction"].toArray();
   ASSERT_EQ( ext.size(), 1 );
   EXPECT_EQ( ext[0].toObject()["wavelength"].toString().toStdString(), "280" );
   EXPECT_EQ( ext[0].toObject()["value"].toString().toStdString(), "37970" );
}

TEST( UsAnalyteSavePayload, ACreateOfANucleotideCarriesTheNucleotideColumnsAndASortedProfile )
{
   const QJsonObject p = build( dna(), nullptr );
   const QJsonObject f = p["fields"].toObject();
   EXPECT_EQ( f["type"].toString().toStdString(), "DNA" );
   EXPECT_EQ( f["double_stranded"].toInt( -1 ), 1 );
   EXPECT_EQ( f["complement"].toInt( -1 ), 0 );
   EXPECT_EQ( f["three_prime"].toInt( -1 ), 1 );
   EXPECT_EQ( f["five_prime"].toInt( -1 ), 0 );
   EXPECT_EQ( f["sodium"].toString().toStdString(), "0.5" );
   EXPECT_EQ( f["calcium"].toString().toStdString(), "0" );
   const QJsonArray ext = p["extinction"].toArray();
   ASSERT_EQ( ext.size(), 2 );
   EXPECT_EQ( ext[0].toObject()["wavelength"].toString().toStdString(), "230.5" );
   EXPECT_EQ( ext[1].toObject()["value"].toString().toStdString(), "12500" );
}

TEST( UsAnalyteSavePayload, AnAnalyteWithoutAProfileSendsNull )
{
   US_Analyte a = protein();
   a.extinction.clear();
   const QJsonObject p = build( a, nullptr );
   EXPECT_TRUE( p["extinction"].isNull() );
   EXPECT_TRUE( p["fields"].toObject()["spectrum"].toString().isEmpty() );
   EXPECT_TRUE( p["fields"].toObject().contains( "spectrum" ) );
}

TEST( UsAnalyteSavePayload, AnEditSendsOnlyWhatChanged )
{
   const US_Analyte stored   = protein();
   US_Analyte       a        = protein();
   a.description             = "Lysozyme, hen egg";
   bool              changed = false;
   const QJsonObject p       = build( a, &stored, &changed );

   EXPECT_TRUE( changed );
   EXPECT_EQ( p["intent"].toString().toStdString(), "edit" );
   EXPECT_EQ( p["fields"].toObject().keys(), QStringList( "description" ) );
   EXPECT_TRUE( p["extinction"].isNull() );
}

TEST( UsAnalyteSavePayload, AStoredFloatReadBackIsUntouched )
{
   US_Analyte stored   = protein();
   stored.vbar20       = static_cast<double>( 0.7273f ); // as a FLOAT column reads back
   stored.mw           = static_cast<double>( 14300.5f );
   US_Analyte a        = protein();
   a.sequence          = "ACDE";
   const QJsonObject p = build( a, &stored );
   EXPECT_EQ( p["fields"].toObject().keys(), QStringList( "sequence" ) );
}

TEST( UsAnalyteSavePayload, ChangedSpectrumReplacesTheWholeProfile )
{
   const US_Analyte stored = dna();
   US_Analyte       a      = dna();
   a.extinction[280.0]     = 3.0;
   const QJsonObject p     = build( a, &stored );
   EXPECT_EQ( p["extinction"].toArray().size(), 3 );
   EXPECT_EQ( p["fields"].toObject().keys(), QStringList() );
}

TEST( UsAnalyteSavePayload, ANucleotideEditSendsOnlyTheChangedNucleotideColumns )
{
   const US_Analyte stored = dna();
   US_Analyte       a      = dna();
   a.complement            = true;
   a.potassium             = 0.25;
   const QJsonObject f     = build( a, &stored )["fields"].toObject();
   EXPECT_EQ( f.keys(), ( QStringList{ "complement", "potassium" } ) );
}

TEST( UsAnalyteSavePayload, ProteinsAndOthersCarryNoNucleotideColumns )
{
   US_Analyte a        = protein();
   a.doubleStranded    = true;
   a.sodium            = 2.0;
   const QJsonObject f = build( a, nullptr )["fields"].toObject();
   EXPECT_FALSE( f.contains( "double_stranded" ) );
   EXPECT_FALSE( f.contains( "sodium" ) );
   a.type = US_Analyte::CARBOHYDRATE;
   EXPECT_EQ( build( a, nullptr )["fields"].toObject()["type"].toString().toStdString(), "Other" );
}

TEST( UsAnalyteSavePayload, AnEmptyProfileIsNeverSent )
{
   const US_Analyte stored = protein();
   US_Analyte       a      = protein();
   a.extinction.clear();
   bool              changed = true;
   const QJsonObject p       = build( a, &stored, &changed );
   // The spectrum summary changes with the profile, the profile itself is left alone
   EXPECT_TRUE( p["extinction"].isNull() );
   EXPECT_TRUE( changed );
}

TEST( UsAnalyteSavePayload, AnEditThatChangesNothingHasNoPayload )
{
   const US_Analyte stored  = dna();
   bool             changed = true;
   QString          error;
   EXPECT_TRUE( US_AnalyteSave::buildPayload( dna(), 7, &stored, changed, error ).isEmpty() );
   EXPECT_FALSE( changed );
   EXPECT_TRUE( error.isEmpty() );
}

TEST( UsAnalyteSavePayload, ARequestThatCannotBeSentIsRefused )
{
   bool       changed = false;
   QString    error;
   US_Analyte a = protein();
   a.analyteGUID.clear();
   EXPECT_TRUE( US_AnalyteSave::buildPayload( a, 7, nullptr, changed, error ).isEmpty() );
   EXPECT_FALSE( error.isEmpty() );

   a        = protein();
   a.vbar20 = std::nan( "" );
   error.clear();
   EXPECT_TRUE( US_AnalyteSave::buildPayload( a, 7, nullptr, changed, error ).isEmpty() );
   EXPECT_FALSE( error.isEmpty() );

   a                   = protein();
   a.extinction[290.0] = INFINITY;
   error.clear();
   EXPECT_TRUE( US_AnalyteSave::buildPayload( a, 7, nullptr, changed, error ).isEmpty() );
   EXPECT_FALSE( error.isEmpty() );
}

TEST( UsAnalyteSavePayload, NonAsciiTextIsEscaped )
{
   US_Analyte a          = protein();
   a.description         = QString::fromUtf8( "caf\xC3\xA9 \xF0\x9F\x98\x80" );
   bool          changed = false;
   QString       error;
   const QString json = US_AnalyteSave::buildPayload( a, 7, nullptr, changed, error );
   for ( const QChar c : json )
   {
      EXPECT_LT( c.unicode(), 0x80 );
   }
   EXPECT_EQ( parse( json )["fields"].toObject()["description"].toString(), a.description );
}

TEST( UsAnalyteSaveCall, ACreateSendsSqlNullForTheRevisionAndReadsTheRow )
{
   StrictMock<US_DB2_Mock> db;

   QStringList             sent;
   EXPECT_CALL( db, resultQuery( anyArgs() ) ).WillOnce( [&]( const QStringList& a ) { sent = a; } );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "SAVED" ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "12" ) ) );
   EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( kGuid ) ) );
   EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "455" ) ) );

   const US_AnalyteSave::SaveResult r = US_AnalyteSave::save( &db, protein(), 7 );

   ASSERT_EQ( sent.size(), 5 );
   EXPECT_EQ( sent[0].toStdString(), "save_analyte" );
   EXPECT_EQ( sent[1].toStdString(), "1" );
   EXPECT_EQ( QUuid( sent[2] ).isNull(), false );
   EXPECT_TRUE( IUS_DB2::isNullArgument( sent[3] ) );
   EXPECT_EQ( parse( sent[4] )["intent"].toString().toStdString(), "create" );
   EXPECT_EQ( r.outcome.toStdString(), "SAVED" );
   EXPECT_TRUE( r.stored() );
   EXPECT_EQ( r.analyteID, 12 );
   EXPECT_EQ( r.analyteGUID, kGuid );
   EXPECT_EQ( r.revision, 455u );
}

TEST( UsAnalyteSaveCall, ARetryKeepsTheCallersKey )
{
   StrictMock<US_DB2_Mock> db;
   const QString           key = "bbbbbbbb-1111-2222-3333-444444444444";

   QStringList             sent;
   EXPECT_CALL( db, resultQuery( anyArgs() ) ).WillOnce( [&]( const QStringList& a ) { sent = a; } );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( _ ) ).WillRepeatedly( Return( QVariant( "REPLAYED" ) ) );

   const US_AnalyteSave::SaveResult r = US_AnalyteSave::save( &db, protein(), 7, nullptr, 0, key );

   EXPECT_EQ( sent[2], key );
   EXPECT_TRUE( r.stored() );
}

TEST( UsAnalyteSaveCall, AnEditSendsTheExpectedRevisionAndReportsStale )
{
   StrictMock<US_DB2_Mock> db;
   const US_Analyte        stored = protein();
   US_Analyte              a      = protein();
   a.vbar20                       = 0.7;

   QStringList sent;
   EXPECT_CALL( db, resultQuery( anyArgs() ) ).WillOnce( [&]( const QStringList& x ) { sent = x; } );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "STALE_REVISION" ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant() ) );
   EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant() ) );
   EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant() ) );

   const US_AnalyteSave::SaveResult r = US_AnalyteSave::save( &db, a, 7, &stored, 4 );

   EXPECT_EQ( sent[3].toStdString(), "4" );
   EXPECT_EQ( r.outcome.toStdString(), "STALE_REVISION" );
   EXPECT_FALSE( r.stored() );
   EXPECT_EQ( r.analyteID, 0 );
}

TEST( UsAnalyteSaveCall, AnUnchangedEditIsNotSubmitted )
{
   StrictMock<US_DB2_Mock> db;
   const US_Analyte        stored = protein();
   EXPECT_EQ( US_AnalyteSave::save( &db, protein(), 7, &stored, 4 ).outcome.toStdString(), "UNCHANGED" );
}

TEST( UsAnalyteSaveCall, AnUnsendableRequestIsNotSubmitted )
{
   StrictMock<US_DB2_Mock> db;
   US_Analyte              a          = protein();
   a.mw                               = std::nan( "" );
   const US_AnalyteSave::SaveResult r = US_AnalyteSave::save( &db, a, 7 );
   EXPECT_EQ( r.outcome.toStdString(), "INVALID_PAYLOAD" );
   EXPECT_FALSE( r.detail.isEmpty() );
}

TEST( UsAnalyteSaveCall, AStatementFailureIsReportedWithoutReadingARow )
{
   StrictMock<US_DB2_Mock> db;

   EXPECT_CALL( db, resultQuery( anyArgs() ) );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::DBERROR ) );
   EXPECT_CALL( db, lastError() ).WillRepeatedly( Return( QString( "gone" ) ) );

   const US_AnalyteSave::SaveResult r = US_AnalyteSave::save( &db, protein(), 7 );

   EXPECT_EQ( r.outcome.toStdString(), "DB_ERROR" );
   EXPECT_EQ( r.detail.toStdString(), "gone" );
}

TEST( UsAnalyteSaveCall, AMissingRowIsReported )
{
   StrictMock<US_DB2_Mock> db;
   EXPECT_CALL( db, resultQuery( anyArgs() ) );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
   EXPECT_EQ( US_AnalyteSave::save( &db, protein(), 7 ).outcome.toStdString(), "NO_RESULT" );
}
