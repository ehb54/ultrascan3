//! \file test_us_buffer_gui.cpp
// Tests for US_BufferGui panels, co-sedimenting dialogs, DB refusal handling and
// the new-component action, with connections supplied through the session's
// provider so no server is involved.

#include "us3_gui_test_main.h"

#include "us_component_dialog_driver.h"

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
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSet>
#include <QSharedPointer>
#include <QSignalSpy>
#include <QSlider>
#include <QStringList>
#include <QTabWidget>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <functional>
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
#include "us_settings.h"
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

#ifndef NO_DB
// What the connections were asked to do, each entry prefixed with the number
// of the connection it went to.
struct ServerLog
{
      int         opened = 0;
      QStringList calls;
      int         identityStatus = US_DB2::OK;
      int         level          = 4;

      int         saves() const
      {
         return calls.filter( "create_buffer_component" ).size();
      }
};

class RecordingDatabase : public US_DB2
{
   public:
      RecordingDatabase( ServerLog& log, int number ) : log( log ), number( number )
      {
      }

      using US_DB2::query;
      using US_DB2::statusQuery;

      void query( const QStringList& arguments ) override
      {
         record( arguments );
         const bool identity = arguments.value( 0 ) == "get_user_info";
         // Failing the reload that follows a save keeps the panel from writing
         // etc/bufferComponents.xml, which in a build tree is the source file.
         status              = identity ? log.identityStatus : US_DB2::DBERROR;
         row                 = identity && status == US_DB2::OK;
      }
      int statusQuery( const QStringList& arguments ) override
      {
         record( arguments );
         status = US_DB2::OK;
         return status;
      }
      bool next() override
      {
         const bool had = row;
         row            = false;
         return had;
      }
      QVariant value( unsigned column ) override
      {
         return column == 0 ? 11 : column == 5 ? log.level : 0;
      }
      int lastInsertID() override
      {
         return 1;
      }
      bool isConnected() override
      {
         return true;
      }
      QString instance() const override
      {
         return "recording/db";
      }
      int lastErrno() override
      {
         return status;
      }
      QString lastError() override
      {
         return status == US_DB2::OK ? QString() : QString( "the identity read failed" );
      }

   private:
      void record( const QStringList& arguments )
      {
         log.calls << QString( "%1:%2" ).arg( number ).arg( arguments.value( 0 ) );
      }

      ServerLog& log;
      int        number;
      int        status = US_DB2::OK;
      bool       row    = false;
};

class RecordingProvider : public IUS_DBProvider
{
   public:
      explicit RecordingProvider( ServerLog& log ) : log( log )
      {
      }

      std::unique_ptr<IUS_DB2> open() override
      {
         return std::unique_ptr<IUS_DB2>( new RecordingDatabase( log, ++log.opened ) );
      }

      ServerLog& log;
};

// Stands in for another sign-in backend.
struct ScriptedSignIn
{
      US_AuthenticationResult answer = US_AuthenticationResult::authenticated( "test/instance", 5, 2 );
      int                     asked  = 0;
};

// Built on the interface alone: no passwords, no master password.
class ScriptedAuthentication : public IUS_SecurityProvider
{
   public:
      explicit ScriptedAuthentication( ScriptedSignIn& script ) : script( script )
      {
      }

      US_AuthenticationResult identify( IUS_DB2& ) override
      {
         ++script.asked;
         return script.answer;
      }
      std::unique_ptr<IUS_DB2> connect( const QStringList& ) override
      {
         return nullptr; // the tests install the connection
      }
      QString signingLabel() const override
      {
         return {};
      }
      US_SigningResult reconfirm( const QString&, const QString&, IUS_Prompt& ) override
      {
         return US_SigningResult::unavailable( "not used" );
      }

      ScriptedSignIn& script;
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

// Answers the modal dialogs a call opens. The poll runs inside the call's
// nested event loop; the watchdog rejects whatever is still open once the
// bound passes, so a missing or stuck dialog fails the test instead of hanging.
class ModalDriver
{
   public:
      explicit ModalDriver( std::function<void( QDialog* )> handler_, int timeoutMs = 15000 ) : handler( std::move( handler_ ) )
      {
         QObject::connect( &poll, &QTimer::timeout, &poll, [this]() { tick(); } );
         poll.start( 10 );
         watchdog.setSingleShot( true );
         QObject::connect( &watchdog, &QTimer::timeout, &watchdog, [this]() { timedOut = true; } );
         watchdog.start( timeoutMs );
      }

      bool timedOut = false;

   private:
      void tick()
      {
         auto* dlg = qobject_cast<QDialog*>( QApplication::activeModalWidget() );
         if ( dlg == nullptr )
         {
            return;
         }
         if ( timedOut )
         {
            dlg->reject();
            return;
         }
         handler( dlg );
      }

      std::function<void( QDialog* )> handler;
      QTimer                          poll;
      QTimer                          watchdog;
};

const QStringList baseLabels{ "Density (20", "Viscosity (20" };
const QStringList lowerLabels{ "Sedimentation coefficient", "Diffusion Coefficient", "Vbar" };
const QStringList cosedLabels{ "Sedimentation coefficient", "Diffusion Coefficient",  "Vbar",
                               "Density coeff. 1 for",      "Density coeff. 2 for",   "Density coeff. 3 for",
                               "Density coeff. 4 for",      "Density coeff. 5 for",   "Viscosity coeff. 1 for",
                               "Viscosity coeff. 2 for",    "Viscosity coeff. 3 for", "Viscosity coeff. 4 for",
                               "Viscosity coeff. 5 for" };

// Opens each requester dialog of a co-sedimenting New buffer in turn and, in
// enter mode, types the scripted values and accepts. In keep mode it accepts
// the values the dialog shows. Either way it records what each dialog showed.
class RequesterScript
{
   public:
      // key: "Base", "Lower:<name>" or "Cosed:<name>"; values in label order
      QMap<QString, QStringList> entries;
      bool                       enter = true;

      QStringList                seen;
      QMap<QString, QStringList> shown;
      QMap<QString, bool>        openEnabled;
      QMap<QString, bool>        acceptEnabled;
      QStringList                problems;

      void                       operator()( QDialog* dlg )
      {
         QString          key;
         QStringList      labels;
         QString          buttonText = "Accept";
         const QByteArray cls        = dlg->metaObject()->className();
         if ( cls == "US_BaseBufferRequester" )
         {
            key    = "Base";
            labels = baseLabels;
         }
         else
         {
            for ( const QLabel* label : dlg->findChildren<QLabel*>() )
            {
               const QRegularExpressionMatch match =
                  QRegularExpression( "^The cosedimenting component (\\S+) is" ).match( label->text() );
               if ( match.hasMatch() )
               {
                  key = match.captured( 1 );
                  break;
               }
            }
            if ( cls == "US_LowerCosedComponentRequester" )
            {
               key        = "Lower:" + key;
               labels     = lowerLabels;
               buttonText = "Finish";
            }
            else
            {
               key    = "Cosed:" + key;
               labels = cosedLabels;
            }
         }
         seen << key;

         QStringList texts;
         for ( const QString& label : std::as_const( labels ) )
         {
            QLineEdit* edit = lineEditForLabel( *dlg, label );
            texts << ( edit != nullptr ? edit->text() : QStringLiteral( "<missing>" ) );
         }
         shown[key] = texts;
         if ( QPushButton* open = visibleButtonWithText<QPushButton>( *dlg, buttonText ) )
         {
            openEnabled[key] = open->isEnabled();
         }

         if ( enter )
         {
            const QStringList values = entries.value( key );
            if ( values.size() != labels.size() && !values.isEmpty() )
            {
               problems << "bad script for " + key;
            }
            for ( int ii = 0; ii < values.size() && ii < labels.size(); ++ii )
            {
               if ( QLineEdit* edit = lineEditForLabel( *dlg, labels[ii] ) )
               {
                  edit->setText( values[ii] );
               }
            }
         }

         QPushButton* pb = visibleButtonWithText<QPushButton>( *dlg, buttonText );
         if ( pb == nullptr )
         {
            problems << "no accept button in " + key;
            dlg->reject();
            return;
         }
         acceptEnabled[key] = pb->isEnabled();
         if ( !pb->isEnabled() )
         {
            problems << "accept disabled in " + key;
            dlg->reject();
            return;
         }
         pb->click();
      }
};

// A New panel in co-sedimenting mode with its component entry controls
struct CosedNewFixture
{
      int             inv     = 1;
      int             from_db = 0;
      US_Buffer       buffer;
      US_BufferGuiNew panel;
      QLineEdit*      leDescrip = nullptr;
      QLineEdit*      leName    = nullptr;
      QLineEdit*      leConcen  = nullptr;
      QPushButton*    pbUpper   = nullptr;
      QPushButton*    pbLower   = nullptr;
      QPushButton*    pbAccept  = nullptr;

      CosedNewFixture() : panel( &inv, &from_db, &buffer )
      {
      }

      bool setUp( const QString& description )
      {
         panel.init_buffer();
         QPushButton* pbToCosed = visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" );
         if ( pbToCosed == nullptr )
         {
            return false;
         }
         pbToCosed->click();
         leDescrip = visibleChildByAccessibleName<QLineEdit>( panel, "Description" );
         leName    = visibleChildByAccessibleName<QLineEdit>( panel, "Cosedimenting Component Name" );
         leConcen  = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         pbUpper   = visibleGridWidgetAt<QPushButton>( panel, 10, 6 );
         pbLower   = visibleGridWidgetAt<QPushButton>( panel, 15, 6 );
         pbAccept  = visibleButtonWithText<QPushButton>( panel, "Accept" );
         if ( leDescrip == nullptr || leName == nullptr || leConcen == nullptr || pbUpper == nullptr || pbLower == nullptr ||
              pbAccept == nullptr )
         {
            return false;
         }
         leDescrip->setText( description );
         emit leDescrip->editingFinished();
         return true;
      }

      void addComponent( const QString& name, const QString& mM, bool upper )
      {
         leName->setText( name );
         leConcen->setText( mM );
         ( upper ? pbUpper : pbLower )->click();
      }

