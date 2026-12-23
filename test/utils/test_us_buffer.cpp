//! \file test_us_buffer.cpp
#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_buffer.h"
#include "us_constants.h"
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QXmlStreamWriter>
#include <cstring>
#include <limits>

using ::testing::_;
using ::testing::DoAll;
using ::testing::DoubleEq;
using ::testing::DoubleNear;
using ::testing::Eq;
using ::testing::InSequence;
using ::testing::Return;
using ::testing::SetArgReferee;
using ::testing::StrictMock;

class US_BufferComponentTest : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         setupValidComponent();
      }

      void setupValidComponent()
      {
         component.componentID = "1";
         component.name        = "NaCl";
         component.unit        = "M";
         component.range       = "0.0 - 1.0";
         component.grad_form   = false;

         // Initialize coefficients
         for ( int i = 0; i < 6; i++ )
         {
            component.dens_coeff[i] = 1.0 + i * 0.1;
            component.visc_coeff[i] = 2.0 + i * 0.1;
         }
      }

      US_BufferComponent component;
};

class US_BufferTest : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         setupValidBuffer();
      }

      void setupValidBuffer()
      {
         buffer.person                  = "Test User";
         buffer.bufferID                = "1";
         buffer.GUID                    = "test-guid-123";
         buffer.description             = "Test Buffer";
         buffer.compressibility         = 4.6e-10;
         buffer.pH                      = 7.4;
         buffer.density                 = DENS_20W;
         buffer.viscosity               = VISC_20W;
         buffer.manual                  = false;
         buffer.replace_spectrum        = false;
         buffer.new_or_changed_spectrum = false;

         // Add a test component
         US_BufferComponent comp;
         comp.componentID = "1";
         comp.name        = "NaCl";
         comp.unit        = "M";
         for ( int i = 0; i < 6; i++ )
         {
            comp.dens_coeff[i] = 1.0 + i * 0.1;
            comp.visc_coeff[i] = 2.0 + i * 0.1;
         }

         buffer.component.append( comp );
         buffer.componentIDs.append( "1" );
         buffer.concentration.append( 0.15 );

         // Add test spectrum data
         buffer.extinction[280.0]   = 1.5;
         buffer.extinction[250.0]   = 2.0;
         buffer.refraction[280.0]   = 0.1;
         buffer.fluorescence[350.0] = 0.5;
      }

      US_Buffer buffer;
};

// US_BufferComponent Tests

TEST_F(US_BufferComponentTest, DefaultConstruction) {
US_BufferComponent comp;

EXPECT_TRUE(comp.componentID.isEmpty());
EXPECT_TRUE(comp.name.isEmpty());
EXPECT_TRUE(comp.unit.isEmpty());
EXPECT_TRUE( comp.range.isEmpty() );
EXPECT_FALSE(comp.grad_form);

for ( int i = 0; i < 6; i++ )
{
   EXPECT_THAT( comp.dens_coeff[i], DoubleEq( 0.0 ) ) << "dens_coeff[" << i << "]";
   EXPECT_THAT( comp.visc_coeff[i], DoubleEq( 0.0 ) ) << "visc_coeff[" << i << "]";
}
}

TEST_F( US_BufferTest, SpectrumConsumesFiniteRowsWithExactQueryAndColumnContract )
{
   StrictMock<US_DB2_Mock> db;
   const QStringList       query{ "get_spectrum", "1", "Buffer", "Extinction" };
   {
      InSequence sequence;
      EXPECT_CALL( db, query( ::testing::Matcher<const QStringList&>( Eq( query ) ) ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( 260.0 ) ) );
      EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( 0.25 ) ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( 280.0 ) ) );
      EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( 0.75 ) ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
   }
   buffer.extinction.clear();
   buffer.getSpectrum( &db, "Extinction" );
   ASSERT_EQ( buffer.extinction.size(), 2 );
   EXPECT_DOUBLE_EQ( buffer.extinction.value( 260.0 ), 0.25 );
   EXPECT_DOUBLE_EQ( buffer.extinction.value( 280.0 ), 0.75 );
}

TEST_F( US_BufferTest, EmptySpectrumDoesNotReadNonexistentColumns )
{
   StrictMock<US_DB2_Mock> db;
   const QStringList       query{ "get_spectrum", "1", "Buffer", "Extinction" };
   InSequence              sequence;
   EXPECT_CALL( db, query( ::testing::Matcher<const QStringList&>( Eq( query ) ) ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
   EXPECT_CALL( db, value( _ ) ).Times( 0 );
   buffer.extinction.clear();
   buffer.getSpectrum( &db, "Extinction" );
   EXPECT_TRUE( buffer.extinction.isEmpty() );
}

TEST_F( US_BufferTest, DiskLoadReplacesHeldSpectra )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );
   const QString file = dir.filePath( "B0000001.xml" );

   US_Buffer     source;
   source.GUID         = "disk-guid";
   source.description  = "From disk";
   source.extinction   = { { 260.0, 0.3 } };
   source.fluorescence = { { 400.0, 0.2 } };
   ASSERT_TRUE( source.writeToDisk( file ) );

   ASSERT_TRUE( buffer.readFromDisk( file ) );
   EXPECT_EQ( QString( "From disk" ), buffer.description );
   EXPECT_EQ( source.extinction, buffer.extinction );
   EXPECT_TRUE( buffer.refraction.isEmpty() );
   EXPECT_EQ( source.fluorescence, buffer.fluorescence );
}

