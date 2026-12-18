//! \file test_us_buffer_gui.cpp
// Tests for US_BufferGui panels, co-sedimenting dialogs, and DB refusal handling.

#include "us3_gui_test_main.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPair>
#include <QPushButton>
#include <QRadioButton>
#include <QScopeGuard>
#include <QSet>
#include <QSharedPointer>
#include <QSignalSpy>
#include <QSlider>
#include <QStringList>
#include <QTabWidget>
#include <QTimer>
#include <memory>
#include <utility>

#include "us_buffer.h"
#include "us_buffer_gui.h"
#include "us_constants.h"
#include "us_cosed_dialog.h"
#include "us_db2.h"
#include "us_editor.h"
#include "us_notify.h"
#include "us_session.h"
#include "us_util.h"

namespace
{
class MemoryStore : public US_Session::Store
{
   public:
      QString load() const override
      {
         return value;
      }
      void save( const QString& password ) override
      {
         value = password;
      }

      QString value;
};

#ifndef NO_DB
// A connection whose server accepted the account but whose login refused the
// saved person, as US_DB2::connect() leaves it: open, with the refusal as its
// last error. A query replaces that error, as on a real connection.
class RefusedLogin : public US_DB2
{
   public:
      using US_DB2::query;

      void query( const QStringList& ) override
      {
         error = "the component query was refused";
      }
      bool next() override
      {
         return false;
      }
      bool isConnected() override
      {
         return true;
      }
      int lastErrno() override
      {
         return US_DB2::NOTPERMITTED;
      }
      QString lastError() override
      {
         return error;
      }

      QString error = "the saved person's login was refused";
};

class HandingProvider : public IUS_DBProvider
{
   public:
      explicit HandingProvider( IUS_DB2* db ) : db( db )
      {
      }

      std::unique_ptr<IUS_DB2> open() override
      {
         return std::unique_ptr<IUS_DB2>( std::exchange( db, nullptr ) );
      }

      IUS_DB2* db;
};
#endif

US_CosedComponent component( const QString& name, double conc, bool overlaying )
{
   US_CosedComponent cc;
   cc.name       = name;
   cc.conc       = conc;
   cc.overlaying = overlaying;
   return cc;
}

// The line edit in the same grid row as the label containing the given text,
// or nullptr if the dialog has no such label or the row has no line edit
QLineEdit* lineEditForLabel( QDialog& dlg, const QString& requiredSubstr )
{
   auto* grid = qobject_cast<QGridLayout*>( dlg.layout() );
   if ( grid == nullptr )
   {
      return nullptr;
   }

   int targetRow = -1;
   int row       = 0;
   int col       = 0;
   int rowSpan   = 0;
   int colSpan   = 0;
   for ( int ii = 0; ii < grid->count(); ++ii )
   {
      const auto* label = qobject_cast<QLabel*>( grid->itemAt( ii )->widget() );
      if ( label != nullptr && label->text().contains( requiredSubstr ) )
      {
         grid->getItemPosition( ii, &targetRow, &col, &rowSpan, &colSpan );
         break;
      }
   }

   for ( int ii = 0; ii < grid->count(); ++ii )
   {
      auto* edit = qobject_cast<QLineEdit*>( grid->itemAt( ii )->widget() );
      grid->getItemPosition( ii, &row, &col, &rowSpan, &colSpan );
      if ( edit != nullptr && row == targetRow )
      {
         return edit;
      }
   }
   return nullptr;
}

QList<QWidget*> tabOrderWidgets( QWidget& root )
{
   QList<QWidget*> widgets;
   QSet<QWidget*>  seen;
   QWidget*        cur = &root;
   while ( cur != nullptr )
   {
      if ( seen.contains( cur ) )
      {
         break;
      }
      seen.insert( cur );
      if ( cur != &root && cur->isVisibleTo( &root ) && ( cur->focusPolicy() & Qt::TabFocus ) != 0 )
      {
         widgets << cur;
      }
      cur = cur->nextInFocusChain();
   }
   return widgets;
}

QString describeWidget( const QWidget* widget )
{
   if ( widget == nullptr )
   {
      return "<null>";
   }
   if ( !widget->accessibleName().isEmpty() )
   {
      return widget->accessibleName();
   }
   if ( const auto* button = qobject_cast<const QAbstractButton*>( widget ) )
   {
      if ( !button->text().isEmpty() )
      {
         return button->text();
      }
   }
   return QString::fromLatin1( widget->metaObject()->className() );
}

QStringList describeWidgets( const QList<QWidget*>& widgets )
{
   QStringList names;
   names.reserve( widgets.size() );
   for ( const QWidget* widget : widgets )
   {
      names << describeWidget( widget );
   }
   return names;
}

template <typename ButtonT> ButtonT* visibleButtonWithText( QWidget& root, const QString& text )
{
   for ( ButtonT* button : root.findChildren<ButtonT*>() )
   {
      if ( button->isVisibleTo( &root ) && button->text() == text )
      {
         return button;
      }
   }
   return nullptr;
}

template <typename WidgetT> WidgetT* visibleChild( QWidget& root )
{
   for ( WidgetT* child : root.findChildren<WidgetT*>() )
   {
      if ( child->isVisibleTo( &root ) )
      {
         return child;
      }
   }
   return nullptr;
}

template <typename WidgetT> WidgetT* visibleChildByAccessibleName( QWidget& root, const QString& name )
{
   for ( WidgetT* child : root.findChildren<WidgetT*>() )
   {
      if ( child->isVisibleTo( &root ) && child->accessibleName() == name )
      {
         return child;
      }
   }
   return nullptr;
}

template <typename WidgetT> WidgetT* visibleGridWidgetAt( QWidget& root, int row, int col )
{
   auto* grid = qobject_cast<QGridLayout*>( root.layout() );
   if ( grid == nullptr )
   {
      return nullptr;
   }
   QLayoutItem* item = grid->itemAtPosition( row, col );
   return item != nullptr ? qobject_cast<WidgetT*>( item->widget() ) : nullptr;
}

class RecordingNotifier : public US_Notifier
{
   public:
      void notify( Kind, QWidget*, const QString& title, const QString& text ) override
      {
         messages << title + ": " + text;
      }

      QStringList messages;
};
} // namespace

class US_BufferGuiTest : public QObject
{
      Q_OBJECT

   private slots:
#ifndef NO_DB
      void aRefusedLoginIsReportedWithoutQueryingComponents()
      {
         US_SessionOverride session( QSharedPointer<MemoryStore>( new MemoryStore ) );
         US_Session::instance().setProvider( QSharedPointer<HandingProvider>( new HandingProvider( new RefusedLogin ) ) );
         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );

         int             investigator = 1;
         int             from_db      = 1;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         panel.init_buffer();

         US_Notify::setNotifierForTests( {} );
         US_Session::instance().setProvider( {} );

         QCOMPARE( notifier->messages.size(), 1 );
         QVERIFY2( notifier->messages.first().contains( "the saved person's login was refused" ),
                   qPrintable( notifier->messages.first() ) );
      }

      // Synchronizing components reports the refused login, not the
      // component query's error
      void aRefusedLoginStopsComponentSynchronization()
      {
         US_SessionOverride session( QSharedPointer<MemoryStore>( new MemoryStore ) );
         US_Session::instance().setProvider( QSharedPointer<HandingProvider>( new HandingProvider( new RefusedLogin ) ) );

         int                  investigator = 1;
         int                  from_db      = 1;
         US_BufferGuiSettings panel( &investigator, &from_db );
         QVERIFY( QMetaObject::invokeMethod( &panel, "synch_components" ) );

         US_Session::instance().setProvider( {} );

         QStringList statuses;
         for ( const QLineEdit* line : panel.findChildren<QLineEdit*>() )
         {
            if ( line->text().startsWith( "Not synchronized" ) )
            {
               statuses << line->text();
            }
         }
         QCOMPARE( statuses.size(), 1 );
         QVERIFY2( statuses.first().contains( "the saved person's login was refused" ), qPrintable( statuses.first() ) );
      }
