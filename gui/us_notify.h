//! \file us_notify.h
#ifndef US_NOTIFY_H
#define US_NOTIFY_H

#include <QSharedPointer>
#include <QString>
#include <functional>
#include <initializer_list>

#include "us_extern.h"

class QWidget;

//! \brief Tells the person running the program about a problem or result.
//! The default shows a message box; headless runs print to the console
//! instead, and tests record what was said.
class US_GUI_EXTERN US_Notifier
{
   public:
      //! \brief How serious the message is, as the message box icon shows.
      enum class Kind
      {
         Information,
         Warning,
         Critical
      };

      //! \brief The buttons of a question, and the icon that goes with them.
      enum class Choices
      {
         YesOrCancel, //!< Warning icon: go on with something that has a cost
         YesOrNo      //!< Question icon: decide, such as whether to delete
      };

      virtual ~US_Notifier() = default;

      virtual void notify( Kind kind, QWidget* parent, const QString& title, const QString& text ) = 0;

      //! \brief Ask the person to go on or cancel; true only if they agree.
      //! A notifier that cannot ask shows the text and answers no.
      virtual bool confirm( QWidget* parent, const QString& title, const QString& text, Choices choices )
      {
         Q_UNUSED( choices );
         notify( Kind::Warning, parent, title, text );
         return false;
      }
};

//! \brief The notifier in use, and the calls that replace
//! QMessageBox::information(), warning() and critical() with OK only, and
//! confirm() for a question the person answers.
namespace US_Notify
{
//! \brief Application property that routes notifications to standard error.
constexpr char     HeadlessProperty[] = "us_headless";

//! \brief Override delivery for a test; null restores normal routing.
US_GUI_EXTERN void setNotifierForTests( QSharedPointer<US_Notifier> notifier );

US_GUI_EXTERN void information( QWidget* parent, const QString& title, const QString& text );
US_GUI_EXTERN void warning( QWidget* parent, const QString& title, const QString& text );
US_GUI_EXTERN void critical( QWidget* parent, const QString& title, const QString& text );

//! \brief Ask whether to go on. The refusing button (Cancel or No) is the
//! default. A run with no one to ask prints the question to standard error
//! and answers no.
//! \return true only if the person chose Yes
US_GUI_EXTERN bool confirm( QWidget*             parent,
                            const QString&       title,
                            const QString&       text,
                            US_Notifier::Choices choices = US_Notifier::Choices::YesOrCancel );
//! A named action on an informational notice. The dismiss action is the safe default.
struct Action
{
      QString               caption;
      std::function<void()> run;
};

//! Show without a nested event loop. Headless and recording notifiers receive
//! only the message. Callbacks must remain valid for the lifetime of parent.
US_GUI_EXTERN void offerActions( QWidget*                      parent,
                                 const QString&                title,
                                 const QString&                text,
                                 std::initializer_list<Action> actions,
                                 const Action&                 dismiss,
                                 Qt::WindowModality            modality = Qt::WindowModal,
                                 const QString&                details  = {} );
} // namespace US_Notify

#endif
