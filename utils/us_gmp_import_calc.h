//! \file us_gmp_import_calc.h
//! The GMP import's protocol reading, reference processing and records, shared by US_ConvertGui and us_gmp_autoflow.
#ifndef US_GMP_IMPORT_CALC_H
#define US_GMP_IMPORT_CALC_H

#include "us_dataIO.h"
#include "us_extern.h"
#include "us_gmp_edit_calc.h"
#include "us_simparms.h"

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QXmlStreamReader>

//! \brief The nonvisual steps of the automatic GMP import of one optics type.
class US_UTIL_EXTERN US_GmpImportCalc
{
   public:
      //! The automatic reference: the air region above the meniscus.
      static constexpr double kReferenceCenter    = 5.87;
      //! Half the width of the reference region.
      static constexpr double kReferenceHalfWidth = 0.01;

      struct ChanOptics
      {
            QString channel;
            QString data_type; //!< RI, IP, combined or none
      };

      struct ProtocolOptics
      {
            QVector<ChanOptics> chopts;
      };

      struct ChanSolu
      {
            QString channel;    //!< Channel name ("2 / A")
            QString solution;   //!< Solution name
            QString sol_id;     //!< Solution Id/GUID
            QString ch_comment; //!< Channel protocol comment
      };

      struct ProtocolSolutions
      {
            QVector<ChanSolu> chsols;
      };

      struct Cell
      {
            int     cell = 0;
            QString centerpiece;
            QString windows;
            QString cbalance;
      };

      struct ProtocolCells
      {
            int           ncell = 0;
            int           nused = 0;
            QVector<Cell> cells_used;
      };

      struct ProtocolRotor
      {
            QString laboratory;
            QString rotor;
            QString calibration;
            QString exptype;
            QString operatorname;
            QString instrumentname;
            QString labGUID;
            QString rotGUID;
            QString calGUID;
            QString absGUID;
            int     labID  = 0;
            int     rotID  = 0;
            int     calID  = 0;
            int     absID  = 0;
            int     operID = 0;
            int     instID = 0;
      };

      //! The parts of a run protocol the import reads.
      struct ProtocolInfo
      {
            QString           investigator;
            QString           runname;
            QString           protname;
            QString           protGUID;
            QString           project;
            QString           optimahost;
            int               projectID   = 0;
            double            temperature = 0.0;
            double            temeq_delay = 0.0;

            ProtocolRotor     ProtRotor;
            ProtocolCells     ProtCells;
            ProtocolSolutions ProtSolutions;
            ProtocolOptics    ProtOptics;
      };

      //! Reads the protocol XML as the desktop import does.
      static void readProtocol( const QString& xml, ProtocolInfo& info );
      static bool readRotor( QXmlStreamReader& xmli, ProtocolInfo& info );
      static bool readCells( QXmlStreamReader& xmli, ProtocolInfo& info );
      static bool readSolutions( QXmlStreamReader& xmli, ProtocolInfo& info );
      static bool readOptics( QXmlStreamReader& xmli, ProtocolInfo& info );

      //! The index of the protocol solution whose channel starts with the channel of \p name; 0 when none does.
      static int  solutionIndex( const ProtocolInfo& info, const QString& name );

      //! The channels per used cell the solutions imply; 2 for a disk run with more solutions than cells.
      static int  holesPerCell( const ProtocolInfo& info, bool diskRun );

      //! What a triple takes from the protocol when each channel has one triple.
      struct TripleProtocol
      {
            int     solutionID = 0;
            QString comment;         //!< the channel's protocol comment
            QString centerpieceName; //!< the cell's centerpiece; empty when the cell has none
      };

      //! The solution, comment and centerpiece of triple \p index of \p triples.
      static TripleProtocol  tripleProtocol( const ProtocolInfo& info, const QStringList& triples, int index, int holes );

      //! The reference intensity per scan: the mean reading between \p start and \p end of the reference
      //! triple (1.0 where none is positive), with runs of excluded scans set to the mean of their neighbours.
      static QVector<double> referenceProfile( US_DataIO::RawData& reference,
                                               double              start,
                                               double              end,
                                               const QList<int>&   excludes );

      //! Converts intensity to pseudo-absorbance, log10( reference / reading ), readings below 1 read as 1.
      static void            applyPseudoAbsorbance( const QVector<US_DataIO::RawData*>& data, const QVector<double>& profile );

      //! The intensity record of single-wavelength data: { "Intensity": "<mean of the profile>"}.
      static QString         intensityJson( const QVector<double>& profile );

      //! The import status record of one optics type.
      static QString         importStatusJson( const US_GmpEditCalc::Person&     person,
                                               bool                              automaticReference,
                                               const QString&                    comment,
                                               const QMap<QString, QString>&     dropped,
                                               const QMap<QString, QStringList>& droppedItems,
                                               const QStringList&                scanDifferences );

      //! The run's mean temperature and its distinct speeds, rounded to \p speedResolution, ascending.
      static void            runStatistics( const QVector<US_DataIO::RawData>& data,
                                            double                             speedResolution,
                                            QString&                           runTemp,
                                            QList<double>&                     rpms );

      //! "2 / A / 280" for a single-wavelength triple.
      static QString         tripleName( const US_DataIO::RawData& data );

      //! The speed steps of a new import, from its scans, and the time state written from them to \p tmstPath:
      //! the importer finds an input time state only after this. Returns the number of speed steps.
      static int             computedTimeState( QVector<US_DataIO::RawData>&                    data,
                                                US_SimulationParameters&                        simparams,
                                                QVector<US_SimulationParameters::SpeedProfile>& speedsteps,
                                                const QString&                                  tmstPath );

      //! The importer's prepareTimeState: the speed steps of the time state \p existing when it has what the import
      //! needs (\p rawScans speed records, RawSpeed and enough times), otherwise computedTimeState into \p computedPath.
      //! \p simparams keeps its speed steps between calls, as the importer's does from one optics type to the next.
      //! Returns the number of speed steps, and in \p used the time state they came from.
      static int             prepareTimeState( QVector<US_DataIO::RawData>&                    data,
                                               US_SimulationParameters&                        simparams,
                                               QVector<US_SimulationParameters::SpeedProfile>& speedsteps,
                                               const QString&                                  existing,
                                               int                                             rawScans,
                                               const QString&                                  computedPath,
                                               QString&                                        used );
};

#endif
