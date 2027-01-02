// test_us_time_state.cpp - Unit tests for US_TimeState
#include "qt_test_base.h"
#include "us_time_state.h"
#include <QDataStream>
#include <QFile>
#include <QTemporaryDir>
#include <QXmlStreamWriter>
#include <QtEndian>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cstring>

// =============================================================================
// CORE FUNCTIONALITY TESTS
// =============================================================================

class US_TimeStateTest : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         timeState = std::make_unique<US_TimeState>();
         tempDir   = std::make_unique<QTemporaryDir>();
         ASSERT_TRUE( tempDir->isValid() );
      }

      void TearDown() override
      {
         timeState.reset();
         tempDir.reset();
         QtTestBase::TearDown();
      }

      QString getTempFilePath()
      {
         return tempDir->path() + "/test_file.tmst";
      }

      void createValidFiles( const QString& tmstPath )
      {
         QString xmlPath = QString( tmstPath ).replace( ".tmst", ".xml" );

         // Create TMST file
         QFile   tmstFile( tmstPath );
         ASSERT_TRUE( tmstFile.open( QIODevice::WriteOnly ) );
         // The reader expects a 6-byte header: the "USTS" magic and the two version digits,
         // then each I4 value as 4 big-endian bytes.
         const char bytes[] = { 'U', 'S', 'T', 'S', '2', '2', 0x00, 0x00, 0x00, 0x2A };
         ASSERT_EQ( tmstFile.write( bytes, sizeof( bytes ) ), static_cast<qint64>( sizeof( bytes ) ) );
         tmstFile.close();

         // Create XML file
         QFile xmlFile( xmlPath );
         ASSERT_TRUE( xmlFile.open( QIODevice::WriteOnly | QIODevice::Text ) );
         QXmlStreamWriter xml( &xmlFile );
         xml.setAutoFormatting( true );
         xml.writeStartDocument();
         xml.writeDTD( "<!DOCTYPE US_TimeState>" );
         xml.writeStartElement( "TimeState" );
         xml.writeAttribute( "version", "2.1" );
         xml.writeAttribute( "import_type", "XLA" );
         xml.writeStartElement( "file" );
         xml.writeAttribute( "time_count", "1" );
         xml.writeAttribute( "constant_incr", "1" );
         xml.writeAttribute( "time_increment", "1.0" );
         xml.writeAttribute( "first_time", "0.0" );
         xml.writeAttribute( "ss_reso", "100" );
         xml.writeStartElement( "value" );
         xml.writeAttribute( "key", "testkey" );
         xml.writeAttribute( "format", "I4" );
         xml.writeEndElement();
         xml.writeEndElement();
         xml.writeEndElement();
         xml.writeEndDocument();
         xmlFile.close();
      }

      static QByteArray fileBytes( const QString& path )
      {
         QFile file( path );
         if ( !file.open( QIODevice::ReadOnly ) )
         {
            return QByteArray();
         }
         return file.readAll();
      }

      static QByteArray headerPlus( const QByteArray& record )
      {
         return QByteArray( "USTS22", 6 ) + record;
      }

      std::unique_ptr<US_TimeState>  timeState;
      std::unique_ptr<QTemporaryDir> tempDir;
};

// Constructor
TEST_F(US_TimeStateTest, Constructor) {
    EXPECT_EQ(timeState->time_count(), 0);
    EXPECT_EQ(timeState->ss_resolution(), 100);
    EXPECT_TRUE(timeState->last_error_message().isEmpty());
}

// Write operations
TEST_F(US_TimeStateTest, OpenWriteData) {
    QString filePath = getTempFilePath();
    int result = timeState->open_write_data(filePath, 1.0, 0.0);
    EXPECT_EQ(result, 0);
    EXPECT_TRUE(QFile::exists(filePath));
    timeState->close_write_data();
}

TEST_F(US_TimeStateTest, OpenWriteDataInvalidPath) {
    QString invalidPath = "/invalid/path/file.tmst";
    int result = timeState->open_write_data(invalidPath);
    EXPECT_EQ(result, 100);
    EXPECT_FALSE(timeState->last_error_message().isEmpty());
}

