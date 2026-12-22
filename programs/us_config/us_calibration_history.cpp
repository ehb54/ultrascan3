//! \file us_calibration_history.cpp
#include "us_calibration_history.h"
#include "us_gui_settings.h"
#include "us_theme.h"
#include <QComboBox>
#include <QDateTimeEdit>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QTimeZone>
#include <QVBoxLayout>
#include <algorithm>

Q_DECLARE_METATYPE( US_ChromaticHistory )

namespace
{
const QColor active( "#1d7a46" ), scheduled( "#2b5ea7" ), failed( "#b42318" ), gap( "#805800" ), past( "#5a6672" );

QString      displayTime( QString time )
{
   if ( time.endsWith( ".000000" ) )
   {
      time.chop( 7 );
   }
   return time;
}

// Paint one status column without creating a widget or a connection per record.
class PeriodDelegate : public QStyledItemDelegate
{
   public:
      using QStyledItemDelegate::QStyledItemDelegate;

      QSize sizeHint( const QStyleOptionViewItem& option, const QModelIndex& index ) const override
      {
         return QStyledItemDelegate::sizeHint( option, index ) + QSize( 28, 12 );
      }
      void paint( QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index ) const override
      {
         painter->save();
         const QColor color = index.data( Qt::BackgroundRole ).value<QBrush>().color();
         const QRect  badge = option.rect.adjusted( 10, 3, -4, -3 );
         painter->fillRect( option.rect, option.palette.base() );
         painter->fillRect( QRect( option.rect.topLeft(), QSize( 6, option.rect.height() ) ), color );
         painter->fillRect( badge, color );
         painter->setFont( index.data( Qt::FontRole ).value<QFont>() );
         painter->setPen( Qt::white );
         painter->drawText( badge, Qt::AlignCenter, index.data().toString() );
         painter->restore();
      }
};

QTableView* readOnlyTable( QStandardItemModel* model, QWidget* parent )
{
   auto* table = new QTableView( parent );
   table->setModel( model );
   table->setEditTriggers( QAbstractItemView::NoEditTriggers );
   table->setSelectionBehavior( QAbstractItemView::SelectRows );
   table->setSelectionMode( QAbstractItemView::SingleSelection );
   table->verticalHeader()->hide();
   table->horizontalHeader()->setSectionResizeMode( QHeaderView::Stretch );
   US_Theme::tag( table, US_Theme::Edit );
   table->setFont( QFont( US_GuiSettings::fontFamily(), US_GuiSettings::fontSize() ) );
   return table;
}
}

