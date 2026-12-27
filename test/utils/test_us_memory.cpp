// test_us_memory_unit.cpp - Unit tests for US_Memory class
#include "qt_test_base.h"
#include "us_memory.h"
#include "us_settings.h"
#include "us_sim_cache.h"
#include <QString>
#include <limits>

using namespace qt_matchers;

using TestUSMemoryUnit = QtTestBase;

// ============================================================================
// RSS_NOW METHOD TESTS
// ============================================================================

TEST_F(TestUSMemoryUnit, RssNowReturnsReasonableValue) {
// Test that rss_now returns a reasonable value (not extremely large)
long int rss = US_Memory::rss_now();

// RSS should be less than 100GB (reasonable upper bound for a test process)
EXPECT_LT(rss, 100L * 1024L * 1024L) << "RSS should be less than 100GB";

// RSS should be at least 1KB (minimal for any running process)
EXPECT_GE(rss, 1L) << "RSS should be at least 1KB";
}

TEST_F(TestUSMemoryUnit, RssNowConsistentCalls) {
// Test that consecutive calls return similar values
long int rss1 = US_Memory::rss_now();
long int rss2 = US_Memory::rss_now();

// Values should be close (within 10MB) for consecutive calls
long int diff = std::abs(rss2 - rss1);
EXPECT_LT(diff, 10L * 1024L) << "Consecutive RSS calls should be similar";
}

TEST_F(TestUSMemoryUnit, RssNowAfterMemoryAllocation) {
// Test that RSS increases after allocating memory
long int rss_before = US_Memory::rss_now();

// Allocate a significant amount of memory (10MB).  The pointer is volatile
// and the pages are read back into a volatile sink because an optimizing
// build is otherwise free to delete both the write loop and the allocation
// itself -- at -O3 it does, and RSS never moves.
const size_t allocation_size = 10 * 1024 * 1024;
volatile char* memory_block = new char[allocation_size];

// Touch the memory to ensure it's actually allocated
for (size_t i = 0; i < allocation_size; i += 4096) {
memory_block[i] = static_cast<char>(i % 256);
}

volatile long sink = 0;
for (size_t i = 0; i < allocation_size; i += 4096) {
sink += memory_block[i];
}

long int rss_after = US_Memory::rss_now();

delete[] memory_block;

// RSS should have increased (allowing for some measurement variance)
EXPECT_GE(rss_after, rss_before)
<< "RSS should increase after memory allocation";

// The increase should be reasonable (at least 1MB, but may be more due to heap overhead)
long int increase = rss_after - rss_before;
EXPECT_GE(increase, 1024L) << "RSS increase should be at least 1MB";
}

// ============================================================================
// RSS_MAX METHOD TESTS
// ============================================================================

// rss_max stores max( input, current RSS ) back into its argument and returns it. Every test
// keeps a copy of the input so the result is compared with what was passed in.

// A test process with Qt loaded resides in far more than 1000 KB, so a 1000 KB input is raised.
TEST_F( TestUSMemoryUnit, RssMaxRaisesAnInputBelowTheCurrentRss )
{
   const long int input  = 1000L;
   long int       rssmax = input;
   const long int result = US_Memory::rss_max( rssmax );

   EXPECT_GT( result, input );
   EXPECT_EQ( rssmax, result );
}

TEST_F( TestUSMemoryUnit, RssMaxRaisesAZeroInputToTheCurrentRss )
{
   const long int input  = 0L;
   long int       rssmax = input;
   const long int result = US_Memory::rss_max( rssmax );

   EXPECT_GT( result, input );
   EXPECT_EQ( rssmax, result );
}

// Feeding the result back in never lowers it: each call returns at least the value passed.
TEST_F( TestUSMemoryUnit, RssMaxNeverReturnsLessThanItsInput )
{
   long int rssmax = 0L;
   for ( int call = 0; call < 5; call++ )
   {
      const long int input  = rssmax;
      const long int result = US_Memory::rss_max( rssmax );
      EXPECT_GE( result, input );
      EXPECT_EQ( rssmax, result );
   }
}

TEST_F( TestUSMemoryUnit, RssMaxRaisesANegativeInputToTheCurrentRss )
{
   const long int input  = -1000L;
   long int       rssmax = input;
   const long int result = US_Memory::rss_max( rssmax );

   EXPECT_GT( result, 0L );
   EXPECT_EQ( rssmax, result );
}

// 1024000000 KB (about 1 TB) is above any test process RSS, so it is kept exactly.
TEST_F( TestUSMemoryUnit, RssMaxKeepsAnInputAboveTheCurrentRss )
{
   const long int input  = 1000000L * 1024L;
   long int       rssmax = input;
   const long int result = US_Memory::rss_max( rssmax );

   EXPECT_EQ( result, input );
   EXPECT_EQ( rssmax, input );
}

