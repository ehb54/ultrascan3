//! \file us_fit_meniscus_table.h
//! \brief Reading of the fit-meniscus tables (.fitmen.dat / .fitbot.dat) and the rule for a usable 2nd order fit.
//!
//! Header only and QtCore only, so that the logic can be unit-tested without the GUI.
#ifndef US_FIT_MENISCUS_TABLE_H
#define US_FIT_MENISCUS_TABLE_H

#include <QCoreApplication>
#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QtNumeric>

#include <cmath>

//! Free functions of the fit-meniscus programs that need no GUI.
namespace US_FitMeniscusTable
{
//! Smallest radius (cm) that a meniscus / bottom value of a fit table can have; rows outside the range are not data.
const double RADIUS_MIN = 5.0;
//! Largest radius (cm) that a meniscus / bottom value of a fit table can have.
const double RADIUS_MAX = 8.0;

//! \brief Classification of one token of a fit table row.
enum TokenKind
{
   TOKEN_TEXT,     //!< Not a number (header, label).
   TOKEN_NUMBER,   //!< A finite number.
   TOKEN_NONFINITE //!< NaN, Inf (any spelling) or a number that overflows.
};

//! \brief Classify a token and read its value.
//! \param token The token.
//! \param value Output: the value of a TOKEN_NUMBER (0.0 otherwise).
inline TokenKind classify_token( const QString& token, double& value )
{
   static const QRegularExpression re_num( "^[+-]?(\\d+\\.?\\d*|\\.\\d+)([eE][+-]?\\d+)?$" );
   static const QRegularExpression re_nonfinite( "^[+-]?(nan|inf|infinity)(\\(.*\\))?$",
                                                 QRegularExpression::CaseInsensitiveOption );
   value = 0.0;

   if ( re_num.match( token ).hasMatch() )
   {
      bool   ok = false;
      double d  = token.toDouble( &ok );

      if ( ok && qIsFinite( d ) )
      {
         value = d;
         return TOKEN_NUMBER;
      }

      return TOKEN_NONFINITE; // e.g. 1e999: overflows
   }

   if ( re_nonfinite.match( token ).hasMatch() || token.contains( '#' ) ) // nan, -inf, 1.#QNAN, ...
   {
      return TOKEN_NONFINITE;
   }

   return TOKEN_TEXT;
}

//! \brief Parse the text of a fit table.
//!
//! A row is "meniscus rmsd" (2 columns) or "meniscus bottom rmsd" (3 columns); the 3-column rows may have a leading
//! integer index (4 values).  Header lines and other lines that are not data (text, no radius in range) are ignored.
//!
//! The columns of the table are those of its first data row, and nothing is shifted afterwards.  A row with a
//! NaN/Inf value, or with another number of values than the first data row (a missing value), is a bad row:
//! - strict (GMP): the whole table is invalid;
//! - not strict (standalone window): the bad row is skipped, as it always was; the rows that are kept still have
//!   the columns of the table, so the outputs are consistent.
//! Rows whose meniscus (bottom) is outside the radius range are not data and are skipped in both modes.
//!
//! \param text   The text of the fit table.
//! \param meni   Output: meniscus values.
//! \param bott   Output: bottom values (empty for a 2-column table; else as many as meni).
//! \param rmsd   Output: RMSD values (as many as meni).
//! \param parsed Output: the rows formatted for display.
//! \param error  Output: why the table is invalid (strict only).
//! \param strict True (default, GMP): a bad row invalidates the table; false: a bad row is skipped.
//! \return True if the table is valid (always, if not strict); false otherwise (all outputs but error are then empty).
inline bool parse( const QString&   text,
                   QVector<double>& meni,
                   QVector<double>& bott,
                   QVector<double>& rmsd,
                   QStringList&     parsed,
                   QString&         error,
                   bool             strict = true )
{
   static const QRegularExpression re_sep( "[\\s,:]+" );

   meni.clear();
   bott.clear();
   rmsd.clear();
   parsed.clear();
   error.clear();

   auto fail = [&]( const QString& why ) -> bool
   {
      meni.clear();
      bott.clear();
      rmsd.clear();
      parsed.clear();
      error = why;
      return false;
   };
   auto              in_range = []( double r ) { return r >= RADIUS_MIN && r <= RADIUS_MAX; };
   auto              tr       = []( const char* s ) { return QCoreApplication::translate( "US_FitMeniscus", s ); };

   int               columns = 0;     // 0: not known yet; 2: meniscus rmsd; 3: meniscus bottom rmsd
   bool              indexed = false; // each row starts with an index
   int               count   = 0;

   const QStringList lines = text.split( '\n' );

   for ( int ii = 0; ii < lines.size(); ii++ )
   {
      const QStringList tokens = lines[ii].split( re_sep, Qt::SkipEmptyParts );
      QList<double>     values;
      bool              nonfinite = false;

      for ( int jj = 0; jj < tokens.size(); jj++ )
      {
         double    d;
         TokenKind kind = classify_token( tokens[jj], d );

         if ( kind == TOKEN_NUMBER )
         {
            values << d;
         }
         else if ( kind == TOKEN_NONFINITE )
         {
            nonfinite = true;
            values << qQNaN();
         }
         // text tokens (headers, labels) are ignored
      }

      if ( values.isEmpty() )
      {
         continue; // header / blank line
      }

      const QString row = lines[ii].simplified();
      const int     n   = values.size();

      if ( nonfinite )
      {
         if ( strict )
         {
            return fail( tr( "Fit table line %1 has a non-finite (NaN/Inf) value: \"%2\"" ).arg( ii + 1 ).arg( row ) );
         }

         continue; // not strict: skip the row
      }

      if ( columns == 0 )
      {
         // The first row that looks like data fixes the columns of the table
         if ( n == 1 )
         {
            if ( in_range( values[0] ) && strict )
            { // looks like a radius with its RMSD missing
               return fail( tr( "Fit table line %1 has a missing value: \"%2\"" ).arg( ii + 1 ).arg( row ) );
            }

            continue; // stray number, or (not strict) a row to skip
         }

         if ( n > 4 || !in_range( values[n == 4 ? 1 : 0] ) )
         {
            continue; // header, title, ...
         }

         columns = ( n == 2 ) ? 2 : 3;
         indexed = ( n == 4 );
      }
      else if ( n != columns + ( indexed ? 1 : 0 ) )
      {
         bool looks_like_data = false;

         for ( int jj = 0; jj < n; jj++ )
         {
            looks_like_data = looks_like_data || in_range( values[jj] );
         }

         if ( !looks_like_data )
         {
            continue; // text line that happens to have numbers
         }

         if ( !strict )
         {
            continue; // skip the row: it does not have the columns of the table
         }

         return fail( tr( "Fit table line %1 has %2 values, not the %3 of the first data row (a missing value?): \"%4\"" )
                         .arg( ii + 1 )
                         .arg( n )
                         .arg( columns + ( indexed ? 1 : 0 ) )
                         .arg( row ) );
      }

      const int ix = indexed ? 1 : 0;

      if ( indexed && values[0] != std::floor( values[0] ) )
      {
         if ( strict )
         {
            return fail( tr( "Fit table line %1 does not start with an integer index: \"%2\"" ).arg( ii + 1 ).arg( row ) );
         }

         continue; // not strict: skip the row
      }

      if ( !in_range( values[ix] ) )
      {
         continue; // not a data row
      }

      count++;

      if ( columns == 3 )
      {
         meni << values[ix];
         bott << values[ix + 1];
         rmsd << values[ix + 2];

         parsed << QString::asprintf( "%3d : ", count ) + QString::number( values[ix], 'f', 5 ) + ", " +
                      QString::number( values[ix + 1], 'f', 5 ) + ", " + QString::number( values[ix + 2], 'f', 8 );
      }
      else
      {
         meni << values[ix];
         rmsd << values[ix + 1];

         parsed << QString::asprintf( "%3d : ", count ) + QString::number( values[ix], 'f', 5 ) + ", " +
                      QString::number( values[ix + 1], 'f', 8 );
      }
   }

   return true;
}

//! \brief Whether a 2nd order fit has a minimum, so that its vertex is a usable best fit.
//!
//! The vertex of a parabola is a minimum only if it opens upward (c2 > 0).  With c2 < 0 the vertex is the HIGHEST
//! RMSD, and with c2 == 0, NaN or Inf there is no vertex at all.
//! \param c2 The coefficient of x^2 of the fit.
inline bool second_order_has_minimum( double c2 )
{
   return qIsFinite( c2 ) && c2 > 0.0;
}
//! \brief Decides, once per refit, what the GMP window has to do about the result of the fit.
//!
//! The first evaluation of a window happens after the caller has looked at the result of the constructor
//! (bad fit => the caller has already handled it).  Every later evaluation follows a refit made in the open window
//! (Fit Order changed): a failed fit asks the user (go back to a usable order, or stop the triple), a finite
//! extrapolation outside the fitted range asks the user again, for each refit.  Only stopping the triple is final.
//! No Qt: can be unit-tested without the GUI.
class RefitMonitor
{
   public:
      //! What the window has to do.
      enum Action
      {
         NOTHING,     //!< Nothing (result is fine, or already handled).
         ASK_FAILED,  //!< A refit failed (after the caller checked): offer "change fit order" / Stop; Update Edit stays blocked.
         ASK_RANGE    //!< The fit is outside of the fitted range: offer Continue / Stop.
      };