// Key management
TEST_F(US_TimeStateTest, SetKeyValid) {
    QString filePath = getTempFilePath();
    timeState->open_write_data(filePath);

    EXPECT_EQ(timeState->set_key("intkey", "I4"), 0);
    EXPECT_EQ(timeState->set_key("floatkey", "F4"), 0);
    EXPECT_EQ(timeState->set_key("charkey", "C8"), 0);

    timeState->close_write_data();
}

TEST_F(US_TimeStateTest, SetKeyInvalidFormat) {
    QString filePath = getTempFilePath();
    timeState->open_write_data(filePath);

    int result = timeState->set_key("badkey", "X4");
    EXPECT_EQ(result, 101);
    EXPECT_FALSE(timeState->last_error_message().isEmpty());

    timeState->close_write_data();
}

TEST_F(US_TimeStateTest, SetKeysLists) {
    QString filePath = getTempFilePath();
    timeState->open_write_data(filePath);

    QStringList keys = {"key1", "key2"};
    QStringList formats = {"I4", "F4"};

    int result = timeState->set_keys(keys, formats);
    EXPECT_EQ(result, 0);

    timeState->close_write_data();
}

TEST_F(US_TimeStateTest, SetKeysMismatchedSizes) {
    QString filePath = getTempFilePath();
    timeState->open_write_data(filePath);

    QStringList keys = {"key1", "key2"};
    QStringList formats = {"I4"};  // Size mismatch

    int result = timeState->set_keys(keys, formats);
    EXPECT_EQ(result, 102);

    timeState->close_write_data();
}

// Value setting
// An I4 value is stored as 4 big-endian bytes after the 6-byte header and reads back unchanged.
TEST_F( US_TimeStateTest, SetValueIntegerStoresBigEndianI4 )
{
   const QString filePath = getTempFilePath();
   ASSERT_EQ( timeState->open_write_data( filePath ), 0 );
   ASSERT_EQ( timeState->set_key( "intkey", "I4" ), 0 );

   EXPECT_EQ( timeState->set_value( "intkey", 42 ), 0 );
   ASSERT_EQ( timeState->flush_record(), 0 );
   ASSERT_EQ( timeState->write_defs(), 0 );
   ASSERT_EQ( timeState->close_write_data(), 0 );

   EXPECT_EQ( fileBytes( filePath ), headerPlus( QByteArray( "\x00\x00\x00\x2A", 4 ) ) );

   US_TimeState reader;
   ASSERT_EQ( reader.open_read_data( filePath ), 0 );
   ASSERT_EQ( reader.read_record(), 0 );
   int status = -1;
   EXPECT_EQ( reader.time_ivalue( "intkey", &status ), 42 );
   EXPECT_EQ( status, 0 );
   EXPECT_EQ( reader.close_read_data(), 0 );
}

// A double stored in an F4 field becomes an IEEE single in big-endian order: 2.5f is 0x40200000.
TEST_F( US_TimeStateTest, SetValueDoubleStoresBigEndianF4 )
{
   const QString filePath = getTempFilePath();
   ASSERT_EQ( timeState->open_write_data( filePath ), 0 );
   ASSERT_EQ( timeState->set_key( "floatkey", "F4" ), 0 );

   EXPECT_EQ( timeState->set_value( "floatkey", 2.5 ), 0 );
   ASSERT_EQ( timeState->flush_record(), 0 );
   ASSERT_EQ( timeState->write_defs(), 0 );
   ASSERT_EQ( timeState->close_write_data(), 0 );

   EXPECT_EQ( fileBytes( filePath ), headerPlus( QByteArray( "\x40\x20\x00\x00", 4 ) ) );

   US_TimeState reader;
   ASSERT_EQ( reader.open_read_data( filePath ), 0 );
   ASSERT_EQ( reader.read_record(), 0 );
   int status = -1;
   EXPECT_EQ( reader.time_dvalue( "floatkey", &status ), 2.5 );
   EXPECT_EQ( status, 0 );
   EXPECT_EQ( reader.close_read_data(), 0 );
}

