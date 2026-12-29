//! \file test_us_dataIO_roundtrip.cpp
// AUC round trips, format precision, and writer validation.

#include "qt_test_base.h"
#include "us_dataIO.h"
#include "us_settings.h"

#include <QByteArray>
#include <QFile>
#include <QTemporaryDir>

#if defined(Q_OS_UNIX) && GTEST_HAS_DEATH_TEST
#include <csignal>
#include <cstdio>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace
{
// The 240-byte field reserves one byte for a null terminator.
constexpr int kStoredDescriptionLimit = 239;

// Readings and standard deviations are stored as 16-bit fractions of their
// respective ranges.
double quantizationBound(double minValue, double maxValue)
{
    return (maxValue - minValue) / 65535.0 / 2.0;
}

int bitmapBytes(int pointCount)
{
    return (pointCount + 7) / 8;
}

US_DataIO::Scan buildScan(int pointCount, double base, bool withStdDev)
{
    US_DataIO::Scan sc;
    sc.temperature = 20.5;
    sc.rpm         = 45000.0;
    sc.seconds     = 300;
    sc.omega2t     = 2.5e10;
    sc.wavelength  = 280.0;
    sc.delta_r     = 0.01;
    sc.nz_stddev   = withStdDev;

    for (int point = 0; point < pointCount; point++)
    {
        sc.rvalues << base + 0.05 * point;
        sc.stddevs << (withStdDev ? 0.001 * (point + 1) : 0.0);
    }

    sc.interpolated = QByteArray(bitmapBytes(pointCount), '\0');
    return sc;
}

US_DataIO::RawData buildRawData(int scanCount, int pointCount,
                                const char* type = "RA", bool withStdDev = false)
{
    US_DataIO::RawData data;
    memcpy(data.type, type, 2);
    memcpy(data.rawGUID, "fedcba9876543210", 16);
    data.cell        = 2;
    data.channel     = 'B';
    data.description = "AUC round-trip fixture";

    for (int point = 0; point < pointCount; point++)
        data.xvalues << 5.8 + 0.01 * point;

    for (int scan = 0; scan < scanCount; scan++)
        data.scanData << buildScan(pointCount, 0.2 + scan, withStdDev);

    return data;
}

// Writes a fixture and reads it back, returning the reader's verdict.
class RoundTrip
{
public:
    explicit RoundTrip(US_DataIO::RawData source)
    {
        EXPECT_TRUE(dir_.isValid());
        const QString file = dir_.path() + "/roundtrip.auc";
        result_ = US_DataIO::writeRawData(file, source);
        if (result_ == US_DataIO::OK)
            result_ = US_DataIO::readRawData(file, data_);
    }

    int result() const { return result_; }
    US_DataIO::RawData& data() { return data_; }

private:
    QTemporaryDir      dir_;
    US_DataIO::RawData data_;
    int                result_ = US_DataIO::OK;
};
}

// ---------------------------------------------------------------------------
// Shape and metadata
// ---------------------------------------------------------------------------

TEST(AucRoundTrip, EverySupportedDataTypeSurvivesTheRoundTrip)
{
    for (const char* type : { "RA", "IP", "RI", "FI", "WA", "WI" })
    {
        SCOPED_TRACE(type);
        RoundTrip trip(buildRawData(2, 8, type));
        ASSERT_EQ(trip.result(), US_DataIO::OK);
        EXPECT_EQ(QString::fromLatin1(trip.data().type, 2), QString::fromLatin1(type));
    }
}

TEST(AucRoundTrip, MetadataAndShapeAreCarriedThroughUnchanged)
{
    RoundTrip trip(buildRawData(5, 32));
    ASSERT_EQ(trip.result(), US_DataIO::OK);

    EXPECT_EQ(trip.data().cell, 2);
    EXPECT_EQ(trip.data().channel, 'B');
    EXPECT_EQ(trip.data().description, QString("AUC round-trip fixture"));
    EXPECT_EQ(QByteArray(trip.data().rawGUID, 16), QByteArray("fedcba9876543210"));
    EXPECT_EQ(trip.data().scanCount(), 5);
    EXPECT_EQ(trip.data().pointCount(), 32);
    EXPECT_EQ(trip.data().scanData[0].rvalues.size(), 32);
}

