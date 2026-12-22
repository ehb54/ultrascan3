//! \file test_us_newest_record_gui.cpp
// The record that autoflow analysis and the GMP reporter take as the newest
// noise or model of a stage.

#include "us3_gui_test_main.h"

#include "us_auto_noise.h"

class US_NewestRecordTest : public QObject
{
      Q_OBJECT

   private slots:
      // The latest time wins, the first of equal times is kept
      void keepsTheNewest()
      {
         const QDateTime now = QDateTime::currentDateTime();
         US_NewestRecord newest;
         newest.offer( 1, now.addSecs( -300 ) );
         newest.offer( 2, now.addSecs( -100 ) );
         newest.offer( 3, now.addSecs( -100 ) );
         newest.offer( 4, now.addSecs( -500 ) );
         QCOMPARE( newest.id(), 2 );
      }

      // Records from 1970 and from beyond 68 years ago are taken when they are the only ones
      void takesAnOldRecord()
      {
         US_NewestRecord epoch;
         epoch.offer( 7, QDateTime::fromSecsSinceEpoch( 0 ) );
         QCOMPARE( epoch.id(), 7 );

         US_NewestRecord ancient;
         ancient.offer( 8, QDateTime( QDate( 1900, 1, 1 ), QTime( 0, 0 ) ) );
         ancient.offer( 9, QDateTime( QDate( 1901, 1, 1 ), QTime( 0, 0 ) ) );
         QCOMPARE( ancient.id(), 9 );
      }

      // A record without a valid time never beats one with a time
      void skipsAnInvalidTime()
      {
         US_NewestRecord newest;
         newest.offer( 1, QDateTime::currentDateTime().addYears( -2 ) );
         newest.offer( 2, QDateTime() );
         QCOMPARE( newest.id(), 1 );

         US_NewestRecord only_invalid;
         only_invalid.offer( 3, QDateTime() );
         QCOMPARE( only_invalid.id(), 0 );
      }

      void noneOffered()
      {
         US_NewestRecord newest;
         QCOMPARE( newest.id(), 0 );
      }
};

US3_GUI_TEST_MAIN( US_NewestRecordTest )

#include "test_us_newest_record_gui.moc"
