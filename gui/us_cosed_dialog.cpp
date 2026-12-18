//! \file us_cosed_dialog.cpp

#include "us_cosed_dialog.h"
#include "us_constants.h"
#include "us_gui_settings.h"
#include "us_notify.h"

#include <QDoubleValidator>
#include <QLocale>
#include <cmath>
#include <utility>

void chainTabOrder( const QList<QWidget*>& widgets )
{
   QList<QWidget*> valid;
   valid.reserve( widgets.size() );
   for ( QWidget* widget : widgets )
   {
      if ( widget != nullptr )
      {
         valid << widget;
      }
   }
   if ( valid.size() < 2 )
   {
      return;
   }
   if ( valid.size() >= 3 )
   {
      // Ensure valid[0] is not followed by valid.last() across the root wrap,
      // then insert valid.last()..valid[1] immediately after valid[0] so the
      // entire chain sits on valid[0]'s side of the root focus ring.
      QWidget::setTabOrder( valid.first(), valid.at( 1 ) );
      for ( int ii = valid.size() - 1; ii >= 1; --ii )
      {
         QWidget::setTabOrder( valid.first(), valid.at( ii ) );
      }
      return;
   }
   QWidget::setTabOrder( valid.first(), valid.at( 1 ) );
}

namespace
{
QString formatComponentList( const QList<US_CosedComponent>& comps )
{
   QString formatted;
   for ( int ii = 0; ii < comps.count() - 1; ++ii )
   {
      const US_CosedComponent& cosed = comps.at( ii );
      if ( ii != 0 )
      {
         formatted += ", ";
      }
      formatted += cosed.name + " (" + QString::number( cosed.conc * 1000.0, 'f', 3 ) + " mM)";
   }
   if ( !comps.isEmpty() )
   {
      const US_CosedComponent& cosed = comps.last();
      if ( comps.count() > 1 )
      {
         formatted += " and ";
      }
      formatted += cosed.name + " (" + QString::number( cosed.conc * 1000.0, 'f', 3 ) + " mM)";
   }
   return formatted;
}

QDoubleValidator* makeDoubleValidator( QObject* parent )
{
   auto* validator = new QDoubleValidator( parent );
   validator->setLocale( QLocale::c() );
   return validator;
}

// 15 significant digits reproduce any value typed with up to 15, also after a unit scaling
QString prefillText( double value )
{
   return std::isfinite( value ) ? QString::number( value, 'g', 15 ) : QString();
}

bool isValidDouble( const QLineEdit* edit )
{
   if ( edit == nullptr || edit->text().isEmpty() )
   {
      return false;
   }
   bool         ok  = false;
   const double val = edit->text().toDouble( &ok );
   return ok && std::isfinite( val );
}

bool allValidDoubles( const QList<const QLineEdit*>& edits )
{
   for ( const QLineEdit* edit : edits )
   {
      if ( !isValidDouble( edit ) )
      {
         return false;
      }
   }
   return true;
}
} // namespace

