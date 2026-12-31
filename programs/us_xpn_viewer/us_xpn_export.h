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

// A completed run has no reload timer left to retry the export.
template <typename Attempt, typename Retry, typename ReturnToManager>
bool us_xpn_retry_export( Attempt attempt, Retry retry, ReturnToManager returnToManager )
{
   for ( ;; )
   {
      QString error;
      if ( attempt( error ) )
      {
         return true;
      }
      if ( !retry( error ) )
      {
         returnToManager();
         return false;
      }
   }
}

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

// The .auc files of a further optical system, whose time state files are not counted again.
inline int us_xpn_auc_files( int datasets, int failed )
{
   return datasets > failed ? datasets - failed : 0; // Each dataset is written or gives one error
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
