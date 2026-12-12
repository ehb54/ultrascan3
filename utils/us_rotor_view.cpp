//! \file us_rotor_view.cpp
#include "us_rotor_view.h"
#include "us_rotor.h"

const char* const US_RotorView::coeff1Units  = "cm/rpm";
const char* const US_RotorView::coeff2Units  = "cm/rpm^2";
const char* const US_RotorView::omega2tUnits = "rad^2/s";

namespace
{
// The placeholder marker written for a new rotor, as replaceDummyDB looks for it.
bool isDummyCalibration( const US_Rotor::RotorCalibration& rc )
{
   return rc.report.contains( "This is a dummy calibration --- please replace." ) &&
          rc.label.contains( "Dummy Calibration" );
}

US_RotorView::Result failure( US_RotorView::Status status, const QString& message )
{
   US_RotorView::Result result;
   result.status  = status;
   result.message = message;
   return result;
}
}

// Same conditions as check_user: userlevel 2 or higher, activated and enabled.
bool US_RotorView::mayView( const Actor& actor )
{
   return !actor.personGUID.trimmed().isEmpty() && actor.userLevel >= 2 && actor.activated && actor.accountEnabled;
}

US_RotorView::Result US_RotorView::read( IUS_DB2* db, const Actor& actor, int labID, bool withCalibrations )
{
   if ( !mayView( actor ) )
   {
      return failure( Denied, "Not permitted" );
   }
   if ( db == nullptr )
   {
      return failure( ConnectionFailed, "No database connection" );
   }

   // Lab list, as the window lists them
   QStringList labQuery( "get_lab_names" );
   db->query( labQuery );
   const int listStatus = db->lastErrno();
   if ( listStatus != IUS_DB2::OK && listStatus != IUS_DB2::NOROWS )
   {
      return failure( ReadFailed, "The lab list could not be read" );
   }
   QStringList labIDs;
   while ( listStatus == IUS_DB2::OK && db->next() )
   {
      labIDs << db->value( 0 ).toString();
   }
   if ( labID > 0 )
   {
      if ( !labIDs.contains( QString::number( labID ) ) )
      {
         return failure( NotFound, "Lab not found" );
      }
      labIDs = QStringList( QString::number( labID ) );
   }

   Result result;
   for ( const QString& id : labIDs )
   {
      US_Rotor::Lab source;
      if ( source.readDB( id.toInt(), db ) != US_Rotor::ROTOR_OK )
      {
         return failure( ReadFailed, "A lab could not be read" );
      }
      Lab lab;
      lab.ID       = source.ID;
      lab.GUID     = source.GUID;
      lab.name     = source.name;
      lab.building = source.building;
      lab.room     = source.room;

      QVector<US_Rotor::Rotor> rotors;
      const US_Rotor::Status   rotorStatus = US_Rotor::readRotorsFromDB( rotors, lab.ID, db );
      if ( rotorStatus != US_Rotor::ROTOR_OK && rotorStatus != US_Rotor::NOT_FOUND )
      {
         return failure( ReadFailed, "The rotors of a lab could not be read" );
      }

      for ( const US_Rotor::Rotor& r : rotors )
      {
         Rotor rotor;
         rotor.ID                = r.ID;
         rotor.GUID              = r.GUID;
         rotor.name              = r.name;
         rotor.serialNumber      = r.serialNumber;
         rotor.abstractRotorID   = r.abstractRotorID;
         rotor.abstractRotorGUID = r.abstractRotorGUID;
         rotor.labID             = r.labID;

         if ( withCalibrations )
         {
            const CalibrationResult read = readCalibrations( db, actor, r.ID );
            if ( read.status != Ok )
            {
               return failure( ReadFailed, "The calibrations of a rotor could not be read" );
            }
            rotor.calibrations = read.calibrations;
            for ( const Calibration& c : rotor.calibrations )
            {
               if ( c.isDummy )
               {
                  rotor.dependencies.dummyCalibrationCount++;
               }
            }
            rotor.dependencies.calibrationCount = rotor.calibrations.size();
         }
         else
         {
            rotor.dependencies.calibrationCount      = -1;  // not read
            rotor.dependencies.dummyCalibrationCount = -1;
         }
         lab.rotors << rotor;
      }
      result.labs << lab;
   }

   result.status = Ok;
   return result;
}

US_RotorView::CalibrationResult US_RotorView::readCalibrations( IUS_DB2* db, const Actor& actor, int rotorID )
{
   CalibrationResult result;
   if ( !mayView( actor ) )
   {
      result.status  = Denied;
      result.message = "Not permitted";
      return result;
   }
   if ( db == nullptr )
   {
      result.status  = ConnectionFailed;
      result.message = "No database connection";
      return result;
   }

   QVector<US_Rotor::RotorCalibration> found;
   const US_Rotor::Status              status = US_Rotor::readCalibrationProfilesDB( found, rotorID, db );
   if ( status != US_Rotor::ROTOR_OK && status != US_Rotor::NOT_FOUND )
   {
      result.message = "The calibrations of a rotor could not be read";
      return result;
   }
   for ( const US_Rotor::RotorCalibration& c : found )
   {
      Calibration calibration;
      calibration.ID                      = c.ID;
      calibration.GUID                    = c.GUID;
      calibration.label                   = c.label;
      calibration.dateUpdated             = c.lastUpdated;
      calibration.coeff1                  = c.coeff1;
      calibration.coeff2                  = c.coeff2;
      calibration.omega2t                 = c.omega2t;
      calibration.calibrationExperimentID = c.calibrationExperimentID;
      calibration.report                  = c.report;
      calibration.isDummy                 = isDummyCalibration( c );
      result.calibrations << calibration;
   }
   result.status = Ok;
   return result;
}
