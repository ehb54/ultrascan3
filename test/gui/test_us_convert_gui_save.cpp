//! \file test_us_convert_gui_save.cpp
// The desktop Save of the import window, when the raw data cannot be written:
// the run information and time state beside it must be left as they were, and
// the save must not report that it is complete.

#include "us3_gui_test_main.h"

#include <QAbstractButton>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMessageBox>
#include <QSharedPointer>
#include <QStringList>
#include <QTimer>

#include "disk_run_fixture.h"
#include "us_convert_gui.h"
#include "us_dataIO.h"
#include "us_notify.h"
#include "us_settings.h"

namespace
{
class RecordingNotifier : public US_Notifier
{
   public:
      void notify( Kind, QWidget*, const QString& title, const QString& text ) override
      {
         messages << title + ": " + text;
      }

      QStringList messages;
};

// Closes every message box the window opens, and records what each one said
class MessageRecorder : public QObject
{
   public:
      MessageRecorder()
      {
         connect( &timer, &QTimer::timeout, this, &MessageRecorder::closeMessages );
         timer.start( 20 );
      }

      bool shown( const QString& prefix ) const
      {
         for ( const QString& message : messages )
         {
            if ( message.startsWith( prefix ) )
            {
               return true;
            }
         }
         return false;
      }

      QStringList messages;

   private:
      void closeMessages()
      {
         for ( QWidget* widget : QApplication::topLevelWidgets() )
         {
            auto* message = qobject_cast<QMessageBox*>( widget );

            if ( message != nullptr && message->isVisible() )
            {
               messages << message->text();

               // Proceed where the box offers it; Cancel is its default
               if ( QAbstractButton* ok = message->button( QMessageBox::Ok ) )
               {
                  ok->click();
               }
               else
               {
                  message->accept();
               }
            }
         }
      }

      QTimer timer;
};

QByteArray readAll( const QString& path )
{
   QFile file( path );
   return file.open( QIODevice::ReadOnly ) ? file.readAll() : QByteArray();
}

// What stops the raw data being written: a directory where its file belongs,
// with something in it so that the writer cannot remove it
bool blockFile( const QString& path )
{
   QFile::remove( path );
   return QDir().mkpath( path ) && QFile( path + "/keep" ).open( QIODevice::WriteOnly );
}

QStringList timeStateFiles( const QString& dir )
{
   return QDir( dir ).entryList( QStringList( "*.time_state.*" ), QDir::Files );
}
} // namespace

class US_ConvertGuiSaveTest : public QObject
{
      Q_OBJECT

   private slots:
      void aFailedRawSaveLeavesTheRunInformationAndTimeStateAlone()
      {
         const QString runID = "rawfail";
         auto          run   = us3test::writeDiskRun( US_Settings::resultDir(), runID, "RA", { us3test::DatasetSpec() } );
         QVERIFY( !run.runID.isEmpty() );
         QVERIFY( us3test::writeRunRecords( run ) );

         MessageRecorder                   messages;
         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );

         US_ConvertGui window;
         window.disk_controls->set_disk();
         QVERIFY( QMetaObject::invokeMethod( &window, "loadUS3Disk", Qt::DirectConnection, Q_ARG( QString, run.dir ) ) );

         // Make the run information recognisable, so that rewriting it shows
         const QString xmlFile = run.dir + runID + ".RA.xml";
         {
            QFile xml( xmlFile );
            QVERIFY( xml.open( QIODevice::Append ) );
            xml.write( "\n<!-- not rewritten -->\n" );
         }
         const QByteArray xmlBefore = readAll( xmlFile );
         QVERIFY( xmlBefore.contains( "not rewritten" ) );
         QVERIFY( timeStateFiles( run.dir ).isEmpty() );

         QVERIFY( blockFile( run.dir + run.aucFiles.first() ) );
         messages.messages.clear();

         QVERIFY( QMetaObject::invokeMethod( &window, "saveUS3", Qt::DirectConnection ) );
         US_Notify::setNotifierForTests( {} );

         QCOMPARE( readAll( xmlFile ), xmlBefore );
         QVERIFY2( timeStateFiles( run.dir ).isEmpty(), qPrintable( timeStateFiles( run.dir ).join( "," ) ) );
         QCOMPARE( notifier->messages.size(), 1 );
         QVERIFY2( notifier->messages.first().contains( run.dir ), qPrintable( notifier->messages.first() ) );
         QVERIFY2( !messages.shown( "The save of all data and reports is complete." ),
                   qPrintable( messages.messages.join( "\n" ) ) );
      }

      void aFailedRawSaveStopsTheMultiSpeedSaveAtThatSpeed()
      {
         const QString runID = "speedfail";
         auto          run   = us3test::writeDiskRun( US_Settings::resultDir(), runID, "RA", { us3test::DatasetSpec() } );
         QVERIFY( !run.runID.isEmpty() );
         QVERIFY( us3test::writeRunRecords( run ) );

         // Move the last scan to a second speed
         const QString      aucFile = run.dir + run.aucFiles.first();
         US_DataIO::RawData raw;
         QCOMPARE( US_DataIO::readRawData( aucFile, raw ), (int) US_DataIO::OK );
         QVERIFY( raw.scanData.size() > 1 );
         raw.scanData.last().rpm = 50000.0;
         QCOMPARE( US_DataIO::writeRawData( aucFile, raw ), (int) US_DataIO::OK );

         MessageRecorder                   messages;
         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );

         US_ConvertGui window;
         window.disk_controls->set_disk();
         QVERIFY( QMetaObject::invokeMethod( &window, "loadUS3Disk", Qt::DirectConnection, Q_ARG( QString, run.dir ) ) );

         // The save names the speed runs from the run ID and the speed
         const QString firstDir  = US_Settings::resultDir() + "/" + runID + "-45000/";
         const QString secondDir = US_Settings::resultDir() + "/" + runID + "-50000/";
         QVERIFY( blockFile( firstDir + runID + "-45000.RA.1.A.280.auc" ) );
         messages.messages.clear();

         QVERIFY( QMetaObject::invokeMethod( &window, "saveUS3", Qt::DirectConnection ) );
         US_Notify::setNotifierForTests( {} );

         QVERIFY2( messages.shown( "2 speeds are present in the data to be saved" ), qPrintable( messages.messages.join( "\n" ) ) );
         QVERIFY( !QFile::exists( firstDir + runID + "-45000.RA.xml" ) );
         QVERIFY( timeStateFiles( firstDir ).isEmpty() );
         QVERIFY( !QDir( secondDir ).exists() );
         QVERIFY2( !messages.shown( "The save of all data and reports is complete." ),
                   qPrintable( messages.messages.join( "\n" ) ) );

         // The raw failure, then the notice that saving stopped
         QCOMPARE( notifier->messages.size(), 2 );
         QVERIFY2( notifier->messages.last().contains( runID + "-45000" ), qPrintable( notifier->messages.last() ) );
      }
};

US3_GUI_TEST_MAIN( US_ConvertGuiSaveTest )
#include "test_us_convert_gui_save.moc"
