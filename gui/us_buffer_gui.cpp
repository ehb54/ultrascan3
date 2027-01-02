//! \file us_buffer_gui.cpp
#include "us_buffer_gui.h"
#include "us_constants.h"
#include "us_cosed_dialog.h"
#include "us_db2.h"
#include "us_db_provider.h"
#include "us_editor.h"
#include "us_eprofile.h"
#include "us_gui_settings.h"
#include "us_investigator.h"
#include "us_math2.h"
#include "us_notify.h"
#include "us_session.h"
#include "us_settings.h"
#include "us_table.h"
#include "us_theme.h"
#include "us_util.h"

#include <cmath>
#include <utility>

namespace
{
void showBufferSaveError( QWidget* parent, int result, const QString& error )
{
   if ( result == -6 )
   {
      US_Notify::warning( parent,
                          QObject::tr( "Local Buffer Copy Error" ),
                          QObject::tr( "The buffer was saved to the database, but its local disk copy could not be written.\n"
                                       "You do not need to save it to the database again.\n\n" ) +
                             error );
   }
   else if ( result < 0 )
   {
      // -8: the commit failed and the rollback was confirmed, so nothing was kept.
      // -10: the rollback could not be confirmed; the error text gives what is known.
      const QString message =
         result == -8    ? QObject::tr( "The database commit failed and the save was rolled back, so the buffer was "
                                        "not stored. You can save it again.\n" )
         : result == -10 ? QObject::tr( "The buffer save failed and its rollback could not be confirmed, so some of it "
                                        "may be stored. Check the stored buffer before retrying.\n" )
                         : QObject::tr( "Error saving the buffer to the database:\n" );
      US_Notify::critical(
         parent, QObject::tr( "DB Buffer Write Error" ), message + QObject::tr( "(Return Code = %1) " ).arg( result ) + error );
   }
}

bool hasSavedBufferIdentity( const US_Buffer& buf )
{
   if ( buf.GUID.isEmpty() || buf.description.isEmpty() )
   {
      return false;
   }
   for ( const US_CosedComponent& cc : std::as_const( buf.cosed_component ) )
   {
      if ( cc.GUID.isEmpty() )
      {
         return false;
      }
   }
   return true;
}

void collectLayoutWidgets( QLayout* layout, QList<QWidget*>& out )
{
   if ( layout == nullptr )
   {
      return;
   }
   for ( int ii = 0; ii < layout->count(); ++ii )
   {
      QLayoutItem* item = layout->itemAt( ii );
      if ( QWidget* w = item->widget() )
      {
         if ( ( w->focusPolicy() & Qt::TabFocus ) != 0 )
         {
            out << w;
         }
      }
      else if ( QLayout* child = item->layout() )
      {
         collectLayoutWidgets( child, out );
      }
   }
}

void clearLayout( QLayout* layout, QWidget* preserve = nullptr )
{
   if ( layout == nullptr )
   {
      return;
   }
   while ( QLayoutItem* item = layout->takeAt( 0 ) )
   {
      if ( QLayout* childLayout = item->layout() )
      {
         clearLayout( childLayout, preserve );
         delete childLayout;
      }
      else if ( QWidget* widget = item->widget() )
      {
         if ( widget != preserve )
         {
            widget->hide();
            delete widget;
         }
         delete item;
      }
      else
      {
         delete item;
      }
   }
}
}

//! Tab for selection of a buffer
US_BufferGuiSelect::US_BufferGuiSelect( int *invID, int *select_db_disk,
      US_Buffer *tmp_buffer ) : US_Widgets()
{
   buffer     = tmp_buffer;
   personID   = invID;
   db_or_disk = select_db_disk;
   from_db    = ( (*db_or_disk) == 1 );
   dbg_level  = US_Settings::us_debug();

   setPalette( US_GuiSettings::frameColor() );
   QGridLayout* main = new QGridLayout( this );
   main->setSpacing( 2 );
   main->setContentsMargins( 2, 2, 2, 2 );

   pb_cancel   = us_pushbutton( tr( "Cancel" ) );
   pb_accept   = us_pushbutton( tr( "Accept" ) );
   pb_spectrum = us_pushbutton( tr( "View Spectrum" ) );
   pb_delete   = us_pushbutton( tr( "Delete Buffer" ) );
   pb_info     = us_pushbutton( tr( "Buffer Details" ) );
   pb_help     = us_pushbutton( tr( "Help" ) );

   buffer_state_style = tr( "color: %1; background-color: white;" ) +
                        tr( "font-family: '%1';" ).arg( US_GuiSettings::fontFamily() ) +
                        tr( "font-size: %1pt; font-weight: bold;" ).arg( US_GuiSettings::fontSize() );

   lb_buffer_state  = new QLabel( this );
   lb_buffer_state->setText("");
   lb_buffer_state->setFixedHeight( 30 );
   lb_buffer_state->setStyleSheet( buffer_state_style.arg( "green" ) );
   lb_buffer_state->setFrameStyle( QFrame::StyledPanel | QFrame::Raised );
   lb_buffer_state->setAlignment ( Qt::AlignCenter );
   lb_buffer_state->setAutoFillBackground( true );

   QLabel* bn_select     = us_banner( tr( "Select a buffer to use" ) );
   QLabel* lb_search     = us_label( tr( "Search:" ) );
   lb_density            = us_label( tr( "Density (20" ) + DEGC
                                   + tr( ", g/cm<sup>3</sup>):" ) );
   QLabel* lb_ph         = us_label( tr( "pH:" ) );
   lb_viscosity          = us_label( tr( "Viscosity (20" ) + DEGC
                                   + tr( ", cP):" ) );
   QLabel* lb_compressib = us_label( tr( "Compressibility:" ) );

   le_search             = us_lineedit();
   le_search->setAccessibleName( tr( "Search" ) );
   lb_search->setBuddy( le_search );
   le_density            = us_lineedit();
   le_density->setAccessibleName( tr( "Density" ) );
   lb_density->setBuddy( le_density );
   le_ph                 = us_lineedit( "7.0000" );
   le_ph->setAccessibleName( tr( "pH" ) );
   lb_ph->setBuddy( le_ph );
   le_viscosity          = us_lineedit();
   le_viscosity->setAccessibleName( tr( "Viscosity" ) );
   lb_viscosity->setBuddy( le_viscosity );
   le_compressib         = us_lineedit();
   le_compressib->setAccessibleName( tr( "Compressibility" ) );
   lb_compressib->setBuddy( le_compressib );
   bn_bcomps             = us_banner( tr( "Buffer Components" ) );
   QLabel* bn_cosedcomps = us_banner( tr( "Cosedimenting Components" ) );

   lw_buffer_list        = us_listwidget();
   lw_buffer_list->setAccessibleName( tr( "Buffers" ) );
   lw_buffer_comps       = us_listwidget();
   lw_buffer_comps->setAccessibleName( tr( "Buffer Components" ) );
   lw_cosed_comps = us_listwidget();
   lw_cosed_comps->setAccessibleName( tr( "Cosedimenting Components" ) );

   QLabel* lb_temperature = us_label( tr( "Temperature:" ) );
   lb_temperature->setAlignment(Qt::AlignLeft);
   sl_temp = new QSlider(Qt::Horizontal);
   sl_temp->setMinimum(1);
   sl_temp->setMaximum(50);
   sl_temp->setSingleStep(1);
   sl_temp->setValue(20);
   QPushButton* pb_temp20C = us_pushbutton( tr ( "Reset Temperature" ) );
   QHBoxLayout* lo_temp = new QHBoxLayout();
   lo_temp->addWidget(lb_temperature);
   lo_temp->addWidget(sl_temp);
   lo_temp->addWidget(pb_temp20C);

   pb_accept->setEnabled( false );
   pb_delete->setEnabled( false );
   pb_info  ->setEnabled( false );
   bn_select->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
   bn_bcomps->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
   bn_cosedcomps->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
   us_setReadOnly( le_density,     true );
   us_setReadOnly( le_ph,          true );
   us_setReadOnly( le_viscosity,   true );
   us_setReadOnly( le_compressib,  true );
   lw_buffer_comps->setSelectionMode( QAbstractItemView::NoSelection );
   lw_cosed_comps->setSelectionMode( QAbstractItemView::NoSelection );

   int row = 0;
   main->addWidget( bn_select,       row++, 0, 1, 5 );
   main->addWidget( lb_search,       row,   0, 1, 1 );
   main->addWidget( le_search,       row,   1, 1, 2 );
   main->addWidget( pb_cancel,       row,   3, 1, 1 );
   main->addWidget( pb_accept,       row++, 4, 1, 1 );
   main->addWidget( lw_buffer_list, row, 0, 11, 3 );
   main->addWidget( pb_spectrum,     row,   3, 1, 1 );
   main->addWidget( pb_delete,       row++, 4, 1, 1 );
   main->addWidget( pb_info,         row,   3, 1, 1 );
   main->addWidget( pb_help,         row++, 4, 1, 1 );
   main->addWidget( lb_buffer_state, row++, 3, 1, 2 );
   main->addWidget( bn_bcomps, row++, 3, 1, 2 );
   main->addWidget( lw_buffer_comps, row, 3, 3, 2 );
   row += 3;
   main->addWidget( bn_cosedcomps, row++, 3, 1, 2 );
   main->addWidget( lw_cosed_comps, row, 3, 3, 2 );
   row += 3;
   main->addLayout( lo_temp,         row++, 0, 1, 5 );
   main->addWidget( lb_density,      row,   0, 1, 2 );
   main->addWidget( le_density,      row,   2, 1, 1 );
   main->addWidget( lb_ph,           row,   3, 1, 1 );
   main->addWidget( le_ph,           row++, 4, 1, 1 );
   main->addWidget( lb_viscosity,    row,   0, 1, 2 );
   main->addWidget( le_viscosity,    row,   2, 1, 1 );
   main->addWidget( lb_compressib,   row,   3, 1, 1);
   main->addWidget( le_compressib,   row,   4, 1, 1);

   chainTabOrder( { le_search,
                    lw_buffer_list,
                    pb_cancel,
                    pb_accept,
                    pb_spectrum,
                    pb_delete,
                    pb_info,
                    pb_help,
                    lw_buffer_comps,
                    lw_cosed_comps,
                    sl_temp,
                    pb_temp20C,
                    le_density,
                    le_ph,
                    le_viscosity,
                    le_compressib } );

   connect( le_search,      &QLineEdit::textChanged,
            this,           &US_BufferGuiSelect::search );
   connect( pb_cancel,      &QAbstractButton::clicked,
            this,           &US_BufferGuiSelect::reject );
   connect( pb_accept,      &QAbstractButton::clicked,
            this,           &US_BufferGuiSelect::accept_buffer );
   connect( pb_info,        &QAbstractButton::clicked,
            this,           &US_BufferGuiSelect::info_buffer );
   connect( pb_help,        &QAbstractButton::clicked,
            this,           &US_BufferGuiSelect::help );
   connect( lw_buffer_list, &QListWidget::itemSelectionChanged,
            this,           qOverload<>( &US_BufferGuiSelect::select_buffer ) );
   connect( pb_spectrum,    &QAbstractButton::clicked,
            this,           &US_BufferGuiSelect::spectrum );
   connect( pb_delete,      &QAbstractButton::clicked,
            this,           &US_BufferGuiSelect::delete_buffer );
   connect( pb_temp20C,     &QAbstractButton::clicked,
            this,           &US_BufferGuiSelect::set_temp20 );
   connect( sl_temp,        &QAbstractSlider::valueChanged,
            this,           &US_BufferGuiSelect::calc_visc_dent_temp );

   US_BufferComponent::getAllFromHD( component_list );

   init_buffer();
}

bool US_BufferGuiSelect::load_buffer(const QString& load_init, US_Buffer& buffer) {
   bool loaded = false;

   if (QFile::exists(load_init))
   {  // Argument is a file path
      if (buffer.readFromDisk(load_init))
      {
         loaded = true;
         this->buffer = &buffer;
         return loaded;
      }
   }
   else {
      // get all buffers from the chosen source
      query();
   }
   for (int i = 0; i < descriptions.size(); i++ ) {
      DbgLv( 1 ) << "BufS:  load_buffer:  i" << i << "desc" << descriptions[i] << "GUID" << GUIDs[i] << "bufferID" << bufferIDs[i];
      if (bufferIDs[i] == load_init || GUIDs[i] == load_init ) {
         // found the matching buffer, let's load it
         if ( from_db ) {
            if ( !read_from_db( bufferIDs[i] ) )
            {
               return false;
            }
            buffer = *(this->buffer);
         } else {
            if ( !buffer.readFromDisk( filenames[i] ) )
            {
               return false;
            }
            buffer.component.clear();

            for (const auto& index : buffer.componentIDs)
            {
               buffer.component << component_list[ index ];
            }
         }
         // check if buffer is properly loaded
         if ( buffer.description == descriptions[i] ) {
            loaded = true;
            this->buffer = &buffer;
            return true;
         }
      }
   }
   return loaded;
}

void US_BufferGuiSelect::select_buffer()
{
   // A row without a record (none selected, or the empty-list placeholder)
   if ( lw_buffer_list->currentRow() < 0 || lw_buffer_list->currentRow() >= buffer_metadata.size() )
   {
DbgLv(1) << "BufS:  selbuf: ROW<0";
      reset();
      return;
   }
else
DbgLv(1) << "BufS:  selbuf: ROW" << lw_buffer_list->currentRow();

   QListWidgetItem *item = lw_buffer_list->currentItem();
   if ( from_db )
   {
      if ( !read_from_db( item ) )
      {
         reset();
         return;
      }
   }
   else if ( !read_from_disk( item ) )
   {
      reset();
      return;
   }

   // Write values to screen
   le_density   ->setText( QString::number( buffer->density,    'f', 6 ) );
   le_viscosity ->setText( QString::number( buffer->viscosity,  'f', 5 ) );
   le_ph        ->setText( QString::number( buffer->pH,         'f', 4 ) );
   le_compressib->setText( QString::number( buffer->compressibility, 'e', 4 ) );

   if ( buffer->manual )
   {
      lb_buffer_state->setText( "Manual Buffer" );
      lb_buffer_state->setStyleSheet( buffer_state_style.arg( "red" ) );
   } else
   {
      lb_buffer_state->setText( "Automatic Temperature Correction" );
      lb_buffer_state->setStyleSheet( buffer_state_style.arg( "green" ) );
   }

   populate_components();

   pb_accept->setEnabled ( true );
   pb_delete->setEnabled ( true );
   pb_info  ->setEnabled ( true );
   set_temp20();
   emit bufferLoaded();
}

// Select the buffer for the currently selected list item
void US_BufferGuiSelect::select_buffer( QListWidgetItem *tmp_item )
{
   QListWidgetItem *item = tmp_item;
   const int        row  = lw_buffer_list->row( item );
   if ( row < 0 || row >= buffer_metadata.size() )
   {
      reset();
      return;
   }
   if ( from_db )
   {
      if ( !read_from_db( item ) )
      {
         reset();
         return;
      }
   }
   else if ( !read_from_disk( item ) )
   {
      reset();
      return;
   }

   // Write values to screen
   le_density   ->setText( QString::number( buffer->density,    'f', 6 ) );
   le_viscosity ->setText( QString::number( buffer->viscosity,  'f', 5 ) );
   le_ph        ->setText( QString::number( buffer->pH,         'f', 4 ) );
   le_compressib->setText( QString::number( buffer->compressibility, 'e', 4 ) );

   populate_components();

   pb_accept->setEnabled( true );
   pb_delete->setEnabled( true );
   emit bufferLoaded();
}

void US_BufferGuiSelect::populate_components()
{
   lw_buffer_comps->clear();
   lw_cosed_comps->clear();

   if ( !buffer->cosed_component.isEmpty() )
   {
      DbgLv( 2 ) << "BufS: buffer with cosed components";
      bn_bcomps->setText( tr( "Overlaying Cosedimenting Components" ) );
      lw_cosed_comps->setEnabled( true );
      DbgLv( 1 ) << "BufS: desc" << buffer->description << "cosedsize" << buffer->cosed_component.size();
      for ( const US_CosedComponent& cc : std::as_const( buffer->cosed_component ) )
      {
         show_cosed_component( cc.name, cc.conc, cc.overlaying );
      }
   }
   else
   {
      bn_bcomps->setText( tr( "Buffer Components" ) );
      lw_cosed_comps->setEnabled( false );
      DbgLv( 1 ) << "BufS: desc" << buffer->description << "compsize" << buffer->componentIDs.size();
      for ( int ii = 0; ii < buffer->componentIDs.size(); ii++ )
      {
         show_component( buffer->componentIDs[ii], buffer->concentration[ii] );
      }
   }
}

// Show each component for the current buffer
void US_BufferGuiSelect::show_component( const QString& componentID, double conc )
{
   QString name  = component_list[ componentID ].name;
   QString unit  = component_list[ componentID ].unit;

   QString sconc = QString::number( conc, 'f', 1 );

DbgLv(1) << "shco: name conc unit" << name << sconc << unit
 << "id" << componentID;
   lw_buffer_comps->addItem( name + " (" + sconc + " " + unit + ")" );
}

