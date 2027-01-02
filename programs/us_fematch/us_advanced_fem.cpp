//! \file us_advanced_fem.cpp

#include "us_advanced_fem.h"
#include "us_fematch.h"
#include "us_settings.h"
#include "us_gui_settings.h"

#include <QStandardItemModel>

// constructor:  advanced analysis control widget
US_AdvancedFem::US_AdvancedFem( US_Model* amodel,
   QMap< QString, QString >& adv_vals, QWidget* p ) :
   US_WidgetsDialog( p, Qt::WindowFlags() ), parmap( adv_vals )
{
   model          = amodel;
   parentw        = p;

   setObjectName( "US_AdvancedFem" );
   setPalette( US_GuiSettings::frameColor() );
   setFont( QFont( US_GuiSettings::fontFamily(), US_GuiSettings::fontSize() ) );

   // lay out the GUI
   setWindowTitle( tr( "FeMatch Advanced Controls" ) );

   mainLayout      = new QGridLayout( this );

   mainLayout->setSpacing        ( 2 );
   mainLayout->setContentsMargins( 2, 2, 2, 2 );

   QLabel* lb_analysis   = us_banner( tr( "Advanced Analysis"          ) );
   QLabel* lb_simpoints  = us_label(  tr( "Simulation Points:"         ) );
   QLabel* lb_bandvolume = us_label( tr( "Band-loading Volume (" ) + QString( QChar( 181 ) ) + "L):" );
   QLabel* lb_parameter  = us_label(  tr( "Parameter:"                 ) );

   ct_simpoints  = us_counter( 3, 0, 10000,   1 );
   if ( parmap.contains( "simpoints" ) )
   {
      ct_simpoints->setValue( parmap["simpoints"].toDouble() );
   }
   ct_bandvolume = us_counter( 3, 0, 20, 15 );
   if ( parmap.contains( "bandvolume" ) )
   {
      ct_bandvolume->setValue( parmap["bandvolume"].toDouble() * 1000.0 );
   }
   ct_parameter  = us_counter( 2, 1,  50,     1 );
   if ( parmap.contains( "parameter" ) )
   {
      ct_parameter->setValue( parmap["parameter"].toDouble() );
   }

   cb_mesh      = us_comboBox();
   cb_mesh->addItem( "Adaptive Space Time Mesh (ASTFEM)" );
   cb_mesh->addItem( "Claverie Mesh"                     );
   cb_mesh->addItem( "Moving Hat Mesh"                   );
   cb_mesh->addItem( "File: \"$ULTRASCAN/mesh.dat\""     );
   cb_mesh->addItem( "AST Finite Volume Method (ASTFVM)" );
   // The file-defined mesh does not work, so it is listed but cannot be chosen
   QStandardItemModel* mesh_items = qobject_cast<QStandardItemModel*>( cb_mesh->model() );
   mesh_items->item( 3 )->setEnabled( false );
   mesh_items->item( 3 )->setToolTip( tr( "Custom file meshes are currently disabled (ehb54/ultrascan-tickets#1537)." ) );
   if ( parmap.contains( "meshtype" ) )
   {
      const QString mtyp    = parmap["meshtype"];
      int           meshIdx = 0;
      if ( mtyp.contains( "Claverie" ) )
      {
         meshIdx = 1;
      }
      else if ( mtyp.contains( "Moving Hat" ) )
      {
         meshIdx = 2;
      }
      else if ( mtyp.contains( "ASTFVM" ) )
      {
         meshIdx = 4;
      }
      if ( meshIdx >= 0 && meshIdx < cb_mesh->count() )
      {
         cb_mesh->setCurrentIndex( meshIdx );
      }
   }

   cb_grid      = us_comboBox();
   cb_grid->addItem( "Moving Time Grid"                  );
   cb_grid->addItem( "Constant Time Grid"                );
   if ( parmap.contains( "gridtype" ) )
   {
      const QString gtyp    = parmap["gridtype"];
      int           gridIdx = 0;
      if ( gtyp.contains( "Constant" ) )
      {
         gridIdx = 1;
      }
      if ( gridIdx >= 0 && gridIdx < cb_grid->count() )
      {
         cb_grid->setCurrentIndex( gridIdx );
      }
   }

   const US_FeMatch* fematch = qobject_cast<const US_FeMatch*>( p );
   const bool        requireAstfvm =
      ( fematch != nullptr && fematch->requires_astfvm() ) ||
      ( model != nullptr &&
        ( model->coSedSolute >= 0 ||
          ( !model->components.isEmpty() && ( model->components[0].sigma != 0.0 || model->components[0].delta != 0.0 ) ) ) );
   if ( requireAstfvm )
   {
      cb_mesh->setCurrentIndex( 4 );
      cb_mesh->setEnabled( false );
      cb_grid->setCurrentIndex( 0 );
      cb_grid->setEnabled( false );
   }

   const bool hasAssociations = ( model != nullptr && !model->associations.isEmpty() );
   if ( hasAssociations )
   {
      const QString refusal = tr( "ASTFVM does not support reacting/associating models." );
      if ( requireAstfvm )
      { // The solver stays chosen; the run will be refused
         cb_mesh->setToolTip( refusal );
         cb_grid->setToolTip( refusal );
      }
      else
      {
         mesh_items->item( 4 )->setEnabled( false );
         mesh_items->item( 4 )->setToolTip( refusal );
         if ( cb_mesh->currentIndex() == 4 )
         {
            cb_mesh->setCurrentIndex( 0 );
         }
      }
   }

   QPushButton* pb_help    = us_pushbutton( tr( "Help" ) );
   QPushButton* pb_cancel  = us_pushbutton( tr( "Cancel" ) );
   QPushButton* pb_accept  = us_pushbutton( tr( "Accept" ) );

   int row      = 0;
   mainLayout->addWidget( lb_analysis,     row++, 0, 1, 6 );
   mainLayout->addWidget( lb_simpoints,    row,   0, 1, 3 );
   mainLayout->addWidget( ct_simpoints,    row++, 3, 1, 3 );
   mainLayout->addWidget( lb_bandvolume,   row,   0, 1, 3 );
   mainLayout->addWidget( ct_bandvolume,   row++, 3, 1, 3 );
   mainLayout->addWidget( lb_parameter,    row,   0, 1, 3 );
   mainLayout->addWidget( ct_parameter,    row++, 3, 1, 3 );
   mainLayout->addWidget( cb_mesh,         row++, 0, 1, 6 );
   mainLayout->addWidget( cb_grid,         row++, 0, 1, 6 );
   mainLayout->addWidget( pb_help,         row,   0, 1, 2 );
   mainLayout->addWidget( pb_cancel,       row,   2, 1, 2 );
   mainLayout->addWidget( pb_accept,       row++, 4, 1, 2 );

   ct_simpoints->setSingleStep( 5 );
   ct_bandvolume->setSingleStep( 0.1 );
   ct_parameter->setSingleStep( 1 );

   connect( pb_help,    &QAbstractButton::clicked,
            this,       &US_AdvancedFem::help );
   connect( pb_cancel,  &QAbstractButton::clicked,
            this,       &QDialog::reject );
   connect( pb_accept,  &QAbstractButton::clicked,
            this,       &US_AdvancedFem::done );

qDebug() << "AdvF:Pre-adjust size" << size();
   adjustSize();
qDebug() << "AdvF:Post-adjust size" << size();
   resize( 400, 150 );
qDebug() << "AdvF:Post-resize size" << size();
   qApp->processEvents();
}

// private slot to pass parameters then close with an accepted() signal
void US_AdvancedFem::done( void )
{
   parmap[ "simpoints"  ] = QString::number( ct_simpoints ->value() );
   parmap["bandvolume"]   = QString::number( ct_bandvolume->value() / 1000.0 );
   parmap[ "parameter"  ] = QString::number( ct_parameter ->value() );

   // A choice the solver requires is shown but not the user's: leave what is stored
   if ( cb_mesh->isEnabled() )
   {
      parmap["meshtype"] = cb_mesh->currentText();
      parmap["modified"] = "true";
   }

   if ( cb_grid->isEnabled() )
   {
      parmap["gridtype"] = cb_grid->currentText();
      parmap["modified"] = "true";
   }

   accept();
}

