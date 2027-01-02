//! \file us_mpi_testdata.cpp
//! \brief Writes synthetic sedimentation velocity datasets for the
//!        us_mpi_analysis regression tests.
//!
//! The data are simulated with the same simulation-parameter setup that
//! us_mpi_analysis uses for a dataset (initFromData, rotor stretch, bottom,
//! generated 1-second timestate), so the analysis can fit them closely.
//! Files are written with US_DataIO and US_Model; noise comes from the seeded
//! US_Math2 generator that us_mpi_analysis uses for Monte Carlo data.
//!
//! Usage:
//!   us_mpi_testdata data   <outdir> <runID> <cell> <seed> <scale> [options]
//!   us_mpi_testdata cgrid  <outdir> <filename>
//!   us_mpi_testdata dmga   <outdir> <filename>
//!
//! "data" writes <runID>.RI.<cell>.A.260.auc and the edit file
//! <runID>.e1.RI.<cell>.A.260.xml.  "cgrid" writes a custom-grid model file.
//! "dmga" writes a DMGA constraints model for the three simulated species;
//! the concentrations float from 0.05 to 0.8, or with [loading] within 30 %
//! of the sample's OD at that <scale>.
//! Options of "data":  scans=<n> (default 30), interval=<s> (seconds between
//! scans, default 240), nobottom (an edit file
//! without <bottom>, as older edit files lack the element; us_edit always
//! writes it, with radius 0 when it has none), tmst (also the 1-second
//! timestate file set <runID>.time_state.tmst/.xml the data were simulated
//! with), noise=<sigma> (default 0.004), species=<s>:<f/f0>:<c>[,...]
//! (s in Svedberg at 20,W; replaces the default three-species sample, before
//! <scale> is applied), cosed (a co-sedimenting CsCl buffer, simulated with
//! US_LammAstfvm on the ASTFVM moving mesh), salt=<M> (its CsCl
//! concentration, default 1), codiff (a band-forming run with
//! a CsCl lower layer which only diffuses) and temp=<first>:<last> (scan
//! temperatures ramped linearly; default 20 degrees C).

#include <QtCore>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "us_astfem_math.h"
#include "us_astfem_rsa.h"
#include "us_buffer.h"
#include "us_dataIO.h"
#include "us_dmga_constr.h"
#include "us_lamm_astfvm.h"
#include "us_math2.h"
#include "us_model.h"
#include "us_simparms.h"
#include "us_util.h"

