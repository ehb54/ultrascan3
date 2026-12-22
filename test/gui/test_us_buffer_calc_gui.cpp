//! \file test_us_buffer_calc_gui.cpp
// Characterizes the New Buffer panel's range check, density, viscosity and
// temperature results so they can be moved without changing.

#include "us3_gui_test_main.h"

#include <QCheckBox>
#include <QLineEdit>
#include <QListWidget>
#include <QSlider>
#include <QStringList>
#include <cmath>

// The panel's members are private; the tests read and drive them directly.
#define private public
#include "us_buffer_gui.h"
#undef private
#include "us_buffer.h"
#include "us_notify.h"

namespace
{
class RecordingNotifier : public US_Notifier
{
   public:
      void notify( Kind, QWidget*, const QString& title, const QString& text ) override
      {
         messages << title + ": " + text;
      }

      QStringList messages;
};

// Values copied from etc/bufferComponents.xml.
US_BufferComponent sodiumChloride()
{
   US_BufferComponent c;
   c.componentID     = "70";
   c.name            = "Sodium chloride";
   c.unit            = "mM";
   c.range           = "0-5.326 M";
   const double d[6] = { 0.99823, 0.0, 4.14712, -1.23975, 1.15528, -5.21415 };
   const double v[6] = { 1.00193, -5.05987, 9.63862, 0.0, 31.6583, 0.0 };
   for ( int i = 0; i < 6; i++ )
   {
      c.dens_coeff[i] = d[i];
      c.visc_coeff[i] = v[i];
   }
   return c;
}

US_BufferComponent tris()
{
   US_BufferComponent c;
   c.componentID     = "92";
   c.name            = "Tris(hydroxymethyl)aminomethane";
   c.unit            = "mM";
   c.range           = "0-3.657 M";
   const double d[6] = { 0.99823, 0.0, 2.84717, 1.31068, -3.93586, 38.96285 };
   const double v[6] = { 0.99846, 0.0, 32.16556, 59.46483, 344.51401, 0.0 };
   for ( int i = 0; i < 6; i++ )
   {
      c.dens_coeff[i] = d[i];
      c.visc_coeff[i] = v[i];
   }
   return c;
}

// Same chemistry as sodium chloride, range stated in the component's own unit.
US_BufferComponent creatinineLike()
{
   US_BufferComponent c = sodiumChloride();
   c.componentID        = "16";
   c.name               = "Creatinine";
   c.range              = "0-721 mM";
   return c;
}

// A component whose unit is M.
US_BufferComponent molarSalt( const QString& range )
{
   US_BufferComponent c = sodiumChloride();
   c.componentID        = "900";
   c.name               = "Molar salt";
   c.unit               = "M";
   c.range              = range;
   return c;
}
} // namespace

class US_BufferCalcGuiTest : public QObject
{
      Q_OBJECT

   private:
      QSharedPointer<RecordingNotifier> notifier;
      int                               investigator = 1;
      int                               from_db      = 0;
      US_Buffer                         buffer;

      // Enter a concentration for a component, as the panel's add button does.
      static void                       enter( US_BufferGuiNew& panel, const US_BufferComponent& comp, double concen )
      {
         panel.component_list[comp.componentID] = comp;
         auto* item                             = new QListWidgetItem( comp.name, panel.lw_allcomps, comp.componentID.toInt() );
         panel.lw_allcomps->setCurrentItem( item );
         panel.le_concen->setText( QString::number( concen, 'g', 12 ) );
         QVERIFY( QMetaObject::invokeMethod( &panel, "add_component" ) );
      }