TEST_F( US_BufferTest, MalformedOrIncompleteDiskFileFailsAndLeavesBufferUnchanged )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );
   const US_Buffer  before = buffer;

   const QByteArray bodies[] = {
      // Truncated inside the spectrum
      "<?xml version='1.0'?><BufferData version='1.0'>"
      "<buffer id='0' guid='partial-guid' description='partial' ph='5.0'>"
      "<component id='9' concentration='0.5'/><spectrum><extinction wavelength='300.0' value='1.0e+00'/>",
      // Well-formed, but no buffer element
      "<?xml version='1.0'?><BufferData version='1.0'/>",
   };

   for ( const QByteArray& body : bodies )
   {
      SCOPED_TRACE( body.constData() );
      const QString file = dir.filePath( "B0000001.xml" );
      QFile         out( file );
      ASSERT_TRUE( out.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
      ASSERT_EQ( body.size(), out.write( body ) );
      out.close();

      EXPECT_FALSE( buffer.readFromDisk( file ) );
      EXPECT_EQ( before.bufferID, buffer.bufferID );
      EXPECT_EQ( before.GUID, buffer.GUID );
      EXPECT_EQ( before.description, buffer.description );
      EXPECT_DOUBLE_EQ( before.pH, buffer.pH );
      EXPECT_EQ( before.componentIDs, buffer.componentIDs );
      EXPECT_EQ( before.concentration, buffer.concentration );
      EXPECT_EQ( before.extinction, buffer.extinction );
      EXPECT_EQ( before.refraction, buffer.refraction );
      EXPECT_EQ( before.fluorescence, buffer.fluorescence );
   }
}

TEST( US_CosedComponentTest, EqualityChecksNameAndAllCoefficients )
{
   US_CosedComponent base;
   base.id                   = 1;
   base.componentID          = "1";
   base.GUID                 = "guid-a";
   base.name                 = "Sucrose";
   base.s_coeff              = 2.1e-13;
   base.d_coeff              = 5.2e-6;
   base.vbar                 = 0.618;
   base.conc                 = 0.5;
   base.overlaying           = true;
   base.concentration_offset = 0.1;
   for ( int i = 0; i < 6; ++i )
   {
      base.dens_coeff[i] = 1.0 + i * 0.1;
      base.visc_coeff[i] = 2.0 + i * 0.1;
   }

   US_CosedComponent copy = base.clone();
   EXPECT_TRUE( base == copy );
   EXPECT_FALSE( base != copy );

   {
      US_CosedComponent diff = copy;
      diff.name              = "Ficoll";
      EXPECT_NE( base, diff );
   }
   {
      US_CosedComponent diff = copy;
      diff.dens_coeff[3] += 1e-6;
      EXPECT_NE( base, diff );
   }
   {
      US_CosedComponent diff = copy;
      diff.visc_coeff[4] += 1e-6;
      EXPECT_NE( base, diff );
   }
   {
      US_CosedComponent diff = copy;
      diff.s_coeff += 1e-15;
      EXPECT_NE( base, diff );
   }
   {
      US_CosedComponent diff = copy;
      diff.d_coeff += 1e-9;
      EXPECT_NE( base, diff );
   }
   {
      US_CosedComponent diff = copy;
      diff.vbar += 1e-6;
      EXPECT_NE( base, diff );
   }
   {
      US_CosedComponent diff = copy;
      diff.conc += 0.01;
      EXPECT_NE( base, diff );
   }
   {
      US_CosedComponent diff = copy;
      diff.overlaying        = false;
      EXPECT_NE( base, diff );
   }
   {
      US_CosedComponent diff = copy;
      diff.concentration_offset += 0.01;
      EXPECT_NE( base, diff );
   }
}

TEST( US_CosedComponentTest, EqualityDistinguishesSubMillimolarConcentrations )
{
   US_CosedComponent a;
   a.name = "Sucrose";
   a.conc = 0.0005;

   US_CosedComponent b = a.clone();
   b.conc              = 0.0010;

   EXPECT_TRUE( a != b );
   EXPECT_FALSE( a == b );
}