US_CalibrationHistory::US_CalibrationHistory( IUS_DB2*                      connection,
                                              int                           id,
                                              const QString&                instrumentName,
                                              const US_ChromaticAberration& profile,
                                              double                        nm,
                                              QWidget*                      parent ) :
    US_WidgetsDialog( parent ),
    db( connection ),
    instrument( id ),
    name( instrumentName ),
    loaded( profile ),
    reference( nm )
{
   setWindowTitle( tr( "Manage Calibrations — %1" ).arg( name ) );
   auto* layout = new QVBoxLayout( this );
   layout->setSpacing( 2 );
   auto* title = us_banner( tr( "Calibration History: %1" ).arg( name ) );
   title->setTextFormat( Qt::PlainText );
   layout->addWidget( title );
   summary = us_label( QString() );
   summary->setObjectName( "historySummary" );
   summary->setTextFormat( Qt::PlainText );
   summary->setWordWrap( true );
   layout->addWidget( summary );

   model = new QStandardItemModel( this );
   model->setHorizontalHeaderLabels( { tr( "Period" ), tr( "Start (UTC)" ), tr( "Event" ), tr( "Reference" ) } );
   rows = readOnlyTable( model, this );
   rows->setItemDelegateForColumn( 0, new PeriodDelegate( rows ) );
   auto*     header          = rows->horizontalHeader();
   // Only the time column stretches. Reserve room for the full bold heading
   // even when every reference value is shorter than the heading.
   const int referenceColumn = 3;
   auto      headerFont      = header->font();
   headerFont.setBold( true );
   const QFontMetrics metrics( headerFont );
   const auto         heading = model->headerData( referenceColumn, Qt::Horizontal ).toString();
   const int          width   = metrics.horizontalAdvance( heading ) + 2 * metrics.horizontalAdvance( '0' );
   model->setHeaderData( referenceColumn, Qt::Horizontal, QSize( width, header->sizeHint().height() ), Qt::SizeHintRole );
   for ( int column : { 0, 2, 3 } )
   {
      header->setSectionResizeMode( column, QHeaderView::ResizeToContents );
   }
   rows->verticalHeader()->setSectionResizeMode( QHeaderView::ResizeToContents );
   connect( header,
            &QHeaderView::sectionResized,
            this,
            [this]( int column )
            {
               if ( column == 1 )
               {
                  rows->resizeRowsToContents();
               }
            } );
   layout->addWidget( rows, 1 );

   auto* actions = new QGridLayout;
   view          = us_pushbutton( tr( "View Profile" ) );
   view->setObjectName( "viewProfile" );
   auto* reload = us_pushbutton( tr( "Refresh History" ) );
   auto* add    = us_pushbutton( tr( "New Entry..." ) );
   add->setObjectName( "newEntry" );
   auto*     close  = us_pushbutton( tr( "Close" ) );
   int       column = 0;
   const int buttonWidth =
      std::max( { view->sizeHint().width(), reload->sizeHint().width(), add->sizeHint().width(), close->sizeHint().width() } );
   for ( auto* button : { view, reload, add, close } )
   {
      actions->setColumnMinimumWidth( column, buttonWidth );
      actions->setColumnStretch( column, 1 );
      actions->addWidget( button, 0, column++ );
   }
   layout->addLayout( actions );
   connect( close, &QPushButton::clicked, this, &QDialog::reject );
   connect( reload, &QPushButton::clicked, this, &US_CalibrationHistory::refresh );
   connect( add, &QPushButton::clicked, this, &US_CalibrationHistory::newEntry );
   connect( view, &QPushButton::clicked, this, &US_CalibrationHistory::inspect );
   connect( rows, &QTableView::activated, this, &US_CalibrationHistory::inspect );
   connect( rows->selectionModel(),
            &QItemSelectionModel::selectionChanged,
            this,
            [this]
            {
               const auto selected = rows->selectionModel()->selectedRows();
               view->setEnabled( !selected.isEmpty() && selected.first().data( Qt::UserRole ).isValid() );
            } );
   refresh();
   resize( rows->fontMetrics().horizontalAdvance( '0' ) * 64, rows->fontMetrics().height() * 17 );
}