      // D2O and Sucrose in the lower layer, H2O in the upper one: two lower
      // requesters, the base buffer, then a full requester each for H2O and Sucrose
      void addDefaultComponents()
      {
         addComponent( "D2O", "1000", false );
         addComponent( "Sucrose", "100", false );
         addComponent( "H2O", "500", true );
      }
};

// The values the script types for the default components
QMap<QString, QStringList> defaultEntries()
{
   QMap<QString, QStringList> entries;
   entries["Lower:D2O"]     = QStringList{ "0.0", "0.0", "0.0" };
   entries["Lower:Sucrose"] = QStringList{ "1.5", "5.2e-6", "0.615" };
   entries["Base"]          = QStringList{ "1.105", "1.2345678" };
   entries["Cosed:H2O"] = QStringList{ "2.5",   "1.8e-5", "0.7312345678", "0.0123456789",   "0", "-0.013", "0.014", "0", "0.021",
                                       "0.022", "0",      "0.024",        "0.0251234567891" };
   entries["Cosed:Sucrose"] = QStringList{ "1.5",  "5.2e-6", "0.615", "0.0111111111", "-0.0222222222", "0", "0.0444",
                                           "0.05", "0.061",  "0",     "0.0733333333", "0.084",         "0" };
   return entries;
}

bool nearlyEqual( double a, double b )
{
   return std::fabs( a - b ) <= 1.0e-10 * std::max( std::fabs( a ), std::fabs( b ) );
}

// Compares a stored cosed component with the values typed into its dialogs
bool matchesEntries( const US_CosedComponent& cc, const QStringList& vals, double dens, double visc, QString* why )
{
   const auto fail = [&]( const QString& what )
   {
      *why = cc.name + ": " + what;
      return false;
   };
   if ( vals.size() != 13 )
   {
      return fail( "bad entries" );
   }
   if ( !nearlyEqual( cc.s_coeff * 1.0e13, vals[0].toDouble() ) )
   {
      return fail( "s" );
   }
   if ( !nearlyEqual( cc.d_coeff, vals[1].toDouble() ) )
   {
      return fail( "D" );
   }
   if ( !nearlyEqual( cc.vbar, vals[2].toDouble() ) )
   {
      return fail( "vbar" );
   }
   if ( !nearlyEqual( cc.dens_coeff[0], dens ) || !nearlyEqual( cc.visc_coeff[0], visc ) )
   {
      return fail( "base coefficients" );
   }
   for ( int ii = 1; ii < 6; ++ii )
   {
      if ( !nearlyEqual( cc.dens_coeff[ii], vals[2 + ii].toDouble() ) )
      {
         return fail( QString( "dens_coeff[%1]" ).arg( ii ) );
      }
      if ( !nearlyEqual( cc.visc_coeff[ii], vals[7 + ii].toDouble() ) )
      {
         return fail( QString( "visc_coeff[%1]" ).arg( ii ) );
      }
   }
   return true;
}

// The one buffer file of the given description in the buffers directory
bool readBufferByDescription( const QString& description, US_Buffer& out )
{
   const QString dir = US_Settings::dataDir() + "/buffers";
   for ( const QString& name : QDir( dir ).entryList( { "B*.xml" }, QDir::Files ) )
   {
      US_Buffer candidate;
      if ( candidate.readFromDisk( dir + "/" + name ) && candidate.description == description )
      {
         out = candidate;
         return true;
      }
   }
   return false;
}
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

      // By default the identity is read on the one connection that then saves.
      void theDefaultProviderReadsTheActorOnTheConnectionThatSaves()
      {
         NewComponent action;
         action.log.level = 2;

         QVERIFY( action.run() );
         QCOMPARE( action.log.opened, 1 );
         QCOMPARE( action.log.calls.mid( 0, 2 ), QStringList( { "1:get_user_info", "1:create_buffer_component" } ) );
      }

      void theDefaultProviderDeniesALowLevel()
      {
         NewComponent action;
         action.log.level = 1;

         QVERIFY( !action.run() );
         QCOMPARE( action.log.saves(), 0 );
         QVERIFY2( action.lastMessage().startsWith( "Insufficient permissions" ), qPrintable( action.lastMessage() ) );
      }

      void aFailedIdentityReadStopsTheSave()
      {
         NewComponent action;
         action.log.identityStatus = US_DB2::BADPASS;

         QVERIFY( !action.run() );
         QCOMPARE( action.log.saves(), 0 );
         QVERIFY2( action.lastMessage().startsWith( "User Level Unknown" ), qPrintable( action.lastMessage() ) );
         QVERIFY2( action.lastMessage().contains( "the identity read failed" ), qPrintable( action.lastMessage() ) );
      }

      // A substitute decides alone: the connection is never asked who it is,
      // although it would answer with level 4.
      void aSubstituteProviderReplacesTheDefault()
      {
         NewComponent action;
         auto&        substitute = action.substitute();

         QVERIFY( action.run() );
         QCOMPARE( substitute.asked, 1 );
         QCOMPARE( action.log.saves(), 1 );
         QVERIFY( action.log.calls.filter( "get_user_info" ).isEmpty() );
      }

      void aSubstituteWithoutAPermittedActorStopsTheSave_data()
      {
         QTest::addColumn<int>( "outcome" );
         QTest::addColumn<QString>( "title" );
         QTest::newRow( "cancelled" ) << 0 << "User Level Unknown";
         QTest::newRow( "refused" ) << 1 << "User Level Unknown";
         QTest::newRow( "unavailable" ) << 2 << "User Level Unknown";
         QTest::newRow( "level 1" ) << 3 << "Insufficient permissions";
      }

      void aSubstituteWithoutAPermittedActorStopsTheSave()
      {
         QFETCH( int, outcome );
         QFETCH( QString, title );
         NewComponent action;
         auto&        substitute = action.substitute();
         substitute.answer       = denial( outcome );

         QVERIFY( !action.run() );
         QCOMPARE( action.log.saves(), 0 );
         QVERIFY2( action.lastMessage().startsWith( title ), qPrintable( action.lastMessage() ) );
      }

      // The same panel and provider, straight after a successful save.
      void anEarlierActorIsNotReused_data()
      {
         aSubstituteWithoutAPermittedActorStopsTheSave_data();
      }

      void anEarlierActorIsNotReused()
      {
         QFETCH( int, outcome );
         QFETCH( QString, title );
         NewComponent action;
         auto&        substitute = action.substitute();
         QVERIFY( action.run() );
         QCOMPARE( action.log.saves(), 1 );

         substitute.answer = denial( outcome );
         QVERIFY( !action.run() );
         QCOMPARE( substitute.asked, 2 );
         QCOMPARE( action.log.saves(), 1 );
         QVERIFY2( action.lastMessage().startsWith( title ), qPrintable( action.lastMessage() ) );
      }

      void aNullSubstituteRestoresTheDefault()
      {
         NewComponent action;
         action.substitute().answer = US_AuthenticationResult::unavailable( "offline" );
         US_Session::instance().setSecurityProvider( {} );

         QVERIFY( action.run() );
         QCOMPARE( action.log.calls.filter( "get_user_info" ).size(), 1 );
      }

   private:
      static US_AuthenticationResult denial( int outcome )
      {
         switch ( outcome )
         {
            case 0:
               return US_AuthenticationResult::cancelled( "sign-in cancelled" );
            case 1:
               return US_AuthenticationResult::refused( "sign-in refused" );
            case 2:
               return US_AuthenticationResult::unavailable( "sign-in unavailable" );
            default:
               return US_AuthenticationResult::authenticated( "test/instance", 5, 1 );
         }
      }

      // A New Buffer panel over recording connections.
      struct NewComponent
      {
            NewComponent()
            {
               US_Settings::set_defaultDB(
                  { "Synthetic", "user", "db", "127.0.0.1:1", "00", "00", "a@example.invalid", "00", "00", "guid" } );
               US_Session::instance().setProvider( QSharedPointer<RecordingProvider>( new RecordingProvider( log ) ) );
               US_Notify::setNotifierForTests( notifier );
            }
            ~NewComponent()
            {
               US_Notify::setNotifierForTests( {} );
               US_Session::instance().setProvider( {} );
               US_Settings::set_defaultDB( {} );
            }

            // Installed on the session; the panel is not told.
            ScriptedSignIn& substitute()
            {
               US_Session::instance().setSecurityProvider(
                  QSharedPointer<ScriptedAuthentication>( new ScriptedAuthentication( script ) ) );
               return script;
            }
            // Whether the component dialog was shown.
            bool run()
            {
               return us3_test::createComponent( panel, "synthetic component" );
            }
            QString lastMessage() const
            {
               return notifier->messages.value( notifier->messages.size() - 1 );
            }

            ScriptedSignIn                    script;
            US_SessionOverride                session{ QSharedPointer<MemoryStore>( new MemoryStore ) };
            ServerLog                         log;
            QSharedPointer<RecordingNotifier> notifier{ new RecordingNotifier };
            int                               investigator = 1;
            int                               from_db      = 1;
            US_Buffer                         buffer;
            US_BufferGuiNew                   panel{ &investigator, &from_db, &buffer };
      };
#endif