TEST_F( US_BufferTest, XmlRoundTripPreservesHighPrecisionCosedComponents )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );
   const QString     file = dir.filePath( "B0000002.xml" );

   US_CosedComponent upper;
   upper.componentID = "10";
   upper.GUID        = "cosed-upper-guid";
   upper.name        = "CsCl";
   upper.conc        = 0.000512345678901;
   upper.s_coeff     = 1.23456789012e-13;
   upper.d_coeff     = 9.87654321098e-6;
   upper.vbar        = 0.251234567891;
   upper.overlaying  = true;
   for ( int i = 0; i < 6; ++i )
   {
      upper.dens_coeff[i] = 0.123456789012 * ( i + 1 );
      upper.visc_coeff[i] = 0.234567890123 * ( i + 1 );
   }

   US_CosedComponent lower;
   lower.GUID       = "cosed-lower-guid";
   lower.name       = "Sucrose";
   lower.conc       = 0.123456789012;
   lower.s_coeff    = 3.45678901234e-13;
   lower.d_coeff    = 4.56789012345e-6;
   lower.vbar       = 0.61803398875;
   lower.overlaying = false;
   for ( int i = 0; i < 6; ++i )
   {
      lower.dens_coeff[i] = 1.00000012345 + 1e-6 * i;
      lower.visc_coeff[i] = 2.00000012345 + 1e-6 * i;
   }

   US_Buffer source;
   source.GUID        = "cosed-buffer-guid";
   source.description = "Cosed RoundTrip";
   source.cosed_component << upper << lower;
   ASSERT_TRUE( source.writeToDisk( file ) );

   US_Buffer loaded;
   ASSERT_TRUE( loaded.readFromDisk( file ) );
   ASSERT_EQ( 2, loaded.cosed_component.size() );
   EXPECT_EQ( ( QStringList{ "10", "1" } ), loaded.cosed_componentIDs );

   const US_CosedComponent& u = loaded.cosed_component[0];
   EXPECT_EQ( QString( "10" ), u.componentID );
   EXPECT_EQ( upper.GUID, u.GUID );
   EXPECT_EQ( upper.name, u.name );
   EXPECT_TRUE( u.overlaying );
   EXPECT_NEAR( upper.conc, u.conc, 1e-14 );
   EXPECT_NEAR( upper.s_coeff, u.s_coeff, 1e-23 );
   EXPECT_NEAR( upper.d_coeff, u.d_coeff, 1e-16 );
   EXPECT_NEAR( upper.vbar, u.vbar, 1e-11 );
   for ( int i = 0; i < 6; ++i )
   {
      EXPECT_NEAR( upper.dens_coeff[i], u.dens_coeff[i], 1e-11 );
      EXPECT_NEAR( upper.visc_coeff[i], u.visc_coeff[i], 1e-11 );
   }

   const US_CosedComponent& l = loaded.cosed_component[1];
   EXPECT_EQ( QString( "1" ), l.componentID );
   EXPECT_EQ( lower.GUID, l.GUID );
   EXPECT_EQ( lower.name, l.name );
   EXPECT_FALSE( l.overlaying );
   EXPECT_NEAR( lower.conc, l.conc, 1e-12 );
   EXPECT_NEAR( lower.s_coeff, l.s_coeff, 1e-23 );
   EXPECT_NEAR( lower.d_coeff, l.d_coeff, 1e-16 );
   EXPECT_NEAR( lower.vbar, l.vbar, 1e-11 );
   for ( int i = 0; i < 6; ++i )
   {
      EXPECT_NEAR( lower.dens_coeff[i], l.dens_coeff[i], 1e-10 );
      EXPECT_NEAR( lower.visc_coeff[i], l.visc_coeff[i], 1e-10 );
   }
}

TEST_F( US_BufferTest, DiskReadIgnoresUnknownAndMissingCosedComponentAttributes )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );
   const QString    file = dir.filePath( "B0000003.xml" );
   const QByteArray body = "<?xml version='1.0'?><BufferData version='1.0'>"
                           "<buffer id='0' guid='g1' description='tolerant' ph='7.0'>"
                           "<cosed_component id='3' name='Partial' unknownAttr='ignored'>"
                           "<unknownChild foo='bar'/>"
                           "<densityCoefficients c0='1.0' c2='0.5' extra='9'/>"
                           "</cosed_component>"
                           "<cosed_component id='4' name='SelfClosing' concentration='0.25' overlaying='1'/>"
                           "<spectrum/></buffer></BufferData>";

   QFile            out( file );
   ASSERT_TRUE( out.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
   ASSERT_EQ( body.size(), out.write( body ) );
   out.close();

   ASSERT_TRUE( buffer.readFromDisk( file ) );
   ASSERT_EQ( 2, buffer.cosed_component.size() );
   EXPECT_EQ( ( QStringList{ "3", "4" } ), buffer.cosed_componentIDs );
   EXPECT_EQ( QString( "Partial" ), buffer.cosed_component[0].name );
   EXPECT_DOUBLE_EQ( 0.0, buffer.cosed_component[0].conc );
   EXPECT_FALSE( buffer.cosed_component[0].overlaying );
   EXPECT_DOUBLE_EQ( 1.0, buffer.cosed_component[0].dens_coeff[0] );
   EXPECT_DOUBLE_EQ( 0.0, buffer.cosed_component[0].dens_coeff[1] );
   EXPECT_DOUBLE_EQ( 0.5, buffer.cosed_component[0].dens_coeff[2] );
   EXPECT_EQ( QString( "SelfClosing" ), buffer.cosed_component[1].name );
   EXPECT_DOUBLE_EQ( 0.25, buffer.cosed_component[1].conc );
   EXPECT_TRUE( buffer.cosed_component[1].overlaying );
}