   private slots:
      void init()
      {
         notifier = QSharedPointer<RecordingNotifier>( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         buffer = US_Buffer();
      }

      void cleanup()
      {
         US_Notify::setNotifierForTests( {} );
      }

      void singleComponentRecipe()
      {
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         enter( panel, sodiumChloride(), 150.0 );
         QVERIFY( notifier->messages.isEmpty() );
         QCOMPARE( buffer.component.size(), 1 );
         QVERIFY( std::fabs( buffer.density - 1.0044231728923365 ) < 1e-12 );
         QVERIFY( std::fabs( buffer.viscosity - 1.0160620377485756 ) < 1e-12 );
      }

      void twoComponentRecipe()
      {
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         enter( panel, tris(), 20.0 );
         enter( panel, sodiumChloride(), 150.0 );
         QCOMPARE( buffer.component.size(), 2 );
         QVERIFY( std::fabs( buffer.density - 1.0050101280218824 ) < 1e-12 );
         QVERIFY( std::fabs( buffer.viscosity - 1.0209870787694528 ) < 1e-12 );
      }

      void molarUnitConcentrationIsUsedAsEntered()
      {
         // 0.15 in M and 150 in mM are the same molarity, so the results agree.
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         enter( panel, molarSalt( "0-5.326 M" ), 0.15 );
         QVERIFY( notifier->messages.isEmpty() );
         QVERIFY( std::fabs( buffer.density - 1.0044231728923365 ) < 1e-12 );
         QVERIFY( std::fabs( buffer.viscosity - 1.0160620377485756 ) < 1e-12 );
      }

      void reenteringAComponentReplacesItsConcentration()
      {
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         enter( panel, sodiumChloride(), 20.0 );
         enter( panel, sodiumChloride(), 150.0 );
         QCOMPARE( buffer.component.size(), 1 );
         QCOMPARE( buffer.concentration.first(), 150.0 );
         QVERIFY( std::fabs( buffer.density - 1.0044231728923365 ) < 1e-12 );
      }

      void rangeInMolarIsScaledForAMillimolarComponent()
      {
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         enter( panel, sodiumChloride(), 5326.0 ); // top edge, 5.326 M
         QVERIFY( notifier->messages.isEmpty() );
         QCOMPARE( buffer.component.size(), 1 );
         QVERIFY( std::fabs( buffer.density - 1.197196807586433 ) < 1e-12 );
         QVERIFY( std::fabs( buffer.viscosity - 1.9850664540403788 ) < 1e-12 );
      }

      void aboveTheTopEdgeIsRefused()
      {
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         enter( panel, sodiumChloride(), 5326.001 );
         QCOMPARE( notifier->messages.size(), 1 );
         QVERIFY( notifier->messages.first().startsWith( "Concentration Out of Range" ) );
         QVERIFY( notifier->messages.first().contains( "0 - 5326 mM" ) );
         QCOMPARE( buffer.component.size(), 0 );
      }

      void negativeConcentrationIsRefused()
      {
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         enter( panel, sodiumChloride(), -1.0 );
         QCOMPARE( notifier->messages.size(), 1 );
         QCOMPARE( buffer.component.size(), 0 );
      }

      void zeroConcentrationIsIgnoredQuietly()
      {
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         enter( panel, sodiumChloride(), 0.0 );
         QVERIFY( notifier->messages.isEmpty() );
         QCOMPARE( buffer.component.size(), 0 );
      }

      void rangeInMillimolarForAMillimolarComponentIsNotScaled()
      {
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         enter( panel, creatinineLike(), 721.0 );
         QVERIFY( notifier->messages.isEmpty() );
         QCOMPARE( buffer.component.size(), 1 );
         enter( panel, creatinineLike(), 721.5 );
         QCOMPARE( notifier->messages.size(), 1 );
      }

      // Check specifically: a range written in mM for a component whose unit is M.
      // The limits are not converted, so they are compared with the M entry as written.
      void millimolarRangeWithMolarUnitIsNotConverted()
      {
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         enter( panel, molarSalt( "0-721 mM" ), 500.0 ); // 500 M passes a 721 limit read as M
         QVERIFY( notifier->messages.isEmpty() );
         QCOMPARE( buffer.component.size(), 1 );
         enter( panel, molarSalt( "0-721 mM" ), 0.5 ); // 0.5 M, i.e. 500 mM, also passes
         QVERIFY( notifier->messages.isEmpty() );
         enter( panel, molarSalt( "0-721 mM" ), 722.0 );
         QCOMPARE( notifier->messages.size(), 1 );
         QVERIFY( notifier->messages.first().contains( "0 - 721 M" ) );
      }

      void waterAndEmptyRecipeKeepDensityUnset()
      {
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         buffer.density   = 0.0;
         buffer.viscosity = 0.0;
         QVERIFY( QMetaObject::invokeMethod( &panel, "recalc_density" ) );
         QVERIFY( QMetaObject::invokeMethod( &panel, "recalc_viscosity" ) );
         QCOMPARE( buffer.density, 0.0 );
         QCOMPARE( buffer.viscosity, 0.0 );
         QVERIFY( panel.le_density->text().isEmpty() );
         QVERIFY( panel.le_viscos->text().isEmpty() );
      }

      void manualValuesAreKeptAsTyped()
      {
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         panel.ck_manual->setChecked( true );
         QVERIFY( buffer.manual );
         panel.le_density->setText( "1.0500" );
         panel.le_viscos->setText( "1.2500" );
         QVERIFY( QMetaObject::invokeMethod( &panel, "density" ) );
         QVERIFY( QMetaObject::invokeMethod( &panel, "viscosity" ) );
         panel.sl_temp->setValue( 4 );
         QCOMPARE( buffer.density, 1.05 );
         QCOMPARE( buffer.viscosity, 1.25 );
         QCOMPARE( panel.le_density->text(), QString( "1.0500" ) );
         QCOMPARE( panel.le_viscos->text(), QString( "1.2500" ) );
      }

      void temperatureCorrectionChangesTheDisplayOnly()
      {
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         enter( panel, sodiumChloride(), 150.0 );
         const QString dens20 = panel.le_density->text();
         panel.sl_temp->setValue( 4 );
         QCOMPARE( panel.le_density->text(), QString( "1.0062" ) );
         QCOMPARE( panel.le_viscos->text(), QString( "1.58995" ) );
         panel.sl_temp->setValue( 20 );
         QCOMPARE( panel.le_density->text(), dens20 );
         QVERIFY( std::fabs( buffer.density - 1.0044231728923365 ) < 1e-12 );
         QVERIFY( std::fabs( buffer.viscosity - 1.0160620377485756 ) < 1e-12 );
      }
};

US3_GUI_TEST_MAIN( US_BufferCalcGuiTest )
#include "test_us_buffer_calc_gui.moc"
