//! \file us_calibration_history.cpp
#include "us_calibration_history.h"
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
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
         painter->fillRect( option.rect, Qt::white );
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
   table->setStyleSheet(
      "QTableView { background: white; color: #17212b; gridline-color: #526476; border: 1px solid #394958; }"
      "QTableView::item:selected { background: #2b5ea7; color: white; }"
      "QHeaderView::section { background: #23384d; color: white; font-weight: bold; padding: 5px; border: 1px solid white; }" );
   return table;
}
}

US_CalibrationHistory::US_CalibrationHistory( IUS_DB2*                      connection,
                                              int                           id,
                                              const QString&                instrumentName,
                                              const US_ChromaticAberration& profile,
                                              double                        nm,
                                              QWidget*                      parent ) :
    QDialog( parent ),
    db( connection ),
    instrument( id ),
    name( instrumentName ),
    loaded( profile ),
    reference( nm )
{
   setWindowTitle( tr( "Manage Calibrations — %1" ).arg( name ) );
   auto* layout = new QVBoxLayout( this );
   auto* title  = new QLabel( tr( "%1 • Calibration history" ).arg( name ) );
   title->setTextFormat( Qt::PlainText );
   auto font = title->font();
   font.setBold( true );
   font.setPointSizeF( fontInfo().pointSizeF() * 1.2 );
   title->setFont( font );
   layout->addWidget( title );
   summary = new QLabel;
   summary->setObjectName( "historySummary" );
   summary->setTextFormat( Qt::PlainText );
   summary->setWordWrap( true );
   layout->addWidget( summary );

   model = new QStandardItemModel( this );
   model->setHorizontalHeaderLabels( { tr( "Period" ), tr( "Effective (UTC)" ), tr( "Event" ), tr( "Reference" ) } );
   rows = readOnlyTable( model, this );
   rows->setItemDelegateForColumn( 0, new PeriodDelegate( rows ) );
   auto* header = rows->horizontalHeader();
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

   auto* actions = new QDialogButtonBox( QDialogButtonBox::Close );
   view          = actions->addButton( tr( "View profile" ), QDialogButtonBox::ActionRole );
   view->setObjectName( "viewProfile" );
   auto* reload = actions->addButton( tr( "Refresh history" ), QDialogButtonBox::ActionRole );
   auto* add    = actions->addButton( tr( "New entry…" ), QDialogButtonBox::ActionRole );
   add->setObjectName( "newEntry" );
   add->setStyleSheet(
      "QPushButton { background: #2b5ea7; color: white; font-weight: bold; padding: 5px 10px; border: 2px solid #23384d; }"
      "QPushButton:focus { border: 2px dashed white; } QPushButton:pressed { background: #23384d; }" );
   layout->addWidget( actions );
   connect( actions, &QDialogButtonBox::rejected, this, &QDialog::reject );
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
   resize( fontMetrics().horizontalAdvance( '0' ) * 74, fontMetrics().height() * 21 );
}

void US_CalibrationHistory::showStatus( const QString& text, const QColor& color )
{
   summary->setText( text );
   summary->setStyleSheet( QString( "background: %1; color: white; font-weight: bold; padding: 7px;" ).arg( color.name() ) );
}