// Show each cosed component for the current buffer
void US_BufferGuiSelect::show_cosed_component( const QString& name, double conc, bool overlay )
{
   const QString unit  = QString( "mM" );
   const QString sconc = QString::number( conc * 1000.0, 'f', 3 );

   DbgLv( 1 ) << "shcosco: name conc unit" << name << sconc << unit << overlay;
   if ( overlay )
   {
      lw_buffer_comps->addItem( name + " (" + sconc + " " + unit + ")" );
   }
   else
   {
      lw_cosed_comps->addItem( name + " (" + sconc + " " + unit + ")" );
   }
}

// Read buffer information from the local disk. On failure the user is told
// and the buffer is unchanged.
bool US_BufferGuiSelect::read_from_disk( QListWidgetItem* item )
{
   int row = lw_buffer_list->row( item );
   if ( row < 0 || row >= buffer_metadata.size() || buffer_metadata[row].index >= filenames.size() )
   { // Not a listed record; leave the loaded buffer unchanged
      return false;
   }
   int buf = buffer_metadata[ row ].index;
   DbgLv( 1 ) << "row: " << row << " buf: " << buf;
   // Read into a copy so a failed read leaves the current buffer as it is
   US_Buffer loaded = *buffer;
   loaded.extinction.clear();

   QString error;
   if ( !loaded.readFromDisk( filenames[buf], &error ) )
   {
      const QString detail = error.isEmpty() ? filenames[buf] : QStringLiteral( "%1\n%2" ).arg( filenames[buf], error );
      US_Notify::warning( this, tr( "Buffer Not Loaded" ), tr( "The buffer file could not be read:\n%1" ).arg( detail ) );
      return false;
   }

   loaded.component.clear();

   for ( int ii = 0; ii < loaded.componentIDs.size(); ii++ )
   {
      QString index = loaded.componentIDs[ii];
      loaded.component << component_list[index];
   }
   *buffer = loaded;
   return true;
}

// Read buffer information from the database (by buffer list item)
bool US_BufferGuiSelect::read_from_db( QListWidgetItem* item )
{
   int row = lw_buffer_list->row( item );
   QString bufferID = buffer_metadata[ row ].bufferID;
   DbgLv( 1 ) << "BufS-rddb-item  row" << row << "bufID" << bufferID;
   return read_from_db( bufferID );
}

// Read buffer information from the database (by buffer ID). On failure the user is told
// and the buffer is unchanged.
bool US_BufferGuiSelect::read_from_db( const QString& bufferID )
{
   auto db = US_DBProvider::open();

   // Get the buffer data from the database
   if ( db->lastErrno() != IUS_DB2::OK )
   {
      connect_error( db->lastError() );
      return false;
   }

   DbgLv( 1 ) << "BufS-rddb-bfid  bufID" << bufferID;
   QString error;
   if ( !buffer->readFromDB( db.get(), bufferID, &error ) )
   {
      const QString reason = !error.isEmpty()            ? error
                             : db->lastError().isEmpty() ? tr( "the buffer or one of its components was not found" )
                                                         : db->lastError();
      US_Notify::warning(
         this, tr( "Buffer Not Loaded" ), tr( "Buffer %1 could not be read from the database:\n%2" ).arg( bufferID, reason ) );
      return false;
   }
   if ( buffer->component.size() > 0 )
   {
      DbgLv( 1 ) << "BufS-rddb-bfid   comp0 nm,rng,un,id" << buffer->component[0].name << buffer->component[0].range
                 << buffer->component[0].unit << buffer->component[0].componentID;
   }
   if ( !buffer->cosed_component.isEmpty() )
   {
      DbgLv( 1 ) << "BufS-rddb-bfid   cosed_comp0 nm,conc,o,id" << buffer->cosed_component[0].name
                 << buffer->cosed_component[0].conc << buffer->cosed_component[0].overlaying
                 << buffer->cosed_component[0].componentID;
   }
   return true;
}

// Accept the currently selected buffer
void US_BufferGuiSelect::accept_buffer( void )
{
   set_temp20();
   emit bufferAccepted();
}

// Initialize buffer information, often after re-entry to the Select tab
void US_BufferGuiSelect::init_buffer( void )
{
   from_db       = ( (*db_or_disk) == 1 );
   QString bguid = buffer->GUID;
   QString bufid = buffer->bufferID;
   int idBuf     = bufid.toInt();
DbgLv(1) << "BufS-initb: db_or_disk" << *db_or_disk << "from_db" << from_db;
DbgLv(1) << "BufS-initb:   bufID bufGUID" << bufid << bguid << idBuf;
DbgLv(1) << "BufS-initb:   bufpH" << buffer->pH;

   if ( ( from_db  &&  idBuf < 0 )  ||
        ( !from_db  &&  bguid.isEmpty() ) )
   {
      lw_buffer_list->setCurrentRow( -1 );
   }

   query();
DbgLv(1) << "BufS-initb:   post-q:bufID bufGUID" << bufid << bguid;

   if ( ! bguid.isEmpty() )
   {  // There is a selected buffer, select a list item
      if ( from_db ) // DB access
      {
         // Search for bufferID
         for ( int ii = 0; ii < buffer_metadata.size(); ii++ )
         {
            if ( bufid == buffer_metadata[ ii ].bufferID )
            {
DbgLv(1) << "BufS-initb:  ii" << ii << "match bufID"<< buffer->bufferID;
               lw_buffer_list->setCurrentRow( ii );
               QListWidgetItem* item = lw_buffer_list->item( ii );
               select_buffer( item );
               break;
            }
         }
      }

      else            // Disk access
      {
         // Search for GUID
         for ( int ii = 0; ii < buffer_metadata.size(); ii++ )
         {
            if ( bguid == buffer_metadata[ ii ].guid )
            {
               lw_buffer_list->setCurrentRow( ii );
               QListWidgetItem* item = lw_buffer_list->item( ii );
               select_buffer( item );
               break;
            }
         }
      }
   }
   else
   {  // There is no selected buffer, de-select a list item
      lw_buffer_list->setCurrentRow( -1 );

      reset();
   }
}

// If called with string initialized, this function
//  will search buffers matching search string
void US_BufferGuiSelect::search( QString const& text )
{
   QString sep = ";";
   QStringList sortdesc;
   lw_buffer_list  ->clear();
   buffer_metadata.clear();
   sortdesc       .clear();
   int dsize   = descriptions.size();    

   for ( int ii = 0; ii < descriptions.size(); ii++ )
   {  // get list of filtered-description + index strings
      if ( descriptions[ ii ].contains(
         QRegularExpression( ".*" + text + ".*", QRegularExpression::CaseInsensitiveOption ) )  &&
         ! descriptions[ ii].isEmpty() )
      {
         sortdesc << descriptions[ ii ] + sep + QString::number( ii );
      }
   }

   // sort the descriptions
   sortdesc.sort();
DbgLv(1) << "BufS-search:  descsize" << dsize
 << "sortsize" << sortdesc.size();

   for ( int jj = 0; jj < sortdesc.size(); jj++ )
   {  // build list of sorted meta data and ListWidget entries
      int ii      = sortdesc[ jj ].section( sep, 1, 1 ).toInt();

      if ( ii < 0  ||  ii >= dsize )
      {
DbgLv(1) << "BufS-search:  *ERROR* ii" << ii << "jj" << jj
 << "sdesc" << sortdesc[jj].section(sep,0,0);
         continue;
      }
      BufferInfo info;
      info.index       = ii;
      info.description = descriptions[ ii ];
      info.guid        = GUIDs       [ ii ];
      info.bufferID    = bufferIDs   [ ii ];

      buffer_metadata << info;

      lw_buffer_list->addItem( info.description );
   }

   // Rebuilding the list drops the selection without a selection signal, so
   // actions that need a selected buffer must be reset here.
   if ( lw_buffer_list->currentRow() < 0 )
   {
      reset();
   }
}

// Verify path to local buffer files and create directory if need be
bool US_BufferGuiSelect::buffer_path( QString& path )
{
   QDir dir;
   path = US_Settings::dataDir() + "/buffers";

   if ( ! dir.exists( path ) )
   {
      if ( ! dir.mkpath( path ) )
      {
         US_Notify::critical( this, tr( "Bad Buffer Path" ), tr( "Could not create default directory for buffers\n" ) + path );
         return false;
      }
   }

   return true;
}

// Display detailed information on selected buffer
void US_BufferGuiSelect::info_buffer( void )
{
   QStringList lines;
   QString inf_text;
   QString big_line( "" );
   int mxlch    = 0;
   int nspec    = buffer->extinction.keys().count();
   DbgLv( 1 ) << "#NSPEC:  " << nspec;
   int ncomp    = buffer->component.count();
   int          ncosedcomp = buffer->cosed_component.count();
   QFont tfont( QFont( US_Widgets::fixedFont().family(),
                       US_GuiSettings::fontSize() - 1 ) );
   QFontMetrics fmet( tfont );

   // Compose buffer information lines
   lines << tr( "Detailed information on the selected buffer" );
   lines << "";
   lines << tr( "Description:              " ) + buffer->description;
   lines << tr( "Density:                  " ) + QString::number(
                                                    buffer->density );
   lines << tr( "Viscosity:                " ) + QString::number(
                                                    buffer->viscosity );
   lines << tr( "pH:                       " ) + QString::number(
                                                    buffer->pH );
   lines << tr( "Compressibility:          " ) + QString::number(
                                                    buffer->compressibility );
   lines << tr( "Manual density,viscosity: " ) + ( buffer->manual
                                                   ? tr( "ON" ) : tr( "off" ) );
   lines << tr( "Database ID (-1==HD):     " ) + buffer->bufferID;
   lines << tr( "Global Identifier:        " ) + buffer->GUID;
   lines << tr( "Inputting Investigator:   " ) + buffer->person;
   lines << tr( "Spectrum pairs Count:     " ) + QString::number( nspec );
   lines << tr( "Components Count:         " ) + QString::number( ncomp );
   lines << tr( "Cosedimenting Components Count: " ) + QString::number( ncosedcomp );
   lines << "";

   // Compose the sections on each component
   for ( int ii = 0; ii < ncomp; ii++ )
   {
      US_BufferComponent bcomp = buffer->component[ ii ];
      QString compx   = tr( "%1 of %2" ).arg( ii + 1 ).arg( ncomp );
      QString dcoeffs = QString::number( bcomp.dens_coeff[ 0 ] ) + " " +
                        QString::number( bcomp.dens_coeff[ 1 ] ) + " " +
                        QString::number( bcomp.dens_coeff[ 2 ] ) + " " +
                        QString::number( bcomp.dens_coeff[ 3 ] ) + " " +
                        QString::number( bcomp.dens_coeff[ 4 ] ) + " " +
                        QString::number( bcomp.dens_coeff[ 5 ] );
      QString vcoeffs = QString::number( bcomp.visc_coeff[ 0 ] ) + " " +
                        QString::number( bcomp.visc_coeff[ 1 ] ) + " " +
                        QString::number( bcomp.visc_coeff[ 2 ] ) + " " +
                        QString::number( bcomp.visc_coeff[ 3 ] ) + " " +
                        QString::number( bcomp.visc_coeff[ 4 ] ) + " " +
                        QString::number( bcomp.visc_coeff[ 5 ] );
      QString sgradf  = bcomp.grad_form ? tr( "YES" ) : tr( "no" );
      QString concen  = QString::number( buffer->concentration[ ii ] );

      lines << "  " + tr( "Component index:          " ) + compx;
      lines << "  " + tr( "Component ID:             " ) + bcomp.componentID;
      lines << "  " + tr( "Name:                     " ) + bcomp.name;
      lines << "  " + tr( "Concentration:            " ) + concen + " " + bcomp.unit;
      lines << "  " + tr( "Density Coefficients:     " ) + dcoeffs;
      lines << "  " + tr( "Viscosity Coefficients:   " ) + vcoeffs;
      lines << "  " + tr( "Range:                    " ) + bcomp.range;
      lines << "  " + tr( "Gradient Forming:         " ) + sgradf;
      lines << "";
   }

   // Compose the sections on each cosedimenting component
   for ( int ii = 0; ii < ncosedcomp; ii++ )
   {
      const US_CosedComponent& bcomp = buffer->cosed_component[ii];
      const QString            compx = tr( "%1 of %2" ).arg( ii + 1 ).arg( ncosedcomp );
      const QString dcoeffs          = QString::number( bcomp.dens_coeff[0] ) + " " + QString::number( bcomp.dens_coeff[1] ) + " " +
                              QString::number( bcomp.dens_coeff[2] ) + " " + QString::number( bcomp.dens_coeff[3] ) + " " +
                              QString::number( bcomp.dens_coeff[4] ) + " " + QString::number( bcomp.dens_coeff[5] );
      const QString vcoeffs = QString::number( bcomp.visc_coeff[0] ) + " " + QString::number( bcomp.visc_coeff[1] ) + " " +
                              QString::number( bcomp.visc_coeff[2] ) + " " + QString::number( bcomp.visc_coeff[3] ) + " " +
                              QString::number( bcomp.visc_coeff[4] ) + " " + QString::number( bcomp.visc_coeff[5] );
      const QString concen  = QString::number( bcomp.conc * 1000.0 );
      const QString o_layed = bcomp.overlaying ? tr( "Overlayed" ) : tr( "Not Overlayed" );

      lines << "  " + tr( "Cosed Component index:           " ) + compx;
      lines << "  " + tr( "Component ID:                    " ) + bcomp.componentID;
      lines << "  " + tr( "Name:                            " ) + bcomp.name;
      lines << "  " + tr( "Concentration:                   " ) + concen + " mM";
      lines << "  " + tr( "Sedimentation Coefficient (s):   " ) + QString::number( bcomp.s_coeff, 'g', 5 );
      lines << "  " + tr( "Diffusion Coeff (cm^2/s):        " ) + QString::number( bcomp.d_coeff, 'g', 5 );
      lines << "  " + tr( "Vbar (cm^3/g):                   " ) + QString::number( bcomp.vbar, 'g', 5 );
      lines << "  " + tr( "Start condition:                 " ) + o_layed;
      lines << "  " + tr( "Density Coefficients:            " ) + dcoeffs;
      lines << "  " + tr( "Viscosity Coefficients:          " ) + vcoeffs;
      lines << "";
   }

   // Compose the section for any extinction spectrum
   QString stitle  = tr( "  Extinction Spectrum:      " );
   QString spline  = stitle;
   QList< double >  keys = buffer->extinction.keys();
DbgLv(1) << "BufS-info: keys" << keys;
DbgLv(1) << "BufS-info values" << buffer->extinction.values();
   for ( int ii = 0; ii < nspec; ii++ )
   {
      double waveln   = keys[ ii ];
      double extinc   = buffer->extinction[ waveln ];
      DbgLv( 1 ) << "BufS-info:  ii" << ii << "waveln extinc" << waveln << extinc;

      QString spair;    
      if (extinc < 0)
	spair = QString::number( waveln ) + " /" +
	        QString::number( extinc, 'f', 4) + "  ";
      else 
	spair = QString::number( waveln ) + " / " +
	        QString::number( extinc, 'f', 4) + "  ";
      
      spline         += spair;

      if ( ( ii % 4 ) == 3  ||  ( ii + 1 ) == nspec )
      {
         lines << spline;
         spline          = stitle;
      }
   }
   if ( nspec > 0 )  lines << "";

   // Create a single text string of info lines
   int nlines   = lines.count();

   for ( int ii = 0; ii < nlines; ii++ )
   {
      QString cur_line = lines[ ii ];
      int nlchr        = cur_line.length();

      if ( nlchr > mxlch )
      {
         mxlch         = nlchr;
         big_line      = cur_line;
      }

      inf_text     += cur_line + "\n";
   }

   // Build and show the buffer details dialog
   int iwid     = fmet.horizontalAdvance( big_line ) + 40;
   int ihgt     = fmet.lineSpacing() * qMin( 22, nlines ) + 80;

   US_Editor* buf_info = new US_Editor( US_Editor::DEFAULT, true,
                                        QString(), this );
   buf_info->setWindowTitle( tr( "Detailed Selected Buffer Information" ) );
   buf_info->move( pos() + QPoint( 200, 200 ) );
   buf_info->resize( iwid, ihgt );
   buf_info->e->setFont( tfont );
   buf_info->e->setText( inf_text );
   buf_info->show();
}

// Display a spectrum dialog for list/manage
void US_BufferGuiSelect::spectrum( void )
{
   DbgLv( 1 ) << buffer->extinction;

   if ( buffer->extinction.isEmpty() )
   {
      US_Notify::information( this, tr( "WARNING" ), tr( "Buffer does not have spectrum data!" ) );
   }
   else
   {
      US_ViewSpectrum* w = new US_ViewSpectrum( buffer->extinction );
      w->setParent( this, Qt::Window );
      w->show();
   }
}