// ============================================================================
// MEMORY_PROFILE METHOD TESTS
// ============================================================================

TEST_F(TestUSMemoryUnit, MemoryProfileWithAllParameters) {
// Test memory_profile with all output parameters
int mem_available = -1;
int mem_total = -1;
int mem_used = -1;

int available_percent = US_Memory::memory_profile(&mem_available, &mem_total, &mem_used);

// Check return value
EXPECT_GE(available_percent, 0) << "Available percentage should be non-negative";
EXPECT_LE(available_percent, 100) << "Available percentage should not exceed 100%";

// Check output parameters
EXPECT_GT(mem_total, 0) << "Total memory should be positive";
EXPECT_GE(mem_available, 0) << "Available memory should be non-negative";
EXPECT_GE(mem_used, 0) << "Used memory should be non-negative";

// Check relationships
EXPECT_EQ(mem_total, mem_available + mem_used)
<< "Total should equal available plus used";

// Check percentage calculation
int expected_percent = static_cast<int>(std::round(mem_available * 100.0 / mem_total));
EXPECT_EQ(available_percent, expected_percent)
<< "Percentage should match calculation";
}

TEST_F( TestUSMemoryUnit, MemoryProfileNullParameters )
{
   int result = US_Memory::memory_profile( nullptr, nullptr, nullptr );
   EXPECT_GE( result, 0 ) << "Should return valid percentage with null parameters";
   EXPECT_LE( result, 100 ) << "Should return valid percentage with null parameters";
}

// ============================================================================
// EDGE CASES AND BOUNDARY CONDITIONS
// ============================================================================

TEST_F(TestUSMemoryUnit, MemoryProfileMultipleCallsStability) {
// Test stability across multiple calls
std::vector<int> totals, availables, percentages;

for (int i = 0; i < 3; i++) {
int avail, total, used;
int percent = US_Memory::memory_profile(&avail, &total, &used);

totals.push_back(total);
availables.push_back(avail);
percentages.push_back(percent);
}

// Total memory should be consistent
for (size_t i = 1; i < totals.size(); i++) {
EXPECT_EQ(totals[i], totals[0]) << "Total memory should be consistent";
}

// Available memory should not vary wildly
int min_avail = *std::min_element(availables.begin(), availables.end());
int max_avail = *std::max_element(availables.begin(), availables.end());
EXPECT_LT(max_avail - min_avail, totals[0] / 10)
<< "Available memory variation should be reasonable";
}

TEST_F( TestUSMemoryUnit, RssMaxKeepsTheLargestLongAndRaisesTheSmallest )
{
   const long int maxInput = std::numeric_limits<long int>::max();
   long int       rssmax   = maxInput;
   EXPECT_EQ( US_Memory::rss_max( rssmax ), maxInput );
   EXPECT_EQ( rssmax, maxInput );

   const long int minInput = std::numeric_limits<long int>::min();
   rssmax                  = minInput;
   const long int result   = US_Memory::rss_max( rssmax );
   EXPECT_GT( result, 0L );
   EXPECT_EQ( rssmax, result );
}

TEST_F(TestUSMemoryUnit, RssNowAfterLargeDeallocation) {
// Test RSS behavior after deallocating large memory block
long int rss_initial = US_Memory::rss_now();

// Allocate and immediately deallocate large block
const size_t large_size = 50 * 1024 * 1024; // 50MB
char* large_block = new char[large_size];

// Touch memory to ensure allocation
for (size_t i = 0; i < large_size; i += 4096) {
large_block[i] = 1;
}

long int rss_after_alloc = US_Memory::rss_now();
delete[] large_block;

long int rss_after_dealloc = US_Memory::rss_now();

// RSS should have increased during allocation
EXPECT_GE(rss_after_alloc, rss_initial)
<< "RSS should increase during large allocation";

// RSS after deallocation may or may not decrease (depends on OS behavior)
// But it should be reasonable (not negative or extremely large)
EXPECT_GT(rss_after_dealloc, 0L) << "RSS should remain positive after deallocation";
EXPECT_LT(rss_after_dealloc, rss_after_alloc + 10240L)
<< "RSS should not increase significantly after deallocation";
}

// This default probes the host; explicit SimCache settings stay in unit tests.
TEST_F( TestUSMemoryUnit, DefaultSimulationCacheBudgetIsBounded )
{
   US_Settings::set_debug_text( QStringList() );
   const qint64 bytes = US_SimCache::default_max_bytes();
   EXPECT_GE( bytes, 256LL * 1024 * 1024 );
   EXPECT_LE( bytes, 4096LL * 1024 * 1024 );
}
