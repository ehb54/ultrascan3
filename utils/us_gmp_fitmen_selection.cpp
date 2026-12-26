//! \file us_gmp_fitmen_selection.cpp
#include "us_gmp_fitmen_selection.h"

#include <QCryptographicHash>
#include <QSet>

#include <cmath>

namespace
{
const double meniscusHigh = 7.0;
const double bottomLow    = 7.0;

QString      fixed5( double v )
{
   return QString::asprintf( "%.5f", v );
}

//! True when every model's iteration is a distinct row holding that model's values.
bool oneToOne( const US_GmpFitmenInputs& in )
{
   const US_GmpFitmenTable& t = in.table;
   if ( in.cleanupModels.size() != t.count() )
   {
      return false;
   }
   QSet<int> seen;
   for ( const US_GmpFitmenModel& m : in.cleanupModels )
   {
      const int k = m.iterationIndex();
      if ( k < 0 || k >= t.count() || seen.contains( k ) )
      {
         return false;
      }
      seen.insert( k );
      if ( std::fabs( m.meniscus - t.meniscus[k] ) > 1e-6 )
      {
         return false;
      }
      if ( t.threeColumn() && std::fabs( m.bottom - t.bottom[k] ) > 1e-6 )
      {
         return false;
      }
   }
   return true;
}
} // namespace

QString US_GmpFitmenSelection::auditTriple( const QString& triple )
{
   QString t = triple;
   return t.replace( ".", " / " );
}

US_GmpFitmenReview US_GmpFitmenSelection::review( const US_GmpFitmenInputs& in, const US_GmpFitmenSettings& settings )
{
   US_GmpFitmenReview       r;
   const US_GmpFitmenTable& t = in.table;
   if ( t.threeColumn() )
   {
      r.mode = "meniscus_bottom";
      if ( t.bottom.size() != t.meniscus.size() )
      {
         r.reason  = "non_square";
         r.message = "The set mixes meniscus and meniscus+bottom rows";
         return r;
      }
      r.fit3d = US_GmpFitmenFit::fit3d( t );
      if ( !r.fit3d.ok )
      {
         r.reason  = t.count() > 0 && r.fit3d.error.contains( "grid" ) ? "non_square" : "no_fit";
         r.message = r.fit3d.error;
         return r;
      }
      r.recommendedMeniscus = r.fit3d.meniscus;
      r.recommendedBottom   = r.fit3d.bottom;
   }
   else
   {
      r.mode = "meniscus";
      if ( settings.order < US_GmpFitmenFit::minOrder || settings.order > US_GmpFitmenFit::maxOrder )
      {
         r.reason  = "order";
         r.message = "The fit order must be from 2 to 9";
         return r;
      }
      r.fit2d = US_GmpFitmenFit::fit2d( t, settings.order );
      if ( !r.fit2d.ok )
      {
         r.reason  = t.count() < 3 ? "no_fit" : "order";
         r.message = r.fit2d.error;
         return r;
      }
      r.recommendedMeniscus = r.fit2d.recommended;
   }
   r.ok = true;
   return r;
}