// Remove a selected buffer
void US_BufferGuiSelect::delete_buffer( void )
{
   if ( buffer->GUID.size() == 0 || lw_buffer_list->currentRow() < 0 )
   {
      US_Notify::information( this, tr( "Attention" ), tr( "First select the buffer to be deleted." ) );
      return;
   }

   int response = QMessageBox::question( this,
            tr( "Confirmation" ),
            tr( "Delete this buffer?\n"
                "Click 'OK' to proceed..." ),
            QMessageBox::Ok, QMessageBox::Cancel );

   if ( response != QMessageBox::Ok ) return;

   if ( from_db )
      delete_db();
   else
      delete_disk();

   reset();
   query();
}

// Delete a buffer from local disk
void US_BufferGuiSelect::delete_disk( void )
{
   QString bufGUID = buffer->GUID;
   QString path;
   if ( ! buffer_path( path ) ) return;

   bool    newFile;
   QString filename = US_Buffer::get_filename( path, bufGUID, newFile );

   if ( buffer_in_use( bufGUID ) )
   {
      US_Notify::warning( this,
                          tr( "Buffer Not Deleted" ),
                          tr( "The buffer could not be deleted,\n"
                              "since it is in use in one or more solutions." ) );
      return;
   }

   if ( ! newFile )
   {
      QFile f( filename );
      f.remove();
   }
}

// Determine if a given buffer GUID is in use
bool US_BufferGuiSelect::buffer_in_use( QString& bufferGUID )
{
   bool in_use = false;
   QString soldir = US_Settings::dataDir() + "/solutions/";
   QStringList sfilt( "S*.xml" );
   QStringList snames = QDir( soldir )
      .entryList( sfilt, QDir::Files, QDir::Name );

   for ( int ii = 0;  ii < snames.size(); ii++ )
   {
      QString sfname = soldir + snames.at( ii );
      QFile sfile( sfname );

      if ( ! sfile.open( QIODevice::ReadOnly | QIODevice::Text ) ) continue;

      QXmlStreamReader xml( &sfile );

      while ( ! xml.atEnd() )
      {
         xml.readNext();

         if ( xml.isStartElement()  &&  xml.name() == "buffer" )
         {
            QXmlStreamAttributes atts = xml.attributes();

            if ( atts.value( "guid" ).toString() == bufferGUID )
            {
               in_use = true;
               break;
            }
         }
      }

      sfile.close();

      if ( in_use )  break;
   }

   return in_use;
}

// Delete a buffer from the database (if not in use by another table type)
void US_BufferGuiSelect::delete_db( void )
{
   auto db = US_DBProvider::open();

   if ( db->lastErrno() != IUS_DB2::OK )
   {
      connect_error( db->lastError() );
      return;
   }

   QStringList q( "get_bufferID" );
   q << buffer->GUID;

   db->query( q );

   int status = db->lastErrno();

   if (  status == IUS_DB2::OK )
   {
      db->next();
      QString bufferID = db->value( 0 ).toString();

      q[ 0 ] = "delete_buffer";
      q[ 1 ] = bufferID;
      status = db->statusQuery( q );

      QString compType("Buffer");
   }

   if ( status == IUS_DB2::BUFFR_IN_USE )
   {
      US_Notify::warning( this,
                          tr( "Buffer Not Deleted" ),
                          tr( "This buffer could not be deleted since\n"
                              "it is in use in one or more solutions." ) );
      return;
   }

   if ( status != IUS_DB2::OK )
   {
      US_Notify::warning( this, tr( "Attention" ), tr( "Delete failed.\n\n" ) + db->lastError() );
   }
}

// Reread all buffer information from DB or local disk
void US_BufferGuiSelect::query( void )
{
   if ( from_db )
   {
      read_db();
   }
   else
   {
      read_buffer();
   }
}

// Show an empty list: the placeholder is not a record, and records listed
// earlier must not be matched or selected any more
void US_BufferGuiSelect::show_no_buffers( void )
{
   buffer_metadata.clear();
   lw_buffer_list->addItem( tr( "No buffer files found." ) );
   lw_buffer_list->item( 0 )->setFlags( Qt::NoItemFlags );
   reset();
}

// Read buffer information from local disk
void US_BufferGuiSelect::read_buffer( void )
{
   QString path;
   if ( ! buffer_path( path ) ) return;

   // Drop the old list and its records first: clearing a list with a selected
   // row signals a selection, which must not read the records being replaced
   buffer_metadata.clear();
   lw_buffer_list->clear();

   filenames   .clear();
   descriptions.clear();
   GUIDs       .clear();
   bufferIDs   .clear();
   le_search->  clear();
   le_search->setReadOnly( true );

   /*
   *   bool desc_set = le_description->text().size() > 0;
   *   pb_save  ->setEnabled( desc_set );
   *   pb_update->setEnabled( desc_set );
   *   pb_del   ->setEnabled( false );
   */

   QDir f( path );
   QStringList filter( "B*.xml" );
   QStringList f_names = f.entryList( filter, QDir::Files, QDir::Name );

   for ( int ii = 0; ii < f_names.size(); ii++ )
   {
      QFile b_file( path + "/" + f_names[ ii ] );

      if ( ! b_file.open( QIODevice::ReadOnly | QIODevice::Text) ) continue;

      QXmlStreamReader xml( &b_file );

      while ( ! xml.atEnd() )
      {
         xml.readNext();

         if ( xml.isStartElement() )
         {
            if ( xml.name() == "buffer" )
            {
               QXmlStreamAttributes a = xml.attributes();
               descriptions << a.value( "description" ).toString();
               GUIDs        << a.value( "guid"        ).toString();
               filenames    << path + "/" + f_names[ ii ];
               bufferIDs    << "";
               break;
            }
         }
      }
   }

   lw_buffer_list->clear();

   if ( descriptions.size() == 0 )
      show_no_buffers();
   else
   {
      le_search->setReadOnly( false );
      search();
   }
}

// Read buffer information from the database
void US_BufferGuiSelect::read_db( void )
{
   auto db = US_DBProvider::open();

   if ( db->lastErrno() != IUS_DB2::OK )
   {
      connect_error( db->lastError() );
      return;
   }

   // Drop the old list and its records first: clearing a list with a selected
   // row signals a selection, which must not read the records being replaced
   buffer_metadata.clear();
   lw_buffer_list->clear();

   bufferIDs   .clear();
   descriptions.clear();
   GUIDs       .clear();
   le_search->  clear();
   le_search->setText( "" );
   le_search->setReadOnly( true );

   QStringList q;
   q << "get_buffer_desc" << QString::number( *personID );
   db->query( q );

   while ( db->next() )
   {
      bufferIDs << db->value( 0 ).toString();
      descriptions << db->value( 1 ).toString();
      GUIDs        << "";
   }

   lw_buffer_list->clear();

   if ( descriptions.size() == 0 )
   {
      show_no_buffers();
   }
   else
   {
      le_search->setReadOnly( false );
      search();
   }

}

// Report a database connection error
void US_BufferGuiSelect::connect_error( const QString& error )
{
   US_Notify::warning( this, tr( "Connection Problem" ), tr( "Could not connect to database \n" ) + error );
}

// Accept a selected buffer for return to the caller
void US_BufferGuiSelect::accept( void )
{
   set_temp20();
}

// Reject the selected buffer and return to caller with no change
void US_BufferGuiSelect::reject( void )
{
   set_temp20();
   emit selectionCanceled();
}

// Reset to no buffer selected
void US_BufferGuiSelect::reset()
{
   lw_buffer_comps->clear();
   lw_cosed_comps->clear();
   lw_cosed_comps->setEnabled( false );
   bn_bcomps->setText( tr( "Buffer Components" ) );
   lw_buffer_list ->setCurrentRow( -1 );
   lb_buffer_state      ->clear();
   le_density     ->setText( "" );
   le_viscosity   ->setText( "" );
   le_ph          ->setText( "" );
   le_compressib  ->setText( "" );
   pb_accept      ->setEnabled( false );
   pb_delete      ->setEnabled( false );
   pb_info        ->setEnabled( false );
   set_temp20();
}

// Modify Viscosity and Density of Buffer for Temperature
void US_BufferGuiSelect::calc_visc_dent_temp()
{
   double temp = sl_temp->value();
   lb_density->setText(tr( "Density (%1%2, g/cm<sup>3</sup>):" ).arg(temp).arg(DEGC));
   lb_viscosity->setText(tr( "Viscosity (%1%2, cP):" ).arg(temp).arg(DEGC));
   qApp->processEvents();
   if (le_density->text().isEmpty()) return;
   if (le_viscosity->text().isEmpty()) return;
   double density_tb = buffer->density;
   double viscosity_tb = buffer->viscosity;
   if (temp != 20 && !buffer->manual) {
      US_Math2::SolutionData sol;
      sol.manual = false;
      sol.viscosity = buffer->viscosity;
      sol.density = buffer->density;
      sol.vbar20 = 0.5;
      sol.vbar = 0.5;
      US_Math2::data_correction(temp, sol);
      density_tb = sol.density_tb;
      viscosity_tb = sol.viscosity_tb;
   }
   le_density->setText( QString::number( density_tb ) );
   le_viscosity->setText( QString::number( viscosity_tb ) );
   qApp->processEvents();
}

void US_BufferGuiSelect::set_temp20()
{
   sl_temp->setValue(20);
}

// New Buffer panel
US_BufferGuiNew::US_BufferGuiNew( int* invID, int* select_db_disk, US_Buffer* tmp_buffer ) :
    US_Widgets(),
    personID( invID ),
    db_or_disk( select_db_disk ),
    from_db( ( *db_or_disk ) == 1 ),
    dbg_level( US_Settings::us_debug() ),
    buffer( tmp_buffer ),
    cosed( false ),
    new_buffer_in_progress( false ),
    main( nullptr ),
    pb_accept( nullptr ),
    pb_spectrum( nullptr ),
    lb_bselect( nullptr ),
    lb_density( nullptr ),
    lb_viscos( nullptr ),
    lb_bselect_name( nullptr ),
    le_descrip( nullptr ),
    le_concen( nullptr ),
    le_cosed_name( nullptr ),
    le_density( nullptr ),
    le_viscos( nullptr ),
    le_ph( nullptr ),
    le_compress( nullptr ),
    ck_manual( nullptr ),
    pb_cosed( nullptr ),
    sl_temp( nullptr ),
    lw_allcomps( nullptr ),
    lw_bufcomps( nullptr ),
    lw_upper_cosedcomps( nullptr ),
    lw_lower_cosedcomps( nullptr )
{
   pb_cosed = us_pushbutton( tr( "Switch to cosedimenting buffer dialog" ) );

   connect( pb_cosed, &QPushButton::clicked, this, &US_BufferGuiNew::toggle_cosed_mode );
   connect( this, &US_BufferGuiNew::use_db, this, &US_BufferGuiNew::update_db_disk );

   buildLayout( false );
}

void US_BufferGuiNew::populateAllComps()
{
   if ( lw_allcomps == nullptr )
   {
      return;
   }
   QStringList keys = component_list.keys();
   std::sort( keys.begin(), keys.end() );
   lw_allcomps->clear();

   for ( int ii = 0; ii < keys.size(); ii++ )
   {
      const QString            key   = keys[ii];
      const US_BufferComponent bcomp = component_list[key];
      const QString            sitem = bcomp.name + " (" + bcomp.range + ")";
      new QListWidgetItem( sitem, lw_allcomps, key.toInt() );
   }
   new QListWidgetItem( "Water (H2O)", lw_allcomps, -1 );
   DbgLv( 1 ) << "BufN:SL: populateAllComps   lw_allcomps rebuilt";
}