void US_CalibrationHistory::refresh()
{
   model->removeRows( 0, model->rowCount() );
   view->setEnabled( false );
   QString error;
   if ( !IUS_DB2::requireConnected( db, "Calibration history", error ) )
   {
      summary->setText( tr( "History unavailable. %1" ).arg( error ) );
      return;
   }
   db->query( QStringList{ "list_instrument_chromatic_profiles", QString::number( instrument ) } );
   if ( db->lastErrno() != IUS_DB2::OK )
   {
      summary->setText( tr( "History unavailable. %1" ).arg( db->lastError() ) );
      return;
   }
   int currentRow = -1;
   while ( db->next() )
   {
      US_ChromaticHistory entry;
      const bool          valid   = entry.readEntry( db, error );
      const bool          service = valid && entry.profile.isEmpty();
      const QString       period  = db->value( 3 ).toString();
      const bool          current = period == "current";
      const bool          future  = period == "scheduled";
      const QString       time    = displayTime( entry.effectiveUTC );
      const QColor        color   = !valid ? failed : current ? ( service ? gap : active ) : future ? scheduled : past;
      if ( current )
      {
         currentRow = model->rowCount();
         if ( !valid )
         {
            summary->setText( tr( "Invalid current profile. %1" ).arg( error ) );
         }
         else if ( service )
         {
            summary->setText( tr( "Service gap since %1 UTC. No calibration in effect." ).arg( time ) );
         }
         else
         {
            summary->setText( tr( "Current calibration: %1 nm since %2 UTC" ).arg( entry.referenceNm ).arg( time ) );
         }
      }
      auto* badge = new QStandardItem( current ? tr( "Current" ) : future ? tr( "Scheduled" ) : tr( "Past" ) );
      auto  bold  = rows->font();
      bold.setBold( true );
      badge->setFont( bold );
      badge->setBackground( color );
      if ( valid && !service )
      {
         badge->setData( QVariant::fromValue( entry ), Qt::UserRole );
      }
      auto* event = new QStandardItem( !valid ? tr( "Invalid profile" ) : service ? tr( "Optical service" ) : tr( "Calibration" ) );
      event->setToolTip( valid ? entry.notice : error );
      auto* date = new QStandardItem( time );
      date->setToolTip( time + " UTC" );
      model->appendRow(
         { badge, date, event, new QStandardItem( valid && !service ? tr( "%1 nm" ).arg( entry.referenceNm ) : tr( "—" ) ) } );
   }
   if ( model->rowCount() == 0 )
   {
      summary->setText( tr( "No dated entries for this instrument." ) );
   }
   else
   {
      if ( currentRow < 0 )
      {
         summary->setText( tr( "No dated calibration is in effect." ) );
      }
      rows->selectRow( qMax( 0, currentRow ) );
   }
}

void US_CalibrationHistory::inspect()
{
   const auto selected = rows->selectionModel()->selectedRows();
   if ( selected.isEmpty() || !selected.first().data( Qt::UserRole ).isValid() )
   {
      return;
   }
   const auto       entry = selected.first().data( Qt::UserRole ).value<US_ChromaticHistory>();
   US_WidgetsDialog dialog( this );
   dialog.setWindowTitle( tr( "Calibration profile" ) );
   QVBoxLayout layout( &dialog );
   layout.setSpacing( 2 );
   layout.addWidget( dialog.us_banner( tr( "Calibration Profile" ) ) );
   layout.addWidget( dialog.us_label( tr( "Effective %1 UTC" ).arg( displayTime( entry.effectiveUTC ) ) ) );
   layout.addWidget( dialog.us_label( tr( "Reference Wavelength: %1 nm" ).arg( entry.referenceNm ) ) );
   auto* jump = dialog.us_spinbox();
   jump->setKeyboardTracking( false );
   jump->setSuffix( tr( " nm" ) );
   jump->setRange( US_ChromaticAberration::first, US_ChromaticAberration::last );
   auto* navigation = new QHBoxLayout;
   navigation->addWidget( dialog.us_label( tr( "Go to Wavelength:" ) ) );
   navigation->addWidget( jump, 1 );
   layout.addLayout( navigation );
   QStandardItemModel offsetsModel;
   offsetsModel.setHorizontalHeaderLabels( { tr( "Wavelength (nm)" ), tr( "Offset (cm)" ) } );
   auto*       table   = readOnlyTable( &offsetsModel, &dialog );
   const auto& offsets = entry.profile.corrections();
   for ( int i = 0; i < offsets.size(); ++i )
   {
      offsetsModel.appendRow( { new QStandardItem( QString::number( US_ChromaticAberration::first + i ) ),
                                new QStandardItem( QString::number( offsets[i], 'g', 7 ) ) } );
   }
   layout.addWidget( table );
   connect( jump,
            &QSpinBox::valueChanged,
            table,
            [table]( int nm )
            {
               const int row = nm - US_ChromaticAberration::first;
               table->selectRow( row );
               table->scrollTo( table->model()->index( row, 0 ), QAbstractItemView::PositionAtCenter );
            } );
   table->selectRow( 0 );
   jump->setValue( entry.referenceNm );
   auto* close = dialog.us_pushbutton( tr( "Close" ) );
   connect( close, &QPushButton::clicked, &dialog, &QDialog::accept );
   layout.addWidget( close );
   dialog.resize( fontMetrics().horizontalAdvance( '0' ) * 46, fontMetrics().height() * 24 );
   dialog.exec();
}