US_BaseBufferRequester::US_BaseBufferRequester( QMap<QString, US_CosedComponent>& base_comps_, double* dens, double* visc ) :
    US_WidgetsDialog( nullptr, Qt::WindowFlags() ),
    density( dens ),
    viscosity( visc ),
    base_comps( base_comps_ )
{
   setWindowTitle( tr( "Cosedimenting Buffer Loader Dialog" ) );
   setPalette( US_GuiSettings::frameColor() );

   main = new QGridLayout( this );
   main->setSpacing( 2 );
   main->setContentsMargins( 2, 2, 2, 2 );

   const QString buffer_list      = formatComponentList( base_comps.values() );
   const QString description_text = tr( "The base of the buffer is a solution, containing " ) + buffer_list + ".\n\n" +
                                    tr( "Please enter the density and viscosity of this solution.\n" ) +
                                    tr( "Click the \"Accept\" button to load the entered values.\n" ) +
                                    tr( "Click the \"Cancel\" button to exit this dialog." );
   lb_description = us_banner( description_text );
   lb_description->setAlignment( Qt::AlignVCenter | Qt::AlignLeft );
   lb_density   = us_label( tr( "Density (20" ) + DEGC + tr( ", g/cm<sup>3</sup>):" ) );
   lb_viscosity = us_label( tr( "Viscosity (20" ) + DEGC + tr( ", cP):" ) );
   // A base component finalized by an earlier Accept holds the base values; show them again
   QString density_text;
   QString viscosity_text;
   for ( const US_CosedComponent& base_comp : std::as_const( base_comps ) )
   {
      if ( !base_comp.GUID.isEmpty() && base_comp.dens_coeff[0] > 0.0 && base_comp.visc_coeff[0] > 0.0 )
      {
         density_text   = prefillText( base_comp.dens_coeff[0] );
         viscosity_text = prefillText( base_comp.visc_coeff[0] );
         break;
      }
   }
   le_density   = us_lineedit( density_text );
   le_viscosity = us_lineedit( viscosity_text );
   le_density->setValidator( makeDoubleValidator( this ) );
   le_viscosity->setValidator( makeDoubleValidator( this ) );

   int row = 0;
   main->addWidget( lb_description, row++, 0, 1, 4 );
   main->addWidget( lb_density, row, 0, 1, 2 );
   main->addWidget( le_density, row++, 2, 1, 2 );
   main->addWidget( lb_viscosity, row, 0, 1, 2 );
   main->addWidget( le_viscosity, row++, 2, 1, 2 );

   QPushButton* pb_cancel = us_pushbutton( tr( "Cancel" ) );
   pb_accept              = us_pushbutton( tr( "Accept" ) );
   main->addWidget( pb_cancel, row, 0, 1, 2 );
   main->addWidget( pb_accept, row, 2, 1, 2 );
   pb_accept->setEnabled( false );
   chainTabOrder( { le_density, le_viscosity, pb_cancel, pb_accept } );
   connect( pb_cancel, &QAbstractButton::clicked, this, &US_BaseBufferRequester::cancelled );
   connect( pb_accept, &QAbstractButton::clicked, this, &US_BaseBufferRequester::accept );
   connect( le_density, &QLineEdit::textChanged, this, &US_BaseBufferRequester::edit );
   connect( le_viscosity, &QLineEdit::textChanged, this, &US_BaseBufferRequester::edit );
   edit();
}

void US_BaseBufferRequester::cancelled()
{
   QDialog::reject();
}

void US_BaseBufferRequester::accept()
{
   bool         dens_ok = false;
   bool         visc_ok = false;
   const double dens    = le_density->text().toDouble( &dens_ok );
   const double visc    = le_viscosity->text().toDouble( &visc_ok );
   if ( !dens_ok || !visc_ok || !std::isfinite( dens ) || !std::isfinite( visc ) || dens <= 0.0 || visc <= 0.0 )
   {
      US_Notify::warning( this, tr( "Invalid Input" ), tr( "Please enter positive numeric values for density and viscosity." ) );
      return;
   }
   *viscosity = visc;
   *density   = dens;
   QDialog::accept();
}

void US_BaseBufferRequester::edit()
{
   pb_accept->setEnabled( allValidDoubles( { le_density, le_viscosity } ) );
}

