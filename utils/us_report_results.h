//! \file us_report_results.h
#ifndef US_REPORT_RESULTS_H
#define US_REPORT_RESULTS_H

#include "us_calc_run_checks.h"
#include "us_extern.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QMap>
#include <QString>

//! \brief The results of a GMP report as JSON, stored with the report in
//! autoflowGMPReport.results.  The report adds an entry next to each result
//! it prints, from the same values.
//!
//! Numbers keep full precision, except "rmsd" in the "rmsd" section: that is
//! the value as printed, to six significant digits, which is also the value
//! the RMSD check compares with its limit.
class US_UTIL_EXTERN US_ReportResults
{
   public:
      //! \brief Format version; changes only when a field changes meaning.
      static const int     version = 1;

      //! \brief Text the report header carries until the checksum is known.
      static const QString checksum_placeholder;

      //! \brief The report header's checksum line, with \a value as the
      //! checksum.  Every place that writes or replaces the line uses this.
      static QString       checksum_line( const QString& value );

      //! \brief Removes the run fields and every entry.
      void                 clear();

      //! \brief Sets a field of the "run" object.
      void                 set_run( const QString& key, const QJsonValue& value );

      //! \brief Appends an entry to a section, such as "integration".
      void                 add( const QString& section, const QJsonObject& entry );

      //! \brief The entries of a section; empty if it has none.
      QJsonArray           entries( const QString& section ) const;

      //! \brief Compact UTF-8 JSON: "version", "run" and every section that
      //! has entries.  Keys are in sorted order, so the same results always
      //! give the same bytes.
      QByteArray           to_json() const;

      //! \brief Lowercase hex SHA-256 of \a data.
      static QString       sha256( const QByteArray& data );

      //! \brief A number, or null if it is NaN or infinite.
      static QJsonValue    number( double value );

      //! \brief A check entry: its name, unit, measured value, target,
      //! tolerance, rule and result.
      static QJsonObject   check( const QString& name, const QString& unit, const US_Calc::Gmp::RunCheckResult& result );

      //! \brief The rule's name in the JSON, such as "relative_percent".
      static QString       rule_name( US_Calc::ToleranceRule rule );

      //! \brief Cell, channel and wavelength of a triple written as "2A280"
      //! or "2A.280".
      static QJsonObject   triple( const QString& triple );

   private:
      QJsonObject               run_;
      QMap<QString, QJsonArray> sections_;
};

#endif
