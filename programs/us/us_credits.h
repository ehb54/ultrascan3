//! \file us_credits.h
#ifndef US_CREDITS_H
#define US_CREDITS_H

#include "us_dialog_controls.h"
#include "us_widgets_dialog.h"
#include <algorithm>

namespace US_Authors
{
const QString     director = QStringLiteral( "Borries Demeler" );
const QStringList left     = { "Emre Brookes", "Alexey Savelyev", "Gary Gorbet" };
const QStringList right    = { "Lukas Dobler", "Saeed Mortezazadeh", "Haben Gabir" };
}

//! Project acknowledgments, with a fixed Close action and reflowing name lists.
class US_Credits final : public US_WidgetsDialog
{
   public:
      explicit US_Credits( QWidget* parent ) : US_WidgetsDialog( parent, Qt::Dialog, false )
      {
         setWindowTitle( tr( "UltraScan Credits" ) );
         auto outer = new QVBoxLayout( this );
         outer->addWidget( us_banner( tr( "UltraScan III and LIMS III" ), 4 ) );
         scroll = new QScrollArea;
         scroll->setFrameShape( QFrame::NoFrame );
         scroll->setWidgetResizable( true );
         auto body   = new QWidget;
         auto layout = new QVBoxLayout( body );
         layout->setContentsMargins( 0, 0, 0, 0 );
         layout->setSpacing( 8 );

         auto lead = new QHBoxLayout;
         auto logo = new QLabel;
         logo->setPixmap( windowIcon().pixmap( 44, 44 ) );
         lead->addWidget( logo );
         auto director = new QVBoxLayout;
         director->setSpacing( 0 );
         director->addWidget( us_label( tr( "Project Director" ), 0, QFont::Normal ) );
         director->addWidget( us_label( US_Authors::director, 3, QFont::Bold ) );
         lead->addLayout( director, 1 );
         lead->setContentsMargins( 6, 3, 6, 3 );
         layout->addLayout( lead );

         QStringList developers = US_Authors::left + US_Authors::right;
         developers << "Weiming Cao" << "Bruce Dubbs" << "Kip Jay" << "Jeremy Mann" << "Suresh Marru"
                    << "Shabhaz Memon" << "Marlon Pierce" << "Raminder Singh" << "Dan Zollars";
         std::stable_sort( developers.begin(),
                           developers.end(),
                           []( const QString& a, const QString& b ) { return a.section( ' ', -1 ) < b.section( ' ', -1 ); } );
         addNames( layout, tr( "Software Development" ), developers );
         addNames( layout, tr( "Contributors" ), { "Nikolay Dokholyan", "Jose Garcia de la Torre",
                                                   "Haram Kim",         "Minji Kim",
                                                   "Brad Langford",     "Thomas Laue",
                                                   "Konrad Löhr",       "Luitgard Nagel-Steger",
                                                   "Zach Ozer",         "Karel Planken",
                                                   "Mattia Rocco",      "Virgil Schirf",
                                                   "Bruno Spotorno",    "Todd Stone",
                                                   "Giovanni Tassara",  "James Trbovich",
                                                   "Oleg Tsodikov",     "Johannes Walter",
                                                   "Nikola Wenta",      "Josh Wilson" } );
         layout->addWidget( us_banner( tr( "Research Funding" ), 1 ) );
         auto grants = new QGridLayout;
         grants->setContentsMargins( 6, 0, 6, 0 );
         grants->setVerticalSpacing( 0 );
         grants->addWidget( us_label( "NIH", 0, QFont::Bold ), 0, 0 );
         grants->addWidget( us_label( "NSF", 0, QFont::Bold ), 1, 0 );
         grants->addWidget( text( "RR022200  ·  GM120600" ), 0, 1 );
         grants->addWidget( text( "ACI-1339649  ·  TG-MCB070039" ), 1, 1 );
         grants->setColumnStretch( 1, 1 );
         layout->addLayout( grants );
         layout->addStretch();
         scroll->setWidget( body );
         outer->addWidget( scroll );
         auto close = us_pushbutton( tr( "Close" ) );
         close->setDefault( true );
         connect( close, &QPushButton::clicked, this, &QDialog::accept );
         auto footer = new QHBoxLayout;
         footer->addStretch( 1 );
         footer->addLayout( US_DialogControls::actionRow( { close } ), 1 );
         footer->addStretch( 1 );
         outer->addLayout( footer );
         scroll->viewport()->installEventFilter( this );
         reflow( 3 );
         const auto available = screen()->availableGeometry().size();
         const int  width     = qMin( available.width() - 32, 3 * columnWidth + 48 );
         const auto margins   = outer->contentsMargins();
         const int  inner     = width - margins.left() - margins.right();
         reflow( qBound( 1, inner / columnWidth, 3 ) );
         const int height = layout->totalHeightForWidth( inner );
         const int chrome = outer->sizeHint().height() - scroll->sizeHint().height();
         resize( width,
                 qMin( available.height() - 64,
                       chrome + ( height < 0 ? body->sizeHint().height() : height ) + fontMetrics().height() + 8 ) );
      }

   private:
      struct Group
      {
            QGridLayout*   grid;
            QList<QLabel*> labels;
      };
      QList<Group> groups;
      QScrollArea* scroll;
      int          columnWidth = 0;
      int          columns     = 0;

      QLabel*      text( const QString& value )
      {
         auto label = us_label( value, 0, QFont::Normal );
         label->setTextInteractionFlags( Qt::TextSelectableByMouse );
         label->setWordWrap( true );
         return label;
      }

      void addNames( QVBoxLayout* layout, const QString& title, const QStringList& names )
      {
         layout->addWidget( us_banner( title, 1 ) );
         Group group{ new QGridLayout, {} };
         group.grid->setContentsMargins( 6, 0, 6, 0 );
         group.grid->setVerticalSpacing( 1 );
         for ( const auto& name : names )
         {
            auto label  = text( name );
            columnWidth = qMax( columnWidth, label->fontMetrics().horizontalAdvance( name ) + 24 );
            group.labels.append( label );
         }
         layout->addLayout( group.grid );
         groups.append( group );
      }

      void reflow( int count )
      {
         if ( columns == count )
         {
            return;
         }
         for ( auto& group : groups )
         {
            while ( auto item = group.grid->takeAt( 0 ) )
            {
               delete item;
            }
            for ( int i = 0; i < qMax( columns, count ); ++i )
            {
               group.grid->setColumnStretch( i, i < count ? 1 : 0 );
            }
            for ( int i = 0; i < group.labels.size(); ++i )
            {
               group.grid->addWidget( group.labels[i], i / count, i % count );
            }
         }
         columns = count;
      }

      bool eventFilter( QObject* object, QEvent* event ) override
      {
         if ( object == scroll->viewport() && event->type() == QEvent::Resize )
         {
            reflow( qBound( 1, scroll->viewport()->width() / columnWidth, 3 ) );
         }
         return US_WidgetsDialog::eventFilter( object, event );
      }
};
#endif