US_CosedComponentRequester::US_CosedComponentRequester( QMap<QString, US_CosedComponent>& base_comps_,
                                                        QList<US_CosedComponent>&         excess_comps_,
                                                        US_CosedComponent*                comp_ ) :
    US_WidgetsDialog( nullptr, Qt::WindowFlags() ),
    base_comps( base_comps_ ),
    excess_comps( excess_comps_ ),
    comp( comp_ )
{
   setWindowTitle( tr( "Cosedimenting Component Loader Dialog" ) );
   setPalette( US_GuiSettings::frameColor() );

   main = new QGridLayout( this );
   main->setSpacing( 2 );
   main->setContentsMargins( 2, 2, 2, 2 );

   const QString buffer_list = formatComponentList( base_comps.values() );
   const QString excess_list = formatComponentList( excess_comps );
   const QString description_text =
      tr( "The cosedimenting component " ) + comp->name + tr( " is cosedimenting in a solution out of " ) + excess_list + ".\n\n" +
      tr(
         "Please enter the sedimentation and diffusion coefficient as well as the vbar for the component in this solution at 20" ) +
      DEGC + ".\n" + tr( "Additionally the density and viscosity coefficients for this component as a mixture with " ) +
      buffer_list + tr( " should be entered.\n\n" ) + tr( "Click the \"Accept\" button to load the entered values.\n" ) +
      tr( "Click the \"Cancel\" button to exit this dialog." );
   lb_description = us_banner( description_text );
   lb_description->setAlignment( Qt::AlignVCenter | Qt::AlignLeft );
   lb_sedimentation = us_label( tr( "Sedimentation coefficient (20" ) + DEGC + tr( ", S):" ) );
   lb_vbar          = us_label( tr( "Vbar (20" ) + DEGC + tr( ", cm<sup>3</sup>/g):" ) );
   lb_diffusion     = us_label( tr( "Diffusion Coefficient (20" ) + DEGC + tr( ", cm<sup>2</sup>/s):" ) );
   lb_visc          = us_banner( tr( "Viscosity Coefficients (20" ) + DEGC + tr( ", c in M, unscaled)" ) );
   lb_dens          = us_banner( tr( "Density Coefficients (20" ) + DEGC + tr( ", c in M, unscaled)" ) );

   // A GUID is only set when an earlier Accept finalized the component. Its coefficients are then
   // all known, a stored zero included; otherwise only the transport values already entered are shown.
   const bool completed = !comp->GUID.isEmpty();
   const auto known     = [completed]( double value ) { return !std::isnan( value ) && ( completed || value != 0.0 ); };
   const auto shown = [&]( double value, double scale = 1.0 ) { return known( value ) ? prefillText( value * scale ) : QString(); };
   const auto coeffText = [&]( double value ) { return completed ? prefillText( value ) : QString(); };

   le_sedimentation = us_lineedit( shown( comp->s_coeff, 1E13 ) ); // in S
   le_vbar          = us_lineedit( shown( comp->vbar ) );
   le_diffusion     = us_lineedit( shown( comp->d_coeff ) ); // in cm^2/s, as read back
   le_density1      = us_lineedit( coeffText( comp->dens_coeff[1] ) );
   le_density2      = us_lineedit( coeffText( comp->dens_coeff[2] ) );
   le_density3      = us_lineedit( coeffText( comp->dens_coeff[3] ) );
   le_density4      = us_lineedit( coeffText( comp->dens_coeff[4] ) );
   le_density5      = us_lineedit( coeffText( comp->dens_coeff[5] ) );
   le_viscosity1    = us_lineedit( coeffText( comp->visc_coeff[1] ) );
   le_viscosity2    = us_lineedit( coeffText( comp->visc_coeff[2] ) );
   le_viscosity3    = us_lineedit( coeffText( comp->visc_coeff[3] ) );
   le_viscosity4    = us_lineedit( coeffText( comp->visc_coeff[4] ) );
   le_viscosity5    = us_lineedit( coeffText( comp->visc_coeff[5] ) );

   lb_density1   = us_label( tr( "Density coeff. 1 for sqrt(c) (g/(cm<sup>3</sup>*M<sup>1/2</sup>)):" ) );
   lb_density2   = us_label( tr( "Density coeff. 2 for c (g/(cm<sup>3</sup>*M)):" ) );
   lb_density3   = us_label( tr( "Density coeff. 3 for c<sup>2</sup> (g/(cm<sup>3</sup>*M<sup>2</sup>)):" ) );
   lb_density4   = us_label( tr( "Density coeff. 4 for c<sup>3</sup> (g/(cm<sup>3</sup>*M<sup>3</sup>)):" ) );
   lb_density5   = us_label( tr( "Density coeff. 5 for c<sup>4</sup> (g/(cm<sup>3</sup>*M<sup>4</sup>)):" ) );
   lb_viscosity1 = us_label( tr( "Viscosity coeff. 1 for sqrt(c) (cP/M<sup>1/2</sup>):" ) );
   lb_viscosity2 = us_label( tr( "Viscosity coeff. 2 for c (cP/M):" ) );
   lb_viscosity3 = us_label( tr( "Viscosity coeff. 3 for c<sup>2</sup> (cP/M<sup>2</sup>):" ) );
   lb_viscosity4 = us_label( tr( "Viscosity coeff. 4 for c<sup>3</sup> (cP/M<sup>3</sup>):" ) );
   lb_viscosity5 = us_label( tr( "Viscosity coeff. 5 for c<sup>4</sup> (cP/M<sup>4</sup>):" ) );

   int row = 0;
   main->addWidget( lb_description, row++, 0, 1, 4 );
   main->addWidget( lb_sedimentation, row, 0, 1, 2 );
   main->addWidget( le_sedimentation, row++, 2, 1, 2 );
   main->addWidget( lb_diffusion, row, 0, 1, 2 );
   main->addWidget( le_diffusion, row++, 2, 1, 2 );
   main->addWidget( lb_vbar, row, 0, 1, 2 );
   main->addWidget( le_vbar, row++, 2, 1, 2 );
   main->addWidget( lb_dens, row++, 0, 1, 4 );
   main->addWidget( lb_density1, row, 0, 1, 2 );
   main->addWidget( le_density1, row++, 2, 1, 2 );
   main->addWidget( lb_density2, row, 0, 1, 2 );
   main->addWidget( le_density2, row++, 2, 1, 2 );
   main->addWidget( lb_density3, row, 0, 1, 2 );
   main->addWidget( le_density3, row++, 2, 1, 2 );
   main->addWidget( lb_density4, row, 0, 1, 2 );
   main->addWidget( le_density4, row++, 2, 1, 2 );
   main->addWidget( lb_density5, row, 0, 1, 2 );
   main->addWidget( le_density5, row++, 2, 1, 2 );
   main->addWidget( lb_visc, row++, 0, 1, 4 );
   main->addWidget( lb_viscosity1, row, 0, 1, 2 );
   main->addWidget( le_viscosity1, row++, 2, 1, 2 );
   main->addWidget( lb_viscosity2, row, 0, 1, 2 );
   main->addWidget( le_viscosity2, row++, 2, 1, 2 );
   main->addWidget( lb_viscosity3, row, 0, 1, 2 );
   main->addWidget( le_viscosity3, row++, 2, 1, 2 );
   main->addWidget( lb_viscosity4, row, 0, 1, 2 );
   main->addWidget( le_viscosity4, row++, 2, 1, 2 );
   main->addWidget( lb_viscosity5, row, 0, 1, 2 );
   main->addWidget( le_viscosity5, row++, 2, 1, 2 );

   QPushButton* pb_cancel = us_pushbutton( tr( "Cancel" ) );
   pb_accept              = us_pushbutton( tr( "Accept" ) );
   main->addWidget( pb_cancel, row, 0, 1, 2 );
   main->addWidget( pb_accept, row, 2, 1, 2 );
   pb_accept->setEnabled( false );
   chainTabOrder( { le_sedimentation,
                    le_diffusion,
                    le_vbar,
                    le_density1,
                    le_density2,
                    le_density3,
                    le_density4,
                    le_density5,
                    le_viscosity1,
                    le_viscosity2,
                    le_viscosity3,
                    le_viscosity4,
                    le_viscosity5,
                    pb_cancel,
                    pb_accept } );
   connect( pb_cancel, &QAbstractButton::clicked, this, &US_CosedComponentRequester::cancelled );
   connect( pb_accept, &QAbstractButton::clicked, this, &US_CosedComponentRequester::accept );

   const QList<QLineEdit*> fields{ le_sedimentation, le_diffusion,  le_vbar,      le_density1,   le_density2,
                                   le_density3,      le_density4,   le_density5,  le_viscosity1, le_viscosity2,
                                   le_viscosity3,    le_viscosity4, le_viscosity5 };
   for ( QLineEdit* field : fields )
   {
      field->setValidator( makeDoubleValidator( this ) );
      connect( field, &QLineEdit::textChanged, this, &US_CosedComponentRequester::edit );
   }
   edit();
}