void US_BufferGuiNew::buildLayout( bool cosedMode, const QString& bufferName )
{
   for ( QWidget* w : findChildren<QWidget*>() )
   {
      if ( w != pb_cosed )
      {
         w->disconnect( this );
      }
   }

   if ( main != nullptr )
   {
      clearLayout( main, pb_cosed );
      delete main;
      main = nullptr;
   }

   pb_accept           = nullptr;
   pb_spectrum         = nullptr;
   lb_bselect          = nullptr;
   lb_density          = nullptr;
   lb_viscos           = nullptr;
   lb_bselect_name     = nullptr;
   le_descrip          = nullptr;
   le_concen           = nullptr;
   le_cosed_name       = nullptr;
   le_density          = nullptr;
   le_viscos           = nullptr;
   le_ph               = nullptr;
   le_compress         = nullptr;
   ck_manual           = nullptr;
   sl_temp             = nullptr;
   lw_allcomps         = nullptr;
   lw_bufcomps         = nullptr;
   lw_upper_cosedcomps = nullptr;
   lw_lower_cosedcomps = nullptr;

   main = new QGridLayout( this );
   main->setSpacing( 2 );
   main->setContentsMargins( 2, 2, 2, 2 );

   pb_cosed->setText( cosedMode ? tr( "Switch to normal buffer dialog" ) : tr( "Switch to cosedimenting buffer dialog" ) );

   QPushButton* pb_cancel  = us_pushbutton( tr( "Cancel" ) );
   pb_accept               = us_pushbutton( tr( "Accept" ) );
   pb_spectrum             = us_pushbutton( tr( "Enter Spectrum" ) );
   QPushButton* pb_help    = us_pushbutton( tr( "Help" ) );
   QLabel*      lb_descrip = us_label( tr( "Description:" ) );
   QLabel*      bn_general = us_banner( tr( "General" ) );
   le_descrip              = us_lineedit( bufferName );
   le_descrip->setAccessibleName( tr( "Description" ) );
   lb_descrip->setBuddy( le_descrip );
   le_concen = us_lineedit( "" );
   le_concen->setAccessibleName( tr( "Component Concentration" ) );
   bn_general->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );

   if ( cosedMode )
   {
      cosed                     = true;
      QPushButton* pb_new_upper = us_pushbutton( tr( "New Component" ) );
      QPushButton* pb_new_lower = us_pushbutton( tr( "New Component" ) );
      QLabel*      bn_newbuf    = us_banner( tr( "Specify a new cosedimenting buffer" ), -1 );
      lb_bselect_name           = us_label( tr( "Please enter the name of\nthe new component:" ) );
      le_cosed_name             = us_lineedit( "" );
      le_cosed_name->setAccessibleName( tr( "Cosedimenting Component Name" ) );
      lb_bselect                   = us_label( tr( "Please enter the concentration of\nthe new component in mM:" ) );
      QLabel* bn_upper_cosed_comps = us_banner( tr( "Click on item to select, Double-click an item to remove" ), -2 );
      QLabel* bn_lower_cosed_comps = us_banner( tr( "Click on item to select, Double-click an item to remove" ), -2 );
      QLabel* bn_upper_cosed       = us_banner( tr( "Overlaying cosedimenting Components" ) );
      QLabel* bn_lower_cosed       = us_banner( tr( "Cosedimenting Components" ) );
      lw_upper_cosedcomps          = us_listwidget();
      lw_upper_cosedcomps->setAccessibleName( tr( "Upper Cosedimenting Components" ) );
      lw_lower_cosedcomps = us_listwidget();
      lw_lower_cosedcomps->setAccessibleName( tr( "Lower Cosedimenting Components" ) );

      QPalette upal = lb_bselect->palette();
      upal.setColor( QPalette::WindowText, Qt::red );
      lb_bselect->setPalette( upal );
      lb_bselect_name->setPalette( upal );

      bn_newbuf->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
      bn_lower_cosed->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
      bn_lower_cosed_comps->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
      bn_upper_cosed->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
      bn_upper_cosed_comps->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );

      pb_accept->setEnabled( false );
      lw_upper_cosedcomps->setSortingEnabled( true );
      lw_lower_cosedcomps->setSortingEnabled( true );

      int row = 0;
      main->addWidget( bn_newbuf, row++, 0, 1, 8 );
      main->addWidget( lb_descrip, row, 0, 1, 1 );
      main->addWidget( le_descrip, row++, 1, 1, 7 );
      main->addWidget( bn_general, row++, 0, 1, 8 );
      main->addWidget( pb_cancel, row, 0, 1, 2 );
      main->addWidget( pb_accept, row, 2, 1, 2 );
      main->addWidget( pb_help, row, 4, 1, 2 );
      main->addWidget( pb_spectrum, row++, 6, 1, 2 );
      main->addWidget( pb_cosed, row++, 0, 1, 4 );
      main->addWidget( lb_bselect_name, row++, 0, 2, 4 );
      main->addWidget( le_cosed_name, row++, 4, 1, 4 );
      main->addWidget( lb_bselect, row++, 0, 2, 4 );
      main->addWidget( le_concen, row++, 4, 1, 4 );
      main->addWidget( bn_upper_cosed, row++, 0, 1, 8 );
      main->addWidget( bn_upper_cosed_comps, row, 0, 1, 6 );
      main->addWidget( pb_new_upper, row++, 6, 1, 2 );
      main->addWidget( lw_upper_cosedcomps, row, 0, 3, 8 );
      row += 3;
      main->addWidget( bn_lower_cosed, row++, 0, 1, 8 );
      main->addWidget( bn_lower_cosed_comps, row, 0, 1, 6 );
      main->addWidget( pb_new_lower, row++, 6, 1, 2 );
      main->addWidget( lw_lower_cosedcomps, row, 0, 3, 8 );

      chainTabOrder( { le_descrip,
                       pb_cancel,
                       pb_accept,
                       pb_help,
                       pb_spectrum,
                       pb_cosed,
                       le_cosed_name,
                       le_concen,
                       pb_new_upper,
                       lw_upper_cosedcomps,
                       pb_new_lower,
                       lw_lower_cosedcomps } );

      connect( le_descrip, &QLineEdit::editingFinished, this, &US_BufferGuiNew::new_description );
      connect( pb_new_lower, &QAbstractButton::clicked, this, &US_BufferGuiNew::add_lower_cosed_component );
      connect( pb_new_upper, &QAbstractButton::clicked, this, &US_BufferGuiNew::add_upper_cosed_component );
      connect( lw_upper_cosedcomps, &QListWidget::itemDoubleClicked, this, &US_BufferGuiNew::remove_cosedcomp );
      connect( lw_lower_cosedcomps, &QListWidget::itemDoubleClicked, this, &US_BufferGuiNew::remove_cosedcomp );
      connect( pb_help, &QAbstractButton::clicked, this, &US_BufferGuiNew::help );
      connect( pb_cancel, &QAbstractButton::clicked, this, &US_BufferGuiNew::newCanceled );
      connect( pb_accept, &QAbstractButton::clicked, this, &US_BufferGuiNew::newAccepted );
      connect( pb_spectrum, &QAbstractButton::clicked, this, &US_BufferGuiNew::spectrum_class );
   }
   else
   {
      cosed                  = false;
      QGridLayout* lo_manual = us_checkbox( tr( "Manual unadjusted Density and Viscosity" ), ck_manual );
      QLabel*      bn_newbuf = us_banner( tr( "Specify a new buffer to add" ), -1 );
      lb_bselect             = us_label( tr( "Please enter the concentration of\n (component) in mM:" ) );
      QLabel* bn_allcomps    = us_banner( tr( "Click on item to select" ), -2 );
      QLabel* bn_bufcomps    = us_banner( tr( "Double-click an item to remove" ), -2 );
      lb_density             = us_label( tr( "Density (20" ) + DEGC + tr( ", g/cm<sup>3</sup>):" ) );
      lb_viscos              = us_label( tr( "Viscosity (20" ) + DEGC + tr( ", cP):" ) );
      QLabel* lb_ph          = us_label( tr( "pH:" ) );
      QLabel* lb_compress    = us_label( tr( "Compressibility:" ) );

      QLabel* lb_temperature = us_label( tr( "Temperature:" ) );
      lb_temperature->setAlignment( Qt::AlignLeft );
      sl_temp = new QSlider( Qt::Horizontal );
      sl_temp->setMinimum( 1 );
      sl_temp->setMaximum( 50 );
      sl_temp->setSingleStep( 1 );
      sl_temp->setValue( 20 );
      QPushButton* pb_temp20C = us_pushbutton( tr( "Reset Temperature" ) );
      QHBoxLayout* lo_temp    = new QHBoxLayout();
      lo_temp->addWidget( lb_temperature );
      lo_temp->addWidget( sl_temp );
      lo_temp->addWidget( pb_temp20C );
      QLabel* bn_buffer = us_banner( tr( "Buffer Components" ) );

      le_density = us_lineedit( "" );
      le_density->setAccessibleName( tr( "Density" ) );
      lb_density->setBuddy( le_density );
      le_viscos = us_lineedit( "" );
      le_viscos->setAccessibleName( tr( "Viscosity" ) );
      lb_viscos->setBuddy( le_viscos );
      le_ph = us_lineedit( QString::number( buffer->pH, 'f', 4 ) );
      le_ph->setAccessibleName( tr( "pH" ) );
      lb_ph->setBuddy( le_ph );
      le_compress = us_lineedit( QString::number( buffer->compressibility, 'e', 4 ) );
      le_compress->setAccessibleName( tr( "Compressibility" ) );
      lb_compress->setBuddy( le_compress );

      lw_allcomps = us_listwidget();
      lw_allcomps->setAccessibleName( tr( "Available Components" ) );
      lw_bufcomps = us_listwidget();
      lw_bufcomps->setAccessibleName( tr( "Buffer Components" ) );

      QPalette upal = lb_bselect->palette();
      upal.setColor( QPalette::WindowText, Qt::red );
      lb_bselect->setPalette( upal );

      bn_newbuf->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
      bn_allcomps->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
      bn_bufcomps->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
      bn_buffer->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );

      pb_accept->setEnabled( false );
      lw_allcomps->setSortingEnabled( true );
      lw_bufcomps->setSortingEnabled( true );

      us_setReadOnly( le_density, true );
      us_setReadOnly( le_viscos, true );
      us_setReadOnly( le_ph, false );
      us_setReadOnly( le_compress, false );

      int row = 0;
      main->addWidget( bn_newbuf, row++, 0, 1, 8 );
      main->addWidget( lb_descrip, row, 0, 1, 1 );
      main->addWidget( le_descrip, row++, 1, 1, 7 );
      main->addWidget( bn_general, row++, 0, 1, 8 );
      main->addWidget( pb_cosed, row, 0, 1, 4 );
      main->addWidget( pb_cancel, row, 4, 1, 2 );
      main->addWidget( pb_accept, row++, 6, 1, 2 );
      main->addLayout( lo_manual, row, 0, 1, 2 );
      main->addWidget( pb_spectrum, row, 4, 1, 2 );
      main->addWidget( pb_help, row++, 6, 1, 2 );
      main->addLayout( lo_temp, row++, 0, 1, 8 );
      main->addWidget( lb_density, row, 0, 1, 2 );
      main->addWidget( le_density, row, 2, 1, 2 );
      main->addWidget( lb_ph, row, 4, 1, 2 );
      main->addWidget( le_ph, row++, 6, 1, 2 );
      main->addWidget( lb_viscos, row, 0, 1, 2 );
      main->addWidget( le_viscos, row, 2, 1, 2 );
      main->addWidget( lb_compress, row, 4, 1, 2 );
      main->addWidget( le_compress, row++, 6, 1, 2 );
      main->addWidget( lb_bselect, row, 0, 1, 4 );
      main->addWidget( le_concen, row++, 4, 1, 4 );
      main->addWidget( bn_buffer, row++, 0, 1, 8 );

      if ( false && US_Settings::us_inv_level() > 1 )
      { // "create new" disabled - see issue #275
         QPushButton* pb_new_bcomp = us_pushbutton( "Create new" );
         main->addWidget( bn_allcomps, row, 0, 1, 3 );
         main->addWidget( pb_new_bcomp, row, 3, 1, 1 );
         connect( pb_new_bcomp, &QAbstractButton::clicked, this, &US_BufferGuiNew::create_new_buffer_component );
      }
      else
      {
         main->addWidget( bn_allcomps, row, 0, 1, 4 );
      }
      main->addWidget( bn_bufcomps, row++, 4, 1, 4 );
      main->addWidget( lw_allcomps, row, 0, 5, 4 );
      main->addWidget( lw_bufcomps, row, 4, 5, 4 );

      chainTabOrder( { le_descrip,
                       pb_cosed,
                       pb_cancel,
                       pb_accept,
                       ck_manual,
                       pb_spectrum,
                       pb_help,
                       sl_temp,
                       pb_temp20C,
                       le_density,
                       le_ph,
                       le_viscos,
                       le_compress,
                       le_concen,
                       lw_allcomps,
                       lw_bufcomps } );

      connect( le_descrip, &QLineEdit::editingFinished, this, &US_BufferGuiNew::new_description );
      connect( le_concen, &QLineEdit::editingFinished, this, &US_BufferGuiNew::add_component );
      connect( lw_allcomps, &QListWidget::itemSelectionChanged, this, &US_BufferGuiNew::select_bcomp );
      connect( lw_allcomps, &QListWidget::itemDoubleClicked, this, &US_BufferGuiNew::select_water );
      connect( lw_bufcomps, &QListWidget::itemDoubleClicked, this, &US_BufferGuiNew::remove_bcomp );
      connect( le_density, &QLineEdit::editingFinished, this, &US_BufferGuiNew::density );
      connect( le_viscos, &QLineEdit::editingFinished, this, &US_BufferGuiNew::viscosity );
      connect( le_ph, &QLineEdit::editingFinished, this, &US_BufferGuiNew::ph );
      connect( le_compress, &QLineEdit::editingFinished, this, &US_BufferGuiNew::compressibility );
      connect( ck_manual, &QAbstractButton::toggled, this, &US_BufferGuiNew::manual_flag );
      connect( pb_spectrum, &QAbstractButton::clicked, this, &US_BufferGuiNew::spectrum_class );
      connect( pb_help, &QAbstractButton::clicked, this, &US_BufferGuiNew::help );
      connect( pb_cancel, &QAbstractButton::clicked, this, &US_BufferGuiNew::newCanceled );
      connect( pb_accept, &QAbstractButton::clicked, this, &US_BufferGuiNew::newAccepted );
      connect( sl_temp, &QAbstractSlider::valueChanged, this, &US_BufferGuiNew::calc_visc_dent_temp );
      connect( pb_temp20C, &QAbstractButton::clicked, this, &US_BufferGuiNew::set_temp20 );

      populateAllComps();
   }
}

void US_BufferGuiNew::toggle_cosed_mode()
{
   const bool target_cosed = !cosed;
   DbgLv( 1 ) << "called toggle_cosed_mode" << target_cosed;

   const bool has_components = !buffer->component.isEmpty() || !buffer->cosed_component.isEmpty() ||
                               ( lw_bufcomps != nullptr && lw_bufcomps->count() > 0 ) ||
                               ( lw_upper_cosedcomps != nullptr && lw_upper_cosedcomps->count() > 0 ) ||
                               ( lw_lower_cosedcomps != nullptr && lw_lower_cosedcomps->count() > 0 );
   if ( has_components )
   {
      const QMessageBox::StandardButton answer =
         QMessageBox::question( this,
                                tr( "Switch Buffer Dialog Mode?" ),
                                tr( "Switching to the %1 clears all entered components. Do you want to continue?" )
                                   .arg( target_cosed ? tr( "cosedimenting buffer dialog" ) : tr( "normal buffer dialog" ) ),
                                QMessageBox::Yes | QMessageBox::No,
                                QMessageBox::No );
      if ( answer != QMessageBox::Yes )
      {
         return;
      }
   }

   const QString buffer_name = le_descrip != nullptr ? le_descrip->text() : QString();
   buffer->description       = buffer_name;
   buffer->component.clear();
   buffer->componentIDs.clear();
   buffer->concentration.clear();
   buffer->cosed_component.clear();
   buffer->cosed_componentIDs.clear();
   last_base_conc.clear();
   buffer->manual = false;
   if ( lw_bufcomps != nullptr )
   {
      lw_bufcomps->clear();
   }
   if ( lw_upper_cosedcomps != nullptr )
   {
      lw_upper_cosedcomps->clear();
   }
   if ( lw_lower_cosedcomps != nullptr )
   {
      lw_lower_cosedcomps->clear();
   }
   if ( target_cosed )
   {
      buffer->compressibility = 0.0;
   }
   buildLayout( target_cosed, buffer_name );
}

// Slot when the DB-local state is changed from US_BufferGuiSetting
void US_BufferGuiNew::update_db_disk ( bool state )
{
   component_list.clear();
   new_buffer_in_progress = false;
   from_db                = state;
   last_base_conc.clear();
}

void US_BufferGuiNew::setNewBufferInProgress( bool inProgress )
{
   new_buffer_in_progress = inProgress;
   if ( !inProgress )
   {
      last_base_conc.clear();
   }
}

// Slot for change to New panel
void US_BufferGuiNew::init_buffer( void )
{
   if ( component_list.isEmpty() )
   {
      if ( from_db )
      {
         QApplication::setOverrideCursor( QCursor( Qt::WaitCursor ) );
         auto    db = US_DBProvider::open();
         QString error;
         bool    read = false;
         // A refused login leaves the connection open, so check the login itself.
         if ( db->lastErrno() != US_DB2::OK )
         {
            error = db->lastError();
         }
         else
         {
            read = US_BufferComponent::getAllFromDB( *db, component_list, &error );
         }
         QApplication::restoreOverrideCursor();
         if ( !read )
         {
            // The list stays empty, so the next visit to this panel reads it again
            component_list.clear();
            US_Notify::warning( this,
                                tr( "Buffer Components Not Loaded" ),
                                tr( "The buffer components could not be read from the database, so only water "
                                    "is listed:\n%1" )
                                   .arg( error ) );
         }
      }
      else
      {
         // Read all buffer components from the
         //  $ULTRASCAN3/etc/bufferComponents xml file:
         US_BufferComponent::getAllFromHD( component_list );
      }

      DbgLv( 1 ) << "BufN:SL: init_buffer  comps" << component_list.size();
      populateAllComps();
   }

   if ( new_buffer_in_progress )
   {
      return;
   }

   new_buffer_in_progress = true;
   pendingGUID.clear();
   last_base_conc.clear();

   // Coming (back) into New panel, all should be cleared
   if ( lw_bufcomps != nullptr )
   {
      lw_bufcomps->clear();
   }
   if ( lw_upper_cosedcomps != nullptr )
   {
      lw_upper_cosedcomps->clear();
   }
   if ( lw_lower_cosedcomps != nullptr )
   {
      lw_lower_cosedcomps->clear();
   }
   if ( le_cosed_name != nullptr )
   {
      le_cosed_name->setText( "" );
   }
   le_descrip->setText( "" );
   le_concen->setText( "" );
   if ( ck_manual != nullptr )
   {
      const QSignalBlocker blocker( ck_manual );
      ck_manual->setChecked( false );
   }
   if ( le_density != nullptr )
   {
      us_setReadOnly( le_density, true );
      le_density->setText( "" );
   }
   if ( le_viscos != nullptr )
   {
      us_setReadOnly( le_viscos, true );
      le_viscos->setText( "" );
   }

   buffer->person                  = "";
   buffer->bufferID                = "";
   buffer->GUID                    = "";
   buffer->description             = "";
   buffer->pH                      = WATER_PH;
   buffer->compressibility         = 0.0;
   buffer->density                 = DENS_20W;
   buffer->viscosity               = VISC_20W;
   buffer->manual                  = false;
   buffer->replace_spectrum        = false;
   buffer->new_or_changed_spectrum = false;
   buffer->component.clear();
   buffer->componentIDs.clear();
   buffer->concentration.clear();
   buffer->cosed_component.clear();
   buffer->cosed_componentIDs.clear();
   buffer->extinction.clear();
   buffer->refraction.clear();
   buffer->fluorescence.clear();

   if ( le_ph != nullptr )
   {
      le_ph->setText( QString::number( buffer->pH, 'f', 4 ) );
   }
   if ( le_compress != nullptr )
   {
      le_compress->setText( QString::number( buffer->compressibility, 'e', 4 ) );
   }
   pb_accept->setEnabled( false );
   pb_spectrum->setEnabled( false );
   if ( sl_temp != nullptr )
   {
      const QSignalBlocker blocker( sl_temp );
      sl_temp->setValue( 20 );
      if ( lb_density != nullptr )
      {
         lb_density->setText( tr( "Density (20" ) + DEGC + tr( ", g/cm<sup>3</sup>):" ) );
      }
      if ( lb_viscos != nullptr )
      {
         lb_viscos->setText( tr( "Viscosity (20" ) + DEGC + tr( ", cP):" ) );
      }
   }
}

bool US_BufferGuiNew::can_accept()
{
   if ( cosed )
   {
      return !le_descrip->text().isEmpty() && ( ( lw_upper_cosedcomps != nullptr && lw_upper_cosedcomps->count() > 0 ) ||
                                                ( lw_lower_cosedcomps != nullptr && lw_lower_cosedcomps->count() > 0 ) );
   }
   return !le_descrip->text().isEmpty() && le_density != nullptr && !le_density->text().isEmpty() && le_viscos != nullptr &&
          !le_viscos->text().isEmpty();
}

// Slot to capture new buffer description
void US_BufferGuiNew::new_description()
{
DbgLv(1) << "BufN:SL: new_description()";
   buffer->description = le_descrip->text();
DbgLv(1) << "BufN:SL: new_desc:" << buffer->description;

bool can_accept = this->can_accept();
pb_accept->setEnabled( can_accept );
pb_spectrum->setEnabled( can_accept );
}

