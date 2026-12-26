//! \file us_gmp_autoflow_store.h
//! The GMP import and edit stages of a run, prepared and saved without widgets.
//! us_gmp_autoflow runs them for the LIMS; the calculations are the desktop's
//! (US_GmpImportCalc, US_GmpEditCalc) and the writes use the same library calls.
#ifndef US_GMP_AUTOFLOW_STORE_H
#define US_GMP_AUTOFLOW_STORE_H

#include "us_extern.h"
#include "us_gmp_edit_calc.h"
#include "us_gmp_fitmen_result.h"
#include "us_gmp_fitmen_store.h"

#include <QMap>
#include <QStringList>
#include <QUuid>

#include <functional>
#include <memory>

class IUS_DB2;

//! The outcome of an import or edit request; the same contract as us_gmp_fitmen's.
using US_GmpAutoflowResult  = US_GmpFitmenResult;
using US_GmpAutoflowOutcome = US_GmpFitmenOutcome;
using US_GmpAutoflowActor   = US_GmpFitmenActor;

//! What a person decided at the import review.
struct US_GmpImportDecision
{
      bool        hasReferenceCenter = false;
      double      referenceCenter    = 5.87; //!< the centre of the reference range, cm
      QStringList dropChannels;              //!< "2 / B", channels left out of the run
      QString     dropComment;               //!< required when channels are dropped
};

//! What a person decided at the edit review: changes per triple, each with a reason.
struct US_GmpEditDecision
{
      QMap<QString, US_GmpEditCalc::Change> changes; //!< "2.A.280" -> what is changed
      QMap<QString, QString>                reasons; //!< "2.A.280" -> why it was changed
};

//! How much of each triple's scans a prepare returns for review: evenly spaced scans and radii, first and last
//! always included.  It changes only what is shown, not the version.
struct US_GmpScanView
{
      int maxScans  = 200;
      int maxPoints = 500;
};

class US_UTIL_EXTERN US_GmpAutoflowStore
{
   public:
      using Connect = std::function<std::unique_ptr<IUS_DB2>( QString& error )>;

      static const char* importKind;   //!< "gmp.import"
      static const char* editKind;     //!< "gmp.edit"
      static const char* completeKind; //!< "gmp.analysis-complete"
      static const char* cancelKind;   //!< "gmp.analysis-cancel"

      //! \a workDir holds the fetched artifact and written files of one request.
      US_GmpAutoflowStore( Connect connect, const QString& client, const QString& workDir, int lockWaitSeconds = 30 );

      //! The proposed import of run \a autoflowID: triples, scans, reference and exclusions.  Writes nothing.
      US_GmpAutoflowResult importPrepare( int                         autoflowID,
                                          const US_GmpAutoflowActor&  actor,
                                          const US_GmpImportDecision& decision,
                                          const US_GmpScanView&       view = US_GmpScanView() );

      //! Saves the import reviewed at \a version in one transaction and moves the run to EDIT_DATA.
      US_GmpAutoflowResult importSave( const QUuid&                operationID,
                                       int                         autoflowID,
                                       const US_GmpAutoflowActor&  actor,
                                       const QByteArray&           version,
                                       const US_GmpImportDecision& decision,
                                       const QString&              comment );

      //! The proposed edit of each triple and the analysis requests it would create.  Writes nothing.
      US_GmpAutoflowResult editPrepare( int                        autoflowID,
                                        const US_GmpAutoflowActor& actor,
                                        const US_GmpEditDecision&  decision,
                                        const US_GmpScanView&      view = US_GmpScanView() );

      //! Saves the edits reviewed at \a version and their analysis requests in one transaction
      //! and moves the run to ANALYSIS.
      US_GmpAutoflowResult editSave( const QUuid&               operationID,
                                     int                        autoflowID,
                                     const US_GmpAutoflowActor& actor,
                                     const QByteArray&          version,
                                     const US_GmpEditDecision&  decision,
                                     const QString&             comment );

