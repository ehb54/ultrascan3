//! \file us_gmp_edit_calc.h
//! The GMP automatic edit's calculations and records, shared by us_edit and us_gmp_autoflow.
#ifndef US_GMP_EDIT_CALC_H
#define US_GMP_EDIT_CALC_H

#include "us_dataIO.h"
#include "us_extern.h"

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QXmlStreamReader>

//! \brief The profile-driven edit of a GMP velocity run, without widgets or a database.
class US_UTIL_EXTERN US_GmpEditCalc
{
   public:
      //! Data left of the meniscus by this much is excluded from the range.
      static constexpr double kRangeLeftOffset = 0.03;
      //! The plateau sits this far inside the right end of the range.
      static constexpr double kPlateauOffset   = 0.1;
      //! The start of the meniscus search; the edge of the cell.
      static constexpr double kMeniscusStart   = 5.87;
      //! The start of the search for simulated data.
      static constexpr double kMeniscusStartSimulated = 5.79;
      //! The OD limit of a velocity edit.
      static constexpr double kOdLimit         = 1.8;

      //! The analysis methods the profile enables.
      struct Jobs
      {
            bool    twoDsa    = false; //!< job_2dsa
            bool    twoDsaFm  = false; //!< job_2dsa_fm
            bool    fitmen    = false; //!< job_fitmen or job_fitmen_auto
            bool    fitmenAuto = false; //!< not interactive
            bool    twoDsaIt  = false; //!< job_2dsa_it
            QString twoDsaItNoise;
            bool    twoDsaMc  = false; //!< job_2dsa_mc
            bool    pcsa      = false; //!< p_pcsa job_run
      };

      //! What the analysis profile says about edits and analyses, read up to its p_pcsa section.
      struct Profile
      {
            QMap<QString, QStringList> channelParms;       //!< "2A" -> load_volume, data_end
            QMap<QString, bool>        channelsToAnalyse;  //!< chandesc -> run
            QMap<QString, bool>        channelsAbdeRefs;   //!< "2A" -> abde_reference
            QMap<QString, QString>     tripleToEdit;       //!< chandesc -> wvl_edit
            QMap<QString, QString>     triplesSkipAnalysis; //!< chandesc -> wvl_not_run
            QMap<QString, QStringList> channelScans;       //!< "2A" -> scan_excl_begin, end, nth
            Jobs                       jobs;
      };

      //! The profile's run flags: "1" or "T".
      static bool    flag( const QString& value );

      //! Reads \p xml into \p profile, adding to what it holds. False on an XML error.
      static bool    readProfile( QXmlStreamReader& xml, Profile& profile );

      //! The channel key of a triple ("2 / A / 280" -> "2A"); S becomes A for simulated absorbance from disk.
      static QString channelKey( const QString& triple, const QString& dataSource );

      //! The first profile entry whose key the channel key contains, or empty.
      static QStringList channelEntry( const QMap<QString, QStringList>& map, const QString& channel );

      //! The scan exclusion of a channel (begin, end, nth), with an nth of 0 read as 1; {"0","0","1"} when absent.
      static QStringList scanExclusion( const Profile& profile, const QString& channel );

      //! The automatic meniscus: the mean radius of the highest reading between the search start and
      //! a third of the way to \p rangeRight, over the last fifth of the scans.
      static double  findMeniscus( US_DataIO::RawData& data, double rangeRight, double invert, bool simulated );

      //! The values set when the range is complete.
      struct Finish
      {
            double baseline   = 0.0;
            double plateau    = 0.0;
            double baselineOd = 0.0;
      };

      //! The baseline five points into the range, the plateau (kept when positive, otherwise
      //! kPlateauOffset inside the range) and, for one wavelength, the mean of the last scan's
      //! first eleven readings of the range.
      static Finish  finish( US_DataIO::RawData& data, double rangeLeft, double rangeRight, double plateau, bool mwl );

      //! Scans the profile excludes: before \p begin, after count - \p end, and all but every \p nth.
      static QList<int> excludedScans( int count, int begin, int end, int nth );

      //! The values of one triple's automatic edit, in the order the desktop keeps them.
      struct TripleEdit
      {
            QString triple;          //!< "2 / A / 280"
            double  meniscus   = 0.0;
            double  rangeLeft  = 0.0;
            double  rangeRight = 0.0;
            double  plateau    = 0.0;
            double  baseline   = 0.0;
            double  baselineOd = 0.0;
            bool    spikes     = false;
            QStringList scanExclusion; //!< begin, end, nth
            bool    automatic  = true; //!< the meniscus was not changed by a person
      };

      //! The automatic edits of a run's triples in order; \p plateau carries from one triple to the next.
      //! \p dataEnds holds each triple's profile data_end.
      static QList<TripleEdit> automaticEdits( QVector<US_DataIO::RawData>& data, const QStringList& triples,
                                               const QList<double>& dataEnds, const QList<QStringList>& exclusions,
                                               bool simulated, double& plateau );

      //! The values as the desktop's edit profile holds them (QString::number, six significant digits).
      static void asStored( TripleEdit& edit );

      //! Why the values cannot be saved, or empty: the desktop's write checks.
      static QString checkEdit( const TripleEdit& edit );

      //! The parameters of a velocity edit file.
      struct EditFile
      {
            QString    expType = "Velocity";
            QString    runID;
            QString    editGUID;
            QString    rawGUID;
            QString    triple;      //!< "2 / A / 280" or "2.A.280"
            QList<int> excludes;
            double     meniscus   = 0.0;
            double     bottom     = 0.0;
            double     rangeLeft  = 0.0;
            double     rangeRight = 0.0;
            double     plateau    = 0.0;
            double     baseline   = 0.0;
            double     odLimit    = kOdLimit;
            bool       removeSpikes = false;
            bool       invert       = false;
            bool       floating     = false;
            bool       operations   = false; //!< write <operations> even when nothing goes in it
      };

      //! The edit XML us_edit writes for an automatic velocity edit of single-wavelength data.
      static QByteArray editXml( const EditFile& file );

      //! The edit file name: runID.label.type.cell.channel.wavelength.xml from the triple's auc file name.
      static QString editFileName( const QString& aucFileName, const QString& editLabel );

      //! The edit label: the UTC time as yyMMddhhmm and the triple's index.
      static QString editLabel( const QString& utcStamp, int tripleIndex );

      //! {"to_process":[...]} for an analysis request; 2DSA_FM only at \p fmStage.
      static QString analysisJson( const Jobs& jobs, bool fmStage );

      //! One analysis request the edit save creates.
      struct Request
      {
            QString triple;      //!< "2.A.280" or "2.A.Interference"
            QString json;        //!< to_process
            bool    stages = false; //!< also a stages record
      };

      //! The requests for \p triples ("2.A.280"), as write_auto chooses them.
      static QList<Request> analysisRequests( const QStringList& triples, const QString& dataType, const Profile& profile,
                                              const QString& dataSource );

      //! The person a status record names.
      struct Person
      {
            int     id = 0;
            QString fname;
            QString lname;
            QString email;
            int     level = 0;
      };

      //! The edit status JSON: the person, the comment and each triple's meniscus method.
      static QString editStatusJson( const Person& person, const QString& comment, const QMap<QString, bool>& automatic,
                                     const QMap<QString, QString>& manualComments );
};

#endif
