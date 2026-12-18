//! \file test_us_buffer.cpp
#include "qt_test_base.h"
#include "mock_us_db2.h"
#include "us_buffer.h"
#include "us_constants.h"
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QXmlStreamWriter>
#include <cstring>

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

   US_Buffer::split_cosed_layers( comps, upper, lower, equal );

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
   US_Buffer::split_cosed_layers( reversed, upperRev, lowerRev, equalRev );
   EXPECT_EQ( upper, upperRev );
   EXPECT_EQ( lower, lowerRev );
   EXPECT_EQ( equal, equalRev );
}
