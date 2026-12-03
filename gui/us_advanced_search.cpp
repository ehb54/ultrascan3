//! \file us_advanced_search.cpp

#include "us_advanced_search.h"
#include "us_gui_settings.h"
#include "us_passwd.h"
#include "us_db2.h"

US_AdvancedSearch::US_AdvancedSearch( int fields, QWidget* parent )
   : US_WidgetsDialog( parent, Qt::WindowFlags() )
{
   setWindowTitle( tr( "Advanced Search for GMP Runs" ) );
   setPalette    ( US_GuiSettings::frameColor() );
   setMinimumWidth( 520 );

   QVBoxLayout* main = new QVBoxLayout( this );
   main->setContentsMargins( 2, 2, 2, 2 );
   main->setSpacing        ( 2 );

   main->addWidget( us_banner( tr( "Find GMP runs matching all of the following" ) ) );

   QLabel* lb_info = us_label(
      tr( "Fill in one or more fields; empty fields are ignored. "
          "A run is found only if it matches every field you filled in "
          "(case-insensitive, partial text is enough)." ), -1 );
   lb_info->setWordWrap( true );
   main->addWidget( lb_info );

   struct Def { int field; const char* label; const char* key; const char* tip; };
   const Def defs[] =
   {
      { RunName,          "Run name:",
        "Run name",
        "Part of the run name of the GMP run" },
      { SolutionName,     "Solution name:",
        "Solution",
        "Part of the name of a solution used in the run protocol" },
      { SampleComment,    "Sample description (solution comment):",
        "Sample description",
        "The sample description entered in the GMP experiment module, "
        "beneath the solution info of a cell/channel" },
      { AsciiDescription, "Beckman ASCII file description (line 1):",
        "ASCII description",
        "The text in line 1 of the Beckman ASCII files, as imported" },
      { ImportComment,    "Run import comments:",
        "Import comments",
        "The Comments entered in the run import" },
      { ImportLabel,      "Run import label:",
        "Import label",
        "The run label entered in the run import" }
   };

   QGridLayout* grid = new QGridLayout;
   int row = 0;

   for ( const Def& d : defs )
   {
      if ( ( fields & d.field ) == 0 ) continue;

      QLabel*    lb = us_label   ( tr( d.label ) );
      QLineEdit* le = us_lineedit( "", 0 );
      le->setAccessibleName( tr( d.key ) );
      le->setToolTip       ( tr( d.tip ) );
      lb->setBuddy( le );
      connect( le, &QLineEdit::returnPressed, this, &US_AdvancedSearch::search );

      grid->addWidget( lb, row,   0 );
      grid->addWidget( le, row++, 1 );

      criteria << Criterion{ d.field, tr( d.key ), le };
   }

   grid->setColumnStretch( 1, 1 );
   main->addLayout( grid );

   QHBoxLayout* buttons = new QHBoxLayout;
   QPushButton* pb_clear  = us_pushbutton( tr( "Clear Fields" ) );
   QPushButton* pb_cancel = us_pushbutton( tr( "Cancel" ) );
   QPushButton* pb_search = us_pushbutton( tr( "Search" ) );
   pb_search->setDefault( true );

   buttons->addWidget( pb_clear  );
   buttons->addWidget( pb_cancel );
   buttons->addWidget( pb_search );
   main->addLayout( buttons );

   connect( pb_clear,  &QPushButton::clicked, this, &US_AdvancedSearch::clear_fields );
   connect( pb_cancel, &QPushButton::clicked, this, &QDialog::reject );
   connect( pb_search, &QPushButton::clicked, this, &US_AdvancedSearch::search );

   if ( ! criteria.isEmpty() ) criteria.first().le->setFocus();
}

// Trimmed text of the line edit for a field ("" if the field is not shown)
QString US_AdvancedSearch::value_of( int field ) const
{
   for ( const Criterion& c : criteria )
      if ( c.field == field ) return c.le->text().trimmed();

   return QString();
}

void US_AdvancedSearch::clear_fields( void )
{
   for ( const Criterion& c : criteria ) c.le->clear();

   if ( ! criteria.isEmpty() ) criteria.first().le->setFocus();
}

// Run the search in the database; accept the dialog when something matched
void US_AdvancedSearch::search( void )
{
   QStringList used;
   for ( const Criterion& c : criteria )
      if ( ! c.le->text().trimmed().isEmpty() )
         used << QString( "%1: \"%2\"" ).arg( c.key, c.le->text().trimmed() );

   if ( used.isEmpty() )
   {
      QMessageBox::information( this, tr( "Nothing to Search For" ),
         tr( "Please enter text in at least one of the fields." ) );
      return;
   }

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

   // Search the current GMP runs (0) and the history of GMP runs (1)
   for ( int history = 0; history <= 1; history++ )
   {
      QStringList q;
      q << "search_autoflow_gmp"
        << QString::number( history )
        << value_of( RunName )
        << value_of( SolutionName )
        << value_of( SampleComment )
        << value_of( AsciiDescription )
        << value_of( ImportComment )
        << value_of( ImportLabel );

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
         tr( "No GMP run matches all of the criteria:\n" ) + used.join( "\n" ) );
      return;
   }

   run_names    = names;
   ids_autoflow = idsAutoflow;
   ids_history  = idsHistory;
   summary      = used.join( "; " );

   accept();
}
