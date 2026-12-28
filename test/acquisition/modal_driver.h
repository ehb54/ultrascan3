// Answers modal dialogs of the GMP workflow from a rule table and records each one.
#pragma once

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QRegularExpression>
#include <QStringList>
#include <QTimer>
#include <QWidget>
#include <functional>

struct DialogInfo
{
   QString     cls;
   QString     title;
   QString     text;
   QStringList labels;
   QStringList buttons;
   QJsonObject fields;     // line edit object name or buddy label -> text
   QJsonArray  items;      // rows of the first list, tree or table widget

   QString key() const;    // "cls | title | text | labels"
   QJsonObject toJson() const;
};

class ModalDriver : public QObject
{
   Q_OBJECT

   public:
      using Handler = std::function<QString( QWidget*, const DialogInfo& )>;

      explicit ModalDriver( QObject* parent = nullptr );

      // A rule matches the dialog key; the handler acts and returns what it did.
      void addRule( const QString& name, const QString& pattern, Handler handler,
                    int maxUses = -1 );
      void removeRule( const QString& name );

      void start();
      void stop();

      bool        failed()     const { return !failure.isEmpty(); }
      QString     failureText() const { return failure; }
      QJsonArray  transcript() const { return log; }
      void        note( const QString& step, const QJsonObject& detail = {} );

      static DialogInfo describe( QWidget* dialog );

      // Helpers for handlers
      static bool click( QWidget* dialog, const QString& buttonText );
      static bool setField( QWidget* dialog, const QString& nameOrLabel,
                            const QString& value );
      static bool selectRow( QWidget* dialog, const QRegularExpression& rowText );

   private slots:
      void tick();

   private:
      struct Rule
      {
         QString            name;
         QRegularExpression pattern;
         Handler            handler;
         int                maxUses;
         int                uses;
      };

      QTimer            timer;
      QElapsedTimer     clock;
      QList<Rule>       rules;
      QJsonArray        log;
      QString           failure;
      QPointer<QWidget> busy;    // dialog whose action is still pending
      QList<QPointer<QWidget>> leftOpen;  // dialogs a rule chose to leave for the desktop to close
};