void US_CosedComponentRequester::cancelled()
{
   QDialog::reject();
}

void US_CosedComponentRequester::accept()
{
   const QList<const QLineEdit*> fields{ le_sedimentation, le_diffusion,  le_vbar,      le_density1,   le_density2,
                                         le_density3,      le_density4,   le_density5,  le_viscosity1, le_viscosity2,
                                         le_viscosity3,    le_viscosity4, le_viscosity5 };
   if ( !allValidDoubles( fields ) )
   {
      US_Notify::warning( this, tr( "Invalid Input" ), tr( "Please enter valid numeric values in all fields." ) );
      return;
   }
   if ( le_diffusion->text().toDouble() < 0.0 )
   {
      US_Notify::warning( this, tr( "Invalid Input" ), tr( "The diffusion coefficient must not be negative." ) );
      return;
   }

   comp->s_coeff       = le_sedimentation->text().toDouble() * 1.0E-13; // entered in S
   comp->d_coeff       = le_diffusion->text().toDouble();
   comp->vbar          = le_vbar->text().toDouble();
   comp->dens_coeff[1] = le_density1->text().toDouble();
   comp->dens_coeff[2] = le_density2->text().toDouble();
   comp->dens_coeff[3] = le_density3->text().toDouble();
   comp->dens_coeff[4] = le_density4->text().toDouble();
   comp->dens_coeff[5] = le_density5->text().toDouble();
   comp->visc_coeff[1] = le_viscosity1->text().toDouble();
   comp->visc_coeff[2] = le_viscosity2->text().toDouble();
   comp->visc_coeff[3] = le_viscosity3->text().toDouble();
   comp->visc_coeff[4] = le_viscosity4->text().toDouble();
   comp->visc_coeff[5] = le_viscosity5->text().toDouble();
   QDialog::accept();
}

