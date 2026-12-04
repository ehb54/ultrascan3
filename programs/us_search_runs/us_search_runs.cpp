//! \file us_search_runs.cpp

#include "us_search_runs.h"
#include "us_gui_settings.h"
#include "us_passwd.h"
#include "us_db2.h"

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

   rb_gmp    = new QRadioButton( tr( "GMP runs" ),                                   this );
   rb_nongmp = new QRadioButton( tr( "Non-GMP data (R&D and manually imported)" ),   this );
   rb_gmp->setChecked( true );

   modeRow->addWidget( rb_gmp );
   modeRow->addWidget( rb_nongmp );
   modeRow->addStretch( 1 );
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
   return true;
}