   private slots:
      void waterBufferAfterGradientBufferDoesNotInheritCosedComponents()
      {
         const QString buffersDir = US_Settings::dataDir() + "/buffers";
         QDir( buffersDir ).removeRecursively();
         QVERIFY( QDir().mkpath( buffersDir ) );

         US_Buffer gradient;
         gradient.GUID        = "11111111-1111-4111-8111-111111111111";
         gradient.description = "Gradient Source";
         US_CosedComponent cc;
         cc.componentID = "5";
         cc.GUID        = "22222222-2222-4222-8222-222222222222";
         cc.name        = "CsCl";
         cc.conc        = 0.5;
         cc.d_coeff     = 1.8e-5;
         cc.overlaying  = true;
         gradient.cosed_component << cc;
         gradient.cosed_componentIDs << "5";
         const QString gradFile = buffersDir + "/B0000001.xml";
         QVERIFY( gradient.writeToDisk( gradFile ) );

         US_Buffer active;
         QVERIFY( active.readFromDisk( gradFile ) );
         QCOMPARE( active.cosed_component.size(), 1 );
         QCOMPARE( active.cosed_componentIDs.size(), 1 );

         int             investigator = 1;
         int             from_db      = 0;
         US_BufferGuiNew panel( &investigator, &from_db, &active );

         // First visit populates component_list and clears the loaded gradient buffer.
         panel.init_buffer();
         QVERIFY( active.cosed_component.isEmpty() );
         QVERIFY( active.cosed_componentIDs.isEmpty() );

         // Simulate re-entering New after another gradient buffer is loaded into the shared US_Buffer.
         QVERIFY( active.readFromDisk( gradFile ) );
         QCOMPARE( active.cosed_component.size(), 1 );
         panel.setNewBufferInProgress( false );
         panel.init_buffer();
         QVERIFY( active.cosed_component.isEmpty() );
         QVERIFY( active.cosed_componentIDs.isEmpty() );

         // Also verify select_water() directly clears any residual cosed components.
         QVERIFY( active.readFromDisk( gradFile ) );
         QListWidgetItem* waterItem = nullptr;
         for ( const QListWidget* list : panel.findChildren<QListWidget*>() )
         {
            if ( list->accessibleName() == QStringLiteral( "Available Components" ) )
            {
               for ( int i = 0; i < list->count(); ++i )
               {
                  if ( list->item( i )->type() < 0 )
                  {
                     waterItem = list->item( i );
                     break;
                  }
               }
            }
         }
         US3_QVERIFY( waterItem != nullptr );
         QVERIFY( QMetaObject::invokeMethod( &panel, "select_water", Q_ARG( QListWidgetItem*, waterItem ) ) );
         QVERIFY( active.cosed_component.isEmpty() );
         QVERIFY( active.cosed_componentIDs.isEmpty() );

         QLineEdit* descripEdit = nullptr;
         for ( QLineEdit* line : panel.findChildren<QLineEdit*>() )
         {
            if ( line->accessibleName() == QStringLiteral( "Description" ) )
            {
               descripEdit = line;
               break;
            }
         }
         US3_QVERIFY( descripEdit != nullptr );
         descripEdit->setText( "Water After Gradient" );
         QVERIFY( QMetaObject::invokeMethod( &panel, "new_description" ) );
         QVERIFY( QMetaObject::invokeMethod( &panel, "newAccepted" ) );

         bool foundWater = false;
         for ( const QString& name : QDir( buffersDir ).entryList( { "B*.xml" }, QDir::Files ) )
         {
            US_Buffer reopened;
            QVERIFY( reopened.readFromDisk( buffersDir + "/" + name ) );
            if ( reopened.description == QStringLiteral( "Water After Gradient" ) )
            {
               foundWater = true;
               QVERIFY( reopened.cosed_component.isEmpty() );
               QVERIFY( reopened.cosed_componentIDs.isEmpty() );
            }
         }
         QVERIFY( foundWater );
         QDir( buffersDir ).removeRecursively();
      }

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
         US3_QVERIFY( leDens != nullptr );
         US3_QVERIFY( leVisc != nullptr );
         US3_QVERIFY( pbBaseOk != nullptr );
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
         US3_QVERIFY( leS != nullptr );
         US3_QVERIFY( leD != nullptr );
         US3_QVERIFY( leVbar != nullptr );
         US3_QVERIFY( leD1 != nullptr );
         US3_QVERIFY( leD2 != nullptr );
         US3_QVERIFY( leD3 != nullptr );
         US3_QVERIFY( leD4 != nullptr );
         US3_QVERIFY( leD5 != nullptr );
         US3_QVERIFY( leV1 != nullptr );
         US3_QVERIFY( leV2 != nullptr );
         US3_QVERIFY( leV3 != nullptr );
         US3_QVERIFY( leV4 != nullptr );
         US3_QVERIFY( leV5 != nullptr );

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
         US3_QVERIFY( leLowerS != nullptr );
         US3_QVERIFY( leLowerD != nullptr );
         US3_QVERIFY( leLowerVbar != nullptr );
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
               US3_QVERIFY( w != nullptr );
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
               US3_QVERIFY( w != nullptr );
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
                     visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" ),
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

         QPushButton* pbToCosed = visibleButtonWithText<QPushButton>( newPanel, "Switch to cosedimenting buffer dialog" );
         US3_QVERIFY( pbToCosed != nullptr );
         pbToCosed->click();
         assertTabOrder( newPanel,
                         { visibleGridWidgetAt<QLineEdit>( newPanel, 1, 1 ),
                           visibleButtonWithText<QPushButton>( newPanel, "Cancel" ),
                           visibleButtonWithText<QPushButton>( newPanel, "Accept" ),
                           visibleButtonWithText<QPushButton>( newPanel, "Help" ),
                           visibleButtonWithText<QPushButton>( newPanel, "Enter Spectrum" ),
                           visibleButtonWithText<QPushButton>( newPanel, "Switch to normal buffer dialog" ),
                           visibleGridWidgetAt<QLineEdit>( newPanel, 6, 4 ),
                           visibleGridWidgetAt<QLineEdit>( newPanel, 8, 4 ),
                           visibleGridWidgetAt<QPushButton>( newPanel, 10, 6 ),
                           visibleGridWidgetAt<QListWidget>( newPanel, 11, 0 ),
                           visibleGridWidgetAt<QPushButton>( newPanel, 15, 6 ),
                           visibleGridWidgetAt<QListWidget>( newPanel, 16, 0 ) } );

         QPushButton* pbToNormal = visibleButtonWithText<QPushButton>( newPanel, "Switch to normal buffer dialog" );
         US3_QVERIFY( pbToNormal != nullptr );
         pbToNormal->click();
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

         QPushButton*    pbToCosed = visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" );
         US3_QVERIFY( pbToCosed != nullptr );
         pbToCosed->click();

         QLineEdit*   leDescrip = visibleGridWidgetAt<QLineEdit>( panel, 1, 1 );
         QLineEdit*   leName    = visibleGridWidgetAt<QLineEdit>( panel, 6, 4 );
         QLineEdit*   leConcen  = visibleGridWidgetAt<QLineEdit>( panel, 8, 4 );
         QPushButton* pbUpper   = visibleGridWidgetAt<QPushButton>( panel, 10, 6 );
         QPushButton* pbLower   = visibleGridWidgetAt<QPushButton>( panel, 15, 6 );
         QPushButton* pbAccept  = visibleButtonWithText<QPushButton>( panel, "Accept" );
         US3_QVERIFY( leDescrip != nullptr );
         US3_QVERIFY( leName != nullptr );
         US3_QVERIFY( leConcen != nullptr );
         US3_QVERIFY( pbUpper != nullptr );
         US3_QVERIFY( pbLower != nullptr );
         US3_QVERIFY( pbAccept != nullptr );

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

         QPushButton* pbToCosed = visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" );
         US3_QVERIFY( pbToCosed != nullptr );
         pbToCosed->click();

         QLineEdit*   leName   = visibleGridWidgetAt<QLineEdit>( panel, 6, 4 );
         QLineEdit*   leConcen = visibleGridWidgetAt<QLineEdit>( panel, 8, 4 );
         QPushButton* pbLower  = visibleGridWidgetAt<QPushButton>( panel, 15, 6 );
         US3_QVERIFY( leName != nullptr && leConcen != nullptr && pbLower != nullptr );
         leName->setText( "Sucrose" );
         leConcen->setText( "250" );
         pbLower->click();
         QCOMPARE( buffer.cosed_component.size(), 1 );

