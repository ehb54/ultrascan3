#ifndef US_XPN_EXPORT_H
#define US_XPN_EXPORT_H

#include <QMessageBox>
#include <QStringList>
#include <QVector>

struct US_XpnExportResult
{
   int files = 0;
   QStringList errors;
};

// Capture each optical system's errors before the next export resets them.
template <typename Export>
US_XpnExportResult us_xpn_export_optics( const QVector<int>& optics, Export exportData )
{
   US_XpnExportResult result;
   for ( int opticalSystem : optics )
   {
      const US_XpnExportResult current = exportData( opticalSystem );
      result.files += current.files;
      result.errors += current.errors;
   }
   return result;
}

// The .auc files of a further optical system, whose count holds the two time state files again.
inline int us_xpn_auc_files( int files )
{
   return files > 2 ? files - 2 : 0; // No time state is written without an .auc file
}

// The run ID names the folder and the files of an export.
inline bool us_xpn_run_id_given( const QString& runID )
{
   return !runID.isEmpty();
}

// The overwrite warning offers Ok and Cancel; only Ok continues the export.
inline bool us_xpn_overwrite_confirmed( int answer )
{
   return answer == QMessageBox::Ok;
}

#endif
