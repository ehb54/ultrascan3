// test_us_crc_unit.cpp - Unit tests for US_Crc class
#include "qt_test_base.h"
#include "us_crc.h"
#include <QByteArray>
#include <limits>

using namespace qt_matchers;

using TestUSCrcUnit = QtTestBase;

// Test the crc32 method with null buffer
TEST_F(TestUSCrcUnit, Crc32NullBuffer) {
// Test null buffer should return 0
quint32 result = US_Crc::crc32(0, nullptr, 0);
EXPECT_EQ(result, 0u) << "CRC32 with null buffer should return 0";
}

// Test the crc32 method with null buffer and non-zero initial CRC
TEST_F(TestUSCrcUnit, Crc32NullBufferNonZeroInitial) {
// Test null buffer with non-zero initial CRC should still return 0
quint32 result = US_Crc::crc32(0xFFFFFFFF, nullptr, 0);
EXPECT_EQ(result, 0u) << "CRC32 with null buffer should return 0 regardless of initial CRC";
}

// Test the crc32 method with null buffer and non-zero length (edge case)
TEST_F(TestUSCrcUnit, Crc32NullBufferNonZeroLength) {
// This tests the guard condition - null buffer should return 0 even with non-zero length
quint32 result = US_Crc::crc32(0, nullptr, 100);
EXPECT_EQ(result, 0u) << "CRC32 with null buffer should return 0 even with non-zero length";
}

// Test the crc32 method with empty data (zero length)
TEST_F(TestUSCrcUnit, Crc32EmptyData) {
unsigned char dummy = 0x00;
quint32 result = US_Crc::crc32(0, &dummy, 0);
EXPECT_EQ(result, 0u) << "CRC32 with zero length should return initial CRC XOR 0xFFFFFFFF twice (which is initial CRC)";
}

// Test the crc32 method with single byte
TEST_F(TestUSCrcUnit, Crc32SingleByte) {
unsigned char data = 0x61; // 'a'
quint32 result = US_Crc::crc32(0, &data, 1);
EXPECT_EQ(result, 0xe8b7be43u) << "CRC32 of single byte 'a' should be 0xe8b7be43";
}

// Test the crc32 method with different single bytes
TEST_F(TestUSCrcUnit, Crc32DifferentSingleBytes) {
unsigned char data1 = 0x00;
unsigned char data2 = 0xFF;

quint32 result1 = US_Crc::crc32(0, &data1, 1);
quint32 result2 = US_Crc::crc32(0, &data2, 1);

EXPECT_NE(result1, result2) << "Different bytes should produce different CRC values";
EXPECT_EQ(result1, 0xd202ef8du) << "CRC32 of 0x00 should be 0xd202ef8d";
EXPECT_EQ(result2, 0xff000000u) << "CRC32 of 0xFF should be 0xff000000";
}

// Test the crc32 method with known test vector
TEST_F(TestUSCrcUnit, Crc32KnownVector) {
QByteArray testData("123456789");
quint32 result = US_Crc::crc32(
        0,
        reinterpret_cast<const unsigned char*>(testData.constData()),
        testData.length()
);
EXPECT_EQ(result, 0xcbf43926u) << "CRC32 of '123456789' should be 0xcbf43926";
}

// Test the crc32 method with all byte values (0-255)
TEST_F(TestUSCrcUnit, Crc32AllByteValues) {
std::set<quint32> crcValues;

for (int i = 0; i <= 255; i++) {
unsigned char data = static_cast<unsigned char>(i);
quint32 result = US_Crc::crc32(0, &data, 1);
crcValues.insert(result);
}

// All byte values should produce unique CRC values (property of good CRC)
EXPECT_EQ(crcValues.size(), 256u) << "All 256 byte values should produce unique CRC results";
}

// Test the crc32 method with incremental calculation
TEST_F(TestUSCrcUnit, Crc32IncrementalCalculation) {
QByteArray fullData("abcdefgh");
QByteArray part1("abcd");
QByteArray part2("efgh");

// Calculate CRC for full data
quint32 fullCrc = US_Crc::crc32(
        0,
        reinterpret_cast<const unsigned char*>(fullData.constData()),
        fullData.length()
);

// Calculate CRC incrementally
quint32 partialCrc = US_Crc::crc32(
        0,
        reinterpret_cast<const unsigned char*>(part1.constData()),
        part1.length()
);

quint32 incrementalCrc = US_Crc::crc32(
        partialCrc,
        reinterpret_cast<const unsigned char*>(part2.constData()),
        part2.length()
);

EXPECT_EQ(fullCrc, incrementalCrc) << "Incremental CRC calculation should match full calculation";
}

// Every single-byte input must match a bitwise reflected CRC-32 (polynomial
// 0xEDB88320, initial and final XOR 0xFFFFFFFF). With a zero starting CRC each
// byte value selects a different table entry, so this checks all 256 entries.
TEST_F( TestUSCrcUnit, Crc32MatchesBitwiseReferenceForEverySingleByte )
{
   auto bitwiseCrc32 = []( unsigned char byte )
   {
      quint32 crc = 0xFFFFFFFFu ^ byte;
      for ( int bit = 0; bit < 8; ++bit )
      {
         crc = ( crc & 1u ) ? ( crc >> 1 ) ^ 0xEDB88320u : ( crc >> 1 );
      }
      return crc ^ 0xFFFFFFFFu;
   };

   for ( int i = 0; i <= 255; ++i )
   {
      unsigned char data = static_cast<unsigned char>( i );
      EXPECT_EQ( US_Crc::crc32( 0, &data, 1 ), bitwiseCrc32( data ) ) << "byte value " << i;
   }
}
