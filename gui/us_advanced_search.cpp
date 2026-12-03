//! \file us_advanced_search.cpp

#include "us_advanced_search.h"
#include "us_gui_settings.h"
#include "us_passwd.h"
#include "us_db2.h"

US_AdvancedSearch::US_AdvancedSearch( int fields, QWidget* parent, Scope scope_in )
   : US_WidgetsDialog( parent, Qt::WindowFlags() ), scope( scope_in )
{
   setWindowTitle( scope == Completed ? tr( "Advanced Search for Completed GMP Runs" )
                                       : tr( "Advanced Search for GMP Runs" ) );
   setPalette    ( US_GuiSettings::frameColor() );
   setMinimumWidth( 520 );

   QVBoxLayout* main = new QVBoxLayout( this );
   main->setContentsMargins( 2, 2, 2, 2 );
   main->setSpacing        ( 2 );

   main->addWidget( us_banner( scope == Completed ? tr( "Find completed GMP runs matching all of the following" )
                                                  : tr( "Find GMP runs matching all of the following" ) ) );

   QLabel* lb_info = us_label(
      tr( "Fill in one or more fields; empty fields are ignored. "
          "A run is found only if it matches every field you filled in "
          "(case-insensitive, partial text is enough)." ), -1 );
   lb_info->setWordWrap( true );
   main->addWidget( lb_info );

   form = new US_AdvancedSearchForm( fields, this );
   main->addWidget( form );

   QHBoxLayout* buttons = new QHBoxLayout;
   QPushButton* pb_clear  = us_pushbutton( tr( "Clear Fields" ) );
   QPushButton* pb_cancel = us_pushbutton( tr( "Cancel" ) );
   QPushButton* pb_search = us_pushbutton( tr( "Search" ) );
   pb_search->setDefault( true );

   buttons->addWidget( pb_clear  );
   buttons->addWidget( pb_cancel );
   buttons->addWidget( pb_search );
   main->addLayout( buttons );

   // Enter in a field runs the search through the default button (Search);
   // do not also connect returnPressed, or the search would run twice
   connect( pb_clear,  &QPushButton::clicked, form, &US_AdvancedSearchForm::clear );
   connect( pb_cancel, &QPushButton::clicked, this, &QDialog::reject );
   connect( pb_search, &QPushButton::clicked, this, &US_AdvancedSearch::search );

   form->focusFirst();
}

// Run the search in the database; accept the dialog when something matched
void US_AdvancedSearch::search( void )
{
   if ( ! form->hasInput() )
   {
      QMessageBox::information( this, tr( "Nothing to Search For" ),
         tr( "Please enter text in at least one of the fields." ) );
      return;
   }

   QString used = form->summary();

   US_Passwd pw;
   US_DB2    db( pw.getPasswd() );

   if ( db.lastErrno() != US_DB2::OK )
   {
      QMessageBox::warning( this, tr( "LIMS DB Connection Problem" ),
         tr( "Could not connect to database \n" ) + db.lastError() );
      return;
   }

   QSet< QString > names;
   QList< int >    idsAutoflow;
   QList< int >    idsHistory;

   // Search the current GMP runs (0) and/or the completed GMP runs (1, the
   // autoflowHistory table), depending on the scope
   const int first = ( scope == Completed ) ? 1 : 0;
   const int last  = ( scope == Current   ) ? 0 : 1;

   for ( int history = first; history <= last; history++ )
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
                "missing; reload us3_autoflow_procs.sql." ) );
         return;
      }

      while ( db.next() )
      {
         ( history ? idsHistory : idsAutoflow ) << db.value( 0 ).toInt();
         names << db.value( 1 ).toString();
      }
   }

   if ( names.isEmpty() )
   {
      QMessageBox::information( this, tr( "No Matching Runs" ),
         ( scope == Completed ? tr( "No completed GMP run matches all of the criteria:\n" )
                                                 : tr( "No GMP run matches all of the criteria:\n" ) ) + used.replace( "; ", "\n" ) );
      return;
   }

   run_names    = names;
   ids_autoflow = idsAutoflow;
   ids_history  = idsHistory;
   summary      = form->summary();

   accept();
}