TEST_F( US_BufferTest, SplitCosedLayersPartitionsUpperLowerEqualAndSubMillimolarGradients )
{
   auto makeComp = []( const QString& name, double conc, bool overlaying, double dens1 = 0.0 )
   {
      US_CosedComponent cc;
      cc.name          = name;
      cc.conc          = conc;
      cc.overlaying    = overlaying;
      cc.dens_coeff[0] = 1.0;
      cc.dens_coeff[1] = dens1;
      return cc;
   };

   const QList<US_CosedComponent> comps{
      makeComp( "UpperOnly", 0.2, true ),
      makeComp( "LowerOnly", 0.3, false ),
      makeComp( "Equal", 0.4, false, 0.0 ),
      makeComp( "Equal", 0.4, true, 0.05 ),
      makeComp( "UpperExcess", 0.6, true ),
      makeComp( "UpperExcess", 0.15, false ),
      makeComp( "LowerExcess", 0.1, true ),
      makeComp( "LowerExcess", 0.35, false ),
      // 0.5 mM gradient must not collapse to equal_cosed
      makeComp( "SubMmGrad", 0.001, true ),
      makeComp( "SubMmGrad", 0.0005, false ),
      makeComp( "SubMmUpperOnly", 0.0005, true ),
      makeComp( "SubMmZeroDiff", 0.0005, false ),
   };

   QMap<QString, US_CosedComponent> upper;
   QMap<QString, US_CosedComponent> lower;
   QMap<QString, US_CosedComponent> equal;
   upper["stale"] = US_CosedComponent();
   lower["stale"] = US_CosedComponent();
   equal["stale"] = US_CosedComponent();

   QString error = "stale error";
   ASSERT_TRUE( US_Buffer::split_cosed_layers( comps, upper, lower, equal, &error ) );
   EXPECT_TRUE( error.isEmpty() );

   ASSERT_EQ( 4, upper.size() );
   ASSERT_EQ( 3, lower.size() );
   ASSERT_EQ( 1, equal.size() );

   EXPECT_TRUE( upper["UpperOnly"].overlaying );
   EXPECT_DOUBLE_EQ( 0.2, upper["UpperOnly"].conc );
   EXPECT_DOUBLE_EQ( 0.0, upper["UpperOnly"].concentration_offset );

   EXPECT_FALSE( lower["LowerOnly"].overlaying );
   EXPECT_DOUBLE_EQ( 0.3, lower["LowerOnly"].conc );
   EXPECT_DOUBLE_EQ( 0.0, lower["LowerOnly"].concentration_offset );

   EXPECT_FALSE( equal["Equal"].overlaying );
   EXPECT_DOUBLE_EQ( 0.4, equal["Equal"].conc );
   EXPECT_DOUBLE_EQ( 0.0, equal["Equal"].concentration_offset );
   EXPECT_DOUBLE_EQ( 0.05, equal["Equal"].dens_coeff[1] );

   EXPECT_TRUE( upper["UpperExcess"].overlaying );
   EXPECT_DOUBLE_EQ( 0.45, upper["UpperExcess"].conc );
   EXPECT_DOUBLE_EQ( 0.15, upper["UpperExcess"].concentration_offset );

   EXPECT_FALSE( lower["LowerExcess"].overlaying );
   EXPECT_DOUBLE_EQ( 0.25, lower["LowerExcess"].conc );
   EXPECT_DOUBLE_EQ( 0.1, lower["LowerExcess"].concentration_offset );

   EXPECT_TRUE( upper["SubMmGrad"].overlaying );
   EXPECT_DOUBLE_EQ( 0.0005, upper["SubMmGrad"].conc );
   EXPECT_DOUBLE_EQ( 0.0005, upper["SubMmGrad"].concentration_offset );

   EXPECT_TRUE( upper["SubMmUpperOnly"].overlaying );
   EXPECT_DOUBLE_EQ( 0.0005, upper["SubMmUpperOnly"].conc );

   EXPECT_FALSE( lower["SubMmZeroDiff"].overlaying );
   EXPECT_DOUBLE_EQ( 0.0005, lower["SubMmZeroDiff"].conc );

   // Order independence
   QList<US_CosedComponent> reversed;
   for ( int i = comps.size() - 1; i >= 0; --i )
   {
      reversed << comps[i];
   }
   QMap<QString, US_CosedComponent> upperRev, lowerRev, equalRev;
   ASSERT_TRUE( US_Buffer::split_cosed_layers( reversed, upperRev, lowerRev, equalRev ) );
   EXPECT_EQ( upper, upperRev );
   EXPECT_EQ( lower, lowerRev );
   EXPECT_EQ( equal, equalRev );
}