void US_CalibrationHistory::newEntry()
{
   const auto       now = QDateTime::currentDateTimeUtc();
   US_WidgetsDialog dialog( this );
   dialog.setWindowTitle( tr( "New entry — %1" ).arg( name ) );
   QGridLayout form( &dialog );
   form.setSpacing( 2 );
   form.addWidget( dialog.us_banner( tr( "New Calibration or Optical Service" ) ), 0, 0, 1, 2 );
   auto* event = dialog.us_comboBox();
   event->addItem( loaded.isEmpty() ? tr( "Calibration (load a profile first)" )
                                    : tr( "Calibration at %1 nm (loaded profile)" ).arg( reference ) );
   event->addItem( tr( "Optical service (end calibration coverage)" ) );
   form.addWidget( dialog.us_label( tr( "Record:" ) ), 1, 0 );
   form.addWidget( event, 1, 1 );

   QDateTimeEdit effective;
   US_Theme::tag( &effective, US_Theme::Edit );
   effective.setFont( event->font() );
   effective.setTimeZone( QTimeZone::UTC );
   effective.setDisplayFormat( "yyyy-MM-dd HH:mm:ss" );
   effective.setCalendarPopup( true );
   effective.setDateTime( now.addMSecs( -now.time().msec() ) );
   form.addWidget( dialog.us_label( tr( "Effective Time (UTC):" ) ), 2, 0 );
   form.addWidget( &effective, 2, 1 );
   form.addWidget( dialog.us_textlabel( tr( "Use the actual calibration or service time.\n"
                                            "Saving records this entry immediately, even if you cancel instrument edits." ),
                                        -1,
                                        QFont::Normal ),
                   3,
                   0,
                   1,
                   2 );
   auto* buttons = new QGridLayout;
   auto* save    = dialog.us_pushbutton( tr( "Save" ), !loaded.isEmpty() );
   save->setObjectName( "saveEntry" );
   auto* cancel = dialog.us_pushbutton( tr( "Cancel" ) );
   buttons->addWidget( save, 0, 0 );
   buttons->addWidget( cancel, 0, 1 );
   buttons->setColumnStretch( 0, 1 );
   buttons->setColumnStretch( 1, 1 );
   form.addLayout( buttons, 4, 0, 1, 2 );
   connect(
      event, &QComboBox::currentIndexChanged, &dialog, [&]( int index ) { save->setEnabled( index == 1 || !loaded.isEmpty() ); } );
   connect( cancel, &QPushButton::clicked, &dialog, &QDialog::reject );
   connect(
      save,
      &QPushButton::clicked,
      &dialog,
      [&]
      {
         QString       error;
         const bool    service = event->currentIndex() == 1;
         const QString question =
            service ? tr( "Record optical service for %1 at %2 UTC?\nRuns from that time until the next calibration "
                          "will use measured radii." )
                         .arg( name, effective.text() )
                    : tr( "Confirm that the loaded calibration for %1 took effect at %2 UTC with a %3 nm reference." )
                         .arg( name, effective.text() )
                         .arg( reference );
         if ( QMessageBox::question( &dialog,
                                     tr( "Confirm effective time" ),
                                     question,
                                     QMessageBox::Save | QMessageBox::Cancel,
                                     QMessageBox::Cancel ) != QMessageBox::Save )
         {
            return;
         }
         if ( US_ChromaticHistory::record( db, instrument, effective.dateTime(), service ? nullptr : &loaded, reference, error ) )
         {
            QMessageBox::information(
               &dialog, tr( "History saved" ), tr( "%1 effective %2 UTC" ).arg( event->currentText(), effective.text() ) );
            dialog.accept();
            return;
         }
         QMessageBox::warning( &dialog, tr( "History entry could not be saved" ), error );
      } );
   if ( dialog.exec() == QDialog::Accepted )
   {
      refresh();
   }
}