// A string shorter than its C8 field is padded with blanks to the field length.
TEST_F( US_TimeStateTest, SetValueStringPadsTheFieldWithBlanks )
{
   const QString filePath = getTempFilePath();
   ASSERT_EQ( timeState->open_write_data( filePath ), 0 );
   ASSERT_EQ( timeState->set_key( "strkey", "C8" ), 0 );

   EXPECT_EQ( timeState->set_value( "strkey", QString( "test" ) ), 0 );
   ASSERT_EQ( timeState->flush_record(), 0 );
   ASSERT_EQ( timeState->write_defs(), 0 );
   ASSERT_EQ( timeState->close_write_data(), 0 );

   EXPECT_EQ( fileBytes( filePath ), headerPlus( QByteArray( "test    ", 8 ) ) );

   US_TimeState reader;
   ASSERT_EQ( reader.open_read_data( filePath ), 0 );
   ASSERT_EQ( reader.read_record(), 0 );
   int status = -1;
   EXPECT_EQ( reader.time_svalue( "strkey", &status ), QString( "test    " ) );
   EXPECT_EQ( status, 0 );
   EXPECT_EQ( reader.close_read_data(), 0 );
}

TEST_F(US_TimeStateTest, SetValueInvalidKey) {
    QString filePath = getTempFilePath();
    timeState->open_write_data(filePath);
    timeState->set_key("validkey", "I4");

    int result = timeState->set_value("invalidkey", 42);
    EXPECT_EQ(result, 901);

    timeState->close_write_data();
}

// Record operations
// Each flush appends one record and clears the work record, so a field not set again is zero.
TEST_F( US_TimeStateTest, FlushRecordAppendsOneRecordPerCallAndClearsTheValues )
{
   const QString filePath = getTempFilePath();
   ASSERT_EQ( timeState->open_write_data( filePath ), 0 );
   ASSERT_EQ( timeState->set_key( "first", "I4" ), 0 );
   ASSERT_EQ( timeState->set_key( "second", "I2" ), 0 );

   ASSERT_EQ( timeState->set_value( "first", 42 ), 0 );
   ASSERT_EQ( timeState->set_value( "second", 300 ), 0 );
   EXPECT_EQ( timeState->flush_record(), 0 );
   ASSERT_EQ( timeState->set_value( "first", -7 ), 0 );
   EXPECT_EQ( timeState->flush_record(), 0 );
   ASSERT_EQ( timeState->write_defs(), 0 );
   ASSERT_EQ( timeState->close_write_data(), 0 );

   // 42 = 0x0000002A, 300 = 0x012C, -7 = 0xFFFFFFF9; each record is 4 + 2 bytes.
   EXPECT_EQ( fileBytes( filePath ),
              headerPlus( QByteArray( "\x00\x00\x00\x2A\x01\x2C"
                                      "\xFF\xFF\xFF\xF9\x00\x00",
                                      12 ) ) );

   US_TimeState reader;
   ASSERT_EQ( reader.open_read_data( filePath ), 0 );
   EXPECT_EQ( reader.time_count(), 2 );
   ASSERT_EQ( reader.read_record(), 0 );
   EXPECT_EQ( reader.time_ivalue( "first" ), 42 );
   EXPECT_EQ( reader.time_ivalue( "second" ), 300 );
   ASSERT_EQ( reader.read_record(), 0 );
   EXPECT_EQ( reader.time_ivalue( "first" ), -7 );
   EXPECT_EQ( reader.time_ivalue( "second" ), 0 );
   EXPECT_EQ( reader.close_read_data(), 0 );
}

// A field not set before the first flush is zero, like an unset field in any later record.
TEST_F( US_TimeStateTest, FieldsNotSetInTheFirstRecordAreZero )
{
   const QString filePath = getTempFilePath();
   ASSERT_EQ( timeState->open_write_data( filePath ), 0 );
   ASSERT_EQ( timeState->set_key( "first", "I4" ), 0 );
   ASSERT_EQ( timeState->set_key( "second", "I2" ), 0 );

   ASSERT_EQ( timeState->set_value( "second", 300 ), 0 );
   EXPECT_EQ( timeState->flush_record(), 0 );
   ASSERT_EQ( timeState->write_defs(), 0 );
   ASSERT_EQ( timeState->close_write_data(), 0 );

   EXPECT_EQ( fileBytes( filePath ), headerPlus( QByteArray( "\x00\x00\x00\x00\x01\x2C", 6 ) ) );
}