#endif

      // Components at equal concentration in both layers are part of the base
      //  solution the dialog describes
      void baseBufferRequesterIncludesEqualConcentrationComponents()
      {
         const QList<US_CosedComponent>   comps{ component( "D2O buffer", 1.0, false ),
                                               component( "NaCl", 0.15, false ),
                                               component( "NaCl", 0.15, true ) };

         QMap<QString, US_CosedComponent> upper_cosed;
         QMap<QString, US_CosedComponent> lower_cosed;
         QMap<QString, US_CosedComponent> equal_cosed;
         US_Buffer::split_cosed_layers( comps, upper_cosed, lower_cosed, equal_cosed );

         QMap<QString, US_CosedComponent> base = equal_cosed;
         for ( const US_CosedComponent& cc : std::as_const( lower_cosed ) )
         {
            if ( cc.concentration_offset == 0.0 && cc.s_coeff == 0.0 && cc.d_coeff == 0.0 )
            {
               base[cc.name] = cc;
            }
         }

         double                 density   = 0.0;
         double                 viscosity = 0.0;
         US_BaseBufferRequester dialog( base, &density, &viscosity );

         bool                   described = false;
         for ( const QLabel* label : dialog.findChildren<QLabel*>() )
         {
            described = described || ( label->text().contains( "D2O buffer" ) && label->text().contains( "NaCl (150.000 mM)" ) );
         }
         QVERIFY( described );
      }

      void finalizeCosedComponentsPreservesLowerDiffusingAndZeroesBase()
      {
         QList<US_CosedComponent> comps{ component( "D2O", 1.0, false ),
                                         component( "NaCl", 0.15, false ),
                                         component( "NaCl", 0.15, true ),
                                         component( "H2O", 1.0, true ),
                                         component( "Sucrose", 0.5, false ) };
         // Stale values that base components must lose
         for ( int ii = 0; ii < 3; ii++ )
         {
            comps[ii].d_coeff       = 1.0e-5;
            comps[ii].dens_coeff[2] = 0.07;
         }

         QMap<QString, US_CosedComponent> upper_cosed;
         upper_cosed["H2O"] = component( "H2O", 1.0, true );

         US_CosedComponent sucrose = component( "Sucrose", 0.5, false );
         sucrose.d_coeff           = 4.5e-6;
         sucrose.dens_coeff[2]     = 0.13;
         sucrose.visc_coeff[2]     = 0.25;

         QMap<QString, US_CosedComponent> lower_cosed;
         lower_cosed["D2O"]     = comps.at( 0 );
         lower_cosed["Sucrose"] = sucrose;

         QMap<QString, US_CosedComponent> base;
         base["D2O"]  = component( "D2O", 1.0, false );
         base["NaCl"] = component( "NaCl", 0.15, false );

         US_BufferGuiNew::finalize_cosed_components( comps, upper_cosed, lower_cosed, base, 1.11, 1.25 );

         QSet<QString> guids;
         for ( const US_CosedComponent& cc : comps )
         {
            QVERIFY( !cc.GUID.isEmpty() );
            guids << cc.GUID;
            QCOMPARE( cc.dens_coeff[0], 1.11 );
            QCOMPARE( cc.visc_coeff[0], 1.25 );
         }
         QCOMPARE( guids.size(), comps.size() );

         QCOMPARE( comps.at( 4 ).d_coeff, 4.5e-6 );
         QCOMPARE( comps.at( 4 ).dens_coeff[2], 0.13 );
         QCOMPARE( comps.at( 4 ).visc_coeff[2], 0.25 );

         for ( int ii = 0; ii < 3; ii++ ) // D2O and both NaCl entries
         {
            QCOMPARE( comps.at( ii ).d_coeff, 0.0 );
            QCOMPARE( comps.at( ii ).dens_coeff[2], 0.0 );
         }
      }

      // Every value the cosedimenting dialogs ask for is labeled with its unit,
      //  and accepting stores it in the units the component holds
      void cosedDialogsLabelAllFieldUnitsAndRoundTripValues()
      {
         const auto hasLabel = []( const QDialog& dlg, const QString& substr )
         {
            for ( const QLabel* label : dlg.findChildren<QLabel*>() )
            {
               if ( label->text().contains( substr ) )
               {
                  return true;
               }
            }
            return false;
         };

         // Base buffer: density and viscosity of the solution as a whole
         QMap<QString, US_CosedComponent> base;
         base["D2O"] = component( "D2O", 1.0, false );

         double                 density   = 0.0;
         double                 viscosity = 0.0;
         US_BaseBufferRequester baseDialog( base, &density, &viscosity );
         QVERIFY( hasLabel( baseDialog, "D2O (1000.000 mM)" ) );

         QLineEdit*   leDens   = lineEditForLabel( baseDialog, "Density (20" + DEGC + ", g/cm<sup>3</sup>):" );
         QLineEdit*   leVisc   = lineEditForLabel( baseDialog, "Viscosity (20" + DEGC + ", cP):" );
         QPushButton* pbBaseOk = visibleButtonWithText<QPushButton>( baseDialog, "Accept" );
         QVERIFY( leDens != nullptr );
         QVERIFY( leVisc != nullptr );
         QVERIFY( pbBaseOk != nullptr );
         QVERIFY( !pbBaseOk->isEnabled() );
         leDens->setText( "1.105" );
         leVisc->setText( "1.245" );
         QVERIFY( pbBaseOk->isEnabled() );

         QVERIFY( QMetaObject::invokeMethod( &baseDialog, "accept", Qt::DirectConnection ) );
         QCOMPARE( density, 1.105 );
         QCOMPARE( viscosity, 1.245 );
         QCOMPARE( baseDialog.result(), static_cast<int>( QDialog::Accepted ) );

         // Cosedimenting component: transport values and concentration series
         QList<US_CosedComponent> excess{ component( "H2O", 1.0, false ) };
         US_CosedComponent        comp = component( "H2O", 1.0, true );
         comp.s_coeff                  = 2.5e-13;
         comp.d_coeff                  = 1.8e-5;
         comp.vbar                     = 0.73;
         US_CosedComponentRequester cosedDialog( base, excess, &comp );

         QVERIFY( hasLabel( cosedDialog, "Density Coefficients (20" + DEGC + ", c in M, unscaled)" ) );
         QVERIFY( hasLabel( cosedDialog, "Viscosity Coefficients (20" + DEGC + ", c in M, unscaled)" ) );

         QLineEdit* leS    = lineEditForLabel( cosedDialog, "Sedimentation coefficient (20" + DEGC + ", S):" );
         QLineEdit* leD    = lineEditForLabel( cosedDialog, "Diffusion Coefficient (20" + DEGC + ", cm<sup>2</sup>/s):" );
         QLineEdit* leVbar = lineEditForLabel( cosedDialog, "Vbar (20" + DEGC + ", cm<sup>3</sup>/g):" );
         QLineEdit* leD1   = lineEditForLabel( cosedDialog, "Density coeff. 1 for sqrt(c) (g/(cm<sup>3</sup>*M<sup>1/2</sup>)):" );
         QLineEdit* leD2   = lineEditForLabel( cosedDialog, "Density coeff. 2 for c (g/(cm<sup>3</sup>*M)):" );
         QLineEdit* leD3 =
            lineEditForLabel( cosedDialog, "Density coeff. 3 for c<sup>2</sup> (g/(cm<sup>3</sup>*M<sup>2</sup>)):" );
         QLineEdit* leD4 =
            lineEditForLabel( cosedDialog, "Density coeff. 4 for c<sup>3</sup> (g/(cm<sup>3</sup>*M<sup>3</sup>)):" );
         QLineEdit* leD5 =
            lineEditForLabel( cosedDialog, "Density coeff. 5 for c<sup>4</sup> (g/(cm<sup>3</sup>*M<sup>4</sup>)):" );
         QLineEdit* leV1 = lineEditForLabel( cosedDialog, "Viscosity coeff. 1 for sqrt(c) (cP/M<sup>1/2</sup>):" );
         QLineEdit* leV2 = lineEditForLabel( cosedDialog, "Viscosity coeff. 2 for c (cP/M):" );
         QLineEdit* leV3 = lineEditForLabel( cosedDialog, "Viscosity coeff. 3 for c<sup>2</sup> (cP/M<sup>2</sup>):" );
         QLineEdit* leV4 = lineEditForLabel( cosedDialog, "Viscosity coeff. 4 for c<sup>3</sup> (cP/M<sup>3</sup>):" );
         QLineEdit* leV5 = lineEditForLabel( cosedDialog, "Viscosity coeff. 5 for c<sup>4</sup> (cP/M<sup>4</sup>):" );
         QVERIFY( leS != nullptr );
         QVERIFY( leD != nullptr );
         QVERIFY( leVbar != nullptr );
         QVERIFY( leD1 != nullptr );
         QVERIFY( leD2 != nullptr );
         QVERIFY( leD3 != nullptr );
         QVERIFY( leD4 != nullptr );
         QVERIFY( leD5 != nullptr );
         QVERIFY( leV1 != nullptr );
         QVERIFY( leV2 != nullptr );
         QVERIFY( leV3 != nullptr );
         QVERIFY( leV4 != nullptr );
         QVERIFY( leV5 != nullptr );

         // The known values are shown in the labeled units
         QCOMPARE( leS->text().toDouble(), 2.5 );
         QCOMPARE( leD->text().toDouble(), 1.8e-5 );
         QCOMPARE( leVbar->text().toDouble(), 0.73 );

         leS->setText( "3.2" );
         leD->setText( "4.5e-6" );
         leVbar->setText( "0.61" );
         leD1->setText( "0.011" );
         leD2->setText( "0.012" );
         leD3->setText( "0.013" );
         leD4->setText( "0.014" );
         leD5->setText( "0.015" );
         leV1->setText( "0.021" );
         leV2->setText( "0.022" );
         leV3->setText( "0.023" );
         leV4->setText( "0.024" );
         leV5->setText( "0.025" );

         QVERIFY( QMetaObject::invokeMethod( &cosedDialog, "accept", Qt::DirectConnection ) );
         // Compared in S: QCOMPARE takes any two values below 1e-12 as equal
         QCOMPARE( comp.s_coeff * 1.0e13, 3.2 );
         QCOMPARE( comp.d_coeff, 4.5e-6 );
         QCOMPARE( comp.vbar, 0.61 );
         QCOMPARE( comp.dens_coeff[1], 0.011 );
         QCOMPARE( comp.dens_coeff[2], 0.012 );
         QCOMPARE( comp.dens_coeff[3], 0.013 );
         QCOMPARE( comp.dens_coeff[4], 0.014 );
         QCOMPARE( comp.dens_coeff[5], 0.015 );
         QCOMPARE( comp.visc_coeff[1], 0.021 );
         QCOMPARE( comp.visc_coeff[2], 0.022 );
         QCOMPARE( comp.visc_coeff[3], 0.023 );
         QCOMPARE( comp.visc_coeff[4], 0.024 );
         QCOMPARE( comp.visc_coeff[5], 0.025 );

         // Lower-layer component: transport values only
         QList<US_CosedComponent>        lowerExcess{ component( "D2O", 1.0, false ) };
         US_CosedComponent               lowerComp = component( "Sucrose", 0.5, false );
         US_LowerCosedComponentRequester lowerDialog( lowerExcess, &lowerComp );
         QVERIFY( hasLabel( lowerDialog, "D2O (1000.000 mM)" ) );

         QLineEdit* leLowerS    = lineEditForLabel( lowerDialog, "Sedimentation coefficient (20" + DEGC + ", S):" );
         QLineEdit* leLowerD    = lineEditForLabel( lowerDialog, "Diffusion Coefficient (20" + DEGC + ", cm<sup>2</sup>/s):" );
         QLineEdit* leLowerVbar = lineEditForLabel( lowerDialog, "Vbar (20" + DEGC + ", cm<sup>3</sup>/g):" );
         QVERIFY( leLowerS != nullptr );
         QVERIFY( leLowerD != nullptr );
         QVERIFY( leLowerVbar != nullptr );
         leLowerS->setText( "1.5" );
         leLowerD->setText( "5.2e-6" );
         leLowerVbar->setText( "0.615" );

         QVERIFY( QMetaObject::invokeMethod( &lowerDialog, "accept", Qt::DirectConnection ) );
         QCOMPARE( lowerComp.s_coeff * 1.0e13, 1.5 );
         QCOMPARE( lowerComp.d_coeff, 5.2e-6 );
         QCOMPARE( lowerComp.vbar, 0.615 );
      }

      void cosedDialogsFollowVisualTabOrder()
      {
         const auto assertTabOrder = []( QWidget& dlg, const QList<QWidget*>& expected )
         {
            const QList<QWidget*> actual = tabOrderWidgets( dlg );
            for ( QWidget* w : expected )
            {
               QVERIFY( w != nullptr );
            }
            const QString msg = QString( "actual=[%1] expected=[%2]" )
                                   .arg( describeWidgets( actual ).join( ", " ), describeWidgets( expected ).join( ", " ) );
            QVERIFY2( actual == expected, qPrintable( msg ) );
         };

         QMap<QString, US_CosedComponent> base;
         base["D2O"]                 = component( "D2O", 1.0, false );
         double                 dens = 0.0;
         double                 visc = 0.0;
         US_BaseBufferRequester baseDialog( base, &dens, &visc );
         assertTabOrder( baseDialog,
                         { lineEditForLabel( baseDialog, "Density (20" + DEGC + ", g/cm<sup>3</sup>):" ),
                           lineEditForLabel( baseDialog, "Viscosity (20" + DEGC + ", cP):" ),
                           visibleButtonWithText<QPushButton>( baseDialog, "Cancel" ),
                           visibleButtonWithText<QPushButton>( baseDialog, "Accept" ) } );

         QList<US_CosedComponent>   excess{ component( "H2O", 1.0, false ) };
         US_CosedComponent          comp = component( "H2O", 1.0, true );
         US_CosedComponentRequester cosedDialog( base, excess, &comp );
         assertTabOrder(
            cosedDialog,
            { lineEditForLabel( cosedDialog, "Sedimentation coefficient (20" + DEGC + ", S):" ),
              lineEditForLabel( cosedDialog, "Diffusion Coefficient (20" + DEGC + ", cm<sup>2</sup>/s):" ),
              lineEditForLabel( cosedDialog, "Vbar (20" + DEGC + ", cm<sup>3</sup>/g):" ),
              lineEditForLabel( cosedDialog, "Density coeff. 1 for sqrt(c) (g/(cm<sup>3</sup>*M<sup>1/2</sup>)):" ),
              lineEditForLabel( cosedDialog, "Density coeff. 2 for c (g/(cm<sup>3</sup>*M)):" ),
              lineEditForLabel( cosedDialog, "Density coeff. 3 for c<sup>2</sup> (g/(cm<sup>3</sup>*M<sup>2</sup>)):" ),
              lineEditForLabel( cosedDialog, "Density coeff. 4 for c<sup>3</sup> (g/(cm<sup>3</sup>*M<sup>3</sup>)):" ),
              lineEditForLabel( cosedDialog, "Density coeff. 5 for c<sup>4</sup> (g/(cm<sup>3</sup>*M<sup>4</sup>)):" ),
              lineEditForLabel( cosedDialog, "Viscosity coeff. 1 for sqrt(c) (cP/M<sup>1/2</sup>):" ),
              lineEditForLabel( cosedDialog, "Viscosity coeff. 2 for c (cP/M):" ),
              lineEditForLabel( cosedDialog, "Viscosity coeff. 3 for c<sup>2</sup> (cP/M<sup>2</sup>):" ),
              lineEditForLabel( cosedDialog, "Viscosity coeff. 4 for c<sup>3</sup> (cP/M<sup>3</sup>):" ),
              lineEditForLabel( cosedDialog, "Viscosity coeff. 5 for c<sup>4</sup> (cP/M<sup>4</sup>):" ),
              visibleButtonWithText<QPushButton>( cosedDialog, "Cancel" ),
              visibleButtonWithText<QPushButton>( cosedDialog, "Accept" ) } );

         US_CosedComponent               lowerComp = component( "Sucrose", 0.5, false );
         US_LowerCosedComponentRequester lowerDialog( excess, &lowerComp );
         assertTabOrder( lowerDialog,
                         { lineEditForLabel( lowerDialog, "Sedimentation coefficient (20" + DEGC + ", S):" ),
                           lineEditForLabel( lowerDialog, "Diffusion Coefficient (20" + DEGC + ", cm<sup>2</sup>/s):" ),
                           lineEditForLabel( lowerDialog, "Vbar (20" + DEGC + ", cm<sup>3</sup>/g):" ),
                           visibleButtonWithText<QPushButton>( lowerDialog, "Cancel" ),
                           visibleButtonWithText<QPushButton>( lowerDialog, "Finish" ) } );
      }

      void bufferGuiPanelsFollowVisualTabOrder()
      {
         const auto assertTabOrder = []( QWidget& panel, const QList<QWidget*>& expected )
         {
            const QList<QWidget*> actual = tabOrderWidgets( panel );
            for ( QWidget* w : expected )
            {
               QVERIFY( w != nullptr );
            }
            const QString msg = QString( "actual=[%1] expected=[%2]" )
                                   .arg( describeWidgets( actual ).join( ", " ), describeWidgets( expected ).join( ", " ) );
            QVERIFY2( actual == expected, qPrintable( msg ) );
         };

         int                inv     = 1;
         int                from_db = 0;
         US_Buffer          buffer;
         US_BufferGuiSelect selectPanel( &inv, &from_db, &buffer );
         assertTabOrder( selectPanel,
                         { visibleChildByAccessibleName<QLineEdit>( selectPanel, "Search" ),
                           visibleChildByAccessibleName<QListWidget>( selectPanel, "Buffers" ),
                           visibleButtonWithText<QPushButton>( selectPanel, "Cancel" ),
                           visibleButtonWithText<QPushButton>( selectPanel, "Accept" ),
                           visibleButtonWithText<QPushButton>( selectPanel, "View Spectrum" ),
                           visibleButtonWithText<QPushButton>( selectPanel, "Delete Buffer" ),
                           visibleButtonWithText<QPushButton>( selectPanel, "Buffer Details" ),
                           visibleButtonWithText<QPushButton>( selectPanel, "Help" ),
                           visibleChildByAccessibleName<QListWidget>( selectPanel, "Buffer Components" ),
                           visibleChildByAccessibleName<QListWidget>( selectPanel, "Cosedimenting Components" ),
                           visibleChild<QSlider>( selectPanel ),
                           visibleButtonWithText<QPushButton>( selectPanel, "Reset Temperature" ),
                           visibleChildByAccessibleName<QLineEdit>( selectPanel, "Density" ),
                           visibleChildByAccessibleName<QLineEdit>( selectPanel, "pH" ),
                           visibleChildByAccessibleName<QLineEdit>( selectPanel, "Viscosity" ),
                           visibleChildByAccessibleName<QLineEdit>( selectPanel, "Compressibility" ) } );

         const auto normalNewOrder = []( US_BufferGuiNew& panel ) -> QList<QWidget*>
         {
            return { visibleGridWidgetAt<QLineEdit>( panel, 1, 1 ),
                     visibleButtonWithText<QCheckBox>( panel, "Switch to cosedimenting buffer dialog" ),
                     visibleButtonWithText<QPushButton>( panel, "Cancel" ),
                     visibleButtonWithText<QPushButton>( panel, "Accept" ),
                     visibleButtonWithText<QCheckBox>( panel, "Manual unadjusted Density and Viscosity" ),
                     visibleButtonWithText<QPushButton>( panel, "Enter Spectrum" ),
                     visibleButtonWithText<QPushButton>( panel, "Help" ),
                     visibleChild<QSlider>( panel ),
                     visibleButtonWithText<QPushButton>( panel, "Reset Temperature" ),
                     visibleGridWidgetAt<QLineEdit>( panel, 6, 2 ),
                     visibleGridWidgetAt<QLineEdit>( panel, 6, 6 ),
                     visibleGridWidgetAt<QLineEdit>( panel, 7, 2 ),
                     visibleGridWidgetAt<QLineEdit>( panel, 7, 6 ),
                     visibleGridWidgetAt<QLineEdit>( panel, 8, 4 ),
                     visibleGridWidgetAt<QListWidget>( panel, 11, 0 ),
                     visibleGridWidgetAt<QListWidget>( panel, 11, 4 ) };
         };

         US_BufferGuiNew newPanel( &inv, &from_db, &buffer );
         assertTabOrder( newPanel, normalNewOrder( newPanel ) );

         QCheckBox* ckToCosed = visibleButtonWithText<QCheckBox>( newPanel, "Switch to cosedimenting buffer dialog" );
         QVERIFY( ckToCosed != nullptr );
         ckToCosed->setChecked( true );
         assertTabOrder( newPanel,
                         { visibleGridWidgetAt<QLineEdit>( newPanel, 1, 1 ),
                           visibleButtonWithText<QPushButton>( newPanel, "Cancel" ),
                           visibleButtonWithText<QPushButton>( newPanel, "Accept" ),
                           visibleButtonWithText<QPushButton>( newPanel, "Help" ),
                           visibleButtonWithText<QPushButton>( newPanel, "Enter Spectrum" ),
                           visibleButtonWithText<QCheckBox>( newPanel, "Switch to normal buffer dialog" ),
                           visibleGridWidgetAt<QLineEdit>( newPanel, 6, 4 ),
                           visibleGridWidgetAt<QLineEdit>( newPanel, 8, 4 ),
                           visibleGridWidgetAt<QPushButton>( newPanel, 10, 6 ),
                           visibleGridWidgetAt<QListWidget>( newPanel, 11, 0 ),
                           visibleGridWidgetAt<QPushButton>( newPanel, 15, 6 ),
                           visibleGridWidgetAt<QListWidget>( newPanel, 16, 0 ) } );

         QCheckBox* ckToNormal = visibleButtonWithText<QCheckBox>( newPanel, "Switch to normal buffer dialog" );
         QVERIFY( ckToNormal != nullptr );
         ckToNormal->setChecked( false );
         assertTabOrder( newPanel, normalNewOrder( newPanel ) );

         US_BufferGuiEdit editPanel( &inv, &from_db, &buffer );
         assertTabOrder( editPanel,
                         { visibleGridWidgetAt<QLineEdit>( editPanel, 1, 1 ),
                           visibleButtonWithText<QPushButton>( editPanel, "Cancel" ),
                           visibleButtonWithText<QPushButton>( editPanel, "Accept" ),
                           visibleGridWidgetAt<QLineEdit>( editPanel, 3, 1 ),
                           visibleButtonWithText<QPushButton>( editPanel, "Manage Spectrum" ),
                           visibleButtonWithText<QPushButton>( editPanel, "Help" ) } );

         US_BufferGuiSettings settingsPanel( &inv, &from_db );
         assertTabOrder( settingsPanel,
                         { visibleButtonWithText<QPushButton>( settingsPanel, "Select Investigator" ),
                           visibleChildByAccessibleName<QLineEdit>( settingsPanel, "Investigator" ),
                           visibleButtonWithText<QRadioButton>( settingsPanel, "Database" ),
                           visibleButtonWithText<QRadioButton>( settingsPanel, "Local Disk" ),
                           visibleButtonWithText<QPushButton>( settingsPanel, "Help" ),
                           visibleButtonWithText<QPushButton>( settingsPanel, "Synchronize buffer components with DB" ),
                           visibleChildByAccessibleName<QLineEdit>( settingsPanel, "Synchronization Status" ) } );

         US_BufferComponent                bcomp;
         QMap<QString, US_BufferComponent> compMap;
         US_BufferComponentRequerster      compRequester( &bcomp, compMap );
         assertTabOrder( compRequester,
                         { visibleChildByAccessibleName<QLineEdit>( compRequester, "Component Name" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Range Low" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Range High" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Unit" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Density Coefficient Independent of c" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Density Coefficient for sqrt(c) x1E3" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Density Coefficient for c x1E2" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Density Coefficient for c^2 x1E3" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Density Coefficient for c^3 x1E4" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Density Coefficient for c^4 x1E6" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Viscosity Coefficient Independent of c" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Viscosity Coefficient for sqrt(c) x1E3" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Viscosity Coefficient for c x1E2" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Viscosity Coefficient for c^2 x1E3" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Viscosity Coefficient for c^3 x1E4" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Viscosity Coefficient for c^4 x1E6" ),
                           visibleButtonWithText<QCheckBox>( compRequester, "Gradient-Forming" ),
                           visibleButtonWithText<QPushButton>( compRequester, "Cancel" ),
                           visibleButtonWithText<QPushButton>( compRequester, "Accept" ) } );
      }

      void cancelingBaseBufferRequesterAbortsNewAcceptedWithoutCorruption()
      {
         int             inv     = 1;
         int             from_db = 0;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &inv, &from_db, &buffer );
         QSignalSpy      acceptedSpy( &panel, &US_BufferGuiNew::newBufAccepted );

         QCheckBox*      ckToCosed = visibleButtonWithText<QCheckBox>( panel, "Switch to cosedimenting buffer dialog" );
         QVERIFY( ckToCosed != nullptr );
         ckToCosed->setChecked( true );

         QLineEdit*   leDescrip = visibleGridWidgetAt<QLineEdit>( panel, 1, 1 );
         QLineEdit*   leName    = visibleGridWidgetAt<QLineEdit>( panel, 6, 4 );
         QLineEdit*   leConcen  = visibleGridWidgetAt<QLineEdit>( panel, 8, 4 );
         QPushButton* pbUpper   = visibleGridWidgetAt<QPushButton>( panel, 10, 6 );
         QPushButton* pbLower   = visibleGridWidgetAt<QPushButton>( panel, 15, 6 );
         QPushButton* pbAccept  = visibleButtonWithText<QPushButton>( panel, "Accept" );
         QVERIFY( leDescrip != nullptr );
         QVERIFY( leName != nullptr );
         QVERIFY( leConcen != nullptr );
         QVERIFY( pbUpper != nullptr );
         QVERIFY( pbLower != nullptr );
         QVERIFY( pbAccept != nullptr );

         leDescrip->setText( "Cancel Base Test Buffer" );
         emit leDescrip->editingFinished();

         leName->setText( "D2O" );
         leConcen->setText( "1000" );
         pbLower->click();

         leName->setText( "H2O" );
         leConcen->setText( "500" );
         pbUpper->click();

         QVERIFY( pbAccept->isEnabled() );

         buffer.density   = 1.2345;
         buffer.viscosity = 2.3456;
         buffer.manual    = false;

         bool sawBaseDialog = false;
         QTimer::singleShot( 0,
                             &panel,
                             [&]()
                             {
                                if ( auto* dlg = qobject_cast<US_BaseBufferRequester*>( QApplication::activeModalWidget() ) )
                                {
                                   sawBaseDialog = true;
                                   if ( QPushButton* pbCancel = visibleButtonWithText<QPushButton>( *dlg, "Cancel" ) )
                                   {
                                      pbCancel->click();
                                   }
                                   else
                                   {
                                      dlg->reject();
                                   }
                                }
                             } );

         pbAccept->click();

         QVERIFY( sawBaseDialog );
         QCOMPARE( acceptedSpy.count(), 0 );
         QCOMPARE( buffer.density, 1.2345 );
         QCOMPARE( buffer.viscosity, 2.3456 );
         QVERIFY( !buffer.manual );
         QCOMPARE( buffer.cosed_component.size(), 2 );
         for ( const US_CosedComponent& cc : std::as_const( buffer.cosed_component ) )
         {
            QVERIFY( cc.GUID.isEmpty() );
            QCOMPARE( cc.dens_coeff[0], 0.0 );
            QCOMPARE( cc.visc_coeff[0], 0.0 );
         }
      }

      void togglingCosedModeOnOffPreservesNormalModeControls()
      {
         int             inv     = 1;
         int             from_db = 0;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &inv, &from_db, &buffer );
         panel.init_buffer();

         QCheckBox* ckToCosed = visibleButtonWithText<QCheckBox>( panel, "Switch to cosedimenting buffer dialog" );
         QVERIFY( ckToCosed != nullptr );
         ckToCosed->setChecked( true );

         QLineEdit*   leName   = visibleGridWidgetAt<QLineEdit>( panel, 6, 4 );
         QLineEdit*   leConcen = visibleGridWidgetAt<QLineEdit>( panel, 8, 4 );
         QPushButton* pbLower  = visibleGridWidgetAt<QPushButton>( panel, 15, 6 );
         QVERIFY( leName != nullptr && leConcen != nullptr && pbLower != nullptr );
         leName->setText( "Sucrose" );
         leConcen->setText( "250" );
         pbLower->click();
         QCOMPARE( buffer.cosed_component.size(), 1 );

         QCheckBox* ckToNormal = visibleButtonWithText<QCheckBox>( panel, "Switch to normal buffer dialog" );
         QVERIFY( ckToNormal != nullptr );
         ckToNormal->setChecked( false );
         QVERIFY( buffer.cosed_component.isEmpty() );

         QLineEdit*   leDescrip   = visibleGridWidgetAt<QLineEdit>( panel, 1, 1 );
         QCheckBox*   ckManual    = visibleButtonWithText<QCheckBox>( panel, "Manual unadjusted Density and Viscosity" );
         QPushButton* pbAccept    = visibleButtonWithText<QPushButton>( panel, "Accept" );
         QPushButton* pbSpectrum  = visibleButtonWithText<QPushButton>( panel, "Enter Spectrum" );
         QLineEdit*   leDensity   = visibleGridWidgetAt<QLineEdit>( panel, 6, 2 );
         QLineEdit*   lePh        = visibleGridWidgetAt<QLineEdit>( panel, 6, 6 );
         QLineEdit*   leViscosity = visibleGridWidgetAt<QLineEdit>( panel, 7, 2 );
         QLineEdit*   leCompress  = visibleGridWidgetAt<QLineEdit>( panel, 7, 6 );
         QListWidget* lwAll       = visibleGridWidgetAt<QListWidget>( panel, 11, 0 );
         QListWidget* lwBuf       = visibleGridWidgetAt<QListWidget>( panel, 11, 4 );

         QVERIFY( leDescrip != nullptr && ckManual != nullptr && pbAccept != nullptr && pbSpectrum != nullptr );
         QVERIFY( leDensity != nullptr && lePh != nullptr && leViscosity != nullptr && leCompress != nullptr );
         QVERIFY( lwAll != nullptr && lwBuf != nullptr );

         // Water (H2O) remains listed and double-clicking selects it
         QListWidgetItem* waterItem = nullptr;
         for ( int ii = 0; ii < lwAll->count(); ++ii )
         {
            if ( lwAll->item( ii )->text() == "Water (H2O)" )
            {
               waterItem = lwAll->item( ii );
               break;
            }
         }
         QVERIFY( waterItem != nullptr );
         emit lwAll->itemDoubleClicked( waterItem );
         QCOMPARE( lwBuf->count(), 1 );
         QCOMPARE( leDensity->text().toDouble(), DENS_20W );
         QCOMPARE( leViscosity->text().toDouble(), VISC_20W );

         // Manual mode, pH, compressibility, and description remain connected
         lePh->setText( "6.8" );
         emit lePh->editingFinished();
         QCOMPARE( buffer.pH, 6.8 );

         leCompress->setText( "4.5e-5" );
         emit leCompress->editingFinished();
         QCOMPARE( buffer.compressibility, 4.5e-5 );

         // Clear Water so manual_flag(true) does not open a modal confirmation prompt
         delete lwBuf->takeItem( 0 );
         ckManual->setChecked( true );
         QVERIFY( !leDensity->isReadOnly() );
         QVERIFY( !leViscosity->isReadOnly() );

         leDensity->setText( "1.05" );
         emit leDensity->editingFinished();
         leViscosity->setText( "1.15" );
         emit leViscosity->editingFinished();
         QCOMPARE( buffer.density, 1.05 );
         QCOMPARE( buffer.viscosity, 1.15 );

         leDescrip->setText( "Normal Buffer After Toggle" );
         emit leDescrip->editingFinished();
         QCOMPARE( buffer.description, QString( "Normal Buffer After Toggle" ) );
         QVERIFY( pbAccept->isEnabled() );
         QVERIFY( pbSpectrum->isEnabled() );
      }

      void selectPanelDisplaysCosedComponentsAndFormattedInfo()
      {
         const QString bufferDir = US_Settings::dataDir() + "/buffers";
         QVERIFY( QDir().mkpath( bufferDir ) );
         const QString filePath = bufferDir + "/B9999999.xml";

         US_Buffer     diskBuf;
         diskBuf.GUID            = US_Util::new_guid();
         diskBuf.description     = "Test Cosed Select Buffer";
         diskBuf.density         = 1.01;
         diskBuf.viscosity       = 1.02;
         diskBuf.pH              = 7.2;
         diskBuf.compressibility = 0.0;
         diskBuf.manual          = true;

         US_CosedComponent upper = component( "Sucrose", 0.25, true );
         upper.componentID       = "1";
         upper.GUID              = US_Util::new_guid();
         upper.s_coeff           = 1.5e-13;
         upper.d_coeff           = 5.2e-6;
         upper.vbar              = 0.615;
         upper.dens_coeff[0]     = 1.01;
         upper.visc_coeff[0]     = 1.02;

         US_CosedComponent lower = component( "D2O", 1.0, false );
         lower.componentID       = "2";
         lower.GUID              = US_Util::new_guid();
         lower.dens_coeff[0]     = 1.01;
         lower.visc_coeff[0]     = 1.02;

         diskBuf.cosed_component << upper << lower;
         diskBuf.cosed_componentIDs << "1" << "2";
         QVERIFY( diskBuf.writeToDisk( filePath ) );

         int                inv     = 1;
         int                from_db = 0;
         US_Buffer          selectedBuf;
         US_BufferGuiSelect selectPanel( &inv, &from_db, &selectedBuf );

         QListWidget*       lwBuffers    = visibleChildByAccessibleName<QListWidget>( selectPanel, "Buffers" );
         QListWidget*       lwOverlay    = visibleChildByAccessibleName<QListWidget>( selectPanel, "Buffer Components" );
         QListWidget*       lwLowerCosed = visibleChildByAccessibleName<QListWidget>( selectPanel, "Cosedimenting Components" );
         QPushButton*       pbDetails    = visibleButtonWithText<QPushButton>( selectPanel, "Buffer Details" );
         QVERIFY( lwBuffers != nullptr && lwOverlay != nullptr && lwLowerCosed != nullptr && pbDetails != nullptr );

         int targetRow = -1;
         for ( int ii = 0; ii < lwBuffers->count(); ++ii )
         {
            if ( lwBuffers->item( ii )->text() == "Test Cosed Select Buffer" )
            {
               targetRow = ii;
               break;
            }
         }
         QVERIFY( targetRow >= 0 );
         lwBuffers->setCurrentRow( targetRow );

         QVERIFY( lwLowerCosed->isEnabled() );
         QCOMPARE( lwOverlay->count(), 1 );
         QCOMPARE( lwOverlay->item( 0 )->text(), QString( "Sucrose (250.000 mM)" ) );
         QCOMPARE( lwLowerCosed->count(), 1 );
         QCOMPARE( lwLowerCosed->item( 0 )->text(), QString( "D2O (1000.000 mM)" ) );

         pbDetails->click();
         US_Editor* detailsDlg = selectPanel.findChild<US_Editor*>();
         QVERIFY( detailsDlg != nullptr );
         const QString infoText = detailsDlg->e->toPlainText();
         detailsDlg->close();

         QVERIFY( infoText.contains( "250 mM" ) );
         QVERIFY( infoText.contains( "1000 mM" ) );
         QVERIFY( infoText.contains( "1.5e-13" ) );
         QVERIFY( infoText.contains( "5.2e-06" ) );
         QVERIFY( infoText.contains( "0.615" ) );
         QVERIFY( !infoText.contains( "<sup>" ) );
         QVERIFY( !infoText.contains( "</sup>" ) );

         QFile::remove( filePath );
      }

      void editingConcentrationWithoutLeavingThenTogglingCosedDoesNotCrash()
      {
         int             inv     = 1;
         int             from_db = 0;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &inv, &from_db, &buffer );
         panel.init_buffer();
         panel.show();
         QVERIFY( QTest::qWaitForWindowExposed( &panel ) );

         QLineEdit* leConcen  = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QCheckBox* ckToCosed = visibleButtonWithText<QCheckBox>( panel, "Switch to cosedimenting buffer dialog" );
         QVERIFY( leConcen != nullptr && ckToCosed != nullptr );

         leConcen->setFocus();
         QTest::keyClicks( leConcen, "125" );
         QCOMPARE( leConcen->text(), QString( "125" ) );
         QVERIFY( leConcen->isModified() );

         ckToCosed->setChecked( true );
         qApp->processEvents();

         QLineEdit* leCosedConcen = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QCheckBox* ckToNormal    = visibleButtonWithText<QCheckBox>( panel, "Switch to normal buffer dialog" );
         QVERIFY( leCosedConcen != nullptr && ckToNormal != nullptr );

         leCosedConcen->setFocus();
         QTest::keyClicks( leCosedConcen, "250" );
         QCOMPARE( leCosedConcen->text(), QString( "250" ) );

         ckToNormal->setChecked( false );
         qApp->processEvents();

         QLineEdit* leNormalConcen = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QVERIFY( leNormalConcen != nullptr );
         QVERIFY( leNormalConcen->text().isEmpty() );
         QVERIFY( buffer.component.isEmpty() );
         QVERIFY( buffer.cosed_component.isEmpty() );
      }

      void togglingCosedModeResetsCompressibilityAndRestoresPhAndCompressibility()
      {
         int             inv     = 1;
         int             from_db = 0;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &inv, &from_db, &buffer );
         panel.init_buffer();

         QLineEdit* lePh       = visibleChildByAccessibleName<QLineEdit>( panel, "pH" );
         QLineEdit* leCompress = visibleChildByAccessibleName<QLineEdit>( panel, "Compressibility" );
         QCheckBox* ckToCosed  = visibleButtonWithText<QCheckBox>( panel, "Switch to cosedimenting buffer dialog" );
         QVERIFY( lePh != nullptr && leCompress != nullptr && ckToCosed != nullptr );

         lePh->setText( "6.8" );
         emit lePh->editingFinished();
         leCompress->setText( "4.5e-5" );
         emit leCompress->editingFinished();
         QCOMPARE( buffer.pH, 6.8 );
         QCOMPARE( buffer.compressibility, 4.5e-5 );

         ckToCosed->setChecked( true );
         QCOMPARE( buffer.compressibility, 0.0 );
         QCOMPARE( buffer.pH, 6.8 );

         QCheckBox* ckToNormal = visibleButtonWithText<QCheckBox>( panel, "Switch to normal buffer dialog" );
         QVERIFY( ckToNormal != nullptr );
         ckToNormal->setChecked( false );

         QLineEdit* lePhAfter       = visibleChildByAccessibleName<QLineEdit>( panel, "pH" );
         QLineEdit* leCompressAfter = visibleChildByAccessibleName<QLineEdit>( panel, "Compressibility" );
         QVERIFY( lePhAfter != nullptr && leCompressAfter != nullptr );
         QCOMPARE( lePhAfter->text(), QString::number( buffer.pH, 'f', 4 ) );
         QCOMPARE( leCompressAfter->text(), QString::number( buffer.compressibility, 'e', 4 ) );
         QCOMPARE( leCompressAfter->text().toDouble(), 0.0 );
      }

      void cosedToggleClearsBothComponentFamiliesInBothDirections()
      {
         int             inv     = 1;
         int             from_db = 0;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &inv, &from_db, &buffer );
         panel.init_buffer();

         US_BufferComponent bc;
         bc.componentID = "1";
         bc.name        = "NaCl";
         bc.unit        = "mM";
         buffer.component << bc;
         buffer.componentIDs << "1";
         buffer.concentration << 150.0;
         buffer.cosed_component << component( "StaleCosed", 0.1, true );
         buffer.cosed_componentIDs << "99";

         QCheckBox* ckToCosed = visibleButtonWithText<QCheckBox>( panel, "Switch to cosedimenting buffer dialog" );
         QVERIFY( ckToCosed != nullptr );
         ckToCosed->setChecked( true );

         QVERIFY( buffer.component.isEmpty() );
         QVERIFY( buffer.componentIDs.isEmpty() );
         QVERIFY( buffer.concentration.isEmpty() );
         QVERIFY( buffer.cosed_component.isEmpty() );
         QVERIFY( buffer.cosed_componentIDs.isEmpty() );

         QLineEdit*   leName   = visibleChildByAccessibleName<QLineEdit>( panel, "Cosedimenting Component Name" );
         QLineEdit*   leConcen = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QPushButton* pbUpper  = visibleGridWidgetAt<QPushButton>( panel, 10, 6 );
         QVERIFY( leName != nullptr && leConcen != nullptr && pbUpper != nullptr );
         leName->setText( "Sucrose" );
         leConcen->setText( "300" );
         pbUpper->click();
         QCOMPARE( buffer.cosed_component.size(), 1 );

         // Also verify stale normal-mode fields are cleared on the reverse toggle
         buffer.component << bc;
         buffer.componentIDs << "1";
         buffer.concentration << 150.0;

         QCheckBox* ckToNormal = visibleButtonWithText<QCheckBox>( panel, "Switch to normal buffer dialog" );
         QVERIFY( ckToNormal != nullptr );
         ckToNormal->setChecked( false );

         QVERIFY( buffer.component.isEmpty() );
         QVERIFY( buffer.componentIDs.isEmpty() );
         QVERIFY( buffer.concentration.isEmpty() );
         QVERIFY( buffer.cosed_component.isEmpty() );
         QVERIFY( buffer.cosed_componentIDs.isEmpty() );
      }

      void returningToNewTabAfterSelectingCosedBufferStartsClean()
      {
         const QString bufferDir = US_Settings::dataDir() + "/buffers";
         QVERIFY( QDir().mkpath( bufferDir ) );
         const QString filePath = bufferDir + "/B9999998.xml";
         const auto    cleanup  = qScopeGuard( [&]() { QFile::remove( filePath ); } );

         US_Buffer     diskBuf;
         diskBuf.GUID            = US_Util::new_guid();
         diskBuf.description     = "Stored Cosed Leak Test";
         diskBuf.density         = 1.05;
         diskBuf.viscosity       = 1.15;
         diskBuf.pH              = 6.2;
         diskBuf.compressibility = 3.1e-5;
         diskBuf.manual          = true;

         US_CosedComponent upper = component( "Sucrose", 0.25, true );
         upper.componentID       = "1";
         upper.GUID              = US_Util::new_guid();
         upper.s_coeff           = 1.5e-13;
         upper.d_coeff           = 5.2e-6;
         upper.vbar              = 0.615;
         upper.dens_coeff[0]     = 1.05;
         upper.visc_coeff[0]     = 1.15;

         US_CosedComponent lower = component( "D2O", 1.0, false );
         lower.componentID       = "2";
         lower.GUID              = US_Util::new_guid();
         lower.dens_coeff[0]     = 1.05;
         lower.visc_coeff[0]     = 1.15;

         diskBuf.cosed_component << upper << lower;
         diskBuf.cosed_componentIDs << "1" << "2";
         QVERIFY( diskBuf.writeToDisk( filePath ) );

         US_BufferGui        dlg( false, US_Buffer(), US_Disk_DB_Controls::Disk );
         QTabWidget*         tabWidget = dlg.findChild<QTabWidget*>();
         US_BufferGuiSelect* selectTab = dlg.findChild<US_BufferGuiSelect*>();
         US_BufferGuiNew*    newTab    = dlg.findChild<US_BufferGuiNew*>();
         QVERIFY( tabWidget != nullptr && selectTab != nullptr && newTab != nullptr );

         const auto selectStoredCosedBuffer = [&]()
         {
            tabWidget->setCurrentIndex( 0 );
            QListWidget* lwBuffers = visibleChildByAccessibleName<QListWidget>( *selectTab, "Buffers" );
            QVERIFY( lwBuffers != nullptr );
            int targetRow = -1;
            for ( int ii = 0; ii < lwBuffers->count(); ++ii )
            {
               if ( lwBuffers->item( ii )->text() == "Stored Cosed Leak Test" )
               {
                  targetRow = ii;
                  break;
               }
            }
            QVERIFY( targetRow >= 0 );
            lwBuffers->setCurrentRow( targetRow );
            QCOMPARE( selectTab->buffer->cosed_component.size(), 2 );
            QCOMPARE( selectTab->buffer->pH, 6.2 );
            QCOMPARE( selectTab->buffer->compressibility, 3.1e-5 );
         };

         // Path 1: enter New in cosed mode, select stored cosed buffer on Select, return to New
         tabWidget->setCurrentIndex( 1 );
         QCheckBox* ckToCosed = visibleButtonWithText<QCheckBox>( *newTab, "Switch to cosedimenting buffer dialog" );
         QVERIFY( ckToCosed != nullptr );
         ckToCosed->setChecked( true );

         selectStoredCosedBuffer();
         tabWidget->setCurrentIndex( 1 );

         QVERIFY( selectTab->buffer->cosed_component.isEmpty() );
         QVERIFY( selectTab->buffer->cosed_componentIDs.isEmpty() );
         QVERIFY( selectTab->buffer->component.isEmpty() );
         QVERIFY( selectTab->buffer->componentIDs.isEmpty() );
         QVERIFY( selectTab->buffer->concentration.isEmpty() );
         QCOMPARE( selectTab->buffer->pH, WATER_PH );
         QCOMPARE( selectTab->buffer->compressibility, 0.0 );
         QCOMPARE( selectTab->buffer->density, DENS_20W );
         QCOMPARE( selectTab->buffer->viscosity, VISC_20W );
         QVERIFY( selectTab->buffer->description.isEmpty() );
         QVERIFY( selectTab->buffer->GUID.isEmpty() );
         QVERIFY( !selectTab->buffer->manual );

         QListWidget* lwUpper   = visibleChildByAccessibleName<QListWidget>( *newTab, "Upper Cosedimenting Components" );
         QListWidget* lwLower   = visibleChildByAccessibleName<QListWidget>( *newTab, "Lower Cosedimenting Components" );
         QLineEdit*   leDescrip = visibleChildByAccessibleName<QLineEdit>( *newTab, "Description" );
         QPushButton* pbAccept  = visibleButtonWithText<QPushButton>( *newTab, "Accept" );
         QVERIFY( lwUpper != nullptr && lwLower != nullptr && leDescrip != nullptr && pbAccept != nullptr );
         QCOMPARE( lwUpper->count(), 0 );
         QCOMPARE( lwLower->count(), 0 );
         QVERIFY( leDescrip->text().isEmpty() );
         QVERIFY( !pbAccept->isEnabled() );

         // Visiting Settings and returning preserves an in-progress New entry
         leDescrip->setText( "In Progress Cosed" );
         tabWidget->setCurrentIndex( 3 );
         tabWidget->setCurrentIndex( 1 );
         QCOMPARE( leDescrip->text(), QString( "In Progress Cosed" ) );

         // Path 2: switch to normal mode, select stored cosed buffer on Select, return to New and select water
         QCheckBox* ckToNormal = visibleButtonWithText<QCheckBox>( *newTab, "Switch to normal buffer dialog" );
         QVERIFY( ckToNormal != nullptr );
         ckToNormal->setChecked( false );

         selectStoredCosedBuffer();
         tabWidget->setCurrentIndex( 1 );

         QVERIFY( selectTab->buffer->cosed_component.isEmpty() );
         QVERIFY( selectTab->buffer->cosed_componentIDs.isEmpty() );
         QCOMPARE( selectTab->buffer->pH, WATER_PH );
         QCOMPARE( selectTab->buffer->compressibility, 0.0 );

         QLineEdit*   lePh       = visibleChildByAccessibleName<QLineEdit>( *newTab, "pH" );
         QLineEdit*   leCompress = visibleChildByAccessibleName<QLineEdit>( *newTab, "Compressibility" );
         QListWidget* lwAll      = visibleChildByAccessibleName<QListWidget>( *newTab, "Available Components" );
         QListWidget* lwBuf      = visibleChildByAccessibleName<QListWidget>( *newTab, "Buffer Components" );
         QVERIFY( lePh != nullptr && leCompress != nullptr && lwAll != nullptr && lwBuf != nullptr );
         QCOMPARE( lePh->text(), QString::number( WATER_PH, 'f', 4 ) );
         QCOMPARE( leCompress->text(), QString::number( 0.0, 'e', 4 ) );
         QCOMPARE( lwBuf->count(), 0 );

         QListWidgetItem* waterItem = nullptr;
         for ( int ii = 0; ii < lwAll->count(); ++ii )
         {
            if ( lwAll->item( ii )->text() == "Water (H2O)" )
            {
               waterItem = lwAll->item( ii );
               break;
            }
         }
         QVERIFY( waterItem != nullptr );
         emit lwAll->itemDoubleClicked( waterItem );

         QCOMPARE( lwBuf->count(), 1 );
         QVERIFY( selectTab->buffer->cosed_component.isEmpty() );
         QVERIFY( selectTab->buffer->cosed_componentIDs.isEmpty() );
         QCOMPARE( selectTab->buffer->density, DENS_20W );
         QCOMPARE( selectTab->buffer->viscosity, VISC_20W );
         QCOMPARE( selectTab->buffer->pH, WATER_PH );
         QCOMPARE( selectTab->buffer->compressibility, 0.0 );
      }

      void loneLowerExcessComponentIsRejectedAsIncompatibleBase()
      {
         int             inv     = 1;
         int             from_db = 0;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &inv, &from_db, &buffer );
         panel.init_buffer();
         QSignalSpy acceptedSpy( &panel, &US_BufferGuiNew::newBufAccepted );

         QCheckBox* ckToCosed = visibleButtonWithText<QCheckBox>( panel, "Switch to cosedimenting buffer dialog" );
         QVERIFY( ckToCosed != nullptr );
         ckToCosed->setChecked( true );

         QLineEdit*   leDescrip = visibleChildByAccessibleName<QLineEdit>( panel, "Description" );
         QLineEdit*   leName    = visibleChildByAccessibleName<QLineEdit>( panel, "Cosedimenting Component Name" );
         QLineEdit*   leConcen  = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QPushButton* pbUpper   = visibleGridWidgetAt<QPushButton>( panel, 10, 6 );
         QPushButton* pbLower   = visibleGridWidgetAt<QPushButton>( panel, 15, 6 );
         QPushButton* pbAccept  = visibleButtonWithText<QPushButton>( panel, "Accept" );
         QVERIFY( leDescrip != nullptr && leName != nullptr && leConcen != nullptr );
         QVERIFY( pbUpper != nullptr && pbLower != nullptr && pbAccept != nullptr );

         leDescrip->setText( "Lone Lower Excess Test" );
         emit leDescrip->editingFinished();

         leName->setText( "NaCl" );
         leConcen->setText( "500" );
         pbLower->click();

         leName->setText( "NaCl" );
         leConcen->setText( "200" );
         pbUpper->click();

         QVERIFY( pbAccept->isEnabled() );

         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         pbAccept->click();
         US_Notify::setNotifierForTests( {} );

         QCOMPARE( acceptedSpy.count(), 0 );
         QCOMPARE( notifier->messages.size(), 1 );
         QVERIFY2( notifier->messages.first().contains( "Incompatible base buffer" ), qPrintable( notifier->messages.first() ) );
         QCOMPARE( buffer.cosed_component.size(), 2 );
         QVERIFY( buffer.GUID.isEmpty() );
      }

      void removeCosedcompRemovesOnlyMatchingLayerItem()
      {
         int             inv     = 1;
         int             from_db = 0;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &inv, &from_db, &buffer );
         panel.init_buffer();

         QCheckBox* ckToCosed = visibleButtonWithText<QCheckBox>( panel, "Switch to cosedimenting buffer dialog" );
         QVERIFY( ckToCosed != nullptr );
         ckToCosed->setChecked( true );

         QLineEdit*   leDescrip = visibleChildByAccessibleName<QLineEdit>( panel, "Description" );
         QLineEdit*   leName    = visibleChildByAccessibleName<QLineEdit>( panel, "Cosedimenting Component Name" );
         QLineEdit*   leConcen  = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QPushButton* pbUpper   = visibleGridWidgetAt<QPushButton>( panel, 10, 6 );
         QPushButton* pbLower   = visibleGridWidgetAt<QPushButton>( panel, 15, 6 );
         QListWidget* lwUpper   = visibleChildByAccessibleName<QListWidget>( panel, "Upper Cosedimenting Components" );
         QListWidget* lwLower   = visibleChildByAccessibleName<QListWidget>( panel, "Lower Cosedimenting Components" );
         QPushButton* pbAccept  = visibleButtonWithText<QPushButton>( panel, "Accept" );
         QVERIFY( leDescrip != nullptr && leName != nullptr && leConcen != nullptr );
         QVERIFY( pbUpper != nullptr && pbLower != nullptr && lwUpper != nullptr && lwLower != nullptr && pbAccept != nullptr );

         leDescrip->setText( "Remove Cosed Test" );
         emit leDescrip->editingFinished();

         leName->setText( "SharedComp" );
         leConcen->setText( "200" );
         pbUpper->click();

         leName->setText( "SharedComp" );
         leConcen->setText( "100" );
         pbLower->click();

         QCOMPARE( lwUpper->count(), 1 );
         QCOMPARE( lwLower->count(), 1 );
         QCOMPARE( buffer.cosed_component.size(), 2 );
         QVERIFY( pbAccept->isEnabled() );

         const auto clickMessageBoxButton = [&]( const QString& text )
         {
            const QString targetText = text;
            QTimer::singleShot( 0,
                                &panel,
                                [&panel, targetText]()
                                {
                                   Q_UNUSED( panel );
                                   if ( auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() ) )
                                   {
                                      for ( QAbstractButton* btn : box->buttons() )
                                      {
                                         if ( btn->text().remove( '&' ) == targetText )
                                         {
                                            btn->click();
                                            return;
                                         }
                                      }
                                      box->reject();
                                   }
                                } );
         };

         // Cancel keeps both entries
         clickMessageBoxButton( "Cancel" );
         emit lwUpper->itemDoubleClicked( lwUpper->item( 0 ) );
         QCOMPARE( lwUpper->count(), 1 );
         QCOMPARE( lwLower->count(), 1 );
         QCOMPARE( buffer.cosed_component.size(), 2 );

         // Confirming removes only the upper entry
         clickMessageBoxButton( "Yes" );
         emit lwUpper->itemDoubleClicked( lwUpper->item( 0 ) );
         QCOMPARE( lwUpper->count(), 0 );
         QCOMPARE( lwLower->count(), 1 );
         QCOMPARE( buffer.cosed_component.size(), 1 );
         QVERIFY( !buffer.cosed_component.first().overlaying );
         QVERIFY( pbAccept->isEnabled() );

         // Removing the remaining lower entry clears the buffer and disables Accept
         clickMessageBoxButton( "Yes" );
         emit lwLower->itemDoubleClicked( lwLower->item( 0 ) );
         QCOMPARE( lwLower->count(), 0 );
         QVERIFY( buffer.cosed_component.isEmpty() );
         QVERIFY( buffer.cosed_componentIDs.isEmpty() );
         QVERIFY( !pbAccept->isEnabled() );
      }

      void nonFiniteConcentrationsAreRejected()
      {
         int             inv     = 1;
         int             from_db = 0;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &inv, &from_db, &buffer );
         panel.init_buffer();

         QLineEdit*   leConcen = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QListWidget* lwBuf    = visibleChildByAccessibleName<QListWidget>( panel, "Buffer Components" );
         QVERIFY( leConcen != nullptr && lwBuf != nullptr );

         const QStringList nonFiniteInputs{ "nan", "NaN", "inf", "-inf", "Inf" };
         for ( const QString& input : nonFiniteInputs )
         {
            leConcen->setText( input );
            emit leConcen->editingFinished();
            QVERIFY( leConcen->text().isEmpty() );
            QVERIFY( buffer.component.isEmpty() );
            QCOMPARE( lwBuf->count(), 0 );
         }

         QCheckBox* ckToCosed = visibleButtonWithText<QCheckBox>( panel, "Switch to cosedimenting buffer dialog" );
         QVERIFY( ckToCosed != nullptr );
         ckToCosed->setChecked( true );

         QLineEdit*   leName        = visibleChildByAccessibleName<QLineEdit>( panel, "Cosedimenting Component Name" );
         QLineEdit*   leCosedConcen = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QPushButton* pbUpper       = visibleGridWidgetAt<QPushButton>( panel, 10, 6 );
         QPushButton* pbLower       = visibleGridWidgetAt<QPushButton>( panel, 15, 6 );
         QListWidget* lwUpper       = visibleChildByAccessibleName<QListWidget>( panel, "Upper Cosedimenting Components" );
         QListWidget* lwLower       = visibleChildByAccessibleName<QListWidget>( panel, "Lower Cosedimenting Components" );
         QVERIFY( leName != nullptr && leCosedConcen != nullptr && pbUpper != nullptr && pbLower != nullptr );
         QVERIFY( lwUpper != nullptr && lwLower != nullptr );

         leName->setText( "NaCl" );
         for ( const QString& input : nonFiniteInputs )
         {
            leCosedConcen->setText( input );
            pbUpper->click();
            QVERIFY( leCosedConcen->text().isEmpty() );
            QVERIFY( buffer.cosed_component.isEmpty() );
            QCOMPARE( lwUpper->count(), 0 );

            leCosedConcen->setText( input );
            pbLower->click();
            QVERIFY( leCosedConcen->text().isEmpty() );
            QVERIFY( buffer.cosed_component.isEmpty() );
            QCOMPARE( lwLower->count(), 0 );
         }
      }

      void baseBufferRequesterRejectsNonPositiveDensityOrViscosity()
      {
         QMap<QString, US_CosedComponent> base;
         base["D2O"] = component( "D2O", 1.0, false );

         double                 density   = 1.23;
         double                 viscosity = 2.34;
         US_BaseBufferRequester dialog( base, &density, &viscosity );

         QLineEdit*             leDens = lineEditForLabel( dialog, "Density (20" + DEGC + ", g/cm<sup>3</sup>):" );
         QLineEdit*             leVisc = lineEditForLabel( dialog, "Viscosity (20" + DEGC + ", cP):" );
         QVERIFY( leDens != nullptr && leVisc != nullptr );

         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );

         const QList<QPair<QString, QString>> invalidPairs{ { "0", "1.0" },    { "-1.1", "1.0" }, { "1.0", "0" },
                                                            { "1.0", "-0.5" }, { "nan", "1.0" },  { "1.0", "inf" } };
         for ( int ii = 0; ii < invalidPairs.size(); ++ii )
         {
            leDens->setText( invalidPairs[ii].first );
            leVisc->setText( invalidPairs[ii].second );
            QVERIFY( QMetaObject::invokeMethod( &dialog, "accept", Qt::DirectConnection ) );
            QVERIFY( dialog.result() != static_cast<int>( QDialog::Accepted ) );
            QCOMPARE( density, 1.23 );
            QCOMPARE( viscosity, 2.34 );
            QCOMPARE( notifier->messages.size(), ii + 1 );
            QVERIFY( notifier->messages.last().contains( "Invalid Input" ) );
         }

         US_Notify::setNotifierForTests( {} );
      }

      void mouseClickingCosedAfterTypingConcentrationDoesNotCrash()
      {
         const auto runCase = []( bool selectComponent )
         {
            const QString compDir    = US_Settings::appBaseDir() + "/etc";
            const QString compXml    = compDir + "/bufferComponents.xml";
            const bool    hadCompXml = QFile::exists( compXml );
            const bool    hadCompDir = QDir( compDir ).exists();
            if ( selectComponent && !hadCompXml )
            {
               QVERIFY( QDir().mkpath( compDir ) );
               US_BufferComponent nacl;
               nacl.componentID = "70";
               nacl.name        = "Sodium chloride";
               nacl.unit        = "mM";
               nacl.range       = "0-5.326 M";
               nacl.grad_form   = false;
               QMap<QString, US_BufferComponent> comps;
               comps[nacl.componentID] = nacl;
               US_BufferComponent::putAllToHD( comps );
            }
            const auto cleanup = qScopeGuard(
               [&]()
               {
                  if ( selectComponent && !hadCompXml )
                  {
                     QFile::remove( compXml );
                     if ( !hadCompDir )
                     {
                        QDir().rmdir( compDir );
                     }
                  }
               } );

            int             inv     = 1;
            int             from_db = 0;
            US_Buffer       buffer;
            US_BufferGuiNew panel( &inv, &from_db, &buffer );
            panel.init_buffer();
            panel.show();
            QVERIFY( QTest::qWaitForWindowExposed( &panel ) );

            QListWidget* lwAll     = visibleChildByAccessibleName<QListWidget>( panel, "Available Components" );
            QLineEdit*   leConcen  = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
            QCheckBox*   ckToCosed = visibleButtonWithText<QCheckBox>( panel, "Switch to cosedimenting buffer dialog" );
            QVERIFY( lwAll != nullptr && leConcen != nullptr && ckToCosed != nullptr );

            if ( selectComponent )
            {
               QListWidgetItem* compItem = nullptr;
               for ( int ii = 0; ii < lwAll->count(); ++ii )
               {
                  QListWidgetItem* candidate = lwAll->item( ii );
                  if ( candidate->type() > 0 && candidate->text().contains( "Sodium chloride" ) )
                  {
                     compItem = candidate;
                     break;
                  }
               }
               if ( compItem == nullptr )
               {
                  for ( int ii = 0; ii < lwAll->count(); ++ii )
                  {
                     QListWidgetItem* candidate = lwAll->item( ii );
                     if ( candidate->type() > 0 && candidate->text().contains( " M)" ) )
                     {
                        compItem = candidate;
                        break;
                     }
                  }
               }
               QVERIFY( compItem != nullptr );
               lwAll->setCurrentItem( compItem );
               QVERIFY( lwAll->currentItem() == compItem );
               QVERIFY( leConcen->isEnabled() );
            }
            else
            {
               lwAll->setCurrentRow( -1 );
               QVERIFY( lwAll->currentItem() == nullptr );
            }

            leConcen->setFocus();
            QTest::keyClicks( leConcen, "125" );
            QCOMPARE( leConcen->text(), QString( "125" ) );

            QTest::mouseClick( ckToCosed, Qt::LeftButton );
            qApp->processEvents();

            QVERIFY( QApplication::activeModalWidget() == nullptr );
            QVERIFY( ckToCosed->isChecked() );
            QCOMPARE( ckToCosed->text(), QString( "Switch to normal buffer dialog" ) );
            QVERIFY( visibleChildByAccessibleName<QListWidget>( panel, "Upper Cosedimenting Components" ) != nullptr );
            QVERIFY( visibleChildByAccessibleName<QListWidget>( panel, "Lower Cosedimenting Components" ) != nullptr );
            QVERIFY( buffer.component.isEmpty() );
            QVERIFY( buffer.cosed_component.isEmpty() );
         };

         runCase( false );
         runCase( true );
      }

      void visitingSelectOrEditWithoutLoadingOrModifyingPreservesInProgressNewBuffer()
      {
         US_BufferGui        dlg( false, US_Buffer(), US_Disk_DB_Controls::Disk );
         QTabWidget*         tabWidget = dlg.findChild<QTabWidget*>();
         US_BufferGuiSelect* selectTab = dlg.findChild<US_BufferGuiSelect*>();
         US_BufferGuiNew*    newTab    = dlg.findChild<US_BufferGuiNew*>();
         QVERIFY( tabWidget != nullptr && selectTab != nullptr && newTab != nullptr );

         tabWidget->setCurrentIndex( 1 );

         QLineEdit*   leDescrip = visibleChildByAccessibleName<QLineEdit>( *newTab, "Description" );
         QListWidget* lwAll     = visibleChildByAccessibleName<QListWidget>( *newTab, "Available Components" );
         QListWidget* lwBuf     = visibleChildByAccessibleName<QListWidget>( *newTab, "Buffer Components" );
         QPushButton* pbAccept  = visibleButtonWithText<QPushButton>( *newTab, "Accept" );
         QVERIFY( leDescrip != nullptr && lwAll != nullptr && lwBuf != nullptr && pbAccept != nullptr );

         leDescrip->setText( "In Progress Normal Buffer" );
         emit             leDescrip->editingFinished();

         QListWidgetItem* waterItem = nullptr;
         for ( int ii = 0; ii < lwAll->count(); ++ii )
         {
            if ( lwAll->item( ii )->text() == "Water (H2O)" )
            {
               waterItem = lwAll->item( ii );
               break;
            }
         }
         QVERIFY( waterItem != nullptr );
         emit lwAll->itemDoubleClicked( waterItem );

         QCOMPARE( leDescrip->text(), QString( "In Progress Normal Buffer" ) );
         QCOMPARE( lwBuf->count(), 1 );
         QVERIFY( pbAccept->isEnabled() );

         // Visit Select without selecting any stored buffer, then return to New
         tabWidget->setCurrentIndex( 0 );
         QListWidget* lwBuffers = visibleChildByAccessibleName<QListWidget>( *selectTab, "Buffers" );
         QVERIFY( lwBuffers != nullptr );
         QCOMPARE( lwBuffers->currentRow(), -1 );

         tabWidget->setCurrentIndex( 1 );
         QCOMPARE( leDescrip->text(), QString( "In Progress Normal Buffer" ) );
         QCOMPARE( lwBuf->count(), 1 );
         QCOMPARE( lwBuf->item( 0 )->text(), QString( "Water (H2O)" ) );
         QCOMPARE( selectTab->buffer->description, QString( "In Progress Normal Buffer" ) );
         QCOMPARE( selectTab->buffer->density, DENS_20W );
         QCOMPARE( selectTab->buffer->viscosity, VISC_20W );
         QVERIFY( pbAccept->isEnabled() );

         // Visit Edit without modifying the buffer, then return to New
         tabWidget->setCurrentIndex( 2 );
         tabWidget->setCurrentIndex( 1 );
         QCOMPARE( leDescrip->text(), QString( "In Progress Normal Buffer" ) );
         QCOMPARE( lwBuf->count(), 1 );
         QCOMPARE( lwBuf->item( 0 )->text(), QString( "Water (H2O)" ) );
         QVERIFY( pbAccept->isEnabled() );
      }
};

US3_GUI_TEST_MAIN( US_BufferGuiTest )
#include "test_us_buffer_gui.moc"