TEST_F( US_BufferTest, DiskReadRejectsMalformedNonFiniteAndOversizedCosedXmlWithoutReplacingBuffer )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );

   US_CosedComponent existing;
   existing.componentID = "7";
   existing.GUID        = "existing-guid";
   existing.name        = "ExistingSucrose";
   existing.conc        = 0.25;
   existing.d_coeff     = 5.2e-6;
   buffer.cosed_component << existing;
   buffer.cosed_componentIDs << "7";
   const US_Buffer before = buffer;

   const struct
   {
         const char* label;
         QByteArray  xml;
         const char* expected;
   } invalidCases[]{
      { "comma decimal diffusion",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl' diffusionCoefficient='18,0'/>"
        "<spectrum/></buffer></BufferData>",
        "18,0" },
      { "non-numeric concentration",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl' concentration='abc'/>"
        "<spectrum/></buffer></BufferData>",
        "abc" },
      { "empty sedimentation",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl' sedimentationCoefficient=''/>"
        "<spectrum/></buffer></BufferData>",
        "sedimentationCoefficient" },
      { "NaN vbar",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl' vbar='NaN'/>"
        "<spectrum/></buffer></BufferData>",
        "NaN" },
      { "inf diffusion",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl' diffusionCoefficient='inf'/>"
        "<spectrum/></buffer></BufferData>",
        "inf" },
      { "negative inf concentration",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl' concentration='-inf'/>"
        "<spectrum/></buffer></BufferData>",
        "-inf" },
      { "malformed density coefficient",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl'><densityCoefficients c0='1,0'/></cosed_component>"
        "<spectrum/></buffer></BufferData>",
        "density coefficient \"c0\" \"1,0\"" },
      { "NaN viscosity coefficient",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl'><viscosityCoefficients c3='NaN'/></cosed_component>"
        "<spectrum/></buffer></BufferData>",
        "viscosity coefficient \"c3\" \"NaN\"" },
      { "inf density coefficient",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl'><densityCoefficients c5='inf'/></cosed_component>"
        "<spectrum/></buffer></BufferData>",
        "density coefficient \"c5\" \"inf\"" },
      { "oversized density c6",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl'>"
        "<densityCoefficients c0='1' c1='2' c2='3' c3='4' c4='5' c5='6' c6='7'/>"
        "</cosed_component><spectrum/></buffer></BufferData>",
        "density coefficient \"c6\" \"7\"" },
      { "oversized viscosity c7",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl'>"
        "<viscosityCoefficients c0='1' c7='2'/>"
        "</cosed_component><spectrum/></buffer></BufferData>",
        "viscosity coefficient \"c7\" \"2\"" },
      { "non-numeric density coefficient",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl'><densityCoefficients c0='abc'/></cosed_component>"
        "<spectrum/></buffer></BufferData>",
        "density coefficient \"c0\" \"abc\"" },
      { "truncated cosed component",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl'><densityCoefficients c0='1'/>",
        "Premature end of document" },
      { "mismatched tag inside cosed component",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl'></buffer></BufferData>",
        "tag mismatch" },
   };

   for ( const auto& tc : invalidCases )
   {
      SCOPED_TRACE( tc.label );
      const QString file = dir.filePath( "invalid_cosed.xml" );
      QFile         out( file );
      ASSERT_TRUE( out.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
      ASSERT_EQ( tc.xml.size(), out.write( tc.xml ) );
      out.close();

      QString error = "stale";
      EXPECT_FALSE( buffer.readFromDisk( file, &error ) );
      EXPECT_TRUE( error.contains( "CsCl" ) ) << error.toStdString();
      EXPECT_TRUE( error.contains( tc.expected ) ) << error.toStdString();
      EXPECT_EQ( before.bufferID, buffer.bufferID );
      EXPECT_EQ( before.GUID, buffer.GUID );
      EXPECT_EQ( before.description, buffer.description );
      EXPECT_EQ( before.cosed_componentIDs, buffer.cosed_componentIDs );
      EXPECT_EQ( before.cosed_component, buffer.cosed_component );
   }
}

