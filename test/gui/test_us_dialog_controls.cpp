//! \file test_us_dialog_controls.cpp
#include "us3_gui_test_main.h"
#include "us_dialog_controls.h"
#include "us_widgets_dialog.h"
#include <QScrollBar>
#include <QStandardItemModel>

class DialogControlsTest : public QObject
{
      Q_OBJECT
   private slots:
      void actionsAndStatusKeepUltraScanRoles()
      {
         US_WidgetsDialog dialog( nullptr );
         auto*            layout = new QVBoxLayout( &dialog );
         auto*            status = US_DialogControls::statusLabel( dialog.us_banner( "<offline>" ), "Registration status" );
         layout->addWidget( status );
         QCOMPARE( status->textFormat(), Qt::PlainText );
         QVERIFY( status->wordWrap() );
         QCOMPARE( status->accessibleName(), QString( "Registration status" ) );
         QCOMPARE( status->property( US_Theme::roleProperty() ).toInt(), int( US_Theme::Banner ) );
         auto* first  = dialog.us_pushbutton( "Close" );
         auto* second = dialog.us_pushbutton( "View selected profile", false );
         layout->addLayout( US_DialogControls::actionRow( { first, second } ) );
         dialog.show();
         for ( int width : { dialog.minimumSizeHint().width(), 900 } )
         {
            dialog.resize( width, dialog.height() );
            layout->activate();
            QVERIFY( qAbs( first->width() - second->width() ) <= 1 );
            QVERIFY( second->width() >= second->sizeHint().width() );
            QVERIFY( !second->isEnabled() );
            QCOMPARE( first->property( US_Theme::roleProperty() ).toInt(), int( US_Theme::Pushbutton ) );
         }
      }

      void readOnlyTableFitsHeading()
      {
         QStandardItemModel model;
         model.setHorizontalHeaderLabels( { "Start (UTC)", "Reference wavelength" } );
         model.appendRow( { new QStandardItem( "2026-03-15 09:00:00" ), new QStandardItem( "250" ) } );
         QWidget parent;
         auto*   table  = US_DialogControls::readOnlyTable( &model, &parent, 0 );
         auto*   header = table->horizontalHeader();
         auto    font   = header->font();
         font.setBold( true );
         const int textWidth = QFontMetrics( font ).horizontalAdvance( model.headerData( 1, Qt::Horizontal ).toString() );
         parent.show();
         for ( int width : { 510, 940 } )
         {
            table->resize( width, 180 );
            QCoreApplication::processEvents();
            QVERIFY( header->sectionSize( 1 ) > textWidth );
            QVERIFY( header->length() <= header->viewport()->width() );
         }
         QCOMPARE( table->editTriggers(), QAbstractItemView::EditTriggers( QAbstractItemView::NoEditTriggers ) );
         table->selectRow( 0 );
         QCOMPARE( table->selectionModel()->selectedIndexes().size(), 2 );
      }

      void convertsTheInstantToUtc()
      {
         QWidget parent;
         auto    start = QDateTime::fromString( "2026-03-15T05:00:00-04:00", Qt::ISODate );
         auto*   edit  = US_DialogControls::utcDateTimeEdit( &parent, start );
         QCOMPARE( edit->dateTime().offsetFromUtc(), 0 );
         QCOMPARE( edit->dateTime().toSecsSinceEpoch(), start.toSecsSinceEpoch() );
         QCOMPARE( edit->text(), QString( "2026-03-15 09:00:00" ) );
      }

      void longFormKeepsActionsOutsideScrollArea()
      {
         QWidget dialog;
         auto*   layout  = new QVBoxLayout( &dialog );
         auto*   scroll  = new QScrollArea;
         auto*   body    = new QWidget;
         auto*   content = new QVBoxLayout( body );
         for ( int i = 0; i < 150; ++i )
         {
            content->addWidget( new QLabel( "Field" ) );
         }
         scroll->setWidgetResizable( true );
         scroll->setWidget( body );
         layout->addWidget( scroll );
         auto* close = new QPushButton( "Close" );
         layout->addWidget( close );
         US_DialogControls::fitScrollableDialog( &dialog, scroll );
         dialog.show();
         QCoreApplication::processEvents();
         QVERIFY( scroll->verticalScrollBar()->maximum() > 0 );
         QVERIFY( dialog.rect().contains( close->geometry() ) );
      }
};
US3_GUI_TEST_MAIN( DialogControlsTest )
#include "test_us_dialog_controls.moc"
