//! \file oc_submit_adapter.h
//! Submitter over the extracted US_OptimaSubmit (utils/us_optima_submit.h): marker search and insert in
//! one PostgreSQL transaction under an advisory lock on the marker. Without that class every
//! submission is refused.
#ifndef OC_SUBMIT_ADAPTER_H
#define OC_SUBMIT_ADAPTER_H

#include "oc_adapters.h"

namespace US_OptimaConnector
{
   class OptimaSubmitter : public Submitter
   {
      public:
         explicit OptimaSubmitter( NativePg* native );

         bool          ready( QString& error ) override;
         SubmitOutcome submitMarked( const ReviewedInput& input, const QString& marker ) override;
         SubmitOutcome findMarked( const QString& marker ) override;
         bool          describe( const ReviewedInput& input, int experimentId, SubmitOutcome& outcome,
                                 QString& error ) override;

         //! Whether US_OptimaSubmit was built in
         static bool available();

      private:
         NativePg* native;
   };
}

#endif