         QPushButton* pbToNormal = visibleButtonWithText<QPushButton>( panel, "Switch to normal buffer dialog" );
         US3_QVERIFY( pbToNormal != nullptr );
         QTimer::singleShot( 0,
                             &panel,
                             []()
                             {
                                if ( auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() ) )
                                {
                                   box->button( QMessageBox::Yes )->click();
                                }
                             } );
         pbToNormal->click();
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

         US3_QVERIFY( leDescrip != nullptr && ckManual != nullptr && pbAccept != nullptr && pbSpectrum != nullptr );
         US3_QVERIFY( leDensity != nullptr && lePh != nullptr && leViscosity != nullptr && leCompress != nullptr );
         US3_QVERIFY( lwAll != nullptr && lwBuf != nullptr );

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
         US3_QVERIFY( waterItem != nullptr );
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
         US3_QVERIFY( lwBuffers != nullptr && lwOverlay != nullptr && lwLowerCosed != nullptr && pbDetails != nullptr );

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
         US3_QVERIFY( detailsDlg != nullptr );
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

         QLineEdit*   leConcen  = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QPushButton* pbToCosed = visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" );
         US3_QVERIFY( leConcen != nullptr && pbToCosed != nullptr );

         leConcen->setFocus();
         QTest::keyClicks( leConcen, "125" );
         QCOMPARE( leConcen->text(), QString( "125" ) );
         QVERIFY( leConcen->isModified() );

         pbToCosed->click();
         qApp->processEvents();

         QLineEdit*   leCosedConcen = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QPushButton* pbToNormal    = visibleButtonWithText<QPushButton>( panel, "Switch to normal buffer dialog" );
         US3_QVERIFY( leCosedConcen != nullptr && pbToNormal != nullptr );

         leCosedConcen->setFocus();
         QTest::keyClicks( leCosedConcen, "250" );
         QCOMPARE( leCosedConcen->text(), QString( "250" ) );

         pbToNormal->click();
         qApp->processEvents();

         QLineEdit* leNormalConcen = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         US3_QVERIFY( leNormalConcen != nullptr );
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

         QLineEdit*   lePh       = visibleChildByAccessibleName<QLineEdit>( panel, "pH" );
         QLineEdit*   leCompress = visibleChildByAccessibleName<QLineEdit>( panel, "Compressibility" );
         QPushButton* pbToCosed  = visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" );
         US3_QVERIFY( lePh != nullptr && leCompress != nullptr && pbToCosed != nullptr );

         lePh->setText( "6.8" );
         emit lePh->editingFinished();
         leCompress->setText( "4.5e-5" );
         emit leCompress->editingFinished();
         QCOMPARE( buffer.pH, 6.8 );
         QCOMPARE( buffer.compressibility, 4.5e-5 );

         pbToCosed->click();
         QCOMPARE( buffer.compressibility, 0.0 );
         QCOMPARE( buffer.pH, 6.8 );

         QPushButton* pbToNormal = visibleButtonWithText<QPushButton>( panel, "Switch to normal buffer dialog" );
         US3_QVERIFY( pbToNormal != nullptr );
         pbToNormal->click();

         QLineEdit* lePhAfter       = visibleChildByAccessibleName<QLineEdit>( panel, "pH" );
         QLineEdit* leCompressAfter = visibleChildByAccessibleName<QLineEdit>( panel, "Compressibility" );
         US3_QVERIFY( lePhAfter != nullptr && leCompressAfter != nullptr );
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

         const auto answerYes = [&panel]()
         {
            QTimer::singleShot( 0,
                                &panel,
                                []()
                                {
                                   if ( auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() ) )
                                   {
                                      box->button( QMessageBox::Yes )->click();
                                   }
                                } );
         };

         QPushButton* pbToCosed = visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" );
         US3_QVERIFY( pbToCosed != nullptr );
         answerYes();
         pbToCosed->click();

         QVERIFY( buffer.component.isEmpty() );
         QVERIFY( buffer.componentIDs.isEmpty() );
         QVERIFY( buffer.concentration.isEmpty() );
         QVERIFY( buffer.cosed_component.isEmpty() );
         QVERIFY( buffer.cosed_componentIDs.isEmpty() );

         QLineEdit*   leName   = visibleChildByAccessibleName<QLineEdit>( panel, "Cosedimenting Component Name" );
         QLineEdit*   leConcen = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QPushButton* pbUpper  = visibleGridWidgetAt<QPushButton>( panel, 10, 6 );
         US3_QVERIFY( leName != nullptr && leConcen != nullptr && pbUpper != nullptr );
         leName->setText( "Sucrose" );
         leConcen->setText( "300" );
         pbUpper->click();
         QCOMPARE( buffer.cosed_component.size(), 1 );

         // Also verify stale normal-mode fields are cleared on the reverse toggle
         buffer.component << bc;
         buffer.componentIDs << "1";
         buffer.concentration << 150.0;

         QPushButton* pbToNormal = visibleButtonWithText<QPushButton>( panel, "Switch to normal buffer dialog" );
         US3_QVERIFY( pbToNormal != nullptr );
         answerYes();
         pbToNormal->click();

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
         US3_QVERIFY( tabWidget != nullptr && selectTab != nullptr && newTab != nullptr );

         const auto selectStoredCosedBuffer = [&]()
         {
            tabWidget->setCurrentIndex( 0 );
            QListWidget* lwBuffers = visibleChildByAccessibleName<QListWidget>( *selectTab, "Buffers" );
            US3_QVERIFY( lwBuffers != nullptr );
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
         QPushButton* pbToCosed = visibleButtonWithText<QPushButton>( *newTab, "Switch to cosedimenting buffer dialog" );
         US3_QVERIFY( pbToCosed != nullptr );
         pbToCosed->click();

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
         US3_QVERIFY( lwUpper != nullptr && lwLower != nullptr && leDescrip != nullptr && pbAccept != nullptr );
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
         QPushButton* pbToNormal = visibleButtonWithText<QPushButton>( *newTab, "Switch to normal buffer dialog" );
         US3_QVERIFY( pbToNormal != nullptr );
         pbToNormal->click();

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
         US3_QVERIFY( lePh != nullptr && leCompress != nullptr && lwAll != nullptr && lwBuf != nullptr );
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
         US3_QVERIFY( waterItem != nullptr );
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
         QSignalSpy   acceptedSpy( &panel, &US_BufferGuiNew::newBufAccepted );

         QPushButton* pbToCosed = visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" );
         US3_QVERIFY( pbToCosed != nullptr );
         pbToCosed->click();

         QLineEdit*   leDescrip = visibleChildByAccessibleName<QLineEdit>( panel, "Description" );
         QLineEdit*   leName    = visibleChildByAccessibleName<QLineEdit>( panel, "Cosedimenting Component Name" );
         QLineEdit*   leConcen  = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QPushButton* pbUpper   = visibleGridWidgetAt<QPushButton>( panel, 10, 6 );
         QPushButton* pbLower   = visibleGridWidgetAt<QPushButton>( panel, 15, 6 );
         QPushButton* pbAccept  = visibleButtonWithText<QPushButton>( panel, "Accept" );
         US3_QVERIFY( leDescrip != nullptr && leName != nullptr && leConcen != nullptr );
         US3_QVERIFY( pbUpper != nullptr && pbLower != nullptr && pbAccept != nullptr );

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

         QPushButton* pbToCosed = visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" );
         US3_QVERIFY( pbToCosed != nullptr );
         pbToCosed->click();

         QLineEdit*   leDescrip = visibleChildByAccessibleName<QLineEdit>( panel, "Description" );
         QLineEdit*   leName    = visibleChildByAccessibleName<QLineEdit>( panel, "Cosedimenting Component Name" );
         QLineEdit*   leConcen  = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QPushButton* pbUpper   = visibleGridWidgetAt<QPushButton>( panel, 10, 6 );
         QPushButton* pbLower   = visibleGridWidgetAt<QPushButton>( panel, 15, 6 );
         QListWidget* lwUpper   = visibleChildByAccessibleName<QListWidget>( panel, "Upper Cosedimenting Components" );
         QListWidget* lwLower   = visibleChildByAccessibleName<QListWidget>( panel, "Lower Cosedimenting Components" );
         QPushButton* pbAccept  = visibleButtonWithText<QPushButton>( panel, "Accept" );
         US3_QVERIFY( leDescrip != nullptr && leName != nullptr && leConcen != nullptr );
         US3_QVERIFY( pbUpper != nullptr && pbLower != nullptr && lwUpper != nullptr && lwLower != nullptr && pbAccept != nullptr );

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
         US3_QVERIFY( leConcen != nullptr && lwBuf != nullptr );

         const QStringList nonFiniteInputs{ "nan", "NaN", "inf", "-inf", "Inf" };
         for ( const QString& input : nonFiniteInputs )
         {
            leConcen->setText( input );
            emit leConcen->editingFinished();
            QVERIFY( leConcen->text().isEmpty() );
            QVERIFY( buffer.component.isEmpty() );
            QCOMPARE( lwBuf->count(), 0 );
         }

         QPushButton* pbToCosed = visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" );
         US3_QVERIFY( pbToCosed != nullptr );
         pbToCosed->click();

         QLineEdit*   leName        = visibleChildByAccessibleName<QLineEdit>( panel, "Cosedimenting Component Name" );
         QLineEdit*   leCosedConcen = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QPushButton* pbUpper       = visibleGridWidgetAt<QPushButton>( panel, 10, 6 );
         QPushButton* pbLower       = visibleGridWidgetAt<QPushButton>( panel, 15, 6 );
         QListWidget* lwUpper       = visibleChildByAccessibleName<QListWidget>( panel, "Upper Cosedimenting Components" );
         QListWidget* lwLower       = visibleChildByAccessibleName<QListWidget>( panel, "Lower Cosedimenting Components" );
         US3_QVERIFY( leName != nullptr && leCosedConcen != nullptr && pbUpper != nullptr && pbLower != nullptr );
         US3_QVERIFY( lwUpper != nullptr && lwLower != nullptr );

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
         US3_QVERIFY( leDens != nullptr && leVisc != nullptr );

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
            QPushButton* pbToCosed = visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" );
            US3_QVERIFY( lwAll != nullptr && leConcen != nullptr && pbToCosed != nullptr );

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
               US3_QVERIFY( compItem != nullptr );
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

            bool   sawPrompt = false;
            QTimer promptDriver;
            if ( selectComponent )
            {
               QObject::connect( &promptDriver,
                                 &QTimer::timeout,
                                 &panel,
                                 [&sawPrompt, &promptDriver]()
                                 {
                                    if ( auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() ) )
                                    {
                                       sawPrompt = true;
                                       promptDriver.stop();
                                       box->button( QMessageBox::Yes )->click();
                                    }
                                 } );
               promptDriver.start( 0 );
            }
            QTest::mouseClick( pbToCosed, Qt::LeftButton );
            qApp->processEvents();
            promptDriver.stop();

            QCOMPARE( sawPrompt, selectComponent );
            QVERIFY( QApplication::activeModalWidget() == nullptr );
            QCOMPARE( pbToCosed->text(), QString( "Switch to normal buffer dialog" ) );
            QVERIFY( visibleChildByAccessibleName<QListWidget>( panel, "Upper Cosedimenting Components" ) != nullptr );
            QVERIFY( visibleChildByAccessibleName<QListWidget>( panel, "Lower Cosedimenting Components" ) != nullptr );
            QVERIFY( buffer.component.isEmpty() );
            QVERIFY( buffer.cosed_component.isEmpty() );
         };

         runCase( false );
         runCase( true );
      }

      // A negative diffusion coefficient is rejected with a warning and the
      // dialog stays open; zero and a negative s (flotation) stay valid
      void cosedRequestersRejectNegativeDiffusionCoefficient()
      {
         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         const auto                       restore = qScopeGuard( []() { US_Notify::setNotifierForTests( {} ); } );

         QMap<QString, US_CosedComponent> base;
         base["D2O"] = component( "D2O", 1.0, false );
         QList<US_CosedComponent>   excess{ component( "D2O", 1.0, false ) };

         // Full requester
         US_CosedComponent          comp = component( "H2O", 0.5, true );
         US_CosedComponentRequester dialog( base, excess, &comp );
         const QStringList          typed{ "2.5",  "-1e-6", "0.73", "0.01", "0.02", "0.03", "0.04",
                                  "0.05", "0.06",  "0.07", "0.08", "0.09", "0.1" };
         for ( int ii = 0; ii < typed.size(); ++ii )
         {
            QLineEdit* edit = lineEditForLabel( dialog, cosedLabels[ii] );
            US3_QVERIFY( edit != nullptr );
            edit->setText( typed[ii] );
         }
         QVERIFY( QMetaObject::invokeMethod( &dialog, "accept", Qt::DirectConnection ) );
         QVERIFY( dialog.result() != static_cast<int>( QDialog::Accepted ) );
         QCOMPARE( notifier->messages.size(), 1 );
         QVERIFY2( notifier->messages.last().contains( "iffusion" ), qPrintable( notifier->messages.last() ) );
         QCOMPARE( comp.d_coeff, 0.0 );
         QCOMPARE( comp.s_coeff, 0.0 );

         // Zero D and a negative s are valid
         lineEditForLabel( dialog, "Diffusion Coefficient" )->setText( "0" );
         lineEditForLabel( dialog, "Sedimentation coefficient" )->setText( "-2.5" );
         QVERIFY( QMetaObject::invokeMethod( &dialog, "accept", Qt::DirectConnection ) );
         QCOMPARE( dialog.result(), static_cast<int>( QDialog::Accepted ) );
         QCOMPARE( notifier->messages.size(), 1 );
         QCOMPARE( comp.d_coeff, 0.0 );
         QCOMPARE( comp.s_coeff * 1.0e13, -2.5 );

         // Lower requester
         US_CosedComponent               lowerComp = component( "Sucrose", 0.1, false );
         US_LowerCosedComponentRequester lowerDialog( excess, &lowerComp );
         lineEditForLabel( lowerDialog, "Sedimentation coefficient" )->setText( "1.5" );
         lineEditForLabel( lowerDialog, "Diffusion Coefficient" )->setText( "-5.2e-6" );
         lineEditForLabel( lowerDialog, "Vbar" )->setText( "-0.1" ); // a negative vbar is not rejected
         QVERIFY( QMetaObject::invokeMethod( &lowerDialog, "accept", Qt::DirectConnection ) );
         QVERIFY( lowerDialog.result() != static_cast<int>( QDialog::Accepted ) );
         QCOMPARE( notifier->messages.size(), 2 );
         QVERIFY2( notifier->messages.last().contains( "iffusion" ), qPrintable( notifier->messages.last() ) );
         QCOMPARE( lowerComp.d_coeff, 0.0 );

         lineEditForLabel( lowerDialog, "Diffusion Coefficient" )->setText( "0.0" );
         QVERIFY( QMetaObject::invokeMethod( &lowerDialog, "accept", Qt::DirectConnection ) );
         QCOMPARE( lowerDialog.result(), static_cast<int>( QDialog::Accepted ) );
         QCOMPARE( notifier->messages.size(), 2 );
         QCOMPARE( lowerComp.s_coeff * 1.0e13, 1.5 );
         QCOMPARE( lowerComp.vbar, -0.1 );
      }

      // A buffer whose component list cannot be split is reported with the
      // splitting error, not as an incompatible base
      void duplicateCosedComponentsAreReportedWithTheirOwnError()
      {
         CosedNewFixture fx;
         QVERIFY( fx.setUp( "Duplicate Cosed Test" ) );
         fx.buffer.cosed_component << component( "NaCl", 0.5, false ) << component( "NaCl", 0.2, false )
                                   << component( "H2O", 0.5, true );
         QSignalSpy                        acceptedSpy( &fx.panel, &US_BufferGuiNew::newBufAccepted );

         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         RequesterScript script;
         ModalDriver     driver( [&]( QDialog* dlg ) { script( dlg ); } );
         QVERIFY( QMetaObject::invokeMethod( &fx.panel, "newAccepted", Qt::DirectConnection ) );
         US_Notify::setNotifierForTests( {} );

         QVERIFY( !driver.timedOut );
         QVERIFY2( script.seen.isEmpty(), qPrintable( script.seen.join( "," ) ) );
         QCOMPARE( acceptedSpy.count(), 0 );
         QCOMPARE( notifier->messages.size(), 1 );
         QVERIFY2( notifier->messages.first().contains( "Duplicate co-sedimenting component \"NaCl\"" ),
                   qPrintable( notifier->messages.first() ) );
         QVERIFY( !notifier->messages.first().contains( "Incompatible base buffer" ) );
         QVERIFY( fx.buffer.GUID.isEmpty() );
      }

      // A co-sedimenting buffer built through newAccepted() with every
      // requester answered is saved and reads back with the entered values
      void cosedBufferCreatedThroughNewAcceptedRoundTripsThroughDisk()
      {
         const QString buffersDir = US_Settings::dataDir() + "/buffers";
         QDir( buffersDir ).removeRecursively();
         QVERIFY( QDir().mkpath( buffersDir ) );
         const auto      cleanup = qScopeGuard( [&]() { QDir( buffersDir ).removeRecursively(); } );

         CosedNewFixture fx;
         QVERIFY( fx.setUp( "Cosed Round Trip" ) );
         fx.addDefaultComponents();
         QVERIFY( fx.pbAccept->isEnabled() );
         QSignalSpy      acceptedSpy( &fx.panel, &US_BufferGuiNew::newBufAccepted );

         RequesterScript script;
         script.entries = defaultEntries();
         ModalDriver driver( [&]( QDialog* dlg ) { script( dlg ); } );
         fx.pbAccept->click();

         QVERIFY( !driver.timedOut );
         QVERIFY2( script.problems.isEmpty(), qPrintable( script.problems.join( "; " ) ) );
         const QStringList expectedOrder{ "Lower:D2O", "Lower:Sucrose", "Base", "Cosed:H2O", "Cosed:Sucrose" };
         QCOMPARE( script.seen, expectedOrder );
         QCOMPARE( acceptedSpy.count(), 1 );

         US_Buffer stored;
         QVERIFY( readBufferByDescription( "Cosed Round Trip", stored ) );
         QVERIFY( stored.manual );
         QCOMPARE( stored.density, 1.105 );
         QCOMPARE( stored.viscosity, 1.23457 ); // written with 5 decimals
         QCOMPARE( stored.cosed_component.size(), 3 );
         for ( const US_CosedComponent& cc : std::as_const( stored.cosed_component ) )
         {
            QVERIFY( !cc.GUID.isEmpty() );
            QString why;
            if ( cc.name == "D2O" )
            {
               QVERIFY( !cc.overlaying );
               QCOMPARE( cc.conc, 1.0 );
               QCOMPARE( cc.s_coeff, 0.0 );
               QCOMPARE( cc.d_coeff, 0.0 );
               QCOMPARE( cc.vbar, 0.0 );
               QCOMPARE( cc.dens_coeff[0], 1.105 );
               QCOMPARE( cc.dens_coeff[2], 0.0 );
            }
            else if ( cc.name == "H2O" )
            {
               QVERIFY( cc.overlaying );
               QCOMPARE( cc.conc, 0.5 );
               QVERIFY2( matchesEntries( cc, script.entries["Cosed:H2O"], 1.105, 1.2345678, &why ), qPrintable( why ) );
            }
            else
            {
               QCOMPARE( cc.name, QString( "Sucrose" ) );
               QVERIFY( !cc.overlaying );
               QCOMPARE( cc.conc, 0.1 );
               QVERIFY2( matchesEntries( cc, script.entries["Cosed:Sucrose"], 1.105, 1.2345678, &why ), qPrintable( why ) );
            }
         }
      }

      // After a failed save, Accept opens the requesters again with the values
      // already entered, zero coefficients included; the first time they are
      // blank, as before
      void requestersAreRefilledAfterAFailedSave()
      {
         const QString buffersDir = US_Settings::dataDir() + "/buffers";
         QDir( buffersDir ).removeRecursively();
         const auto cleanup = qScopeGuard(
            [&]()
            {
               QFile::remove( buffersDir );
               QDir( buffersDir ).removeRecursively();
            } );
         // A file where the directory should be: the save fails
         QVERIFY( QDir().mkpath( US_Settings::dataDir() ) );
         QFile blocker( buffersDir );
         QVERIFY( blocker.open( QIODevice::WriteOnly ) );
         blocker.close();

         CosedNewFixture fx;
         QVERIFY( fx.setUp( "Cosed Retry" ) );
         fx.addDefaultComponents();
         QSignalSpy                        acceptedSpy( &fx.panel, &US_BufferGuiNew::newBufAccepted );

         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         const auto      restore = qScopeGuard( []() { US_Notify::setNotifierForTests( {} ); } );

         RequesterScript first;
         first.entries = defaultEntries();
         {
            ModalDriver driver( [&]( QDialog* dlg ) { first( dlg ); } );
            fx.pbAccept->click();
            QVERIFY( !driver.timedOut );
         }
         QVERIFY2( first.problems.isEmpty(), qPrintable( first.problems.join( "; " ) ) );
         QCOMPARE( acceptedSpy.count(), 0 );
         QCOMPARE( notifier->messages.size(), 1 );
         QVERIFY2( notifier->messages.first().contains( "Buffer Write Error" ), qPrintable( notifier->messages.first() ) );

         // First time: unchanged from before
         const QStringList blank13{ "", "", "", "", "", "", "", "", "", "", "", "", "" };
         const QStringList blank2{ "", "" };
         const QStringList zeros3{ "0.0", "0.0", "0.0" };
         QCOMPARE( first.shown["Base"], blank2 );
         QCOMPARE( first.shown["Cosed:H2O"], blank13 );
         QCOMPARE( first.shown["Lower:D2O"], zeros3 );
         QCOMPARE( first.shown["Lower:Sucrose"], zeros3 );
         QVERIFY( !first.openEnabled["Base"] );
         QVERIFY( !first.openEnabled["Cosed:H2O"] );
         QVERIFY( first.openEnabled["Lower:D2O"] );

         // Retry with a working directory; the script only accepts what is shown
         QVERIFY( QFile::remove( buffersDir ) );
         QVERIFY( QDir().mkpath( buffersDir ) );
         RequesterScript retry;
         retry.enter = false;
         {
            ModalDriver driver( [&]( QDialog* dlg ) { retry( dlg ); } );
            fx.pbAccept->click();
            QVERIFY( !driver.timedOut );
         }
         QVERIFY2( retry.problems.isEmpty(), qPrintable( retry.problems.join( "; " ) ) );
         QCOMPARE( retry.seen, first.seen );
         QCOMPARE( acceptedSpy.count(), 1 );
         QCOMPARE( notifier->messages.size(), 1 );

         // Every field showed the value entered the first time, exactly
         const QMap<QString, QStringList> typed = first.entries;
         for ( auto it = typed.constBegin(); it != typed.constEnd(); ++it )
         {
            const QStringList& got = retry.shown[it.key()];
            QCOMPARE( got.size(), it.value().size() );
            for ( int ii = 0; ii < got.size(); ++ii )
            {
               QVERIFY2( !got[ii].isEmpty() && got[ii] != "<missing>", qPrintable( it.key() + " field " + QString::number( ii ) ) );
               QVERIFY2( got[ii].toDouble() == it.value()[ii].toDouble(),
                         qPrintable( it.key() + " field " + QString::number( ii ) + ": " + got[ii] + " vs " + it.value()[ii] ) );
            }
            QVERIFY( retry.openEnabled[it.key()] );
         }

         // The stored buffer carries the first entries
         US_Buffer stored;
         QVERIFY( readBufferByDescription( "Cosed Retry", stored ) );
         QCOMPARE( stored.cosed_component.size(), 3 );
         for ( const US_CosedComponent& cc : std::as_const( stored.cosed_component ) )
         {
            QString why;
            if ( cc.name != "D2O" )
            {
               QVERIFY2( matchesEntries( cc, typed["Cosed:" + cc.name], 1.105, 1.2345678, &why ), qPrintable( why ) );
            }
         }
      }

      // A component which diffused or sedimented before a failed save and is then
      // added at equal concentration to the other layer is part of the base: it is
      // described there and loses the values entered for its gradient. The base
      // changed, so its density and viscosity are asked for anew
      void equalComponentAddedAfterFailedSaveJoinsBaseAndResetsKeptValues()
      {
         const QString buffersDir = US_Settings::dataDir() + "/buffers";
         QDir( buffersDir ).removeRecursively();
         const auto cleanup = qScopeGuard(
            [&]()
            {
               QFile::remove( buffersDir );
               QDir( buffersDir ).removeRecursively();
            } );
         // A file where the directory should be: the save fails
         QVERIFY( QDir().mkpath( US_Settings::dataDir() ) );
         QFile blocker( buffersDir );
         QVERIFY( blocker.open( QIODevice::WriteOnly ) );
         blocker.close();

         CosedNewFixture fx;
         QVERIFY( fx.setUp( "Equal After Retry" ) );
         fx.addComponent( "D2O", "1000", false );
         fx.addComponent( "Sucrose", "100", false );
         QSignalSpy                        acceptedSpy( &fx.panel, &US_BufferGuiNew::newBufAccepted );

         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         const auto      restore = qScopeGuard( []() { US_Notify::setNotifierForTests( {} ); } );

         RequesterScript first;
         first.entries = defaultEntries();
         {
            ModalDriver driver( [&]( QDialog* dlg ) { first( dlg ); } );
            fx.pbAccept->click();
            QVERIFY( !driver.timedOut );
         }
         QVERIFY2( first.problems.isEmpty(), qPrintable( first.problems.join( "; " ) ) );
         const QStringList firstOrder{ "Lower:D2O", "Lower:Sucrose", "Base", "Cosed:Sucrose" };
         QCOMPARE( first.seen, firstOrder );
         QCOMPARE( acceptedSpy.count(), 0 );
         QCOMPARE( notifier->messages.size(), 1 );
         QVERIFY2( notifier->messages.first().contains( "Buffer Write Error" ), qPrintable( notifier->messages.first() ) );

         // Retry with a working directory and Sucrose at the same concentration in
         //  the upper layer; the script types new base values and accepts the
         //  other values as shown
         QVERIFY( QFile::remove( buffersDir ) );
         QVERIFY( QDir().mkpath( buffersDir ) );
         fx.addComponent( "Sucrose", "100", true );
         RequesterScript retry;
         retry.entries["Base"] = QStringList{ "1.125", "1.345678" };
         QString baseText;
         {
            ModalDriver driver(
               [&]( QDialog* dlg )
               {
                  if ( QByteArray( dlg->metaObject()->className() ) == "US_BaseBufferRequester" )
                  {
                     for ( const QLabel* label : dlg->findChildren<QLabel*>() )
                     {
                        if ( label->text().startsWith( "The base of the buffer" ) )
                        {
                           baseText = label->text();
                        }
                     }
                  }
                  retry( dlg );
               } );
            fx.pbAccept->click();
            QVERIFY( !driver.timedOut );
         }
         QVERIFY2( retry.problems.isEmpty(), qPrintable( retry.problems.join( "; " ) ) );
         QVERIFY2( baseText.contains( "D2O (1000.000 mM)" ), qPrintable( baseText ) );
         QVERIFY2( baseText.contains( "Sucrose (100.000 mM)" ), qPrintable( baseText ) );
         QCOMPARE( retry.seen, QStringList( { "Lower:D2O", "Base" } ) );
         QCOMPARE( retry.shown["Base"], QStringList( { "", "" } ) );
         QVERIFY( !retry.openEnabled["Base"] );
         QCOMPARE( acceptedSpy.count(), 1 );
         QCOMPARE( notifier->messages.size(), 1 );

         US_Buffer stored;
         QVERIFY( readBufferByDescription( "Equal After Retry", stored ) );
         QCOMPARE( stored.cosed_component.size(), 3 );
         int sucroseCount = 0;
         for ( const US_CosedComponent& cc : std::as_const( stored.cosed_component ) )
         {
            QCOMPARE( cc.dens_coeff[0], 1.125 );
            QCOMPARE( cc.visc_coeff[0], 1.345678 );
            if ( cc.name != "Sucrose" )
            {
               QCOMPARE( cc.name, QString( "D2O" ) );
               continue;
            }
            ++sucroseCount;
            QCOMPARE( cc.s_coeff, 0.0 );
            QCOMPARE( cc.d_coeff, 0.0 );
            QCOMPARE( cc.vbar, 0.0 );
            for ( int ii = 1; ii < 6; ++ii )
            {
               QCOMPARE( cc.dens_coeff[ii], 0.0 );
               QCOMPARE( cc.visc_coeff[ii], 0.0 );
            }
         }
         QCOMPARE( sucroseCount, 2 );
      }

      // Selecting a plain buffer after a co-sedimenting one restores the
      // plain banner and empties and disables the lower-layer list
      void selectPanelResetsCosedDisplayWhenSwitchingToPlainBuffer()
      {
         const QString bufferDir = US_Settings::dataDir() + "/buffers";
         QDir( bufferDir ).removeRecursively();
         QVERIFY( QDir().mkpath( bufferDir ) );
         const auto cleanup = qScopeGuard( [&]() { QDir( bufferDir ).removeRecursively(); } );

         US_Buffer  cosedBuf;
         cosedBuf.GUID           = US_Util::new_guid();
         cosedBuf.description    = "Switch Cosed Source";
         cosedBuf.density        = 1.05;
         cosedBuf.viscosity      = 1.15;
         cosedBuf.manual         = true;
         US_CosedComponent upper = component( "Sucrose", 0.25, true );
         upper.componentID       = "1";
         upper.GUID              = US_Util::new_guid();
         US_CosedComponent lower = component( "D2O", 1.0, false );
         lower.componentID       = "2";
         lower.GUID              = US_Util::new_guid();
         cosedBuf.cosed_component << upper << lower;
         cosedBuf.cosed_componentIDs << "1" << "2";
         QVERIFY( cosedBuf.writeToDisk( bufferDir + "/B9999991.xml" ) );

         US_Buffer plainBuf;
         plainBuf.GUID        = US_Util::new_guid();
         plainBuf.description = "Switch Plain Target";
         plainBuf.density     = 1.0;
         plainBuf.viscosity   = 1.0;
         QVERIFY( plainBuf.writeToDisk( bufferDir + "/B9999992.xml" ) );

         int                inv     = 1;
         int                from_db = 0;
         US_Buffer          selected;
         US_BufferGuiSelect panel( &inv, &from_db, &selected );

         QListWidget*       lwBuffers = visibleChildByAccessibleName<QListWidget>( panel, "Buffers" );
         QListWidget*       lwCosed   = visibleChildByAccessibleName<QListWidget>( panel, "Cosedimenting Components" );
         QListWidget*       lwComps   = visibleChildByAccessibleName<QListWidget>( panel, "Buffer Components" );
         US3_QVERIFY( lwBuffers != nullptr && lwCosed != nullptr && lwComps != nullptr );
         const auto bannerShown = [&]( const QString& text )
         {
            for ( const QLabel* label : panel.findChildren<QLabel*>() )
            {
               if ( label->text() == text )
               {
                  return true;
               }
            }
            return false;
         };
         const auto select = [&]( const QString& description )
         {
            for ( int ii = 0; ii < lwBuffers->count(); ++ii )
            {
               if ( lwBuffers->item( ii )->text() == description )
               {
                  lwBuffers->setCurrentRow( ii );
                  return true;
               }
            }
            return false;
         };

         // Nothing selected yet: the lower-layer list is disabled
         QVERIFY( !lwCosed->isEnabled() );

         QVERIFY( select( "Switch Cosed Source" ) );
         QVERIFY( bannerShown( "Overlaying Cosedimenting Components" ) );
         QVERIFY( lwCosed->isEnabled() );
         QCOMPARE( lwCosed->count(), 1 );
         QCOMPARE( lwComps->count(), 1 );

         QVERIFY( select( "Switch Plain Target" ) );
         QVERIFY( !bannerShown( "Overlaying Cosedimenting Components" ) );
         QVERIFY( bannerShown( "Buffer Components" ) );
         QVERIFY( !lwCosed->isEnabled() );
         QCOMPARE( lwCosed->count(), 0 );
         QCOMPARE( lwComps->count(), 0 );
      }

      void visitingSelectOrEditWithoutLoadingOrModifyingPreservesInProgressNewBuffer()
      {
         US_BufferGui        dlg( false, US_Buffer(), US_Disk_DB_Controls::Disk );
         QTabWidget*         tabWidget = dlg.findChild<QTabWidget*>();
         US_BufferGuiSelect* selectTab = dlg.findChild<US_BufferGuiSelect*>();
         US_BufferGuiNew*    newTab    = dlg.findChild<US_BufferGuiNew*>();
         US3_QVERIFY( tabWidget != nullptr && selectTab != nullptr && newTab != nullptr );

         tabWidget->setCurrentIndex( 1 );

         QLineEdit*   leDescrip = visibleChildByAccessibleName<QLineEdit>( *newTab, "Description" );
         QListWidget* lwAll     = visibleChildByAccessibleName<QListWidget>( *newTab, "Available Components" );
         QListWidget* lwBuf     = visibleChildByAccessibleName<QListWidget>( *newTab, "Buffer Components" );
         QPushButton* pbAccept  = visibleButtonWithText<QPushButton>( *newTab, "Accept" );
         US3_QVERIFY( leDescrip != nullptr && lwAll != nullptr && lwBuf != nullptr && pbAccept != nullptr );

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
         US3_QVERIFY( waterItem != nullptr );
         emit lwAll->itemDoubleClicked( waterItem );

         QCOMPARE( leDescrip->text(), QString( "In Progress Normal Buffer" ) );
         QCOMPARE( lwBuf->count(), 1 );
         QVERIFY( pbAccept->isEnabled() );

         // Visit Select without selecting any stored buffer, then return to New
         tabWidget->setCurrentIndex( 0 );
         QListWidget* lwBuffers = visibleChildByAccessibleName<QListWidget>( *selectTab, "Buffers" );
         US3_QVERIFY( lwBuffers != nullptr );
         QCOMPARE( lwBuffers->currentRow(), -1 );

         tabWidget->setCurrentIndex( 1 );
         QCOMPARE( leDescrip->text(), QString( "In Progress Normal Buffer" ) );
         QCOMPARE( lwBuf->count(), 1 );
         QCOMPARE( lwBuf->item( 0 )->text(), QString( "Water (H2O)" ) );
         QCOMPARE( selectTab->buffer->description, QString( "In Progress Normal Buffer" ) );
         QCOMPARE( selectTab->buffer->density, DENS_20W );
         QCOMPARE( selectTab->buffer->viscosity, VISC_20W );
         QVERIFY( pbAccept->isEnabled() );

         // Visit Edit while a New draft is in progress: Edit is blocked and New state is preserved
         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         tabWidget->setCurrentIndex( 2 );
         US_Notify::setNotifierForTests( {} );
         QCOMPARE( notifier->messages.size(), 1 );
         QCOMPARE( tabWidget->currentIndex(), 1 );
         tabWidget->setCurrentIndex( 1 );
         QCOMPARE( leDescrip->text(), QString( "In Progress Normal Buffer" ) );
         QCOMPARE( lwBuf->count(), 1 );
         QCOMPARE( lwBuf->item( 0 )->text(), QString( "Water (H2O)" ) );
         QVERIFY( pbAccept->isEnabled() );
      }

      void editTabBlocksUnfinishedCosedDraftsAndAllowsSavedBuffers()
      {
         const QString bufferDir = US_Settings::dataDir() + "/buffers";
         QDir( bufferDir ).removeRecursively();
         QVERIFY( QDir().mkpath( bufferDir ) );
         const auto cleanup = qScopeGuard( [&]() { QDir( bufferDir ).removeRecursively(); } );

         const auto checkDraftBlocked = [&]( const QString& description, bool twoLayer )
         {
            QDir( bufferDir ).removeRecursively();
            QVERIFY( QDir().mkpath( bufferDir ) );

            US_BufferGui        dlg( false, US_Buffer(), US_Disk_DB_Controls::Disk );
            QTabWidget*         tabWidget = dlg.findChild<QTabWidget*>();
            US_BufferGuiSelect* selectTab = dlg.findChild<US_BufferGuiSelect*>();
            US_BufferGuiNew*    newTab    = dlg.findChild<US_BufferGuiNew*>();
            US_BufferGuiEdit*   editTab   = dlg.findChild<US_BufferGuiEdit*>();
            US3_QVERIFY( tabWidget != nullptr && selectTab != nullptr && newTab != nullptr && editTab != nullptr );

            tabWidget->setCurrentIndex( 1 );
            QPushButton* pbToCosed = visibleButtonWithText<QPushButton>( *newTab, "Switch to cosedimenting buffer dialog" );
            US3_QVERIFY( pbToCosed != nullptr );
            pbToCosed->click();

            QLineEdit*   leDescrip = visibleChildByAccessibleName<QLineEdit>( *newTab, "Description" );
            QLineEdit*   leName    = visibleChildByAccessibleName<QLineEdit>( *newTab, "Cosedimenting Component Name" );
            QLineEdit*   leConcen  = visibleChildByAccessibleName<QLineEdit>( *newTab, "Component Concentration" );
            QPushButton* pbUpper   = visibleGridWidgetAt<QPushButton>( *newTab, 10, 6 );
            QPushButton* pbLower   = visibleGridWidgetAt<QPushButton>( *newTab, 15, 6 );
            US3_QVERIFY( leDescrip != nullptr && leName != nullptr && leConcen != nullptr );
            US3_QVERIFY( pbUpper != nullptr && pbLower != nullptr );

            leDescrip->setText( description );
            emit leDescrip->editingFinished();
            leName->setText( "Sucrose" );
            leConcen->setText( "250" );
            pbUpper->click();
            if ( twoLayer )
            {
               leName->setText( "D2O" );
               leConcen->setText( "1000" );
               pbLower->click();
            }

            const int expectedCount = twoLayer ? 2 : 1;
            QCOMPARE( selectTab->buffer->cosed_component.size(), expectedCount );
            QVERIFY( selectTab->buffer->GUID.isEmpty() );

            QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
            US_Notify::setNotifierForTests( notifier );
            const auto restore = qScopeGuard( []() { US_Notify::setNotifierForTests( {} ); } );

            // Switching to Edit tab is rejected and preserves the unfinished draft
            tabWidget->setCurrentIndex( 2 );
            QCOMPARE( tabWidget->currentIndex(), 1 );
            QCOMPARE( notifier->messages.size(), 1 );
            QCOMPARE( leDescrip->text(), description );
            QCOMPARE( selectTab->buffer->cosed_component.size(), expectedCount );
            QVERIFY( selectTab->buffer->GUID.isEmpty() );

            // Even if new_buffer_in_progress is cleared (e.g. Disk/DB switch in Settings), empty GUIDs still block Edit
            newTab->setNewBufferInProgress( false );
            tabWidget->setCurrentIndex( 2 );
            QCOMPARE( tabWidget->currentIndex(), 0 );
            QCOMPARE( notifier->messages.size(), 2 );

            // Direct Edit tab pH change, Accept, Cancel, and retry must still refuse to mutate or save
            editTab->init_buffer();
            QLineEdit*   lePh       = visibleChildByAccessibleName<QLineEdit>( *editTab, "pH" );
            QPushButton* pbEditAcc  = visibleButtonWithText<QPushButton>( *editTab, "Accept" );
            QPushButton* pbEditCanc = visibleButtonWithText<QPushButton>( *editTab, "Cancel" );
            US3_QVERIFY( lePh != nullptr && pbEditAcc != nullptr && pbEditCanc != nullptr );
            const double origPh = selectTab->buffer->pH;

            lePh->setText( "6.5" );
            emit lePh->editingFinished();
            QCOMPARE( selectTab->buffer->pH, origPh );
            QVERIFY( !pbEditAcc->isEnabled() );
            QVERIFY( QMetaObject::invokeMethod( editTab, "editAccepted", Qt::DirectConnection ) );
            QCOMPARE( notifier->messages.size(), 3 );
            QVERIFY( notifier->messages.last().contains( "Buffer Not Editable" ) );
            QVERIFY( QDir( bufferDir ).entryList( QStringList{ "*.xml" }, QDir::Files ).isEmpty() );

            pbEditCanc->click();
            lePh->setText( "6.1" );
            emit lePh->editingFinished();
            QCOMPARE( selectTab->buffer->pH, origPh );
            QVERIFY( !pbEditAcc->isEnabled() );
            QVERIFY( QMetaObject::invokeMethod( editTab, "editAccepted", Qt::DirectConnection ) );
            QCOMPARE( notifier->messages.size(), 4 );
            QVERIFY( QDir( bufferDir ).entryList( QStringList{ "*.xml" }, QDir::Files ).isEmpty() );

            // Also reject when the buffer has a GUID but a cosed component still has an empty GUID
            selectTab->buffer->GUID = US_Util::new_guid();
            QVERIFY( QMetaObject::invokeMethod( editTab, "editAccepted", Qt::DirectConnection ) );
            QCOMPARE( notifier->messages.size(), 5 );
            QVERIFY( QDir( bufferDir ).entryList( QStringList{ "*.xml" }, QDir::Files ).isEmpty() );
         };

         checkDraftBlocked( "Upper Only Draft", false );
         checkDraftBlocked( "Two Layer Draft", true );

         // A genuinely saved buffer loaded on Select remains editable and saves updates
         QDir( bufferDir ).removeRecursively();
         QVERIFY( QDir().mkpath( bufferDir ) );
         US_Buffer saved;
         saved.GUID              = US_Util::new_guid();
         saved.description       = "Editable Saved Buffer";
         saved.density           = 1.02;
         saved.viscosity         = 1.05;
         saved.pH                = 7.0;
         saved.manual            = true;
         US_CosedComponent upper = component( "Sucrose", 0.25, true );
         upper.componentID       = "1";
         upper.GUID              = US_Util::new_guid();
         upper.dens_coeff[0]     = 1.02;
         upper.visc_coeff[0]     = 1.05;
         US_CosedComponent lower = component( "D2O", 1.0, false );
         lower.componentID       = "2";
         lower.GUID              = US_Util::new_guid();
         lower.dens_coeff[0]     = 1.02;
         lower.visc_coeff[0]     = 1.05;
         saved.cosed_component << upper << lower;
         saved.cosed_componentIDs << "1" << "2";
         QVERIFY( saved.writeToDisk( bufferDir + "/B9999980.xml" ) );

         US_BufferGui        dlg( false, US_Buffer(), US_Disk_DB_Controls::Disk );
         QTabWidget*         tabWidget = dlg.findChild<QTabWidget*>();
         US_BufferGuiSelect* selectTab = dlg.findChild<US_BufferGuiSelect*>();
         US_BufferGuiEdit*   editTab   = dlg.findChild<US_BufferGuiEdit*>();
         US3_QVERIFY( tabWidget != nullptr && selectTab != nullptr && editTab != nullptr );

         QListWidget* lwBuffers = visibleChildByAccessibleName<QListWidget>( *selectTab, "Buffers" );
         US3_QVERIFY( lwBuffers != nullptr );
         int targetRow = -1;
         for ( int ii = 0; ii < lwBuffers->count(); ++ii )
         {
            if ( lwBuffers->item( ii )->text() == "Editable Saved Buffer" )
            {
               targetRow = ii;
               break;
            }
         }
         QVERIFY( targetRow >= 0 );
         lwBuffers->setCurrentRow( targetRow );

         tabWidget->setCurrentIndex( 2 );
         QCOMPARE( tabWidget->currentIndex(), 2 );
         QLineEdit*   lePh      = visibleChildByAccessibleName<QLineEdit>( *editTab, "pH" );
         QPushButton* pbEditAcc = visibleButtonWithText<QPushButton>( *editTab, "Accept" );
         US3_QVERIFY( lePh != nullptr && pbEditAcc != nullptr );
         lePh->setText( "7.4" );
         emit lePh->editingFinished();
         QVERIFY( pbEditAcc->isEnabled() );
         pbEditAcc->click();
         QCOMPARE( tabWidget->currentIndex(), 0 );

         US_Buffer reloaded;
         QVERIFY( readBufferByDescription( "Editable Saved Buffer", reloaded ) );
         QCOMPARE( reloaded.pH, 7.4 );
         QCOMPARE( reloaded.GUID, saved.GUID );
         QCOMPARE( reloaded.cosed_component.size(), 2 );
      }

      void failedNewSaveCannotBypassEditGuard()
      {
         const QString buffersDir = US_Settings::dataDir() + "/buffers";
         QDir( buffersDir ).removeRecursively();
         const auto cleanup = qScopeGuard(
            [&]()
            {
               QFile::remove( buffersDir );
               QDir( buffersDir ).removeRecursively();
            } );
         // A file where the directory should be forces write_disk() to fail
         QVERIFY( QDir().mkpath( US_Settings::dataDir() ) );
         QFile blocker( buffersDir );
         QVERIFY( blocker.open( QIODevice::WriteOnly ) );
         blocker.close();

         US_BufferGui        dlg( false, US_Buffer(), US_Disk_DB_Controls::Disk );
         QTabWidget*         tabWidget = dlg.findChild<QTabWidget*>();
         US_BufferGuiSelect* selectTab = dlg.findChild<US_BufferGuiSelect*>();
         US_BufferGuiNew*    newTab    = dlg.findChild<US_BufferGuiNew*>();
         US_BufferGuiEdit*   editTab   = dlg.findChild<US_BufferGuiEdit*>();
         US3_QVERIFY( tabWidget != nullptr && selectTab != nullptr && newTab != nullptr && editTab != nullptr );

         tabWidget->setCurrentIndex( 1 );
         QPushButton* pbToCosed = visibleButtonWithText<QPushButton>( *newTab, "Switch to cosedimenting buffer dialog" );
         US3_QVERIFY( pbToCosed != nullptr );
         pbToCosed->click();

         QLineEdit*   leDescrip     = visibleChildByAccessibleName<QLineEdit>( *newTab, "Description" );
         QLineEdit*   leName        = visibleChildByAccessibleName<QLineEdit>( *newTab, "Cosedimenting Component Name" );
         QLineEdit*   leConcen      = visibleChildByAccessibleName<QLineEdit>( *newTab, "Component Concentration" );
         QPushButton* pbUpper       = visibleGridWidgetAt<QPushButton>( *newTab, 10, 6 );
         QPushButton* pbLower       = visibleGridWidgetAt<QPushButton>( *newTab, 15, 6 );
         QPushButton* pbAccept      = visibleButtonWithText<QPushButton>( *newTab, "Accept" );
         QLineEdit*   leEditDescrip = visibleChildByAccessibleName<QLineEdit>( *editTab, "Description" );
         US3_QVERIFY( leDescrip != nullptr && leName != nullptr && leConcen != nullptr );
         US3_QVERIFY( pbUpper != nullptr && pbLower != nullptr && pbAccept != nullptr && leEditDescrip != nullptr );

         const QString draftName = "Failed Save Guard Draft";
         leDescrip->setText( draftName );
         emit       leDescrip->editingFinished();
         const auto addComponent = [&]( const QString& name, const QString& mM, bool upper )
         {
            leName->setText( name );
            leConcen->setText( mM );
            ( upper ? pbUpper : pbLower )->click();
         };
         addComponent( "D2O", "1000", false );
         addComponent( "Sucrose", "100", false );
         addComponent( "H2O", "500", true );

         class CallbackNotifier : public US_Notifier
         {
            public:
               void notify( Kind, QWidget*, const QString& title, const QString& text ) override
               {
                  messages << title + ": " + text;
                  if ( onNotify )
                  {
                     onNotify();
                  }
               }

               std::function<void()> onNotify;
               QStringList           messages;
         };

         QSharedPointer<CallbackNotifier> notifier( new CallbackNotifier );
         US_Notify::setNotifierForTests( notifier );
         const auto      restore = qScopeGuard( []() { US_Notify::setNotifierForTests( {} ); } );

         RequesterScript script;
         script.entries = defaultEntries();
         {
            ModalDriver driver( [&]( QDialog* dlg ) { script( dlg ); } );
            pbAccept->click();
            QVERIFY( !driver.timedOut );
         }
         QVERIFY2( script.problems.isEmpty(), qPrintable( script.problems.join( "; " ) ) );
         QCOMPARE( notifier->messages.size(), 1 );
         QVERIFY2( notifier->messages.first().contains( "Buffer Write Error" ), qPrintable( notifier->messages.first() ) );
         QVERIFY( selectTab->buffer->GUID.isEmpty() );
         QCOMPARE( selectTab->buffer->cosed_component.size(), 3 );
         for ( const US_CosedComponent& cc : std::as_const( selectTab->buffer->cosed_component ) )
         {
            QVERIFY( !cc.GUID.isEmpty() );
         }

         // Path (b): editingFinished on Edit's description during the warning notice
         // must not overwrite or clear the in-progress New draft
         bool emittedDuringWarning = false;
         notifier->onNotify        = [&]()
         {
            if ( !emittedDuringWarning )
            {
               emittedDuringWarning = true;
               emit leEditDescrip->editingFinished();
            }
         };
         tabWidget->setCurrentIndex( 2 );
         notifier->onNotify = {};
         QVERIFY( emittedDuringWarning );
         QCOMPARE( tabWidget->currentIndex(), 1 );
         QCOMPARE( notifier->messages.size(), 2 );
         QCOMPARE( selectTab->buffer->description, draftName );
         QCOMPARE( leDescrip->text(), draftName );
         QCOMPARE( selectTab->buffer->cosed_component.size(), 3 );
         QVERIFY( selectTab->buffer->GUID.isEmpty() );

         // Path (a): Settings use_db clears new_buffer_in_progress via update_db_disk(),
         // yet Edit must stay blocked and refuse to save even once disk is writable
         QVERIFY( QFile::remove( buffersDir ) );
         QVERIFY( QDir().mkpath( buffersDir ) );
         emit newTab->use_db( false );
         QVERIFY( !newTab->isNewBufferInProgress() );

         tabWidget->setCurrentIndex( 2 );
         QCOMPARE( tabWidget->currentIndex(), 0 );
         QCOMPARE( notifier->messages.size(), 3 );
         QVERIFY( selectTab->buffer->GUID.isEmpty() );
         QCOMPARE( selectTab->buffer->description, draftName );

         editTab->init_buffer();
         QLineEdit*   lePh      = visibleChildByAccessibleName<QLineEdit>( *editTab, "pH" );
         QPushButton* pbEditAcc = visibleButtonWithText<QPushButton>( *editTab, "Accept" );
         US3_QVERIFY( lePh != nullptr && pbEditAcc != nullptr );
         const double origPh = selectTab->buffer->pH;
         lePh->setText( "6.5" );
         emit lePh->editingFinished();
         QCOMPARE( selectTab->buffer->pH, origPh );
         QVERIFY( !pbEditAcc->isEnabled() );
         QVERIFY( QMetaObject::invokeMethod( editTab, "editAccepted", Qt::DirectConnection ) );
         QCOMPARE( notifier->messages.size(), 4 );
         QVERIFY( notifier->messages.last().contains( "Buffer Not Editable" ) );
         QVERIFY( QDir( buffersDir ).entryList( QStringList{ "*.xml" }, QDir::Files ).isEmpty() );
      }

      void lowerOnlyComponentClearedInFullRequesterIsRejected()
      {
         const QString buffersDir = US_Settings::dataDir() + "/buffers";
         QDir( buffersDir ).removeRecursively();
         QVERIFY( QDir().mkpath( buffersDir ) );
         const auto      cleanup = qScopeGuard( [&]() { QDir( buffersDir ).removeRecursively(); } );

         CosedNewFixture fx;
         QVERIFY( fx.setUp( "Inconsistent Lower Only Test" ) );
         fx.addDefaultComponents();
         QSignalSpy                        acceptedSpy( &fx.panel, &US_BufferGuiNew::newBufAccepted );

         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         const auto      restore = qScopeGuard( []() { US_Notify::setNotifierForTests( {} ); } );

         RequesterScript script;
         script.entries                     = defaultEntries();
         script.entries["Cosed:Sucrose"][0] = "0";
         script.entries["Cosed:Sucrose"][1] = "0";
         ModalDriver driver( [&]( QDialog* dlg ) { script( dlg ); } );
         fx.pbAccept->click();

         QVERIFY( !driver.timedOut );
         QVERIFY2( script.problems.isEmpty(), qPrintable( script.problems.join( "; " ) ) );
         QCOMPARE( acceptedSpy.count(), 0 );
         QCOMPARE( notifier->messages.size(), 1 );
         QVERIFY2( notifier->messages.first().contains( "Sucrose" ), qPrintable( notifier->messages.first() ) );
         QVERIFY2( notifier->messages.first().contains( "base buffer" ), qPrintable( notifier->messages.first() ) );
         QVERIFY( QDir( buffersDir ).entryList( QStringList{ "*.xml" }, QDir::Files ).isEmpty() );
      }

      void modeSwitchButtonPromptsOnlyWhenComponentsEntered()
      {
         int             inv     = 1;
         int             from_db = 0;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &inv, &from_db, &buffer );
         panel.init_buffer();

         bool       armed            = false;
         bool       sawBox           = false;
         bool       defaultIsNo      = false;
         const auto answerModePrompt = [&]( QMessageBox::StandardButton choice )
         {
            armed       = true;
            sawBox      = false;
            defaultIsNo = false;
            QTimer::singleShot( 0,
                                &panel,
                                [choice, &armed, &sawBox, &defaultIsNo]()
                                {
                                   if ( !armed )
                                   {
                                      return;
                                   }
                                   if ( auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() ) )
                                   {
                                      sawBox      = true;
                                      defaultIsNo = ( box->defaultButton() == box->button( QMessageBox::No ) );
                                      box->button( choice )->click();
                                   }
                                } );
         };

         // Empty normal -> cosed -> normal switches without any prompt
         QPushButton* pbToCosed = visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" );
         US3_QVERIFY( pbToCosed != nullptr );
         answerModePrompt( QMessageBox::No );
         pbToCosed->click();
         qApp->processEvents();
         armed = false;
         QVERIFY( !sawBox );
         QVERIFY( visibleButtonWithText<QPushButton>( panel, "Switch to normal buffer dialog" ) != nullptr );

         QPushButton* pbToNormal = visibleButtonWithText<QPushButton>( panel, "Switch to normal buffer dialog" );
         US3_QVERIFY( pbToNormal != nullptr );
         answerModePrompt( QMessageBox::No );
         pbToNormal->click();
         qApp->processEvents();
         armed = false;
         QVERIFY( !sawBox );
         QVERIFY( visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" ) != nullptr );

         // Normal mode with components: No preserves mode & components; Yes switches & clears
         US_BufferComponent bc;
         bc.componentID = "1";
         bc.name        = "NaCl";
         bc.unit        = "mM";
         buffer.component << bc;
         buffer.componentIDs << "1";
         buffer.concentration << 150.0;
         QListWidget* lwBuf = visibleChildByAccessibleName<QListWidget>( panel, "Buffer Components" );
         US3_QVERIFY( lwBuf != nullptr );
         new QListWidgetItem( "NaCl (150 mM)", lwBuf, 1 );

         pbToCosed = visibleButtonWithText<QPushButton>( panel, "Switch to cosedimenting buffer dialog" );
         US3_QVERIFY( pbToCosed != nullptr );
         answerModePrompt( QMessageBox::No );
         pbToCosed->click();
         armed = false;
         QVERIFY( sawBox );
         QVERIFY( defaultIsNo );
         QCOMPARE( pbToCosed->text(), QString( "Switch to cosedimenting buffer dialog" ) );
         QCOMPARE( buffer.component.size(), 1 );
         QCOMPARE( lwBuf->count(), 1 );

         answerModePrompt( QMessageBox::Yes );
         pbToCosed->click();
         armed = false;
         QVERIFY( sawBox );
         QCOMPARE( pbToCosed->text(), QString( "Switch to normal buffer dialog" ) );
         QVERIFY( buffer.component.isEmpty() );
         QVERIFY( buffer.componentIDs.isEmpty() );
         QVERIFY( buffer.concentration.isEmpty() );

         // Cosed mode with components: No preserves mode & components; Yes switches & clears
         QLineEdit*   leName   = visibleChildByAccessibleName<QLineEdit>( panel, "Cosedimenting Component Name" );
         QLineEdit*   leConcen = visibleChildByAccessibleName<QLineEdit>( panel, "Component Concentration" );
         QPushButton* pbUpper  = visibleGridWidgetAt<QPushButton>( panel, 10, 6 );
         QListWidget* lwUpper  = visibleChildByAccessibleName<QListWidget>( panel, "Upper Cosedimenting Components" );
         US3_QVERIFY( leName != nullptr && leConcen != nullptr && pbUpper != nullptr && lwUpper != nullptr );
         leName->setText( "Sucrose" );
         leConcen->setText( "250" );
         pbUpper->click();
         QCOMPARE( buffer.cosed_component.size(), 1 );
         QCOMPARE( lwUpper->count(), 1 );

         pbToNormal = visibleButtonWithText<QPushButton>( panel, "Switch to normal buffer dialog" );
         US3_QVERIFY( pbToNormal != nullptr );
         answerModePrompt( QMessageBox::No );
         pbToNormal->click();
         armed = false;
         QVERIFY( sawBox );
         QVERIFY( defaultIsNo );
         QCOMPARE( pbToNormal->text(), QString( "Switch to normal buffer dialog" ) );
         QCOMPARE( buffer.cosed_component.size(), 1 );
         QCOMPARE( lwUpper->count(), 1 );

         answerModePrompt( QMessageBox::Yes );
         pbToNormal->click();
         armed = false;
         QVERIFY( sawBox );
         QCOMPARE( pbToNormal->text(), QString( "Switch to cosedimenting buffer dialog" ) );
         QVERIFY( buffer.cosed_component.isEmpty() );
         QVERIFY( buffer.cosed_componentIDs.isEmpty() );
         QVERIFY( visibleChildByAccessibleName<QListWidget>( panel, "Buffer Components" ) != nullptr );
      }
};

US3_GUI_TEST_MAIN( US_BufferGuiTest )
#include "test_us_buffer_gui.moc"