TEST(AucRoundTrip, TheLongestSafeDescriptionIsPreservedExactly)
{
    US_DataIO::RawData source = buildRawData(1, 8);
    source.description = QString(kStoredDescriptionLimit, QChar('D'));

    RoundTrip trip(source);
    ASSERT_EQ(trip.result(), US_DataIO::OK);
    EXPECT_EQ(trip.data().description.length(), kStoredDescriptionLimit);
    EXPECT_EQ(trip.data().description, QString(kStoredDescriptionLimit, QChar('D')));
}

// ---------------------------------------------------------------------------
// Reading values and quantization
// ---------------------------------------------------------------------------

TEST(AucRoundTrip, ReadingsReturnWithinTheSixteenBitQuantizationBound)
{
    US_DataIO::RawData source = buildRawData(3, 16);

    // The stored range spans every reading in every scan.
    double minValue = source.scanData[0].rvalues[0];
    double maxValue = minValue;
    for (const US_DataIO::Scan& sc : source.scanData)
        for (double value : sc.rvalues)
        {
            minValue = qMin(minValue, value);
            maxValue = qMax(maxValue, value);
        }

    const double bound = quantizationBound(minValue, maxValue);
    ASSERT_GT(bound, 0.0);

    RoundTrip trip(source);
    ASSERT_EQ(trip.result(), US_DataIO::OK);

    double worst = 0.0;
    for (int scan = 0; scan < source.scanCount(); scan++)
        for (int point = 0; point < source.scanData[scan].rvalues.size(); point++)
            worst = qMax(worst, qAbs(trip.data().scanData[scan].rvalues[point]
                                     - source.scanData[scan].rvalues[point]));

    // Allow half-step quantization error plus rounding of the stored endpoints.
    EXPECT_LE(worst, bound * 1.5)
        << "worst error " << worst << " exceeded the format bound " << bound;

    EXPECT_GT(worst, 0.0) << "expected quantization loss, saw an exact match";
}

TEST(AucRoundTrip, NonZeroStandardDeviationsAreStoredAndReturned)
{
    US_DataIO::RawData source = buildRawData(2, 16, "RA", /*withStdDev=*/true);

    double minSd = source.scanData[0].stddevs[0];
    double maxSd = minSd;
    for (const US_DataIO::Scan& sc : source.scanData)
        for (double value : sc.stddevs)
        {
            minSd = qMin(minSd, value);
            maxSd = qMax(maxSd, value);
        }

    RoundTrip trip(source);
    ASSERT_EQ(trip.result(), US_DataIO::OK);

    ASSERT_EQ(trip.data().scanCount(), 2);
    EXPECT_TRUE(trip.data().scanData[0].nz_stddev);
    ASSERT_EQ(trip.data().scanData[0].stddevs.size(), 16);

    const double bound = quantizationBound(minSd, maxSd);
    for (int point = 0; point < 16; point++)
        EXPECT_NEAR(trip.data().scanData[0].stddevs[point],
                    source.scanData[0].stddevs[point], bound * 1.5);
}

TEST(AucRoundTrip, AllZeroStandardDeviationsAreDroppedRatherThanStored)
{
    RoundTrip trip(buildRawData(2, 8, "RA", /*withStdDev=*/false));
    ASSERT_EQ(trip.result(), US_DataIO::OK);

    // The writer omits the second series entirely when the range is empty, and
    // the reader reports the absence rather than a vector of zeros.
    EXPECT_FALSE(trip.data().scanData[0].nz_stddev);
    EXPECT_TRUE(trip.data().scanData[0].stddevs.isEmpty());
}

TEST( AucRoundTrip, ConstantReadingsReturnExactly )
{
   // A zero data range must not divide by a zero quantization step.
   US_DataIO::RawData source = buildRawData( 2, 8 );
   for ( US_DataIO::Scan& sc : source.scanData )
   {
      sc.rvalues.fill( 0.0 );
   }

   RoundTrip trip( source );
   ASSERT_EQ( trip.result(), US_DataIO::OK );
   for ( const US_DataIO::Scan& sc : trip.data().scanData )
   {
      for ( double value : sc.rvalues )
      {
         EXPECT_EQ( value, 0.0 );
      }
   }
}

