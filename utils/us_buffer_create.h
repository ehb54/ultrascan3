//! \file us_buffer_create.h
#ifndef US_BUFFER_CREATE_H
#define US_BUFFER_CREATE_H

#include "us_extern.h"
#include "us_buffer.h"
#include "ius_db2.h"

//! Create a new buffer without windows, settings or local files.
class US_UTIL_EXTERN US_BufferCreate
{
   public:
      //! Outcome of a create.
      enum Status
      {
         Created,           //!< The buffer was written.
         NotPermitted,      //!< The actor may not create this buffer for this owner or with this privacy.
         InvalidRequest,    //!< The request is malformed or a concentration is out of range.
         ComponentNotFound, //!< A component could not be read from the database.
         DuplicateGuid,     //!< A buffer with this GUID already exists.
         DbFailed           //!< The database refused or failed; nothing was kept.
      };

      //! What the caller supplies. Density and viscosity are computed from the recipe unless manual.
      struct Request
      {
            QString     guid;                    //!< The new buffer's GUID.
            QString     description;
            double      compressibility{ 0.0 };
            double      pH{ 7.0 };
            bool        manual{ false };         //!< Use density and viscosity as given; no components.
            double      density{ 0.0 };          //!< Used only when manual.
            double      viscosity{ 0.0 };        //!< Used only when manual.
            QStringList componentIDs;            //!< Existing buffer component IDs.
            QList<double> concentrations;        //!< One per component, in each component's unit.
            int         actorID{ 0 };            //!< The signed-in person making the request.
            int         ownerID{ 0 };            //!< The person who will own the buffer.
            bool        isPrivate{ true };
      };

      //! Result of a create; the error text carries no record contents.
      struct Result
      {
            Status  status{ InvalidRequest };
            int     bufferID{ 0 };      //!< The new buffer's ID when Created.
            double  density{ 0.0 };     //!< The stored density when Created.
            double  viscosity{ 0.0 };   //!< The stored viscosity when Created.
            QString error;
      };

      //! Create the buffer on an open connection made as the actor. Writes no local file.
      //! Joins an open transaction (the owner must then roll back on failure), otherwise owns one.
      static Result create( IUS_DB2* db, const Request& request );

      //! The desktop creates only for the signed-in person and always as private.
      //! \return An empty string when allowed, otherwise the reason.
      static QString checkAuthority( int actorID, int ownerID, bool isPrivate );

      //! Validate a request against the loaded component definitions and compute its properties.
      //! \param comps One definition per requested component, in request order.
      //! \param buffer Receives the buffer to store when the request is valid.
      static Result prepare( const Request& request, const QList<US_BufferComponent>& comps, US_Buffer& buffer );

      //! The one database write of a create: refuse an existing GUID, then store the buffer,
      //! its owner link and its components together. Replaceable by a single aggregate call.
      //! \param bufferID Receives the new ID on success.
      static Status insertBuffer( IUS_DB2* db, const US_Buffer& buffer, int ownerID, bool isPrivate,
                                  int& bufferID, QString* error );
};
#endif
