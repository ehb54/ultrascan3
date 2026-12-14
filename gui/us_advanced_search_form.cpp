//! \file us_advanced_search_form.cpp

#include "us_advanced_search_form.h"
#include "us_gui_settings.h"

US_AdvancedSearchForm::US_AdvancedSearchForm( int fields, QWidget* parent )
   : US_Widgets( false, parent ), shown( 0 )
{
   struct Def { int field; const char* label; const char* key; const char* tip; };
   const Def defs[] =
   {
      { RunName,          "Run name:",
        "Run name",
        "Part of the run name" },
      { SolutionName,     "Solution name:",
        "Solution",
        "Part of the name of a solution used in the run" },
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
      { ImportLabel,      "Run label (entered at import):",
        "Import label",
        "The run label entered in the run import" }
   };

   QGridLayout* grid = new QGridLayout( this );
   grid->setContentsMargins( 0, 0, 0, 0 );
   grid->setSpacing        ( 2 );

   int row = 0;

   for ( const Def& d : defs )
   {
      QLabel*    lb = us_label   ( QObject::tr( d.label ) );
      QLineEdit* le = us_lineedit( "", 0 );
      le->setToolTip( QObject::tr( d.tip ) );
      lb->setBuddy( le );
      connect( le, &QLineEdit::returnPressed,
               this, &US_AdvancedSearchForm::returnPressed );

      grid->addWidget( lb, row,   0 );
      grid->addWidget( le, row++, 1 );

      rows << Row{ d.field, QObject::tr( d.key ), lb, le };
   }

   grid->setColumnStretch( 1, 1 );

   setFields( fields );
}

void US_AdvancedSearchForm::setFields( int fields )
{
   shown = fields & AllFields;

   for ( const Row& r : rows )
   {
      const bool vis = ( shown & r.field ) != 0;
      r.label->setVisible( vis );
      r.edit ->setVisible( vis );

      if ( ! vis ) r.edit->clear();   // never search on a hidden field
   }
}

QString US_AdvancedSearchForm::value( int field ) const
{
   for ( const Row& r : rows )
      if ( r.field == field  &&  ( shown & field ) )
         return r.edit->text().trimmed();

   return QString();
}

bool US_AdvancedSearchForm::hasInput( void ) const
{
   for ( const Row& r : rows )
      if ( ( shown & r.field )  &&  ! r.edit->text().trimmed().isEmpty() )
         return true;

   return false;
}

QString US_AdvancedSearchForm::summary( void ) const
{
   QStringList used;

   for ( const Row& r : rows )
      if ( ( shown & r.field )  &&  ! r.edit->text().trimmed().isEmpty() )
         used << QString( "%1: \"%2\"" ).arg( r.key, r.edit->text().trimmed() );

   return used.join( "; " );
}

void US_AdvancedSearchForm::clear( void )
{
   for ( const Row& r : rows ) r.edit->clear();

   focusFirst();
}

void US_AdvancedSearchForm::focusFirst( void )
{
   for ( const Row& r : rows )
      if ( shown & r.field )
      {
         r.edit->setFocus();
         return;
      }
}
