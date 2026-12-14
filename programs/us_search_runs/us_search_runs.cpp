//! \file us_search_runs.cpp

#include "us_search_runs.h"
#include "us_gui_settings.h"
#include "us_passwd.h"
#include "us_db2.h"

#include <QGuiApplication>
#include <QScreen>

US_SearchRuns::US_SearchRuns() : US_Widgets()
{
   setWindowTitle( tr( "Search Runs" ) );
   setPalette    ( US_GuiSettings::frameColor() );
   setMinimumSize( 760, 520 );

   QVBoxLayout* main = new QVBoxLayout( this );
   main->setContentsMargins( 2, 2, 2, 2 );
   main->setSpacing        ( 2 );

   main->addWidget( us_banner( tr( "Search Runs by Several Criteria" ) ) );

   // Mode switch: GMP (autoflow) runs or non-GMP (manually imported) runs
   QHBoxLayout* modeRow = new QHBoxLayout;
   modeRow->addWidget( us_label( tr( "Search in:" ) ) );

   // A double ampersand: a single one would mark a keyboard shortcut and hide the "&"
   rb_gmp    = new QRadioButton( tr( "GMP runs" ),                                   this );
   rb_nongmp = new QRadioButton( tr( "Non-GMP data (R&&D and manually imported)" ),  this );
   rb_gmp->setChecked( true );

   // Black bold text on a light gray background (the background colour can be
   // changed here)
   for ( QRadioButton* rb : { rb_gmp, rb_nongmp } )
   {
      // The circle is drawn explicitly (white disc, dark border, dark dot when
      // selected): with the palette colours the empty circle was invisible
      rb->setStyleSheet(
         "QRadioButton { color: black; background-color: #c8c8c8;"
         "               font-weight: bold; padding: 3px; spacing: 6px; }"
         "QRadioButton::indicator { width: 12px; height: 12px;"
         "               border: 2px solid #202020; border-radius: 8px;"
         "               background-color: white; }"
         "QRadioButton::indicator:checked {"
         "               background-color: qradialgradient( cx:0.5, cy:0.5,"
         "               radius:0.5, fx:0.5, fy:0.5,"
         "               stop:0 #202020, stop:0.5 #202020,"
         "               stop:0.6 white, stop:1 white ); }" );
      rb->setFont( QFont( US_GuiSettings::fontFamily(),
                          US_GuiSettings::fontSize(), QFont::Bold ) );
      rb->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Preferred );
   }

   // The two buttons share the rest of the row after the "Search in:" label
   modeRow->setSpacing( 2 );
   modeRow->addWidget( rb_gmp,    1 );
   modeRow->addWidget( rb_nongmp, 1 );
   main->addLayout( modeRow );

   lb_mode_info = us_label( "", -1 );
   lb_mode_info->setWordWrap( true );
   main->addWidget( lb_mode_info );

   form = new US_AdvancedSearchForm( gmpFields(), this );
   main->addWidget( form );

   QHBoxLayout* buttons = new QHBoxLayout;
   QPushButton* pb_search = us_pushbutton( tr( "Search" ) );
   QPushButton* pb_clear  = us_pushbutton( tr( "Clear Fields and Results" ) );
   QPushButton* pb_close  = us_pushbutton( tr( "Close" ) );
   pb_search->setDefault( true );
   buttons->addWidget( pb_search );
   buttons->addWidget( pb_clear  );
   buttons->addWidget( pb_close  );
   main->addLayout( buttons );

   lb_status = us_label( "", -1 );
   main->addWidget( lb_status );

   tw_results = new QTableWidget( 0, 0, this );
   tw_results->setEditTriggers( QAbstractItemView::NoEditTriggers );
   tw_results->setSelectionBehavior( QAbstractItemView::SelectRows );
   tw_results->setSortingEnabled( true );
   tw_results->horizontalHeader()->setStretchLastSection( true );
   main->addWidget( tw_results, 1 );

   connect( rb_gmp,    &QRadioButton::toggled, this, &US_SearchRuns::mode_changed );
   connect( form,      &US_AdvancedSearchForm::returnPressed, this, &US_SearchRuns::search );
   connect( pb_search, &QPushButton::clicked, this, &US_SearchRuns::search );
   connect( pb_clear,  &QPushButton::clicked, this, &US_SearchRuns::clear_all );
   connect( pb_close,  &QPushButton::clicked, this, &QWidget::close );

   mode_changed();
}