void US_CalibrationHistory::refresh()
{
   model->removeRows( 0, model->rowCount() );
   view->setEnabled( false );
   QString error;
   if ( !IUS_DB2::requireConnected( db, "Calibration history", error ) )
   {
      showStatus( tr( "History unavailable. %1" ).arg( error ), failed );
      return;
   }
   db->query( QStringList{ "list_instrument_chromatic_profiles", QString::number( instrument ) } );
   if ( db->lastErrno() != IUS_DB2::OK )
   {
      showStatus( tr( "History unavailable. %1" ).arg( db->lastError() ), failed );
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
            showStatus( tr( "Invalid current profile. %1" ).arg( error ), failed );
         }
         else if ( service )
         {
            showStatus( tr( "Service gap since %1 UTC. No calibration in effect." ).arg( time ), gap );
         }
         else
         {
            showStatus( tr( "Current calibration: %1 nm since %2 UTC" ).arg( entry.referenceNm ).arg( time ), active );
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
      showStatus( tr( "No dated entries for this instrument." ), past );
   }
   else
   {
      if ( currentRow < 0 )
      {
         showStatus( tr( "No dated calibration is in effect." ), gap );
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
   const auto entry = selected.first().data( Qt::UserRole ).value<US_ChromaticHistory>();
   QDialog    dialog( this );
   dialog.setWindowTitle( tr( "Calibration profile" ) );
   QVBoxLayout layout( &dialog );
   layout.addWidget( new QLabel(
      tr( "Effective %1 UTC\nReference wavelength: %2 nm" ).arg( displayTime( entry.effectiveUTC ) ).arg( entry.referenceNm ) ) );
   QSpinBox jump;
   jump.setPrefix( tr( "Go to " ) );
   jump.setKeyboardTracking( false );
   jump.setSuffix( tr( " nm" ) );
   jump.setRange( US_ChromaticAberration::first, US_ChromaticAberration::last );
   layout.addWidget( &jump );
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
   connect( &jump,
            &QSpinBox::valueChanged,
            table,
            [table]( int nm )
            {
               const int row = nm - US_ChromaticAberration::first;
               table->selectRow( row );
               table->scrollTo( table->model()->index( row, 0 ), QAbstractItemView::PositionAtCenter );
            } );
   table->selectRow( 0 );
   jump.setValue( entry.referenceNm );
   QDialogButtonBox close( QDialogButtonBox::Close );
   connect( &close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );
   layout.addWidget( &close );
   dialog.resize( fontMetrics().horizontalAdvance( '0' ) * 46, fontMetrics().height() * 24 );
   dialog.exec();
}


void US_CalibrationHistory::newEntry()
{
   const auto now = QDateTime::currentDateTimeUtc();
   QDialog    dialog( this );
   dialog.setWindowTitle( tr( "New entry — %1" ).arg( name ) );
   QFormLayout form( &dialog );
   form.setRowWrapPolicy( QFormLayout::WrapLongRows );
   form.setFieldGrowthPolicy( QFormLayout::AllNonFixedFieldsGrow );
   QComboBox event;
   event.addItem( loaded.isEmpty() ? tr( "Calibration (load a profile first)" )
                                   : tr( "Calibration at %1 nm (loaded profile)" ).arg( reference ) );
   event.addItem( tr( "Optical service (end calibration coverage)" ) );
   form.addRow( tr( "Record" ), &event );

   QDateTimeEdit effective;
   effective.setTimeZone( QTimeZone::UTC );
   effective.setDisplayFormat( "yyyy-MM-dd HH:mm:ss" );
   effective.setCalendarPopup( true );
   effective.setDateTime( now.addMSecs( -now.time().msec() ) );
   form.addRow( tr( "Effective time (UTC)" ), &effective );
   auto* guidance = new QLabel( tr( "Use the actual calibration or service time. Saving adds this entry immediately, "
                                    "independently of instrument edits." ) );
   guidance->setWordWrap( true );
   form.addRow( guidance );
   QDialogButtonBox buttons( QDialogButtonBox::Save | QDialogButtonBox::Cancel );
   auto*            save = buttons.button( QDialogButtonBox::Save );
   save->setEnabled( !loaded.isEmpty() );
   connect(
      &event, &QComboBox::currentIndexChanged, &dialog, [&]( int index ) { save->setEnabled( index == 1 || !loaded.isEmpty() ); } );
   form.addRow( &buttons );
   connect( &buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );
   connect(
      &buttons,
      &QDialogButtonBox::accepted,
      &dialog,
      [&]
      {
         QString       error;
         const bool    service = event.currentIndex() == 1;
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
               &dialog, tr( "History saved" ), tr( "%1 effective %2 UTC" ).arg( event.currentText(), effective.text() ) );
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