TEST( AucRoundTrip, ConstantNonZeroStandardDeviationsReturnExactly )
{
   US_DataIO::RawData source = buildRawData( 2, 8, "RA", /*withStdDev=*/true );
   for ( US_DataIO::Scan& sc : source.scanData )
   {
      sc.stddevs.fill( 0.002 );
   }

   RoundTrip trip( source );
   ASSERT_EQ( trip.result(), US_DataIO::OK );
   ASSERT_EQ( trip.data().scanData[0].stddevs.size(), 8 );
   for ( double value : trip.data().scanData[0].stddevs )
   {
      EXPECT_FLOAT_EQ( value, 0.002 );
   }
}

TEST( AucRoundTrip, AScanWithoutStandardDeviationsReadsBackAsZerosBesideOneWithThem )
{
   US_DataIO::RawData source = buildRawData( 2, 8, "RA", /*withStdDev=*/true );
   source.scanData[1].stddevs.clear();
   source.scanData[1].nz_stddev = false;

   RoundTrip trip( source );
   ASSERT_EQ( trip.result(), US_DataIO::OK );
   ASSERT_EQ( trip.data().scanCount(), 2 );

   // The stored range is 0 to 0.008, so half a step is below 1e-7.
   ASSERT_EQ( trip.data().scanData[0].stddevs.size(), 8 );
   for ( int point = 0; point < 8; point++ )
   {
      EXPECT_NEAR( trip.data().scanData[0].stddevs[point], source.scanData[0].stddevs[point], 1e-7 );
   }

   ASSERT_EQ( trip.data().scanData[1].stddevs.size(), 8 );
   for ( double value : trip.data().scanData[1].stddevs )
   {
      EXPECT_EQ( value, 0.0 );
   }

   // The readings after the scan without deviations are still aligned.
   for ( int point = 0; point < 8; point++ )
   {
      EXPECT_NEAR( trip.data().scanData[1].rvalues[point], source.scanData[1].rvalues[point], 1e-4 );
   }
}

TEST( AucRoundTrip, ZeroStandardDeviationsOfAnUnflaggedScanReadBackAsZeros )
{
   // The second scan keeps a full vector of zeros with its flag off.
   US_DataIO::RawData source = buildRawData( 2, 8, "RA", /*withStdDev=*/true );
   source.scanData[1].stddevs.fill( 0.0 );
   source.scanData[1].nz_stddev = false;

   RoundTrip trip( source );
   ASSERT_EQ( trip.result(), US_DataIO::OK );
   ASSERT_EQ( trip.data().scanData[1].stddevs.size(), 8 );
   for ( double value : trip.data().scanData[1].stddevs )
   {
      EXPECT_EQ( value, 0.0 );
   }
}

// ---------------------------------------------------------------------------
// Per-scan fields
// ---------------------------------------------------------------------------

TEST(AucRoundTrip, InterpolationBitmapSurvivesAcrossMultipleBytes)
{
    const int points = 20;                       // three bytes of flags
    US_DataIO::RawData source = buildRawData(1, points);

    QByteArray flags(bitmapBytes(points), '\0');
    ASSERT_EQ(flags.size(), 3);
    flags[0] = '\xa5';
    flags[1] = '\x00';
    flags[2] = '\x0f';
    source.scanData[0].interpolated = flags;

    RoundTrip trip(source);
    ASSERT_EQ(trip.result(), US_DataIO::OK);
    EXPECT_EQ(trip.data().scanData[0].interpolated, flags);
}

TEST(AucRoundTrip, WavelengthQuantizesToATenthOfANanometre)
{
    US_DataIO::RawData source = buildRawData(1, 8);
    source.scanData[0].wavelength = 280.37;

    RoundTrip trip(source);
    ASSERT_EQ(trip.result(), US_DataIO::OK);

    // Stored as qRound(wavelength * 10) in 16 bits, so 280.37 -> 2804 -> 280.4.
    EXPECT_NEAR(trip.data().scanData[0].wavelength, 280.4, 1.0e-9);
}