TEST_F( US_BufferTest, DiskReadAcceptsExplicitZeroAndOmittedCosedNumericAttributes )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );
   const QString    file = dir.filePath( "zero_and_omitted.xml" );
   const QByteArray body = "<?xml version='1.0'?><BufferData version='1.0'>"
                           "<buffer id='0' guid='g-zero' description='ZeroOK' ph='7.0'>"
                           "<cosed_component id='2' name='Zeros' concentration='0' "
                           "sedimentationCoefficient='0.0' diffusionCoefficient='0' vbar='0'>"
                           "<densityCoefficients c0='0' c5='0.0'/>"
                           "<viscosityCoefficients c0='0'/>"
                           "</cosed_component>"
                           "<cosed_component id='3' name='Omitted'/>"
                           "<spectrum/></buffer></BufferData>";

   QFile            out( file );
   ASSERT_TRUE( out.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
   ASSERT_EQ( body.size(), out.write( body ) );
   out.close();

   ASSERT_TRUE( buffer.readFromDisk( file ) );
   ASSERT_EQ( 2, buffer.cosed_component.size() );
   for ( int i = 0; i < 2; ++i )
   {
      EXPECT_DOUBLE_EQ( 0.0, buffer.cosed_component[i].conc );
      EXPECT_DOUBLE_EQ( 0.0, buffer.cosed_component[i].s_coeff );
      EXPECT_DOUBLE_EQ( 0.0, buffer.cosed_component[i].d_coeff );
      EXPECT_DOUBLE_EQ( 0.0, buffer.cosed_component[i].vbar );
      for ( int j = 0; j < 6; ++j )
      {
         EXPECT_DOUBLE_EQ( 0.0, buffer.cosed_component[i].dens_coeff[j] );
         EXPECT_DOUBLE_EQ( 0.0, buffer.cosed_component[i].visc_coeff[j] );
      }
   }
}

TEST_F( US_BufferTest, SplitCosedLayersRejectsDuplicateNamesWithinSameLayer )
{
   auto makeComp = []( const QString& name, double conc, bool overlaying )
   {
      US_CosedComponent cc;
      cc.name       = name;
      cc.conc       = conc;
      cc.overlaying = overlaying;
      return cc;
   };

   for ( const bool overlaying : { true, false } )
   {
      SCOPED_TRACE( overlaying ? "upper" : "lower" );
      const QList<US_CosedComponent> comps{
         makeComp( "Unique", 0.1, !overlaying ),
         makeComp( "Sucrose", 0.2, overlaying ),
         makeComp( "Sucrose", 0.5, overlaying ),
      };
      QMap<QString, US_CosedComponent> upper, lower, equal;
      upper["stale"] = US_CosedComponent();
      lower["stale"] = US_CosedComponent();
      equal["stale"] = US_CosedComponent();

      QString error;
      EXPECT_FALSE( US_Buffer::split_cosed_layers( comps, upper, lower, equal, &error ) );
      EXPECT_TRUE( upper.isEmpty() );
      EXPECT_TRUE( lower.isEmpty() );
      EXPECT_TRUE( equal.isEmpty() );
      EXPECT_TRUE( error.contains( "Sucrose" ) );
      EXPECT_TRUE( error.contains( overlaying ? "upper" : "lower" ) );
   }
}

TEST_F( US_BufferTest, DiskReadRejectsNegativeCosedConcentrationAndDiffusionWithoutReplacingBuffer )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );

   US_CosedComponent existing;
   existing.componentID = "7";
   existing.GUID        = "existing-guid";
   existing.name        = "ExistingSucrose";
   existing.conc        = 0.25;
   existing.d_coeff     = 5.2e-6;
   buffer.cosed_component << existing;
   buffer.cosed_componentIDs << "7";
   const US_Buffer before = buffer;

   const struct
   {
         const char* label;
         QByteArray  xml;
         const char* expectedValue;
   } invalidCases[]{
      { "negative concentration",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl' concentration='-0.01' diffusionCoefficient='5.0'/>"
        "<spectrum/></buffer></BufferData>",
        "-0.01" },
      { "negative diffusion",
        "<?xml version='1.0'?><BufferData version='1.0'>"
        "<buffer id='0' guid='bad' description='bad' ph='7.0'>"
        "<cosed_component id='1' name='CsCl' concentration='0.1' diffusionCoefficient='-1.5'/>"
        "<spectrum/></buffer></BufferData>",
        "-1.5e-06" },
   };

   for ( const auto& tc : invalidCases )
   {
      SCOPED_TRACE( tc.label );
      const QString file = dir.filePath( "neg_cosed.xml" );
      QFile         out( file );
      ASSERT_TRUE( out.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
      ASSERT_EQ( tc.xml.size(), out.write( tc.xml ) );
      out.close();

      QString error = "stale";
      EXPECT_FALSE( buffer.readFromDisk( file, &error ) );
      EXPECT_TRUE( error.contains( "CsCl" ) ) << error.toStdString();
      EXPECT_TRUE( error.contains( tc.expectedValue ) ) << error.toStdString();
      EXPECT_EQ( before.bufferID, buffer.bufferID );
      EXPECT_EQ( before.GUID, buffer.GUID );
      EXPECT_EQ( before.description, buffer.description );
      EXPECT_EQ( before.cosed_componentIDs, buffer.cosed_componentIDs );
      EXPECT_EQ( before.cosed_component, buffer.cosed_component );
   }
}

