#include "us_db_provider.h"
#include <QApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QPdfWriter>
#include <QPrinter>
#include <QProgressDialog>
#include <QScopedPointer>


#include "us_constants.h"
#include "us_esigner_gmp.h"
#include "us_gmp_esign_save.h"
#include "us_gui_settings.h"
#include "us_gui_util.h"
#include "us_math2.h"
#include "us_protocol_util.h"
#include "us_run_protocol.h"
#include "us_settings.h"
#include "us_solution_vals.h"

#define MIN_NTC 25

//////////////////////////////////////////////////////////////////////////////////////
// File-local helpers: all JSON stored in autoflowGMPReportEsign is generated with
// QJsonObject / QJsonArray / QJsonDocument (never by gluing strings together), so that
// quoting/escaping is always correct and the output is always valid JSON.
//
// NOTE: QJsonObject keeps its keys sorted, so e.g. eSignStatusJson is now written as
//       {"signed":[...],"to_sign":[...]}. Readers use QJsonDocument and look keys up by
//       name, so key order is irrelevant.
//////////////////////////////////////////////////////////////////////////////////////
namespace
{
//serialize (compact, one line) -- the form stored in the DB
QString jsonToString( const QJsonObject& obj )
{
   return QString::fromUtf8( QJsonDocument( obj ).toJson( QJsonDocument::Compact ) );
}
QString jsonToString( const QJsonArray& arr )
{
   return QString::fromUtf8( QJsonDocument( arr ).toJson( QJsonDocument::Compact ) );
}

//names: trimmed, no blanks, no duplicates, original order kept
QStringList cleanNames( const QStringList& in )
{
   QStringList out;
   for ( const QString& n : in )
   {
      QString name = n.trimmed();
      if ( !name.isEmpty() && !out.contains( name ) )
      {
         out << name;
      }
   }
   return out;
}

//one party per line (text of a QTextEdit) -> clean list of names
QStringList namesFromLines( const QString& text )
{
   return cleanNames( text.split( "\n" ) );
}

//append names that are not in the list yet
void appendUnique( QStringList& list, const QStringList& add )
{
   for ( const QString& n : add )
   {
      if ( !list.contains( n ) )
      {
         list << n;
      }
   }
}

QJsonArray namesToJsonArray( const QStringList& names )
{
   QJsonArray arr;
   for ( const QString& n : names )
   {
      arr.append( n );
   }
   return arr;
}

//"12. Savelyev, Alexey"
QString personLabel( int u_ID, const QString& u_fname, const QString& u_lname )
{
   return QString::number( u_ID ) + ". " + u_lname + ", " + u_fname;
}

//{"to_sign":[...], "signed":[...]}  -- eSignStatusJson
QString buildEsignStatusJson( const QStringList& to_sign, const QJsonArray& esigned )
{
   QJsonObject obj;
   obj["to_sign"] = namesToJsonArray( to_sign );
   obj["signed"]  = esigned;
   return jsonToString( obj );
}

//{"Person":..., "timeDate":..., "Comment":...}  -- one entry of createUpdateLogJson
QJsonObject buildLogEntry( const QString& person, const QString& timeDate, const QString& comment )
{
   QJsonObject entry;
   entry["Person"]   = person;
   entry["timeDate"] = timeDate;
   entry["Comment"]  = comment;
   return entry;
}

//Decision (APPROVE | REJECT) recorded in eSignStatusJson for a party who already eSigned;
//empty if the party has not signed, or no decision was recorded
QString decisionOf( const QString& name, const QString& eSignStatusJson )
{
   QJsonObject obj = QJsonDocument::fromJson( eSignStatusJson.toUtf8() ).object();
   for ( const QJsonValue& v : obj.value( "signed" ).toArray() )
   {
      QJsonObject signee = v.toObject();
      if ( signee.contains( name ) )
      {
         return signee.value( name ).toObject().value( "Decision" ).toString().trimmed();
      }
   }
   return QString();
}

//rich text for a party who eSigned: "SIGNED: APPROVE" (APPROVE green, REJECT red);
//plain text of it, e.g. "(SIGNED: APPROVE)", is parsed back by mergeRole()
QString signedLabelHtml( const QString& decision )
{
   QString html = "(<font color=\"Red\"><b>SIGNED</b></font>";
   if ( !decision.isEmpty() )
   {
      QString col = ( decision.toUpper() == "APPROVE" ) ? "DarkGreen" : "Red";
      html += ": <font color=\"" + col + "\"><b>" + decision + "</b></font>";
   }
   return html + ")";
}

//Result of merging one role (operators | reviewers | approvers) for stand-alone reassign
struct RoleMerge
{
      QStringList names;   //all parties of the role, to be stored in the role's JSON list
      QStringList to_sign; //those who still have to eSign
      QString     html;    //text for the "Assigned ..." box
};

//  existing_ora : current text of the "Assigned ..." box, one party per line, each ending
//                 in "(SIGNED: APPROVE|REJECT)", "(SIGNED)" or "(NOT SIGNED)"
//  new_ora      : text of the "... to Assign" box (one party per line), OR the red
//                 "cannot be reassigned" message when the role is locked
//
//  Rules, applied per role:
//   - parties who ALREADY eSigned are always kept (cannot be reassigned);
//   - if the role is locked (all signed) -> nothing else is added;
//   - if new parties were specified      -> they REPLACE the not-yet-signed parties;
//   - if nothing was specified           -> not-yet-signed parties are KEPT as they are.
RoleMerge mergeRole( const QString& existing_ora, const QString& new_ora )
{
   RoleMerge              r;

   QStringList            signed_names, unsigned_names;
   QMap<QString, QString> signed_decision;
   QStringList            existing_lines = existing_ora.split( "\n" );
   existing_lines.removeAll( QString( "" ) );
   for ( const QString& line : existing_lines )
   {
      QString name = line.split( "(" )[0].trimmed();
      if ( name.isEmpty() )
      {
         continue;
      }

      if ( line.contains( "NOT SIGNED" ) )
      {
         unsigned_names << name;
      }
      else
      {
         signed_names << name;
         //line looks like "12. Name(SIGNED: APPROVE)" or "12. Name(SIGNED)"
         if ( line.contains( "SIGNED:" ) )
         {
            signed_decision[name] = line.section( "SIGNED:", 1 ).remove( ")" ).trimmed();
         }
      }
   }

   //Already eSigned: always kept
   for ( const QString& n : signed_names )
   {
      r.names << n;
      r.html += n + signedLabelHtml( signed_decision.value( n ) ) + "<br>";
   }

   //Locked role (all eSigned): nothing more to add
   if ( new_ora.contains( "cannot be reassigned" ) )
   {
      return r;
   }

   //Parties requested for this role (no blanks, no duplicates, none already signed)
   QStringList requested = namesFromLines( new_ora );
   bool        specified = !requested.isEmpty();
   QStringList new_names;
   for ( const QString& n : requested )
   {
      if ( !signed_names.contains( n ) )
      {
         new_names << n;
      }
   }

   //Nothing specified -> keep the not-yet-signed parties as they are
   QStringList to_add = specified ? new_names : unsigned_names;

   for ( const QString& n : to_add )
   {
      r.names << n;
      r.to_sign << n;
      r.html += n + "(<font color=\"Blue\"><b>NOT SIGNED</b></font>)<br>";
   }

   return r;
}

//names out of the text of an "Assigned ..." box: "12. Name(SIGNED: APPROVE)\n13. Name(NOT SIGNED)" -> 12. Name, 13. Name
QStringList namesFromAssignedText( const QString& text )
{
   QStringList names;
   for ( const QString& line : text.split( "\n" ) )
   {
      names << line.split( "(" )[0];
   }
   return cleanNames( names );
}

//same parties, regardless of the order?
bool sameParties( const QStringList& a, const QStringList& b )
{
   if ( a.size() != b.size() )
   {
      return false;
   }
   for ( const QString& n : a )
   {
      if ( !b.contains( n ) )
      {
         return false;
      }
   }
   return true;
}

//rich text describing what changes in one role: who is removed, who is added, who stays.
//Empty string if the role does not change.
QString describeRoleChange( const QString& title, const QStringList& old_names, const QStringList& new_names )
{
   if ( sameParties( old_names, new_names ) )
   {
      return QString();
   }

   QString html = "<b>" + title.toHtmlEscaped() + ":</b><br>";
   for ( const QString& n : old_names )
   {
      if ( !new_names.contains( n ) )
      {
         html += "&nbsp;&nbsp;<font color='red'>Removed:</font> " + n.toHtmlEscaped() + "<br>";
      }
   }
   for ( const QString& n : new_names )
   {
      if ( !old_names.contains( n ) )
      {
         html += "&nbsp;&nbsp;<font color='darkgreen'>Added:</font> <b>" + n.toHtmlEscaped() + "</b><br>";
      }
   }
   for ( const QString& n : new_names )
   {
      if ( old_names.contains( n ) )
      {
         html += "&nbsp;&nbsp;<font color='gray'>Kept: " + n.toHtmlEscaped() + "</font><br>";
      }
   }
   return html + "<br>";
}

//person id: "12. Savelyev, Alexey" -> "12"   (a person is identified by the ID, not by the spelling)
QString personId( const QString& name )
{
   return name.section( ".", 0, 0 ).trimmed();
}

//names from a stored JSON array text, e.g. ["12. Savelyev, Alexey","101. Brookes, Emre"]
QStringList namesFromJsonList( const QString& jsonArrayText )
{
   QStringList out;
   for ( const QJsonValue& v : QJsonDocument::fromJson( jsonArrayText.toUtf8() ).array() )
   {
      out << v.toString();
   }
   return cleanNames( out );
}

//A person can hold only ONE role (operator | reviewer | approver).
//Returns those who appear in more than one of the given role lists.
QStringList duplicatePersons( const QList<QStringList>& roles )
{
   QStringList dups, seen;
   for ( const QStringList& role : roles )
   {
      QStringList in_role; //count a person once per role
      for ( const QString& n : role )
      {
         if ( !in_role.contains( personId( n ) ) )
         {
            in_role << personId( n );
         }
      }

      for ( int i = 0; i < in_role.size(); ++i )
      {
         if ( seen.contains( in_role[i] ) )
         {
            for ( const QString& n : role )
            {
               if ( personId( n ) == in_role[i] && !dups.contains( n ) )
               {
                  dups << n;
               }
            }
         }
         else
         {
            seen << in_role[i];
         }
      }
   }
   return dups;
}

//Is "person" (about to be added to role thisRole: 0=operator, 1=reviewer, 2=approver) already
//holding another role? Returns that role's name, or an empty string.
//  ex : text of the three "Assigned ..." boxes;  to : text of the three "... to Assign" boxes.
//  sa : stand-alone reassign: a role's final members are the parties who already signed plus
//       either the new ones (if any were specified) or the unsigned ones as they are;
//       otherwise a role's members are just what is in its "to Assign" box.
QString roleHeldElsewhere( const QString& person, int thisRole, bool sa, const QStringList& ex, const QStringList& to )
{
   static const char* roleName[3] = { "operator", "reviewer", "approver" };
   for ( int r = 0; r < 3; ++r )
   {
      if ( r == thisRole )
      {
         continue;
      }

      QStringList members = sa ? mergeRole( ex[r], to[r] ).names : namesFromLines( to[r] );
      for ( const QString& m : members )
      {
         if ( personId( m ) == personId( person ) )
         {
            return QString( roleName[r] );
         }
      }
   }
   return QString();
}
}