TEST(AucRoundTrip, FractionalSecondsAreTruncatedToWholeSeconds)
{
    US_DataIO::RawData source = buildRawData(1, 8);
    source.scanData[0].seconds = 123.9;

    RoundTrip trip(source);
    ASSERT_EQ(trip.result(), US_DataIO::OK);

    // seconds is cast to quint32 on write, so the fraction is discarded rather
    // than rounded.
    EXPECT_NEAR(trip.data().scanData[0].seconds, 123.0, 1.0e-9);
}

TEST(AucRoundTrip, ScanMetadataReturnsWithinFloatPrecision)
{
    US_DataIO::RawData source = buildRawData(1, 8);
    source.scanData[0].temperature = 20.123;
    source.scanData[0].omega2t     = 2.5e10;
    source.scanData[0].delta_r     = 0.0125;

    RoundTrip trip(source);
    ASSERT_EQ(trip.result(), US_DataIO::OK);

    // These fields are stored as 32-bit floats, so the tolerance is relative.
    EXPECT_NEAR(trip.data().scanData[0].temperature, 20.123, 1.0e-5);
    EXPECT_NEAR(trip.data().scanData[0].omega2t, 2.5e10, 2.5e10 * 1.0e-6);
    EXPECT_NEAR(trip.data().scanData[0].delta_r, 0.0125, 1.0e-8);
}

TEST(AucRoundTrip, RpmIsRoundedToTheSpeedResolutionOnRead)
{
    US_DataIO::RawData source = buildRawData(1, 8);
    source.scanData[0].rpm = 45130.0;

    RoundTrip trip(source);
    ASSERT_EQ(trip.result(), US_DataIO::OK);

    EXPECT_NEAR(trip.data().scanData[0].rpm, 45100.0, 1.0e-9);
}

// ---------------------------------------------------------------------------
// Radii
// ---------------------------------------------------------------------------

TEST(AucRoundTrip, UniformRadiiAreReconstructedFromTheStoredOriginAndSpacing)
{
    US_DataIO::RawData source = buildRawData(1, 8);

    RoundTrip trip(source);
    ASSERT_EQ(trip.result(), US_DataIO::OK);
    ASSERT_EQ(trip.data().xvalues.size(), 8);

    for (int point = 0; point < 8; point++)
        EXPECT_NEAR(trip.data().xvalues[point], source.xvalues[point], 1.0e-5)
            << "at point " << point;
}

TEST(AucRoundTrip, AnAxisAccumulatedByRepeatedAdditionIsStillUniformEnough)
{
    // Producers build the axis by adding the step over and over, so successive
    // differences drift by rounding.  That must not read as non-uniform.
    US_DataIO::RawData source = buildRawData(1, 500);
    source.xvalues.clear();

    double radius = 5.8;
    for (int point = 0; point < 500; point++)
    {
        source.xvalues << radius;
        radius += 0.001;
    }

    RoundTrip trip(source);
    ASSERT_EQ(trip.result(), US_DataIO::OK);
    EXPECT_EQ(trip.data().pointCount(), 500);
}

TEST(AucRoundTrip, AnEndpointSnappedOntoTheCellBottomIsStillAccepted)
{
    const double meniscus = 5.8;
    const double bottom   = 7.2005;
    const double radinc   = 0.001;
    const int    points   = qRound((bottom - meniscus) / radinc) + 1;

    US_DataIO::RawData source = buildRawData(1, points);
    source.xvalues.clear();

    double radius = meniscus;
    for (int point = 0; point < points - 1; point++)
    {
        source.xvalues << radius;
        radius += radinc;
    }
    source.xvalues << bottom;

    // The snapped point sits half a step off the grid it would be rebuilt on.
    const double displaced = qAbs(source.xvalues.last()
                                  - (meniscus + radinc * (points - 1)));
    ASSERT_GT(displaced, radinc * 0.4);
    ASSERT_LT(displaced, radinc);

    RoundTrip trip(source);
    ASSERT_EQ(trip.result(), US_DataIO::OK);
    EXPECT_EQ(trip.data().pointCount(), points);
}