// Slot to select water as buffer
void US_BufferGuiNew::select_water( QListWidgetItem* item )
{
   if ( item == nullptr || item->type() > 0 )
   {
      return;
   }
   if (lw_bufcomps->count() > 0) {
      US_Notify::warning(
         this, tr( "Warning!" ), tr( "Please remove all the selected buffer components before choosing [ Water (H2O) ]!" ) );
      return;
   }
   new QListWidgetItem(item->text(), lw_bufcomps, -1);
   le_density->setText(QString::number(DENS_20W));
   le_viscos->setText(QString::number(VISC_20W));
   buffer->component.clear();
   buffer->componentIDs.clear();
   buffer->concentration.clear();
   buffer->cosed_component.clear();
   buffer->cosed_componentIDs.clear();
   last_base_conc.clear();
   if ( lw_upper_cosedcomps != nullptr )
   {
      lw_upper_cosedcomps->clear();
   }
   if ( lw_lower_cosedcomps != nullptr )
   {
      lw_lower_cosedcomps->clear();
   }
   buffer->density = DENS_20W;
   buffer->viscosity = VISC_20W;
   buffer->manual = ck_manual->isChecked();
   bool can_accept = !le_descrip->text().isEmpty();
   pb_accept->setEnabled( can_accept );
   pb_spectrum->setEnabled( can_accept );
   calc_visc_dent_temp();
}

// Slot for entry of concentration to complete add-component
void US_BufferGuiNew::add_component()
{
DbgLv(1) << "BufN:SL: add_component()";
   if ( lw_bufcomps->count() > 0 && lw_bufcomps->item(0)->type() < 0){
      US_Notify::warning( this, tr( "Warning!" ), tr( "Please remove the water component before choosing any other components!" ) );
      return;
   }
   bool   ok     = false;
   double concen = le_concen->text().toDouble( &ok );

   le_concen->setText( "" );

   if ( !ok || !std::isfinite( concen ) || concen == 0.0 )
   {
      return;
   }

   // Get selected component
   QListWidgetItem* item    = lw_allcomps->currentItem();
   if ( item == nullptr || item->type() < 0 )
   {
      return;
   }
   QString compID  = QString::number( item->type() );
   US_BufferComponent bcomp = component_list[ compID ];
DbgLv(1) << "BufN:SL: adco:" << item->text();

   // Verify that concentration is within a valid range
   QString prange = QString( bcomp.range ).section( " ", 0, 0 );
   QString runit  = QString( bcomp.range ).section( " ", 1, 1 ).simplified();
   double rlow    = prange.section( "-", 0, 0 ).toDouble();
   double rhigh   = prange.section( "-", 1, 1 ).toDouble();

   if ( bcomp.unit != runit )
   { // Change limits to component (not range) units
      if ( runit == "M" )
      { // Range in M, Concentration in mM; so multiple by 1000
         rlow          *= 1000.0;
         rhigh         *= 1000.0;
      }
DbgLv(1) << "BufN:SL: adco:  runit" << runit << "cunit" << bcomp.unit
 << "rlow rhigh" << rlow << rhigh;
   }

   if ( concen < rlow  ||  concen > rhigh )
   {
      US_Notify::critical( this,
                           tr( "Concentration Out of Range" ),
                           tr( "Entered concentration %1 out of component range:\n"
                               "  %2 - %3 " )
                                 .arg( concen )
                                 .arg( rlow )
                                 .arg( rhigh ) +
                              bcomp.unit );
      return;
   }

   // Check if ingredient already exists
   bool notfound = true;
   for ( int ii = 0; ii < buffer->component.size(); ii++ )
   {
      if ( bcomp.name == buffer->component[ ii ].name )
      {  // Already a component: just change concentration
         buffer->concentration[ ii ] = concen;
         QString entext  = bcomp.name + "  ("
                           + QString::number( concen )
                           + " " + bcomp.unit + ")";
         for (int jj = 0; jj < lw_bufcomps->count(); jj++) {
            if ( compID.toInt() == lw_bufcomps->item(jj)->type() ){
               lw_bufcomps->item( jj )->setText( entext );
               break;
            }
         }
         notfound = false;
         break;;
      }
   }

   if (notfound)
   {
DbgLv(1) << "BufN:SL: adco:  cname" << bcomp.name << "crange" << bcomp.range
 << "cunit" << bcomp.unit;
   QString entext  = bcomp.name + "  ("
                     + QString::number( concen )
                     + " " + bcomp.unit + ")";
   new QListWidgetItem( entext, lw_bufcomps, lw_allcomps->currentItem()->type() );

   buffer->concentration << concen;
   buffer->component     << bcomp;
   buffer->componentIDs  << compID;
DbgLv(1) << "BufN:SL: adco:   concen" << concen << "newitem" << entext;
   }

   recalc_density();
   recalc_viscosity();

   bool can_accept = this->can_accept();
   pb_accept->setEnabled( can_accept );
   pb_spectrum->setEnabled( can_accept );
   calc_visc_dent_temp();
}

void US_BufferGuiNew::add_upper_cosed_component()
{
   add_cosed_component( true );
}

void US_BufferGuiNew::add_lower_cosed_component()
{
   add_cosed_component( false );
}

// Slot for entry of concentration to complete add-component
void US_BufferGuiNew::add_cosed_component( bool overlaying )
{
   DbgLv( 1 ) << "BufN:SL: add_cosed_component()";
   if ( le_concen == nullptr || le_cosed_name == nullptr || le_concen->text().isEmpty() || le_cosed_name->text().isEmpty() )
   {
      DbgLv( 2 ) << "BufN:SL: add_cosed_component() not filled";
      return;
   }
   bool          ok         = false;
   const double  concen     = le_concen->text().toDouble( &ok ) / 1000.0;
   const QString cosed_name = le_cosed_name->text().trimmed();
   DbgLv( 1 ) << "BufN:SL: addcosedcomp" << cosed_name << concen << overlaying;
   le_concen->setText( "" );

   if ( !ok || !std::isfinite( concen ) || concen <= 0.0 || cosed_name.isEmpty() )
   {
      return;
   }
   QListWidget* listwidget = overlaying ? lw_upper_cosedcomps : lw_lower_cosedcomps;
   if ( listwidget == nullptr )
   {
      return;
   }

   // Give cosed_comp a temporary ID, get max component ID and then add one
   int  idCosedComponent = 0;
   bool exists_already   = false;
   for ( US_CosedComponent& cc : buffer->cosed_component )
   {
      idCosedComponent = qMax( idCosedComponent, cc.id );
      if ( cc.name == cosed_name && cc.overlaying == overlaying )
      {
         exists_already   = true;
         idCosedComponent = cc.id;
         cc.conc          = concen;
         break;
      }
   }

   const QString entext = cosed_name + " (" + QString::number( concen * 1000.0, 'f', 3 ) + " mM)";
   if ( exists_already )
   {
      for ( int ii = 0; ii < listwidget->count(); ii++ )
      {
         QListWidgetItem* listwidgetitem = listwidget->item( ii );
         if ( listwidgetitem->data( Qt::UserRole ).toString() == cosed_name )
         {
            listwidgetitem->setText( entext );
            break;
         }
      }
      return;
   }
   idCosedComponent++;

   US_CosedComponent bcomp;
   bcomp.name        = cosed_name;
   bcomp.id          = idCosedComponent;
   bcomp.componentID = QString::number( idCosedComponent );
   bcomp.conc        = concen;
   bcomp.overlaying  = overlaying;

   DbgLv( 1 ) << "BufN:SL: adcosedco:" << bcomp.name << bcomp.componentID << QString::number( bcomp.conc, 'f', 5 );
   QListWidgetItem* newItem = new QListWidgetItem( entext, listwidget );
   newItem->setData( Qt::UserRole, cosed_name );

   buffer->cosed_component << bcomp;
   buffer->cosed_componentIDs << bcomp.componentID;
   DbgLv( 1 ) << "BufN:SL: adco:   concen" << concen << "newitem" << entext;

   const bool can_accept = this->can_accept();
   pb_accept->setEnabled( can_accept );
   pb_spectrum->setEnabled( can_accept );
}


void US_BufferGuiNew::create_new_buffer_component() {
   DbgLv(1) << "BufN:New BComp";
   // check if connected to database
   if (!from_db) { // if not, exceed
      US_Notify::critical(
         this, tr( "No database connection" ), tr( "Without a database you cannot create new buffer components." ) );
      return;
   }
   // check user level against database
   auto db = US_DBProvider::open();

   if ( db->lastErrno() != IUS_DB2::OK )
   {
      US_Notify::information( this, tr( "Error" ), tr( "Error making the DB connection.\n" ) );
      return;
   }

   // The signed-in person, asked on the connection the save uses. The selected
   // investigator (personID) has no say in what is permitted.
   const US_AuthenticationResult actor = US_Session::instance().resolveActor( *db );
   if ( !actor.isAuthenticated() )
   {
      US_Notify::warning( this,
                          tr( "User Level Unknown" ),
                          tr( "Your user level could not be read from the database, so new buffer "
                              "components cannot be created:\n%1" )
                             .arg( actor.message() ) );
      return;
   }

   if ( !US_Session::instance().authorization()->permits( actor, US_Permission::CreateBufferComponent ) )
   {
      US_Notify::critical( this,
                           tr( "Insufficient permissions" ),
                           tr( "You have not enough permissions on the currently selected database to create "
                               "new buffer components.\nYou need to be an admin or superuser." ) );
      return;
   }
   // permissions sufficient
   // create empty buffer component
   US_BufferComponent bc;
   US_BufferComponentRequerster bcomp_dialog( &bc, component_list );
   bcomp_dialog.exec();
   qApp->processEvents();
   // Cancel clears the name; save only an accepted component.
   if ( bc.name.isEmpty() )
   {
      return;
   }
   if ( bc.saveToDB( db.get() ) < 0 )
   {
      US_Notify::warning(
         this,
         tr( "Buffer Component Not Saved" ),
         tr( "The buffer component \"%1\" could not be saved to the database:\n%2" ).arg( bc.name, db->lastError() ) );
      return;
   }

   // Reload the component list and the $ULTRASCAN3/etc/bufferComponents.xml file; keep both
   // as they are when the list cannot be read back.
   QMap<QString, US_BufferComponent> reloaded;
   QString                           error;
   if ( !US_BufferComponent::getAllFromDB( *db, reloaded, &error ) )
   {
      US_Notify::warning( this,
                          tr( "Buffer Components Not Reloaded" ),
                          tr( "The buffer component \"%1\" was saved, but the component list could not be "
                              "read back from the database:\n%2" )
                             .arg( bc.name, error ) );
      return;
   }
   component_list = reloaded;
   US_BufferComponent::putAllToHD( component_list );
   populateAllComps();
}

// Slot for select of buffer component
void US_BufferGuiNew::select_bcomp( )
{
   QListWidgetItem* item    = lw_allcomps->currentItem();
   if ( item == nullptr )
   {
      return;
   }
   if ( item->type() < 0 ) {
      lb_bselect->setText( tr( "Water ( H2O )\n double-click to select" ) );
      le_concen->setDisabled(true);
      return;
   }
   le_concen->setEnabled(true);
   QString compID  = QString::number( item->type() );
   US_BufferComponent bcomp   = component_list[compID];
   DbgLv( 1 ) << "BufN:SL: select_bcomp()" << item->text();
   QString bctext  = item->text();
DbgLv(1) << "BufN:SL:  selb:  cname" << bcomp.name << "crange" << bcomp.range
 << "cunit" << bcomp.unit;
   QString lbtext  = tr( "Please enter the concentration of\n " )
                     + bcomp.name + tr( " in " ) + bcomp.unit + ":";
   lb_bselect->setText( lbtext );
}

// Slot for double-click of buffer component to remove
void US_BufferGuiNew::remove_bcomp( QListWidgetItem* item )
{
DbgLv(1) << "BufN:SL: remove_bcomp()" << item->text();
  
   QMessageBox mBox;
   mBox.setText(tr("Are you sure you want to delete the buffer component you double-clicked?"));
   QPushButton *yesButton = mBox.addButton(tr("Yes"), QMessageBox::AcceptRole);
   QPushButton *cancelButton = mBox.addButton(tr("Cancel"), QMessageBox::RejectRole);
   
   mBox.exec();
   if (mBox.clickedButton() == cancelButton)
     {
      return;
     }
   if (mBox.clickedButton() == yesButton)
     {
       if (item->type() < 0) {
          le_density->clear();
          le_viscos->clear();
          delete lw_bufcomps->currentItem();
          return;
       }
       // Get selected component
       QListWidgetItem* item    = lw_bufcomps->currentItem();
       QString item_name = item->text().split("(")[0].trimmed();

       qDebug() << "Selected item name: " << item_name; 
       qDebug() << "Old buffer components: ";
       for ( int ii = 0; ii < buffer->component.size(); ii++ )
	 {
	   qDebug() << "NAME: " << buffer->component[ ii ].name << ", concentration:" << buffer->concentration[ ii ] << ", compID: " << buffer->componentIDs[ ii ];
	 } 
       
       int index = 0;
       for ( int ii = 0; ii < buffer->component.size(); ++ii )
	 {
	   if ( item_name == buffer->component[ ii ].name )
	     {
	       index = ii;
	       qDebug() << "TO DELETE::: NAME: " << buffer->component[ ii ].name << ", concentration:" << buffer->concentration[ ii ] << ", compID: " << buffer->componentIDs[ ii ];
	       buffer->component.removeAt( ii );
	       buffer->concentration.removeAt( ii );
	       buffer->componentIDs.removeAt( ii );
	       
	       delete lw_bufcomps->currentItem();
	       break;
	     }
	 }
       qDebug() << "index: " << index << ", buf_size: " << buffer->component.size();


       qDebug() << "Updated buffer components: ";
       for ( int ii = 0; ii < buffer->component.size(); ii++ )
	 {
	   qDebug() << "NAME: " << buffer->component[ ii ].name << ", concentration:" << buffer->concentration[ ii ] << ", compID: " << buffer->componentIDs[ ii ];
	 }

       recalc_density();
       recalc_viscosity();

       bool can_accept = this->can_accept();
       pb_accept->setEnabled( can_accept );
       pb_spectrum->setEnabled( can_accept );
     }
   calc_visc_dent_temp();
}

// Slot for double-click of cosed component to remove
void US_BufferGuiNew::remove_cosedcomp( QListWidgetItem* item )
{
   if ( item == nullptr )
   {
      return;
   }
   DbgLv( 1 ) << "BufN:SL: remove_cosedcomp()" << item->text();

   QMessageBox mBox;
   mBox.setText( tr( "Are you sure you want to delete the cosedimenting component you double-clicked?" ) );
   QPushButton* yesButton    = mBox.addButton( tr( "Yes" ), QMessageBox::AcceptRole );
   QPushButton* cancelButton = mBox.addButton( tr( "Cancel" ), QMessageBox::RejectRole );

   mBox.exec();
   if ( mBox.clickedButton() == cancelButton )
   {
      return;
   }
   if ( mBox.clickedButton() == yesButton )
   {
      QString item_name = item->data( Qt::UserRole ).toString();
      if ( item_name.isEmpty() )
      {
         item_name = item->text().section( '(', 0, 0 ).trimmed();
      }

      // The same name can be in both lists: remove the one of this list
      const bool item_overlaying = ( item->listWidget() == lw_upper_cosedcomps );
      for ( int ii = 0; ii < buffer->cosed_component.size(); ++ii )
      {
         const US_CosedComponent& cc = buffer->cosed_component[ii];
         if ( item_name == cc.name && cc.overlaying == item_overlaying )
         {
            buffer->cosed_component.removeAt( ii );
            if ( ii < buffer->cosed_componentIDs.size() )
            {
               buffer->cosed_componentIDs.removeAt( ii );
            }
            delete item;
            break;
         }
      }

      const bool can_accept = this->can_accept();
      pb_accept->setEnabled( can_accept );
      pb_spectrum->setEnabled( can_accept );
   }
}

// Slot to recalculate density based on new component
void US_BufferGuiNew::recalc_density( void )
{
   if ( cosed || le_density == nullptr )
   {
      return;
   }
   int bcsize        = buffer->component.size();
   if ( bcsize < 1 )
     {
       le_density->setText( "" );
       return;
     }
   buffer->density   = DENS_20W;
DbgLv(1) << "BufN:SL: recalc_density()" << buffer->component[bcsize-1].name;

   // Iterate over all components in this buffer
   for ( int ii = 0; ii < bcsize; ii++ )
   {
      US_BufferComponent* bc = &buffer->component[ ii ];

      double c1 = buffer->concentration[ ii ];
      c1        = ( bc->unit == "mM" ) ? ( c1 / 1000.0 ) : c1;
      double c2 = c1 * c1;      // c1^2
      double c3 = c2 * c1;      // c1^3
      double c4 = c3 * c1;      // c1^4

      if ( c1 > 0.0 )
      {
         buffer->density += ( bc->dens_coeff[ 0 ]
                            + bc->dens_coeff[ 1 ] * 1.0e-3 * sqrt( c1 )
                            + bc->dens_coeff[ 2 ] * 1.0e-2 * c1
                            + bc->dens_coeff[ 3 ] * 1.0e-3 * c2
                            + bc->dens_coeff[ 4 ] * 1.0e-4 * c3
                            + bc->dens_coeff[ 5 ] * 1.0e-6 * c4 
                            - DENS_20W );
      }
   }

   le_density->setText( QString::number( buffer->density ) );
}