// The first record is clear past the six header bytes as well.
TEST_F( US_TimeStateTest, FieldsNotSetPastTheHeaderLengthAreZeroInTheFirstRecord )
{
   const QString filePath = getTempFilePath();
   ASSERT_EQ( timeState->open_write_data( filePath ), 0 );
   ASSERT_EQ( timeState->set_key( "first", "I4" ), 0 );
   ASSERT_EQ( timeState->set_key( "second", "I4" ), 0 );
   ASSERT_EQ( timeState->set_key( "third", "I4" ), 0 );

   ASSERT_EQ( timeState->set_value( "first", 1 ), 0 );
   EXPECT_EQ( timeState->flush_record(), 0 );
   EXPECT_EQ( timeState->flush_record(), 0 );
   ASSERT_EQ( timeState->write_defs(), 0 );
   ASSERT_EQ( timeState->close_write_data(), 0 );

   EXPECT_EQ( fileBytes( filePath ).toHex(), headerPlus( QByteArray( "\x00\x00\x00\x01", 4 ) + QByteArray( 20, '\0' ) ).toHex() );

   US_TimeState reader;
   ASSERT_EQ( reader.open_read_data( filePath ), 0 );
   ASSERT_EQ( reader.read_record(), 0 );
   int status = -1;
   EXPECT_EQ( reader.time_ivalue( "first", &status ), 1 );
   EXPECT_EQ( reader.time_ivalue( "second", &status ), 0 );
   EXPECT_EQ( reader.time_ivalue( "third", &status ), 0 );
   EXPECT_EQ( reader.close_read_data(), 0 );
}

// A writer opened after reading a file starts from a clear record.
TEST_F( US_TimeStateTest, AWriteAfterAReadStartsFromAClearRecord )
{
   const QString firstPath = getTempFilePath();
   ASSERT_EQ( timeState->open_write_data( firstPath ), 0 );
   ASSERT_EQ( timeState->set_key( "first", "I4" ), 0 );
   ASSERT_EQ( timeState->set_key( "second", "I4" ), 0 );
   ASSERT_EQ( timeState->set_key( "third", "I4" ), 0 );
   ASSERT_EQ( timeState->set_value( "first", 0x01020304 ), 0 );
   ASSERT_EQ( timeState->set_value( "second", 0x05060708 ), 0 );
   ASSERT_EQ( timeState->set_value( "third", 0x090A0B0C ), 0 );
   ASSERT_EQ( timeState->flush_record(), 0 );
   ASSERT_EQ( timeState->write_defs(), 0 );
   ASSERT_EQ( timeState->close_write_data(), 0 );

   US_TimeState reused;
   ASSERT_EQ( reused.open_read_data( firstPath ), 0 );
   ASSERT_EQ( reused.read_record(), 0 );
   ASSERT_EQ( reused.close_read_data(), 0 );

   const QString secondPath = tempDir->path() + "/second.tmst";
   ASSERT_EQ( reused.open_write_data( secondPath ), 0 );
   ASSERT_EQ( reused.set_key( "first", "I4" ), 0 );
   ASSERT_EQ( reused.set_key( "second", "I4" ), 0 );
   ASSERT_EQ( reused.set_key( "third", "I4" ), 0 );
   ASSERT_EQ( reused.flush_record(), 0 );
   ASSERT_EQ( reused.close_write_data(), 0 );

   EXPECT_EQ( fileBytes( secondPath ).toHex(), headerPlus( QByteArray( 12, '\0' ) ).toHex() );
}

// The definitions file names every key and format in order, with the record count and times.
TEST_F( US_TimeStateTest, WriteDefinitionsRecordsKeysFormatsAndTimes )
{
   const QString filePath = getTempFilePath();
   ASSERT_EQ( timeState->open_write_data( filePath, 2.0, 30.0 ), 0 );
   ASSERT_EQ( timeState->set_key( "Time", "I4" ), 0 );
   ASSERT_EQ( timeState->set_key( "Label", "C3" ), 0 );
   ASSERT_EQ( timeState->set_value( "Time", 30 ), 0 );
   ASSERT_EQ( timeState->flush_record(), 0 );
   ASSERT_EQ( timeState->close_write_data(), 0 );

   EXPECT_EQ( timeState->write_defs( 2.0 ), 0 );

   const QString xmlPath = QString( filePath ).replace( ".tmst", ".xml" );
   ASSERT_TRUE( QFile::exists( xmlPath ) );

   US_TimeState reader;
   ASSERT_EQ( reader.open_read_data( filePath ), 0 );
   QStringList keys;
   QStringList formats;
   EXPECT_EQ( reader.field_keys( &keys, &formats ), 2 );
   EXPECT_EQ( keys, QStringList( { "Time", "Label" } ) );
   EXPECT_EQ( formats, QStringList( { "I4", "C3" } ) );
   EXPECT_EQ( reader.time_count(), 1 );

   bool   constTi   = false;
   double timeInc   = 0.0;
   double firstTime = 0.0;
   EXPECT_EQ( reader.time_range( &constTi, &timeInc, &firstTime ), 1 );
   EXPECT_TRUE( constTi );
   EXPECT_EQ( timeInc, 2.0 );
   EXPECT_EQ( firstTime, 30.0 );

   QString version;
   QString importType;
   EXPECT_TRUE( reader.origin( &version, &importType ) );
   EXPECT_EQ( version, QString( "2.2" ) );
   EXPECT_EQ( importType, QString( "XLA" ) );
   EXPECT_EQ( reader.close_read_data(), 0 );
}