TEST_F( US_BufferTest, WriteToDiskRejectsInvalidCosedConcentrationAndDiffusionWithoutTruncatingExistingFile )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );
   const QString    file     = dir.filePath( "existing.xml" );
   const QByteArray sentinel = "<sentinel keep='yes'/>";
   {
      QFile out( file );
      ASSERT_TRUE( out.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
      ASSERT_EQ( sentinel.size(), out.write( sentinel ) );
   }

   const double nan = std::numeric_limits<double>::quiet_NaN();
   const double inf = std::numeric_limits<double>::infinity();
   const struct
   {
         const char* label;
         double      conc;
         double      d_coeff;
         const char* expectedValue;
   } invalidCases[]{
      { "negative conc", -0.01, 5.0e-6, "-0.01" },
      { "negative d_coeff", 0.1, -1.5e-6, "-1.5e-06" },
      { "NaN conc", nan, 5.0e-6, "nan" },
      { "inf d_coeff", 0.1, inf, "inf" },
   };

   for ( const auto& tc : invalidCases )
   {
      SCOPED_TRACE( tc.label );
      US_Buffer         invalid = buffer;
      US_CosedComponent cc;
      cc.name    = "CsCl";
      cc.conc    = tc.conc;
      cc.d_coeff = tc.d_coeff;
      invalid.cosed_component << cc;

      QString error = "stale";
      EXPECT_FALSE( invalid.writeToDisk( file, &error ) );
      EXPECT_TRUE( error.contains( "CsCl" ) ) << error.toStdString();
      EXPECT_TRUE( error.contains( tc.expectedValue ) ) << error.toStdString();

      QFile check( file );
      ASSERT_TRUE( check.open( QIODevice::ReadOnly ) );
      EXPECT_EQ( sentinel, check.readAll() );
   }
}

TEST_F( US_BufferTest, WriteToDiskRejectsNonFiniteCosedValuesWithoutTruncatingExistingFile )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );
   const QString    file     = dir.filePath( "existing.xml" );
   const QByteArray sentinel = "<sentinel keep='yes'/>";
   {
      QFile out( file );
      ASSERT_TRUE( out.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
      ASSERT_EQ( sentinel.size(), out.write( sentinel ) );
   }

   using Limits = std::numeric_limits<double>;
   const struct
   {
         void ( *spoil )( US_CosedComponent& );
         const char* expected;
   } invalidCases[]{
      { []( US_CosedComponent& c ) { c.s_coeff       = Limits::quiet_NaN(); }, "sedimentation coefficient nan" },
      { []( US_CosedComponent& c ) { c.s_coeff       = 1e300; }, "sedimentation coefficient 1e+300" },
      { []( US_CosedComponent& c ) { c.d_coeff       = 1e305; }, "diffusion coefficient 1e+305" },
      { []( US_CosedComponent& c ) { c.vbar          = Limits::infinity(); }, "vbar inf" },
      { []( US_CosedComponent& c ) { c.vbar          = -Limits::infinity(); }, "vbar -inf" },
      { []( US_CosedComponent& c ) { c.dens_coeff[0] = Limits::quiet_NaN(); }, "density coefficient c0 nan" },
      { []( US_CosedComponent& c ) { c.dens_coeff[5] = Limits::infinity(); }, "density coefficient c5 inf" },
      { []( US_CosedComponent& c ) { c.visc_coeff[0] = -Limits::infinity(); }, "viscosity coefficient c0 -inf" },
      { []( US_CosedComponent& c ) { c.visc_coeff[5] = Limits::quiet_NaN(); }, "viscosity coefficient c5 nan" },
   };

   for ( const auto& tc : invalidCases )
   {
      SCOPED_TRACE( tc.expected );
      US_Buffer         invalid = buffer;
      US_CosedComponent cc;
      cc.name = "CsCl";
      tc.spoil( cc );
      invalid.cosed_component << cc;

      QString error = "stale";
      EXPECT_FALSE( invalid.writeToDisk( file, &error ) );
      EXPECT_TRUE( error.contains( "CsCl" ) ) << error.toStdString();
      EXPECT_TRUE( error.contains( tc.expected ) ) << error.toStdString();

      QFile check( file );
      ASSERT_TRUE( check.open( QIODevice::ReadOnly ) );
      EXPECT_EQ( sentinel, check.readAll() );
   }
}

