//! \file us_dialog_controls.h
#ifndef US_DIALOG_CONTROLS_H
#define US_DIALOG_CONTROLS_H

#include "us_gui_settings.h"
#include "us_theme.h"
#include <QDateTimeEdit>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QTableView>
#include <QTimeZone>
#include <QWindow>
#include <initializer_list>

//! Opt-in layout and display helpers. The caller supplies UltraScan controls,
//! owns the data model and connects actions to its own workflow.
namespace US_DialogControls
{
// Equal columns that follow the widest button, including after a caption changes.
class ActionRow final : public QGridLayout
{
   public:
      void invalidate() override
      {
         int width = 0;
         for ( int i = 0; i < count(); ++i )
         {
            width = qMax( width, itemAt( i )->widget()->sizeHint().width() );
         }
         for ( int i = 0; i < count(); ++i )
         {
            // Setting a width invalidates again, so only set a new one.
            if ( columnMinimumWidth( i ) != width )
            {
               setColumnMinimumWidth( i, width );
            }
         }
         QGridLayout::invalidate();
      }
};

inline QGridLayout* actionRow( std::initializer_list<QPushButton*> buttons )
{
   auto* row    = new ActionRow;
   int   column = 0;
   for ( auto* button : buttons )
   {
      row->setColumnStretch( column, 1 );
      row->addWidget( button, 0, column++ );
   }
   row->invalidate();
   return row;
}

// Preserve the role and palette of the caller's us_banner or us_label.
inline QLabel* statusLabel( QLabel* label, const QString& accessibleName )
{
   label->setTextFormat( Qt::PlainText );
   label->setWordWrap( true );
   label->setAccessibleName( accessibleName );
   return label;
}

inline QDateTimeEdit* utcDateTimeEdit( QWidget* parent, const QDateTime& initial )
{
   auto* edit = new QDateTimeEdit( parent );
   US_Theme::tag( edit, US_Theme::Edit );
   edit->setFont( QFont( US_GuiSettings::fontFamily(), US_GuiSettings::fontSize() ) );
#if QT_VERSION >= QT_VERSION_CHECK( 6, 7, 0 )
   edit->setTimeZone( QTimeZone::UTC );
#else
   edit->setTimeSpec( Qt::UTC );
#endif
   edit->setDisplayFormat( "yyyy-MM-dd HH:mm:ss" );
   edit->setCalendarPopup( true );
   edit->setDateTime( initial.toUTC() );
   return edit;
}

// Account for the bold heading even when every data value is shorter.
class TableHeader final : public QHeaderView
{
   public:
      explicit TableHeader( QWidget* parent ) : QHeaderView( Qt::Horizontal, parent )
      {
      }

   protected:
      QSize sectionSizeFromContents( int column ) const override
      {
         QSize size = QHeaderView::sectionSizeFromContents( column );
         if ( !model() )
         {
            return size;
         }
         auto bold = font();
         bold.setBold( true );
         const QFontMetrics metrics( bold );
         const auto         heading = model()->headerData( column, Qt::Horizontal ).toString();
         size.setWidth( qMax( size.width(), metrics.horizontalAdvance( heading ) + 2 * metrics.horizontalAdvance( '0' ) ) );
         return size;
      }
};

// Stretch all columns by default, or give one column the space left by its neighbours.
inline QTableView* readOnlyTable( QAbstractItemModel* model, QWidget* parent, int stretchColumn = -1 )
{
   auto* table  = new QTableView( parent );
   auto* header = new TableHeader( table );
   table->setHorizontalHeader( header );
   table->setModel( model );
   table->setEditTriggers( QAbstractItemView::NoEditTriggers );
   table->setSelectionBehavior( QAbstractItemView::SelectRows );
   table->setSelectionMode( QAbstractItemView::SingleSelection );
   table->verticalHeader()->hide();
   US_Theme::tag( table, US_Theme::Edit );
   table->setFont( QFont( US_GuiSettings::fontFamily(), US_GuiSettings::fontSize() ) );
   header->setSectionResizeMode( QHeaderView::Stretch );
   auto applyModes = [header, stretchColumn]
   {
      // Set each section; changing the header's own mode reports the count again.
      for ( int i = 0; stretchColumn < header->count() && i < header->count(); ++i )
      {
         header->setSectionResizeMode( i, i == stretchColumn ? QHeaderView::Stretch : QHeaderView::ResizeToContents );
      }
   };
   if ( stretchColumn >= 0 )
   {
      applyModes();
      // New sections, such as after a model reset, start with the default mode.
      QObject::connect( header, &QHeaderView::sectionCountChanged, header, applyModes );
      table->verticalHeader()->setSectionResizeMode( QHeaderView::ResizeToContents );
      QObject::connect( header,
                        &QHeaderView::sectionResized,
                        table,
                        [table, stretchColumn]( int column )
                        {
                           if ( column == stretchColumn )
                           {
                              table->resizeRowsToContents();
                           }
                        } );
   }
   return table;
}
// Reserve screen space for the window manager. Only the body scrolls.
inline void fitScrollableDialog( QWidget* window, QScrollArea* scroll )
{
   auto* handle = window->parentWidget() ? window->parentWidget()->window()->windowHandle() : window->windowHandle();
   auto* screen = handle ? handle->screen() : QGuiApplication::primaryScreen();
   if ( !screen || !window->layout() || !scroll->widget() || !scroll->widget()->layout() )
   {
      return;
   }
   const auto available = screen->availableGeometry();
   auto       body      = scroll->widget();
   auto       layout    = window->layout();
   // Text changed since the last layout pass is not in the cached heights yet.
   for ( auto* child : body->findChildren<QWidget*>() )
   {
      if ( child->layout() )
      {
         child->updateGeometry();
      }
   }
   for ( auto* nested : body->findChildren<QLayout*>() )
   {
      nested->invalidate();
   }
   layout->activate();
   const auto metrics = window->fontMetrics();
   const int  width =
      qMin( available.width() - 32, qMax( qMax( 480, metrics.averageCharWidth() * 65 ), body->minimumSizeHint().width() + 56 ) );
   const int inner  = width - layout->contentsMargins().left() - layout->contentsMargins().right();
   int       height = body->layout()->totalHeightForWidth( inner );
   if ( height < 0 )
   {
      height = body->sizeHint().height();
   }
   const int chrome = layout->sizeHint().height() - scroll->sizeHint().height();
   window->resize( width, qMin( available.height() - 64, height + chrome + 10 ) );
}
}
#endif