namespace
{
// Experiment and sample constants shared with the job files written by
// us_mpi_regression.py.  Keep both in sync.
const double kRpm        = 60000.0;
const double kAccelRate  = 400.0; // rpm per second
const double kMeniscus   = 5.90;
const double kCpBottom   = 7.20;
const double kStretch0   = 0.0;
const double kStretch1   = 1.0e-12;
const double kDensity    = 0.998234;
const double kViscosity  = 1.001940;
const double kVbar20     = 0.72;
const double kNoiseSigma = 0.004;
const int    kScans      = 30; // Default scan count
const double kRadiusLo   = 5.95;
const double kRadiusHi   = 7.15;
const double kRadiusStep = 0.006;
const double kBandVolume = 0.015; // mL, of "codiff" data

QString      raw_guid( int cell, uint64_t seed )
{
   return QString( "00000000-0000-4000-8000-%1" ).arg( seed * 100 + cell, 12, 10, QChar( '0' ) );
}

US_DataIO::RawData skeleton( const QString& runID, int cell, uint64_t seed, int scans, double interval )
{
   US_DataIO::RawData raw;
   memcpy( raw.type, "RI", 2 );
   raw.cell        = cell;
   raw.channel     = 'A';
   raw.description = "us_mpi_analysis regression data " + runID;

   // Fixed GUID per dataset so the files do not change between runs
   US_Util::uuid_parse( raw_guid( cell, seed ), (uchar*) raw.rawGUID );

   int npoints = qRound( ( kRadiusHi - kRadiusLo ) / kRadiusStep ) + 1;
   for ( int rr = 0; rr < npoints; rr++ )
   {
      raw.xvalues << kRadiusLo + rr * kRadiusStep;
   }

   // Linear acceleration to kRpm: omega^2 t integrates to w^2 (t - 2/3 t_acc)
   double omega = kRpm * M_PI / 30.0;
   double t_acc = kRpm / kAccelRate;
   for ( int ss = 0; ss < scans; ss++ )
   {
      US_DataIO::Scan scan;
      scan.temperature = 20.0;
      scan.rpm         = kRpm;
      scan.seconds     = 600.0 + interval * ss;
      scan.omega2t     = omega * omega * ( scan.seconds - 2.0 * t_acc / 3.0 );
      scan.wavelength  = 260.0;
      scan.plateau     = 0.0;
      scan.delta_r     = kRadiusStep;
      scan.nz_stddev   = false;
      scan.rvalues.fill( 0.0, npoints );
      scan.interpolated = QByteArray( ( npoints + 7 ) / 8, '\0' );
      raw.scanData << scan;
   }

   return raw;
}

// Bottom at the rotor speed, as us_edit writes it (US_SimulationParameters::
//  initFromData: centerpiece bottom stretched by the rotor coefficients)
double stretched_bottom( void )
{
   double stretch[2] = { kStretch0, kStretch1 };
   return US_AstfemMath::calc_bottom( kRpm, kCpBottom, stretch );
}

// Velocity edit: meniscus, stretched bottom (0: no <bottom>), data
//  range 6.0-7.1 cm, plateau and baseline
bool write_edit( const QString& path, const QString& runID, const US_DataIO::RawData& raw, int cell, double bottom )
{
   US_DataIO::EditValues ev;
   ev.expType    = "Velocity";
   ev.runID      = runID;
   ev.cell       = QString::number( cell );
   ev.channel    = "A";
   ev.wavelength = "260";
   ev.editGUID   = QString( "00000000-0000-4000-8000-0000000000%1" ).arg( 10 + cell );
   ev.dataGUID   = US_Util::uuid_unparse( (uchar*) raw.rawGUID );
   ev.meniscus   = kMeniscus;
   ev.bottom     = bottom;
   ev.rangeLeft  = 6.0;
   ev.rangeRight = 7.1;
   ev.plateau    = 7.0;
   ev.baseline   = 7.12;
   ev.ODlimit    = 1.5;

   if ( US_DataIO::writeEdits( path, ev ) != US_DataIO::OK )
   {
      return false;
   }

   if ( bottom > 0.0 )
   {
      return true;
   }

   // writeEdits always writes <bottom>; drop it
   QFile ff( path );
   if ( !ff.open( QIODevice::ReadOnly | QIODevice::Text ) )
   {
      return false;
   }
   QString xml = QString::fromUtf8( ff.readAll() );
   ff.close();

   int nbot = xml.count( "<bottom " );
   xml.remove( QRegularExpression( "\\s*<bottom [^>]*/>" ) );

   if ( nbot != 1 || !ff.open( QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text ) )
   {
      return false;
   }
   ff.write( xml.toUtf8() );
   ff.close();
   return ff.error() == QFileDevice::NoError;
}

struct Species
{
      double s; // Svedberg, 20,W
      double ff0;
      double c;
};

// Three species spanning the 2DSA grid used by the regression jobs
const QVector<Species> kSample = { { 2.5, 1.25, 0.25 }, { 4.5, 1.6, 0.40 }, { 7.0, 2.1, 0.30 } };

// Parse "s:f/f0:c,s:f/f0:c,..."
bool                   parse_species( const QString& spec, QVector<Species>& species )
{
   species.clear();
   for ( const QString& item : spec.split( ',', Qt::SkipEmptyParts ) )
   {
      QStringList parts = item.split( ':' );
      bool        ok1, ok2, ok3;
      if ( parts.size() != 3 )
      {
         return false;
      }
      Species sp = { parts[0].toDouble( &ok1 ), parts[1].toDouble( &ok2 ), parts[2].toDouble( &ok3 ) };
      if ( !ok1 || !ok2 || !ok3 || sp.s <= 0.0 || sp.ff0 < 1.0 || sp.c < 0.0 )
      {
         return false;
      }
      species << sp;
   }
   return !species.isEmpty();
}

US_Model sample_model( const QVector<Species>& species, double scale )
{
   US_Model model;
   for ( const Species& sp : species )
   {
      US_Model::SimulationComponent comp;
      comp.s                    = sp.s * 1.0e-13;
      comp.f_f0                 = sp.ff0;
      comp.vbar20               = kVbar20;
      comp.signal_concentration = sp.c * scale;
      model.components << comp;
   }
   model.update_coefficients();
   return model;
}

// The buffer of "cosed" data:  CsCl which sediments while the sample does.
//  Keep in sync with CSCL in us_mpi_regression.py.
US_Buffer salt_buffer( double conc = 1.0 )
{
   US_CosedComponent salt;
   salt.name            = "CsCl";
   salt.overlaying      = false;
   salt.conc            = conc;    // M
   salt.s_coeff         = 1.2e-13; // s
   salt.d_coeff         = 10.0e-6; // cm^2/s
   salt.vbar            = 0.251;   // cm^3/g
   const double dens[6] = { kDensity, 0.0, 0.12, 0.0, 0.0, 0.0 };
   const double visc[6] = { kViscosity, 0.0, 0.05, 0.0, 0.0, 0.0 };
   std::copy( dens, dens + 6, salt.dens_coeff );
   std::copy( visc, visc + 6, salt.visc_coeff );

   US_Buffer buffer;
   buffer.density         = kDensity;
   buffer.viscosity       = kViscosity;
   buffer.compressibility = 0.0;
   buffer.manual          = false;
   buffer.cosed_component << salt;
   return buffer;
}

// The buffer of "codiff" data:  the CsCl of salt_buffer() as a lower layer
//  which only diffuses (s = 0), so that the layer boundary of a band-forming
//  run spreads as the scan temperatures have it.  Keep in sync with
//  CSCL_CODIFF in us_mpi_regression.py.
US_Buffer codiff_buffer()
{
   US_Buffer buffer                  = salt_buffer();
   buffer.cosed_component[0].s_coeff = 0.0;
   return buffer;
}

int write_data( const QString&          outdir,
                const QString&          runID,
                int                     cell,
                uint64_t                seed,
                double                  scale,
                int                     scans,
                bool                    nobottom,
                bool                    with_tmst,
                const QVector<Species>& species,
                double                  sigma,
                double                  interval,
                bool                    cosed,
                bool                    codiff,
                double                  salt,
                double                  temp_first,
                double                  temp_last )
{
   QString            triple   = QString( "RI.%1.A.260" ).arg( cell );
   QString            aucname  = runID + "." + triple + ".auc";
   QString            editname = runID + ".e1." + triple + ".xml";

   US_DataIO::RawData raw = skeleton( runID, cell, seed, scans, interval );
   for ( int ss = 0; ss < scans; ss++ )
   { // A linear temperature ramp (constant by default)
      raw.scanData[ss].temperature = temp_first + ( temp_last - temp_first ) * ss / std::max( scans - 1, 1 );
   }
   if ( US_DataIO::writeRawData( outdir + "/" + aucname, raw ) != US_DataIO::OK ||
        !write_edit( outdir + "/" + editname, runID, raw, cell, nobottom ? 0.0 : stretched_bottom() ) )
   {
      fprintf( stderr, "cannot write %s\n", qPrintable( aucname ) );
      return 1;
   }

   // Load through the same path us_mpi_analysis uses
   US_DataIO::EditedData edata;
   if ( US_DataIO::loadData( outdir, editname, edata ) != US_DataIO::OK )
   {
      fprintf( stderr, "cannot load %s\n", qPrintable( editname ) );
      return 1;
   }

   US_SimulationParameters simparams;
   simparams.initFromData( NULL, edata, true );
   double stretch[2]         = { kStretch0, kStretch1 };
   simparams.rotorcoeffs[0]  = stretch[0];
   simparams.rotorcoeffs[1]  = stretch[1];
   simparams.bottom_position = kCpBottom;
   // As us_mpi_analysis dataset_bottom():  the edited bottom, else the
   //  stretched centerpiece bottom
   simparams.bottom          = ( edata.bottom > 0.0 ) ? edata.bottom : stretched_bottom();
   simparams.band_forming    = false;

   QTemporaryDir      tmpdir;
   QString            tmst = tmpdir.path() + "/sim.time_state.tmst";
   US_DataIO::RawData tsdat;
   US_AstfemMath::initSimData( tsdat, edata, 0.0 );
   US_AstfemMath::writetimestate( tmst, simparams, tsdat );
   simparams.simSpeedsFromTimeState( tmst );

   if ( with_tmst )
   { // Also write the timestate file set as the LIMS includes it in a job
      QString tmst_out = outdir + "/" + runID + ".time_state.tmst";
      QString xml_in   = QString( tmst ).replace( ".tmst", ".xml" );
      QString xml_out  = QString( tmst_out ).replace( ".tmst", ".xml" );
      QFile::remove( tmst_out );
      QFile::remove( xml_out );
      if ( !QFile::copy( tmst, tmst_out ) || ( QFile::exists( xml_in ) && !QFile::copy( xml_in, xml_out ) ) )
      {
         fprintf( stderr, "cannot write %s\n", qPrintable( tmst_out ) );
         return 1;
      }
   }

   US_Model           model = sample_model( species, scale );
   US_DataIO::RawData simdat;
   US_AstfemMath::initSimData( simdat, edata, 0.0 );

   if ( cosed || codiff )
   { // As US_SolveSim with a co-sedimenting buffer:  ASTFVM takes s and D at
      //  20,W and applies the buffer's density and viscosity itself
      simparams.meshType     = US_SimulationParameters::ASTFVM;
      simparams.gridType     = US_SimulationParameters::MOVING;
      simparams.band_forming = codiff;
      simparams.band_volume  = codiff ? kBandVolume : 0.0;
      simparams.temperature  = edata.average_temperature();

      US_LammAstfvm astfvm( model, simparams );
      astfvm.set_buffer( codiff ? codiff_buffer() : salt_buffer( salt ) );
      if ( astfvm.calculate( simdat ) != 0 )
      {
         fprintf( stderr, "cannot simulate %s\n", qPrintable( aucname ) );
         return 1;
      }
   }
   else
   {
      // Convert the 20,W model to experimental space as US_SolveSim does
      US_Math2::SolutionData sd;
      sd.density   = kDensity;
      sd.viscosity = kViscosity;
      sd.manual    = false;
      sd.vbar20    = kVbar20;
      sd.vbar      = kVbar20;
      US_Math2::data_correction( 20.0, sd );

      for ( int ii = 0; ii < model.components.size(); ii++ )
      {
         model.components[ii].s /= sd.s20w_correction;
         model.components[ii].D /= sd.D20w_correction;
      }

      US_Astfem_RSA astfem( model, simparams );
      astfem.calculate( simdat );
   }

   // Copy simulation plus noise into the raw radial grid
   int offset = US_DataIO::index( raw.xvalues, edata.xvalues[0] );
   US_Math2::randomize( (uint) seed );
   for ( int ss = 0; ss < raw.scanCount(); ss++ )
   {
      for ( int rr = 0; rr < raw.pointCount(); rr++ )
      {
         int    er                    = rr - offset;
         double value                 = ( er >= 0 && er < simdat.pointCount() ) ? simdat.value( ss, er ) : 0.0;
         raw.scanData[ss].rvalues[rr] = value + US_Math2::box_muller( 0.0, sigma );
      }
   }

   if ( US_DataIO::writeRawData( outdir + "/" + aucname, raw ) != US_DataIO::OK )
   {
      fprintf( stderr, "cannot rewrite %s\n", qPrintable( aucname ) );
      return 1;
   }

   double vmax = 0.0;
   for ( int rr = 0; rr < simdat.pointCount(); rr++ )
   {
      vmax = qMax( vmax, simdat.value( 0, rr ) );
   }
   printf( "%s %s  first-scan max %.4f  last-scan mid %.4f\n",
           qPrintable( aucname ),
           qPrintable( editname ),
           vmax,
           simdat.value( simdat.scanCount() - 1, simdat.pointCount() / 2 ) );
   return 0;
}

int write_custom_grid( const QString& outdir, const QString& filename )
{
   // A small s/vbar custom grid with fixed f/f0, split into 4 subgrids
   US_Model model;
   model.description = "regression custom grid";
   model.modelGUID   = "00000000-0000-4000-8000-00000000c9d0";
   model.analysis    = US_Model::CUSTOMGRID;
   model.subGrids    = 4;

   for ( int ii = 0; ii < 24; ii++ )
   {
      for ( int jj = 0; jj < 5; jj++ )
      {
         US_Model::SimulationComponent comp;
         comp.s                    = ( 1.5 + ii * 0.3 ) * 1.0e-13;
         comp.vbar20               = 0.70 + jj * 0.01;
         comp.f_f0                 = 1.6;
         comp.signal_concentration = 0.0;
         model.components << comp;
      }
   }
   model.update_coefficients();

   if ( model.write( outdir + "/" + filename ) != 0 )
   {
      fprintf( stderr, "cannot write %s\n", qPrintable( filename ) );
      return 1;
   }
   printf( "%s\n", qPrintable( filename ) );
   return 0;
}
int write_dmga_constraints( const QString& outdir, const QString& filename, double loading )
{
   // s and f/f0 float in a range around each simulated species, vbar is
   //  fixed, the concentration floats
   typedef US_dmGA_Constraints C;
   US_Model                    bmodel = sample_model( kSample, 1.0 );
   C                           constraints;
   constraints.load_base_model( &bmodel );

   QVector<C::Constraint> cnsv;
   auto                   add = [&cnsv]( C::AttribType atype, int mcompx, double low, double high, bool floats )
   {
      C::Constraint cns;
      cns.atype  = atype;
      cns.mcompx = mcompx;
      cns.low    = low;
      cns.high   = floats ? high : low;
      cns.floats = floats;
      cns.logscl = false;
      cnsv << cns;
   };

   for ( int ii = 0; ii < bmodel.components.size(); ii++ )
   {
      const US_Model::SimulationComponent& sc = bmodel.components[ii];
      add( C::ATYPE_S, ii, sc.s * 0.85, sc.s * 1.15, true );
      add( C::ATYPE_FF0, ii, sc.f_f0 * 0.85, sc.f_f0 * 1.15, true );
      add( C::ATYPE_VBAR, ii, sc.vbar20, sc.vbar20, false );
      if ( loading > 0.0 )
      { // Within 30 % of the sample's OD at this loading
         const double conc = sc.signal_concentration * loading;
         add( C::ATYPE_CONC, ii, conc * 0.7, conc * 1.3, true );
      }
      else
      {
         add( C::ATYPE_CONC, ii, 0.05, 0.8, true );
      }
   }
   constraints.load_constraints( cnsv );

   US_Model cmodel;
   if ( !constraints.get_constr_model( &cmodel ) )
   {
      fprintf( stderr, "cannot build constraints model\n" );
      return 1;
   }
   cmodel.description = "regression dmga constraints";
   cmodel.modelGUID   = "00000000-0000-4000-8000-00000000d6a0";

   if ( cmodel.write( outdir + "/" + filename ) != 0 )
   {
      fprintf( stderr, "cannot write %s\n", qPrintable( filename ) );
      return 1;
   }
   printf( "%s\n", qPrintable( filename ) );
   return 0;
}
} // namespace