TEST_F( US_BufferTest, XmlRoundTripAcceptsZeroConcDiffAndNegativeSedimentation )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );
   const QString     file = dir.filePath( "flotation.xml" );

   US_CosedComponent cc;
   cc.componentID   = "5";
   cc.GUID          = "float-guid";
   cc.name          = "Lipid";
   cc.conc          = 0.0;
   cc.d_coeff       = 0.0;
   cc.s_coeff       = -2.5e-13;
   cc.vbar          = -0.12;
   cc.overlaying    = true;
   // Negative vbar and polynomial terms are valid.
   cc.dens_coeff[1] = -0.002;
   cc.visc_coeff[5] = -1e-6;

   US_Buffer source;
   source.GUID        = "float-buffer";
   source.description = "Flotation";
   source.cosed_component << cc;
   ASSERT_TRUE( source.writeToDisk( file ) );

   US_Buffer loaded;
   ASSERT_TRUE( loaded.readFromDisk( file ) );
   ASSERT_EQ( 1, loaded.cosed_component.size() );
   EXPECT_DOUBLE_EQ( 0.0, loaded.cosed_component[0].conc );
   EXPECT_DOUBLE_EQ( 0.0, loaded.cosed_component[0].d_coeff );
   EXPECT_DOUBLE_EQ( -2.5e-13, loaded.cosed_component[0].s_coeff );
   EXPECT_DOUBLE_EQ( -0.12, loaded.cosed_component[0].vbar );
   EXPECT_DOUBLE_EQ( -0.002, loaded.cosed_component[0].dens_coeff[1] );
   EXPECT_DOUBLE_EQ( -1e-6, loaded.cosed_component[0].visc_coeff[5] );
}

TEST( US_CosedComponentTest, FuzzyEqualConcMatchesQtSemanticsAcrossEqualityAndSplitLayers )
{
   US_CosedComponent a;
   a.name = "Sucrose";
   a.conc = 0.0;

   US_CosedComponent b = a.clone();
   b.conc              = 0.0;
   EXPECT_EQ( a, b );

   b.conc = 1.0e-13;
   EXPECT_EQ( a, b );

   b.conc = 1.0e-12;
   EXPECT_EQ( a, b );

   b.conc = 1.1e-12;
   EXPECT_NE( a, b );

   const double nan = std::numeric_limits<double>::quiet_NaN();
   a.conc           = nan;
   b.conc           = nan;
   EXPECT_NE( a, b );

   a.conc = 1.0;
   b.conc = 1.0 + 1.0e-13;
   EXPECT_EQ( a, b );

   b.conc = 1.0 + 1.0e-9;
   EXPECT_NE( a, b );

   auto makeComp = []( const QString& name, double conc, bool overlaying )
   {
      US_CosedComponent cc;
      cc.name       = name;
      cc.conc       = conc;
      cc.overlaying = overlaying;
      return cc;
   };

   const QList<US_CosedComponent> comps{
      makeComp( "BothZero", 0.0, true ),       makeComp( "BothZero", 0.0, false ),
      makeComp( "AtFuzzyNull", 0.0, true ),    makeComp( "AtFuzzyNull", 1.0e-12, false ),
      makeComp( "AboveFuzzyNull", 0.0, true ), makeComp( "AboveFuzzyNull", 1.1e-12, false ),
      makeComp( "TinyDiff", 1.0, true ),       makeComp( "TinyDiff", 1.0 + 1.0e-13, false ),
      makeComp( "Distinct1e9", 1.0, true ),    makeComp( "Distinct1e9", 1.0 + 1.0e-9, false ),
   };

   QMap<QString, US_CosedComponent> upper, lower, equal;
   ASSERT_TRUE( US_Buffer::split_cosed_layers( comps, upper, lower, equal ) );
   EXPECT_TRUE( upper.isEmpty() );
   ASSERT_EQ( 3, equal.size() );
   EXPECT_TRUE( equal.contains( "BothZero" ) );
   EXPECT_TRUE( equal.contains( "AtFuzzyNull" ) );
   EXPECT_TRUE( equal.contains( "TinyDiff" ) );
   ASSERT_EQ( 2, lower.size() );
   ASSERT_TRUE( lower.contains( "AboveFuzzyNull" ) );
   EXPECT_DOUBLE_EQ( 0.0, lower["AboveFuzzyNull"].concentration_offset );
   EXPECT_DOUBLE_EQ( 1.1e-12, lower["AboveFuzzyNull"].conc );
   ASSERT_TRUE( lower.contains( "Distinct1e9" ) );
   EXPECT_DOUBLE_EQ( 1.0, lower["Distinct1e9"].concentration_offset );
   EXPECT_DOUBLE_EQ( ( 1.0 + 1.0e-9 ) - 1.0, lower["Distinct1e9"].conc );
}