// Read operations
TEST_F(US_TimeStateTest, OpenReadData) {
    QString filePath = getTempFilePath();
    createValidFiles(filePath);

    int result = timeState->open_read_data(filePath);
    EXPECT_EQ(result, 0);
    EXPECT_EQ(timeState->time_count(), 1);

    timeState->close_read_data();
}

TEST_F(US_TimeStateTest, OpenReadDataNonExistent) {
    QString nonExistentPath = "/non/existent/file.tmst";

    int result = timeState->open_read_data(nonExistentPath);
    EXPECT_EQ(result, 500);
    EXPECT_FALSE(timeState->last_error_message().isEmpty());
}

TEST_F(US_TimeStateTest, ReadRecord) {
    QString filePath = getTempFilePath();
    createValidFiles(filePath);

    timeState->open_read_data(filePath);
    int result = timeState->read_record();
    EXPECT_EQ(result, 0);

    timeState->close_read_data();
}

// Value retrieval
TEST_F(US_TimeStateTest, TimeIvalue) {
    QString filePath = getTempFilePath();
    createValidFiles(filePath);

    timeState->open_read_data(filePath);
    timeState->read_record();

    int status = -1;
    int value = timeState->time_ivalue("testkey", &status);
    EXPECT_EQ(status, 0);
    EXPECT_EQ( value, 42 );

    timeState->close_read_data();
}

TEST_F(US_TimeStateTest, TimeIvalueInvalidKey) {
    QString filePath = getTempFilePath();
    createValidFiles(filePath);

    timeState->open_read_data(filePath);
    timeState->read_record();

    int status;
    timeState->time_ivalue("invalidkey", &status);
    EXPECT_EQ(status, 901);

    timeState->close_read_data();
}

// Utility methods
// A fresh object reports no records, a variable time increment and zero times.
TEST_F( US_TimeStateTest, TimeRangeOfAFreshObjectIsEmpty )
{
   bool   constTi   = true;
   double timeInc   = -1.0;
   double firstTime = -1.0;

   EXPECT_EQ( timeState->time_range( &constTi, &timeInc, &firstTime ), 0 );
   EXPECT_FALSE( constTi );
   EXPECT_EQ( timeInc, 0.0 );
   EXPECT_EQ( firstTime, 0.0 );
}

// The reader returns the record count, increment and first time that the writer stored.
TEST_F( US_TimeStateTest, TimeRangeReadsBackTheWrittenTimes )
{
   const QString filePath = getTempFilePath();
   ASSERT_EQ( timeState->open_write_data( filePath, 2.5, 30.0 ), 0 );
   ASSERT_EQ( timeState->set_key( "Time", "I4" ), 0 );
   for ( int record = 0; record < 3; record++ )
   {
      ASSERT_EQ( timeState->set_value( "Time", 30 + record ), 0 );
      ASSERT_EQ( timeState->flush_record(), 0 );
   }
   ASSERT_EQ( timeState->write_defs( 2.5 ), 0 );
   ASSERT_EQ( timeState->close_write_data(), 0 );

   US_TimeState reader;
   ASSERT_EQ( reader.open_read_data( filePath ), 0 );
   bool   constTi   = false;
   double timeInc   = 0.0;
   double firstTime = 0.0;
   EXPECT_EQ( reader.time_range( &constTi, &timeInc, &firstTime ), 3 );
   EXPECT_TRUE( constTi );
   EXPECT_EQ( timeInc, 2.5 );
   EXPECT_EQ( firstTime, 30.0 );
   EXPECT_EQ( reader.close_read_data(), 0 );
}