// Fields for GMP runs: the ASCII description (= sample description) and the
// import comments (always empty) are not offered
int US_SearchRuns::gmpFields( void )
{
   return US_AdvancedSearchForm::RunName       |
          US_AdvancedSearchForm::SolutionName  |
          US_AdvancedSearchForm::SampleComment |
          US_AdvancedSearchForm::ImportLabel;
}

// Fields for non-GMP data.  Completed R&D runs leave no autoflow record, so they
// are found with the manually imported data through experiment and rawData and
// there is no protocol to search: the ASCII description field finds the sample
// description of autoflow-generated data and line 1 of imported Beckman files.
int US_SearchRuns::nonGmpFields( void )
{
   return US_AdvancedSearchForm::RunName          |
          US_AdvancedSearchForm::SolutionName     |
          US_AdvancedSearchForm::AsciiDescription |
          US_AdvancedSearchForm::ImportComment    |
          US_AdvancedSearchForm::ImportLabel;
}

US_SearchRuns::Mode US_SearchRuns::mode( void ) const
{
   return rb_gmp->isChecked() ? GMP : NONGMP;
}

void US_SearchRuns::mode_changed( void )
{
   const bool gmp = ( mode() == GMP );

   form->setFields( gmp ? gmpFields() : nonGmpFields() );

   lb_mode_info->setText( gmp
      ? tr( "GMP runs: data generated through the autoflow framework as GMP "
            "runs, ongoing and completed. Every filled-in field must match." )
      : tr( "Non-GMP data: R&D runs (Data Acquisition R&D) and data imported "
            "manually (Import Experimental Data). Completed R&D runs keep no "
            "autoflow record, so they are searched together with the manual "
            "imports. For autoflow-generated data the ASCII description is the "
            "sample description. Every filled-in field must match." ) );

   tw_results->clear();
   tw_results->setRowCount   ( 0 );
   tw_results->setColumnCount( 0 );
   lb_status->clear();

   form->focusFirst();
}

void US_SearchRuns::clear_all( void )
{
   form->clear();
   tw_results->clearContents();
   tw_results->setRowCount( 0 );
   lb_status->clear();
}

void US_SearchRuns::set_headers( const QStringList& headers )
{
   tw_results->setSortingEnabled( false );
   tw_results->clear();
   tw_results->setRowCount   ( 0 );
   tw_results->setColumnCount( headers.size() );
   tw_results->setHorizontalHeaderLabels( headers );
}

void US_SearchRuns::search( void )
{
   if ( ! form->hasInput() )
   {
      QMessageBox::information( this, tr( "Nothing to Search For" ),
         tr( "Please enter text in at least one of the fields." ) );
      return;
   }

   const bool ok = ( mode() == GMP ) ? search_gmp() : search_nongmp();

   if ( ok )
      lb_status->setText( tr( "%1 run(s) found.   Criteria: %2" )
                          .arg( tw_results->rowCount() ).arg( form->summary() ) );
}

// Widen the window, if needed, so that all columns of the results are visible.
// The window only grows, and never beyond 90% of the width of the screen.
void US_SearchRuns::fit_window_to_results( void )
{
   // Measure the columns at their content width: with a stretched last column
   // its width would be the width of the window, not of its contents
   QHeaderView* hh = tw_results->horizontalHeader();
   hh->setStretchLastSection( false );
   tw_results->resizeColumnsToContents();

   int need = tw_results->verticalHeader()->width() + 2 * tw_results->frameWidth();

   for ( int cc = 0; cc < tw_results->columnCount(); cc++ )
      need += tw_results->columnWidth( cc );

   hh->setStretchLastSection( true );

   need += tw_results->verticalScrollBar()->sizeHint().width();

   const int delta = need - tw_results->width();

   if ( delta <= 0 ) return;

   const QRect avail = QGuiApplication::primaryScreen()->availableGeometry();
   const int   maxw  = int( avail.width() * 0.9 );
   const int   neww  = qMin( width() + delta, maxw );

   if ( neww > width() )
   {
      resize( neww, height() );

      // Keep the whole window on the screen
      const QRect fr = frameGeometry();
      if ( fr.right() > avail.right() )
         move( qMax( avail.left(), avail.right() - fr.width() ), y() );
   }
}