// Slot to recalculate viscosity based on new component
void US_BufferGuiNew::recalc_viscosity( void )
{
   if ( cosed || le_viscos == nullptr )
   {
      return;
   }
   int bcsize        = buffer->component.size();
   if ( bcsize < 1 )
     {
       le_viscos->setText( "" );
       return;
     }
   
   buffer->viscosity = VISC_20W;
DbgLv(1) << "BufN:SL: recalc_viscosity()" << buffer->component[bcsize-1].name;

   // Iterate over all components in this buffer
   for ( int ii = 0; ii < bcsize; ii++ )
   {
      US_BufferComponent* bc = &buffer->component[ ii ];

      double c1 = buffer->concentration[ ii ];
      c1        = ( bc->unit == "mM" ) ? ( c1 / 1000.0 ) : c1;
      double c2 = c1 * c1;      // c1^2
      double c3 = c2 * c1;      // c1^3

      if ( c1 > 0.0 )
      {
         buffer->viscosity += ( bc->visc_coeff[ 0 ]
                              + bc->visc_coeff[ 1 ] * 1.0e-3 * sqrt( c1 )
                              + bc->visc_coeff[ 2 ] * 1.0e-2 * c1
                              + bc->visc_coeff[ 3 ] * 1.0e-3 * c2
                              + bc->visc_coeff[ 4 ] * 1.0e-4 * c3
                              - 1.0 ) * VISC_20W ;
      }
   }

   le_viscos->setText( QString::number( buffer->viscosity ) );
}

// Modify Viscosity and Density of Buffer for Temperature
void US_BufferGuiNew::calc_visc_dent_temp()
{
   if ( cosed || sl_temp == nullptr || lb_density == nullptr || lb_viscos == nullptr || le_density == nullptr ||
        le_viscos == nullptr || ck_manual == nullptr )
   {
      return;
   }
   double temp = sl_temp->value();
   lb_density->setText(tr( "Density (%1%2, g/cm<sup>3</sup>):" ).arg(temp).arg(DEGC));
   lb_viscos->setText(tr( "Viscosity (%1%2, cP):" ).arg(temp).arg(DEGC));
   qApp->processEvents();
   if (le_density->text().isEmpty()) return;
   if (le_viscos->text().isEmpty()) return;
   if (ck_manual->isChecked()) return;
   double density_tb, viscosity_tb;
   if (temp == 20) {
      density_tb = buffer->density;
      viscosity_tb = buffer->viscosity;
   } else {
      US_Math2::SolutionData sol;
      sol.manual = false;
      sol.viscosity = buffer->viscosity;
      sol.density = buffer->density;
      sol.vbar20 = 0.5;
      sol.vbar = 0.5;
      US_Math2::data_correction(temp, sol);
      density_tb = sol.density_tb;
      viscosity_tb = sol.viscosity_tb;
   }
   le_density->setText( QString::number( density_tb ) );
   le_viscos->setText( QString::number( viscosity_tb ) );
   qApp->processEvents();
}

void US_BufferGuiNew::set_temp20()
{
   sl_temp->setValue(20);
}

// Slot for manually changed density
void US_BufferGuiNew::density( void )
{
   buffer->density    = le_density->text().toDouble();
DbgLv(1) << "BufN:SL: density()" << buffer->density;

bool can_accept = this->can_accept();
pb_accept->setEnabled( can_accept );
pb_spectrum->setEnabled( can_accept );
}

// Slot for manually changed pH
void US_BufferGuiNew::ph( void )
{
   buffer->pH         = le_ph->text().toDouble();
DbgLv(1) << "BufN:SL: ph()" << buffer->pH;
}

// Slot for manually changed compressibility
void US_BufferGuiNew::compressibility( void )
{
   buffer->compressibility = le_compress->text().toDouble();
DbgLv(1) << "BufN:SL: compressibility()" << buffer->compressibility;
}

// Slot for manually changed viscosity
void US_BufferGuiNew::viscosity( void )
{
   buffer->viscosity  = le_viscos->text().toDouble();
DbgLv(1) << "BufN:SL: viscosity()" << buffer->viscosity;

bool can_accept = this->can_accept();
pb_accept->setEnabled( can_accept );
pb_spectrum->setEnabled( can_accept );
}

// Slot for manually changed density
void US_BufferGuiNew::manual_flag( bool is_on )
{
DbgLv(1) << "BufN:SL: manual_flag()" << is_on;
   if (is_on) {
      if (lw_bufcomps->count() > 0) {
            int qs = QMessageBox::question(this, "Warning!", "If you continue with YES, all selected buffer "
                                                 "components will be discarded");
         if (qs == QMessageBox::Yes) {
               buffer->component.clear();
               buffer->componentIDs.clear();
               buffer->concentration.clear();
               lw_bufcomps->clear();
               le_concen->clear();
         } else {
            return;
         }
      }
   } else {
      recalc_density();
      recalc_viscosity();
   }
   us_setReadOnly( le_density, ! is_on );
   us_setReadOnly( le_viscos,  ! is_on );
   buffer->manual     = is_on;
}

// Display a spectrum dialog for list/manage
void US_BufferGuiNew::spectrum_class( void )
{
  US_NewSpectrum *w = new US_NewSpectrum("BUFFER", le_descrip->text(), "", buffer);
 
  w->setParent(this, Qt::Window);
  w->setWindowModality(Qt::WindowModal);
  w->setAttribute(Qt::WA_DeleteOnClose);
  w->show(); 
}


// Slot to cancel edited buffer
void US_BufferGuiNew::newCanceled()
{
   DbgLv( 1 ) << "BufN:SL: newCanceled()";
   new_buffer_in_progress = false;
   pendingGUID.clear();
   last_base_conc.clear();
   buffer->person       = "";
   buffer->bufferID     = "-1";
   buffer->GUID         = "";
   buffer->description  = "";
   buffer->component    .clear();
   buffer->componentIDs .clear();
   buffer->concentration.clear();
   buffer->cosed_component.clear();
   buffer->cosed_componentIDs.clear();
   if ( lw_bufcomps != nullptr )
   {
      lw_bufcomps->clear();
   }
   if ( lw_upper_cosedcomps != nullptr )
   {
      lw_upper_cosedcomps->clear();
   }
   if ( lw_lower_cosedcomps != nullptr )
   {
      lw_lower_cosedcomps->clear();
   }
   if ( le_cosed_name != nullptr )
   {
      le_cosed_name->clear();
   }
   le_descrip->clear();
   le_concen->clear();
   recalc_density();
   recalc_viscosity();

   emit newBufCanceled();
}

// Write finalized cosedimenting coefficients back into the buffer's component list
void US_BufferGuiNew::finalize_cosed_components( QList<US_CosedComponent>&               comps,
                                                 const QMap<QString, US_CosedComponent>& upper_cosed,
                                                 const QMap<QString, US_CosedComponent>& lower_cosed,
                                                 const QMap<QString, US_CosedComponent>& base,
                                                 double                                  base_dens,
                                                 double                                  base_visc )
{
   for ( US_CosedComponent& cc : comps )
   {
      cc.GUID          = US_Util::new_guid();
      cc.dens_coeff[0] = base_dens;
      cc.visc_coeff[0] = base_visc;

      // The entered values: an upper excess also applies to the lower entry of
      //  the same name; base components are never taken from the lower part
      const bool is_upper = upper_cosed.contains( cc.name );
      const bool is_lower = !is_upper && lower_cosed.contains( cc.name ) && !base.contains( cc.name );

      if ( is_upper || is_lower )
      {
         const US_CosedComponent entered = is_upper ? upper_cosed.value( cc.name ) : lower_cosed.value( cc.name );
         cc.s_coeff                      = entered.s_coeff;
         cc.d_coeff                      = entered.d_coeff;
         cc.vbar                         = entered.vbar;
         for ( int ii = 1; ii < 6; ii++ )
         {
            cc.dens_coeff[ii] = entered.dens_coeff[ii];
            cc.visc_coeff[ii] = entered.visc_coeff[ii];
         }
      }
      else
      {
         // Part of the base buffer, or vanished from both parts: keep the
         //  component for later edits, with default values
         cc.s_coeff = 0.0;
         cc.d_coeff = 0.0;
         cc.vbar    = 0.0;
         for ( int ii = 1; ii < 6; ii++ )
         {
            cc.dens_coeff[ii] = 0.0;
            cc.visc_coeff[ii] = 0.0;
         }
      }
   }
}

// Slot to accept edited buffer
void US_BufferGuiNew::newAccepted()
{
   DbgLv( 1 ) << "BufN:SL: newAccepted()";
   if ( cosed )
   {
      // Process the raw input cosed components
      QMap<QString, US_CosedComponent> upper_cosed;
      QMap<QString, US_CosedComponent> lower_cosed;
      QMap<QString, US_CosedComponent> equal_cosed;
      QString                          split_error;
      if ( !US_Buffer::split_cosed_layers( buffer->cosed_component, upper_cosed, lower_cosed, equal_cosed, &split_error ) )
      {
         US_Notify::critical( this, tr( "Invalid Cosedimenting Components" ), split_error );
         return;
      }

      const auto buildExcessBuffer = [&]( const QString& excludeName )
      {
         QList<US_CosedComponent> excess_buffer;
         for ( const US_CosedComponent& excess_comp : std::as_const( buffer->cosed_component ) )
         {
            // Append all cosed comps which are not overlaying and not the component itself
            if ( excludeName != excess_comp.name && !excess_comp.overlaying )
            {
               excess_buffer << excess_comp;
            }
         }
         return excess_buffer;
      };

      QMap<QString, US_CosedComponent> base;
      if ( lower_cosed.size() + equal_cosed.size() > 1 && !lower_cosed.isEmpty() )
      {
         for ( const QString& key : lower_cosed.keys() )
         {
            US_CosedComponent        cosed_comp    = lower_cosed.value( key );
            QList<US_CosedComponent> excess_buffer = buildExcessBuffer( cosed_comp.name );
            DbgLv( 1 ) << "Pre request cosed component properties: s " << QString::number( cosed_comp.s_coeff, 'f', 5 )
                       << ", D: " << QString::number( cosed_comp.d_coeff, 'f', 5 );
            US_LowerCosedComponentRequester coseddiag( excess_buffer, &cosed_comp );
            if ( coseddiag.exec() != QDialog::Accepted )
            {
               return;
            }
            lower_cosed[key] = cosed_comp;
            DbgLv( 1 ) << "Set cosed component properties: s " << QString::number( cosed_comp.s_coeff, 'f', 5 )
                       << ", D: " << QString::number( cosed_comp.d_coeff, 'f', 5 );
         }
      }
      else if ( !lower_cosed.isEmpty() && lower_cosed.first().concentration_offset == 0.0 )
      {
         US_CosedComponent cosed_comp = lower_cosed.last();
         cosed_comp.s_coeff           = 0.0;
         cosed_comp.d_coeff           = 0.0;
         base[cosed_comp.name]        = cosed_comp;
      }

      // Determine the base of the buffer: lower-only components which neither
      //  diffuse nor sediment, and those at equal concentration in both parts
      for ( const US_CosedComponent& cosed_comp : std::as_const( lower_cosed ) )
      {
         if ( cosed_comp.concentration_offset == 0.0 && cosed_comp.s_coeff == 0.0 && cosed_comp.d_coeff == 0.0 )
         {
            base[cosed_comp.name] = cosed_comp;
         }
      }
      for ( US_CosedComponent cosed_comp : std::as_const( equal_cosed ) )
      {
         cosed_comp.s_coeff = 0.0;
         cosed_comp.d_coeff = 0.0;
         cosed_comp.vbar    = 0.0;
         for ( int ii = 1; ii < 6; ++ii )
         {
            cosed_comp.dens_coeff[ii] = 0.0;
            cosed_comp.visc_coeff[ii] = 0.0;
         }
         base[cosed_comp.name] = cosed_comp;
      }
      if ( base.isEmpty() )
      {
         US_Notify::critical( this,
                              tr( "Incompatible base buffer" ),
                              tr( "The buffer base would be empty, please ensure that at least one "
                                  "component in the lower part is not diffusing or sedimenting." ) );
         return;
      }

      double base_dens = DENS_20W;
      double base_visc = VISC_20W;
      {
         // Entered base density and viscosity only describe an unchanged base
         bool base_unchanged = !base.isEmpty() && base.size() == last_base_conc.size();
         for ( auto it = base.constBegin(); base_unchanged && it != base.constEnd(); ++it )
         {
            const double conc      = it.value().conc;
            const double last_conc = last_base_conc.value( it.key() );
            base_unchanged         = last_base_conc.contains( it.key() ) &&
                             ( ( qFuzzyIsNull( conc ) && qFuzzyIsNull( last_conc ) ) || qFuzzyCompare( conc, last_conc ) );
         }
         if ( !base_unchanged )
         {
            for ( US_CosedComponent& base_comp : base )
            {
               base_comp.dens_coeff[0] = 0.0;
               base_comp.visc_coeff[0] = 0.0;
            }
         }

         US_BaseBufferRequester basediag( base, &base_dens, &base_visc );
         if ( basediag.exec() != QDialog::Accepted )
         {
            return;
         }
         DbgLv( 1 ) << "Set base buffer properties: density " << QString::number( base_dens, 'f', 6 )
                    << ", viscosity: " << QString::number( base_visc, 'f', 5 );
      }

      const auto requestCosedProperties = [&]( QMap<QString, US_CosedComponent>& target, bool skipBase ) -> bool
      {
         for ( const QString& key : target.keys() )
         {
            if ( skipBase && base.contains( key ) )
            {
               continue;
            }
            US_CosedComponent        cosed_comp    = target.value( key );
            QList<US_CosedComponent> excess_buffer = buildExcessBuffer( cosed_comp.name );
            DbgLv( 1 ) << "Pre request cosed component properties: s " << QString::number( cosed_comp.s_coeff, 'f', 5 )
                       << ", D: " << QString::number( cosed_comp.d_coeff, 'f', 5 );
            US_CosedComponentRequester coseddiag( base, excess_buffer, &cosed_comp );
            if ( coseddiag.exec() != QDialog::Accepted )
            {
               return false;
            }
            if ( skipBase && cosed_comp.concentration_offset == 0.0 && cosed_comp.s_coeff == 0.0 && cosed_comp.d_coeff == 0.0 )
            {
               US_Notify::warning( this,
                                   tr( "Invalid Cosedimenting Component" ),
                                   tr( "The lower-only component \"%1\" has both s and D equal to zero, so it belongs in the base "
                                       "buffer. Please enter a non-zero sedimentation or diffusion coefficient, or accept again "
                                       "and leave it at zero in the lower-component prompt." )
                                      .arg( cosed_comp.name ) );
               return false;
            }
            target[key] = cosed_comp;
            DbgLv( 1 ) << "Set cosed component properties: s " << QString::number( cosed_comp.s_coeff, 'f', 5 )
                       << ", D: " << QString::number( cosed_comp.d_coeff, 'f', 5 );
         }
         return true;
      };

      // Base components were entered with the base buffer and are not asked for again
      if ( !requestCosedProperties( upper_cosed, false ) || !requestCosedProperties( lower_cosed, true ) )
      {
         return;
      }

      // Set density and viscosity to the base buffer to break no other existing code
      buffer->manual    = true;
      buffer->density   = base_dens;
      buffer->viscosity = base_visc;
      finalize_cosed_components( buffer->cosed_component, upper_cosed, lower_cosed, base, base_dens, base_visc );
      last_base_conc.clear();
      for ( auto it = base.constBegin(); it != base.constEnd(); ++it )
      {
         last_base_conc.insert( it.key(), it.value().conc );
      }
   }

   // The shared buffer may still hold the identity of the buffer selected on
   //  the Select panel. A new buffer never takes it over: it gets its own GUID,
   //  kept across failed saves, and no ID until a save stores it.
   if ( pendingGUID.isEmpty() )
   {
      pendingGUID = US_Util::new_guid();
   }
   buffer->GUID     = pendingGUID;
   buffer->bufferID = "-1";

   // A failed save shows its error and keeps the entered buffer on New for
   //  retry or Cancel
   if ( from_db )
   { // Add buffer to database
      if ( !write_db() )
      {
         buffer->GUID.clear();
         return;
      }
      DbgLv( 1 ) << "BufN:SL:  newAcc: DB  id" << buffer->bufferID;
   }

   else
   { // Add buffer to local disk
      DbgLv( 1 ) << "BufN:SL:  newAcc: Disk";
      if ( !write_disk() )
      {
         buffer->GUID.clear();
         return;
      }
   }

   new_buffer_in_progress = false;
   pendingGUID.clear();
   last_base_conc.clear();
   buffer->person       = "";
   buffer->bufferID     = "-1";
   buffer->GUID         = "";
   buffer->description  = "";
   buffer->component    .clear();
   buffer->componentIDs .clear();
   buffer->concentration.clear();
   buffer->cosed_component.clear();
   buffer->cosed_componentIDs.clear();
   if ( lw_bufcomps != nullptr )
   {
      lw_bufcomps->clear();
   }
   if ( lw_upper_cosedcomps != nullptr )
   {
      lw_upper_cosedcomps->clear();
   }
   if ( lw_lower_cosedcomps != nullptr )
   {
      lw_lower_cosedcomps->clear();
   }
   if ( le_cosed_name != nullptr )
   {
      le_cosed_name->clear();
   }
   le_descrip->clear();
   le_concen->clear();
   recalc_density();
   recalc_viscosity();

   emit newBufAccepted();
}