// Writes one "Time" record, closes the file with the given increment and reads the
// definitions back with a second object.
static void writeThenReadRange( US_TimeState&  writer,
                                const QString& filePath,
                                const double   openIncrement,
                                const double   defsIncrement,
                                const bool     passIncrement,
                                bool*          constTi,
                                double*        timeInc )
{
   ASSERT_EQ( writer.open_write_data( filePath, openIncrement, 30.0 ), 0 );
   ASSERT_EQ( writer.set_key( "Time", "I4" ), 0 );
   ASSERT_EQ( writer.set_value( "Time", 30 ), 0 );
   ASSERT_EQ( writer.flush_record(), 0 );
   ASSERT_EQ( writer.close_write_data(), 0 );
   ASSERT_EQ( passIncrement ? writer.write_defs( defsIncrement ) : writer.write_defs(), 0 );

   US_TimeState reader;
   ASSERT_EQ( reader.open_read_data( filePath ), 0 );
   EXPECT_EQ( reader.time_range( constTi, timeInc, nullptr ), 1 );
   EXPECT_EQ( reader.close_read_data(), 0 );
}

// The default definitions call writes no increment, so the file must not claim a constant one,
// even when the data file was opened with an increment.
TEST_F( US_TimeStateTest, WriteDefsWithoutAnIncrementWritesANonConstantIncrementOfZero )
{
   bool   constTi = true;
   double timeInc = -1.0;
   writeThenReadRange( *timeState, getTempFilePath(), 2.5, 0.0, false, &constTi, &timeInc );
   EXPECT_FALSE( constTi );
   EXPECT_EQ( timeInc, 0.0 );
}

// An increment given only to write_defs is constant, even when the data file was opened without one.
TEST_F( US_TimeStateTest, WriteDefsWithAPositiveIncrementMarksItConstant )
{
   bool   constTi = false;
   double timeInc = 0.0;
   writeThenReadRange( *timeState, getTempFilePath(), 0.0, 4.0, true, &constTi, &timeInc );
   EXPECT_TRUE( constTi );
   EXPECT_EQ( timeInc, 4.0 );
}

// A negative increment keeps the one given to open_write_data, with its constant flag.
TEST_F( US_TimeStateTest, WriteDefsWithANegativeIncrementKeepsTheOpenIncrement )
{
   bool   constTi = false;
   double timeInc = 0.0;
   writeThenReadRange( *timeState, getTempFilePath(), 2.5, -1.0, true, &constTi, &timeInc );
   EXPECT_TRUE( constTi );
   EXPECT_EQ( timeInc, 2.5 );
}

TEST_F(US_TimeStateTest, Origin) {
    QString version;
    QString importType;

    bool hasType = timeState->origin(&version, &importType);
    EXPECT_TRUE(hasType);
    EXPECT_EQ(version, "2.2");
    EXPECT_EQ(importType, "XLA");
}

TEST_F(US_TimeStateTest, FieldKeys) {
    QStringList keys;
    QStringList formats;

    int count = timeState->field_keys(&keys, &formats);
    EXPECT_EQ(count, 0);
    EXPECT_TRUE(keys.isEmpty());
    EXPECT_TRUE(formats.isEmpty());
}

// Error handling
TEST_F(US_TimeStateTest, ErrorMessage) {
    QString msg = timeState->error_message(100);
    EXPECT_FALSE(msg.isEmpty());
    EXPECT_TRUE(msg.contains("Write-file open error"));
}

TEST_F(US_TimeStateTest, ErrorMessageUnknown) {
    QString msg = timeState->error_message(999999);
    EXPECT_EQ(msg, "UNKNOWN");
}