US_GmpFitmenDecision US_GmpFitmenSelection::decide( const US_GmpFitmenInputs& in,
                                                    const US_GmpFitmenReview& review,
                                                    const US_GmpFitmenChoice& choice )
{
   US_GmpFitmenDecision d;
   const auto           refuse = [&d]( const QString& field, const QString& limit, const QString& message )
   {
      d.field   = field;
      d.limit   = limit;
      d.message = message;
      return d;
   };
   const bool three = review.mode == "meniscus_bottom";
   if ( !choice.hasMeniscus || ( three && !choice.hasBottom ) || ( !three && choice.hasBottom ) )
   {
      return refuse( "selection", "", three ? "Give the meniscus and the bottom" : "Give the meniscus only" );
   }
   if ( !std::isfinite( choice.meniscus ) || !std::isfinite( choice.bottom ) )
   {
      return refuse( "selection", "", "The values must be numbers" );
   }

   // The desktop's checks, on the values as given.
   const double mennew = choice.meniscus;
   const double botnew = three ? choice.bottom : 0.0;
   if ( mennew > meniscusHigh )
   {
      return refuse( "meniscus", "7.0", QString( "The meniscus ( %1 ) is unreasonable: above 7.0 cm" ).arg( fixed5( mennew ) ) );
   }
   if ( botnew != 0.0 && botnew < bottomLow )
   {
      return refuse( "bottom", "7.0", QString( "The bottom ( %1 ) is unreasonable: below 7.0 cm" ).arg( fixed5( botnew ) ) );
   }
   for ( const US_GmpFitmenEditRecord& e : in.edits )
   {
      if ( mennew >= e.info.dataLeft )
      {
         return refuse( "meniscus",
                        QString::number( e.info.dataLeft ),
                        QString( "The meniscus ( %1 ) is at or past the data range left ( %2 ) of %3" )
                           .arg( mennew )
                           .arg( e.info.dataLeft )
                           .arg( e.filename ) );
      }
   }

   d.setMeniscus       = true;
   d.setBottom         = three;
   d.meniscus          = fixed5( mennew ).toDouble();
   d.bottom            = three ? fixed5( botnew ).toDouble() : 0.0;
   const bool selected = three ? ( d.meniscus == review.recommendedMeniscus && d.bottom == review.recommendedBottom )
                               : ( d.meniscus == review.recommendedMeniscus );
   d.action            = selected ? "best fit selected" : "modified";

   for ( const US_GmpFitmenEditRecord& e : in.edits )
   {
      QString          error;
      const QByteArray out = US_GmpFitmenEdit::rewrite( e.data, d.setMeniscus, mennew, d.setBottom, botnew, error );
      if ( out.isEmpty() )
      {
         return refuse( "selection", "", e.filename + ": " + error );
      }
      d.edits << out;
   }

   // remove_models: keep the model of the nearest row's iteration.
   d.cleanup = "none";
   if ( !in.cleanupModels.isEmpty() )
   {
      if ( in.boundExperiment )
      {
         d.cleanup = "bound_experiment";
      }
      else if ( !oneToOne( in ) )
      {
         d.cleanup = "not_one_to_one";
      }
      else
      {
         const int ix = US_GmpFitmenFit::nearestRow( in.table, mennew, botnew );
         for ( const US_GmpFitmenModel& m : in.cleanupModels )
         {
            if ( m.iterationIndex() == ix )
            {
               d.retainedModelID = m.modelID;
            }
            else
            {
               d.removeModelIDs << m.modelID;
            }
         }
         d.cleanup = "removed";
      }
   }
   d.ok = true;
   return d;
}

QByteArray US_GmpFitmenSelection::version( const US_GmpFitmenInputs& in, const US_GmpFitmenSettings& settings )
{
   QStringList lines;
   lines << QString( "request:%1:%2:%3" ).arg( in.requestID ).arg( in.autoflowID ).arg( in.request.rowVersion );
   lines << QString( "claim:%1:%2" ).arg( in.claim, in.claimRowVersion );
   lines << QString( "run:%1:%2:%3:%4" ).arg( in.runStatus, in.gmpRun, in.runLock, in.filename );
   for ( const US_GmpFitmenRequest& q : in.releases )
   {
      lines << QString( "release:%1:%2" ).arg( q.requestID ).arg( q.rowVersion );
   }
   for ( const US_GmpFitmenEditRecord& e : in.edits )
   {
      lines << QString( "edit:%1:%2" ).arg( e.editID ).arg( e.rowVersion );
   }
   QStringList models = in.modelKeys;
   models.sort();
   for ( const QString& m : models )
   {
      lines << "model:" + m;
   }
   lines << QString( "settings:order=%1" ).arg( settings.order );
   return QCryptographicHash::hash( lines.join( "\n" ).toUtf8(), QCryptographicHash::Sha256 ).toHex();
}