      RefitMonitor() : m_caller_handled_bad( false ), m_finished( false )
      {
      }

      //! \brief The window is complete; the caller is about to check the result of the constructor.
      //! \param bad_at_start True if the fit was already bad at this point (the caller handles that one).
      void start( bool bad_at_start )
      {
         m_caller_handled_bad = bad_at_start;
         m_finished           = false;
      }

      //! \brief Evaluate the current fit result.
      //! \param bad          The fit failed (bad_men_vals).
      //! \param out_of_range The finite fit position is outside of the fitted radial range.
      Action evaluate( bool bad, bool out_of_range )
      {
         if ( m_finished )
         {
            return NOTHING;
         }

         if ( bad )
         {
            if ( m_caller_handled_bad )
            {
               m_finished = true; // the failure at startup belongs to the caller
               return NOTHING;
            }

            return ASK_FAILED; // the user can go back to a usable fit order: not final until Stop
         }

         return out_of_range ? ASK_RANGE : NOTHING;
      }

      //! \brief The triple has been stopped (cancellation signal emitted): nothing more to report.
      void finish()
      {
         m_finished = true;
      }

      //! \return True once the triple has been stopped (or the caller took over a failure at startup).
      bool finished() const
      {
         return m_finished;
      }

   private:
      bool m_caller_handled_bad;
      bool m_finished;
};
} // namespace US_FitMeniscusTable

#endif // US_FIT_MENISCUS_TABLE_H