TEST_F( US_TimeStateTest, ReadsF4FieldsAndDecodesBigEndianF8Bytes )
{
   const QString filePath = getTempFilePath();
   ASSERT_EQ( timeState->open_write_data( filePath, 1.0, 0.0 ), 0 );
   ASSERT_EQ( timeState->set_key( "f4key", "F4" ), 0 );
   ASSERT_EQ( timeState->set_key( "f8key", "F8" ), 0 );

   const float  expectedFloat  = 3.25f;
   const double expectedDouble = 12345.6789012345;
   ASSERT_EQ( timeState->set_value( "f4key", expectedFloat ), 0 );
   ASSERT_EQ( timeState->set_value( "f8key", 0.0 ), 0 );
   ASSERT_EQ( timeState->flush_record(), 0 );
   ASSERT_EQ( timeState->write_defs( 1.0 ), 0 );
   ASSERT_EQ( timeState->close_write_data(), 0 );

   // Put known-good F8 bytes in the record, so only the reader is under test:
   // a 6-byte file header, then the F4 field (4 bytes), then the F8 field (8 bytes).
   const qint64 f8Offset = 6 + 4;
   quint64      bits     = 0;
   std::memcpy( &bits, &expectedDouble, sizeof( bits ) );
   const quint64 bigEndianBits = qToBigEndian( bits );
   {
      QFile tmst( filePath );
      ASSERT_TRUE( tmst.open( QIODevice::ReadWrite ) );
      ASSERT_EQ( tmst.size(), f8Offset + 8 );
      ASSERT_TRUE( tmst.seek( f8Offset ) );
      ASSERT_EQ( tmst.write( reinterpret_cast<const char*>( &bigEndianBits ), 8 ), 8 );
   }

   US_TimeState reader;
   ASSERT_EQ( reader.open_read_data( filePath ), 0 );
   ASSERT_EQ( reader.read_record(), 0 );

   int          status    = -1;
   const double readFloat = reader.time_dvalue( "f4key", &status );
   EXPECT_EQ( status, 0 );
   EXPECT_NEAR( readFloat, static_cast<double>( expectedFloat ), 1e-6 );

   status                  = -1;
   const double readDouble = reader.time_dvalue( "f8key", &status );
   EXPECT_EQ( status, 0 );
   EXPECT_DOUBLE_EQ( readDouble, expectedDouble );

   EXPECT_EQ( reader.close_read_data(), 0 );
}

// An F8 field is written as the big-endian bytes of the double and reads back unchanged.
TEST_F( US_TimeStateTest, WritesF8FieldsAsBigEndianBytesThatReadBack )
{
   const QString filePath = getTempFilePath();
   ASSERT_EQ( timeState->open_write_data( filePath, 1.0, 0.0 ), 0 );
   ASSERT_EQ( timeState->set_key( "f8key", "F8" ), 0 );

   const double expectedDouble = -12345.6789012345;
   ASSERT_EQ( timeState->set_value( "f8key", expectedDouble ), 0 );
   ASSERT_EQ( timeState->flush_record(), 0 );
   ASSERT_EQ( timeState->write_defs( 1.0 ), 0 );
   ASSERT_EQ( timeState->close_write_data(), 0 );

   // A 6-byte file header, then the F8 field.
   quint64 bits = 0;
   std::memcpy( &bits, &expectedDouble, sizeof( bits ) );
   const quint64 bigEndianBits = qToBigEndian( bits );
   {
      QFile tmst( filePath );
      ASSERT_TRUE( tmst.open( QIODevice::ReadOnly ) );
      const QByteArray bytes = tmst.readAll();
      ASSERT_EQ( bytes.size(), 6 + 8 );
      EXPECT_EQ( bytes.mid( 6 ), QByteArray( reinterpret_cast<const char*>( &bigEndianBits ), 8 ) );
   }

   US_TimeState reader;
   ASSERT_EQ( reader.open_read_data( filePath ), 0 );
   ASSERT_EQ( reader.read_record(), 0 );
   int status = -1;
   EXPECT_EQ( reader.time_dvalue( "f8key", &status ), expectedDouble );
   EXPECT_EQ( status, 0 );
   EXPECT_EQ( reader.close_read_data(), 0 );
}

// A file whose first four bytes are not "USTS" is refused with status 501, even when its
// XML definitions file is valid.
TEST_F( US_TimeStateTest, OpenReadDataRejectsAWrongMagicNumber )
{
   const QString filePath = getTempFilePath();
   ASSERT_NO_FATAL_FAILURE( createValidFiles( filePath ) );
   QFile tmstFile( filePath );
   ASSERT_TRUE( tmstFile.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
   ASSERT_EQ( tmstFile.write( "UXTS20", 6 ), 6 );
   tmstFile.close();

   EXPECT_EQ( timeState->open_read_data( filePath ), 501 );
   EXPECT_EQ( timeState->last_error_message(), QString( "Not the TMST file magic number: USTS UXTS" ) );
}