int main( int argc, char* argv[] )
{
   QCoreApplication app( argc, argv );
   QStringList      args = app.arguments();

   if ( args.size() >= 7 && args[1] == "data" )
   {
      int              scans     = kScans;
      bool             nobottom  = false;
      bool             with_tmst = false;
      bool             cosed     = false;
      bool             codiff    = false;
      double           salt      = 1.0;
      double           temps[2]  = { 20.0, 20.0 };
      bool             argsok    = true;
      double           sigma     = kNoiseSigma;
      QVector<Species> species   = kSample;
      double           interval  = 240.0;

      for ( int ii = 7; ii < args.size(); ii++ )
      {
         if ( args[ii].startsWith( "scans=" ) )
         {
            scans  = args[ii].mid( 6 ).toInt( &argsok );
            argsok = argsok && scans > 0;
         }
         else if ( args[ii].startsWith( "interval=" ) )
         {
            interval = args[ii].mid( 9 ).toDouble( &argsok );
            argsok   = argsok && interval > 0.0;
         }
         else if ( args[ii] == "nobottom" )
         {
            nobottom = true;
         }
         else if ( args[ii] == "tmst" )
         {
            with_tmst = true;
         }
         else if ( args[ii] == "cosed" )
         {
            cosed = true;
         }
         else if ( args[ii].startsWith( "salt=" ) )
         {
            salt = args[ii].mid( 5 ).toDouble( &argsok );
         }
         else if ( args[ii] == "codiff" )
         {
            codiff = true;
         }
         else if ( args[ii].startsWith( "temp=" ) )
         {
            const QStringList range = args[ii].mid( 5 ).split( ':' );
            argsok                  = range.size() == 2;
            for ( int kk = 0; kk < 2 && argsok; kk++ )
            {
               temps[kk] = range[kk].toDouble( &argsok );
            }
         }
         else if ( args[ii].startsWith( "noise=" ) )
         {
            sigma  = args[ii].mid( 6 ).toDouble( &argsok );
            argsok = argsok && sigma >= 0.0;
         }
         else if ( args[ii].startsWith( "species=" ) )
         {
            argsok = parse_species( args[ii].mid( 8 ), species );
         }
         else
         {
            argsok = false;
         }

         if ( !argsok )
         {
            fprintf( stderr, "invalid option %s\n", qPrintable( args[ii] ) );
            return 2;
         }
      }

      return write_data( args[2],
                         args[3],
                         args[4].toInt(),
                         args[5].toULongLong(),
                         args[6].toDouble(),
                         scans,
                         nobottom,
                         with_tmst,
                         species,
                         sigma,
                         interval,
                         cosed,
                         codiff,
                         salt,
                         temps[0],
                         temps[1] );
   }

   if ( args.size() == 4 && args[1] == "cgrid" )
   {
      return write_custom_grid( args[2], args[3] );
   }

   if ( ( args.size() == 4 || args.size() == 5 ) && args[1] == "dmga" )
   {
      return write_dmga_constraints( args[2], args[3], args.size() == 5 ? args[4].toDouble() : 0.0 );
   }

   fprintf( stderr,
            "usage: %s data <outdir> <runID> <cell> <seed> <scale> [scans=<n>] [interval=<s>] [nobottom] [tmst]\n"
            "                [noise=<sigma>] [species=<s>:<f/f0>:<c>[,...]] [cosed]\n"
            "                [salt=<M>] [codiff] [temp=<first>:<last>]\n"
            "       %s cgrid <outdir> <filename>\n"
            "       %s dmga  <outdir> <filename> [loading]\n",
            argv[0],
            argv[0],
            argv[0] );
   return 2;
}