// Write new buffer to database; true when the database holds the buffer
bool US_BufferGuiNew::write_db()
{
   DbgLv( 1 ) << "BufN:SL: write_db()  bufID" << buffer->bufferID;
   auto    db = US_DBProvider::open();
   QString error;
   int     idBuf = buffer->saveToDB( db.get(), "1", &error );
   // saveToDB manages bufferID: rollback restores the old ID, while a disk
   // copy failure (-6) retains the committed ID. Never store an error as an ID.

   showBufferSaveError( this, idBuf, error );

   DbgLv( 1 ) << "BufferID: " << buffer->bufferID << ", Description: " << buffer->description
              << ", Extintcion key #: " << buffer->extinction.keys().count();
   // -6: the database save committed and only the local copy failed
   return idBuf >= 0 || idBuf == -6;
}

// Write new buffer to local disk file; true when the file was written
bool US_BufferGuiNew::write_disk()
{
DbgLv(1) << "BufN:SL: write_disk()  bufID" << buffer->GUID;
   QString path     = US_Settings::dataDir() + "/buffers";

   bool    newFile;
   QString filename = US_Buffer::get_filename( path, buffer->GUID, newFile );

   QString error;
   if ( !buffer->writeToDisk( filename, &error ) )
   {
      const QString detail = error.isEmpty() ? filename : QStringLiteral( "%1\n%2" ).arg( filename, error );
      US_Notify::critical(
         this, tr( "Buffer Write Error" ), tr( "The buffer could not be saved to the local file:\n%1" ).arg( detail ) );
      return false;
   }
   DbgLv( 1 ) << "BufN:SL: write_disk()    newFile" << newFile;
   return true;
}


// Edit Existing Buffer panel
US_BufferGuiEdit::US_BufferGuiEdit( int *invID, int *select_db_disk,
      US_Buffer *tmp_buffer ) : US_Widgets()
{
  
   buffer      = tmp_buffer;
   orig_buffer = *buffer;
   personID    = invID;
   db_or_disk  = select_db_disk;
   from_db     = ( (*db_or_disk) == 1 );
   dbg_level   = US_Settings::us_debug();

   QGridLayout* main = new QGridLayout( this );
   main->setSpacing         ( 2 );
   main->setContentsMargins ( 2, 2, 2, 2 );

   QPushButton* pb_cancel   = us_pushbutton( tr( "Cancel" ) );
   pb_accept                = us_pushbutton( tr( "Accept" ) );
   QPushButton* pb_spectrum = us_pushbutton( tr( "Manage Spectrum" ) );
   QPushButton* pb_help     = us_pushbutton( tr( "Help" ) );
   QLabel* bn_modbuf        = us_banner( tr( "Edit an existing buffer" ) );
   QLabel* lb_descrip       = us_label( tr( "Description:" ) );
   QLabel*      lb_ph            = us_label( tr( "pH:" ) );
   le_descrip    = us_lineedit( buffer->description );
   le_descrip->setAccessibleName( tr( "Description" ) );
   le_ph         = us_lineedit( QString::number( buffer->pH, 'f', 4 ) );
   le_ph->setAccessibleName( tr( "pH" ) );

   bn_modbuf->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
   pb_accept->setEnabled( false );
   us_setReadOnly( le_descrip, true );

   int row = 0;
   main->addWidget( bn_modbuf,       row++, 0, 1, 8 );
   main->addWidget( lb_descrip,      row,   0, 1, 1 );
   main->addWidget( le_descrip,      row++, 1, 1, 7 );
   main->addWidget( pb_cancel,       row,   4, 1, 2 );
   main->addWidget( pb_accept,       row++, 6, 1, 2 );
   main->addWidget( lb_ph,           row,   0, 1, 1 );
   main->addWidget( le_ph,           row,   1, 1, 3 );
   main->addWidget( pb_spectrum,     row,   4, 1, 2 );
   main->addWidget( pb_help,         row++, 6, 1, 2 );

   QLabel *empty = us_banner ("");
   main->addWidget( empty,           row,   0, 6, 8 );

   chainTabOrder( { le_descrip, pb_cancel, pb_accept, le_ph, pb_spectrum, pb_help } );

   connect( le_descrip,   &QLineEdit::editingFinished, 
	     this,        &US_BufferGuiEdit::description );
   connect( le_ph, &QLineEdit::editingFinished, this, &US_BufferGuiEdit::ph );
   connect( pb_spectrum, &QAbstractButton::clicked,
            this,        &US_BufferGuiEdit::spectrum_class );
   connect( pb_help,     &QAbstractButton::clicked,
            this,        &US_BufferGuiEdit::help );
   connect( pb_cancel,   &QAbstractButton::clicked,
            this,        &US_BufferGuiEdit::editCanceled );
   connect( pb_accept,   &QAbstractButton::clicked,
            this,        &US_BufferGuiEdit::editAccepted );
}

// Initialize buffer settings, possibly after re-entry to Edit panel
void US_BufferGuiEdit::init_buffer( void )
{
   from_db     = ( (*db_or_disk) == 1 );
   orig_buffer = *buffer;
DbgLv(1) << "BufE: init: bufGUIDs" << buffer->GUID << orig_buffer.GUID;

   le_descrip ->setText( buffer->description );
   le_ph      ->setText( QString::number( buffer->pH ) );
   pb_accept  ->setEnabled( false );

   edit_buffer_description = le_descrip->text();
}

// Slot for manually changed pH
void US_BufferGuiEdit::ph()
{
   if ( !hasSavedBufferIdentity( *buffer ) )
   {
      return;
   }
   if ( buffer->pH != le_ph->text().toDouble() )
   {
      buffer->pH = le_ph->text().toDouble();
      DbgLv( 1 ) << "BufE:SL:ph()" << buffer->pH;

      pb_accept->setEnabled( !le_descrip->text().isEmpty() );
      emit bufferModified();
   }
}

// Slot for manually changed description
void US_BufferGuiEdit::description()
{
   if ( !hasSavedBufferIdentity( *buffer ) )
   {
      return;
   }
   if ( buffer->description != le_descrip->text() )
   {
      buffer->description = le_descrip->text();
      pb_accept->setEnabled( !le_descrip->text().isEmpty() );
      emit bufferModified();
   }
}

// Initialize analyte settings, possibly after re-entry to Edit panel
void US_BufferGuiEdit::spectrum_class( void )
{
  QString ifexists;
  if (buffer->extinction.isEmpty())
    ifexists = "NEW";
  else
    ifexists = "EXISTS";
  
  US_EditSpectrum *w = new US_EditSpectrum("BUFFER", ifexists, le_descrip->text(), "1.000", buffer);
  
  connect( w,     &US_EditSpectrum::change_spectrum,
	   this,  &US_BufferGuiEdit::change_spectrum );
  connect( w,     &US_EditSpectrum::accept_enable,
	   this,  &US_BufferGuiEdit::accept_enable );
  
  w->setParent(this, Qt::Window);
  w->setWindowModality(Qt::WindowModal);
  w->setAttribute(Qt::WA_DeleteOnClose);
  w->show(); 
}

void US_BufferGuiEdit::change_spectrum( void )
{
   emit bufferModified();
   emit editBufAccepted();
}

void US_BufferGuiEdit::accept_enable( void )
{
   if ( !hasSavedBufferIdentity( *buffer ) )
   {
      pb_accept->setEnabled( false );
      return;
   }
   pb_accept->setEnabled( !le_descrip->text().isEmpty() );
   emit bufferModified();
}


// Slot to cancel edited buffer
void US_BufferGuiEdit::editCanceled()
{
DbgLv(1) << "BufE:SL: editCanceled()  origbufGUID" << orig_buffer.GUID;
   *buffer     = orig_buffer;
   emit editBufCanceled();
}

// Slot to accept edited buffer
void US_BufferGuiEdit::editAccepted()
{
   DbgLv( 1 ) << "BufE:SL: editAccepted()  bufGUID" << buffer->GUID;
   if ( !hasSavedBufferIdentity( *buffer ) )
   {
      US_Notify::warning( this, tr( "Buffer Not Editable" ), tr( "Only a saved buffer selected from the list can be edited." ) );
      return;
   }
   if ( from_db )
   { // Update buffer in database
      if ( !write_db() )
      { // The error is shown; stay on the edit so it can be retried or cancelled
         return;
      }
DbgLv(1) << "BufE:SL:  edtAcc: DB  id" << buffer->bufferID;
   }

   else
   { // Update buffer on local disk
      DbgLv( 1 ) << "BufE:SL:  edtAcc: Disk";
      if ( !write_disk() )
      { // The error is shown; stay on the edit so it can be retried or cancelled
         return;
      }
   }

   emit bufferModified();
   emit editBufAccepted();
}

// Write updated buffer to database; true when the database holds the edit
bool US_BufferGuiEdit::write_db()
{
   DbgLv( 1 ) << "BufE:SL: write_db()  bufID" << buffer->bufferID;
   auto    db = US_DBProvider::open();
   QString error;
   int     idBuf = buffer->saveToDB( db.get(), "1", &error );

   showBufferSaveError( this, idBuf, error );
   // -6: the database save committed and only the local copy failed
   return idBuf >= 0 || idBuf == -6;
}

// Write updated buffer to local disk file; true when the file was written
bool US_BufferGuiEdit::write_disk()
{
   DbgLv( 1 ) << "BufE:SL: write_disk()  GUID" << buffer->GUID;
   QString path = US_Settings::dataDir() + "/buffers";

   bool    newFile;
   QString filename = US_Buffer::get_filename( path, buffer->GUID, newFile );

   QString error;
   if ( !buffer->writeToDisk( filename, &error ) )
   {
      const QString detail = error.isEmpty() ? filename : QStringLiteral( "%1\n%2" ).arg( filename, error );
      US_Notify::critical(
         this, tr( "Buffer Write Error" ), tr( "The buffer could not be saved to the local file:\n%1" ).arg( detail ) );
      return false;
   }
   DbgLv( 1 ) << "BufE:SL: write_disk()    newFile" << newFile;
   return true;
}


// Settings panel
US_BufferGuiSettings::US_BufferGuiSettings( int *invID, int *select_db_disk )
   : US_Widgets()
{
   personID   = invID;
   db_or_disk = select_db_disk;
   from_db    = ( (*db_or_disk) == 1 );
   dbg_level  = US_Settings::us_debug();

   QGridLayout* main = new QGridLayout( this );
   main->setSpacing         ( 2 );
   main->setContentsMargins ( 2, 2, 2, 2 );

   QStringList DB = US_Settings::defaultDB();
   if ( DB.isEmpty() ) DB << "Undefined";

   QLabel* lb_DB  = us_banner( tr( "Database: " ) + DB.at( 0 ) );
   QPushButton* pb_investigator = us_pushbutton( tr( "Select Investigator" ) );
   QPushButton* pb_synchdb      = us_pushbutton( tr( "Synchronize buffer"
                                                     " components with DB" ) );
   QPushButton* pb_help         = us_pushbutton( tr( "Help" ) );

   if ( !US_Session::instance().authorization()->offers( US_Permission::SelectOtherInvestigator ) )
   {
      pb_investigator->setEnabled( false );
   }

   QString number  = ( (*personID) > 0 )
      ? QString::number( US_Settings::us_inv_ID() ) + ": "
      : "";

   le_investigator = us_lineedit( number + US_Settings::us_inv_name() );
   le_investigator->setAccessibleName( tr( "Investigator" ) );
   le_syncstat     = us_lineedit();
   le_syncstat->setAccessibleName( tr( "Synchronization Status" ) );
   int idb_or_disk = from_db ? US_Disk_DB_Controls::DB
                             : US_Disk_DB_Controls::Disk;
   disk_controls   = new US_Disk_DB_Controls( idb_or_disk );
   QLabel *empty   = us_banner ("");

   lb_DB      ->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
   us_setReadOnly( le_investigator, true );
   us_setReadOnly( le_syncstat,     true );
   QPalette stpal  = le_syncstat->palette();
   stpal.setColor( QPalette::Text, Qt::blue );
   le_syncstat->setPalette( stpal );


   int row = 0;
   main->addWidget( lb_DB,           row++, 0, 1, 4 );
   main->addWidget( pb_investigator, row,   0, 1, 1 );
   main->addWidget( le_investigator, row++, 1, 1, 3 );
   main->addLayout( disk_controls,   row,   0, 1, 3 );
   main->addWidget( pb_help,         row++, 3, 1, 1 );
   main->addWidget( pb_synchdb,      row,   0, 1, 2 );
   main->addWidget( le_syncstat,     row++, 2, 1, 2 );
   main->addWidget( empty,           row,   0, 6, 4 );

   QList<QWidget*> settingsOrder{ pb_investigator, le_investigator };
   collectLayoutWidgets( disk_controls, settingsOrder );
   settingsOrder << pb_help << pb_synchdb << le_syncstat;
   chainTabOrder( settingsOrder );

   connect( disk_controls,   &US_Disk_DB_Controls::changed,
            this,            &US_BufferGuiSettings::source_changed );
   connect( pb_investigator, &QAbstractButton::clicked,
            this,            &US_BufferGuiSettings::sel_investigator );
   connect( pb_synchdb,      &QAbstractButton::clicked,
            this,            &US_BufferGuiSettings::synch_components );
   connect( pb_help,         &QAbstractButton::clicked,
            this,            &US_BufferGuiSettings::help );
}

// Select a new investigator
void US_BufferGuiSettings::sel_investigator( void )
{
   US_Investigator* inv_dialog = new US_Investigator( true, (*personID) );

   connect( inv_dialog,
            &US_Investigator::investigator_accepted,
            this, &US_BufferGuiSettings::assign_investigator );

   inv_dialog->exec();
}

// Note and notify of change in db/disk source
void US_BufferGuiSettings::source_changed( bool db )
{
   emit use_db( db );
   // calling class needs to query DB/disk when signal is emitted
   qApp->processEvents();
}

// Assign an investigator after a change
void US_BufferGuiSettings::assign_investigator( int invID )
{
   (*personID) = invID;

   QString number = ( (*personID) > 0 )
   ? QString::number( invID ) + ": "
   : "";

   le_investigator->setText( number + US_Settings::us_inv_name() );
   emit investigator_changed( invID );
}

// Get buffer components from DB and write to */etc/bufferComponents.xml
void US_BufferGuiSettings::synch_components( void )
{
   QMap< QString, US_BufferComponent > component_list;
   qApp->processEvents();
DbgLv(1) << "setB:synchc read to HD from DB";

   // Read components from DB, write to HD
   component_list.clear();
   QString error;
   auto    db = US_DBProvider::open();
   // A refused login leaves the connection open, so check the login itself.
   if ( db->lastErrno() != US_DB2::OK )
   {
      error = db->lastError();
   }
   if ( !error.isEmpty() || !US_BufferComponent::getAllFromDB( *db, component_list, &error ) )
   {
      le_syncstat->setText( tr( "Not synchronized; the database could not be read: %1" ).arg( error ) );
      return;
   }
   US_BufferComponent::putAllToHD  ( component_list );
DbgLv(1) << "setB:synchc   synch complete:  components:"
 << component_list.size();

   le_syncstat->setText( tr( "Local buffer components synchronized." ) );
}