void US_CosedComponentRequester::edit()
{
   pb_accept->setEnabled( allValidDoubles( { le_sedimentation,
                                             le_diffusion,
                                             le_vbar,
                                             le_density1,
                                             le_density2,
                                             le_density3,
                                             le_density4,
                                             le_density5,
                                             le_viscosity1,
                                             le_viscosity2,
                                             le_viscosity3,
                                             le_viscosity4,
                                             le_viscosity5 } ) );
}

US_LowerCosedComponentRequester::US_LowerCosedComponentRequester( QList<US_CosedComponent>& excess_comps_,
                                                                  US_CosedComponent*        comp_ ) :
    US_WidgetsDialog( nullptr, Qt::WindowFlags() ),
    excess_comps( excess_comps_ ),
    comp( comp_ )
{
   setWindowTitle( tr( "Cosedimenting Component Loader Dialog" ) );
   setPalette( US_GuiSettings::frameColor() );

   main = new QGridLayout( this );
   main->setSpacing( 2 );
   main->setContentsMargins( 2, 2, 2, 2 );

   const QString excess_list = formatComponentList( excess_comps );
   const QString description_text =
      tr( "The cosedimenting component " ) + comp->name + tr( " is cosedimenting in a solution out of " ) + excess_list + ".\n\n" +
      tr(
         "Please enter the sedimentation and diffusion coefficient as well as the vbar for the component in this solution at 20" ) +
      DEGC + tr( ". In case this component is neither diffusing nor sedimenting, just press \"Finish\"\n" ) +
      tr( "Click the \"Finish\" button to load the entered values.\n" ) + tr( "Click the \"Cancel\" button to exit this dialog." );
   lb_description = us_banner( description_text );
   lb_description->setAlignment( Qt::AlignVCenter | Qt::AlignLeft );
   lb_sedimentation     = us_label( tr( "Sedimentation coefficient (20" ) + DEGC + tr( ", S):" ) );
   lb_vbar              = us_label( tr( "Vbar (20" ) + DEGC + tr( ", cm<sup>3</sup>/g):" ) );
   lb_diffusion         = us_label( tr( "Diffusion Coefficient (20" ) + DEGC + tr( ", cm<sup>2</sup>/s):" ) );
   // A GUID is only set when an earlier Finish finalized the component; show its values again
   const bool completed = !comp->GUID.isEmpty();
   const auto shown     = [completed]( double value, double scale = 1.0 )
   { return completed && std::isfinite( value ) ? prefillText( value * scale ) : QStringLiteral( "0.0" ); };
   le_vbar          = us_lineedit( shown( comp->vbar ) );
   le_sedimentation = us_lineedit( shown( comp->s_coeff, 1E13 ) ); // in S
   le_diffusion     = us_lineedit( shown( comp->d_coeff ) );

   int row = 0;
   main->addWidget( lb_description, row++, 0, 1, 4 );
   main->addWidget( lb_sedimentation, row, 0, 1, 2 );
   main->addWidget( le_sedimentation, row++, 2, 1, 2 );
   main->addWidget( lb_diffusion, row, 0, 1, 2 );
   main->addWidget( le_diffusion, row++, 2, 1, 2 );
   main->addWidget( lb_vbar, row, 0, 1, 2 );
   main->addWidget( le_vbar, row++, 2, 1, 2 );

   QPushButton* pb_cancel = us_pushbutton( tr( "Cancel" ) );
   pb_accept              = us_pushbutton( tr( "Finish" ) );
   main->addWidget( pb_cancel, row, 0, 1, 2 );
   main->addWidget( pb_accept, row, 2, 1, 2 );
   pb_accept->setEnabled( true );
   chainTabOrder( { le_sedimentation, le_diffusion, le_vbar, pb_cancel, pb_accept } );
   connect( pb_cancel, &QAbstractButton::clicked, this, &US_LowerCosedComponentRequester::cancelled );
   connect( pb_accept, &QAbstractButton::clicked, this, &US_LowerCosedComponentRequester::accept );

   for ( QLineEdit* field : { le_sedimentation, le_vbar, le_diffusion } )
   {
      field->setValidator( makeDoubleValidator( this ) );
      connect( field, &QLineEdit::textChanged, this, &US_LowerCosedComponentRequester::edit );
   }
   edit();
}

void US_LowerCosedComponentRequester::cancelled()
{
   QDialog::reject();
}

void US_LowerCosedComponentRequester::accept()
{
   if ( !allValidDoubles( { le_sedimentation, le_diffusion, le_vbar } ) )
   {
      US_Notify::warning( this, tr( "Invalid Input" ), tr( "Please enter valid numeric values in all fields." ) );
      return;
   }
   if ( le_diffusion->text().toDouble() < 0.0 )
   {
      US_Notify::warning( this, tr( "Invalid Input" ), tr( "The diffusion coefficient must not be negative." ) );
      return;
   }

   comp->s_coeff = le_sedimentation->text().toDouble() * 1.0E-13; // entered in S
   comp->d_coeff = le_diffusion->text().toDouble();
   comp->vbar    = le_vbar->text().toDouble();
   QDialog::accept();
}

void US_LowerCosedComponentRequester::edit()
{
   pb_accept->setEnabled( allValidDoubles( { le_sedimentation, le_diffusion, le_vbar } ) );
}
