//! \file us_run_events.h
#ifndef US_RUN_EVENTS_H
#define US_RUN_EVENTS_H

#include <QList>
#include <QString>

#include "us_extern.h"

//! \brief The people and events stored for a GMP run, as the audit trail and the GMP report show them.
class US_UTIL_EXTERN US_RunEvents
{
   public:
      //! \brief One entry of the analysis stage: a meniscus that was set or jobs that were cancelled.
      class Event
      {
         public:
            QString subject; //!< The channel or triples it applies to
            QString action;  //!< What was done
            QString person;  //!< Who did it
            QString reason;  //!< Why, "N/A" if none is stored
            QString time;    //!< When (UTC), "N/A" if none is stored
      };

      //! \brief A person stored as "ID. name".
      class Person
      {
         public:
            QString id;
            QString name; //!< The whole name, with any full stops of its own
      };

      //! \brief Text for use in HTML: it reads as it was typed, and a following QString::arg() leaves it alone.
      //! \param text The text to show.
      static QString      html( const QString& text );

      //! \brief Split "ID. name".
      //! \param entry The stored entry.
      static Person       person( const QString& entry );

      //! \brief The analysis stage entries, ordered by subject and, for one subject, as they were stored.
      //! \param json A stored object, or an array of objects, of subject and entry text.
      static QList<Event> events( const QString& json );

      //! \brief Whether a comes before b with the numbers in them in number order ("2 / A", "10 / A"), in any locale.
      //! \param a The first text.
      //! \param b The second text.
      static bool         numberedLess( const QString& a, const QString& b );

   private:
      static Event event( const QString& subject, const QString& entry );
};

#endif