// Main Buffer window with panels
US_BufferGui::US_BufferGui( bool signal_wanted, const US_Buffer& buf,
      int select_db_disk )
   : US_WidgetsDialog( nullptr, Qt::WindowFlags() ), signal( signal_wanted ), buffer( buf )
{
   personID    = US_Settings::us_inv_ID();
   buffer      = buf;
   orig_buffer = buf;
   disk_or_db  = ( select_db_disk == US_Disk_DB_Controls::Default )
                 ?  US_Settings::default_data_location()
                 : select_db_disk;
   dbg_level  = US_Settings::us_debug();

   setWindowTitle( tr( "Buffer Management" ) );
   setPalette( US_GuiSettings::frameColor() );
   this->setMinimumSize( 640, 480 );

   QGridLayout* main = new QGridLayout(this);
   main->setSpacing(2);
   main->setContentsMargins(2, 2, 2, 2);

   tabWidget   = us_tabwidget();
   selectTab   = new US_BufferGuiSelect  ( &personID, &disk_or_db, &buffer );
   newTab      = new US_BufferGuiNew     ( &personID, &disk_or_db, &buffer );
   editTab     = new US_BufferGuiEdit    ( &personID, &disk_or_db, &buffer );
   settingsTab = new US_BufferGuiSettings( &personID, &disk_or_db );
   tabWidget -> addTab( selectTab,   tr( "Select Buffer" ) );
   tabWidget -> addTab( newTab,      tr( "Enter New Buffer" ) );
   tabWidget -> addTab( editTab,     tr( "Edit Existing Buffer" ) );
   tabWidget -> addTab( settingsTab, tr( "Settings" ) );

   main->addWidget( tabWidget );

   connect( tabWidget,   &QTabWidget::currentChanged,
            this,        &US_BufferGui::checkTab );
   connect( selectTab,   &US_BufferGuiSelect::bufferAccepted,
            this,        &US_BufferGui::bufferAccepted );
   connect( selectTab,   &US_BufferGuiSelect::selectionCanceled,
            this,        &US_BufferGui::bufferRejected );
   connect( selectTab, &US_BufferGuiSelect::bufferLoaded, this, [this]() { newTab->setNewBufferInProgress( false ); } );
   connect( newTab,      &US_BufferGuiNew::newBufAccepted,
            this,        &US_BufferGui::newBufAccepted );
   connect( newTab,      &US_BufferGuiNew::newBufCanceled,
            this,        &US_BufferGui::newBufCanceled );
   connect( editTab,     &US_BufferGuiEdit::editBufAccepted,
            this,        &US_BufferGui::editBufAccepted );
   connect( editTab,     &US_BufferGuiEdit::editBufCanceled,
            this,        &US_BufferGui::editBufCanceled );
   connect( editTab, &US_BufferGuiEdit::bufferModified, this, [this]() { newTab->setNewBufferInProgress( false ); } );
   connect( settingsTab, &US_BufferGuiSettings::use_db,
            this,        &US_BufferGui::update_disk_or_db );
   connect( settingsTab, &US_BufferGuiSettings::investigator_changed,
            this,        &US_BufferGui::update_personID );
   
}

bool US_BufferGui::load_buffer( const QString& load_init, US_Buffer& bufferIn ) {
   bool loaded = false;
   loaded = selectTab->load_buffer(load_init, bufferIn);
   if ( bufferIn.description != orig_buffer.description ) {
      // we selected our buffer, let's return it
      emit valueChanged      ( buffer.density, buffer.viscosity );
      US_WidgetsDialog::accept();
      return loaded;
   }
   return loaded;
}

// React to a change in panel
void US_BufferGui::checkTab( int currentTab )
{
   // Need to re-read the database or disk or to make other adjustments
   // in case relevant changes were made elsewhere
   if ( currentTab == 0 )
   {
      selectTab->init_buffer();
   }
   else if ( currentTab == 1 )
   {
      newTab->init_buffer();
   }
   else if ( currentTab == 2 )
   {
      if ( newTab->isNewBufferInProgress() )
      {
         US_Notify::information(
            this, tr( "WARNING" ), tr( "Finish or cancel the new buffer before editing an existing buffer." ) );
         tabWidget->setCurrentIndex( 1 );
         return;
      }
      // Check if a saved buffer is selected in the Select Buffer
      editTab->init_buffer();
      if ( editTab->edit_buffer_description.isEmpty() || !hasSavedBufferIdentity( buffer ) )
      {
         US_Notify::information( this, tr( "WARNING" ), tr( "No Buffer selected! Please select Buffer from the list" ) );

         emit editBufAccepted();
      }
   }
}

// Make global setting for change in db/disk in Settings panel
void US_BufferGui::update_disk_or_db( bool choice )
{
   (choice) ? (disk_or_db = 1 ) : (disk_or_db = 0 );
   emit newTab->use_db( choice );
   qApp->processEvents();
}

// Global person ID after Settings panel change
void US_BufferGui::update_personID( int ID )
{
   personID = ID;
}

// Slot for Edit panel buffer-accepted
void US_BufferGui::editBufAccepted( void )
{
DbgLv(1) << "main: editBufAccepted  bGUID" << buffer.GUID;
   tabWidget->setCurrentIndex( 0 );
}

// Slot for Edit panel buffer-changes-rejected
void US_BufferGui::editBufCanceled( void )
{
DbgLv(1) << "main: editBufCanceled  bGUID" << buffer.GUID;
   tabWidget->setCurrentIndex( 0 );
}

// Slot for New panel buffer accepted
void US_BufferGui::newBufAccepted( void )
{
DbgLv(1) << "main: newBufAccepted  bGUID" << buffer.GUID;
   tabWidget->setCurrentIndex( 0 );
}

// Slot for New panel buffer add rejected
void US_BufferGui::newBufCanceled( void )
{
DbgLv(1) << "main: newBufCanceled  bGUID" << buffer.GUID;
   tabWidget->setCurrentIndex( 0 );
}

// Exit and signal caller that changes and selected were accepted
void US_BufferGui::bufferAccepted( void )
{
   emit valueChanged ( buffer.density, buffer.viscosity );
   emit valueChanged ( buffer );
   emit valueBufferID( buffer.bufferID );
   accept();
}

// Exit and signal caller that buffer selection/changes were rejected
void US_BufferGui::bufferRejected( void )
{
   buffer   = orig_buffer;
   reject();
}

US_BufferComponentRequerster::US_BufferComponentRequerster(
   US_BufferComponent* comp_, QMap<QString,US_BufferComponent>& list_)
: US_WidgetsDialog(nullptr, Qt::WindowFlags() ), comp(comp_), component_list(list_) {
   setWindowTitle(tr("Buffer component creator"));
   setPalette(US_GuiSettings::frameColor());

   main = new QGridLayout(this);
   main->setSpacing(2);
   main->setContentsMargins(2, 2, 2, 2);
   // construct the base buffer description

   QString description_text =
         tr("To create a new buffer component, please enter a name, the unit for the range values.\n") +
         tr("Additionally you have to enter the density and viscosity coefficients for this component.\n")+
         tr("Click on the check box if the buffer component is gradient forming.\n\n") +
         tr("Click the \"Finish\" button to load the entered values.\n") +
         tr("Click the \"Cancel\" button to exit this dialog.");
   lb_description = us_banner(description_text);
   lb_description->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
   lb_name = us_label(tr("Name of the buffer component"));
   lb_unit = us_label(tr("Unit for concentration"));
   lb_range = us_label(tr("Range for the buffer component"));
   lb_range2 = us_label(tr("-"));
   lb_visc = us_banner("Viscosity Coefficients");
   lb_dens = us_banner("Density Coefficients");
   le_name = us_lineedit("");
   le_name->setAccessibleName( tr( "Component Name" ) );
   le_lrange = us_lineedit("");
   le_lrange->setAccessibleName( tr( "Range Low" ) );
   le_urange = us_lineedit("");
   le_urange->setAccessibleName( tr( "Range High" ) );
   le_unit = us_lineedit("");
   le_unit->setAccessibleName( tr( "Unit" ) );
   le_density0 = us_lineedit("");
   le_density0->setAccessibleName( tr( "Density Coefficient Independent of c" ) );
   le_density1 = us_lineedit("");
   le_density1->setAccessibleName( tr( "Density Coefficient for sqrt(c) x1E3" ) );
   le_density2 = us_lineedit("");
   le_density2->setAccessibleName( tr( "Density Coefficient for c x1E2" ) );
   le_density3 = us_lineedit("");
   le_density3->setAccessibleName( tr( "Density Coefficient for c^2 x1E3" ) );
   le_density4 = us_lineedit("");
   le_density4->setAccessibleName( tr( "Density Coefficient for c^3 x1E4" ) );
   le_density5 = us_lineedit("");
   le_density5->setAccessibleName( tr( "Density Coefficient for c^4 x1E6" ) );
   le_viscosity0 = us_lineedit("");
   le_viscosity0->setAccessibleName( tr( "Viscosity Coefficient Independent of c" ) );
   le_viscosity1 = us_lineedit("");
   le_viscosity1->setAccessibleName( tr( "Viscosity Coefficient for sqrt(c) x1E3" ) );
   le_viscosity2 = us_lineedit("");
   le_viscosity2->setAccessibleName( tr( "Viscosity Coefficient for c x1E2" ) );
   le_viscosity3 = us_lineedit("");
   le_viscosity3->setAccessibleName( tr( "Viscosity Coefficient for c^2 x1E3" ) );
   le_viscosity4 = us_lineedit("");
   le_viscosity4->setAccessibleName( tr( "Viscosity Coefficient for c^3 x1E4" ) );
   le_viscosity5 = us_lineedit("");
   le_viscosity5->setAccessibleName( tr( "Viscosity Coefficient for c^4 x1E6" ) );
   QLabel* lb_range3 = us_label(tr("in M"));
   lb_density0 = us_label(tr("Density coefficient independent of c"));
   lb_density1 = us_label(tr("Density coefficient for sqrt(c) *1E3"));
   lb_density2 = us_label(tr("Density coefficient for c *1E2"));
   lb_density3 = us_label(tr("Density coefficient for c<sup>2</sup> *1E3"));
   lb_density4 = us_label(tr("Density coefficient for c<sup>3</sup> *1E4"));
   lb_density5 = us_label(tr("Density coefficient for c<sup>4</sup> *1E6"));
   lb_viscosity0 = us_label(tr("Viscosity coefficient independent of c"));
   lb_viscosity1 = us_label(tr("Viscosity coefficient for sqrt(c) *1E3"));
   lb_viscosity2 = us_label(tr("Viscosity coefficient for c *1E2"));
   lb_viscosity3 = us_label(tr("Viscosity coefficient for c<sup>2</sup> *1E3"));
   lb_viscosity4 = us_label(tr("Viscosity coefficient for c<sup>3</sup> *1E4"));
   lb_viscosity5 = us_label(tr("Viscosity coefficient for c<sup>4</sup> *1E6"));
   lb_name->setBuddy( le_name );
   lb_unit->setBuddy( le_unit );
   QGridLayout* gfbox   = us_checkbox( tr( "Gradient-Forming" ), ck_gf );
   int row = 0;
   main->addWidget(lb_description, row++, 0, 1, 7);
   main->addWidget(lb_name, row, 0, 1, 3);
   main->addWidget(le_name, row++, 3, 1, 4);
   main->addWidget(lb_unit, row, 0,1,3);
   main->addWidget(le_unit,row++,4,1,1);
   main->addWidget(lb_range, row, 0, 1, 2);
   main->addWidget(le_lrange, row, 2, 1, 1);
   main->addWidget(lb_range2, row, 3,1,1);
   main->addWidget(le_urange, row, 4,1,1);
   main->addWidget(lb_range3, row, 5,1,2);
   main->addWidget(lb_unit, row, 5,1,1);
   main->addWidget(le_unit,row++,6,1,1);
   main->addWidget(lb_dens, row++, 0, 1, 7);
   main->addWidget(lb_density0, row, 0, 1, 5);
   main->addWidget(le_density0, row++, 5, 1, 2);
   main->addWidget(lb_density1, row, 0, 1, 5);
   main->addWidget(le_density1, row++, 5, 1, 2);
   main->addWidget(lb_density2, row, 0, 1, 5);
   main->addWidget(le_density2, row++, 5, 1, 2);
   main->addWidget(lb_density3, row, 0, 1, 5);
   main->addWidget(le_density3, row++, 5, 1, 2);
   main->addWidget(lb_density4, row, 0, 1, 5);
   main->addWidget(le_density4, row++, 5, 1, 2);
   main->addWidget(lb_density5, row, 0, 1, 5);
   main->addWidget(le_density5, row++, 5, 1, 2);
   main->addWidget(lb_visc, row++, 0, 1, 7);
   main->addWidget(lb_viscosity0, row, 0, 1, 5);
   main->addWidget(le_viscosity0, row++, 5, 1, 2);
   main->addWidget(lb_viscosity1, row, 0, 1, 5);
   main->addWidget(le_viscosity1, row++, 5, 1, 2);
   main->addWidget(lb_viscosity2, row, 0, 1, 5);
   main->addWidget(le_viscosity2, row++, 5, 1, 2);
   main->addWidget(lb_viscosity3, row, 0, 1, 5);
   main->addWidget(le_viscosity3, row++, 5, 1, 2);
   main->addWidget(lb_viscosity4, row, 0, 1, 5);
   main->addWidget(le_viscosity4, row++, 5, 1, 2);
   main->addWidget(lb_viscosity5, row, 0, 1, 5);
   main->addWidget(le_viscosity5, row++, 5, 1, 2);
   main->addLayout(gfbox,row++,0,1,7);


   QPushButton *pb_cancel = us_pushbutton(tr("Cancel"));
   pb_accept = us_pushbutton(tr("Accept"));
   main->addWidget(pb_cancel, row, 0, 1, 2);
   main->addWidget(pb_accept, row, 2, 1, 2);
   pb_accept->setEnabled(false);
   chainTabOrder( { le_name,
                    le_lrange,
                    le_urange,
                    le_unit,
                    le_density0,
                    le_density1,
                    le_density2,
                    le_density3,
                    le_density4,
                    le_density5,
                    le_viscosity0,
                    le_viscosity1,
                    le_viscosity2,
                    le_viscosity3,
                    le_viscosity4,
                    le_viscosity5,
                    ck_gf,
                    pb_cancel,
                    pb_accept } );
   connect(pb_cancel, &QAbstractButton::clicked, this, &US_BufferComponentRequerster::cancelled);
   connect(pb_accept, &QAbstractButton::clicked, this, &US_BufferComponentRequerster::accept);
   connect(le_name, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_lrange, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_urange, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_unit, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(ck_gf, &QAbstractButton::toggled, this, &US_BufferComponentRequerster::gf_ck);
   connect(le_density0, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_density1, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_density2, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_density3, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_density4, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_density5, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_viscosity0, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_viscosity1, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_viscosity2, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_viscosity3, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_viscosity4, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
   connect(le_viscosity5, &QLineEdit::editingFinished, this, &US_BufferComponentRequerster::edit);
}

void US_BufferComponentRequerster::cancelled(void) {
   comp->name = QString("");
   this->close();
}

void US_BufferComponentRequerster::accept(void) {
   comp->name = le_name->text();
   comp->unit = le_unit->text();
   comp->range = QString::number(le_lrange->text().toDouble(),'f',3)+'-'+QString::number(le_urange->text().toDouble(),'f',3)+" M";
   comp->dens_coeff[0] = le_density0->text().toDouble();
   comp->dens_coeff[1] = le_density1->text().toDouble();
   comp->dens_coeff[2] = le_density2->text().toDouble();
   comp->dens_coeff[3] = le_density3->text().toDouble();
   comp->dens_coeff[4] = le_density4->text().toDouble();
   comp->dens_coeff[5] = le_density5->text().toDouble();
   comp->visc_coeff[0] = le_viscosity0->text().toDouble();
   comp->visc_coeff[1] = le_viscosity1->text().toDouble();
   comp->visc_coeff[2] = le_viscosity2->text().toDouble();
   comp->visc_coeff[3] = le_viscosity3->text().toDouble();
   comp->visc_coeff[4] = le_viscosity4->text().toDouble();
   comp->visc_coeff[5] = le_viscosity5->text().toDouble();
   comp->grad_form = ck_gf->isChecked();
   // check if it exists already
   QList<QString> problems;
   bool exists_already = false;
   if (!(comp->unit == QString("M") || comp->unit == QString("mM"))){
      problems << QString(tr("Invalid unit, currently only mM and M are supported."));
      le_unit->setText("");
   }
   if ( le_lrange->text().toDouble() >= le_urange->text().toDouble() )
   {
      problems << QString(tr("Invalid range, the upper limit is smaller or equal the lower limit."));
      le_urange->setText("");
      le_lrange->setText("");
   }
   foreach(US_BufferComponent bc, component_list){
      if (bc.name == comp->name && comp->range == bc.range){
         exists_already = true;
         problems << QString(tr("A buffer component with the same name and range already exists."));
         break;
      }
   }
   if ( !problems.isEmpty() )
   {
      QString msg = QString( "The following problems were discovered while checking the input:\n" );
      for ( const QString& prob : std::as_const( problems ) )
      {
         msg += prob + "\n";
      }
      if ( exists_already )
      {
         US_Notify::critical(
            this, tr( "Duplicate error" ), tr( "A buffer component with the same name and range already exists.\n\n" ) + msg );
      }
      else
      {
         US_Notify::information( this, tr( "Input error" ), msg );
      }
      return;
   }
   this->close();
}

void US_BufferComponentRequerster::edit(void) {
   if (le_name->text().isEmpty() || le_unit->text().isEmpty() || le_density0->text().isEmpty() || le_density1->text().isEmpty() ||
       le_density2->text().isEmpty() || le_density3->text().isEmpty() || le_density4->text().isEmpty() ||
       le_density5->text().isEmpty() || le_viscosity0->text().isEmpty() || le_viscosity1->text().isEmpty() ||
       le_viscosity2->text().isEmpty() || le_viscosity3->text().isEmpty() || le_viscosity4->text().isEmpty() ||
       le_viscosity5->text().isEmpty() || le_lrange->text().isEmpty() || le_urange->text().isEmpty()) {
      pb_accept->setEnabled(false);
      return;
   }
   pb_accept->setEnabled(true);
}

void US_BufferComponentRequerster::gf_ck(bool) {

}