TEST(AucRoundTrip, NonUniformRadiiAreRejectedRatherThanSilentlyResampled)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    US_DataIO::RawData source = buildRawData(1, 5);

    // Spacing that widens along the sweep.  Only the first gap can be stored.
    source.xvalues.clear();
    source.xvalues << 5.80 << 5.81 << 5.83 << 5.86 << 5.90;

    const QString path = dir.path() + "/non-uniform.auc";
    EXPECT_EQ(US_DataIO::writeRawData(path, source), US_DataIO::NOT_USDATA);
    EXPECT_FALSE(QFile::exists(path));

    // A flat or descending axis is rejected for the same reason, and could not
    // be read back in any case -- the reader requires an ascending spacing.
    US_DataIO::RawData flat = buildRawData(1, 8);
    flat.xvalues.fill(5.8);

    const QString flatPath = dir.path() + "/flat-radii.auc";
    EXPECT_EQ(US_DataIO::writeRawData(flatPath, flat), US_DataIO::NOT_USDATA);
    EXPECT_FALSE(QFile::exists(flatPath));
}

TEST(AucRoundTrip, AnAbsentInterpolationBitmapMeansNoPointIsInterpolated)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    US_DataIO::RawData source = buildRawData(2, 20);
    for (int scan = 0; scan < source.scanData.size(); scan++)
        source.scanData[scan].interpolated.clear();

    const QString path = dir.path() + "/no-bitmap.auc";
    ASSERT_EQ(US_DataIO::writeRawData(path, source), US_DataIO::OK);

    US_DataIO::RawData read;
    ASSERT_EQ(US_DataIO::readRawData(path, read), US_DataIO::OK);

    ASSERT_EQ(read.scanCount(), 2);
    for (int scan = 0; scan < read.scanCount(); scan++)
    {
        EXPECT_EQ(read.scanData[scan].interpolated,
                  QByteArray(bitmapBytes(20), '\0')) << "scan " << scan;
    }
}

TEST(AucRoundTrip, AnInterpolationBitmapShorterThanItsReadingsIsRejected)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    US_DataIO::RawData source = buildRawData(1, 20);
    // The bitmap is one byte short.
    source.scanData[0].interpolated = QByteArray(bitmapBytes(20) - 1, '\0');

    const QString path = dir.path() + "/short-bitmap.auc";
    EXPECT_EQ(US_DataIO::writeRawData(path, source), US_DataIO::NOT_USDATA);

    EXPECT_FALSE(QFile::exists(path));
}

TEST(AucRoundTrip, AnOversizedInterpolationBitmapIsTruncatedToTheReadings)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    US_DataIO::RawData source = buildRawData(1, 20);
    source.scanData[0].interpolated = QByteArray(bitmapBytes(20) + 4, '\0');

    const QString path = dir.path() + "/long-bitmap.auc";
    ASSERT_EQ(US_DataIO::writeRawData(path, source), US_DataIO::OK);

    US_DataIO::RawData read;
    ASSERT_EQ(US_DataIO::readRawData(path, read), US_DataIO::OK);

    EXPECT_EQ(read.scanData[0].interpolated.size(), bitmapBytes(20));
}

TEST(AucRoundTrip, ADatasetWithFewerThanTwoRadiiIsRejected)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    US_DataIO::RawData single = buildRawData(1, 1);
    const QString singlePath = dir.path() + "/one-radius.auc";
    EXPECT_EQ(US_DataIO::writeRawData(singlePath, single), US_DataIO::NODATA);
    EXPECT_FALSE(QFile::exists(singlePath));

    US_DataIO::RawData none = buildRawData(1, 8);
    none.xvalues.clear();
    const QString nonePath = dir.path() + "/no-radii.auc";
    EXPECT_EQ(US_DataIO::writeRawData(nonePath, none), US_DataIO::NODATA);
    EXPECT_FALSE(QFile::exists(nonePath));
}

