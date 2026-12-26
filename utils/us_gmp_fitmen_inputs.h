//! \file us_gmp_fitmen_inputs.h
//! What a manual GMP FITMEN decision is made from, read from the database:
//! the request and its run, the fit-meniscus set the desktop reviews, the
//! edit profiles it updates, the models it may remove and the requests it
//! releases.  The reads are plain SQL, so a service login needs no
//! membership; the caller decides who may see them.
#ifndef US_GMP_FITMEN_INPUTS_H
#define US_GMP_FITMEN_INPUTS_H

#include "us_extern.h"
#include "us_gmp_fitmen_edit.h"
#include "us_gmp_fitmen_fit.h"

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

class IUS_DB2;

//! A fit-meniscus model as US_FitMeniscus reads its description.
struct US_UTIL_EXTERN US_GmpFitmenModel
{
      int     modelID = 0;
      QString modelGUID;
      QString description;
      int     editID   = 0;
      double  variance = 0.0;
      double  meniscus = 0.0;
      double  bottom   = 0.0;
      QString rowVersion;
      // <run>.<triple>.<editLabel>_a<time>_<type>_<request>_<iteration>.model
      QString runID;
      QString tripleID;  //!< such as 1A260
      QString editLabel; //!< such as ee1
      QString anType;    //!< such as 2DSA-FM
      QString antime;
      QString iterID;      //!< such as i01-m59000
      int     fitType = 0; //!< 1 meniscus, 2 bottom, 3 meniscus+bottom, 0 none
      QString fitFile;     //!< <type>.<editLabel>.<triple>.fitmen.dat or .fitbot.dat

      //! The iteration number minus one, as US_FitMeniscus::remove_models uses it.
      int     iterationIndex() const;
      //! True when this model's fit type needs a bottom value.
      bool    needsBottom() const
      {
         return fitType == 2 || fitType == 3;
      }
};

//! An edit profile the decision writes.
struct US_GmpFitmenEditRecord
{
      int                  editID = 0;
      QString              filename;
      QByteArray           data;
      QString              rowVersion;
      US_GmpFitmenEditInfo info;
};

//! An analysis request of the run.
struct US_GmpFitmenRequest
{
      int     requestID = 0;
      QString triple;
      QString status;
      QString nextWaitStatus;
      QString statusJson;
      QString rowVersion;
};

struct US_GmpFitmenInputs
{
      int                           requestID  = 0;
      int                           autoflowID = 0;
      int                           statusID   = 0;
      int                           invID      = 0;
      QString                       filename; //!< the run's file name, also the edit profiles' label
      QString                       runStatus;
      QString                       gmpRun;
      bool                          runFailed = false; //!< the run is marked failed
      QString                       runLock;   //!< autoflowStages reporting, when it is not free
      QString                       triple;    //!< such as 1.A.260 or 1.A.Interference
      QString                       tripleCut; //!< such as 1A260; interference is 660
      bool                          interference = false;
      US_GmpFitmenRequest           request;
      QString                       submitted; //!< the request's submitted stage
      QString                       claim;     //!< autoflowAnalysisStages.analysisFitmen
      QString                       claimRowVersion;
      bool                          hasStagesRow = false;
      QList<US_GmpFitmenRequest>    releases; //!< the live requests the decision releases

      QStringList                   modelKeys; //!< "ID:rowVersion" of every FM model of the run read
      QString                       fitFile;   //!< the set the desktop opens, empty when none
      QList<US_GmpFitmenModel>      setModels; //!< its rows' models
      QStringList                   tableLines;
      US_GmpFitmenTable             table;

      QList<US_GmpFitmenEditRecord> edits; //!< the reference first, then the channel's other wavelengths

      QList<US_GmpFitmenModel>      cleanupModels; //!< remove_models' set, sorted by description
      bool                          boundExperiment = false;

      QString                       ineligible; //!< why it cannot be reviewed now; empty when it can
      QString                       message;    //!< for people, with \a ineligible

      bool                          eligible() const
      {
         return ineligible.isEmpty();
      }
};

namespace US_GmpFitmenInputsReader
{
//! The inputs for \a requestID.  False, with \a error, on a database
//! failure (\a busy on a lock wait or deadlock).  When \a lock, rows are
//! read in the global lock order for the commit.  \a automatic reads for the
//! automatic fit: only a FITMEN_AUTO stage of a run not marked failed is eligible.
US_UTIL_EXTERN bool    read( IUS_DB2&            db,
                             int                 requestID,
                             bool                lock,
                             US_GmpFitmenInputs& inputs,
                             QString&            error,
                             bool&               busy,
                             bool                automatic = false );

//! The person's authority on the run: "owner", "operator" or "admin", or
//! empty for none.  \a personGUID must be the person's.
US_UTIL_EXTERN bool    authority( IUS_DB2&       db,
                                  int            personID,
                                  const QString& personGUID,
                                  int            autoflowID,
                                  QString&       authority,
                                  QString&       error );

//! Parses a description as US_FitMeniscus::scan_dbase_auto does, with the
//! meniscus-only test fixed for truncated descriptions.  False when it is
//! not a fit-meniscus model.
US_UTIL_EXTERN bool    describe( const QString& description, US_GmpFitmenModel& model );

//! The bottom of a model: the XML's, else the description's.
US_UTIL_EXTERN double  bottomOf( const US_GmpFitmenModel& model, const QString& xml );

//! The model description inside \a xml, as the desktop reads it.
US_UTIL_EXTERN QString xmlDescription( const QString& xml );

//! The sets scan_dbase_auto writes from \a models: fit file name and its
//! rows' models, for every name with more than one model.
US_UTIL_EXTERN QList<QPair<QString, QList<US_GmpFitmenModel>>> sets( QList<US_GmpFitmenModel> models );

//! The fit file the desktop dialog opens for \a tripleCut: the first,
//! ignoring case, that matches 2DSA*FM*<tripleCut>*.fitmen.dat.
US_UTIL_EXTERN QString                                         chooseFitFile( const QStringList& files, const QString& tripleCut );

//! The submitted stage of a statusJson.
US_UTIL_EXTERN QString                                         submittedStage( const QString& statusJson );

//! "1.A.260" or "1 / A / 260" as 1A260; Interference as 660.
US_UTIL_EXTERN QString                                         cutTriple( const QString& triple );
} // namespace US_GmpFitmenInputsReader

#endif
