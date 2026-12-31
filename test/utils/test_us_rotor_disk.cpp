//! \file test_us_rotor_disk.cpp
// US_Rotor::Rotor::saveDisk() replaces the file of the rotor with the same ID,
// or adds a file with the next number.
#include "us3_file_test_base.h"
#include "us_rotor.h"
#include "us_settings.h"

#include <QDir>
#include <QFile>

class RotorDiskTest : public Us3FileTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( Us3FileTestBase::SetUp() );
         dir = US_Settings::dataDir() + "/rotors";
         ASSERT_TRUE( QDir().mkpath( dir ) );
      }

      void write( const QString& name, const QByteArray& text )
      {
         QFile file( dir + "/" + name );
         ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
         ASSERT_EQ( file.write( text ), text.size() );
      }

      QByteArray read( const QString& name ) const
      {
         QFile file( dir + "/" + name );
         return file.open( QIODevice::ReadOnly ) ? file.readAll() : QByteArray();
      }

      static void save( int id, const QString& name )
      {
         US_Rotor::Rotor rotor;
         rotor.ID   = id;
         rotor.name = name;
         rotor.saveDisk();
      }

      QStringList files() const
      {
         return QDir( dir ).entryList( QDir::Files, QDir::Name );
      }

      QString dir;
};

TEST_F( RotorDiskTest, NumbersANewFileAfterTheHighestNumber )
{
   save( 11, "first" );
   save( 12, "second" );

   EXPECT_EQ( files(), ( QStringList{ "R0000001.xml", "R0000002.xml" } ) );
   EXPECT_TRUE( read( "R0000002.xml" ).contains( "second" ) );
}

// "Rbackup1.xml" also fits the wildcard and sorts last, but has no number
TEST_F( RotorDiskTest, ABackupFileDoesNotRestartTheNumbering )
{
   save( 11, "first" );
   const QByteArray first = read( "R0000001.xml" );
   ASSERT_FALSE( first.isEmpty() );
   write( "Rbackup1.xml", "<RotorData/>" );

   save( 12, "second" );

   EXPECT_EQ( read( "R0000001.xml" ), first );
   EXPECT_TRUE( read( "R0000002.xml" ).contains( "second" ) );
   EXPECT_EQ( read( "Rbackup1.xml" ), QByteArray( "<RotorData/>" ) );
}

// A rotor stored in a file whose name is not numbered is saved to that file again
TEST_F( RotorDiskTest, ARotorInAFileThatIsNotNumberedKeepsItsFile )
{
   save( 11, "first" );
   ASSERT_TRUE( QFile::rename( dir + "/R0000001.xml", dir + "/Rabcdefg.xml" ) );

   save( 11, "renamed" );

   EXPECT_EQ( files(), QStringList( "Rabcdefg.xml" ) );
   EXPECT_TRUE( read( "Rabcdefg.xml" ).contains( "renamed" ) );

   // The same file still takes no part in the numbering
   save( 12, "second" );

   EXPECT_EQ( files(), ( QStringList{ "R0000001.xml", "Rabcdefg.xml" } ) );
   EXPECT_TRUE( read( "R0000001.xml" ).contains( "second" ) );
}