// Constructor
US_eSignaturesGMP::US_eSignaturesGMP() : US_Widgets()
{
  auto_mode  = false;
  auto_separate_status = false;
  assign_revs_sep = false;
  reassign_revs_sep = false;
  
  setWindowTitle( tr( "GMP e-Signatures"));
  //setPalette( US_GuiSettings::frameColor() );
  setPalette( US_GuiSettings::normalColor() );

  //main V-layout
  QVBoxLayout* mainLayout     = new QVBoxLayout( this );
  mainLayout->setSpacing        ( 2 );
  mainLayout->setContentsMargins( 2, 2, 2, 2 );

  //for setting global reviewers: people, permits
  QGridLayout* revGlobalGrid  = new QGridLayout();
  revGlobalGrid->setSpacing     ( 2 );
  revGlobalGrid->setContentsMargins( 2, 2, 2, 2 );

  QLabel* bn_revGlobal     = us_banner( tr( "Assign Global Reviewers from the List of Investigators:" ), 1 );
  QFontMetrics m (bn_revGlobal -> font()) ;
  int RowHeight = m.lineSpacing() ;
  bn_revGlobal -> setFixedHeight  (1.5 * RowHeight);

  lb_inv_search     = us_label( tr( "Investigator Search:" ) );
  le_inv_search     = us_lineedit();
  lw_inv_list       = us_listwidget();
  lw_inv_list       ->setSelectionMode( QAbstractItemView::ExtendedSelection );
  
  QLabel* lb_inv_smry     = us_label( tr( "Investigator Information:" ), 1 );
  te_inv_smry      = us_textedit();
  te_inv_smry      ->setTextColor( Qt::blue );
  te_inv_smry      ->setFont( QFont( US_Widgets::fixedFont().family(),
				     US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_inv_smry, true );
  
  lb_grev_search     = us_label( tr( "Global Reviewer Search:" ) );
  le_grev_search     = us_lineedit();
  lw_grev_list       = us_listwidget();
  lw_grev_list       ->setSelectionMode( QAbstractItemView::ExtendedSelection );
  
  QLabel* lb_grev_smry     = us_label( tr( "Reviewer Information:" ), 1 );
  te_grev_smry      = us_textedit();
  te_grev_smry      ->setTextColor( Qt::blue );
  te_grev_smry      ->setFont( QFont( US_Widgets::fixedFont().family(),
				      US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_grev_smry, true );
  
  lb_gappr_search     = us_label( tr( "Global Approver Search:" ) );
  le_gappr_search     = us_lineedit();
  lw_gappr_list       = us_listwidget();
  lw_gappr_list       ->setSelectionMode( QAbstractItemView::ExtendedSelection );
  
  QLabel* lb_gappr_smry     = us_label( tr( "Approver Information:" ), 1 );
  te_gappr_smry      = us_textedit();
  te_gappr_smry      ->setTextColor( Qt::blue );
  te_gappr_smry      ->setFont( QFont( US_Widgets::fixedFont().family(),
				       US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_gappr_smry, true );

  pb_set_global_rev    = us_pushbutton( tr( "Set Inv. as Global Reviewer" ) );
  pb_set_global_appr   = us_pushbutton( tr( "Set Inv. as Global Approver" ) );
  pb_unset_global_rev  = us_pushbutton( tr( "Remove from List of Reviewers" ) );
  pb_unset_global_appr = us_pushbutton( tr( "Remove from List of Approvers" ) );
  
  pb_set_global_rev   ->setEnabled( false );
  pb_unset_global_rev ->setEnabled( false );
  pb_set_global_appr  ->setEnabled( false );
  pb_unset_global_appr->setEnabled( false );

  int row = 0;
  revGlobalGrid -> addWidget( bn_revGlobal,             row++,    0, 1,  30 );

  //Inv.
  revGlobalGrid -> addWidget( lb_inv_search,   row,      0, 1,  2  );
  revGlobalGrid -> addWidget( le_inv_search,   row,      2, 1,  3  );
  revGlobalGrid -> addWidget( lb_inv_smry,     row,      5, 1,  5  );

  //G.Rev.
  revGlobalGrid -> addWidget( lb_grev_search,  row,      10, 1, 2  );
  revGlobalGrid -> addWidget( le_grev_search,  row,      12, 1, 3  );
  revGlobalGrid -> addWidget( lb_grev_smry,    row,      15, 1, 5  );

  //G.Appr.
  revGlobalGrid -> addWidget( lb_gappr_search,  row,      20, 1, 2  );
  revGlobalGrid -> addWidget( le_gappr_search,  row,      22, 1, 3  );
  revGlobalGrid -> addWidget( lb_gappr_smry,    row++,    25, 1, 5  );
  
  revGlobalGrid -> addWidget( lw_inv_list,     row,      0,  3,  5  );
  revGlobalGrid -> addWidget( te_inv_smry,     row,      5,  3,  5  );
  revGlobalGrid -> addWidget( lw_grev_list,    row,      10, 3,  5  );
  revGlobalGrid -> addWidget( te_grev_smry,    row,      15, 3,  5  );
  revGlobalGrid -> addWidget( lw_gappr_list,   row,      20, 3,  5  );
  revGlobalGrid -> addWidget( te_gappr_smry,   row++,    25, 3,  5  );
  
  row += 5;
  revGlobalGrid -> addWidget( pb_set_global_rev,       row,       0,  1,  5  );
  revGlobalGrid -> addWidget( pb_set_global_appr,      row,       5,  1,  5  );
  revGlobalGrid -> addWidget( pb_unset_global_rev,     row,       10, 1,  10  );
  revGlobalGrid -> addWidget( pb_unset_global_appr,    row++,     20, 1,  10  );
  

  connect( le_inv_search, &QLineEdit::textChanged, 
	   this, &US_eSignaturesGMP::limit_inv_names );
  connect( lw_inv_list, &QListWidget::itemClicked, 
	   this, &US_eSignaturesGMP::get_inv_data );

  connect( le_grev_search, &QLineEdit::textChanged, 
	   this, &US_eSignaturesGMP::limit_grev_names );
  connect( lw_grev_list, &QListWidget::itemClicked, 
	   this, &US_eSignaturesGMP::get_grev_data );

  connect( le_gappr_search, &QLineEdit::textChanged, 
	   this, &US_eSignaturesGMP::limit_gappr_names );
  connect( lw_gappr_list, &QListWidget::itemClicked, 
	   this, &US_eSignaturesGMP::get_gappr_data );

  connect( pb_set_global_rev,    &QAbstractButton::clicked, this, &US_eSignaturesGMP::set_greviewer );
  connect( pb_unset_global_rev,  &QAbstractButton::clicked, this, &US_eSignaturesGMP::unset_greviewer );
  connect( pb_set_global_appr,   &QAbstractButton::clicked, this, &US_eSignaturesGMP::set_gappr );
  connect( pb_unset_global_appr, &QAbstractButton::clicked, this, &US_eSignaturesGMP::unset_gappr );
   
  //for setting oper, revs. for selected GMP Run
  QGridLayout*  revOperGMPRunGrid  = new QGridLayout();
  revOperGMPRunGrid->setSpacing     ( 2 );
  revOperGMPRunGrid->setContentsMargins( 1, 1, 1, 1 );

  QLabel* bn_revOperGMP     = us_banner( tr( "Assign Operator and Reviewer(s) for GMP Run:" ), 1 );
  bn_revOperGMP -> setFixedHeight  (1.5 * RowHeight);

  pb_selRun_operRev_set = us_pushbutton( tr( "Select GMP Run" ) );
  pb_set_operRev        = us_pushbutton( tr( "Assign/Change Operators and Reviewers" ) );
  pb_set_operRev -> setEnabled( false );

  pb_add_oper      = us_pushbutton( tr( "Add" ) );
  pb_add_oper       -> setEnabled( false );
  pb_remove_oper   = us_pushbutton( tr( "Remove Last" ) );
  pb_remove_oper   -> setEnabled( false );
  pb_add_rev       = us_pushbutton( tr( "Add" ) );
  pb_remove_rev    = us_pushbutton( tr( "Remove Last" ) );
  pb_add_appr      = us_pushbutton( tr( "Add" ) );
  pb_remove_appr   = us_pushbutton( tr( "Remove Last" ) );
  
  QLabel* lb_run_name       = us_label( "Run Name:" );
  QLabel* lb_optima_name    = us_label( "Optima:" );
  QLabel* lb_operator_names = us_label( "Assigned Operators:" );
  QLabel* lb_reviewer_names = us_label( "Assigned Reviewers:" );
  QLabel* lb_appr_names     = us_label( "Assigned Approvers:" );

  QLabel* lb_choose_oper      = us_label( "Choose Operator:" );
  QLabel* lb_choose_rev       = us_label( "Choose Reviewer:" );
  QLabel* lb_choose_appr      = us_label( "Choose Approver:" );
  QLabel* lb_opers_to_assign  = us_label( "Operators to Assign:" );
  QLabel* lb_revs_to_assign   = us_label( "Reviewers to Assign:" );
  QLabel* lb_apprs_to_assign  = us_label( "Approvers to Assign:" );
  
  le_run_name       = us_lineedit( tr(""), 0, true );
  le_run_name->setAccessibleName( tr( "Run Name" ) );
  lb_run_name->setBuddy( le_run_name );
  le_optima_name    = us_lineedit( tr(""), 0, true );
  le_optima_name->setAccessibleName( tr( "Optima" ) );
  lb_optima_name->setBuddy( le_optima_name );


  te_operator_names    = us_textedit();
  te_operator_names->setAccessibleName( tr( "Assigned Operators" ) );
  //te_operator_names    ->setTextColor( Qt::blue );
  te_operator_names    -> setFixedHeight  ( RowHeight * 2 );
  te_operator_names    ->setFont( QFont( US_Widgets::fixedFont().family(),
					 US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_operator_names, true );

  te_reviewer_names    = us_textedit();
  te_reviewer_names->setAccessibleName( tr( "Assigned Reviewers" ) );
  //te_reviewer_names    ->setTextColor( Qt::blue );
  te_reviewer_names    -> setFixedHeight  ( RowHeight * 3 );
  te_reviewer_names    ->setFont( QFont( US_Widgets::fixedFont().family(),
					 US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_reviewer_names, true );


  te_appr_names    = us_textedit();
  te_appr_names->setAccessibleName( tr( "Assigned Approvers" ) );
  //te_appr_names    ->setTextColor( Qt::blue );
  te_appr_names    -> setFixedHeight  ( RowHeight * 3 );
  te_appr_names    ->setFont( QFont( US_Widgets::fixedFont().family(),
					 US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_appr_names, true );


  te_opers_to_assign    = us_textedit();
  te_opers_to_assign->setAccessibleName( tr( "Operators to Assign" ) );
  //te_opers_to_assign    ->setTextColor( Qt::blue );
  te_opers_to_assign    -> setFixedHeight  ( RowHeight * 2 );
  te_opers_to_assign    ->setFont( QFont( US_Widgets::fixedFont().family(),
					 US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_opers_to_assign, true );

  te_revs_to_assign    = us_textedit();
  te_revs_to_assign->setAccessibleName( tr( "Reviewers to Assign" ) );
  //te_revs_to_assign    ->setTextColor( Qt::blue );
  te_revs_to_assign    -> setFixedHeight  ( RowHeight * 3 );
  te_revs_to_assign    ->setFont( QFont( US_Widgets::fixedFont().family(),
					 US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_revs_to_assign, true );

  te_apprs_to_assign    = us_textedit();
  te_apprs_to_assign->setAccessibleName( tr( "Approvers to Assign" ) );
  //te_apprs_to_assign    ->setTextColor( Qt::blue );
  te_apprs_to_assign    -> setFixedHeight  ( RowHeight * 3 );
  te_apprs_to_assign    ->setFont( QFont( US_Widgets::fixedFont().family(),
					 US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_apprs_to_assign, true );
  
  
  cb_choose_operator   = new QComboBox( this );
  cb_choose_operator->setAccessibleName( tr( "Choose Operator" ) );
  cb_choose_rev        = new QComboBox( this );
  cb_choose_rev->setAccessibleName( tr( "Choose Reviewer" ) );
  cb_choose_appr       = new QComboBox( this );
  cb_choose_appr->setAccessibleName( tr( "Choose Approver" ) );

  row = 0;
  revOperGMPRunGrid -> addWidget( bn_revOperGMP,          row++,    0,  1,  14 );

  //1
  revOperGMPRunGrid -> addWidget( pb_selRun_operRev_set,  row,      0,  1,  6 );
  revOperGMPRunGrid -> addWidget( lb_choose_oper,         row,      7,  1,  2 );
  revOperGMPRunGrid -> addWidget( cb_choose_operator,     row,      9,  1,  3 );
  revOperGMPRunGrid -> addWidget( pb_add_oper,            row++,    12, 1,  2 );

  //2
  revOperGMPRunGrid -> addWidget( lb_run_name,            row,      0,  1,  2 );
  revOperGMPRunGrid -> addWidget( le_run_name,            row,      2,  1,  4 );
  revOperGMPRunGrid -> addWidget( lb_choose_rev,          row,      7,  1,  2 );
  revOperGMPRunGrid -> addWidget( cb_choose_rev,          row,      9,  1,  3 );
  revOperGMPRunGrid -> addWidget( pb_add_rev,             row++,    12, 1,  2 );
 
  //3
  revOperGMPRunGrid -> addWidget( lb_optima_name,         row,      0,  1,  2 );
  revOperGMPRunGrid -> addWidget( le_optima_name,         row,      2,  1,  4 );
  revOperGMPRunGrid -> addWidget( lb_choose_appr,         row,      7,  1,  2 );
  revOperGMPRunGrid -> addWidget( cb_choose_appr,         row,      9,  1,  3 );
  revOperGMPRunGrid -> addWidget( pb_add_appr,            row++,    12, 1,  2 );

  //4
  revOperGMPRunGrid -> addWidget( lb_operator_names,      row,      0, 1,  2 );
  revOperGMPRunGrid -> addWidget( te_operator_names,      row,      2, 1,  4 );
  revOperGMPRunGrid -> addWidget( lb_opers_to_assign,     row,      7,  1,  2 );
  revOperGMPRunGrid -> addWidget( te_opers_to_assign,     row,      9,  1,  3 );
  revOperGMPRunGrid -> addWidget( pb_remove_oper,         row++,    12, 1,  2 );

  //5
  revOperGMPRunGrid -> addWidget( lb_reviewer_names,      row,      0,  1,  2 );
  revOperGMPRunGrid -> addWidget( te_reviewer_names,      row,      2,  1,  4 );
  revOperGMPRunGrid -> addWidget( lb_revs_to_assign,      row,      7,  1,  2 );
  revOperGMPRunGrid -> addWidget( te_revs_to_assign,      row,      9,  1,  3 );
  revOperGMPRunGrid -> addWidget( pb_remove_rev,          row++,    12, 1,  2 );

  //6
  revOperGMPRunGrid -> addWidget( lb_appr_names,          row,      0,  1,  2 );
  revOperGMPRunGrid -> addWidget( te_appr_names,          row,      2,  1,  4 );
  revOperGMPRunGrid -> addWidget( lb_apprs_to_assign,     row,      7,  1,  2 );
  revOperGMPRunGrid -> addWidget( te_apprs_to_assign,     row,      9,  1,  3 );
  revOperGMPRunGrid -> addWidget( pb_remove_appr,         row++,    12, 1,  2 ); 

  revOperGMPRunGrid -> addWidget( pb_set_operRev,         row++,    7,  1,  6 );

  connect( pb_selRun_operRev_set,   &QAbstractButton::clicked, this, &US_eSignaturesGMP::selectGMPRun );
  connect( pb_set_operRev, &QAbstractButton::clicked, this, &US_eSignaturesGMP::assignOperRevs );
  connect( pb_add_oper, &QAbstractButton::clicked, this, &US_eSignaturesGMP::addOpertoList );
  connect( pb_remove_oper, &QAbstractButton::clicked, this, &US_eSignaturesGMP::removeOperfromList );
  connect( pb_add_rev, &QAbstractButton::clicked, this, &US_eSignaturesGMP::addRevtoList );
  connect( pb_remove_rev, &QAbstractButton::clicked, this, &US_eSignaturesGMP::removeRevfromList );
  connect( pb_add_appr, &QAbstractButton::clicked, this, &US_eSignaturesGMP::addApprtoList );
  connect( pb_remove_appr, &QAbstractButton::clicked, this, &US_eSignaturesGMP::removeApprfromList );

  
  //for eSigning selected GMP Run's Report with Assigned Operator && Reviewers
  QGridLayout* eSignGMPRunGrid     = new QGridLayout();
  eSignGMPRunGrid->setSpacing        ( 2 );
  eSignGMPRunGrid->setContentsMargins( 1, 1, 1, 1 );

  QLabel* bn_eSignGMP     = us_banner( tr( "Manage e-Signatures for GMP Run:" ), 1 );
  bn_eSignGMP -> setFixedHeight  (1.5 * RowHeight);

  pb_loadreport_db          =  us_pushbutton( tr( "Load GMP Report from DB (.PDF) with Assigned Reviewers" ) );
  pb_view_report_db         =  us_pushbutton( tr( "Review Downloaded Report" ) );
  pb_esign_report           =  us_pushbutton( tr( "e-Sign Report" ) );

  pb_view_report_db  -> setEnabled( false );
  pb_esign_report    -> setEnabled( false );

  pb_esign_report    -> setStyleSheet( tr("QPushButton::enabled {background: #556B2F; color: lightgray; }"
					  "QPushButton::disabled {background: #90EE90; color: black}" ));

  QLabel* lb_loaded_run_db  = us_label( tr( "Loaded GMP Report:" ) );
  le_loaded_run_db          = us_lineedit( tr(""), 0, true );
  le_loaded_run_db->setAccessibleName( tr( "Loaded GMP Report" ) );
  lb_loaded_run_db->setBuddy( le_loaded_run_db );

  //Filename path
  QLabel*      lb_fpath_info = us_label( tr( "Report File \nLocation:" ) );
  te_fpath_info =  us_textedit();
  te_fpath_info -> setFixedHeight  ( RowHeight * 3 );
  te_fpath_info -> setText( tr( "" ) );
  us_setReadOnly( te_fpath_info, true );

  //Status
  QLabel*      lb_eSign_status = us_label( tr( "e-Signing Status:" ) );
  le_eSign_status              = us_lineedit( tr(""), 0, true );
  le_eSign_status->setAccessibleName( tr( "e-Signing Status" ) );
  lb_eSign_status->setBuddy( le_eSign_status );
  pb_view_eSigns  =  us_pushbutton( tr( "View e-Signatures" ) );
  pb_view_eSigns  -> setEnabled( false );
  
  row = 0;
  eSignGMPRunGrid -> addWidget( bn_eSignGMP,        row++,    0,  1,  14 );

  eSignGMPRunGrid -> addWidget( pb_loadreport_db,   row,      0,  1,  7);
  eSignGMPRunGrid -> addWidget( lb_eSign_status,    row,      8,  1,  3);
  eSignGMPRunGrid -> addWidget( le_eSign_status,    row++,    11, 1,  3);
  
  eSignGMPRunGrid -> addWidget( lb_loaded_run_db,   row,      0, 1,  2);
  eSignGMPRunGrid -> addWidget( le_loaded_run_db,   row,      2, 1,  5);

  eSignGMPRunGrid -> addWidget( pb_view_report_db,  row,      8,   1,  3 );
  eSignGMPRunGrid -> addWidget( pb_view_eSigns,     row++,    11,  1,  3 );

  eSignGMPRunGrid -> addWidget( lb_fpath_info,      row,      0, 1,  2);
  eSignGMPRunGrid -> addWidget( te_fpath_info,      row,      2, 1,  5);

  eSignGMPRunGrid -> addWidget( pb_esign_report,    row++,    9,  1,  4 );
  
  connect( pb_loadreport_db,  &QAbstractButton::clicked, this, &US_eSignaturesGMP::loadGMPReportDB_assigned );
  connect( pb_view_report_db, &QAbstractButton::clicked, this, &US_eSignaturesGMP::view_report_db );
  connect( pb_esign_report,   &QAbstractButton::clicked, this, &US_eSignaturesGMP::esign_report );
  connect( pb_view_eSigns,    &QAbstractButton::clicked, this, &US_eSignaturesGMP::view_eSignatures );
  
  //Setting top-level Layouts:
  mainLayout -> addLayout( revGlobalGrid );
  mainLayout -> addLayout( revOperGMPRunGrid );
  mainLayout -> addLayout( eSignGMPRunGrid );

  mainLayout -> addStretch();

  //initialize investigators, global reviewers
  init_invs();
  init_grevs();
  init_gapprs(); 

  //Check if Grev/Gappr. list are empty: SET Add/Remove bttns. accordingly
  setUnset_AddRemove_RevAppr_bttn( "Reviewer" ); 
  setUnset_AddRemove_RevAppr_bttn( "Approver" ); 
  
  resize( 1250, 850 );
  adjustSize();
}


//For reassigning reviewers based on uploaded GMP report
US_eSignaturesGMP::US_eSignaturesGMP( QStringList reassign ) : US_Widgets()
{
  this->reassign = reassign;

  auto_mode  = false;
  auto_separate_status = false;
  assign_revs_sep = false;
  reassign_revs_sep = true;

  setWindowTitle( tr( "GMP e-Signatures: Reassigning Operators, Reviewers, Approvers"));
  //setPalette( US_GuiSettings::frameColor() );
  setPalette( US_GuiSettings::normalColor() );

  //main V-layout
  QVBoxLayout* mainLayout     = new QVBoxLayout( this );
  mainLayout->setSpacing        ( 2 );
  mainLayout->setContentsMargins( 2, 2, 2, 2 );

  //for setting oper, revs. for selected GMP Run
  QGridLayout*  revOperGMPRunGrid  = new QGridLayout();
  revOperGMPRunGrid->setSpacing     ( 2 );
  revOperGMPRunGrid->setContentsMargins( 1, 1, 1, 1 );

  QLabel* bn_revOperGMP     = us_banner( tr( "Reassign Operator(s), Reviewer(s), Approver(s) for GMP Report:" ), 1 );
  QFontMetrics m (bn_revOperGMP -> font()) ;
  int RowHeight = m.lineSpacing() ;
  bn_revOperGMP -> setFixedHeight  (1.5 * RowHeight);

  pb_selRun_operRev_set = us_pushbutton( tr( "Select Completed GMP Run with Generated Report" ) );
  pb_set_operRev        = us_pushbutton( tr( "Reassign Operator(s), Reviewer(s) and Approver(s)" ) );
  pb_set_operRev -> setEnabled( false );

  pb_add_oper = us_pushbutton( tr( "Add Operator" ) );
  pb_add_oper       -> setEnabled( false );
  pb_remove_oper = us_pushbutton( tr( "Remove Last Operator" ) );
  pb_remove_oper   -> setEnabled( false );
  pb_add_rev     = us_pushbutton( tr( "Add Reviewer" ) );
  pb_remove_rev  = us_pushbutton( tr( "Remove Last Reviewer" ) );
  pb_add_appr    = us_pushbutton( tr( "Add Approver" ) );
  pb_remove_appr = us_pushbutton( tr( "Remove Last Approver" ) );

  QLabel* lb_run_name       = us_label( "Run Name:" );
  QLabel* lb_optima_name    = us_label( "Optima:" );
  QLabel* lb_operator_names = us_label( "Assigned Operators:" );
  QLabel* lb_reviewer_names = us_label( "Assigned Reviewers:" );
  QLabel* lb_appr_names     = us_label( "Assigned Approvers:" );

  QLabel* lb_choose_oper      = us_label( "Choose Operator:" );
  QLabel* lb_choose_rev       = us_label( "Choose Reviewer:" );
  QLabel* lb_choose_appr      = us_label( "Choose Approver:" );
  QLabel* lb_opers_to_assign  = us_label( "Operators to Assign:" );
  QLabel* lb_revs_to_assign   = us_label( "Reviewers to Assign:" );
  QLabel* lb_apprs_to_assign  = us_label( "Approvers to Assign:" );
  
  le_run_name       = us_lineedit( tr(""), 0, true );
  le_run_name->setAccessibleName( tr( "Run Name" ) );
  lb_run_name->setBuddy( le_run_name );
  le_optima_name    = us_lineedit( tr(""), 0, true );
  le_optima_name->setAccessibleName( tr( "Optima" ) );
  lb_optima_name->setBuddy( le_optima_name );


  te_operator_names    = us_textedit();
  te_operator_names->setAccessibleName( tr( "Assigned Operators" ) );
  //te_operator_names    ->setTextColor( Qt::blue );
  te_operator_names    -> setFixedHeight  ( RowHeight * 2 );
  te_operator_names    ->setFont( QFont( US_Widgets::fixedFont().family(),
					 US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_operator_names, true );

  te_reviewer_names    = us_textedit();
  te_reviewer_names->setAccessibleName( tr( "Assigned Reviewers" ) );
  //te_reviewer_names    ->setTextColor( Qt::blue );
  te_reviewer_names    -> setFixedHeight  ( RowHeight * 3 );
  te_reviewer_names    ->setFont( QFont( US_Widgets::fixedFont().family(),
					 US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_reviewer_names, true );


  te_appr_names    = us_textedit();
  te_appr_names->setAccessibleName( tr( "Assigned Approvers" ) );
  //te_appr_names    ->setTextColor( Qt::blue );
  te_appr_names    -> setFixedHeight  ( RowHeight * 3 );
  te_appr_names    ->setFont( QFont( US_Widgets::fixedFont().family(),
					 US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_appr_names, true );


  te_opers_to_assign    = us_textedit();
  te_opers_to_assign->setAccessibleName( tr( "Operators to Assign" ) );
  //te_opers_to_assign    ->setTextColor( Qt::blue );
  te_opers_to_assign    -> setFixedHeight  ( RowHeight * 2 );
  te_opers_to_assign    ->setFont( QFont( US_Widgets::fixedFont().family(),
					 US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_opers_to_assign, true );
  te_opers_to_assign->setPlaceholderText( tr( "(leave empty to keep current)" ) );

  te_revs_to_assign    = us_textedit();
  te_revs_to_assign->setAccessibleName( tr( "Reviewers to Assign" ) );
  //te_revs_to_assign    ->setTextColor( Qt::blue );
  te_revs_to_assign    -> setFixedHeight  ( RowHeight * 3 );
  te_revs_to_assign    ->setFont( QFont( US_Widgets::fixedFont().family(),
					 US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_revs_to_assign, true );
  te_revs_to_assign->setPlaceholderText( tr( "(leave empty to keep current)" ) );

  te_apprs_to_assign    = us_textedit();
  te_apprs_to_assign->setAccessibleName( tr( "Approvers to Assign" ) );
  //te_apprs_to_assign    ->setTextColor( Qt::blue );
  te_apprs_to_assign    -> setFixedHeight  ( RowHeight * 3 );
  te_apprs_to_assign    ->setFont( QFont( US_Widgets::fixedFont().family(),
					 US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_apprs_to_assign, true );
  te_apprs_to_assign->setPlaceholderText( tr( "(leave empty to keep current)" ) );


  cb_choose_operator   = new QComboBox( this );
  cb_choose_operator->setAccessibleName( tr( "Choose Operator" ) );
  cb_choose_rev        = new QComboBox( this );
  cb_choose_rev->setAccessibleName( tr( "Choose Reviewer" ) );
  cb_choose_appr       = new QComboBox( this );
  cb_choose_appr->setAccessibleName( tr( "Choose Approver" ) );

  int row = 0;
  revOperGMPRunGrid -> addWidget( bn_revOperGMP,          row++,    0,  1,  14 );

  //1
  revOperGMPRunGrid -> addWidget( pb_selRun_operRev_set,  row,      0,  1,  6 );
  revOperGMPRunGrid -> addWidget( lb_choose_oper,         row,      7,  1,  2 );
  revOperGMPRunGrid -> addWidget( cb_choose_operator,     row,      9,  1,  3 );
  revOperGMPRunGrid -> addWidget( pb_add_oper,            row++,    12, 1,  2 );

  //2
  revOperGMPRunGrid -> addWidget( lb_run_name,            row,      0,  1,  2 );
  revOperGMPRunGrid -> addWidget( le_run_name,            row,      2,  1,  4 );
  revOperGMPRunGrid -> addWidget( lb_choose_rev,          row,      7,  1,  2 );
  revOperGMPRunGrid -> addWidget( cb_choose_rev,          row,      9,  1,  3 );
  revOperGMPRunGrid -> addWidget( pb_add_rev,             row++,    12, 1,  2 );
 
  //3
  revOperGMPRunGrid -> addWidget( lb_optima_name,         row,      0,  1,  2 );
  revOperGMPRunGrid -> addWidget( le_optima_name,         row,      2,  1,  4 );
  revOperGMPRunGrid -> addWidget( lb_choose_appr,         row,      7,  1,  2 );
  revOperGMPRunGrid -> addWidget( cb_choose_appr,         row,      9,  1,  3 );
  revOperGMPRunGrid -> addWidget( pb_add_appr,            row++,    12, 1,  2 );

  //4
  revOperGMPRunGrid -> addWidget( lb_operator_names,      row,      0, 1,  2 );
  revOperGMPRunGrid -> addWidget( te_operator_names,      row,      2, 1,  4 );
  revOperGMPRunGrid -> addWidget( lb_opers_to_assign,     row,      7,  1,  2 );
  revOperGMPRunGrid -> addWidget( te_opers_to_assign,     row,      9,  1,  3 );
  revOperGMPRunGrid -> addWidget( pb_remove_oper,         row++,    12, 1,  2 );

  //5
  revOperGMPRunGrid -> addWidget( lb_reviewer_names,      row,      0,  1,  2 );
  revOperGMPRunGrid -> addWidget( te_reviewer_names,      row,      2,  1,  4 );
  revOperGMPRunGrid -> addWidget( lb_revs_to_assign,      row,      7,  1,  2 );
  revOperGMPRunGrid -> addWidget( te_revs_to_assign,      row,      9,  1,  3 );
  revOperGMPRunGrid -> addWidget( pb_remove_rev,          row++,    12, 1,  2 );

  //6
  revOperGMPRunGrid -> addWidget( lb_appr_names,          row,      0,  1,  2 );
  revOperGMPRunGrid -> addWidget( te_appr_names,          row,      2,  1,  4 );
  revOperGMPRunGrid -> addWidget( lb_apprs_to_assign,     row,      7,  1,  2 );
  revOperGMPRunGrid -> addWidget( te_apprs_to_assign,     row,      9,  1,  3 );
  revOperGMPRunGrid -> addWidget( pb_remove_appr,         row++,    12, 1,  2 ); 

  revOperGMPRunGrid -> addWidget( pb_set_operRev,         row++,    7,  1,  7 );

  connect( pb_selRun_operRev_set,   &QAbstractButton::clicked, this, &US_eSignaturesGMP::selectGMPRun_sa );
  connect( pb_set_operRev, &QAbstractButton::clicked, this, &US_eSignaturesGMP::assignOperRevs_sa );
  connect( pb_add_oper, &QAbstractButton::clicked, this, &US_eSignaturesGMP::addOpertoList );
  connect( pb_remove_oper, &QAbstractButton::clicked, this, &US_eSignaturesGMP::removeOperfromList );
  connect( pb_add_rev, &QAbstractButton::clicked, this, &US_eSignaturesGMP::addRevtoList );
  connect( pb_remove_rev, &QAbstractButton::clicked, this, &US_eSignaturesGMP::removeRevfromList );
  connect( pb_add_appr, &QAbstractButton::clicked, this, &US_eSignaturesGMP::addApprtoList );
  connect( pb_remove_appr, &QAbstractButton::clicked, this, &US_eSignaturesGMP::removeApprfromList );

  //Setting top-level Layouts:
  mainLayout -> addLayout( revOperGMPRunGrid );
  
  mainLayout -> addStretch();

  //initialize investigators, global reviewers
  //init_invs(); not needed!
  init_grevs();
  init_gapprs(); 

  //Check if Grev/Gappr. list are empty: SET Add/Remove bttns. accordingly
  setUnset_AddRemove_RevAppr_bttn( "Reviewer" ); 
  setUnset_AddRemove_RevAppr_bttn( "Approver" ); 
  
  resize( 1250, 850 );
  adjustSize();
}
  
//For autoflow: constructor
US_eSignaturesGMP::US_eSignaturesGMP( QString a_mode ) : US_Widgets()
{
  auto_mode  = true;
  auto_separate_status = false;
  assign_revs_sep = false;
  reassign_revs_sep = false;
    
  setWindowTitle( tr( "GMP e-Signatures"));
  //setPalette( US_GuiSettings::frameColor() );
  setPalette( US_GuiSettings::normalColor() );

  // primary layout
  topLayout_auto  = new QVBoxLayout( this );
  topLayout_auto->setSpacing        ( 0 );
  topLayout_auto->setContentsMargins( 0, 0, 0, 0 );
    
  //set to NULL internal layouts
  eSignersGrid_auto     = NULL;
  eSignActionsGrid_auto = NULL;
  spacerLayout          = NULL;   
  lowerButtons          = NULL;
  
  // /** TEST FOR "AUTO" -- within autoflow [not used currently] ***/
  // QMap < QString, QString > protocol_details;
  // protocol_details[ "autoflowID" ] = QString("900");
  
  // initPanel_auto( protocol_details );
  // /***************/

  if ( a_mode == "SEPARATE" )
    {
      auto_separate_status = true;

      QLabel* bn_loadGMPReport = us_banner( tr( "Select GMP Report to Review:" ), 1 );
      QFontMetrics m (bn_loadGMPReport -> font()) ;
      int RowHeight = m.lineSpacing() ;
      bn_loadGMPReport -> setFixedHeight  (1.5 * RowHeight);

      pb_loadreport_db  =  us_pushbutton( tr( "Load GMP Report from DB (.PDF) with Assigned Reviewers" ) );

      topLayout_auto -> addWidget(  bn_loadGMPReport );
      topLayout_auto -> addWidget(  pb_loadreport_db );
      // int ihgt        = pb_loadreport_db ->height();
      // QSpacerItem* spacer2 = new QSpacerItem( 20, 1*ihgt, QSizePolicy::Expanding);
      // topLayout_auto->addItem( spacer2 );
      
      connect( pb_loadreport_db,  &QAbstractButton::clicked, this, &US_eSignaturesGMP::loadGMPReportDB_assigned_separate );

      //resize( 1200, 300 );
      resize( 600, 500 );
    }
  
  qDebug() << "Alt. constructor SET for [AUTO], within autoflow -- ";
  
}


//Load GMP Report form Db with assigned operator(s) && reviewer(s)
void US_eSignaturesGMP::loadGMPReportDB_assigned_separate( void )
{
  // If the report list was already fetched earlier in this session, reuse
  // it instead of hitting the database and re-running the full scan again.
  if ( gmpReportsDBdata.isEmpty() )
    {
       auto db = US_DBProvider::open( this );

       if ( db->lastErrno() != US_DB2::OK )
       {
          QMessageBox::warning(
             this, tr( "LIMS DB Connection Problem" ), tr( "Could not connect to database \n" ) + db->lastError() );
          return;
       }

      // Show a busy progress dialog while the (potentially long) DB query runs.
      // Frameless + CustomizeWindowHint removes the title bar entirely, so there
      // are no close/minimize/maximize buttons and nothing for the user to grab
      // and drag -- the dialog stays put, centered over this window. No Cancel
      // button on this very first scan.
      QProgressDialog progress( tr( "<b>Please Wait</b><br>Scanning for GMP runs where you are "
				     "an assigned operator, reviewer, or approver..." ),
				 QString(), 0, 0, this );
      progress.setWindowModality( Qt::ApplicationModal );
      progress.setWindowFlags( Qt::Dialog | Qt::FramelessWindowHint | Qt::CustomizeWindowHint );
      progress.setMinimumDuration( 0 );
      progress.setAutoClose( false );
      progress.setAutoReset( false );
      progress.installEventFilter( this );   // swallow Escape, see eventFilter()
      progress.setValue( 0 );
      progress.show();
      progress.move( this->frameGeometry().center() - progress.rect().center() );
      qApp->processEvents();

      list_all_gmp_reports_db( gmpReportsDBdata, db.get(), &progress );

      // Make sure the bar visibly reaches 100% before it disappears
      progress.setValue( progress.maximum() );
      qApp->processEvents();

      progress.close();
    }

  QString pdtitle( tr( "Select GMP Report to e-Sign" ) );
  QStringList hdrs;
  int         prx;
  
  hdrs << "ID"
       << "Run Name"
    //<< "Protocol Name"
       << "Created"
       << "Filename (.pdf)"
       << "GMP Run ID";
         
  QString autoflow_btn = "AUTOFLOW_GMP_REPORT";

  pdiag_autoflow_db = new US_SelectItem( gmpReportsDBdata, hdrs, pdtitle, &prx, autoflow_btn, -3 );

  connect( pdiag_autoflow_db, &US_SelectItem::accept_refresh_states, this, &US_eSignaturesGMP::refreshGMPReportsList );

  QString gmpReport_id_selected("");
  QString gmpReport_runname_selected("");
  QString gmpReport_runname_selected_c("");
  QString gmpReport_filename_pdf ("");
        
  if ( pdiag_autoflow_db->exec() == QDialog::Accepted )
    {
      gmpReport_id_selected        = gmpReportsDBdata[ prx ][ 0 ];
      gmpReport_runname_selected_c = gmpReportsDBdata[ prx ][ 1 ];
      gmpReport_filename_pdf       = gmpReportsDBdata[ prx ][ 3 ];
      gmpRunID_eSign               = gmpReportsDBdata[ prx ][ 4 ];

    }
  else
    return;
  
  //read 'data' .tar.gz for autoflowGMPReport record:
  if ( gmpReport_runname_selected_c.  contains("combined") )
    {
      gmpReport_runname_selected = gmpReport_runname_selected_c.split("(")[0]. simplified();
      //gmpReport_runname_selected. simplified();
    }
  else
    gmpReport_runname_selected = gmpReport_runname_selected_c;


  QMap< QString, QString> p_details;
  p_details[ "autoflowID" ] = gmpRunID_eSign;
  initPanel_auto( p_details );
}


//reset eSign mod. constructor
void US_eSignaturesGMP::reset_esign_panel( void )
{
  //reset inernals && clear GUI:
  if ( eSignersGrid_auto != NULL && eSignersGrid_auto->layout() != NULL )
    {
      QLayoutItem* item;
      while ( ( item = eSignersGrid_auto->layout()->takeAt( 0 ) ) != NULL )
	{
	  delete item->widget();
	  delete item;
	}
      delete eSignersGrid_auto;
      delete leftLayout;
    }
  //same for other:
  if ( eSignActionsGrid_auto != NULL && eSignActionsGrid_auto->layout() != NULL )
    {
      QLayoutItem* item;
      while ( ( item = eSignActionsGrid_auto->layout()->takeAt( 0 ) ) != NULL )
	{
	  delete item->widget();
	  delete item;
	}
      delete eSignActionsGrid_auto;
      delete rghtLayout;
    }

  if ( spacerLayout != NULL && spacerLayout->layout() != NULL )
    {
      QLayoutItem* item;
      while ( ( item = spacerLayout->layout()->takeAt( 0 ) ) != NULL )
	{
	  delete item->widget();
	  delete item;
	}
      delete spacerLayout;
    } 
  
   if ( lowerButtons != NULL && lowerButtons->layout() != NULL )
    {
      QLayoutItem* item;
      while ( ( item = lowerButtons->layout()->takeAt( 0 ) ) != NULL )
	{
	  delete item->widget();
	  delete item;
	}
      delete lowerButtons;
    } 
  //End cleaning layouts
  
  qApp->processEvents();
}

//slot to execute when switching form REPORT:
void US_eSignaturesGMP::initPanel_auto( QMap < QString, QString > & protocol_details )
{
  //clear all GUI, internals
  reset_esign_panel();
  
  //Now, initialize main internal layouts:
  //mainLayout_auto     = new QHBoxLayout( this );
  mainLayout_auto     = new QVBoxLayout( this );
  mainLayout_auto ->setSpacing        ( 2 );
  mainLayout_auto ->setContentsMargins( 2, 2, 2, 2 );

  leftLayout     = new QVBoxLayout();
  rghtLayout     = new QVBoxLayout();
  leftLayout->setSpacing        ( 0 );
  leftLayout->setContentsMargins( 0, 1, 0, 1 );
  rghtLayout->setSpacing        ( 0 );
  rghtLayout->setContentsMargins( 0, 1, 0, 1 );

  //primary widget
  mainWidget_auto = new QWidget;
  
  eSignersGrid_auto     = new QGridLayout();
  eSignersGrid_auto ->setSpacing        ( 2 );
  eSignersGrid_auto ->setContentsMargins( 1, 1, 1, 1 );

  eSignActionsGrid_auto      = new QGridLayout();
  eSignActionsGrid_auto ->setSpacing        ( 2 );
  eSignActionsGrid_auto ->setContentsMargins( 1, 1, 1, 1 );

  //Main ID for parent GMP run:
  autoflowID_passed = protocol_details[ "autoflowID" ];
  
  //Left section: E-Signers info:
  QLabel* bn_revs     = us_banner( tr( "e-Signers Information:" ), 1 );
  QFontMetrics m (bn_revs -> font()) ;
  int RowHeight = m.lineSpacing() ;
  bn_revs -> setFixedHeight  (1.5 * RowHeight);

  int row = 0;
  eSignersGrid_auto -> addWidget( bn_revs,      row++,    0,  1,  8 );
  QLabel* lb_name   = us_label( tr("Name:") );
  QLabel* lb_role   = us_label( tr("Role:") );
  QLabel* lb_status = us_label( tr("Status:") );
 
  eSignersGrid_auto -> addWidget( lb_name,      row,      0,  1,  4 );
  eSignersGrid_auto -> addWidget( lb_role,      row,      4,  1,  2 );
  eSignersGrid_auto -> addWidget( lb_status,    row++,    6,  1,  2 );

  //read e-Sign record, to check e-Signing status of each reviewer/operator:
  eSign_details_auto. clear();
  eSign_details_auto = read_autoflowGMPReportEsign_record( autoflowID_passed );
  // //DEBUG
  // QMap<QString, QMap< QString, QString>> eSigned_so_fa = json_to_qmap( eSign_details_auto[ "eSignStatusJson" ]); 
  // QStringList esigner_list = eSigned_so_fa.keys();
  // qDebug() << "E-Signer's list -- " << esigner_list; 
  // //DEBUG

  
  //&& Set defined Operator/Reviewers (if any)
  display_reviewers_auto( row, eSign_details_auto, "operatorListJson" );
  display_reviewers_auto( row, eSign_details_auto, "reviewersListJson" );
  display_reviewers_auto( row, eSign_details_auto, "approversListJson" ); 

  //rigth section: actions
  QLabel* bn_act     = us_banner( tr( "e-Sign: Actions:" ), 1 );
  bn_act -> setFixedHeight  (1.5 * RowHeight);

  QLabel* lb_loaded_run_db  = us_label( tr( "Loaded GMP Report:" ) );
  le_loaded_run_db          = us_lineedit( tr(""), 0, true );
  le_loaded_run_db->setAccessibleName( tr( "Loaded GMP Report" ) );
  lb_loaded_run_db->setBuddy( le_loaded_run_db );

  QLabel*      lb_eSign_status = us_label( tr( "e-Signing Status:" ) );
  le_eSign_status              = us_lineedit( tr(""), 0, true );
  le_eSign_status->setAccessibleName( tr( "e-Signing Status" ) );
  lb_eSign_status->setBuddy( le_eSign_status );

  pb_view_report_db  =  us_pushbutton( tr( "Review Generated Report" ) );
  pb_view_report_db  -> setEnabled( false );

  pb_view_eSigns  =  us_pushbutton( tr( "View e-Signatures" ) );
  pb_view_eSigns  -> setEnabled( false );

  pb_esign_report    =  us_pushbutton( tr( "e-Sign Report" ) );
  pb_esign_report    -> setEnabled( false );
  pb_esign_report    -> setStyleSheet( tr("QPushButton::enabled {background: #556B2F; color: lightgray; }"
					  "QPushButton::disabled {background: #90EE90; color: black}" ));

  row = 0;
  eSignActionsGrid_auto -> addWidget( bn_act,             row++,    0,  1,  8 );

  eSignActionsGrid_auto -> addWidget( lb_loaded_run_db,   row,      0,  1,  2 );
  eSignActionsGrid_auto -> addWidget( le_loaded_run_db,   row++,    2,  1,  6 );
  
  eSignActionsGrid_auto -> addWidget( lb_eSign_status,    row,      0,  1,  4 );
  eSignActionsGrid_auto -> addWidget( le_eSign_status,    row++,    4,  1,  4 );
  
  eSignActionsGrid_auto -> addWidget( pb_view_report_db,  row,      0,  1,  4 );
  eSignActionsGrid_auto -> addWidget( pb_view_eSigns,     row++,    4,  1,  4 );
  eSignActionsGrid_auto -> addWidget( pb_esign_report,    row++,    2,  1,  4 );

  connect( pb_view_report_db, &QAbstractButton::clicked, this, &US_eSignaturesGMP::view_report_db );
  connect( pb_esign_report,   &QAbstractButton::clicked, this, &US_eSignaturesGMP::esign_report );
  connect( pb_view_eSigns,    &QAbstractButton::clicked, this, &US_eSignaturesGMP::view_eSignatures );
  

  //load primary GMP Rpeort && internals:
  loadGMPReportDB_assigned_auto( autoflowID_passed );
  
  //assemble
  leftLayout->addLayout( eSignersGrid_auto );
  leftLayout->addStretch();
  rghtLayout->addLayout( eSignActionsGrid_auto );
  rghtLayout->addStretch();
  
  mainLayout_auto -> addLayout( leftLayout );
  mainLayout_auto -> addLayout( rghtLayout );

  mainWidget_auto -> setLayout( mainLayout_auto );

  topLayout_auto  -> addWidget( mainWidget_auto );
  
  if ( auto_separate_status )
    {
      //spacerLayout     = new QVBoxLayout();
      lowerButtons     = new QHBoxLayout();

      pb_cancel   = us_pushbutton( tr( "Close" ) );
      pb_help     = us_pushbutton( tr( "Help" ) );
  
      connect( pb_cancel, &QAbstractButton::clicked, this, &QWidget::close );
      connect( pb_help,   &QAbstractButton::clicked, this, &US_eSignaturesGMP::help );
      //int ihgt        = pb_cancel ->height();
      //QSpacerItem* spacer2 = new QSpacerItem( 20, 1*ihgt, QSizePolicy::Expanding);
      
      //spacerLayout -> addItem( spacer2 );
      
      lowerButtons -> addWidget( pb_help );
      lowerButtons -> addWidget( pb_cancel );

      //topLayout_auto -> addLayout( spacerLayout );
      topLayout_auto -> addLayout( lowerButtons );
    }
  
  resize( 600, 500 );
}

//display oper/revs/appr.
void US_eSignaturesGMP::display_reviewers_auto( int& row, QMap< QString, QString> eSign_d, QString JsonListName )
{
  if ( eSign_d. contains( JsonListName ) )
    {
      QJsonDocument jsonDocOperList = QJsonDocument::fromJson( eSign_d[ JsonListName ] .toUtf8() );
      QJsonArray jsonDocOperList_array  = jsonDocOperList.array();
      for (int i=0; i < jsonDocOperList_array.size(); ++i )
	{
	  QString current_reviewer = jsonDocOperList_array[i].toString();
	  //uname =  oID + ": " + olname + ", " + ofname;
	  
	  QLineEdit* le_name = us_lineedit( current_reviewer, 0, true );
	  le_name -> setObjectName( "name: " + current_reviewer );
     le_name->setAccessibleName( tr( "Signer Name" ) );
     QString u_role;
     if ( JsonListName.contains( "operator" ) )
     {
        u_role = "Operator";
     }
     else if ( JsonListName.contains( "reviewer" ) )
     {
        u_role = "Reviewer";
     }
     else if ( JsonListName.contains( "approver" ) )
     {
        u_role = "Approver";
     }

     QLineEdit* le_role = us_lineedit( u_role, 0, true );
     le_role->setAccessibleName( tr( "Signer Role" ) );

     QLineEdit* le_stat = check_eSign_status_for_gmpReport_auto( current_reviewer, eSign_d );
     le_stat->setObjectName( "status: " + current_reviewer );
     le_stat->setAccessibleName( tr( "Signing Status" ) );

     qDebug() << "Object Name of le_stat -- " << le_stat->objectName();

     eSignersGrid_auto->addWidget( le_name, row, 0, 1, 4 );
     eSignersGrid_auto->addWidget( le_role, row, 4, 1, 2 );
     eSignersGrid_auto->addWidget( le_stat, row++, 6, 1, 2 );
   }
    }
}

//For the end of 1. EXP: defined by admin
US_eSignaturesGMP::US_eSignaturesGMP( QMap< QString, QString > & it_details ) : US_Widgets()
{
  this->it_details = it_details;

  auto_mode  = false;
  auto_separate_status = false;
  assign_revs_sep = true;
  reassign_revs_sep = false;
  
  setWindowTitle( tr( "GMP: Assign Global Reviewers & Approvers"));
  //setPalette( US_GuiSettings::frameColor() );
  setPalette( US_GuiSettings::normalColor() );

  //main V-layout
  QVBoxLayout* mainLayout     = new QVBoxLayout( this );
  mainLayout->setSpacing        ( 2 );
  mainLayout->setContentsMargins( 2, 2, 2, 2 );

  //for setting global reviewers: people, permits
  QGridLayout* revGlobalGrid  = new QGridLayout();
  revGlobalGrid->setSpacing     ( 2 );
  revGlobalGrid->setContentsMargins( 2, 2, 2, 2 );

  QLabel* bn_revGlobal     = us_banner( tr( "Create | Edit Global Lists of Reviewers & Approvers:" ), 1 );
  QFontMetrics m (bn_revGlobal -> font()) ;
  int RowHeight = m.lineSpacing() ;
  bn_revGlobal -> setFixedHeight  (1.5 * RowHeight);

  lb_inv_search     = us_label( tr( "Investigator Search:" ) );
  le_inv_search     = us_lineedit();
  lw_inv_list       = us_listwidget();
  lw_inv_list       ->setSelectionMode( QAbstractItemView::ExtendedSelection );
  
  QLabel* lb_inv_smry     = us_label( tr( "Investigator Information:" ), 1 );
  te_inv_smry      = us_textedit();
  te_inv_smry      ->setTextColor( Qt::blue );
  te_inv_smry      ->setFont( QFont( US_Widgets::fixedFont().family(),
				     US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_inv_smry, true );
  
  lb_grev_search     = us_label( tr( "Global Reviewer Search:" ) );
  le_grev_search     = us_lineedit();
  lw_grev_list       = us_listwidget();
  lw_grev_list       ->setSelectionMode( QAbstractItemView::ExtendedSelection );
  
  QLabel* lb_grev_smry     = us_label( tr( "Reviewer Information:" ), 1 );
  te_grev_smry      = us_textedit();
  te_grev_smry      ->setTextColor( Qt::blue );
  te_grev_smry      ->setFont( QFont( US_Widgets::fixedFont().family(),
				      US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_grev_smry, true );
  
  lb_gappr_search     = us_label( tr( "Global Approver Search:" ) );
  le_gappr_search     = us_lineedit();
  lw_gappr_list       = us_listwidget();
  lw_gappr_list       ->setSelectionMode( QAbstractItemView::ExtendedSelection );
  
  QLabel* lb_gappr_smry     = us_label( tr( "Approver Information:" ), 1 );
  te_gappr_smry      = us_textedit();
  te_gappr_smry      ->setTextColor( Qt::blue );
  te_gappr_smry      ->setFont( QFont( US_Widgets::fixedFont().family(),
				       US_GuiSettings::fontSize() - 1) );
  us_setReadOnly( te_gappr_smry, true );

  pb_set_global_rev    = us_pushbutton( tr( "Set Inv. as Global Reviewer" ) );
  pb_set_global_appr   = us_pushbutton( tr( "Set Inv. as Global Approver" ) );
  pb_unset_global_rev  = us_pushbutton( tr( "Remove from List of Reviewers" ) );
  pb_unset_global_appr = us_pushbutton( tr( "Remove from List of Approvers" ) );
  
  pb_set_global_rev   ->setEnabled( false );
  pb_unset_global_rev ->setEnabled( false );
  pb_set_global_appr  ->setEnabled( false );
  pb_unset_global_appr->setEnabled( false );

  int row = 0;
  revGlobalGrid -> addWidget( bn_revGlobal,             row++,    0, 1,  20 );

  //Inv.
  revGlobalGrid -> addWidget( lb_inv_search,       row,      0,  1,  5   );
  revGlobalGrid -> addWidget( le_inv_search,       row,      5,  1,  5   );
  revGlobalGrid -> addWidget( lb_inv_smry,         row++,    10, 1,  10  );
  revGlobalGrid -> addWidget( lw_inv_list,         row,      0,  3,  10  );
  revGlobalGrid -> addWidget( te_inv_smry,         row++,    10, 3,  10  );
  row +=5;
  revGlobalGrid -> addWidget( pb_set_global_rev,   row,       0, 1,  10  );
  revGlobalGrid -> addWidget( pb_set_global_appr,  row++,    10, 1,  10  );

  //G.Rev.
  revGlobalGrid -> addWidget( lb_grev_search,       row,      0,  1,  5   );
  revGlobalGrid -> addWidget( le_grev_search,       row,      5,  1,  5   );
  revGlobalGrid -> addWidget( lb_grev_smry,         row++,    10, 1,  10  );
  revGlobalGrid -> addWidget( lw_grev_list,         row,      0,  3,  10  );
  revGlobalGrid -> addWidget( te_grev_smry,         row++,    10, 3,  10  );
  row +=5;
  revGlobalGrid -> addWidget( pb_unset_global_rev,  row++,     0, 1,  20  );

  //G.Appr.
  revGlobalGrid -> addWidget( lb_gappr_search,       row,    0,  1,  5   );  
  revGlobalGrid -> addWidget( le_gappr_search,       row,    5,  1,  5   );  
  revGlobalGrid -> addWidget( lb_gappr_smry,         row++,  10, 1,  10  );  
  revGlobalGrid -> addWidget( lw_gappr_list,         row,    0,  3,  10  );  
  revGlobalGrid -> addWidget( te_gappr_smry,         row++,  10, 3,  10  );
  row +=5;
  revGlobalGrid -> addWidget( pb_unset_global_appr,  row++,   0, 1,  20  );
    

  connect( le_inv_search, &QLineEdit::textChanged, 
	   this, &US_eSignaturesGMP::limit_inv_names );
  connect( lw_inv_list, &QListWidget::itemClicked, 
	   this, &US_eSignaturesGMP::get_inv_data );

  connect( le_grev_search, &QLineEdit::textChanged, 
	   this, &US_eSignaturesGMP::limit_grev_names );
  connect( lw_grev_list, &QListWidget::itemClicked, 
	   this, &US_eSignaturesGMP::get_grev_data );

  connect( le_gappr_search, &QLineEdit::textChanged, 
	   this, &US_eSignaturesGMP::limit_gappr_names );
  connect( lw_gappr_list, &QListWidget::itemClicked, 
	   this, &US_eSignaturesGMP::get_gappr_data );

  connect( pb_set_global_rev,    &QAbstractButton::clicked, this, &US_eSignaturesGMP::set_greviewer );
  connect( pb_unset_global_rev,  &QAbstractButton::clicked, this, &US_eSignaturesGMP::unset_greviewer );
  connect( pb_set_global_appr,   &QAbstractButton::clicked, this, &US_eSignaturesGMP::set_gappr );
  connect( pb_unset_global_appr, &QAbstractButton::clicked, this, &US_eSignaturesGMP::unset_gappr );

  //Setting top-level Layouts:
  mainLayout -> addLayout( revGlobalGrid );
  mainLayout -> addStretch();

  //initialize investigators, global reviewers
  init_invs();
  init_grevs();
  init_gapprs();

  adjustSize();
  resize( 700, 800 );
  
}

// Blocks the modal "please wait" progress dialog (shown in
// loadGMPReportDB_assigned()/loadGMPReportDB_assigned_separate()) from
// being dismissed by the user via the Escape key -- it has no title-bar
// buttons since it is frameless, so that's the only way left in.
bool US_eSignaturesGMP::eventFilter( QObject* obj, QEvent* event )
{
  if ( qobject_cast< QProgressDialog* >( obj ) )
    {
      if ( event->type() == QEvent::KeyPress )
	{
	  QKeyEvent* keyEvent = static_cast< QKeyEvent* >( event );
	  if ( keyEvent->key() == Qt::Key_Escape )
	    return true;
	}
    }

  return US_Widgets::eventFilter( obj, event );
}


//init investigators list
void US_eSignaturesGMP::init_invs( void )
{
   investigators.clear();

   auto db = US_DBProvider::open(); // New constructor

   if ( db->lastErrno() != US_DB2::OK )
   {
      // Error message here
      QMessageBox::information(
         this, tr( "DB Connection Problem" ), tr( "There was an error connecting to the database:\n" ) + db->lastError() );
      return;
   }

  lw_inv_list-> clear();

  QStringList query;
  query << "get_people_inv" << "%" + le_inv_search->text() + "%";
  qDebug() << "init_invs(), query --  " << query;
  db->query( query );

  US_InvestigatorData data;
  int inv = US_Settings::us_inv_ID();
  int lev = US_Settings::us_inv_level();

  while ( db->next() )
  {
     data.invID     = db->value( 0 ).toInt();
     data.lastName  = db->value( 1 ).toString();
     data.firstName = db->value( 2 ).toString();
     data.ulev      = db->value( 4 ).toInt();

     // qDebug() << "init_invs(): lname, fname, ulev -- "
     // 	       <<  data.lastName << data.firstName << data.ulev;

     if ( lev < 3 && inv != data.invID )
     {
        continue;
     }

     //Filter by userlevel: cannot be UL=1
     if ( data.ulev < 2 )
     {
        continue;
     }

     investigators << data;

     lw_inv_list->addItem(
        new QListWidgetItem( "InvID: (" + QString::number( data.invID ) + "), " + data.lastName + ", " + data.firstName ) );
  }
}


void US_eSignaturesGMP::limit_inv_names( const QString& s )
{
  
  lw_inv_list->clear();
  
  for ( int i = 0; i < investigators.size(); i++ )
   {
     if ( investigators[ i ].lastName.contains( 
					       QRegularExpression( ".*" + s + ".*", QRegularExpression::CaseInsensitiveOption ) ) ||
	  investigators[ i ].firstName.contains(
						QRegularExpression( ".*" + s + ".*", QRegularExpression::CaseInsensitiveOption ) ) )
       lw_inv_list->addItem( new QListWidgetItem(
						 "InvID: (" + QString::number( investigators[ i ].invID ) + "), " +
						 investigators[ i ].lastName + ", " + 
						 investigators[ i ].firstName ) );
   }
}

void US_eSignaturesGMP::limit_grev_names( const QString& s )
{
  lw_grev_list->clear();
  
  for ( int i = 0; i < g_reviewers.size(); i++ )
   {
     if ( g_reviewers[ i ].lastName.contains( 
					       QRegularExpression( ".*" + s + ".*", QRegularExpression::CaseInsensitiveOption ) ) ||
	  g_reviewers[ i ].firstName.contains(
						QRegularExpression( ".*" + s + ".*", QRegularExpression::CaseInsensitiveOption ) ) )
       lw_grev_list->addItem( new QListWidgetItem(
						 "InvID: (" + QString::number( g_reviewers[ i ].invID ) + "), " +
						 g_reviewers[ i ].lastName + ", " + 
						 g_reviewers[ i ].firstName ) );
   }
}

void US_eSignaturesGMP::limit_gappr_names( const QString& s )
{
  lw_gappr_list->clear();
  
  for ( int i = 0; i < g_apprs.size(); i++ )
   {
     if ( g_apprs[ i ].lastName.contains( 
					       QRegularExpression( ".*" + s + ".*", QRegularExpression::CaseInsensitiveOption ) ) ||
	  g_apprs[ i ].firstName.contains(
						QRegularExpression( ".*" + s + ".*", QRegularExpression::CaseInsensitiveOption ) ) )
       lw_gappr_list->addItem( new QListWidgetItem(
						 "InvID: (" + QString::number( g_apprs[ i ].invID ) + "), " +
						 g_apprs[ i ].lastName + ", " + 
						 g_apprs[ i ].firstName ) );
   }
}

void US_eSignaturesGMP::get_inv_data( QListWidgetItem* item )
{
   QString entry = item->text();
   
   int     left  = entry.indexOf( '(' ) + 1;
   int     right = entry.indexOf( ')' );
   QString invID = entry.mid( left, right - left );

   auto    db = US_DBProvider::open();

   if ( db->lastErrno() != US_DB2::OK )
   {
      QMessageBox::information(
         this, tr( "DB Connection Problem" ), tr( "There was an error connecting to the database:\n" ) + db->lastError() );
      return;
   } 

   QStringList query;
   query << "get_person_info" << invID;

   db->query( query );
   db->next();

   info.invID        = invID.toInt();
   info.firstName       = db->value( 0 ).toString();
   info.lastName        = db->value( 1 ).toString();
   info.address         = db->value( 2 ).toString();
   info.city            = db->value( 3 ).toString();
   info.state           = db->value( 4 ).toString();
   info.zip             = db->value( 5 ).toString();
   info.phone           = db->value( 6 ).toString();
   info.organization    = db->value( 7 ).toString();
   info.email           = db->value( 8 ).toString();
   info.invGuid         = db->value( 9 ).toString();
   info.ulev            = db->value( 10 ).toInt();
   info.gmpReviewerRole = db->value( 11 ).toString();

   te_inv_smry->setText( get_inv_or_grev_smry( info, "Investigator") );


   pb_set_global_rev  -> setEnabled( true );
   pb_set_global_appr -> setEnabled( true );
}

// Message string for investigator summary
QString US_eSignaturesGMP::get_inv_or_grev_smry( US_InvestigatorData p_info, QString p_type )
{
  QString smry;
  QStringList mlines;

  mlines << QString( tr( "== Selected %1 ==\n" )). arg( p_type );
    
  mlines << "Last Name:\n "       +  p_info.lastName; 
  mlines << "First Name:\n "      +  p_info.firstName;
  mlines << "User Level:\n "      +  QString::number( p_info.ulev ) ;
  mlines << "GMP Reviewer Role:\n " +  p_info.gmpReviewerRole;
  mlines << "Email:\n "           +  p_info.email       ; 
  mlines << "Organization:\n "    +  p_info.organization; 

  // mlines << "Investigator ID:\n\t" +  p_info.invID ;
  // mlines << "Address:\t"         +  p_info.address     ;
  // mlines << "City:\t"            +  p_info.city        ; 
  // mlines << "State:\t"           +  p_info.state       ; 
  // mlines << "Zip:\t"             +  p_info.zip         ; 
  // mlines << "Phone:\t"           +  p_info.phone       ; 
  
  for ( int ii = 0; ii < mlines.count(); ii++ )
    smry         += mlines[ ii ] + "\n";
   

  return smry;
}


//init global reviewers list
void US_eSignaturesGMP::init_grevs( void )
{
  g_reviewers. clear();

  if ( !reassign_revs_sep )
    lw_grev_list   -> clear();

  qDebug() << "init_grevs DEB1";
  
  if ( !assign_revs_sep )
    cb_choose_rev  -> clear();

  qDebug() << "init_grevs DEB2";

  auto db = US_DBProvider::open(); // New constructor

  if ( db->lastErrno() != US_DB2::OK )
  {
     // Error message here
     QMessageBox::information(
        this, tr( "DB Connection Problem" ), tr( "There was an error connecting to the database:\n" ) + db->lastError() );
     return;
  }

  QStringList query;
  if ( !reassign_revs_sep )
    query << "get_people_grev" << "%" + le_grev_search->text() + "%";
  else
    query << "get_people_grev" << "%%"; 

  qDebug() << "init_grevs(), query --  " << query;
  db->query( query );

  US_InvestigatorData data;
  int inv = US_Settings::us_inv_ID();
  int                 lev = US_Settings::us_inv_level();

  while ( db->next() )
  {
     data.invID     = db->value( 0 ).toInt();
     data.lastName  = db->value( 1 ).toString();
     data.firstName = db->value( 2 ).toString();

     //reassign program: level 2 must be able to choose any reviewer/approver for their own runs
     if ( !reassign_revs_sep && lev < 3 && inv != data.invID )
     {
        continue;
     }

     g_reviewers << data;
     //populate lists

     if ( !reassign_revs_sep )
     {
        lw_grev_list->addItem(
           new QListWidgetItem( "InvID: (" + QString::number( data.invID ) + "), " + data.lastName + ", " + data.firstName ) );
     }

     if ( !assign_revs_sep )
     {
        cb_choose_rev->addItem( QString::number( data.invID ) + ". " + data.lastName + ", " + data.firstName );
     }
  }
}


//init global approvers list
void US_eSignaturesGMP::init_gapprs( void )
{
  g_apprs. clear();
  if ( !reassign_revs_sep )
    lw_gappr_list   -> clear();

  qDebug() << "init_gapprs DEB1";

  if ( !assign_revs_sep )
    cb_choose_appr  -> clear();

  qDebug() << "init_gapprs DEB2";

  auto db = US_DBProvider::open(); // New constructor

  if ( db->lastErrno() != US_DB2::OK )
  {
     // Error message here
     QMessageBox::information(
        this, tr( "DB Connection Problem" ), tr( "There was an error connecting to the database:\n" ) + db->lastError() );
     return;
  }

  QStringList query;
  if ( !reassign_revs_sep )
    query << "get_people_gappr" << "%" + le_grev_search->text() + "%";
  else
    query << "get_people_gappr" << "%%";
  
  qDebug() << "init_appr(), query --  " << query;
  db->query( query );

  US_InvestigatorData data;
  int inv = US_Settings::us_inv_ID();
  int                 lev = US_Settings::us_inv_level();

  while ( db->next() )
  {
     data.invID     = db->value( 0 ).toInt();
     data.lastName  = db->value( 1 ).toString();
     data.firstName = db->value( 2 ).toString();

     //reassign program: level 2 must be able to choose any reviewer/approver for their own runs
     if ( !reassign_revs_sep && lev < 3 && inv != data.invID )
     {
        continue;
     }

     g_apprs << data;
     //populate lists
     if ( !reassign_revs_sep )
     {
        lw_gappr_list->addItem(
           new QListWidgetItem( "InvID: (" + QString::number( data.invID ) + "), " + data.lastName + ", " + data.firstName ) );
     }

     if ( !assign_revs_sep )
     {
        cb_choose_appr->addItem( QString::number( data.invID ) + ". " + data.lastName + ", " + data.firstName );
     }
  }
}



void US_eSignaturesGMP::get_grev_data( QListWidgetItem* item )
{
   QString entry = item->text();
   
   int     left  = entry.indexOf( '(' ) + 1;
   int     right = entry.indexOf( ')' );
   QString invID = entry.mid( left, right - left );

   auto    db = US_DBProvider::open();

   if ( db->lastErrno() != US_DB2::OK )
   {
      QMessageBox::information(
         this, tr( "DB Connection Problem" ), tr( "There was an error connecting to the database:\n" ) + db->lastError() );
      return;
   } 

   QStringList query;
   query << "get_person_info" << invID;

   db->query( query );
   db->next();

   info_grev.invID        = invID.toInt();
   info_grev.firstName       = db->value( 0 ).toString();
   info_grev.lastName        = db->value( 1 ).toString();
   info_grev.address         = db->value( 2 ).toString();
   info_grev.city            = db->value( 3 ).toString();
   info_grev.state           = db->value( 4 ).toString();
   info_grev.zip             = db->value( 5 ).toString();
   info_grev.phone           = db->value( 6 ).toString();
   info_grev.organization    = db->value( 7 ).toString();
   info_grev.email           = db->value( 8 ).toString();
   info_grev.invGuid         = db->value( 9 ).toString();
   info_grev.ulev            = db->value( 10 ).toInt();
   info_grev.gmpReviewerRole = db->value( 11 ).toString();

   te_grev_smry->setText( get_inv_or_grev_smry( info_grev, "Reviewer") );

   pb_unset_global_rev -> setEnabled( true );
}


void US_eSignaturesGMP::get_gappr_data( QListWidgetItem* item )
{
   QString entry = item->text();
   
   int     left  = entry.indexOf( '(' ) + 1;
   int     right = entry.indexOf( ')' );
   QString invID = entry.mid( left, right - left );

   auto    db = US_DBProvider::open();

   if ( db->lastErrno() != US_DB2::OK )
   {
      QMessageBox::information(
         this, tr( "DB Connection Problem" ), tr( "There was an error connecting to the database:\n" ) + db->lastError() );
      return;
   } 

   QStringList query;
   query << "get_person_info" << invID;

   db->query( query );
   db->next();

   info_gappr.invID        = invID.toInt();
   info_gappr.firstName       = db->value( 0 ).toString();
   info_gappr.lastName        = db->value( 1 ).toString();
   info_gappr.address         = db->value( 2 ).toString();
   info_gappr.city            = db->value( 3 ).toString();
   info_gappr.state           = db->value( 4 ).toString();
   info_gappr.zip             = db->value( 5 ).toString();
   info_gappr.phone           = db->value( 6 ).toString();
   info_gappr.organization    = db->value( 7 ).toString();
   info_gappr.email           = db->value( 8 ).toString();
   info_gappr.invGuid         = db->value( 9 ).toString();
   info_gappr.ulev            = db->value( 10 ).toInt();
   info_gappr.gmpReviewerRole = db->value( 11 ).toString();

   te_gappr_smry->setText( get_inv_or_grev_smry( info_gappr, "Approver") );

   pb_unset_global_appr -> setEnabled( true );
}


void US_eSignaturesGMP::set_greviewer()
{
  qDebug() << "Set gRev: INIT -- ";
  QString entry = lw_inv_list->currentItem()->text();
  qDebug() << "Set gRev: -- " << entry;

  int     left  = entry.indexOf( '(' ) + 1;
  int     right = entry.indexOf( ')' );
  QString invID = entry.mid( left, right - left );

  auto    db = US_DBProvider::open();

  if ( db->lastErrno() != US_DB2::OK )
  {
     QMessageBox::information(
        this, tr( "DB Connection Problem" ), tr( "There was an error connecting to the database:\n" ) + db->lastError() );
     return;
  }

   QStringList query;
   query << "set_person_grev_status" << invID;

   db->query( query );
   db->next();

   //update both inv && grev lw_lists
   lw_inv_list -> clear();
   lw_grev_list-> clear();

   le_inv_search   ->setText("");
   le_grev_search  ->setText("");
   
   te_inv_smry -> clear();
   te_grev_smry-> clear();
   
   init_invs();
   init_grevs();
   init_gapprs();

   if ( !assign_revs_sep )
     setUnset_AddRemove_RevAppr_bttn( "Reviewer" );

   //Disable all action buttons:
   disableSetUnsetGButtons();
}

void US_eSignaturesGMP::unset_greviewer()
{
  QString entry = lw_grev_list->currentItem()->text();
  qDebug() << "[UN]Set gRev: -- " << entry;
  
  int     left  = entry.indexOf( '(' ) + 1;
  int     right = entry.indexOf( ')' );
  QString invID = entry.mid( left, right - left );

  auto    db = US_DBProvider::open();

  if ( db->lastErrno() != US_DB2::OK )
  {
     QMessageBox::information(
        this, tr( "DB Connection Problem" ), tr( "There was an error connecting to the database:\n" ) + db->lastError() );
     return;
  }

   QStringList query;
   query << "unset_person_grev_status" << invID;

   db->query( query );
   db->next();

   //update both inv && grev lw_lists
   lw_inv_list -> clear();
   lw_grev_list-> clear();

   le_inv_search   ->setText("");
   le_grev_search  ->setText("");
   
   te_inv_smry -> clear();
   te_grev_smry-> clear();
    
   init_invs();
   init_grevs();
   init_gapprs();

   if ( !assign_revs_sep )
     setUnset_AddRemove_RevAppr_bttn( "Reviewer" ); 

   ///Debug
   for(int i=0; i<investigators.size(); ++i )
     qDebug() << "inv after unsetting -- " << investigators[i].lastName;

   //Disable all action buttons:
   disableSetUnsetGButtons();

}


void US_eSignaturesGMP::set_gappr()
{

  QString entry = lw_inv_list->currentItem()->text();
  qDebug() << "Set gAppr.: -- " << entry;

  int     left  = entry.indexOf( '(' ) + 1;
  int     right = entry.indexOf( ')' );
  QString invID = entry.mid( left, right - left );

  auto    db = US_DBProvider::open();

  if ( db->lastErrno() != US_DB2::OK )
  {
     QMessageBox::information(
        this, tr( "DB Connection Problem" ), tr( "There was an error connecting to the database:\n" ) + db->lastError() );
     return;
  }

   QStringList query;
   query << "set_person_gappr_status" << invID;

   db->query( query );
   db->next();

   //update both inv && grev lw_lists
   lw_inv_list -> clear();
   lw_gappr_list-> clear();

   le_inv_search   ->setText("");
   le_gappr_search  ->setText("");
   
   te_inv_smry  -> clear();
   te_gappr_smry-> clear();
   
   init_invs();
   init_grevs();
   init_gapprs();
   
   if ( !assign_revs_sep )
     setUnset_AddRemove_RevAppr_bttn( "Approver" );

   //Disable all action buttons:
   disableSetUnsetGButtons();
}

void US_eSignaturesGMP::unset_gappr()
{
  QString entry = lw_gappr_list->currentItem()->text();
  qDebug() << "[UN]Set gAppr: -- " << entry;
  
  int     left  = entry.indexOf( '(' ) + 1;
  int     right = entry.indexOf( ')' );
  QString invID = entry.mid( left, right - left );

  auto    db = US_DBProvider::open();

  if ( db->lastErrno() != US_DB2::OK )
  {
     QMessageBox::information(
        this, tr( "DB Connection Problem" ), tr( "There was an error connecting to the database:\n" ) + db->lastError() );
     return;
  }

   QStringList query;
   query << "unset_person_gappr_status" << invID;

   db->query( query );
   db->next();

   //update both inv && grev lw_lists
   lw_inv_list -> clear();
   lw_gappr_list-> clear();

   le_inv_search    ->setText("");
   le_gappr_search  ->setText("");
   
   te_inv_smry -> clear();
   te_gappr_smry-> clear();
    
   init_invs();
   init_grevs();
   init_gapprs();

   if ( !assign_revs_sep )
     setUnset_AddRemove_RevAppr_bttn( "Approver" ); 

   ///Debug
   for(int i=0; i<investigators.size(); ++i )
     qDebug() << "inv after unsetting -- " << investigators[i].lastName;

   //Disable all action buttons:
   disableSetUnsetGButtons();
   
}


void US_eSignaturesGMP::selectGMPRun( void )
{
  list_all_autoflow_records( autoflowdata, "CURRENT" );

  qDebug() << "in selectGMPRun( void ), autoflowdata -- " << autoflowdata;
  qApp->processEvents();

  QString pdtitle( tr( "Select GMP Run" ) );
  QStringList hdrs;
  int         prx;
  hdrs << "ID"
       << "Run Name"
       << "Optima Name"
       << "Created"
       << "Run Status"
       << "Stage"
       << "GMP";
  
  QString autoflow_btn = "AUTOFLOW_GMP_REPORT";

  pdiag_autoflow = new US_SelectItem( autoflowdata, hdrs, pdtitle, &prx, autoflow_btn, -4 );

  QString autoflow_id_selected("");
  if ( pdiag_autoflow->exec() == QDialog::Accepted )
    {
      autoflow_id_selected  = autoflowdata[ prx ][ 0 ];

      //reset Gui && internal structures
      reset_set_revOper_panel();
    }
  else
    return;

  // Get detailed info on the autoflow record
  int autoflowID = autoflow_id_selected.toInt();
  gmp_run_details = read_autoflow_record( autoflowID, "CURRENT" );

  set_revOper_panel_gui();

  //Enable button to change/set assigned oper(s) / rev(s)
  pb_add_oper    -> setEnabled( true );
  pb_remove_oper -> setEnabled( true );
  setUnset_AddRemove_RevAppr_bttn( "Reviewer" );
  setUnset_AddRemove_RevAppr_bttn( "Approver" );
}

//for stand-alone reassign program
void US_eSignaturesGMP::selectGMPRun_sa( void )
{
   //User Level 3 and above: any run;  User Level 2: own runs only;  User Level 1 and below: not allowed
   if ( US_Settings::us_inv_level() < 2 )
   {
      QMessageBox::warning( this,
                            tr( "Insufficient User Level" ),
                            tr( "Reassigning Operator(s), Reviewer(s) and Approver(s) requires "
                                "User Level 2 or higher "
                                "(Level 2: your own runs only; Level 3 and above: any run).<br><br>"
                                "Your current User Level is <b>%1</b>." )
                               .arg( US_Settings::us_inv_level() ) );
      return;
   }

  /* Here, we need to list all completed GMP runs (i.e. from autoflowHistory) */
  /* For HISTORY, check if GMP reports for these runs are NOT completely eSigned */

  // If the report list was already fetched earlier in this session, reuse
  // it instead of hitting the database and re-running the full scan again.
  if ( autoflowdata.isEmpty() )
    {
      // Show a busy progress dialog while the (potentially long) DB query runs.
      // Frameless + CustomizeWindowHint removes the title bar entirely, so there
      // are no close/minimize/maximize buttons and nothing for the user to grab
      // and drag -- the dialog stays put, centered over this window. No Cancel
      // button on this very first scan.
      QProgressDialog progress( tr( "<b>Please Wait</b><br>Scanning completed GMP runs "
				     "for outstanding e-Signatures..." ),
				 QString(), 0, 0, this );
      progress.setWindowModality( Qt::ApplicationModal );
      progress.setWindowFlags( Qt::Dialog | Qt::FramelessWindowHint | Qt::CustomizeWindowHint );
      progress.setMinimumDuration( 0 );
      progress.setAutoClose( false );
      progress.setAutoReset( false );
      progress.installEventFilter( this );   // swallow Escape, see eventFilter()
      progress.setValue( 0 );
      progress.show();
      progress.move( this->frameGeometry().center() - progress.rect().center() );
      qApp->processEvents();

      list_all_autoflow_records( autoflowdata, "HISTORY", &progress );

      // Make sure the bar visibly reaches 100% before it disappears
      progress.setValue( progress.maximum() );
      qApp->processEvents();

      progress.close();
    }

  qDebug() << "in selectGMPRun_sa( void ), autoflowdata -- " << autoflowdata;
  qApp->processEvents();

  QString pdtitle( tr( "Select GMP Run" ) );
  QStringList hdrs;
  int         prx;
  hdrs << "ID"
       << "Run Name"
       << "Optima Name"
       << "Created"
       << "Run Status"
       << "Stage"
       << "GMP";
  
  QString autoflow_btn = "AUTOFLOW_GMP_REPORT";

  pdiag_autoflow = new US_SelectItem( autoflowdata, hdrs, pdtitle, &prx, autoflow_btn, -4 );

  connect( pdiag_autoflow, &US_SelectItem::accept_refresh_states, this, &US_eSignaturesGMP::refreshAutoflowRecordsList );

  QString autoflow_id_selected("");
  if ( pdiag_autoflow->exec() == QDialog::Accepted )
    {
      autoflow_id_selected  = autoflowdata[ prx ][ 0 ];

      //reset Gui && internal structures
      reset_set_revOper_panel();
    }
  else
    return;

  // Get detailed info on the autoflow record
  int autoflowID = autoflow_id_selected.toInt();
  gmp_run_details = read_autoflow_record( autoflowID, "HISTORY" );   //<== TODO: autoflowHistory should be read!!

  //Enable button to change/set assigned oper(s) / rev(s)
  pb_add_oper    -> setEnabled( true );
  pb_remove_oper -> setEnabled( true );
  setUnset_AddRemove_RevAppr_bttn( "Reviewer" );
  setUnset_AddRemove_RevAppr_bttn( "Approver" );

  //set GUI
  set_revOper_panel_gui_sa();

  //TEMP!!!
  //pb_set_operRev -> setEnabled( true );
}


void US_eSignaturesGMP::reset_set_revOper_panel( void )
{
  le_run_name        -> clear();
  le_optima_name     -> clear();
  te_operator_names  -> clear();
  te_reviewer_names  -> clear();
  te_appr_names      -> clear();
  cb_choose_operator -> clear();

  te_opers_to_assign -> clear();
  te_revs_to_assign  -> clear();
  te_apprs_to_assign -> clear();
  
  //main QMap for the loaded GMP run
  gmp_run_details   .clear();
  eSign_details     .clear();
  isEsignRecord     = false;
  
  pb_set_operRev -> setEnabled( false );
}

void US_eSignaturesGMP::set_revOper_panel_gui( void )
{
  QString full_runname = gmp_run_details[ "filename" ];
  QString FullRunName_auto = gmp_run_details[ "experimentName" ] + "-run" + gmp_run_details[ "runID" ];
  if ( full_runname.contains(",") && full_runname.contains("IP") && full_runname.contains("RI") )
    FullRunName_auto += " (combined RI+IP)";
    
  QString OptimaName = gmp_run_details["OptimaName"]; 
  le_run_name        -> setText( FullRunName_auto );
  le_optima_name     -> setText( OptimaName );

  //Set Operators for Optima:
  QStringList sl_operators = read_operators( gmp_run_details[ "OptimaID" ] );
  cb_choose_operator -> addItems( sl_operators );

  //Read autoflowGMPReportEsign record by autoflowID:
  eSign_details = read_autoflowGMPReportEsign_record( gmp_run_details[ "autoflowID" ] );

  QJsonDocument jsonDocOperList = QJsonDocument::fromJson( eSign_details[ "operatorListJson" ] .toUtf8() );
  QString opers_a = get_assigned_oper_revs( jsonDocOperList );

  QJsonDocument jsonDocRevList  = QJsonDocument::fromJson( eSign_details[ "reviewersListJson" ] .toUtf8() );
  QString revs_a = get_assigned_oper_revs( jsonDocRevList );

  QJsonDocument jsonDocApprList  = QJsonDocument::fromJson( eSign_details[ "approversListJson" ] .toUtf8() );
  QString apprs_a = get_assigned_oper_revs( jsonDocApprList );

  //&& Set defined Operator/Reviewers (if any)
  if ( !eSign_details. contains("operatorListJson")  || opers_a.isEmpty() )
    te_operator_names  -> setText( "NOT SET" );
  else
    te_operator_names -> setText( opers_a );
 
  
  if ( !eSign_details. contains("reviewersListJson") || revs_a.isEmpty() )
    te_reviewer_names  -> setText( "NOT SET" );
  else
    te_reviewer_names  -> setText( revs_a );

  if ( !eSign_details. contains("approversListJson") || apprs_a.isEmpty() )
    te_appr_names  -> setText( "NOT SET" );
  else
    te_appr_names  -> setText( apprs_a );
}

//For stand-alone reassign
void US_eSignaturesGMP::set_revOper_panel_gui_sa( void )
{
  QString full_runname = gmp_run_details[ "filename" ];
  QString FullRunName_auto = gmp_run_details[ "experimentName" ] + "-run" + gmp_run_details[ "runID" ];
  if ( full_runname.contains(",") && full_runname.contains("IP") && full_runname.contains("RI") )
    FullRunName_auto += " (combined RI+IP)";
    
  QString OptimaName = gmp_run_details["OptimaName"]; 
  le_run_name        -> setText( FullRunName_auto );
  le_optima_name     -> setText( OptimaName );

  //Set Operators for Optima:
  QStringList sl_operators = read_operators( gmp_run_details[ "OptimaID" ] );
  cb_choose_operator -> addItems( sl_operators );

  //Read autoflowGMPReportEsign record by autoflowID:
  eSign_details = read_autoflowGMPReportEsign_record( gmp_run_details[ "autoflowID" ] );

  //records created before "one person - one role" was enforced may violate it:
  //e-signatures are stored by person, so such a record cannot be reassigned correctly here
  QStringList multi_role_rec = duplicatePersons( QList<QStringList>() << namesFromJsonList( eSign_details["operatorListJson"] )
                                                                      << namesFromJsonList( eSign_details["reviewersListJson"] )
                                                                      << namesFromJsonList( eSign_details["approversListJson"] ) );
  if ( !multi_role_rec.isEmpty() )
  {
     QMessageBox::warning( this,
                           tr( "Inconsistent e-Sign Record" ),
                           tr( "<font color='red'><b>ATTENTION:</b> </font> In this GMP run the following person(s) "
                               "are assigned to more than one role (operator, reviewer, approver):<br><br>"
                               "<b>%1</b><br><br>"
                               "A person can hold only ONE role, and an e-signature is recorded per person, "
                               "so the status shown for such a person is not reliable and this record cannot be "
                               "changed here until it is corrected in the database." )
                              .arg( multi_role_rec.join( "<br>" ) ) );
  }

  operators_info. clear();
  reviewers_info. clear();
  approvers_info. clear();

  QJsonDocument jsonDocOperList = QJsonDocument::fromJson( eSign_details[ "operatorListJson" ] .toUtf8() );
  QString opers_a = get_assigned_oper_revs_sa( "operator", jsonDocOperList, eSign_details );

  QJsonDocument jsonDocRevList  = QJsonDocument::fromJson( eSign_details[ "reviewersListJson" ] .toUtf8() );
  QString revs_a = get_assigned_oper_revs_sa( "reviewer", jsonDocRevList, eSign_details );

  QJsonDocument jsonDocApprList  = QJsonDocument::fromJson( eSign_details[ "approversListJson" ] .toUtf8() );
  QString apprs_a = get_assigned_oper_revs_sa( "approver",  jsonDocApprList, eSign_details );
  
  //&& Set defined Operator/Reviewers
  te_operator_names -> setText( opers_a );
  te_reviewer_names  -> setText( revs_a );
  te_appr_names  -> setText( apprs_a );

  //check what role(s) are esigned
  if ( operators_info. contains("completed") && operators_info["completed"] == "YES" )
    {
      te_opers_to_assign -> setText( "<font color=\"Red\">All operators have eSigned, cannot be reassigned!</font>" );
      pb_add_oper -> setEnabled( false );
      pb_remove_oper -> setEnabled( false );
      cb_choose_operator -> setEnabled( false );
    }
  else
    {
      pb_add_oper -> setEnabled( true );
      pb_remove_oper -> setEnabled( true );
      cb_choose_operator -> setEnabled( true );
    }
  if ( reviewers_info. contains("completed") && reviewers_info["completed"] == "YES" )
    {
      te_revs_to_assign -> setText( "<font color=\"Red\">All reviewers have eSigned, cannot be reassigned!</font>" );
      pb_add_rev -> setEnabled( false );
      pb_remove_rev -> setEnabled( false );
      cb_choose_rev -> setEnabled( false );
    }
  else
    {
      pb_add_rev -> setEnabled( true );
      pb_remove_rev -> setEnabled( true );
      cb_choose_rev -> setEnabled( true );
    }
  if ( approvers_info. contains("completed") && approvers_info["completed"] == "YES" )
    {
      te_apprs_to_assign -> setText( "<font color=\"Red\">All approvers have eSigned, cannot be reassigned!</font>" );
      pb_add_appr -> setEnabled( false );
      pb_remove_appr -> setEnabled( false );
      cb_choose_appr -> setEnabled( false );
    }
  else
    {
      pb_add_appr -> setEnabled( true );
      pb_remove_appr -> setEnabled( true );
      cb_choose_appr -> setEnabled( true );
    }
  
}


//form a string of opers/revs out of jsonDoc
QString US_eSignaturesGMP::get_assigned_oper_revs( QJsonDocument jsonDoc )
{
  QString smry;
  QStringList assigned_list;
  
  if ( !jsonDoc. isArray() )
    {
      qDebug() << "jsonDoc not a JSON, and/or not an JSON Array!";
      return smry;
    }
  
  QJsonArray jsonDoc_array  = jsonDoc.array();
  for (int i = 0; i < jsonDoc_array.size(); ++i )
    assigned_list << jsonDoc_array[i].toString();
  
  for ( int ii = 0; ii < assigned_list.count(); ii++ )
    {
      smry += assigned_list[ ii ];
      if ( ii != assigned_list.count() -1 )
	smry += "\n";
    }
  
  return smry;
}

//form a string of opers/revs out of jsonDoc: for SA
QString US_eSignaturesGMP::get_assigned_oper_revs_sa( QString role, QJsonDocument jsonDoc, QMap<QString, QString> esign_det )
{
  QString smry;
  QStringList assigned_list;
  
  if ( !jsonDoc. isArray() )
    {
      qDebug() << "jsonDoc not a JSON, and/or not an JSON Array!";
      return smry;
    }
  
  QJsonArray jsonDoc_array  = jsonDoc.array();
  for (int i = 0; i < jsonDoc_array.size(); ++i )
  {
     QString name = jsonDoc_array[i].toString().trimmed();
     if ( !name.isEmpty() )
     {
        assigned_list << name;
     }
  }

  int esigned_all = 0;
  for ( int ii = 0; ii < assigned_list.count(); ii++ )
    {
      //Check eSign status
      QString estatus = check_revs_esign_status_sa( assigned_list[ ii ], esign_det );
      QString stat_str;
      if ( estatus.contains( "NOT" ) )
      {
         stat_str = "(<font color=\"Blue\"><b>" + estatus + "</b></font>)";
      }
      else //signed: show the decision (APPROVE | REJECT) as well
      {
         stat_str = signedLabelHtml( decisionOf( assigned_list[ii], esign_det["eSignStatusJson"] ) );
      }

      smry += assigned_list[ ii ] + stat_str;
      if ( ii != assigned_list.count() -1 )
	smry += "<br>";

      if ( !estatus.contains("NOT") )
	++esigned_all;
    }

    // A role is "completed" (LOCKED: cannot be reassigned) ONLY if it has parties
    // assigned and ALL of them have eSigned. A role with some parties not yet signed
    // (or with nobody assigned) stays open for reassignment.
    bool role_completed = ( assigned_list.count() > 0 && esigned_all == assigned_list.count() );

    /// fill main maps
    if ( role.contains( "operator" ) )
    {
      operators_info[ "operators" ] = smry;
      if ( role_completed )
      {
         operators_info["completed"] = "YES";
      }
    }
  
  if ( role.contains("reviewer") )
    {
       reviewers_info["reviewers"] = smry;
       if ( role_completed )
       {
          reviewers_info["completed"] = "YES";
       }
    }

  if ( role.contains("approver") )
    {
      approvers_info[ "approvers" ] = smry;
      if ( role_completed )
      {
         approvers_info["completed"] = "YES";
      }
    }
  
  return smry;
}

// Query autoflow (history) table for records
int US_eSignaturesGMP::list_all_autoflow_records( QList< QStringList >& autoflowdata, QString type,
						   QProgressDialog* progress )
{
  int nrecs        = 0;   
  autoflowdata.clear();

  QStringList qry;

  std::unique_ptr<IUS_DB2> db_holder = US_DBProvider::open( this ); // closed on every return path
  IUS_DB2*                 db        = db_holder.get();

  if ( db->lastErrno() != US_DB2::OK )
    {
      QMessageBox::warning( this, tr( "LIMS DB Connection Problem" ),
			    tr( "Could not connect to database \n" ) + db->lastError() );

      return nrecs;
    }
  
  //Check user level && ID
  QStringList defaultDB = US_Settings::defaultDB();
  QString user_guid   = defaultDB.at( 9 );
  
  //get personID from personGUID
  qry.clear();
  qry << QString( "get_personID_from_GUID" ) << user_guid;
  db->query( qry );
  
  int user_id = 0;
  
  if ( db->next() )
    user_id = db->value( 0 ).toInt();


  //deal with autoflow descriptions
  qry. clear();

  if( type == "HISTORY" )
    qry << "get_autoflow_history_desc";
  if ( type == "CURRENT" ) 
    qry << "get_autoflow_desc";
  db->query( qry );

  // First pass: buffer the raw rows so the total count is known up front --
  // this lets the progress dialog show real, proportional progress below,
  // instead of an indeterminate busy state that never visibly moves.
  struct AutoflowBaseRow
  {
    QString   id;
    QString   runname;
    QString   status;
    QString   optimaname;
    QDateTime time_started;
    QString   invID;
    QString   ptime_created;
    QString   gmpRun;
    QString   full_runname;
    QString   operatorID;
    QString   devRecord;
  };

  QList< AutoflowBaseRow > baseRows;

  while ( db->next() )
    {
      AutoflowBaseRow row;
      row.id                 = db->value( 0 ).toString();
      row.runname            = db->value( 5 ).toString();
      row.status             = db->value( 8 ).toString();
      row.optimaname         = db->value( 10 ).toString();
      row.time_started       = db->value( 11 ).toDateTime().toUTC();
      row.invID              = db->value( 12 ).toString();

      QDateTime time_created = db->value( 13 ).toDateTime().toUTC();
      row.ptime_created       = US_Util::toUTCDatetimeText( time_created
								  .toString( Qt::ISODate ), true )
	                                                          .section( ":", 0, 1 ) + " UTC";

      row.gmpRun              = db->value( 14 ).toString();
      row.full_runname        = db->value( 15 ).toString();
      row.operatorID          = db->value( 16 ).toString();
      row.devRecord           = db->value( 18 ).toString();

      baseRows << row;
    }

  if ( progress )
    {
      progress->setRange( 0, baseRows.size() );
      progress->setValue( 0 );
    }

  // Second pass: apply the (potentially slow -- for HISTORY, one extra DB
  // round-trip per record) eSign-completeness check and the user-level
  // filter, updating the progress dialog with real progress as we go.
  for ( int irow = 0; irow < baseRows.size(); irow++ )
    {
      // Only has any effect for a progress dialog that was given a real
      // Cancel button (see refreshAutoflowRecordsList()) -- the very first
      // scan's dialog has no Cancel button, so wasCanceled() is never true.
      if ( progress && progress->wasCanceled() )
	break;

      AutoflowBaseRow row = baseRows.at( irow );
      bool skip = ( row.devRecord == "Processed" );
      QString         skip_reason = skip ? "devRecord is Processed (protocol development record)" : "";

      /* Check for HISTORY -- if autoflowGMPReportEsign where ID=devRecord EXISTS!!! */
      /* If not - GMP report completely eSigned, so do not include in the list (cont.) */
      if ( !skip && type == "HISTORY" )
	{
      QMap<QString, QString> eSign_rec = read_autoflowGMPReportEsign_record( row.id, db ); // reuse the scan's connection

      if ( eSign_rec.isEmpty() )
      {
         skip        = true;
         skip_reason = "no open autoflowGMPReportEsign record (report fully eSigned, or none created)";
      }
   }

      if ( !skip )
	{
	  QString runname      = row.runname;
	  QString full_runname = row.full_runname;

	  //process runname: if combined, correct for nicer appearance
	  if ( full_runname.contains(",") && full_runname.contains("IP") && full_runname.contains("RI") )
	    {
	      QString full_runname_edited  = full_runname.split(",")[0];
	      full_runname_edited.chop(3);

	      full_runname = full_runname_edited + " (combined RI+IP) ";
	      runname += " (combined RI+IP) ";
	    }

	  QStringList autoflowentry;
	  autoflowentry << row.id << runname << row.optimaname  << row.ptime_created;

	  if ( row.time_started.toString().isEmpty() )
	    autoflowentry << QString( tr( "NOT STARTED" ) );
	  else
	    {
	      if ( row.status == "LIVE_UPDATE" )
		autoflowentry << QString( tr( "RUNNING" ) );
	      if ( row.status == "EDITING" || row.status == "EDIT_DATA" || row.status == "ANALYSIS"
		   || row.status == "REPORT" || row.status == "E-SIGNATURES" )
		autoflowentry << QString( tr( "COMPLETED" ) );
	    }

	  QString status = row.status;
	  if ( status == "EDITING" )
	    status = "LIMS_IMPORT";

	  autoflowentry << status << row.gmpRun;

     //Check user level && GUID; if <3, check if the user is operator || investigator
     //
     //Stand-alone reassign program: level >= 3 -- any run; level 2 -- own runs only; level <= 1 -- none
     //(the level is also checked in selectGMPRun_sa() and assignOperRevs_sa()).
     //For all other callers the original rule stays: level <3 sees only own runs.
     /* ORIGINAL (kept for reference):
	  if ( US_Settings::us_inv_level() < 3 )
	    {
	      if ( user_id && user_id == row.invID.toInt() )
		{
		  autoflowdata  << autoflowentry;
		  nrecs++;
		}
	    }
	  else
	    {
	      autoflowdata  << autoflowentry;
	      nrecs++;
	    }
	  */
     //Stand-alone reassign:  level >= 3 : any run;  level 2 : own runs only;  level <= 1 : none.
     //All other callers:      level >= 3 : any run;  level < 3 : own runs only.
     int  ulev        = US_Settings::us_inv_level();
     bool own_run     = ( user_id && user_id == row.invID.toInt() );
     bool include_run = reassign_revs_sep ? ( ulev >= 3 || ( ulev == 2 && own_run ) ) : ( ulev >= 3 || own_run );

     if ( include_run )
     {
        autoflowdata << autoflowentry;
        nrecs++;
        qDebug() << "list_all_autoflow_records(" << type << "): INCLUDED autoflowID" << row.id << runname;
     }
     else
     {
        qDebug() << "list_all_autoflow_records(" << type << "): SKIPPED autoflowID" << row.id << runname
                 << ": not allowed for this user (own runs only below level 3; none below level 2 when reassigning)";
     }
   }
   else
   {
      qDebug() << "list_all_autoflow_records(" << type << "): SKIPPED autoflowID" << row.id << row.runname << ":" << skip_reason;
   }

      if ( progress )
	{
	  progress->setValue( irow + 1 );
     QString scanText =
        ( type == "HISTORY" )
           ? ( reassign_revs_sep ? ( ( US_Settings::us_inv_level() >= 3 )
                                        ? tr( "Looking for completed GMP runs with an open e-Signature record (all users)..." )
                                        : tr( "Looking for your completed GMP runs with an open e-Signature record..." ) )
                                 : tr( "Scanning completed GMP runs for outstanding e-Signatures..." ) )
           : tr( "Scanning current GMP runs..." );
     progress->setLabelText( tr( "<b>Please Wait</b><br>%1<br>"
                                 "%2 of %3 checked, %4 record(s) found" )
                                .arg( scanText )
                                .arg( irow + 1 )
                                .arg( baseRows.size() )
                                .arg( nrecs ) );
     qApp->processEvents();
   }
    }

  qDebug() << "in listallautolfow, autoflowdata -- " << autoflowdata;
  return nrecs;
}

// Re-fetches the autoflow records list from the database while the "Select
// GMP Run" dialog is still open (triggered by its own "Refresh List" button,
// see selectGMPRun_sa()), then redraws that dialog's table in place with the
// refreshed data. Unlike the very first scan, this one can be cancelled --
// if the user does, the previously loaded list is left untouched.
void US_eSignaturesGMP::refreshAutoflowRecordsList( void )
{
  QProgressDialog progress( tr( "<b>Please Wait</b><br>Scanning completed GMP runs "
				 "for outstanding e-Signatures..." ),
			     tr( "Cancel" ), 0, 0, pdiag_autoflow );
  progress.setWindowModality( Qt::ApplicationModal );
  progress.setWindowFlags( Qt::Dialog | Qt::FramelessWindowHint | Qt::CustomizeWindowHint );
  progress.setMinimumDuration( 0 );
  progress.setAutoClose( false );
  progress.setAutoReset( false );
  progress.installEventFilter( this );   // swallow Escape (Cancel button click still works normally)
  progress.setValue( 0 );
  progress.show();
  progress.move( pdiag_autoflow->frameGeometry().center() - progress.rect().center() );
  qApp->processEvents();

  // Scan into a temporary list rather than autoflowdata directly, so that
  // cancelling mid-scan can't leave the already-open dialog's data (and the
  // cached list) in a truncated, half-refreshed state.
  QList< QStringList > freshAutoflowData;
  list_all_autoflow_records( freshAutoflowData, "HISTORY", &progress );

  bool cancelled = progress.wasCanceled();

  if ( !cancelled )
    {
      // Make sure the bar visibly reaches 100% before it disappears
      progress.setValue( progress.maximum() );
      qApp->processEvents();
    }

  progress.close();

  if ( cancelled )
    {
      QMessageBox::information( pdiag_autoflow, tr( "Refresh Cancelled" ),
				tr( "The refresh was cancelled. The previously loaded list is unchanged." ) );
      return;
    }

  autoflowdata = freshAutoflowData;

  // autoflowdata is held by reference inside pdiag_autoflow, so it already
  // sees the refreshed contents -- just ask it to redraw the table.
  QMetaObject::invokeMethod( pdiag_autoflow, "list_data" );
}


// Query autoflow record
QMap< QString, QString>  US_eSignaturesGMP::read_autoflow_record( int autoflowID, QString type  )
{
   // Check DB connection
   std::unique_ptr<IUS_DB2> db_holder = US_DBProvider::open( this ); // closed on every return path
   IUS_DB2*                 db        = db_holder.get();

   QMap <QString, QString> run_info;
   
   if ( db->lastErrno() != US_DB2::OK )
     {
       QMessageBox::warning( this, tr( "Connection Problem" ),
			     tr( "Read protocol: Could not connect to database \n" ) + db->lastError() );
       return run_info;
     }

   QStringList qry;
   if ( type == "HISTORY" )
     qry << "read_autoflow_history_record";
   if ( type == "CURRENT" ) 
     qry << "read_autoflow_record";
   
   qry  << QString::number( autoflowID );

   qDebug() << "In read_autoflow_record() Query -- " << qry;
   
   db->query( qry );

   if ( db->lastErrno() == US_DB2::OK )      // Autoflow record exists
     {
       while ( db->next() )
	 {
	   run_info[ "protocolName" ]   = db->value( 0 ).toString();
	   run_info[ "CellChNumber" ]   = db->value( 1 ).toString();
	   run_info[ "TripleNumber" ]   = db->value( 2 ).toString();
	   run_info[ "duration" ]       = db->value( 3 ).toString();
	   run_info[ "experimentName" ] = db->value( 4 ).toString();
	   run_info[ "experimentId" ]   = db->value( 5 ).toString();
	   run_info[ "runID" ]          = db->value( 6 ).toString();
	   run_info[ "status" ]         = db->value( 7 ).toString();
           run_info[ "dataPath" ]       = db->value( 8 ).toString();   
	   run_info[ "OptimaName" ]     = db->value( 9 ).toString();
	   run_info[ "runStarted" ]     = db->value( 10 ).toString();
	   run_info[ "invID_passed" ]   = db->value( 11 ).toString();

	   run_info[ "correctRadii" ]   = db->value( 13 ).toString();
	   run_info[ "expAborted" ]     = db->value( 14 ).toString();
	   run_info[ "label" ]          = db->value( 15 ).toString();
	   run_info[ "gmpRun" ]         = db->value( 16 ).toString();

	   run_info[ "filename" ]       = db->value( 17 ).toString();
	   run_info[ "aprofileguid" ]   = db->value( 18 ).toString();

	   run_info[ "analysisIDs" ]    = db->value( 19 ).toString();
	   run_info[ "intensityID" ]    = db->value( 20 ).toString();

	   run_info[ "statusID" ]       = db->value( 21 ).toString();

	   run_info[ "expType" ]        = db->value( 26 ).toString();
	   	   
	 }
     }

   run_info[ "autoflowID" ]  = QString::number( autoflowID );
   
   qry. clear();
   QString xmlstr( "" );
   US_ProtocolUtil::read_record_auto(  run_info[ "protocolName" ],
				       run_info[ "invID_passed" ].toInt(),
				       &xmlstr, NULL, db );
   QXmlStreamReader xmli( xmlstr );
   US_RunProtocol currProto;
   currProto. fromXml( xmli );

   qDebug() << "Instrument ID from protocol -- " << currProto.rpRotor. instID;
   run_info[ "OptimaID" ] = QString::number( currProto.rpRotor. instID );
   
   return run_info;
}



// get operators from instrumentID
QStringList US_eSignaturesGMP::read_operators( QString optima_id )
{
  QStringList instr_opers;

  std::unique_ptr<IUS_DB2> db_holder = US_DBProvider::open( this ); // closed on every return path
  IUS_DB2*                 db        = db_holder.get();

  if ( db->lastErrno() != US_DB2::OK )
    {
      QMessageBox::warning( this, tr( "LIMS DB Connection Problem" ),
			    tr( "Could not connect to database \n" ) + db->lastError() );

      return instr_opers;
    }

  qDebug() << "OptimaID -- " << optima_id;
  
  //Get operators for this instrID:
  QStringList qry;
  qry << "get_operator_names" << optima_id;
  db->query( qry );

  if ( db->lastErrno() == US_DB2::OK )
    {
      while ( db->next() )
	{
	  int ID    = db->value( 0 ).toString().toInt();
	  //QString GUID  = db->value( 1 ).toString();
	  QString lname = db->value( 2 ).toString();
	  QString fname = db->value( 3 ).toString();
	  
	  instr_opers << QString::number(ID) + ". " + lname + ", " + fname;
	}
    }

  return instr_opers;
}


//read eSign GMP record for assigned oper(s) && rev(s) && status
//  db_in : optional, already-open connection to reuse.  Callers that read many records in a loop
//          (list_all_autoflow_records(), list_all_gmp_reports_db()) MUST pass one, otherwise
//          a connection is opened (and closed again on return) for every single record.
QMap<QString, QString> US_eSignaturesGMP::read_autoflowGMPReportEsign_record( QString aID, IUS_DB2* db_in )
{
   QMap<QString, QString> eSign_record;

   std::unique_ptr<IUS_DB2> db_own; // only used when no connection was passed in
   IUS_DB2*                 db = db_in;

   if ( !db )
   {
      db_own = US_DBProvider::open( this );
      db     = db_own.get();

      if ( db->lastErrno() != US_DB2::OK )
      {
         QMessageBox::warning(
            this, tr( "LIMS DB Connection Problem" ), tr( "Could not connect to database \n" ) + db->lastError() );

         return eSign_record;
      }
   }

  QStringList qry;
  qry << "get_gmp_review_info_by_autoflowID" << aID;
  qDebug() << "read eSing rec, qry -- " << qry;
  
  db->query( qry );

  if ( db->lastErrno() == US_DB2::OK )      // e-Sign record exists
    {
      while ( db->next() )
	{
	  eSign_record[ "ID" ]                   = db->value( 0 ).toString(); 
	  eSign_record[ "autoflowID" ]           = db->value( 1 ).toString();
	  eSign_record[ "autoflowName" ]         = db->value( 2 ).toString();
	  eSign_record[ "operatorListJson" ]     = db->value( 3 ).toString();
	  eSign_record[ "reviewersListJson" ]    = db->value( 4 ).toString();
	  eSign_record[ "eSignStatusJson" ]      = db->value( 5 ).toString();
	  eSign_record[ "eSignStatusAll" ]       = db->value( 6 ).toString();
	  eSign_record[ "createUpdateLogJson" ]  = db->value( 7 ).toString();
	  eSign_record[ "approversListJson" ]    = db->value( 8 ).toString();
	  eSign_record[ "smeListJson" ]          = db->value( 9 ).toString();
	                
	  eSign_record[ "isEsignRecord" ]        = QString("YES");
	  isEsignRecord = true;
	}
    }
  else
    {
      //No record, so no oper/revs assigned!
      qDebug() << "No e-Sign GMP record exists!!";

      eSign_record[ "isEsignRecord" ]        = QString("NO");
      isEsignRecord = false;
      eSign_record. clear();

      // //TEST ---------------------------
      // eSign_record[ "operatorListJson" ]  = QString( tr( "[\"Operator 1\",\"Operator 2\",\"Operator 3\"]" ));
      // eSign_record[ "reviewersListJson" ] = QString( tr( "[\"Reviewer 1\",\"Reviewer 2\",\"Reviewer 3\"]" ));
      // //END TEST ------------------------
    }

  return eSign_record;
}

//Disable all action buttons:
void US_eSignaturesGMP::disableSetUnsetGButtons( void )
{
  pb_set_global_rev    -> setEnabled( false );
  pb_set_global_appr   -> setEnabled( false );
  pb_unset_global_rev  -> setEnabled( false );			  
  pb_unset_global_appr -> setEnabled( false );
}

//Set/Unset Add/Remove Rev/Appr bttn.
void US_eSignaturesGMP::setUnset_AddRemove_RevAppr_bttn( QString p_type )
{
  if ( p_type == "Reviewer" )
    {
      if ( g_reviewers.isEmpty() )
	pb_add_rev -> setEnabled( false );
      else
	pb_add_rev -> setEnabled( true );
    }
  
  if ( p_type == "Approver" )
    {
      if ( g_apprs.isEmpty() )
	pb_add_appr -> setEnabled( false );
      else
	pb_add_appr -> setEnabled( true );
    }
  
}

//Set/Unset  pb_set_operRev -> setEnabled( false );
void US_eSignaturesGMP::setUnsetPb_operRev( void )
{
  QString e_operList = te_opers_to_assign->toPlainText();
  QString e_revList  = te_revs_to_assign->toPlainText();
  QString e_apprList = te_apprs_to_assign->toPlainText();

  if ( reassign_revs_sep )
  {
     // Stand-alone reassign: each role is handled independently.
     // A role whose parties have ALL eSigned is locked (its "to assign" box only holds
     // the red "cannot be reassigned" message).  Any other role can be changed, so the
     // button is enabled as soon as at least one UNLOCKED role has new party(ies) in it.
     // An unlocked role left empty simply keeps its current assignment.
     bool operLocked = ( operators_info.value( "completed" ) == "YES" );
     bool revLocked  = ( reviewers_info.value( "completed" ) == "YES" );
     bool apprLocked = ( approvers_info.value( "completed" ) == "YES" );

     bool changeOper = !operLocked && !e_operList.trimmed().isEmpty();
     bool changeRev  = !revLocked && !e_revList.trimmed().isEmpty();
     bool changeAppr = !apprLocked && !e_apprList.trimmed().isEmpty();

     pb_set_operRev->setEnabled( changeOper || changeRev || changeAppr );
     return;
  }

  if ( e_operList.isEmpty() || e_revList.isEmpty() || e_apprList.isEmpty()  )
    pb_set_operRev -> setEnabled( false );
  else
    pb_set_operRev -> setEnabled( true );
}

//Add operator to list 
void US_eSignaturesGMP::addOpertoList( void )
{
  QString c_oper = cb_choose_operator->currentText();
  
  //check if selected item already in the list:
  QString e_operList = te_opers_to_assign->toPlainText();
  if ( e_operList. contains( c_oper ) )
    {
      QMessageBox::information( this, tr( "Cannot add Operator" ),
				tr( "<font color='red'><b>ATTENTION:</b> </font> Selected operator: <br><br>"
				    "<font ><b>%1</b><br><br>"
				    "is already in the list of operators.<br>"
				    "Please choose other operator.")
				.arg( c_oper ) );
      return;
    }

    //stand-alone reassign: a party who already eSigned in this role cannot be (re)assigned
    if ( reassign_revs_sep && te_operator_names->toPlainText().contains( c_oper + "(SIGNED" ) )
    {
       QMessageBox::information( this,
                                 tr( "Cannot add Operator" ),
                                 tr( "<font color='red'><b>ATTENTION:</b> </font> Selected operator: <br><br>"
                                     "<font ><b>%1</b><br><br>"
                                     "has already eSigned and cannot be reassigned.<br>"
                                     "Please choose other operator." )
                                    .arg( c_oper ) );
       return;
    }

    //a person can hold only ONE role (operator | reviewer | approver)
    {
       QString other_role = roleHeldElsewhere(
          c_oper,
          0,
          reassign_revs_sep,
          QStringList() << te_operator_names->toPlainText() << te_reviewer_names->toPlainText() << te_appr_names->toPlainText(),
          QStringList() << te_opers_to_assign->toPlainText() << te_revs_to_assign->toPlainText()
                        << te_apprs_to_assign->toPlainText() );
       if ( !other_role.isEmpty() )
       {
          QMessageBox::information( this,
                                    tr( "Cannot add Operator" ),
                                    tr( "<font color='red'><b>ATTENTION:</b> </font> Selected operator: <br><br>"
                                        "<font ><b>%1</b><br><br>"
                                        "already holds the role of <b>%2</b>.<br>"
                                        "A person can hold only ONE role: operator, OR reviewer, OR approver.<br>"
                                        "Please choose other operator." )
                                       .arg( c_oper )
                                       .arg( other_role ) );
          return;
       }
    }

  te_opers_to_assign->append( c_oper );
  setUnsetPb_operRev();
}

//Remove operator from list 
void US_eSignaturesGMP::removeOperfromList( void )
{
  te_opers_to_assign->setFocus();
  QTextCursor storeCursorPos = te_opers_to_assign->textCursor();
  te_opers_to_assign->moveCursor(QTextCursor::End, QTextCursor::MoveAnchor);
  te_opers_to_assign->moveCursor(QTextCursor::StartOfLine, QTextCursor::MoveAnchor);
  te_opers_to_assign->moveCursor(QTextCursor::End, QTextCursor::KeepAnchor);
  te_opers_to_assign->textCursor().removeSelectedText();
  te_opers_to_assign->textCursor().deletePreviousChar();
  te_opers_to_assign->setTextCursor(storeCursorPos);

  setUnsetPb_operRev();
}

//Add reviewer to list 
void US_eSignaturesGMP::addRevtoList( void )
{
  QString c_rev = cb_choose_rev->currentText();

  //check if selected item already in the list:
  QString e_revList = te_revs_to_assign->toPlainText();
  if ( e_revList. contains( c_rev ) )
    {
      QMessageBox::information( this, tr( "Cannot add Reviewer" ),
				tr( "<font color='red'><b>ATTENTION:</b> </font> Selected reviewer: <br><br>"
				    "<font ><b>%1</b><br><br>"
				    "is already in the list of reviewers.<br>"
				    "Please choose other reviewer.")
				.arg( c_rev ) );
      return;
    }

    //stand-alone reassign: a party who already eSigned in this role cannot be (re)assigned
    if ( reassign_revs_sep && te_reviewer_names->toPlainText().contains( c_rev + "(SIGNED" ) )
    {
       QMessageBox::information( this,
                                 tr( "Cannot add Reviewer" ),
                                 tr( "<font color='red'><b>ATTENTION:</b> </font> Selected reviewer: <br><br>"
                                     "<font ><b>%1</b><br><br>"
                                     "has already eSigned and cannot be reassigned.<br>"
                                     "Please choose other reviewer." )
                                    .arg( c_rev ) );
       return;
    }

    //a person can hold only ONE role (operator | reviewer | approver)
    {
       QString other_role = roleHeldElsewhere(
          c_rev,
          1,
          reassign_revs_sep,
          QStringList() << te_operator_names->toPlainText() << te_reviewer_names->toPlainText() << te_appr_names->toPlainText(),
          QStringList() << te_opers_to_assign->toPlainText() << te_revs_to_assign->toPlainText()
                        << te_apprs_to_assign->toPlainText() );
       if ( !other_role.isEmpty() )
       {
          QMessageBox::information( this,
                                    tr( "Cannot add Reviewer" ),
                                    tr( "<font color='red'><b>ATTENTION:</b> </font> Selected reviewer: <br><br>"
                                        "<font ><b>%1</b><br><br>"
                                        "already holds the role of <b>%2</b>.<br>"
                                        "A person can hold only ONE role: operator, OR reviewer, OR approver.<br>"
                                        "Please choose other reviewer." )
                                       .arg( c_rev )
                                       .arg( other_role ) );
          return;
       }
    }

  te_revs_to_assign->append( c_rev );

  setUnsetPb_operRev();
}

//Remove reviewer from list 
void US_eSignaturesGMP::removeRevfromList( void )
{
  te_revs_to_assign->setFocus();
  QTextCursor storeCursorPos = te_revs_to_assign->textCursor();
  te_revs_to_assign->moveCursor(QTextCursor::End, QTextCursor::MoveAnchor);
  te_revs_to_assign->moveCursor(QTextCursor::StartOfLine, QTextCursor::MoveAnchor);
  te_revs_to_assign->moveCursor(QTextCursor::End, QTextCursor::KeepAnchor);
  te_revs_to_assign->textCursor().removeSelectedText();
  te_revs_to_assign->textCursor().deletePreviousChar();
  te_revs_to_assign->setTextCursor(storeCursorPos);

  qDebug() << "Revs to ASSIGN: " << te_revs_to_assign->toPlainText();

  setUnsetPb_operRev();
}

//Add reviewer to list 
void US_eSignaturesGMP::addApprtoList( void )
{
  QString c_appr = cb_choose_appr->currentText();

  //check if selected item already in the list:
  QString e_apprList = te_apprs_to_assign->toPlainText();
  if ( e_apprList. contains( c_appr ) )
    {
      QMessageBox::information( this, tr( "Cannot add Approver" ),
				tr( "<font color='red'><b>ATTENTION:</b> </font> Selected approver: <br><br>"
				    "<font ><b>%1</b><br><br>"
				    "is already in the list of approvers.<br>"
				    "Please choose other approver.")
				.arg( c_appr) );
      return;
    }

    //stand-alone reassign: a party who already eSigned in this role cannot be (re)assigned
    if ( reassign_revs_sep && te_appr_names->toPlainText().contains( c_appr + "(SIGNED" ) )
    {
       QMessageBox::information( this,
                                 tr( "Cannot add Approver" ),
                                 tr( "<font color='red'><b>ATTENTION:</b> </font> Selected approver: <br><br>"
                                     "<font ><b>%1</b><br><br>"
                                     "has already eSigned and cannot be reassigned.<br>"
                                     "Please choose other approver." )
                                    .arg( c_appr ) );
       return;
    }

    //a person can hold only ONE role (operator | reviewer | approver)
    {
       QString other_role = roleHeldElsewhere(
          c_appr,
          2,
          reassign_revs_sep,
          QStringList() << te_operator_names->toPlainText() << te_reviewer_names->toPlainText() << te_appr_names->toPlainText(),
          QStringList() << te_opers_to_assign->toPlainText() << te_revs_to_assign->toPlainText()
                        << te_apprs_to_assign->toPlainText() );
       if ( !other_role.isEmpty() )
       {
          QMessageBox::information( this,
                                    tr( "Cannot add Approver" ),
                                    tr( "<font color='red'><b>ATTENTION:</b> </font> Selected approver: <br><br>"
                                        "<font ><b>%1</b><br><br>"
                                        "already holds the role of <b>%2</b>.<br>"
                                        "A person can hold only ONE role: operator, OR reviewer, OR approver.<br>"
                                        "Please choose other approver." )
                                       .arg( c_appr )
                                       .arg( other_role ) );
          return;
       }
    }

  te_apprs_to_assign->append( c_appr );

  setUnsetPb_operRev();
}

//Remove reviewer from list 
void US_eSignaturesGMP::removeApprfromList( void )
{
  te_apprs_to_assign->setFocus();
  QTextCursor storeCursorPos = te_apprs_to_assign->textCursor();
  te_apprs_to_assign->moveCursor(QTextCursor::End, QTextCursor::MoveAnchor);
  te_apprs_to_assign->moveCursor(QTextCursor::StartOfLine, QTextCursor::MoveAnchor);
  te_apprs_to_assign->moveCursor(QTextCursor::End, QTextCursor::KeepAnchor);
  te_apprs_to_assign->textCursor().removeSelectedText();
  te_apprs_to_assign->textCursor().deletePreviousChar();
  te_apprs_to_assign->setTextCursor(storeCursorPos);

  qDebug() << "Apprs to ASSIGN: " << te_apprs_to_assign->toPlainText();

  setUnsetPb_operRev();
}


//Assign operators & reviewers for the current GMP run: for SA
void US_eSignaturesGMP::assignOperRevs_sa( void )
{
   //User Level 3 and above: any run;  User Level 2: own runs only;  User Level 1 and below: not allowed
   if ( US_Settings::us_inv_level() < 2 )
   {
      QMessageBox::warning( this,
                            tr( "Insufficient User Level" ),
                            tr( "Reassigning Operator(s), Reviewer(s) and Approver(s) requires "
                                "User Level 2 or higher "
                                "(Level 2: your own runs only; Level 3 and above: any run)." ) );
      return;
   }

   if ( US_Settings::us_inv_level() < 3 && gmp_run_details["invID_passed"].toInt() != US_Settings::us_inv_ID() )
   {
      QMessageBox::warning( this,
                            tr( "Not Your Run" ),
                            tr( "With User Level 2 you can reassign Operator(s), Reviewer(s) and Approver(s) "
                                "only for your own GMP runs." ) );
      return;
   }

  //save existign operators && reviewers:
  QString exsisting_oper_list = te_operator_names->toPlainText();
  QString exsisting_rev_list  = te_reviewer_names->toPlainText();
  QString exsisting_appr_list = te_appr_names->toPlainText();

  qDebug() << "exsisting_oper_list, exsisting_rev_list, exsisting_appr_list: "
	   << exsisting_oper_list
	   << exsisting_rev_list
	   << exsisting_appr_list;
    
  
  //Set new opers && revs in the te areas
  QString oper_list = te_opers_to_assign->toPlainText();
  QString rev_list  = te_revs_to_assign->toPlainText();
  QString appr_list = te_apprs_to_assign->toPlainText();

  qDebug() << "new lists: "
	   << oper_list
	   << rev_list
	   << appr_list;

  /* first check if respective sections are NOT allowed for reassigning */
  /* if partially signed, keep those who already signed, then the rest (new ones) */
  RoleMerge   opers = mergeRole( exsisting_oper_list, oper_list );
  RoleMerge   revs  = mergeRole( exsisting_rev_list, rev_list );
  RoleMerge   apprs = mergeRole( exsisting_appr_list, appr_list );

  //a person can hold only ONE role: refuse to save otherwise
  QStringList multi_role = duplicatePersons( QList<QStringList>() << opers.names << revs.names << apprs.names );
  if ( !multi_role.isEmpty() )
  {
     QMessageBox::warning( this,
                           tr( "One Person - One Role" ),
                           tr( "<font color='red'><b>ATTENTION:</b> </font> The following person(s) would hold "
                               "more than one role (operator, reviewer, approver):<br><br>"
                               "<b>%1</b><br><br>"
                               "A person can hold only ONE role. Nothing has been changed." )
                              .arg( multi_role.join( "<br>" ) ) );
     return;
  }

  QString     opers_updated = opers.html;
  QString     revs_updated  = revs.html;
  QString     apprs_updated = apprs.html;

  //those who still have to eSign (a person holding several roles is listed once)
  QStringList updated_to_sign_list;
  appendUnique( updated_to_sign_list, opers.to_sign );
  appendUnique( updated_to_sign_list, revs.to_sign );
  appendUnique( updated_to_sign_list, apprs.to_sign );

  //JSON arrays for the DB
  QString operListJsonArray = jsonToString( namesToJsonArray( opers.names ) );
  QString revListJsonArray  = jsonToString( namesToJsonArray( revs.names ) );
  QString apprListJsonArray = jsonToString( namesToJsonArray( apprs.names ) );

  qDebug() << "operListJsonArray -- " << operListJsonArray;
  qDebug() << "revListJsonArray -- "  << revListJsonArray;
  qDebug() << "apprListJsonArray -- " << apprListJsonArray;
  qDebug() << "updated_to_sign_list -- " << updated_to_sign_list;
  
  qDebug() << "opers_updated -- " << opers_updated;
  qDebug() << "revs_updated -- "  << revs_updated;
  qDebug() << "apprs_updated -- " << apprs_updated;

  //check existing EsignStatusJson: "to_sign", "signed"
  QString eSignStatusJson   = eSign_details[ "eSignStatusJson" ];
  QString eSignStatusAll    = eSign_details[ "eSignStatusAll" ];
  QString eSignID           = eSign_details[ "ID" ];
  QString eSigncreateUpdateLogJson =  eSign_details[ "createUpdateLogJson" ];

  qDebug() << "[OLD] eSignStatusJson, eSignStatusAll, eSignID, eSigncreateUpdateLogJson -- "
	   <<  eSignStatusJson << eSignStatusAll <<  eSignID << eSigncreateUpdateLogJson;

  QJsonDocument jsonDocEsign = QJsonDocument::fromJson( eSignStatusJson.toUtf8() );
  if (!jsonDocEsign.isObject())
    {
      qDebug() << "to_eSign(): ERROR: eSignStatusJson: NOT a JSON Doc !!";
      return;
    }
  
  const QJsonValue &to_esign = jsonDocEsign.object().value("to_sign");
  const QJsonValue &esigned  = jsonDocEsign.object().value("signed");

  QJsonArray to_esign_array  = to_esign .toArray();
  QJsonArray esigned_array   = esigned  .toArray();


  //JSON for logJsonUpdateTime - compose updated;
  //DB
  std::unique_ptr<IUS_DB2> db_holder = US_DBProvider::open( this ); // closed on every return path
  IUS_DB2*                 db        = db_holder.get();

  if ( db->lastErrno() != US_DB2::OK )
    {
      QMessageBox::warning( this, tr( "LIMS DB Connection Problem" ),
			    tr( "Could not connect to database \n" ) + db->lastError() );

      return;
    }
  
  QStringList qry;
  qry <<  QString( "get_user_info" );
  db -> query( qry );
  db -> next();
  int u_ID        = db->value( 0 ).toInt();
  QString u_fname = db->value( 1 ).toString();
  QString u_lname = db->value( 2 ).toString();


  //Compare old/new o|r|a ////////////////////////////////////////////////
  QString old_opers = parse_old_ora( exsisting_oper_list );
  QString new_opers = parse_new_ora( opers_updated );

  QString old_revs = parse_old_ora( exsisting_rev_list );
  QString new_revs = parse_new_ora( revs_updated );

  QString old_apprs = parse_old_ora( exsisting_appr_list );
  QString new_apprs = parse_new_ora( apprs_updated );
  
  qDebug() << "Old Operators -- " << old_opers;
  qDebug() << "New Operators -- " << new_opers;
  qDebug() << "Old Reviewers -- " << old_revs;
  qDebug() << "New Reviewers -- " << new_revs;
  qDebug() << "Old Approvers -- " << old_apprs;
  qDebug() << "New Approvers -- " << new_apprs;

  //which roles really change? (as sets of parties: the order does not matter)
  QStringList old_oper_names = namesFromAssignedText( exsisting_oper_list );
  QStringList old_rev_names  = namesFromAssignedText( exsisting_rev_list );
  QStringList old_appr_names = namesFromAssignedText( exsisting_appr_list );

  bool        oper_changed = !sameParties( old_oper_names, opers.names );
  bool        rev_changed  = !sameParties( old_rev_names, revs.names );
  bool        appr_changed = !sameParties( old_appr_names, apprs.names );

  //unchanged role: new == old (so that it is logged as "NONE")
  if ( !oper_changed )
  {
     new_opers = old_opers;
  }
  if ( !rev_changed )
  {
     new_revs = old_revs;
  }
  if ( !appr_changed )
  {
     new_apprs = old_apprs;
  }

  //check if at least one of the operator OR reviewer OR approver lists has been changed
  if ( !oper_changed && !rev_changed && !appr_changed )
  {
     qDebug() << "Operators and Reviewers and Approvers are the same...";
     QMessageBox::information( this,
                               tr( "NO CHANGES!" ),
                               tr( "Existing and to-be assigned "
                                   "Operator(s), Reviewer(s), and Approver(s) "
                                   "lists are the same.<br><br>"
                                   "Nothing will be changed..." ) );

     return;
  }

  //End of Compare old/new o|r|a ///////////////////////////////////////////

  QMessageBox msg_rev;
  msg_rev.setWindowTitle(tr("Operator(s), Reviewer(s), Approver(s) Change"));
  //show only the role(s) that change: who is removed / added / kept
  QString changes_html = describeRoleChange( tr( "Operators" ), old_oper_names, opers.names ) +
                         describeRoleChange( tr( "Reviewers" ), old_rev_names, revs.names ) +
                         describeRoleChange( tr( "Approvers" ), old_appr_names, apprs.names );

  QStringList unchanged_roles;
  if ( !oper_changed )
  {
     unchanged_roles << tr( "Operators" );
  }
  if ( !rev_changed )
  {
     unchanged_roles << tr( "Reviewers" );
  }
  if ( !appr_changed )
  {
     unchanged_roles << tr( "Approvers" );
  }

  QString msg_text = tr( "<font color='red'><b>ATTENTION:</b> </font><br>"
                         "You are about to change the following assignment(s): <br><br>" ) +
                     changes_html;
  if ( !unchanged_roles.isEmpty() )
  {
     msg_text += tr( "<font color='gray'>Not changed: %1</font><br><br>" ).arg( unchanged_roles.join( ", " ) );
  }

  msg_rev.setText( msg_text );

  msg_rev.setInformativeText( QString( tr( "Do you want to Proceed?" )));
  
  QPushButton *Accept    = msg_rev.addButton(tr("Proceed"), QMessageBox::YesRole);
  QPushButton *Cancel    = msg_rev.addButton(tr("Cancel"), QMessageBox::RejectRole);
  
  msg_rev.setIcon(QMessageBox::Question);
  msg_rev.exec();
  
  if (msg_rev.clickedButton() == Accept)
    {
       //1: updated eSignStatusJson
       //   (parties who already signed are carried over untouched, incl. Decision/Comment/timeDate)
       QString eSignStatusJson_updated = buildEsignStatusJson( updated_to_sign_list, esigned_array );
       qDebug() << "eSignStatusJson_updated -- " << eSignStatusJson_updated;

       //2: updated admin log
       QString logJsonUpdateTime =
          compose_updated_admin_logJson( u_ID, u_fname, u_lname, old_opers, new_opers, old_revs, new_revs, old_apprs, new_apprs );
       qDebug() << "logJsonUpdateTimeJsonObject -- " << logJsonUpdateTime;


       qry.clear();
       qry << "update_gmp_review_record_by_admin" << eSign_details["ID"] << gmp_run_details["autoflowID"] << operListJsonArray
           << revListJsonArray << apprListJsonArray << eSign_details["smeListJson"] //do NOT change SME!
           << eSignStatusJson_updated << logJsonUpdateTime;

       qDebug() << "update_gmp_review_record_by_admin, qry -- " << qry;
       int db_status = db->statusQuery( qry );

       if ( db_status != US_DB2::OK )
       {
          QMessageBox::warning( this,
                                tr( "eSign Record Update Problem" ),
                                tr( "autoflowGMPReportEsign: could not update the record!<br><br>%1" ).arg( db->lastError() ) );
          return;
       }

       //Reload everything from DB so that the screen (and the lock state of each role)
       //reflects the saved record -- needed for any further reassignment of this run:
       te_opers_to_assign->clear();
       te_revs_to_assign->clear();
       te_apprs_to_assign->clear();
       cb_choose_operator->clear();
       pb_set_operRev->setEnabled( false );
       set_revOper_panel_gui_sa();

       qApp->processEvents();
    }
  else
    {
      qDebug() << "Canceling oper(s)/rev(s)/appr(s) change...";
      return;
    }
  
}

//parse ex. ora lists to readable
QString US_eSignaturesGMP::parse_old_ora( QString ex_ora )
{
   //each line: "12. Name(SIGNED: APPROVE)" | "12. Name(SIGNED)" | "12. Name(NOT SIGNED)" -> "12. Name"
   QStringList r_list_list;
   for ( const QString& line : ex_ora.split( "\n" ) )
   {
      QString name = line.split( "(" )[0].trimmed();
      if ( !name.isEmpty() )
      {
         r_list_list << name;
      }
   }

  return r_list_list. join(", ");
}

//parse new ora lists to readable
QString US_eSignaturesGMP::parse_new_ora( QString new_ora )
{
  QString r_list = new_ora;
  QStringList r_list_list = r_list. split("<br>");
  r_list_list.removeAll(QString(""));

  QString f_list;
  for (int i=0; i<r_list_list.size(); ++i )
    {
      f_list += r_list_list[i].split("(")[0].trimmed();
      if ( i != r_list_list.size() - 1 )
	f_list += ", ";
    }
  return f_list;
}

//Assign operators & reviewers for the current GMP run:
void US_eSignaturesGMP::assignOperRevs( void )
{
  /** 
      0. FIRST, check if e-Signature process already BEGAN !!!!         <-- 1st thing to check
        -- if YES, STOP!!!!
	      ** if (isEsignRecord) BUT eSignStatusJson indicates it began
	      ** above && || autoflowStatus indicates 7. e-Signature stage in the signing mode  
	-- if NOT, PROCEED: 
	      ** if (!isEsignRecord)
	      ** if (isEsignRecord) BUT eSignStatusJson HAS NOT began: at least 1 signature put!!!
  ***/		    

  if ( is_eSignProcessBegan() )
    {
      QMessageBox::information( this, tr( "Operator(s), Reviewer(s), Approver(s) CANNOT be Assigned" ),
				tr( "<font color='red'><b>ATTENTION:</b> </font> Operator(s), Reviewer(s) and/or Approver(s)"
				    "cannot be set/changed for the currently uploaded GMP run: <br><br>"
				    "<font ><b>%1</b><br><br>"
				    "E-Signing process has already began.")
				.arg( le_run_name->text() ) );
      return;
    }

  //save existign operators && reviewers:
  QString exsisting_oper_list = te_operator_names->toPlainText();
  QString exsisting_rev_list  = te_reviewer_names->toPlainText();
  QString exsisting_appr_list = te_appr_names->toPlainText();

  //Set new opers && revs in the te areas
  QString oper_list = te_opers_to_assign->toPlainText();
  QString rev_list  = te_revs_to_assign->toPlainText();
  QString appr_list = te_apprs_to_assign->toPlainText();

  //Compose JSON arrays, e.g. ["Operator 1","Operator 2"]  (blank lines / duplicates are dropped)
  QStringList oper_listList = namesFromLines( oper_list );
  QStringList rev_listList  = namesFromLines( rev_list );
  QStringList appr_listList = namesFromLines( appr_list );

  //a person can hold only ONE role: refuse to save otherwise
  QStringList multi_role = duplicatePersons( QList<QStringList>() << oper_listList << rev_listList << appr_listList );
  if ( !multi_role.isEmpty() )
  {
     QMessageBox::warning( this,
                           tr( "One Person - One Role" ),
                           tr( "<font color='red'><b>ATTENTION:</b> </font> The following person(s) would hold "
                               "more than one role (operator, reviewer, approver):<br><br>"
                               "<b>%1</b><br><br>"
                               "A person can hold only ONE role. Nothing has been changed." )
                              .arg( multi_role.join( "<br>" ) ) );
     return;
  }

  QString operListJsonArray = jsonToString( namesToJsonArray( oper_listList ) );
  QString revListJsonArray  = jsonToString( namesToJsonArray( rev_listList ) );
  QString apprListJsonArray = jsonToString( namesToJsonArray( appr_listList ) );
  QString smeListJsonArray  = jsonToString( QJsonArray() ); //Empty for now... [to be populated from te_sem...]

  qDebug() << "operListJsonArray -- " << operListJsonArray;
  qDebug() << "revListJsonArray -- "  << revListJsonArray;
  qDebug() << "apprListJsonArray -- " << apprListJsonArray;
  qDebug() << "smeListJsonArray -- " << smeListJsonArray;

  //Minimum structure of eSignStatusJson field: everybody still has to sign (a person holding several roles is listed once)
  QStringList oper_rev_joinedList;
  appendUnique( oper_rev_joinedList, oper_listList );
  appendUnique( oper_rev_joinedList, rev_listList );
  appendUnique( oper_rev_joinedList, appr_listList );

  QString eSignStatusJson = buildEsignStatusJson( oper_rev_joinedList, QJsonArray() );

  qDebug() << "operRevToSignJsonObject -- "  << eSignStatusJson;

  //DB
  std::unique_ptr<IUS_DB2> db_holder = US_DBProvider::open( this ); // closed on every return path
  IUS_DB2*                 db        = db_holder.get();

  if ( db->lastErrno() != US_DB2::OK )
    {
      QMessageBox::warning( this, tr( "LIMS DB Connection Problem" ),
			    tr( "Could not connect to database \n" ) + db->lastError() );

      return;
    }
  
  QStringList qry;
  
  
  //Minimum structure of logJson when record created from scratch:
  /** 
      { "Created by": [{ "Person": "12. Savelyev, Alexey", "timeDate": "timestamp", "Comment": "Created frist time" }],
        "Updated by": [{ ... }]  <=== later by admin, e.g. if oper(s), rev(s) are updated
      }
  **/

  qry.clear();
  qry <<  QString( "get_user_info" );
  db -> query( qry );
  db -> next();
  int u_ID        = db->value( 0 ).toInt();
  QString u_fname = db->value( 1 ).toString();
  QString u_lname = db->value( 2 ).toString();

  QDateTime date = QDateTime::currentDateTime();
  QString current_date = date.toString("MM-dd-yyyy hh:mm:ss");

  QJsonObject logFirstTimeObj;
  logFirstTimeObj["Created by"] =
     QJsonArray{ buildLogEntry( personLabel( u_ID, u_fname, u_lname ), current_date, "Created first time" ) };
  QString logJsonFirstTime = jsonToString( logFirstTimeObj );
  qDebug() << "logJsonFirstTimeJsonObject -- "  << logJsonFirstTime;

   
  /**  NEXT, 2 scenarios:
     --- check if eSign record in Db exists;
      1. if YES, update as ADMIN 
        -- update_gmp_review_record_by_admin << p_eSignID       INT,
					     << p_autoflowID    INT,
					     << p_operListJson  TEXT,
                                             << p_revListJson   TEXT,
					     << p_apprListJson  TEXT,
					     << p_logJson       TEXT
     2. if NOT, create new one: 
        --  new_gmp_review_record  <<	 p_autoflowID   INT,
				   <<	 p_autoflowName TEXT,
				   <<	 p_operListJson TEXT,
				   <<	 p_revListJson  TEXT,
                                   <<    p_apprListJson TEXT,
				   <<    p_eSignStatusJson TEXT,
				   <<    p_logJson      TEXT )
			 
     FINALLY. Update autolfow run's gmpReviewID with p_eSignID [if 3. "NO"]
      
   **/

  /***********************************************************************/


  if ( !isEsignRecord ) //No eSignature Record exists, so create new one, with minimal status, createupdatelog
    {
      //Update te fileds
      te_operator_names -> setText( oper_list );
      te_reviewer_names -> setText( rev_list );
      te_appr_names     -> setText( appr_list );
      
      int eSignID_returned = 0;
      
      qry. clear();
      qry << "new_gmp_review_record"
      	  << gmp_run_details[ "autoflowID" ]
      	  << gmp_run_details[ "protocolName" ]
      	  << operListJsonArray
      	  << revListJsonArray
	  << apprListJsonArray
	  << smeListJsonArray
      	  << eSignStatusJson       
      	  << logJsonFirstTime;     

      qDebug() << "new_gmp_review_record qry -- " << qry;
      db->statusQuery( qry );
      eSignID_returned = db->lastInsertID();

      if ( eSignID_returned == 0 )
      	{
      	  QMessageBox::warning( this, tr( "New eSign Record Problem" ),
      				tr( "autoflowGMPRecordEsign: There was a problem with creating a new record! \n" ) );
      	  return;
      	}

      //Update primary autolfow record with the new generated eSignID:
      qry. clear();
      qry << "update_autoflow_with_gmpReviewID"
      	  <<  gmp_run_details[ "autoflowID" ]
      	  <<  QString::number( eSignID_returned );

      qDebug() << "update_autoflow_with_gmpReviewID qry -- " << qry;
      db->query( qry );
    }
    
   else //exists eSign record: so update as ADMIN
    {
      qDebug() << "e-Signature record exists: will be updated by ADMIN!!";
      
      qDebug() << "Old Operators -- " << exsisting_oper_list;
      qDebug() << "New Operators -- " << oper_list;
      qDebug() << "Old Reviewers -- " << exsisting_rev_list;
      qDebug() << "New Reviewers -- " << rev_list;
      qDebug() << "Old Approvers -- " << exsisting_appr_list;
      qDebug() << "New Approvers -- " << appr_list;
      
      //check if at least one of tehe operator OR reviewer lists has been changed 
      if ( exsisting_oper_list == oper_list && exsisting_rev_list == rev_list && exsisting_appr_list == appr_list )
	{
	  qDebug() << "Operators and Reviewers and Approvers are the same...";
	  QMessageBox::information( this, tr( "Operator(s), Reviewer(s), Approver(s) NOT CHANGED" ),
				    tr( "Existing and to-be assigned "
					"Operator(s), Reviewer(s), and Approver(s) " 
					"lists are the same.<br><br>"
					"Nothing will be changed..."));
	  
	  return;
	}
      
      QStringList exsisting_oper_listList = exsisting_oper_list.split("\n");
      QStringList exsisting_rev_listList  = exsisting_rev_list .split("\n");
      QStringList exsisting_appr_listList = exsisting_appr_list .split("\n");

      QString old_opers = exsisting_oper_listList.join(",");
      QString new_opers = oper_listList.join(",");
      QString old_revs  = exsisting_rev_listList.join(",");
      QString new_revs  = rev_listList.join(",");
      QString old_apprs = exsisting_appr_listList.join(",");
      QString new_apprs = appr_listList.join(",");
      

      QMessageBox msg_rev;
      msg_rev.setWindowTitle(tr("Operator(s), Reviewer(s), Approver(s) Change"));
      msg_rev.setText( tr( "<font color='red'><b>ATTENTION:</b> </font><br>"
			   "You are about to change assigned operator(s) and/or reviewer(s) and/or approver(s): <br><br>"
			   "Old Operators: <font ><b>%1</b><br>"
			   "New Operators: <font ><b>%2</b><br><br>"
			   "Old Reviewers: <font ><b>%3</b><br>"
			   "New Reviewers: <font ><b>%4</b><br><br>"
			   "Old Approvers: <font ><b>%5</b><br>"
			   "New Approvers: <font ><b>%6</b><br><br>" )
		       .arg( old_opers )
		       .arg( new_opers )
		       .arg( old_revs )
		       .arg( new_revs )
		       .arg( old_apprs )
		       .arg( new_apprs )
		       );
      
      msg_rev.setInformativeText( QString( tr( "Do you want to Proceed?" )));
      
      QPushButton *Accept    = msg_rev.addButton(tr("Proceed"), QMessageBox::YesRole);
      QPushButton *Cancel    = msg_rev.addButton(tr("Cancel"), QMessageBox::RejectRole);
      
      msg_rev.setIcon(QMessageBox::Question);
      msg_rev.exec();
      
      if (msg_rev.clickedButton() == Accept)
	{
	  //Update te fileds
	  te_operator_names -> setText( oper_list );
	  te_reviewer_names -> setText( rev_list );
	  te_appr_names     -> setText( appr_list );
	  
	  //Minimum structure JSON for logJsonUpdateTime:
	  QString logJsonUpdateTime = compose_updated_admin_logJson( u_ID, u_fname, u_lname,
								     old_opers, new_opers,
								     old_revs, new_revs,
								     old_apprs, new_apprs ) ;
	  qDebug() << "logJsonUpdateTimeJsonObject -- "  << logJsonUpdateTime;
	  
	  qry. clear();
	  qry << "update_gmp_review_record_by_admin"
	      << eSign_details[ "ID" ]
	      << gmp_run_details[ "autoflowID" ]
	      << operListJsonArray
	      << revListJsonArray
	      << apprListJsonArray
	      << smeListJsonArray
	      << eSignStatusJson
	      << logJsonUpdateTime;

	  qDebug() << "update_gmp_review_record_by_admin, qry -- " << qry;
	  qDebug() << "eSignStatusJson -- " << eSignStatusJson;
     const int db_status = db->statusQuery( qry );
     if ( db_status != US_DB2::OK )
     {
        QMessageBox::warning( this,
                              tr( "eSign Record Update Problem" ),
                              tr( "autoflowGMPReportEsign: could not update the record!<br><br>%1" ).arg( db->lastError() ) );
        return;
     }
   }
      else
	{
	  qDebug() << "Canceling oper(s)/rev(s) change...";
	  return;
	}
    }

  /**************************************************/

}

//Check if e-Signing process for the GMP run started
bool US_eSignaturesGMP::is_eSignProcessBegan( void )
{
  bool isBegan = false;
  eSign_details .clear();
  eSign_details = read_autoflowGMPReportEsign_record( gmp_run_details[ "autoflowID" ] );

  if ( !isEsignRecord )
    return isBegan;

  QString operatorListJson  = eSign_details[ "operatorListJson" ];
  QString reviewersListJson = eSign_details[ "reviewersListJson" ];
  QString apprsListJson     = eSign_details[ "approversListJson" ];
  QString eSignStatusJson   = eSign_details[ "eSignStatusJson" ];

  /****
     Proposed JSON Struncture of eSignStatusJson:
     { 
        "to_sign": ["Rev1","Rev2"],       <===== ORIGINALLY, full combined list of Oper(s) && Rev(s)
	                                         i.e. ["Oper1","Oper2",..., "Rev1","Rev2",..]
	"signed" : [
	              { "Oper1": 
	                      { 
			        "Comment"  : "Explanation",
			        "timeDate" : "timestamp"
			      }},
		      { "Oper2" :
		              {
			        Same ...
			      }}
		    ]
     }

     So, to understand if e-Signing started, investigate eSignStatusJson[ "signed" ] JSON...
   ****/
  QJsonDocument jsonDoc = QJsonDocument::fromJson( eSignStatusJson.toUtf8() );
  if (!jsonDoc.isObject())
    {
      qDebug() << "is_eSignProcessBegan(): eSignStatusJson: NOT a JSON Doc !!";
      return isBegan;
    }
  
  const QJsonValue &to_esign = jsonDoc.object().value("to_sign");
  const QJsonValue &esigned  = jsonDoc.object().value("signed");

  QJsonArray to_esign_array  = to_esign .toArray();
  QJsonArray esigned_array   = esigned  .toArray();

  //to_sign:
  if ( to_esign.isUndefined() )
    qDebug() << "All signatures have been collected; noone left to e-sign !!";

  //signed
  if ( esigned.isUndefined() || esigned_array.size() == 0 || !esigned_array.size() )
    {
      qDebug() << "Nothing has been e-Signed yet !!! Oper(s), Rev(s) CAN BE changed/assigned!!!";
      return false;
    }
  else
    {
      //DEBUG
      for (int i=0; i < esigned_array.size(); ++i )
	{
	  foreach(const QString& key, esigned_array[i].toObject().keys())
	    {
	      QJsonObject newObj = esigned_array[i].toObject().value(key).toObject();
	      
	      qDebug() << "E-Signed - " << key << ": Comment, Decision, timeDate -- "
		       << newObj["Comment"]   .toString()
		       << newObj["Desicion"]  .toString()
		       << newObj["timeDate"]  .toString();
	    }
	}
      // END DEBUG: There is/are e-Signee(s) already; 
      isBegan = true;
    }
  return isBegan;
}


//append eSign log Json by admin upon opers/rev Update:
QString US_eSignaturesGMP::compose_updated_admin_logJson( int u_ID, QString u_fname, QString u_lname,
							  QString old_opers, QString new_opers,
							  QString old_revs, QString new_revs,
							  QString old_apprs, QString new_apprs )
{
  QString e_logJson   = eSign_details[ "createUpdateLogJson" ];

  QJsonDocument jsonDoc = QJsonDocument::fromJson( e_logJson.toUtf8() );
  if (!jsonDoc.isObject())
    {
      qDebug() << "compose_updated_admin_logJson(): createUpdateLogJson: NOT a JSON Doc !!";
      return e_logJson;
    }

    QJsonObject logObj = jsonDoc.object();

    //count keys containing "Updated by":
    int         update_count = 0;
    for ( const QString& key : logObj.keys() )
    {
       if ( key.contains( "Updated by" ) )
       {
          ++update_count;
       }
    }

    QString comment = "Operator(s) replacement:" + compare_ora_lists( old_opers, new_opers ) + ";" +
                      "Reviewer(s) replacement:" + compare_ora_lists( old_revs, new_revs ) + ";" +
                      "Approver(s) replacement:" + compare_ora_lists( old_apprs, new_apprs );

    QString current_date = QDateTime::currentDateTime().toString( "MM-dd-yyyy hh:mm:ss" );

    //Appended portion: "Updated by (N)":[{ Person, timeDate, Comment }]
    logObj[QString( "Updated by (%1)" ).arg( update_count )] =
       QJsonArray{ buildLogEntry( personLabel( u_ID, u_fname, u_lname ), current_date, comment ) };

    return jsonToString( logObj );
}

//check for ora lists
QString US_eSignaturesGMP::compare_ora_lists( QString old_ora, QString new_ora )
{
  QString r_str = "NONE";

  if ( old_ora != new_ora )
    r_str = "(" + old_ora + ") to (" + new_ora + ")";
  
  return r_str;
}

//For auto: Load GMP Report form Db with assigned operator(s) && reviewer(s)
void US_eSignaturesGMP::loadGMPReportDB_assigned_auto( QString aID_passed )
{
   auto db = US_DBProvider::open( this );

   if ( db->lastErrno() != US_DB2::OK )
   {
      QMessageBox::warning( this, tr( "LIMS DB Connection Problem" ), tr( "Could not connect to database \n" ) + db->lastError() );
      return;
   }

  QStringList qry;
  qry << "get_autoflowGMPReport_desc";
  db->query( qry );

  QString gmpReport_id_selected("");        //0
  QString gmpReport_runname_selected_c(""); //1 
  QString gmpReport_filename_pdf ("");      //3
  QString gmpRunID_auto("");                //4 / also global identifier gmpRunID_eSign
  QString gmpReport_runname_selected("");

  while ( db->next() )
  {
     QString   id                  = db->value( 0 ).toString();
     QString   autoflowHistoryID   = db->value( 1 ).toString();
     QString   autoflowHistoryName = db->value( 2 ).toString();
     QString   protocolName        = db->value( 3 ).toString();
     QDateTime time_created        = db->value( 4 ).toDateTime().toUTC();
     QString   filenamePdf         = db->value( 5 ).toString();

     if ( autoflowHistoryID == aID_passed )
     {
        gmpReport_id_selected        = id;
        gmpReport_runname_selected_c = autoflowHistoryName;
        gmpReport_filename_pdf       = filenamePdf;
        gmpRunID_auto                = autoflowHistoryID;
        gmpRunID_eSign               = autoflowHistoryID; //global

        break;
     }
  }

  //Correct name for 'combined' runs:
  if ( gmpReport_runname_selected_c.  contains("combined") )
    {
      gmpReport_runname_selected = gmpReport_runname_selected_c.split("(")[0]. simplified();
      //gmpReport_runname_selected. simplified();
    }
  else
    gmpReport_runname_selected = gmpReport_runname_selected_c;

  //prescribe global GMP Report ID
  autoflowGMPReport_id_selected = gmpReport_id_selected;
  
  //download GMP Report
  folderRunName  = gmpReport_runname_selected;
  
  QString subDirName = gmpReport_runname_selected + "_GMP_DB_Esign";
  mkdir( US_Settings::reportDir(), subDirName );
  QString dirName     = US_Settings::reportDir() + "/" + subDirName;

  //Clean folder (if exists) where .tar.gz to be unpacked
  QStringList f_exts = QStringList() <<  "*.*";
  QString i_folder = dirName + "/" + gmpReport_runname_selected;
  remove_files_by_mask( i_folder, f_exts );
  
  QString GMPReportfname = "GMP_Report_from_DB.tar";
  QString GMPReportfpath = dirName + "/" + GMPReportfname;

  int     db_read = db->readBlobFromDB( GMPReportfpath, "download_gmpReportData", gmpReport_id_selected.toInt() );

  if ( db_read == US_DB2::DBERROR )
    {
       QMessageBox::warning( this,
                             "Error",
                             "Error processing file:\n" + GMPReportfpath + "\n" + db->lastError() + "\n" +
                                "Could not open file or no data \n" );

       return;
    }
  else if ( db_read != US_DB2::OK )
    {
       QMessageBox::warning( this, "Error", "returned processing file:\n" + GMPReportfpath + "\n" + db->lastError() + "\n" );

       return;
    }

  // Using .tar (NOT gzip: .tgz or tar.gz !!!)
  QProcess *process = new QProcess(this);
  process->setWorkingDirectory( dirName );
  process->start("tar", QStringList() << "-xvf" << GMPReportfname );
  process -> waitForFinished();
  process -> close();
    
  filePath_db = dirName + "/" + gmpReport_runname_selected + "/" + gmpReport_filename_pdf;
  qDebug() << "Extracted .PDF GMP Report filepath -- " << filePath_db;


  //download html to the same directory as .PDF of the GMP report
  QString GMPReportfname_html = "html_string.html";
  filePath_db_html = dirName + "/" + gmpReport_runname_selected + "/" +  GMPReportfname_html;

  int db_read_html = db->readBlobFromDB( filePath_db_html, "download_gmpReportData_html", gmpReport_id_selected.toInt() );

  if ( db_read_html == US_DB2::DBERROR )
    {
       QMessageBox::warning( this,
                             "Error",
                             "Error processing HTML file:\n" + filePath_db_html + "\n" + db->lastError() + "\n" +
                                "Could not open file or no data \n" );

       return;
    }
  else if ( db_read_html != US_DB2::OK )
    {
       QMessageBox::warning( this, "Error", "returned processing HTML file:\n" + filePath_db_html + "\n" + db->lastError() + "\n" );

       return;
    }

  

  //Gui fields
  le_loaded_run_db  -> setText( gmpReport_runname_selected_c );
  pb_view_report_db -> setEnabled( true );
  pb_esign_report   -> setEnabled( true );

  qDebug() << "GUI set, after GMP Report downloading... ";

  //Check, the status of e-Signing: NOT signed, Partially, Completed
  QString eSign_status = check_eSign_status_for_gmpReport(); 

  if ( eSign_status == "PARTIALLY COMPLETED" || eSign_status == "COMPLETED" )
    write_download_eSignatures_DB( filePath_db, "download_gmpReportEsignData" );

}

//Load GMP Report form Db with assigned operator(s) && reviewer(s)
void US_eSignaturesGMP::loadGMPReportDB_assigned( void )
{
   auto db = US_DBProvider::open( this );

   if ( db->lastErrno() != US_DB2::OK )
   {
      QMessageBox::warning( this, tr( "LIMS DB Connection Problem" ), tr( "Could not connect to database \n" ) + db->lastError() );
      return;
   }

  // If the report list was already fetched earlier in this session, reuse
  // it instead of re-running the full scan again.
  if ( gmpReportsDBdata.isEmpty() )
    {
      // Show a busy progress dialog while the (potentially long) DB query runs.
      // Frameless + CustomizeWindowHint removes the title bar entirely, so there
      // are no close/minimize/maximize buttons and nothing for the user to grab
      // and drag -- the dialog stays put, centered over this window. No Cancel
      // button on this very first scan.
      QProgressDialog progress( tr( "<b>Please Wait</b><br>Scanning for GMP runs "
				     "with assigned operators, reviewers, and approvers..." ),
				 QString(), 0, 0, this );

      // Make sure the bar visibly reaches 100% before it disappears
      progress.setValue( progress.maximum() );
      qApp->processEvents();

      progress.close();
    }

  QString pdtitle( tr( "Select GMP Report" ) );
  QStringList hdrs;
  int         prx;
  
  hdrs << "ID"
       << "Run Name"
    //<< "Protocol Name"
       << "Created"
       << "Filename (.pdf)"
       << "GMP Run ID";
         
  QString autoflow_btn = "AUTOFLOW_GMP_REPORT";

  pdiag_autoflow_db = new US_SelectItem( gmpReportsDBdata, hdrs, pdtitle, &prx, autoflow_btn, -2 );

  connect( pdiag_autoflow_db, &US_SelectItem::accept_refresh_states, this, &US_eSignaturesGMP::refreshGMPReportsList );

  QString gmpReport_id_selected("");
  QString gmpReport_runname_selected("");
  QString gmpReport_runname_selected_c("");
  QString gmpReport_filename_pdf ("");
        
  if ( pdiag_autoflow_db->exec() == QDialog::Accepted )
    {
      gmpReport_id_selected        = gmpReportsDBdata[ prx ][ 0 ];
      gmpReport_runname_selected_c = gmpReportsDBdata[ prx ][ 1 ];
      gmpReport_filename_pdf       = gmpReportsDBdata[ prx ][ 3 ];
      gmpRunID_eSign               = gmpReportsDBdata[ prx ][ 4 ];

      pb_view_report_db -> setEnabled( false );
      pb_view_eSigns    -> setEnabled( false );
      te_fpath_info     -> setText( "" );
      le_loaded_run_db  -> setText( "" );
      le_eSign_status   -> setText( "" );
    }
  else
    return;

  
  //read 'data' .tar.gz for autoflowGMPReport record:
  if ( gmpReport_runname_selected_c.  contains("combined") )
    {
      gmpReport_runname_selected = gmpReport_runname_selected_c.split("(")[0]. simplified();
      //gmpReport_runname_selected. simplified();
    }
  else
    gmpReport_runname_selected = gmpReport_runname_selected_c;

  //prescribe global GMP Report ID
  autoflowGMPReport_id_selected = gmpReport_id_selected;

  folderRunName  = gmpReport_runname_selected;
  
  QString subDirName = gmpReport_runname_selected + "_GMP_DB_Esign";
  mkdir( US_Settings::reportDir(), subDirName );
  QString dirName     = US_Settings::reportDir() + "/" + subDirName;

  //Clean folder (if exists) where .tar.gz to be unpacked
  QStringList f_exts = QStringList() <<  "*.*";
  QString i_folder = dirName + "/" + gmpReport_runname_selected;
  remove_files_by_mask( i_folder, f_exts );

  QString GMPReportfname = "GMP_Report_from_DB.tar";
  QString GMPReportfpath = dirName + "/" + GMPReportfname;

  int     db_read = db->readBlobFromDB( GMPReportfpath, "download_gmpReportData", gmpReport_id_selected.toInt() );

  if ( db_read == US_DB2::DBERROR )
    {
       QMessageBox::warning( this,
                             "Error",
                             "Error processing file:\n" + GMPReportfpath + "\n" + db->lastError() + "\n" +
                                "Could not open file or no data \n" );

       return;
    }
  else if ( db_read != US_DB2::OK )
    {
       QMessageBox::warning( this, "Error", "returned processing file:\n" + GMPReportfpath + "\n" + db->lastError() + "\n" );

       return;
    }
  
  // <--- TESTING: tried .tar.gz - NOT compatible (even for different Linux distros...) ****
  // //Un-tar using system TAR && enable View Report btn:
  // QProcess *process = new QProcess(this);
  // process->setWorkingDirectory( dirName );
  // process->start("tar", QStringList() << "-zxvf" << GMPReportfname );
  // END TESTING ****************************************************************************
  
  // // Using .tar (NOT gzip: .tgz or tar.gz !!!)
  QProcess *process = new QProcess(this);
  process->setWorkingDirectory( dirName );
  process->start("tar", QStringList() << "-xvf" << GMPReportfname );
  process -> waitForFinished();
  process -> close();
  
  filePath_db = dirName + "/" + gmpReport_runname_selected + "/" + gmpReport_filename_pdf;
  qDebug() << "Extracted .PDF GMP Report filepath -- " << filePath_db;


  //download html to the same directory as .PDF of the GMP report
  QString GMPReportfname_html = "html_string.html";
  filePath_db_html = dirName + "/" + gmpReport_runname_selected + "/" +  GMPReportfname_html;

  int db_read_html = db->readBlobFromDB( filePath_db_html, "download_gmpReportData_html", gmpReport_id_selected.toInt() );

  if ( db_read_html == US_DB2::DBERROR )
    {
       QMessageBox::warning( this,
                             "Error",
                             "Error processing HTML file:\n" + filePath_db_html + "\n" + db->lastError() + "\n" +
                                "Could not open file or no data \n" );

       return;
    }
  else if ( db_read_html != US_DB2::OK )
    {
       QMessageBox::warning( this, "Error", "returned processing HTML file:\n" + filePath_db_html + "\n" + db->lastError() + "\n" );

       return;
    }  

  //Gui fields
  le_loaded_run_db  -> setText( gmpReport_runname_selected_c );
  pb_view_report_db -> setEnabled( true );
  pb_esign_report   -> setEnabled( true );
  te_fpath_info     -> setText( filePath_db );

  //Check, the status of e-Signing: NOT signed, Partially, Completed
  QString eSign_status = check_eSign_status_for_gmpReport(); 

  if ( eSign_status == "PARTIALLY COMPLETED" || eSign_status == "COMPLETED" )
    write_download_eSignatures_DB( filePath_db, "download_gmpReportEsignData" );
  

  //Inform user of the PDF location
  QMessageBox msgBox;
  msgBox.setText(tr("Report PDF Ready!"));
  msgBox.setInformativeText(tr( "Report was downloaded form DB in .PDF format and saved at: \n%1\n\n"
				"When this dialog is closed, the report can be re-opened by clicking \'View Downloaded Report\' button on the left.")
			    .arg( filePath_db ) );
  
  msgBox.setWindowTitle(tr("GMP Report Downloaded"));
  QPushButton *Open      = msgBox.addButton(tr("View Report"), QMessageBox::YesRole);
  //QPushButton *Cancel  = msgBox.addButton(tr("Ignore Data"), QMessageBox::RejectRole);
  
  msgBox.setIcon(QMessageBox::Information);
  msgBox.exec();
  
  if (msgBox.clickedButton() == Open)
    {
      view_report_db();
    }  

  qDebug() << "After download GMP Report, gmpRunID_eSign -- " << gmpRunID_eSign;
}


// Get .pdf GMP reports with assigned reviewers:
int US_eSignaturesGMP::list_all_gmp_reports_db( QList<QStringList>& gmpReportsDBdata, IUS_DB2* db, QProgressDialog* progress )
{
  int nrecs        = 0;   
  gmpReportsDBdata.clear();

  QStringList qry;
  qry <<  QString( "get_user_info" );
  db -> query( qry );
  db -> next();
  int u_ID        = db->value( 0 ).toInt();
  QString u_fname = db->value( 1 ).toString();
  QString u_lname = db->value( 2 ).toString();

  QString logged_user =  QString::number(u_ID) + ". " + u_lname + ", " + u_fname;

  //
  qry.clear();
  qry << "get_autoflowGMPReport_desc";
  db->query( qry );

  // First pass: buffer the base rows so the *total* record count is known
  // up front. This is what lets the progress dialog show real, proportional
  // ("N of M") progress below, instead of just sitting at an indeterminate
  // busy state that never visibly moves.
  struct GmpBaseRow
  {
    QString id;
    QString autoflowHistoryID;
    QString autoflowHistoryName;
    QString ptime_created;
    QString filenamePdf;
  };

  QList< GmpBaseRow > baseRows;

  while ( db->next() )
    {
      GmpBaseRow row;
      row.id                  = db->value( 0 ).toString();
      row.autoflowHistoryID   = db->value( 1 ).toString();
      row.autoflowHistoryName = db->value( 2 ).toString();
      // db->value( 3 )  -- protocolName, currently unused

      QDateTime time_created  = db->value( 4 ).toDateTime().toUTC();
      row.ptime_created        = US_Util::toUTCDatetimeText( time_created
								   .toString( Qt::ISODate ), true )
	                                                           .section( ":", 0, 1 ) + " UTC";

      row.filenamePdf          = db->value( 5 ).toString();

      baseRows << row;
    }

  if ( progress )
    {
      progress->setRange( 0, baseRows.size() );
      progress->setValue( 0 );
    }

  // Second pass: for each candidate report, look up its eSign details --
  // this is the part that does an extra DB round-trip per record and is
  // where most of the time is spent -- and update the progress dialog with
  // real, proportional progress as each one completes.
  for ( int irow = 0; irow < baseRows.size(); irow++ )
    {
      // Only has any effect for a progress dialog that was given a real
      // Cancel button (see refreshGMPReportsList()) -- the very first scan's
      // dialog has no Cancel button, so wasCanceled() can never be true there.
      if ( progress && progress->wasCanceled() )
	break;

      const GmpBaseRow& row = baseRows.at( irow );
      QStringList gmpreportentry;

      //check if report has assigned operator(s) & reviewer(s)
      QMap<QString, QString> eSign =
         read_autoflowGMPReportEsign_record( row.autoflowHistoryID, db ); // reuse the caller's connection
      QString operatorListJson  = eSign[ "operatorListJson" ];
      QString reviewersListJson = eSign[ "reviewersListJson" ];
      QString approversListJson = eSign[ "approversListJson" ];
      QString eSignStatusJson   = eSign[ "eSignStatusJson" ];
    
      qDebug() << "In listing GMP Reports with assigned reviewers -- ";
      qDebug() << "logged_user, operatorListJson, reviewersListJson, approversListJson -- "
	       << logged_user << ", "
	       << operatorListJson << ",   "
	       << reviewersListJson << ", "
	       << approversListJson;

      QJsonDocument jsonDocOperList = QJsonDocument::fromJson( operatorListJson .toUtf8() );
      QJsonDocument jsonDocRevList  = QJsonDocument::fromJson( reviewersListJson.toUtf8() );
      QJsonDocument jsonDocApprList = QJsonDocument::fromJson( approversListJson .toUtf8() );
  
      if ( jsonDocRevList. isArray() && jsonDocOperList. isArray()
      	   && !operatorListJson.isEmpty() && !reviewersListJson.isEmpty() )
      	{
	  gmpreportentry << row.id << row.autoflowHistoryName
			 << row.ptime_created
			 << row.filenamePdf
			 << row.autoflowHistoryID;

	  //additionally filter by userID for {operator, reviewer, appr.} in case of SEPARATE const.
	  if ( auto_separate_status )
	    {
	      if ( operatorListJson.contains( logged_user ) ||
	       	   reviewersListJson.contains( logged_user ) ||
	       	   approversListJson.contains( logged_user )  )
		gmpReportsDBdata << gmpreportentry;
	    }
	  else
	    gmpReportsDBdata << gmpreportentry;

	  nrecs++;
	}

      if ( progress )
	{
	  progress->setValue( irow + 1 );
	  QString scanText = auto_separate_status ?
	    tr( "Scanning for GMP runs where you are an assigned operator, reviewer, or approver..." ) :
	    tr( "Scanning for GMP runs with assigned operators, reviewers, and approvers..." );
	  progress->setLabelText( tr( "<b>Please Wait</b><br>%1<br>"
				       "%2 of %3 checked, %4 record(s) found" )
				     .arg( scanText ).arg( irow + 1 ).arg( baseRows.size() ).arg( nrecs ) );
	  qApp->processEvents();
	}
    }

  return nrecs;
}

// Re-fetches the GMP report list from the database while the "Select GMP
// Report" (or "Select GMP Report to e-Sign") dialog is still open (triggered
// by its own "Refresh List" button, see loadGMPReportDB_assigned() /
// loadGMPReportDB_assigned_separate()), then redraws that dialog's table in
// place with the refreshed data. Unlike the very first scan, this one can be
// cancelled -- if the user does, the previously loaded list is left untouched.
void US_eSignaturesGMP::refreshGMPReportsList( void )
{
   auto db = US_DBProvider::open( this );

   if ( db->lastErrno() != US_DB2::OK )
   {
      QMessageBox::warning( this, tr( "LIMS DB Connection Problem" ), tr( "Could not connect to database \n" ) + db->lastError() );
      return;
   }

  QString scanText = auto_separate_status ?
    tr( "Scanning for GMP runs where you are an assigned operator, reviewer, or approver..." ) :
    tr( "Scanning for GMP runs with assigned operators, reviewers, and approvers..." );

  QProgressDialog progress( tr( "<b>Please Wait</b><br>%1" ).arg( scanText ),
			     tr( "Cancel" ), 0, 0, pdiag_autoflow_db );
  progress.setWindowModality( Qt::ApplicationModal );
  progress.setWindowFlags( Qt::Dialog | Qt::FramelessWindowHint | Qt::CustomizeWindowHint );
  progress.setMinimumDuration( 0 );
  progress.setAutoClose( false );
  progress.setAutoReset( false );
  progress.installEventFilter( this );   // swallow Escape (Cancel button click still works normally)
  progress.setValue( 0 );
  progress.show();
  progress.move( pdiag_autoflow_db->frameGeometry().center() - progress.rect().center() );
  qApp->processEvents();

  // Scan into a temporary list rather than gmpReportsDBdata directly, so
  // that cancelling mid-scan can't leave the already-open dialog's data
  // (and the cached list) in a truncated, half-refreshed state.
  QList< QStringList > freshReportsData;
  list_all_gmp_reports_db( freshReportsData, db.get(), &progress );

  bool cancelled = progress.wasCanceled();

  if ( !cancelled )
    {
      // Make sure the bar visibly reaches 100% before it disappears
      progress.setValue( progress.maximum() );
      qApp->processEvents();
    }

  progress.close();

  if ( cancelled )
    {
      QMessageBox::information( pdiag_autoflow_db, tr( "Refresh Cancelled" ),
				tr( "The refresh was cancelled. The previously loaded list is unchanged." ) );
      return;
    }

  gmpReportsDBdata = freshReportsData;

  // gmpReportsDBdata is held by reference inside pdiag_autoflow_db, so it
  // already sees the refreshed contents -- just ask it to redraw the table.
  QMetaObject::invokeMethod( pdiag_autoflow_db, "list_data" );
}


//Check eSign status for GMP Report for particular reviewer: SA
QString US_eSignaturesGMP::check_revs_esign_status_sa( QString u_passed, QMap <QString, QString > eSign_stats )
{
  QString eSignStatusJson   = eSign_stats[ "eSignStatusJson" ];
  QString eSignStatusAll    = eSign_stats[ "eSignStatusAll" ];

  qDebug() << "In check_eSign_status_for_gmpReport_auto(): eSignStatusJson, eSignStatusAll -- "
	   << eSignStatusJson << eSignStatusAll;
    
    
  QJsonDocument jsonDocEsign = QJsonDocument::fromJson( eSignStatusJson.toUtf8() );
  if (!jsonDocEsign.isObject())
    {
      qDebug() << "to_eSign(): ERROR: eSignStatusJson: NOT a JSON Doc !!";
      return QString("Not JSON");
    }
  
  const QJsonValue &to_esign = jsonDocEsign.object().value("to_sign");
  const QJsonValue &esigned  = jsonDocEsign.object().value("signed");

  QJsonArray to_esign_array  = to_esign .toArray();
  QJsonArray esigned_array   = esigned  .toArray();


  //to_sign:
  if ( to_esign.isUndefined() || to_esign_array.size() == 0
       || !to_esign_array.size() || eSignStatusAll == "YES" )
    {
      qDebug() << "check_eSign_status(): All signatures have been collected; none left to e-sign !!";
      return QString("SIGNED");
    }

  //signed:
  if ( esigned.isUndefined() || esigned_array.size() == 0 || !esigned_array.size() )
    {
      qDebug() << "check_eSign_Status(): Nothing has been e-Signed yet !!!";
      return QString("NOT SIGNED");
    }
  else
    {
      qDebug() << "check_eSign_status(): Some parties have e-Signed already !!!";
      //DEBUG
      QStringList eSignees_current;
      for (int i=0; i < esigned_array.size(); ++i )
	{
	  foreach(const QString& key, esigned_array[i].toObject().keys())
	    {
	      QJsonObject newObj = esigned_array[i].toObject().value(key).toObject();
	      
	      qDebug() << "E-Signed - " << key << ": Comment, Decision, timeDate -- "
		       << newObj["Comment"]   .toString()
		       << newObj["Decision"]  .toString()
		       << newObj["timeDate"]  .toString();

	      QString current_reviewer = key;
	      QString current_reviewer_id = current_reviewer. section( ".", 0, 0 );

	      eSignees_current << key;
	      
	    }
	}
      //END DEBUG:
      qDebug() << "check_eSign_status(): so far, e-signed by: " << eSignees_current;
      if ( eSignees_current.contains( u_passed ) )
	{
	  return QString("SIGNED");
	}
      else
	{
	  return  QString("NOT SIGNED");
	}
    }
}


//Check eSign status for GMP Report for particular reviewer:
QLineEdit* US_eSignaturesGMP::check_eSign_status_for_gmpReport_auto( QString u_passed, QMap <QString, QString > eSign_stats )
{
  QLineEdit* le_stat = us_lineedit( "", 0, true );
  //QPalette *new_palette = new QPalette();
      
  QString eSignStatusJson   = eSign_stats[ "eSignStatusJson" ];
  QString eSignStatusAll    = eSign_stats[ "eSignStatusAll" ];

  qDebug() << "In check_eSign_status_for_gmpReport_auto(): eSignStatusJson, eSignStatusAll -- "
	   << eSignStatusJson << eSignStatusAll;
    
    
  QJsonDocument jsonDocEsign = QJsonDocument::fromJson( eSignStatusJson.toUtf8() );
  if (!jsonDocEsign.isObject())
    {
      qDebug() << "to_eSign(): ERROR: eSignStatusJson: NOT a JSON Doc !!";
      return le_stat;
    }
  
  const QJsonValue &to_esign = jsonDocEsign.object().value("to_sign");
  const QJsonValue &esigned  = jsonDocEsign.object().value("signed");

  QJsonArray to_esign_array  = to_esign .toArray();
  QJsonArray esigned_array   = esigned  .toArray();

  /****
  //to_sign:
  if ( to_esign.isUndefined() || to_esign_array.size() == 0
       || !to_esign_array.size() || eSignStatusAll == "YES" )
    {
      qDebug() << "check_eSign_status(): All signatures have been collected; none left to e-sign !!";

      le_stat -> setText( QString("SIGNED") );
      le_stat -> setStyleSheet( "QLineEdit { background-color:  rgb(50, 205, 50); }"); //green
      // new_palette->setColor(QPalette::Base, Qt::darkGreen);
      // new_palette->setColor(QPalette::Text, Qt::black);
      // le_stat->setPalette(*new_palette);

      return le_stat;
    }
  ***/

  //signed:
  if ( esigned.isUndefined() || esigned_array.size() == 0 || !esigned_array.size() )
    {
      qDebug() << "check_eSign_Status(): Nothing has been e-Signed yet !!!";

      le_stat -> setText( QString("NOT SIGNED") );
      le_stat -> setStyleSheet( "QLineEdit { background-color:  rgb(255, 255, 0); }"); //yellow
      return le_stat;
    }
  else
    {
      qDebug() << "check_eSign_status(): Some parties have e-Signed already !!!";
      //DEBUG
      QStringList eSignees_current;
      QMap< QString, QString > eSignees_current_decisions;
      for (int i=0; i < esigned_array.size(); ++i )
	{
	  foreach(const QString& key, esigned_array[i].toObject().keys())
	    {
	      QJsonObject newObj = esigned_array[i].toObject().value(key).toObject();
	      
	      qDebug() << "E-Signed - " << key << ": Comment, Decision, timeDate -- "
		       << newObj["Comment"]   .toString()
		       << newObj["Decision"]  .toString()
		       << newObj["timeDate"]  .toString();

	      QString current_reviewer = key;
	      QString current_reviewer_id = current_reviewer. section( ".", 0, 0 );

	      eSignees_current << key;
	      QString c_dec = newObj["Decision"]  .toString();
	      c_dec = ( c_dec.isEmpty() ) ? QString("Approve") : c_dec;
	      eSignees_current_decisions[ key ] = c_dec;
	    }
	}
      //END DEBUG:
      qDebug() << "check_eSign_status(): so far, e-signed by: " << eSignees_current;
      if ( eSignees_current.contains( u_passed ) )
	{
	  QString decsion_status = QString("SIGNED: ") + eSignees_current_decisions[ u_passed ];
	  le_stat -> setText( decsion_status );
	  if( decsion_status. contains("Approve") )
	    le_stat -> setStyleSheet( "QLineEdit { background-color:  rgb(50, 205, 50); }"); //green
	  else if ( decsion_status. contains("Reject") )
	    le_stat -> setStyleSheet( "QLineEdit { background-color:  rgb(210, 0, 0); }"); //red
	  return le_stat;
	}
      else
	{
	  le_stat -> setText( QString("NOT SIGNED") );
	  le_stat -> setStyleSheet( "QLineEdit { background-color:  rgb(255, 255, 0); }"); //yellow
	  return  le_stat;
	}
    }
}

//Check eSign status for GMP Report
QString  US_eSignaturesGMP::check_eSign_status_for_gmpReport( void )
{
  QMap <QString, QString > stats;
  QMap< QString, QString > eSign = read_autoflowGMPReportEsign_record( gmpRunID_eSign );
  QString eSignStatusJson   = eSign[ "eSignStatusJson" ];
  QString eSignStatusAll    = eSign[ "eSignStatusAll" ];
  eSignID_global            = eSign[ "ID" ];

  QJsonDocument jsonDocEsign = QJsonDocument::fromJson( eSignStatusJson.toUtf8() );
  if (!jsonDocEsign.isObject())
    {
      qDebug() << "to_eSign(): ERROR: eSignStatusJson: NOT a JSON Doc !!";
      return QString("");
    }
  
  const QJsonValue &to_esign = jsonDocEsign.object().value("to_sign");
  const QJsonValue &esigned  = jsonDocEsign.object().value("signed");

  QJsonArray to_esign_array  = to_esign .toArray();
  QJsonArray esigned_array   = esigned  .toArray();

  // //Palette of eStatus:
  // QPalette orig_pal = le_eSign_status->palette();
  // QPalette *new_palette = new QPalette();
  // new_palette->setColor(QPalette::Base, orig_pal.color(QPalette::Base));
  

  //to_sign:
  if ( to_esign.isUndefined() || to_esign_array.size() == 0
       || !to_esign_array.size() || eSignStatusAll == "YES" )
    {
      qDebug() << "check_eSign_status(): All signatures have been collected; none left to e-sign !!";
      
      le_eSign_status -> setText( "COMPLETED" );
      le_eSign_status -> setStyleSheet( "QLineEdit { background-color:  rgb(50, 205, 50); }"); //green
      pb_view_eSigns   -> setEnabled( true );
      
      return  QString("COMPLETED");
    }

  //signed:
  if ( esigned.isUndefined() || esigned_array.size() == 0 || !esigned_array.size() )
    {
      qDebug() << "check_eSign_Status(): Nothing has been e-Signed yet !!!";

      le_eSign_status -> setText( "NOT STARTED" );
      //le_eSign_status -> setStyleSheet( "QLineEdit { background-color:  rgb(210, 0, 0); }"); //red
      le_eSign_status -> setStyleSheet( "QLineEdit { background-color:  rgb(255, 255, 0); }"); //yellow
      pb_view_eSigns   -> setEnabled( true );

      return QString("NOT STARTED");
    }
  else
    {
      qDebug() << "check_eSign_status(): Some parties have e-Signed already !!!";
      //DEBUG
      QStringList eSignees_current;
      for (int i=0; i < esigned_array.size(); ++i )
	{
	  foreach(const QString& key, esigned_array[i].toObject().keys())
	    {
	      QJsonObject newObj = esigned_array[i].toObject().value(key).toObject();
	      
	      qDebug() << "E-Signed - " << key << ": Comment, Decision, timeDate -- "
		       << newObj["Comment"]   .toString()
		       << newObj["Decision"]  .toString()
		       << newObj["timeDate"]  .toString();

	      QString current_reviewer = key;
	      QString current_reviewer_id = current_reviewer. section( ".", 0, 0 );

	      eSignees_current << key;
	    }
	}
      //END DEBUG:
      qDebug() << "check_eSign_status(): so far, e-signed by: " << eSignees_current;

      le_eSign_status -> setText( "PARTIALLY COMPLETED" );
      le_eSign_status -> setStyleSheet( "QLineEdit { background-color:  rgb(95, 152, 238); }"); //blue
      // new_palette->setColor(QPalette::Base,Qt::blue);
      // new_palette->setColor(QPalette::Text,Qt::black);
      // le_eSign_status->setPalette(*new_palette);
      pb_view_eSigns   -> setEnabled( true );

      return  QString("PARTIALLY COMPLETED");
      
    }
}



//remove files by extension from dirPath
void US_eSignaturesGMP::remove_files_by_mask( QString dirPath, QStringList file_exts )
{
  QDir dir( dirPath );
  dir.setNameFilters(file_exts);
  dir.setFilter(QDir::Files);
  foreach( QString dirFile, dir.entryList() ) 
    {
      dir.remove(dirFile);
    }
}

//view report DB
void US_eSignaturesGMP::view_report_db ( )
{
  qDebug() << "Opening PDF (for downloaded from DB) at -- " << filePath_db;

  QFileInfo check_file( filePath_db );
  if (check_file.exists() && check_file.isFile())
    {
      //Open with OS's applicaiton settings ?
      QDesktopServices::openUrl(QUrl( filePath_db ));
    }
  else
    {
      QMessageBox::warning( this, tr( "Error: Cannot Open .PDF File" ),
			    tr( "%1 \n\n"
				"No such file or directory...") .arg( filePath_db ) );
    }
}

//view current e-Signatures
void US_eSignaturesGMP::view_eSignatures ( )
{
  QString fpath = filePath_db;
  fpath. replace( filePath_db.section('/', -1), "" );
  QString filePath_to_eSigns = fpath + "eSignatures.pdf";

  qDebug() << "Opening PDF for e-Signatures (either downloaded OR generated) at -- " << filePath_to_eSigns;
  
  QFileInfo check_file( filePath_to_eSigns );
  if (check_file.exists() && check_file.isFile())
    {
      //Open with OS's applicaiton settings ?
      QDesktopServices::openUrl(QUrl( filePath_to_eSigns ));
    }
  else
    {
      QMessageBox::warning( this, tr( "Error: Cannot Open .PDF File" ),
			    tr( "%1 \n\n"
				"No such file or directory...") .arg( filePath_to_eSigns ) );
    }
}

// Create a subdirectory if need be
bool US_eSignaturesGMP::mkdir( const QString& baseDir, const QString& subdir )
{
   QDir folder( baseDir );

   if ( folder.exists( subdir ) ) return true;

   if ( folder.mkdir( subdir ) ) return true;

   QMessageBox::warning( this,
      tr( "File error" ),
      tr( "Could not create the directory:\n" ) + baseDir + "/" + subdir );

   return false;
}


//eSign GMP Report
void US_eSignaturesGMP::esign_report( void )
{

  qDebug() << "Extracted .PDF of ORIGINAL GMP Report filepath -- " << filePath_db;
  qDebug() << ".PDF of the current eSign_filepath -- " << filePath_eSign;
  qDebug() << "temp debug -- ";
  
  //first, check if you (as logged in user) are among listed operators && reviewers
  auto db = US_DBProvider::open( this );

  if ( db->lastErrno() != US_DB2::OK )
  {
     QMessageBox::warning( this, tr( "LIMS DB Connection Problem" ), tr( "Could not connect to database \n" ) + db->lastError() );
     return;
  }


  QStringList qry;
  //Check user level && ID
  qry <<  QString( "get_user_info" );
  db->query( qry );
  db->next();
  int     u_ID    = db->value( 0 ).toInt();
  QString u_fname = db->value( 1 ).toString();
  QString u_lname = db->value( 2 ).toString();

  qDebug() << "eSign: user_id, gmpRunID_eSign -- "
	   << u_ID << gmpRunID_eSign;

  //The revision is read before the record: a write in between makes the signature refused as stale, never lost
  const US_GmpEsignSave::Mode esignMode = US_GmpEsignSave::chooseMode( db.get() );
  US_GmpEsignSave::Base       esignBase;
  if ( esignMode == US_GmpEsignSave::Atomic )
  {
     esignBase = US_GmpEsignSave::readBase( db.get(), gmpRunID_eSign.toInt() );
  }

  QMap< QString, QString > eSign = read_autoflowGMPReportEsign_record( gmpRunID_eSign );
  QString operatorListJson  = eSign[ "operatorListJson" ];
  QString reviewersListJson = eSign[ "reviewersListJson" ];
  QString approversListJson = eSign[ "approversListJson" ];
  QString eSignStatusJson   = eSign[ "eSignStatusJson" ];
  QString eSignStatusAll    = eSign[ "eSignStatusAll" ];
  QString eSignID           = eSign[ "ID" ];

  QJsonDocument jsonDocOperList = QJsonDocument::fromJson( operatorListJson .toUtf8() );
  QJsonDocument jsonDocRevList  = QJsonDocument::fromJson( reviewersListJson.toUtf8() );
  QJsonDocument jsonDocApprList = QJsonDocument::fromJson( approversListJson.toUtf8() );

  qDebug() << "eSign: operatorListJson, reviewersListJson, approversListJson, eSignStatusAll -- "
	   << operatorListJson << reviewersListJson << approversListJson << eSignStatusAll;

  QJsonDocument jsonDocEsign = QJsonDocument::fromJson( eSignStatusJson.toUtf8() );
  if (!jsonDocEsign.isObject())
    {
      qDebug() << "to_eSign(): ERROR: eSignStatusJson: NOT a JSON Doc !!";
      return;
    }
  
  const QJsonValue &to_esign = jsonDocEsign.object().value("to_sign");
  const QJsonValue &esigned  = jsonDocEsign.object().value("signed");

  QJsonArray to_esign_array  = to_esign .toArray();
  QJsonArray esigned_array   = esigned  .toArray();

  //to_sign:
  if ( to_esign.isUndefined() || to_esign_array.size() == 0
       || !to_esign_array.size() || eSignStatusAll == "YES" )
    {
      qDebug() << "to_eSign(): All signatures have been collected; noone left to e-sign !!";

      QMessageBox::information( this, tr( "GMP Report e-Signed" ),
				tr( "<font color='red'><b>ATTENTION:</b> </font>" 
				    "All parties e-Signed current GMP Report!" ));
				       
      return;
    }

  //Check if the person among reviewers, OR if the person already e-signed:
  //to_sign section:
  bool yesToSign = false;
  QStringList esignees_to_sign_before;
  QString current_esignee_in_order    = to_esign_array[ 0 ].toString();
  QString current_esignee_in_order_id = current_esignee_in_order. section( ".", 0, 0 );
  
  for (int i=0; i < to_esign_array.size(); ++i )
    {
      QString current_reviewer = to_esign_array[i].toString();
      QString current_reviewer_id = current_reviewer. section( ".", 0, 0 );

      if ( u_ID == current_reviewer_id.toInt() )
	{
	  yesToSign = true;
	  break;
	}
      else
	esignees_to_sign_before << current_reviewer;
    }

  //signed section:
  bool yesWasSigned = false;
  if ( esigned.isUndefined() || esigned_array.size() == 0 || !esigned_array.size() )
      qDebug() << "to_eSign(): Nothing has been e-Signed yet !!!";
  else
    {
      qDebug() << "to_eSign(): Some parties have e-Signed already !!!";
      for (int i=0; i < esigned_array.size(); ++i )
	{
	  foreach(const QString& key, esigned_array[i].toObject().keys())
	    {
	      QJsonObject newObj = esigned_array[i].toObject().value(key).toObject();
	      
	      qDebug() << "E-Signed - " << key << ": Comment, Decision, timeDate -- "
		       << newObj["Comment"]   .toString()
		       << newObj["Decision"]  .toString()
		       << newObj["timeDate"]  .toString();

	      QString current_reviewer = key;
	      QString current_reviewer_id = current_reviewer. section( ".", 0, 0 );

	      if ( u_ID == current_reviewer_id.toInt() )
		{
		  qDebug() << "Current user, " << key << ", has already e-Signed!";
		  yesWasSigned = true;
		  break;
		}
	    }
	}
    }
  //END of verifying user in toSign, has already e-Signed  ///////////

  QString msg_current_user;
  if ( !yesToSign )
    {
      if ( !yesWasSigned )
	{
	  //inform user he is NOT either operator || assigned reviewer
	  msg_current_user = tr("<font color='red'><b>ATTENTION:</b> </font>" 
				"You cannot e-Sign!<br><br>"
				"You are not among assigned operator(s), or reviewer(s)<br>"
				"for downloaded GMP Report.");
	}
      else
	{
	  msg_current_user = tr("<font color='red'><b>ATTENTION:</b> </font>" 
				"You cannot e-Sign more than once!<br><br>"
				"You have already e-Signed current GMP Report.");
	}
      
      QMessageBox::information( this, tr( "Not Eligible for e-Signing" ),
				msg_current_user );
      
      return;
    }

  //OK, now check if the current reviewer is the first in order;
  //If not, inform whom he/she needs to wait for....
  if ( u_ID != current_esignee_in_order_id.toInt() )
    {
      qDebug() << "u_ID, current_esignee_in_order_id -- "
	       << u_ID << current_esignee_in_order_id.toInt();
      qDebug() << "Current esignee, logged in user -- "
	       << u_ID << ". " << u_lname << ", " << u_fname << ",    "
	       << current_esignee_in_order;
      qDebug() << "E-Signees before the current one -- "
	       << esignees_to_sign_before;

      QMessageBox::information( this, tr( "Cannot e-Sign: Wrong Order" ),
				tr( "<font color='red'><b>WRONG E-SIGNING ORDER:</b> </font> <br>"
				    "You have to wait for the following reviewers to e-Sign before proceeding: <br><br>"
				    "<b>%1</b><br><br>"
				    "You will be notified by e-mail on e-Signing status.")
				.arg( esignees_to_sign_before.join(",") ) );
      return;
    }
  
  
  //QDialog for an e-Signee's Comment:
  QString user_esignee = u_lname + ", " + u_fname;
  // bool ok;
  // QString msg = QString(tr("e-Sign: comment by <b>%1</b>").arg( user_esignee ) );
  // QString default_text = QString(tr("e-Sign Comment: "));
  // QString comment_t    = QInputDialog::getText( this,
  // 						tr( "e-Sign Comment" ),
  // 						msg, QLineEdit::Normal, default_text, &ok );
  
  // if ( !ok )
  //   {
  //     qDebug() << "e-Signee refused to comment...";
  //     return;
  //   }

  US_Passwd   pw_at;
  QMap< QString, QString > gmp_esigning_map; 
  gmp_esigning_map  = pw_at.getPasswd_auditTrail( "GMP e-Signing Form", "Please fill out GMP e-Signing form:", user_esignee );
  
  int gmp_esigning_map_size = gmp_esigning_map.keys().size();
  qDebug() << "e-Signing map: " << gmp_esigning_map.keys() << gmp_esigning_map.keys().size() << gmp_esigning_map_size
           << gmp_esigning_map.keys().isEmpty() << gmp_esigning_map["User:"] << gmp_esigning_map["Comment:"]
           << gmp_esigning_map["Decision:"];

  if ( gmp_esigning_map_size == 0 ||  gmp_esigning_map.keys().isEmpty() ) 
    return;
  
  //OK, eSign downloaded GMP Report /////////////////////////////////////////////////////////////////////////
  //BEFORE writing, check if writing has been initiated, or completed from different session:
  int status_esign_unique = 0;
  qry. clear();
  qry << "autoflow_esigning_status"
      << gmpRunID_eSign;

  qDebug() << "Checking eSining autoflowStages -- " << qry;
  status_esign_unique = db->statusQuery( qry );

  qDebug() << "status_esign_unique -- " << status_esign_unique ;
  
  if ( !status_esign_unique )
    {
      QMessageBox::information( this,
				tr( "The e-Signature record can NOT be updated" ),
				tr( "The e-Signature record is currenlty being updated" 
				    "by other reviewer(s), operator(s) and/or approver(s).\n\n"
				    "Please try to e-Sign again later.") );
      return;
    }
  ///////////////////////////////////////////////////////////////////////////////////////////

  //Compose/Update eSignStatusJson && eSignStatusAll:
  QString eSignStatusAll_updated;
  QString                 eSignStatusJson_updated;
  US_GmpEsignSave::Report signReport;

  if ( esignMode == US_GmpEsignSave::Atomic && esignBase.valid )
  {
     //The server moves this user's entry from to_sign to signed, if the record is still at the revision read
     const QString                 timeDate   = QDateTime::currentDateTimeUtc().toString( "MM-dd-yyyy hh:mm:ss" ) + " (UTC)";
     const US_GmpEsignSave::Result signResult = US_GmpEsignSave::sign( db.get(),
                                                                       eSignID.toInt(),
                                                                       gmpRunID_eSign.toInt(),
                                                                       gmp_esigning_map["Comment:"],
                                                                       gmp_esigning_map["Decision:"],
                                                                       timeDate,
                                                                       esignBase.revision );
     signReport                               = US_GmpEsignSave::reportForSign( signResult );

     if ( signReport.done )
     {
        //The stored record is what the report is built from
        QMap<QString, QString> eSign_now = read_autoflowGMPReportEsign_record( gmpRunID_eSign );
        eSignStatusJson_updated          = eSign_now["eSignStatusJson"];
        eSignStatusAll_updated           = eSign_now["eSignStatusAll"];
     }
  }
  else
  {
     eSignStatusJson_updated = compose_updated_eSign_Json(
        u_ID, u_fname, u_lname, to_esign_array, esigned_array, gmp_esigning_map, eSignStatusAll_updated );

     qry.clear();
     qry << "update_gmp_review_record_by_esigner" << eSignID << gmpRunID_eSign << eSignStatusJson_updated << eSignStatusAll_updated;

     qDebug() << "e-Sign(): qry -- " << qry;

     signReport = US_GmpEsignSave::reportForLegacyStatus( db->statusQuery( qry ), db->lastError(), tr( "save the e-Signature" ) );
  }

  if ( !signReport.done )
  {
     //Nothing was signed: let others e-Sign, and tell the user
     qry.clear();
     qry << "autoflow_esigning_status_revert" << gmpRunID_eSign;
     db->query( qry );

     QMessageBox::warning( this, signReport.title, signReport.text );
     return;
  }

  //generate .PDF with e-Signatires page && write to Db
  QString html_eSignatures = write_pdf_eSignatures( filePath_db, eSignStatusJson_updated, operatorListJson, reviewersListJson, approversListJson );

  //merge original && e-Signatures page??: *****************************************************/
  /*** 
       do we need to do this at all?
       do we need to do this ONLY when ALL eSignatures collected??
       OR
       do we store eSignatures .PDF separately, in autoflowGMPReportEsign table??
   ***/
  //We need to paint new .PDF of the GMP report with e-Sigs out of html_string.html file:
  // QString baseDir = filePath_db;
  // baseDir. replace( filePath_db.section('/', -2), "" );
  // QString filePath_to_html = baseDir + "html_string.html";
  //QFile f_html( filePath_to_html );
  QFile f_html( filePath_db_html );
  qDebug() << "HTML filepath -- " << filePath_db_html;

  QString errMsg;
  QFileDevice::FileError err = QFileDevice::NoError;
  if (!f_html.open(QIODevice::ReadOnly))
    {
      errMsg = f_html.errorString();
      err    = f_html.error();
    }
  qDebug() << "HTML opening errors: " << errMsg;
  qDebug() << QString(" err %1").arg(err) ;
  
  
  if (f_html.open(QFile::ReadOnly | QFile::Text))
    return;

  // if ( f_html.open(QFile::ReadOnly) )
  //   return;
  
  qDebug() << "Painting && uploading updated .tar to DB!!!";
  
  QTextStream in_html(&f_html);
  QString html_assembled = in_html.readAll();
  qDebug() << "Size: " << f_html.size() << ", " << html_assembled;
  f_html.close();

  //Process html_assembled string: put correct images' pathnames:
  QRegularExpression rx("<img src=\"(.*)png\"");
  QRegularExpressionMatch rx_match = rx.match( html_assembled );
  qDebug() << "Captured regex, size(): " << rx_match.capturedTexts() << rx_match.capturedTexts().size();

  QString old_path = QString("");
  if ( !rx_match.capturedTexts()[0].isEmpty() )
    {
      QString path_t = rx_match.capturedTexts()[0].split(".png\"")[0];//.section('/', -1);
      path_t. replace( path_t.section('/',-1), "" );
      old_path = path_t. split("src=\"")[1];
      old_path.chop(1);
    }
  
  //Paths
  QString pathToNewTar = filePath_db_html;
  pathToNewTar. replace( filePath_db_html. section('/', -2), "" );
  QString tarFilename_t = pathToNewTar  + "GMP_Report_with_eSigs_goto_DB.tar";
  QString baseDir = pathToNewTar + folderRunName;
  
  qDebug() << "Image paths [old, new]: " << old_path << "\n" << baseDir;

  if ( !old_path.isEmpty() ) 
    html_assembled. replace( old_path, baseDir );
  
  //Extract info on the current e-Sinatures:
  QMap< QString, QMap< QString, QString>> eSigners_info =  json_to_qmap( eSignStatusJson_updated );

  //append HTML for eSigs:
  html_assembled += html_eSignatures;
  
  QTextDocument textDocument;
  textDocument.setHtml( html_assembled );
  
  qDebug() << "Default QtextDoc font: " << textDocument.defaultFont();
  QFont t_f = textDocument.defaultFont();
  t_f. setPointSize( 7 );
  textDocument. setDefaultFont( t_f );
  
  QPrinter printer(QPrinter::PrinterResolution);//(QPrinter::HighResolution);//(QPrinter::PrinterResolution);
  printer.setOutputFormat(QPrinter::PdfFormat);
  printer.setPageSize( QPageSize( QPageSize::Letter ) );
  
  printer.setOutputFileName( filePath_db );
  printer.setFullPage(true);
  
  printDocument(printer, &textDocument, eSigners_info); //, 0);
  qApp->processEvents();
  
  //Finally, re-upload GMP Report with eSigs to DB
  
  qDebug() << "Paths: \n"
	   << "baseDir: " << baseDir << "\n"
	   << "tarFilename_t: " << tarFilename_t << "\n"
	   << "subDirName: " <<  folderRunName  << "\n"
	   << "pathToNewTar[workDir]: " << pathToNewTar;
  
  qDebug() << "ID to be updated GMPReport record: " << autoflowGMPReport_id_selected.toInt();
  
  // //Also, remove eSignatures.pdf before archiving...[will be regenerated every time..]
  QDir w_dir( baseDir );
  if ( w_dir.remove( "html_string.html" ) )
    qDebug() << "HMTL removed !!";
  
  // qDebug() << "After removing eSignatures.pdf..";
  
  QProcess *process = new QProcess(this);
  process->setWorkingDirectory( pathToNewTar );
  process->start("tar", QStringList() << "-cvf" << tarFilename_t << folderRunName );
  process -> waitForFinished();
  process -> close();
  
  qApp->processEvents();

  int writeStatus = db->writeBlobToDB( tarFilename_t, QString( "upload_gmpReportData" ), autoflowGMPReport_id_selected.toInt() );

  if ( writeStatus == US_DB2::DBERROR )
    {
       QMessageBox::warning( this,
                             "Error",
                             "Error processing file:\n" + tarFilename_t + "\n" + db->lastError() + "\n" +
                                "Could not open file or no data \n" );
    }
  
  else if ( writeStatus != US_DB2::OK )
    {
       QMessageBox::warning( this, "Error", "returned processing file:\n" + tarFilename_t + "\n" + db->lastError() + "\n" );
    }
  
  qDebug() << "ESign status, upload updated GMP Report -- " << writeStatus; 
  
  qApp->processEvents();
        
  /********* END of merging .PDFs ***************************************************************/

  //Revert 'esigning' stage status back to DEFAULT for other reviewers to be able to e-sign:
  qry. clear();
  qry << "autoflow_esigning_status_revert"
      << gmpRunID_eSign;
  db->query( qry );
  /**********************************************************************************************/
  
  //update esign_status GUI elements:
  QString eSign_status = check_eSign_status_for_gmpReport();
  qDebug() << "Current eSigning Status -- " << eSign_status;

  //Also, in case of auto_mode, update e-signer status:
  if ( auto_mode )
    {
      QString current_reviewer_name =  QString::number( u_ID ) + ". " + u_lname + ", " + u_fname;
      QString obj_name = "status: " + current_reviewer_name;

      qDebug() << "u_ID, u_lname, u_fname, obj_name -- "
	       << u_ID << u_lname << u_fname << obj_name;
      QLineEdit * lineedit_u_status = NULL;
      lineedit_u_status = mainWidget_auto->findChild<QLineEdit *>(obj_name, Qt::FindDirectChildrenOnly);
      qDebug() << "widget identified ?" ;

      if ( lineedit_u_status != NULL )
	{
	  qDebug() << "YES, identified...";
	  QString l_status = QString("SIGNED: ") + gmp_esigning_map[ "Decision:" ];
	  lineedit_u_status-> setText( l_status );
	  if( l_status.contains("Approve"))
	    lineedit_u_status-> setStyleSheet( "QLineEdit { background-color:  rgb(50, 205, 50); }"); //green
	  else if (l_status.contains("Reject"))
	    lineedit_u_status -> setStyleSheet( "QLineEdit { background-color:  rgb(210, 0, 0); }"); //red
	}
    }
  
  //concluding msg:
  QString msg_f = QString( tr("<font color='red'><b>SUCCESS:</b> </font><br><br>"
			      "Operator | Reviewer | Approver <br><br>"
			      "<b>%1</b><br><br>"
			      "successfully e-Signed GMP report.")
			   .arg( user_esignee ) );
			
  if ( eSignStatusAll_updated == "YES" )
    msg_f += tr("<br><br>All parties e-Signed the report!"
		"<br><br>The e-Sign record will be moved to the history...");
  
  QMessageBox::information( this, tr( "Successful e-Signing" ),
			    msg_f );

  //Move to history
  if ( eSignStatusAll_updated == "YES" )
    {
       //Copy to history and delete the live record: one transaction on a current server, each status checked otherwise
       US_GmpEsignSave::Report archiveReport;
       if ( esignMode == US_GmpEsignSave::Atomic && esignBase.valid )
       {
          const US_GmpEsignSave::Base now = US_GmpEsignSave::readBase( db.get(), gmpRunID_eSign.toInt() );
          if ( now.valid )
          {
             archiveReport = US_GmpEsignSave::reportForArchive(
                US_GmpEsignSave::archive( db.get(), now.esignID, gmpRunID_eSign.toInt(), now.revision ) );
          }
          else
          {
             archiveReport.title = tr( "e-Signature Record Not Moved to History" );
             archiveReport.text  = tr( "The e-Signature record could not be read, so it was kept." );
          }
       }
       else
       {
          archiveReport = US_GmpEsignSave::archiveLegacy( db.get(), eSignID_global.toInt() );
       }

       if ( !archiveReport.done )
       {
          QMessageBox::warning( this, archiveReport.title, archiveReport.text );
       }
    }
}

//transform
QMap< QString, QMap< QString, QString>>  US_eSignaturesGMP::json_to_qmap( QString eSignStatusJson_updated )
{
  QMap< QString, QMap< QString, QString>> esigners_info;
  
  QJsonDocument jsonDoc = QJsonDocument::fromJson( eSignStatusJson_updated.toUtf8() );
  if (!jsonDoc.isObject())
    {
      qDebug() << "json_to_qmap(): eSignStatusJson: NOT a JSON Doc !!";
      return esigners_info;
    }
  
  const QJsonValue &to_esign = jsonDoc.object().value("to_sign");
  const QJsonValue &esigned  = jsonDoc.object().value("signed");

  QJsonArray to_esign_array  = to_esign .toArray();
  QJsonArray esigned_array   = esigned  .toArray();
  int r_counter = 0;
  
  for (int i=0; i < esigned_array.size(); ++i )
    {
      foreach(const QString& key, esigned_array[i].toObject().keys())
	{
	  QJsonObject newObj = esigned_array[i].toObject().value(key).toObject();

	  QString comment  = newObj["Comment"]   .toString();
	  QString decision = newObj["Decision"]  .toString();
	  QString timeDate = newObj["timeDate"]  .toString();
	  QString role = get_role_by_name( key );
	  
	  qDebug() << "E-Signed - " << key << ": Role, Comment, Decision, timeDate -- "
		   << role
		   << newObj["Comment"]   .toString()
		   << newObj["Decision"]  .toString()
		   << newObj["timeDate"]  .toString();

	  ++r_counter;
	  QString key1 = "(" + QString::number( r_counter ) + ") " + key;

	  esigners_info[ key1 ][ "Role"     ] = role;
	  esigners_info[ key1 ][ "Decision" ] = decision;
	  esigners_info[ key1 ][ "Comment"  ] = comment;
	  esigners_info[ key1 ][ "timeDate" ] = timeDate;
	}
    }
  
  return esigners_info;
}

QString US_eSignaturesGMP::get_role_by_name( QString u_name )
{
  QJsonDocument jsonDocOperList = QJsonDocument::fromJson( eSign_details_auto[ "operatorListJson" ] .toUtf8() );
  QString opers_a = get_assigned_oper_revs( jsonDocOperList );

  QJsonDocument jsonDocRevList  = QJsonDocument::fromJson( eSign_details_auto[ "reviewersListJson" ] .toUtf8() );
  QString revs_a = get_assigned_oper_revs( jsonDocRevList );

  QJsonDocument jsonDocApprList  = QJsonDocument::fromJson( eSign_details_auto[ "approversListJson" ] .toUtf8() );
  QString apprs_a = get_assigned_oper_revs( jsonDocApprList );

  QString role;
  if ( opers_a. contains( u_name ) )
    role = "Operator";
  else if ( revs_a. contains( u_name ) )
    role = "Reviewer";
  else if ( apprs_a. contains( u_name ) )
    role = "Approver";

  return role;

}

double US_eSignaturesGMP::mmToPixels(QPrinter& printer, int mm)
{
  return mm * 0.039370147 * printer.resolution();
}

void US_eSignaturesGMP::printDocument(QPrinter& printer, QTextDocument* doc, QMap< QString,
				      QMap< QString, QString>> eSigners_info ) //, QWidget* parentWidget)
{
  int textMargins = 12; // in millimeters
  
  QPainter painter( &printer );
  QSizeF pageSize = printer.pageLayout().paintRectPixels( printer.resolution() ).size(); // page size in pixels
  // Calculate the rectangle where to lay out the text
  const double tm = mmToPixels(printer, textMargins);
  const qreal footerHeight = painter.fontMetrics().height();
  const QRectF textRect(tm, tm, pageSize.width() - 2 * tm, pageSize.height() - 2 * tm - footerHeight);
  qDebug() << "textRect=, width, height: " << textRect << textRect.width() << textRect.height();
  qDebug() << "footerHeigh: " << footerHeight;
  doc->setPageSize(textRect.size());
  
  const int pageCount = doc->pageCount();

  QProgressDialog * progress_msg = new QProgressDialog ("Preparing .PDF...", QString(), 0, pageCount, this);
  progress_msg->setWindowFlags(Qt::Tool | Qt::WindowTitleHint | Qt::CustomizeWindowHint);
  progress_msg->setModal( true );
  progress_msg->setWindowTitle(tr("Printing..."));
  QFont font_d  = progress_msg->property("font").value<QFont>();
  QFontMetrics fm(font_d);
  int pixelsWide = fm.horizontalAdvance( progress_msg->windowTitle() );
  qDebug() << "Progress_msg: pixelsWide -- " << pixelsWide;
  progress_msg ->setMinimumWidth( pixelsWide*2 );
  progress_msg->adjustSize();
  progress_msg->setAutoClose( false );
  progress_msg->setValue( 0 );
  progress_msg->show();
  qApp->processEvents();
  
  bool firstPage = true;
  for (int pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {

      progress_msg->setValue( pageIndex );
      if (!firstPage)
	printer.newPage();
      
      paintPage( printer, pageIndex, pageCount, &painter, doc, textRect, footerHeight, eSigners_info );
      firstPage = false;
    }
  progress_msg->close();
}


void US_eSignaturesGMP::paintPage(QPrinter& printer, int pageNumber, int pageCount,
				  QPainter* painter, QTextDocument* doc,
				  const QRectF& textRect, qreal footerHeight,
				  QMap< QString, QMap< QString, QString>> eSigners_info )
{
  int borderMargins = 10;  // in millimeters
  qDebug() << "Printing page" << pageNumber;
  const QSizeF pageSize = printer.pageLayout().fullRectPixels( printer.resolution() ).size();
  qDebug() << "pageSize=" << pageSize;
  qDebug() << "printerResolution=" << printer.resolution();
  
  const double bm = mmToPixels(printer, borderMargins);
  const QRectF borderRect(bm, bm, pageSize.width() - 2 * bm, pageSize.height() - 2 * bm);
  //painter->drawRect(borderRect);
  
  painter->save();
  // textPageRect is the rectangle in the coordinate system of the QTextDocument, in pixels,
  // and starting at (0,0) for the first page. Second page is at y=doc->pageSize().height().
  const QRectF textPageRect(0, pageNumber * doc->pageSize().height(), doc->pageSize().width(), doc->pageSize().height());
  // Clip the drawing so that the text of the other pages doesn't appear in the margins
  painter->setClipRect(textRect);
  // Translate so that 0,0 is now the page corner
  painter->translate(0, -textPageRect.top());
  // Translate so that 0,0 is the text rect corner
  painter->translate(textRect.left(), textRect.top());

  // qDebug() << "Painter's settings: font, metrics -- "
  // 	   << painter->fontMetrics()
  // 	   << painter->fontInfo()
  // 	   << painter->font();

  qDebug() << "Painter's settings: font, metrics -- "
	   << painter->fontInfo().family()
	   << painter->fontInfo().pointSizeF()
	   << painter->fontInfo().pointSize();
  
  doc->drawContents(painter,textPageRect); //add second params, OR it appears to draw full QTextDoc.... (huge sizes)
  painter->restore();

  //Process eSigners_info QMap:
  QStringList esigners_footer;
  //NOTE: will be an order sorted by event, NOT alphabetically!!!
  QStringList esigner_list = eSigners_info.keys();
  
  int eSigners_number = esigner_list.size();
  for ( int i=0; i< eSigners_number; ++i )
    {
      QString esigner  = esigner_list[i];
      QString role     = eSigners_info[ esigner ][ "Role" ];
      QString decision = eSigners_info[ esigner ][ "Decision" ];
      QString comment  = eSigners_info[ esigner ][ "Comment" ];
      QString timeDate = eSigners_info[ esigner ][ "timeDate" ];

      // QString c_es = esigner.split(".")[1].trimmed() + "; ID: " + esigner.split(".")[0].trimmed()
      // 	+ "; Role: " + role + "; e-Signed on: " + timeDate;
      QString c_es = esigner.split(".")[1].trimmed()
	//+ "; Comment: " + comment
	+ "; Role: " + role + "; e-Signed (" + decision + ") on: " + timeDate;
      esigners_footer << c_es;
    }
  QString es_footer = esigners_footer.join("\n");
  
  // Footer: e-Signer comment && page number
  QRectF footerRect = textRect;
  footerRect.setTop(textRect.bottom());
  footerRect.setHeight( eSigners_number*footerHeight ); //will a parameter on #of lines (footer height, depending on # reviewers...)

  painter->setPen(Qt::blue);
  QFont pfont = painter -> font();
  qDebug() << "Paint page: painter: pixelSize(), pointSize() -- "
	   << pfont. pixelSize()
	   << pfont. pointSize();
  int original_pfont_size = pfont. pointSize();
  pfont. setPointSize( int ( original_pfont_size * 0.8 ) );
  painter-> setFont(pfont);
  
  painter->drawText(footerRect, Qt::AlignLeft, es_footer );
  //painter->drawText(footerRect, Qt::AlignLeft, QObject::tr( esigners_footer.join("\n") ) );
  painter->drawText(footerRect, Qt::AlignVCenter | Qt::AlignRight, QObject::tr("Page %1/%2").arg(pageNumber+1).arg(pageCount));

  // Footer: page number or "end"
  // if (pageNumber == pageCount - 1)
  //   painter->drawText(footerRect, Qt::AlignLeft, QObject::tr("Footer to be passed by e-Signers"));
  // else
  //   painter->drawText(footerRect, Qt::AlignVCenter | Qt::AlignRight, QObject::tr("Page %1/%2").arg(pageNumber+1).arg(pageCount));

  //and restore painter's font:
  pfont. setPointSize( original_pfont_size );
  painter-> setFont(pfont);
}

//Compose /Update eSignStatusJson: for SA
//Compose /Update eSignStatusJson:
QString US_eSignaturesGMP::compose_updated_eSign_Json( int u_ID, QString u_fname, QString u_lname,
						       QJsonArray to_esign_array,  QJsonArray esigned_array,
						       QMap< QString, QString > gmp_esigning_map, QString& eSignStatusAll_updated )
{
  QString comment_esignee  = gmp_esigning_map[ "Comment:" ];
  QString decision_esignee = gmp_esigning_map[ "Decision:" ];

  // "to_sign" section: everybody except the current e-signee
  QStringList to_sign_left;
  QString     current_esignee_name;

  for (int i=0; i < to_esign_array.size(); ++i )
    {
       QString current_reviewer    = to_esign_array[i].toString();
       QString current_reviewer_id = current_reviewer.section( ".", 0, 0 );

       qDebug() << "Curr reviewer: " << current_reviewer;

       if ( u_ID == current_reviewer_id.toInt() )
       {
          current_esignee_name = current_reviewer;
          continue;
       }

       to_sign_left << current_reviewer;
    }

    if ( current_esignee_name.isEmpty() ) //should not happen: current user not in "to_sign"
    {
       current_esignee_name = personLabel( u_ID, u_fname, u_lname );
    }

    //update global e-Sign status:
    eSignStatusAll_updated = to_sign_left.isEmpty() ? "YES" : "NO";

    // "signed" section: the existing ones, plus the current e-signee
    QJsonObject current_esignee_data;
    current_esignee_data["Comment"]  = comment_esignee;
    current_esignee_data["Decision"] = decision_esignee; //(APPROVE | REJECT)
    current_esignee_data["timeDate"] = QDateTime::currentDateTimeUtc().toString( "MM-dd-yyyy hh:mm:ss" ) + " (UTC)";

    QJsonObject current_esignee;
    current_esignee[current_esignee_name] = current_esignee_data;

    QJsonArray esigned_updated = esigned_array; //existing e-signees stay untouched
    esigned_updated.append( current_esignee );

    return buildEsignStatusJson( to_sign_left, esigned_updated );
}


//write .PDF eSignatures page
QString US_eSignaturesGMP::write_pdf_eSignatures( QString filePath, QString eSignStatusJson_upd,
					       QString operList, QString revList, QString apprList )
{
  QString fpath = filePath;
  fpath. replace( filePath.section('/', -1), "" );
  qDebug() << "Writing .PDF: basename -- " << fpath;

  //html string
  QString html_assembled = tr( "<p class=\"pagebreak \">\n");
  html_assembled += tr("<h2 align=left>Electronic Signatures:</h2>" );

  //Parse JSON
  QJsonDocument jsonDocEsign = QJsonDocument::fromJson( eSignStatusJson_upd.toUtf8() );
  if (!jsonDocEsign.isObject())
    {
      qDebug() << "write_pdf_eSigns(): ERROR: eSignStatusJson_upd: NOT a JSON Doc !!";
      html_assembled. clear();
      return html_assembled;
    }
  
  const QJsonValue &to_esign = jsonDocEsign.object().value("to_sign");
  const QJsonValue &esigned  = jsonDocEsign.object().value("signed");

  QJsonArray to_esign_array  = to_esign .toArray();
  QJsonArray esigned_array   = esigned  .toArray();

  int eSigner_counter = 0;
  for (int i=0; i < esigned_array.size(); ++i )
    {
      foreach(const QString& key, esigned_array[i].toObject().keys())
	{
	  QJsonObject newObj = esigned_array[i].toObject().value(key).toObject();
	  ++eSigner_counter;

	  //role
	  QString eSigner_role;
	  if ( operList. contains( key ) )
	    eSigner_role = "Operator";
	  else if ( revList. contains( key ) )
	    eSigner_role = "Reviewer";
	  else if ( apprList. contains( key ) )
	    eSigner_role = "Approver";
	    
	  qDebug() << "write_pdf_eSign() -- " << key
		   << ": Comment, Decision, timeDate, eSigner_role -- "
		   << newObj["Comment"]   .toString()
		   << newObj["Decision"]  .toString()
		   << newObj["timeDate"]  .toString()
		   << eSigner_role;

	  QString eSigner = (key. split(".")[1]).trimmed();
	  //eSigner
	  html_assembled += tr( "<h3 style=\"margin-left:10px\">%1. %2</h3>" )
	    .arg( QString::number( eSigner_counter ) )
	    .arg( eSigner );

	  QString eStatus;
	  if ( newObj["Decision"].toString().contains("NOT SIGNED") ) 
	    eStatus = "<td style=\"color:rgb(139, 128, 0);\"><b><i>" + newObj["Decision"].toString() + "</i></b></td>";
	  else
	    {
	      if ( newObj["Decision"].toString().contains("Approve"))
		eStatus = "<td style=\"color:green;\"><b><i>" + newObj["Decision"].toString() + "</i></b></td>";
	      else if ( newObj["Decision"].toString().contains("Reject") )
		eStatus = "<td style=\"color:red;\"><b><i>" + newObj["Decision"].toString() + "</i></b></td>";
	    }
	  
	  //details
	  html_assembled += tr(
			       "<table style=\"margin-left:30px\">"
			       "<tr><td>Role:        </td> <td> %1 </td></tr>"
			       "<tr><td>Status:      </td>      %2      </tr>"
			       "<tr><td>Comment:     </td> <td> %3 </td></tr>"
			       "<tr><td>e-Signed at: </td> <td> %4 </td></tr>"
			       "</table>"
			       )
	    .arg( eSigner_role )                                      //1
	    .arg( eStatus )                                           //2
	    .arg( newObj["Comment"]   .toString() )                   //3
	    .arg( newObj["timeDate"]  .toString() )                   //4
	    ;
	}
    }
  
  
  //write .PDF   
  QTextDocument document;
  document.setHtml( html_assembled );
  
  QPrinter printer(QPrinter::PrinterResolution);
  printer.setOutputFormat(QPrinter::PdfFormat);
  printer.setPageSize( QPageSize( QPageSize::Letter ) );
  
  filePath_eSign  = fpath + "eSignatures.pdf";
  
  printer.setOutputFileName( filePath_eSign );
  printer.setFullPage(true);
  printer.setPageMargins( QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter );
  
  document.print(&printer);
  qApp->processEvents();

  //Write to autoflowGMPReportEsign table as blob
  write_download_eSignatures_DB( filePath_db, "upload_gmpReportEsignData" );
  qApp->processEvents();

  return html_assembled;
  
}

//write blob of eSignatures page
void US_eSignaturesGMP::write_download_eSignatures_DB( QString filePath, QString proc_name )
{
  QString fpath = filePath;
  fpath. replace( filePath.section('/', -1), "" );
  qDebug() << "Writing basename -- " << fpath;

  QString final_fpath = fpath + "eSignatures.pdf";
   
  qDebug() << "write_eSignatures_DB():: Writing Blob of final_fpath, eSignID -- "
	   << final_fpath << eSignID_global.toInt();

  auto db = US_DBProvider::open( this );

  if ( db->lastErrno() != US_DB2::OK )
  {
     QMessageBox::warning( this, tr( "Connection Problem" ), tr( "Could not connect to database \n" ) + db->lastError() );
     return;
  }

  QStringList qry;
  
  int writeStatus;

  if ( proc_name. contains("upload") )
     writeStatus = db->writeBlobToDB( final_fpath, proc_name, eSignID_global.toInt() );
  if ( proc_name. contains("download") )
     writeStatus = db->readBlobFromDB( final_fpath, proc_name, eSignID_global.toInt() );


  if ( writeStatus == US_DB2::DBERROR )
    {
       QMessageBox::warning( this,
                             "Error",
                             "Error processing file:\n" + filePath_eSign + "\n" + db->lastError() + "\n" +
                                "Could not open file or no data \n" );
    }
  
  else if ( writeStatus != US_DB2::OK )
    {
       QMessageBox::warning( this, "Error", "returned processing file:\n" + filePath_eSign + "\n" + db->lastError() + "\n" );
    }
}