// GMP runs: ongoing (autoflow) and completed (autoflowHistory) records
bool US_SearchRuns::search_gmp( void )
{
   US_Passwd pw;
   US_DB2    db( pw.getPasswd() );

   if ( db.lastErrno() != US_DB2::OK )
   {
      QMessageBox::warning( this, tr( "LIMS DB Connection Problem" ),
         tr( "Could not connect to database \n" ) + db.lastError() );
      return false;
   }

   QList< QStringList > rows;

   for ( int history = 0; history <= 1; history++ )
   {
      QStringList q;
      q << "search_autoflow_gmp"
        << QString::number( history )
        << form->value( US_AdvancedSearchForm::RunName )
        << form->value( US_AdvancedSearchForm::SolutionName )
        << form->value( US_AdvancedSearchForm::SampleComment )
        << form->value( US_AdvancedSearchForm::AsciiDescription )
        << form->value( US_AdvancedSearchForm::ImportComment )
        << form->value( US_AdvancedSearchForm::ImportLabel );

      db.query( q );

      if ( db.lastErrno() != US_DB2::OK )
      {
         QMessageBox::warning( this, tr( "Search Failed" ),
            tr( "The database search failed:\n" ) + db.lastError() +
            tr( "\n\nThe stored procedure search_autoflow_gmp may be "
                "missing or outdated; reload us3_autoflow_procs.sql." ) );
         return false;
      }

      while ( db.next() )
      {
         rows << ( QStringList()
            << ( history ? tr( "Completed" ) : tr( "Current" ) )
            << db.value( 0 ).toString()      // ID
            << db.value( 1 ).toString()      // run name
            << db.value( 2 ).toString()      // protocol
            << db.value( 3 ).toString()      // Optima
            << db.value( 4 ).toString()      // created
            << db.value( 5 ).toString() );   // status
      }
   }

   set_headers( QStringList() << tr( "Source" ) << tr( "ID" ) << tr( "Run Name" )
                              << tr( "Protocol" ) << tr( "Optima" )
                              << tr( "Created" ) << tr( "Status" ) );

   tw_results->setRowCount( rows.size() );

   for ( int ii = 0; ii < rows.size(); ii++ )
      for ( int jj = 0; jj < rows[ ii ].size(); jj++ )
      {
         QTableWidgetItem* item = new QTableWidgetItem( rows[ ii ][ jj ] );

         if ( jj == 1 )   // ID: sort numerically
            item->setData( Qt::DisplayRole, rows[ ii ][ jj ].toInt() );

         tw_results->setItem( ii, jj, item );
      }

   tw_results->resizeColumnsToContents();
   tw_results->setSortingEnabled( true );
   fit_window_to_results();
   return true;
}

// Non-GMP data: experiments that are not part of a GMP run
bool US_SearchRuns::search_nongmp( void )
{
   US_Passwd pw;
   US_DB2    db( pw.getPasswd() );

   if ( db.lastErrno() != US_DB2::OK )
   {
      QMessageBox::warning( this, tr( "LIMS DB Connection Problem" ),
         tr( "Could not connect to database \n" ) + db.lastError() );
      return false;
   }

   QStringList q;
   q << "search_runs_manual"
     << form->value( US_AdvancedSearchForm::RunName )
     << form->value( US_AdvancedSearchForm::SolutionName )
     << form->value( US_AdvancedSearchForm::AsciiDescription )
     << form->value( US_AdvancedSearchForm::ImportComment )
     << form->value( US_AdvancedSearchForm::ImportLabel );

   db.query( q );

   if ( db.lastErrno() != US_DB2::OK )
   {
      QMessageBox::warning( this, tr( "Search Failed" ),
         tr( "The database search failed:\n" ) + db.lastError() +
         tr( "\n\nThe stored procedure search_runs_manual may be "
             "missing; reload us3_autoflow_procs.sql." ) );
      return false;
   }

   QList< QStringList > rows;

   while ( db.next() )
   {
      rows << ( QStringList()
         << db.value( 0 ).toString()      // experimentID
         << db.value( 1 ).toString()      // runID
         << db.value( 2 ).toString()      // label
         << db.value( 3 ).toString()      // type
         << db.value( 4 ).toString() );   // date
   }

   set_headers( QStringList() << tr( "Experiment ID" ) << tr( "Run ID" )
                              << tr( "Label" ) << tr( "Type" ) << tr( "Date" ) );

   tw_results->setRowCount( rows.size() );

   for ( int ii = 0; ii < rows.size(); ii++ )
      for ( int jj = 0; jj < rows[ ii ].size(); jj++ )
      {
         QTableWidgetItem* item = new QTableWidgetItem( rows[ ii ][ jj ] );

         if ( jj == 0 )   // experiment ID: sort numerically
            item->setData( Qt::DisplayRole, rows[ ii ][ jj ].toInt() );

         tw_results->setItem( ii, jj, item );
      }

   tw_results->resizeColumnsToContents();
   tw_results->setSortingEnabled( true );
   fit_window_to_results();
   return true;
}