TEST(AucRoundTrip, ADescriptionAtTheFieldWidthIsTruncatedRatherThanLeftUnterminated)
{
    US_DataIO::RawData source = buildRawData(1, 8);
    source.description = QString(240, QChar('D'));

    RoundTrip trip(source);
    ASSERT_EQ(trip.result(), US_DataIO::OK);

    EXPECT_EQ(trip.data().description.size(), kStoredDescriptionLimit);
    EXPECT_EQ(trip.data().description, QString(kStoredDescriptionLimit, QChar('D')));
}

TEST(AucRoundTrip, ADescriptionFarLongerThanTheFieldIsTruncatedToTheSameLength)
{
    US_DataIO::RawData source = buildRawData(1, 8);
    source.description = QString(1000, QChar('E'));

    RoundTrip trip(source);
    ASSERT_EQ(trip.result(), US_DataIO::OK);

    EXPECT_EQ(trip.data().description, QString(kStoredDescriptionLimit, QChar('E')));
}

TEST(AucRoundTrip, RejectedWritesPreserveAnExistingFile)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.path() + "/existing.auc";
    auto valid = buildRawData(1, 8);
    ASSERT_EQ(US_DataIO::writeRawData(path, valid), US_DataIO::OK);
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QByteArray original = file.readAll();
    file.close();

    for (int invalidCase = 0; invalidCase < 3; ++invalidCase)
    {
        auto invalid = valid;
        if (invalidCase == 0) invalid.xvalues.resize(1);
        if (invalidCase == 1) invalid.xvalues[3] += 0.002;
        if (invalidCase == 2)
        {
            invalid = buildRawData(1, 20);
            invalid.scanData[0].interpolated.resize(1);
        }
        EXPECT_NE(US_DataIO::writeRawData(path, invalid), US_DataIO::OK);
        ASSERT_TRUE(file.open(QIODevice::ReadOnly));
        EXPECT_EQ(file.readAll(), original);
        file.close();
    }
}

TEST(AucRoundTrip, InteriorRadiusDeviationsAreRejected)
{
    for (double offset : { -0.25, 0.25, 1.0, -1.5 })
    {
        auto source = buildRawData(1, 8);
        source.xvalues[3] += offset * 0.01;
        RoundTrip trip(source);
        EXPECT_EQ(trip.result(), US_DataIO::NOT_USDATA) << offset;
    }
}

TEST(AucRoundTrip, EndpointAdjustmentIsLimitedToHalfAStep)
{
    for (double offset : { -0.5, 0.5, -0.501, 0.501 })
    {
        auto source = buildRawData(1, 8);
        source.xvalues.last() += offset * 0.01;
        RoundTrip trip(source);
        EXPECT_EQ(trip.result(), qAbs(offset) <= 0.5
                  ? US_DataIO::OK : US_DataIO::NOT_USDATA) << offset;
    }
}

#if defined(Q_OS_UNIX) && GTEST_HAS_DEATH_TEST
TEST(AucWriteFailure, FileSizeLimitPreservesTheDestination)
{
    ::testing::GTEST_FLAG(death_test_style) = "threadsafe";
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.path() + "/existing.auc";
    const QByteArray original("existing destination");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(original), original.size());
    file.close();

    // Small writes fail on flush; larger writes exceed the buffer while writing.
    for (int points : { 8, 32768 })
    {
        auto source = buildRawData(1, points);
        ASSERT_EXIT({
            struct rlimit limit;
            if (getrlimit(RLIMIT_FSIZE, &limit) != 0) _exit(2);
            limit.rlim_cur = 128;
            if (setrlimit(RLIMIT_FSIZE, &limit) != 0) _exit(3);
            signal(SIGXFSZ, SIG_IGN);
            const int status = US_DataIO::writeRawData(path, source);
            if (status != US_DataIO::CANTWRITE)
            {
                fprintf(stderr, "points=%d write status=%d\n", points, status);
                _exit(4);
            }
            if (!file.open(QIODevice::ReadOnly)) _exit(5);
            if (file.readAll() != original) _exit(6);
            file.close();
            if (QDir(dir.path()).entryList(QDir::Files | QDir::Hidden)
                != QStringList("existing.auc")) _exit(7);
            dir.remove();
            _exit(0);
        }, ::testing::ExitedWithCode(0), "");
    }
}
#endif