      //! The analysis progress of run \a autoflowID (US_GmpAnalysisProgress::evaluate).  Writes nothing.
      US_GmpAutoflowResult analysisStatus( int autoflowID, const US_GmpAutoflowActor& actor );

      //! Applies the best fit meniscus of \a requestID, a triple of the run waiting at FITMEN_AUTO
      //! (US_GmpFitmenStore::applyAutomatic).
      US_GmpAutoflowResult analysisFit( const QUuid& operationID, int autoflowID, const US_GmpAutoflowActor& actor, int requestID );

      //! Cancels the analysis of \a requestID, a triple of the run, for the reason in \a comment, as the desktop's
      //! Analysis tab does: the request is marked CANCELED and the daemon stops its job.
      US_GmpAutoflowResult analysisCancel( const QUuid&               operationID,
                                           int                        autoflowID,
                                           const US_GmpAutoflowActor& actor,
                                           int                        requestID,
                                           const QString&             comment );

      //! Moves run \a autoflowID from ANALYSIS to REPORT in one transaction, when its requests are still
      //! \a analysisIDs, as observed, and every one is in history for this run.  \a without names the failed or
      //! canceled ones a person goes on without, for the reason in \a comment.
      US_GmpAutoflowResult analysisComplete( const QUuid&               operationID,
                                             int                        autoflowID,
                                             const US_GmpAutoflowActor& actor,
                                             const QString&             analysisIDs,
                                             const QList<int>&          without = QList<int>(),
                                             const QString&             comment = QString() );

      //! The hashes an operation record keeps.
      static QByteArray    importSha256( int                         autoflowID,
                                         const US_GmpAutoflowActor&  actor,
                                         const QByteArray&           version,
                                         const US_GmpImportDecision& decision,
                                         const QString&              comment );
      static QByteArray    completeSha256( int                        autoflowID,
                                           const US_GmpAutoflowActor& actor,
                                           const QString&             analysisIDs,
                                           const QList<int>&          without = QList<int>(),
                                           const QString&             comment = QString() );
      static QByteArray    cancelSha256( int autoflowID, const US_GmpAutoflowActor& actor, int requestID, const QString& comment );
      //! The desktop's record of a cancellation, which its report and audit trail split at "; ": who and why.
      static QString       cancelAction( const QString& firstName, const QString& lastName, const QString& reason );
      static QByteArray    editSha256( int                        autoflowID,
                                       const US_GmpAutoflowActor& actor,
                                       const QByteArray&          version,
                                       const US_GmpEditDecision&  decision,
                                       const QString&             comment );

   private:
      US_GmpAutoflowResult completeOnce( const QUuid&               operationID,
                                         int                        autoflowID,
                                         const US_GmpAutoflowActor& actor,
                                         const QString&             analysisIDs,
                                         const QList<int>&          without,
                                         const QString&             comment,
                                         const QByteArray&          sha );
      US_GmpAutoflowResult cancelOnce( const QUuid&               operationID,
                                       int                        autoflowID,
                                       const US_GmpAutoflowActor& actor,
                                       int                        requestID,
                                       const QString&             comment,
                                       const QByteArray&          sha );

      struct ImportWork;
      struct ImportRun;
      struct EditWork;

      US_GmpAutoflowResult importOnce( const QUuid&                operationID,
                                       int                         autoflowID,
                                       const US_GmpAutoflowActor&  actor,
                                       const QByteArray&           version,
                                       const US_GmpImportDecision& decision,
                                       const QString&              comment,
                                       const QByteArray&           sha );
      US_GmpAutoflowResult editOnce( const QUuid&               operationID,
                                     int                        autoflowID,
                                     const US_GmpAutoflowActor& actor,
                                     const QByteArray&          version,
                                     const US_GmpEditDecision&  decision,
                                     const QString&             comment,
                                     const QByteArray&          sha );

      Connect              connect;
      QString              client;
      QString              workDir;
      int                  lockWaitSeconds;
};

#endif
