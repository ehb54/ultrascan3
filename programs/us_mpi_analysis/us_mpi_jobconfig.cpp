//! \file us_mpi_jobconfig.cpp
#include "us_mpi_jobconfig.h"
#include "us_math2.h"
#include "us_util.h"

#include <cmath>
#include <limits>

namespace
{
double value_attr( const QXmlStreamAttributes& attr, const char* name )
{
   return attr.value( name ).toString().toDouble();
}

bool flag_attr( const QXmlStreamAttributes& attr, const char* name )
{
   const QString s = attr.value( name ).toString().trimmed();
   return US_Util::bool_flag( s ) || s.toInt() != 0 || s.compare( QLatin1String( "true" ), Qt::CaseInsensitive ) == 0;
}

// Round to 7 digits of the larger magnitude, to forestall round-off
//  problems.  Limits may be zero or negative (flotation s).
double rounded( double value, double vmin, double vmax )
{
   const double vmag = qMax( qAbs( vmin ), qAbs( vmax ) );
   const double vinc = ( vmag > 0.0 ) ? pow( 10.0, qFloor( log10( vmag ) ) - 6 ) : 1.0;
   return qRound64( value / vinc ) * vinc;
}
} // namespace

US_MPI_JobConfig US_MPI_JobConfig::fromFile( const QString& path )
{
   QFile file( path );

   if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
   {
      US_MPI_JobConfig config;
      config.errors << "Cannot open file " + path;
      return config;
   }

   return fromXml( file, path );
}

US_MPI_JobConfig US_MPI_JobConfig::fromXml( QIODevice& device, const QString& source )
{
   US_MPI_JobConfig config;
   QXmlStreamReader xml( &device );

   while ( !xml.atEnd() )
   {
      xml.readNext();

      if ( !xml.isStartElement() )
      {
         continue;
      }

      if ( xml.name() == QLatin1String( "US_JobSubmit" ) )
      {
         config.method = xml.attributes().value( "method" ).toString();
      }

      else if ( xml.name() == QLatin1String( "job" ) )
      {
         config.read_job( xml );
      }

      else if ( xml.name() == QLatin1String( "dataset" ) )
      {
         DatasetSpec spec;
         config.read_dataset( xml, spec );
         config.datasets << spec;
      }
   }

   if ( xml.hasError() )
   {
      config.errors << QString( "XML error in %1, line %2 column %3: %4" )
                          .arg( source )
                          .arg( xml.lineNumber() )
                          .arg( xml.columnNumber() )
                          .arg( xml.errorString() );
   }

   config.read_parameters();
   return config;
}

void US_MPI_JobConfig::read_parameters( void )
{
   const QMap<QString, QString>& p       = parameters;
   auto                          integer = [&p]( const char* key ) { return p.value( key ).toInt(); };
   auto                          number  = [&p]( const char* key ) { return p.value( key ).toDouble(); };
   auto                          given   = [&p]( const char* key )
   {
      Optional<double> value;
      if ( p.contains( key ) )
      {
         value = p.value( key ).toDouble();
      }
      return value;
   };
   // A default applies only if the parameter is not given at all
   auto        integer_or = [&p]( const char* key, int other ) { return p.contains( key ) ? p.value( key ).toInt() : other; };

   Parameters& pp      = params;
   pp.mc_iterations    = integer( "mc_iterations" );
   pp.max_iterations   = integer( "max_iterations" );
   pp.gfit_iterations  = integer( "gfit_iterations" );
   pp.montecarlo_value = integer( "montecarlo_value" );
   pp.fit_mb_select    = integer( "fit_mb_select" );
   pp.meniscus_range   = number( "meniscus_range" );
   pp.meniscus_points  = integer( "meniscus_points" );
   pp.tinoise_option   = integer( "tinoise_option" );
   pp.rinoise_option   = integer( "rinoise_option" );
   pp.global_fit       = p.value( "global_fit" ) == "1" || p.value( "global_fit" ) == "T";
   pp.seed             = p.value( "seed" ).toUInt();
   pp.req_mgroupcount  = p.value( "req_mgroupcount" );
   pp.z_value          = number( "z_value" );
   pp.solute_type      = p.value( "solute_type" );
   if ( p.contains( "CG_model" ) )
   {
      pp.cg_model = p.value( "CG_model" );
   }
   if ( p.contains( "DC_model" ) )
   {
      pp.dc_model = p.value( "DC_model" );
   }

   Parameters::Grid& grid = pp.grid;
   grid.s_min             = number( "s_min" );
   grid.s_max             = number( "s_max" );
   grid.ff0_min           = number( "ff0_min" );
   grid.ff0_max           = number( "ff0_max" );
   grid.x_min             = number( "x_min" );
   grid.x_max             = number( "x_max" );
   grid.y_min             = number( "y_min" );
   grid.y_max             = number( "y_max" );
   grid.uniform_grid      = integer( "uniform_grid" );
   grid.s_grid_points     = given( "s_grid_points" );
   grid.s_resolution      = given( "s_resolution" );
   grid.ff0_grid_points   = given( "ff0_grid_points" );
   grid.ff0_resolution    = given( "ff0_resolution" );

   Parameters::Ga& ga = pp.ga;
   ga.population      = integer( "population" );
   ga.generations     = integer( "generations" );
   ga.crossover       = integer( "crossover" );
   ga.mutation        = integer( "mutation" );
   ga.plague          = integer( "plague" );
   ga.migration       = integer( "migration" );
   ga.elitism         = integer( "elitism" );
   ga.mutate_sigma    = p.contains( "mutate_sigma" ) ? number( "mutate_sigma" ) : 2.0;
   ga.p_mutate_s      = integer_or( "p_mutate_s", 20 );
   ga.p_mutate_k      = integer_or( "p_mutate_k", 20 );
   ga.p_mutate_sk     = integer_or( "p_mutate_sk", 20 );
   ga.regularization  = number( "regularization" );
   ga.conc_threshold  = number( "conc_threshold" );
   ga.minimize_opt    = integer( "minimize_opt" );
   ga.s_grid          = integer_or( "s_grid", 100 );
   ga.k_grid          = integer_or( "k_grid", 100 );
   ga.p_grid          = integer_or( "p_grid", 100 );
   ga.bucket_fixed    = number( "bucket_fixed" );
   ga.xtype           = p.value( "xtype" );
   ga.ytype           = p.value( "ytype" );
   ga.ztype           = p.value( "ztype" );

   read_ga_debug_parameters();

   Parameters::Pcsa& pcsa = pp.pcsa;
   pcsa.curve_type        = p.value( "curve_type" );
   pcsa.vars_count        = integer( "vars_count" );
   pcsa.curves_points     = integer( "curves_points" );
   pcsa.thr_deltr_ratio   = number( "thr_deltr_ratio" );
   pcsa.tikreg_option     = integer( "tikreg_option" );
   pcsa.tikreg_alpha      = number( "tikreg_alpha" );
}

void US_MPI_JobConfig::read_job( QXmlStreamReader& xml )
{
   bool read_any = false;

   while ( !xml.atEnd() )
   {
      xml.readNext();

      if ( xml.isEndElement() && xml.name() == QLatin1String( "job" ) )
      {
         break;
      }

      read_any = true;

      if ( !xml.isStartElement() )
      {
         continue;
      }

      const QXmlStreamAttributes attr  = xml.attributes();
      const QString              xname = xml.name().toString();

      if ( xname == "cluster" )
      {
         cluster = attr.value( "shortname" ).toString();
      }

      else if ( xname == "name" )
      {
         db_name = attr.value( "value" ).toString();
      }

      else if ( xname == "udp" )
      {
         udp_server          = attr.value( "server" ).toString();
         const QString sport = attr.value( "port" ).toString();
         bool          ok    = false;
         const int     port  = sport.toInt( &ok );
         if ( ok && port > 0 && port <= 65535 )
         {
            udp_port = (quint16) port;
         }
         else
         { // Only the status messages need the port:  run without them
            udp_port = 0;
            if ( !sport.isEmpty() )
            {
               warnings << "Invalid udp port \"" + sport + "\": no status messages are sent";
            }
         }
      }

      else if ( xname == "global_fit" )
      {
         parameters[xname] = attr.value( "value" ).toString();
      }

      else if ( xname == "datasetCount" )
      {
         bool      ok;
         const int count = attr.value( "value" ).toString().toInt( &ok );
         if ( ok )
         {
            dataset_count = count;
         }
         else
         {
            errors << "Invalid datasetCount \"" + attr.value( "value" ).toString() + "\"";
         }
      }

      else if ( xname == "request" )
      {
         request_id   = QString::asprintf( "%06d", attr.value( "id" ).toString().toInt() );
         request_guid = attr.value( "guid" ).toString();
      }

      else if ( xname == "jobParameters" )
      {
         read_job_parameters( xml );
      }
   }

   // An empty job element leaves z_value unset, as before
   if ( read_any && !parameters.contains( "z_value" ) )
   {
      parameters["z_value"] = "0.0";
   }
}

void US_MPI_JobConfig::read_job_parameters( QXmlStreamReader& xml )
{
   QString ytype; // Set by bucket_fixed or by the first bucket

   while ( !xml.atEnd() )
   {
      xml.readNext();
      QString name = xml.name().toString();

      if ( xml.isEndElement() && name == "jobParameters" )
      {
         break;
      }

      if ( !xml.isStartElement() )
      {
         continue;
      }

      const QXmlStreamAttributes attr = xml.attributes();

      if ( name == "bucket" )
      {
         read_bucket( attr, ytype );
      }

      else if ( name == "CG_model" || name == "DC_model" )
      {
         parameters[name] = attr.value( "filename" ).toString();
      }

      else if ( name == "bucket_fixed" )
      {
         parameters[name]    = attr.value( "value" ).toString();
         parameters["xtype"] = attr.value( "xtype" ).toString();
         parameters["ytype"] = attr.value( "ytype" ).toString();
         parameters["ztype"] = attr.value( "fixedtype" ).toString();
         ytype               = parameters.value( "ytype" );
      }

      else if ( name.startsWith( "s_m" ) || name.startsWith( "ff0_m" ) )
      { // Also stored as the generic x/y limit
         const QString svalu = attr.value( "value" ).toString();
         parameters[name]    = svalu;
         name.replace( "s_m", "x_m" );
         name.replace( "ff0_m", "y_m" );
         parameters[name] = svalu;
      }

      else
      {
         parameters[name] = attr.value( "value" ).toString();
      }
   }
}

void US_MPI_JobConfig::read_bucket( const QXmlStreamAttributes& attr, QString& ytype )
{
   // x/y limits; without x_max, s and f/f0 (or vbar) limits
   QString xmin_name = "x_min";
   QString xmax_name = "x_max";
   QString ymin_name = "y_min";
   QString ymax_name = "y_max";
   QString ytyp0     = "ff0";

   if ( attr.value( "x_max" ).isEmpty() )
   {
      xmin_name = "s_min";
      xmax_name = "s_max";

      if ( !attr.value( "ff0_max" ).isEmpty() )
      {
         ymin_name = "ff0_min";
         ymax_name = "ff0_max";
      }

      else if ( !attr.value( "vbar_max" ).isEmpty() )
      {
         ymin_name = "vbar_min";
         ymax_name = "vbar_max";
         ytyp0     = "vbar";
      }
   }

   Bucket bucket;
   auto   limit = [&attr, &bucket]( const QString& name ) { // A missing or invalid limit reads as 0, as before, and is recorded
      bool         ok;
      const double value = attr.value( name ).toString().toDouble( &ok );
      if ( !ok )
      {
         bucket.unreadable << ( name.startsWith( "s_" ) ? name + " (no x_max)" : name );
      }
      return value;
   };
   const double xmin = limit( xmin_name );
   const double xmax = limit( xmax_name );
   const double ymin = limit( ymin_name );
   const double ymax = limit( ymax_name );

   if ( ytype.isEmpty() )
   {
      ytype               = ytyp0;
      parameters["ytype"] = ytype;
   }

   bucket.x_min = rounded( xmin, xmin, xmax );
   bucket.x_max = rounded( xmax, xmin, xmax );
   bucket.y_min = rounded( ymin, ymin, ymax );
   bucket.y_max = rounded( ymax, ymin, ymax );
   buckets << bucket;
}

void US_MPI_JobConfig::read_dataset( QXmlStreamReader& xml, DatasetSpec& spec )
{
   const QStringList shapes = { "sector", "standard", "rectangular", "band-forming", "meniscus-matching", "circular", "synthetic" };

   while ( !xml.atEnd() )
   {
      xml.readNext();

      if ( xml.isEndElement() && xml.name() == QLatin1String( "dataset" ) )
      {
         return;
      }

      if ( !xml.isStartElement() )
      {
         continue;
      }

      const QString              name = xml.name().toString();
      const QXmlStreamAttributes attr = xml.attributes();
      const QString              sval = attr.value( "value" ).toString();

      if ( name == "files" )
      {
         read_files( xml, spec );
      }
      else if ( name == "solution" )
      {
         read_solution( xml, spec );
      }
      else if ( name == "simpoints" )
      {
         spec.simpoints = sval.toInt();
      }
      else if ( name == "band_volume" )
      {
         spec.band_volume = sval.toDouble();
      }
      else if ( name == "radial_grid" )
      {
         spec.mesh_type = sval.toInt();
      }
      else if ( name == "time_grid" )
      {
         spec.grid_type = sval.toInt();
      }
      else if ( name == "density" )
      {
         spec.density = sval.toDouble();
      }
      else if ( name == "viscosity" )
      {
         spec.viscosity = sval.toDouble();
      }
      else if ( name == "compress" )
      {
         parse_compress( sval, spec );
      }
      else if ( name == "rotor_stretch" )
      {
         QStringList stretch = sval.split( " ", Qt::SkipEmptyParts );

         if ( stretch.size() < 2 )
         {
            errors << "Invalid rotor_stretch value \"" + sval + "\": two coefficients expected";
         }
         else
         {
            spec.rotor_stretch[0] = stretch[0].toDouble();
            spec.rotor_stretch[1] = stretch[1].toDouble();
         }
      }
      else if ( name == "centerpiece_bottom" )
      {
         spec.centerpiece_bottom = sval.toDouble();
      }
      else if ( name == "centerpiece_shape" )
      {
         spec.cp_sector = qMax( 0, shapes.indexOf( sval ) );
      }
      else if ( name == "centerpiece_angle" )
      {
         spec.cp_angle = sval.toDouble();
      }
      else if ( name == "centerpiece_pathlength" )
      {
         spec.cp_pathlen = sval.toDouble();
      }
      else if ( name == "centerpiece_width" )
      {
         spec.cp_width = sval.toDouble();
      }
      else if ( name == "speedstep" )
      {
         US_SimulationParameters::SpeedProfile sp;
         US_SimulationParameters::speedstepFromXml( xml, sp );
         spec.speed_steps << sp;
      }
      else if ( name == "total_concentration" )
      {
         spec.total_concentrations << sval.toDouble();
      }
   }
}

void US_MPI_JobConfig::read_files( QXmlStreamReader& xml, DatasetSpec& spec )
{
   while ( !xml.atEnd() )
   {
      xml.readNext();

      if ( xml.isEndElement() && xml.name() == QLatin1String( "files" ) )
      {
         break;
      }

      if ( !xml.isStartElement() )
      {
         continue;
      }

      const QString type     = xml.name().toString();
      const QString filename = xml.attributes().value( "filename" ).toString();

      if ( type == "auc" )
      {
         spec.auc_file = filename;
      }
      else if ( type == "edit" )
      {
         spec.edit_file = filename;
      }
      else if ( type == "noise" )
      {
         spec.noise_files << filename;
      }
      else if ( type == "timestate" )
      {
         spec.tmst_file = filename;
      }
   }
}

void US_MPI_JobConfig::read_solution( QXmlStreamReader& xml, DatasetSpec& spec )
{
   spec.has_solution = true;

   while ( !xml.atEnd() )
   {
      xml.readNext();

      if ( xml.isEndElement() && xml.name() == QLatin1String( "solution" ) )
      {
         break;
      }

      if ( !xml.isStartElement() )
      {
         continue;
      }

      const QXmlStreamAttributes attr = xml.attributes();

      if ( xml.name() == QLatin1String( "buffer" ) )
      {
         spec.density   = value_attr( attr, "density" );
         spec.viscosity = value_attr( attr, "viscosity" );
         parse_compress( attr.value( "compress" ).toString(), spec );
         spec.manual = flag_attr( attr, "manual" );
      }

      else if ( xml.name() == QLatin1String( "cosedcomponent" ) )
      { // Child of the buffer element
         read_cosed_component( attr, spec );
      }

      else if ( xml.name() == QLatin1String( "analyte" ) )
      {
         US_Solution::AnalyteInfo aninfo;
         aninfo.analyte.mw     = value_attr( attr, "mw" );
         aninfo.analyte.vbar20 = value_attr( attr, "vbar20" );
         aninfo.amount         = value_attr( attr, "amount" );
         const QString atype   = attr.value( "type" ).toString();
         aninfo.analyte.type   = US_Analyte::PROTEIN;

         if ( atype == "DNA" )
         {
            aninfo.analyte.type = US_Analyte::DNA;
         }
         else if ( atype == "RNA" )
         {
            aninfo.analyte.type = US_Analyte::RNA;
         }
         else if ( atype == "Other" )
         {
            aninfo.analyte.type = US_Analyte::CARBOHYDRATE;
         }

         spec.analytes << aninfo;
      }
   }
}

// The compressibility of a <compress> element or <buffer> attribute:  an empty
//  one leaves the value, and a nonzero one is remembered even if overwritten
void US_MPI_JobConfig::parse_compress( const QString& text, DatasetSpec& spec )
{
   const QString trimmed = text.trimmed();
   if ( trimmed.isEmpty() )
   {
      return;
   }

   bool         ok       = false;
   const double compress = trimmed.toDouble( &ok );
   if ( !ok || !std::isfinite( compress ) )
   {
      errors << QString( "Dataset %1: invalid buffer compress \"%2\"" ).arg( datasets.size() + 1 ).arg( trimmed );
      return;
   }

   spec.compress = compress;
   if ( std::abs( compress ) > 0.0 )
   {
      spec.has_nonzero_compress = true;
   }
}

void US_MPI_JobConfig::read_cosed_component( const QXmlStreamAttributes& attr, DatasetSpec& spec )
{
   US_CosedComponent bc;
   bc.id          = attr.value( "id" ).toString().toInt();
   bc.componentID = attr.value( "id" ).toString();
   bc.GUID        = attr.value( "guid" ).toString();
   if ( bc.GUID.isEmpty() )
   {
      bc.GUID = attr.value( "GUID" ).toString();
   }
   bc.name       = attr.value( "name" ).toString();
   bc.overlaying = flag_attr( attr, "overlay" );

   QStringList comp_errors;
   if ( bc.name.trimmed().isEmpty() )
   {
      comp_errors << QStringLiteral( "missing or empty name" );
   }

   auto parse_double = []( const QString& text, double& out ) -> bool
   {
      bool         ok  = false;
      const double val = text.trimmed().toDouble( &ok );
      if ( !ok || !std::isfinite( val ) )
      {
         return false;
      }
      out = val;
      return true;
   };

   const QString conc_str = attr.value( "conc" ).toString();
   double        conc_val = 0.0;
   if ( !parse_double( conc_str, conc_val ) || conc_val < 0.0 )
   {
      comp_errors << QString( "invalid conc \"%1\"" ).arg( conc_str );
   }
   else
   {
      bc.conc = conc_val;
   }

   const QString s_str = attr.value( "s" ).toString();
   double        s_val = 0.0;
   if ( !parse_double( s_str, s_val ) )
   {
      comp_errors << QString( "invalid s \"%1\"" ).arg( s_str );
   }
   else
   {
      bc.s_coeff = s_val * 1e-13;
   }

   const QString d_str = attr.value( "D" ).toString();
   double        d_val = 0.0;
   if ( !parse_double( d_str, d_val ) || d_val < 0.0 )
   {
      comp_errors << QString( "invalid D \"%1\"" ).arg( d_str );
   }
   else
   {
      bc.d_coeff = d_val * 1e-6;
   }

   const QString vbar_str = attr.value( "vbar" ).toString();
   double        vbar_val = 0.0;
   if ( !parse_double( vbar_str, vbar_val ) )
   {
      comp_errors << QString( "invalid vbar \"%1\"" ).arg( vbar_str );
   }
   else
   {
      bc.vbar = vbar_val;
   }

   auto parse_coeffs = [&parse_double]( const QString& text, const char* label, double* coeff, QStringList& errs )
   {
      const QStringList tokens = text.simplified().split( ' ', Qt::SkipEmptyParts );
      if ( tokens.size() != 6 )
      {
         errs << QString( "invalid %1 \"%2\" (expected 6 numeric coefficients)" ).arg( label, text );
         return;
      }

      for ( int ii = 0; ii < 6; ii++ )
      {
         double val = 0.0;
         if ( !parse_double( tokens[ii], val ) )
         {
            errs << QString( "invalid %1 \"%2\" (non-finite or non-numeric coefficient \"%3\")" ).arg( label, text, tokens[ii] );
            return;
         }
         coeff[ii] = val;
      }
   };

   parse_coeffs( attr.value( "dens" ).toString(), "dens", bc.dens_coeff, comp_errors );
   parse_coeffs( attr.value( "visc" ).toString(), "visc", bc.visc_coeff, comp_errors );

   if ( !comp_errors.isEmpty() )
   {
      const QString comp_label = bc.name.trimmed().isEmpty() ? QStringLiteral( "<unnamed>" ) : bc.name.trimmed();
      errors << QString( "Dataset %1: invalid <cosedcomponent> \"%2\": %3" )
                   .arg( datasets.size() + 1 )
                   .arg( comp_label, comp_errors.join( "; " ) );
      return;
   }

   spec.cosed_components << bc;
}

QString US_MPI_JobConfig::DatasetSpec::edit_file_name() const
{
   QString clambda = edit_file.section( ".", -2, -2 );

   if ( !clambda.contains( "-" ) )
   {
      return edit_file;
   }

   // MWL: "<run>.<edit>.<triple>.<lambda1-lambda2>.xml" becomes
   //  "<run>.<edit>.<triple>.<lambda1-lambda2>@<lambda>.xml"
   clambda              = clambda + "@" + auc_file.section( ".", -2, -2 );
   const QString fpart1 = edit_file.section( ".", 0, -3 );
   const QString fpart2 = edit_file.section( ".", -1, -1 );
   return fpart1 + "." + clambda + "." + fpart2;
}

int US_MPI_JobConfig::debug_level() const
{
   return parameters.value( "debug_level", "0" ).toInt();
}

bool US_MPI_JobConfig::debug_timings() const
{
   return parameters.value( "debug_timings", "0" ).toInt() != 0;
}

void US_MPI_JobConfig::read_ga_debug_parameters()
{
   // Invalid or out-of-range values fall back to built-in defaults so a bad
   //  installation default cannot leave an out-of-range value in params.ga.
   auto number_or = [this]( const char* key, const double fallback, const double lo, const double hi ) -> double
   {
      bool          found = false;
      const QString text  = debug_value( key, &found );
      if ( !found )
      {
         return fallback;
      }
      bool         ok  = false;
      const double val = text.toDouble( &ok );
      return ( ok && std::isfinite( val ) && val >= lo && val <= hi ) ? val : fallback;
   };
   auto integer_or = [this]( const char* key, const qint64 fallback, const qint64 lo, const qint64 hi ) -> qint64
   {
      bool          found = false;
      const QString text  = debug_value( key, &found );
      if ( !found )
      {
         return fallback;
      }
      bool         ok  = false;
      const qint64 val = text.toLongLong( &ok );
      return ( ok && val >= lo && val <= hi ) ? val : fallback;
   };

   const double    inf = std::numeric_limits<double>::infinity();
   Parameters::Ga& ga  = params.ga;
   ga.s_step           = number_or( "s_step", 0.0, 0.0, inf );
   ga.k_step           = number_or( "k_step", 0.0, 0.0, inf );
   ga.bucket_soft      = (int) integer_or( "bucket_soft", 0, 0, 2 );
   ga.bucket_lambda    = number_or( "bucket_lambda", 1.0, 0.0, inf );
   ga.bucket_margin    = number_or( "bucket_margin", 0.5, 0.0, inf );
   ga.ga_normal        = (int) integer_or( "ga_normal", 0, 0, 1 );
   ga.ga_normal_check  = (int) integer_or( "ga_normal_check", 0, 0, 1 );
   ga.early_stop       = (int) integer_or( "early_stop", 1, 0, 1 );
}

void US_MPI_JobConfig::set_debug_defaults( const QVector<US_DebugText::Layer>& layers, const QStringList& load_warnings )
{
   debug_default_layers   = layers;
   debug_default_warnings = load_warnings;
   read_ga_debug_parameters();
}

US_DebugText::Resolution US_MPI_JobConfig::resolved_debug_text() const
{
   QVector<US_DebugText::Layer> layers = debug_default_layers;
   if ( parameters.contains( "debug_text" ) )
   {
      layers.append(
         US_DebugText::Layer{ US_DebugText::Source::User, US_DebugText::parse_list( parameters.value( "debug_text" ) ) } );
   }
   US_DebugText::Resolution res = US_DebugText::resolve( layers );
   res.warnings                 = debug_default_warnings + res.warnings;
   return res;
}

QStringList US_MPI_JobConfig::debug_text() const
{
   return resolved_debug_text().texts();
}

QList<US_SolveSim::DataSet*> US_MPI_JobConfig::make_datasets() const
{
   QList<US_SolveSim::DataSet*> dsets;
   QString                      tmst_prev; // Timestate of the previous dataset

   for ( const DatasetSpec& spec : datasets )
   {
      US_SolveSim::DataSet*    ds = new US_SolveSim::DataSet();
      US_SimulationParameters& sp = ds->simparams;

      ds->auc_file    = spec.auc_file;
      ds->edit_file   = spec.edit_file_name();
      ds->tmst_file   = spec.tmst_file.value_or( tmst_prev );
      tmst_prev       = ds->tmst_file;
      ds->noise_files = spec.noise_files;
      sp.speed_step   = spec.speed_steps;

      // Values the file does not give keep their defaults
      auto set = []( auto& target, const auto& value )
      {
         if ( value )
         {
            target = *value;
         }
      };
      set( ds->density, spec.density );
      set( ds->viscosity, spec.viscosity );
      set( ds->compress, spec.compress );
      set( ds->manual, spec.manual );
      set( ds->rotor_stretch[0], spec.rotor_stretch[0] );
      set( ds->rotor_stretch[1], spec.rotor_stretch[1] );
      set( ds->centerpiece_bottom, spec.centerpiece_bottom );
      set( sp.simpoints, spec.simpoints );
      set( sp.band_volume, spec.band_volume );
      set( sp.cp_sector, spec.cp_sector );
      set( sp.cp_angle, spec.cp_angle );
      set( sp.cp_pathlen, spec.cp_pathlen );
      set( sp.cp_width, spec.cp_width );

      if ( spec.mesh_type )
      {
         sp.meshType = (US_SimulationParameters::MeshType) *spec.mesh_type;
      }
      if ( spec.grid_type )
      {
         sp.gridType = (US_SimulationParameters::GridType) *spec.grid_type;
      }

      set( ds->solution_rec.buffer.density, spec.density );
      set( ds->solution_rec.buffer.viscosity, spec.viscosity );
      set( ds->solution_rec.buffer.compressibility, spec.compress );
      set( ds->solution_rec.buffer.manual, spec.manual );
      ds->solution_rec.buffer.cosed_component = spec.cosed_components;
      ds->solution_rec.buffer.cosed_componentIDs.clear();
      for ( const US_CosedComponent& bc : spec.cosed_components )
      {
         ds->solution_rec.buffer.cosed_componentIDs << bc.componentID;
      }

      ds->solution_rec.analyteInfo = spec.analytes;
      if ( spec.has_solution )
      {
         ds->vbar20 = US_Math2::calcCommonVbar( ds->solution_rec, 20.0 );
      }

      dsets << ds;
   }

   return dsets;
}

// --- Validation ---------------------------------------------------------------

namespace
{
// Method families as bits
enum
{
   M_2DSA = 1,
   M_GA   = 2,
   M_DMGA = 4,
   M_PCSA = 8,
   M_ANY  = 15
};

enum class Kind
{
   Int,    // Integer in [lo, hi]
   Double, // Finite number in [lo, hi]
   Flag,   // 0/1 (also T/F)
   Choice, // One of the words in choices
   Text,   // Any text
   File    // A file name, not empty
};

const double NOLIM = std::numeric_limits<double>::infinity();

// The job parameters us_mpi_analysis reads.  Where a parameter is used
//  by a method, lo..hi is its valid range.  An empty value counts as not
//  given; "required" parameters must be given.
struct ParamSpec
{
      const char* key;
      Kind        kind;
      int         methods;  // Methods that use it (M_ANY for all)
      int         required; // Methods that require it
      double      lo;
      double      hi;
      const char* choices; // Kind::Choice: words separated by blanks
};

const ParamSpec PARAMS[] = {
   // All methods
   { "mc_iterations", Kind::Int, M_ANY, 0, 0, NOLIM, nullptr },
   { "max_iterations", Kind::Int, M_ANY, 0, 0, NOLIM, nullptr },
   { "req_mgroupcount", Kind::Int, M_ANY, 0, 0, NOLIM, nullptr },
   { "tinoise_option", Kind::Int, M_ANY, 0, 0, NOLIM, nullptr },
   { "rinoise_option", Kind::Int, M_ANY, 0, 0, NOLIM, nullptr },
   { "fit_mb_select", Kind::Int, M_ANY, 0, 0, 3, nullptr },
   { "meniscus_range", Kind::Double, M_ANY, 0, 0, NOLIM, nullptr },
   { "meniscus_points", Kind::Int, M_ANY, 0, 0, NOLIM, nullptr },
   { "global_fit", Kind::Flag, M_ANY, 0, 0, 0, nullptr },
   { "seed", Kind::Int, M_ANY, 0, 0, 4294967295.0, nullptr },
   { "debug_level", Kind::Int, M_ANY, 0, 0, NOLIM, nullptr },
   { "debug_timings", Kind::Int, M_ANY, 0, 0, NOLIM, nullptr },
   { "debug_text", Kind::Text, M_ANY, 0, 0, 0, nullptr },
   { "z_value", Kind::Double, M_ANY, 0, -NOLIM, NOLIM, nullptr },
   { "bucket_fixed", Kind::Double, M_ANY, 0, -NOLIM, NOLIM, nullptr },
   { "xtype", Kind::Choice, M_ANY, 0, 0, 0, "s ff0 MW vbar D f" },
   { "ytype", Kind::Choice, M_ANY, 0, 0, 0, "s ff0 MW vbar D f" },
   { "ztype", Kind::Choice, M_ANY, 0, 0, 0, "s ff0 MW vbar D f" },
   { "solute_type", Kind::Text, M_ANY, 0, 0, 0, nullptr },
   // Grid limits; x_* and y_* are also set from s_* and ff0_*
   { "s_min", Kind::Double, M_ANY, 0, -NOLIM, NOLIM, nullptr },
   { "s_max", Kind::Double, M_ANY, 0, -NOLIM, NOLIM, nullptr },
   { "ff0_min", Kind::Double, M_ANY, 0, -NOLIM, NOLIM, nullptr },
   { "ff0_max", Kind::Double, M_ANY, 0, -NOLIM, NOLIM, nullptr },
   { "x_min", Kind::Double, M_ANY, M_PCSA, -NOLIM, NOLIM, nullptr },
   { "x_max", Kind::Double, M_ANY, M_PCSA, -NOLIM, NOLIM, nullptr },
   { "y_min", Kind::Double, M_ANY, M_PCSA, -NOLIM, NOLIM, nullptr },
   { "y_max", Kind::Double, M_ANY, M_PCSA, -NOLIM, NOLIM, nullptr },
   // 2DSA
   { "s_resolution", Kind::Double, M_2DSA | M_PCSA, 0, 0, NOLIM, nullptr },
   { "ff0_resolution", Kind::Double, M_2DSA | M_PCSA, 0, 0, NOLIM, nullptr },
   // Grid points: read as numbers, so "200.0" is valid
   { "s_grid_points", Kind::Double, M_2DSA | M_PCSA, 0, 1, NOLIM, nullptr },
   { "ff0_grid_points", Kind::Double, M_2DSA | M_PCSA, 0, 1, NOLIM, nullptr },
   { "uniform_grid", Kind::Int, M_2DSA | M_PCSA, 0, 0, NOLIM, nullptr },
   { "montecarlo_value", Kind::Int, M_2DSA, 0, 0, NOLIM, nullptr },
   { "gfit_iterations", Kind::Int, M_2DSA | M_PCSA, 0, 0, NOLIM, nullptr },
   { "CG_model", Kind::File, M_2DSA, 0, 0, 0, nullptr },
   // GA and DMGA
   { "population", Kind::Int, M_GA | M_DMGA, M_GA | M_DMGA, 1, NOLIM, nullptr },
   { "generations", Kind::Int, M_GA | M_DMGA, M_GA | M_DMGA, 1, NOLIM, nullptr },
   { "crossover", Kind::Int, M_GA | M_DMGA, 0, 0, 100, nullptr },
   { "mutation", Kind::Int, M_GA | M_DMGA, 0, 0, 100, nullptr },
   { "plague", Kind::Int, M_GA | M_DMGA, 0, 0, 100, nullptr },
   { "migration", Kind::Int, M_GA | M_DMGA, 0, 0, 100, nullptr },
   { "elitism", Kind::Int, M_GA | M_DMGA, 0, 0, NOLIM, nullptr },
   { "mutate_sigma", Kind::Double, M_GA | M_DMGA, 0, -NOLIM, NOLIM, nullptr }, // DMGA: 10^(sigma/10)
   { "p_mutate_s", Kind::Int, M_GA | M_DMGA, 0, 0, 100, nullptr },
   { "p_mutate_k", Kind::Int, M_GA | M_DMGA, 0, 0, 100, nullptr },
   { "p_mutate_sk", Kind::Int, M_GA | M_DMGA, 0, 0, 100, nullptr },
   { "regularization", Kind::Double, M_GA | M_DMGA, 0, 0, NOLIM, nullptr },
   { "conc_threshold", Kind::Double, M_GA | M_DMGA, 0, 0, NOLIM, nullptr },
   { "minimize_opt", Kind::Int, M_GA | M_DMGA, 0, 0, NOLIM, nullptr },
   { "s_grid", Kind::Int, M_GA, 0, 1, NOLIM, nullptr },
   { "k_grid", Kind::Int, M_GA, 0, 1, NOLIM, nullptr },
   { "p_grid", Kind::Int, M_DMGA, 0, 1, NOLIM, nullptr },
   { "demes", Kind::Int, M_GA | M_DMGA, 0, 0, NOLIM, nullptr }, // Sent by the LIMS, not used
   { "DC_model", Kind::File, M_DMGA, M_DMGA, 0, 0, nullptr },
   // PCSA
   { "curve_type", Kind::Choice, M_PCSA, M_PCSA, 0, 0, "SL IS DS HL 2O All" },
   { "vars_count", Kind::Int, M_PCSA, M_PCSA, 1, NOLIM, nullptr },
   { "curves_points", Kind::Int, M_PCSA, M_PCSA, 1, NOLIM, nullptr },
   { "thr_deltr_ratio", Kind::Double, M_PCSA, 0, 0, NOLIM, nullptr },
   { "tikreg_option", Kind::Int, M_PCSA, 0, 0, 2, nullptr },
   { "tikreg_alpha", Kind::Double, M_PCSA, 0, 0, NOLIM, nullptr },
};

int method_bit( const QString& method )
{
   const QStringList families = US_MPI_JobConfig::method_families();
   const int         bits[]   = { M_2DSA, M_DMGA, M_GA, M_PCSA }; // Order of families

   for ( int ii = 0; ii < families.size(); ii++ )
   {
      if ( method.startsWith( families[ii] ) )
      {
         return bits[ii];
      }
   }
   return 0;
}

// Check one value against its spec; returns an error text or empty
QString check_value( const ParamSpec& spec, const QString& value )
{
   const QString name = QString( spec.key ) + " \"" + value + "\"";
   bool          ok   = true;
   double        dval = 0.0;

   switch ( spec.kind )
   {
      case Kind::Int:
         dval = (double) value.toLongLong( &ok );
         if ( !ok )
         {
            return name + ": not an integer";
         }
         break;
      case Kind::Double:
         dval = value.toDouble( &ok );
         if ( !ok || !std::isfinite( dval ) )
         {
            return name + ": not a number";
         }
         break;
      case Kind::Flag:
         if ( !QStringList( { "0", "1", "T", "F" } ).contains( value ) )
         {
            return name + ": not 0 or 1";
         }
         return QString();
      case Kind::Choice:
         if ( !QString( spec.choices ).split( ' ' ).contains( value ) )
         {
            return name + ": not one of " + QString( spec.choices ).replace( " ", ", " );
         }
         return QString();
      case Kind::Text:
      case Kind::File:
         return QString();
   }

   if ( dval < spec.lo || dval > spec.hi )
   {
      const QString range =
         std::isinf( spec.hi ) ? QString( "at least %1" ).arg( spec.lo ) : QString( "from %1 to %2" ).arg( spec.lo ).arg( spec.hi );
      return name + ": must be " + range;
   }
   return QString();
}
} // namespace

QStringList US_MPI_JobConfig::method_families()
{
   // DMGA before GA: "DMGA" does not start with "GA", but keep the
   //  longer name first for clarity
   return { "2DSA", "DMGA", "GA", "PCSA" };
}

void US_MPI_JobConfig::validate()
{
   const int mbit = method_bit( method );

   // s_m* and ff0_m* parameters are also stored as x_m* and y_m*: report
   //  a problem only under the name given in the file
   auto      mirrored = [this]( const QString& key )
   {
      const QString source = key.startsWith( "x_m" )   ? "s_m" + key.mid( 3 )
                             : key.startsWith( "y_m" ) ? "ff0_m" + key.mid( 3 )
                                                       : QString();
      return !source.isEmpty() && parameters.contains( source ) && parameters.value( source ) == parameters.value( key );
   };

   if ( mbit == 0 )
   {
      errors << "Unknown analysis method \"" + method + "\" (expected " + method_families().join( ", " ) + ")";
   }

   // Parameter values
   QSet<QString> known;
   for ( const ParamSpec& spec : PARAMS )
   {
      known << spec.key;
      const QString value = parameters.value( spec.key ).trimmed();

      if ( value.isEmpty() )
      {
         if ( ( spec.required & mbit ) != 0 )
         {
            errors << QString( "%1: required for %2" ).arg( spec.key, method );
         }
         continue;
      }

      const QString error = check_value( spec, value );
      if ( !error.isEmpty() && ( spec.methods & mbit ) != 0 && !mirrored( spec.key ) )
      {
         errors << error;
      }
   }

   for ( auto it = parameters.constBegin(); it != parameters.constEnd(); ++it )
   {
      if ( !known.contains( it.key() ) && !mirrored( it.key() ) )
      {
         warnings << "Unknown parameter " + it.key() + " \"" + it.value() + "\" is ignored";
      }
   }

   // debug_text entries this program reads with a value: one that does not
   //  parse falls back to the default, so report it.  Entries are separated
   //  by commas; the former form "g_redo_inc 5 base_sig 0.3" is one entry.
   const US_DebugText::Resolution dbg_res = resolved_debug_text();
   warnings << dbg_res.warnings;
   auto source_suffix = [&dbg_res]( const QString& key ) -> QString
   {
      US_DebugText::Source src = US_DebugText::Source::User;
      if ( dbg_res.source_of( key, &src ) && src != US_DebugText::Source::User )
      {
         return QString( " [from %1]" ).arg( US_DebugText::source_name( src ) );
      }
      return QString();
   };

   struct DebugKnob
   {
         const char* key;
         bool        integer;
         bool        positive;
   };
   static const DebugKnob DEBUG_KNOBS[] = { { "g_redo_inc", true, true },      { "base_sig", false, false },
                                            { "fail_load_rank", true, false }, { "SimCacheMB", true, false },
                                            { "SimCacheLimitMB", true, true }, { "SimCacheStress", true, false },
                                            { "NodeSplit", true, true },       { "2DSA-MergePool", true, true } };

   for ( const DebugKnob& knob : DEBUG_KNOBS )
   {
      bool          found = false;
      const QString value = debug_value( knob.key, &found );
      if ( !found )
      {
         continue;
      }

      bool ok = false;
      if ( knob.integer )
      {
         const int number = value.toInt( &ok );
         ok               = ok && ( !knob.positive || number > 0 );
      }
      else
      {
         value.toDouble( &ok );
      }

      if ( !ok )
      {
         warnings << QString( "debug_text %1 \"%2\" is not a valid %3%4 value: the default is used (separate "
                              "debug_text entries by commas, e.g. g_redo_inc=5,base_sig=0.3)%5" )
                        .arg( knob.key,
                              value,
                              knob.positive ? "positive " : "",
                              knob.integer ? "integer" : "number",
                              source_suffix( knob.key ) );
      }
   }

   // GA options configured through debug_text (so LIMS jobs and installation
   //  defaults can set them without XML schema changes). Invalid values in a
   //  job's own debug_text are errors; invalid values in installation default
   //  layers warn with their origin and fall back to the built-in default so a
   //  bad site/env/build default does not abort every GA job.
   static const ParamSpec GA_DEBUG_PARAMS[] = {
      { "s_step", Kind::Double, M_GA, 0, 0, NOLIM, nullptr },        { "k_step", Kind::Double, M_GA, 0, 0, NOLIM, nullptr },
      { "bucket_soft", Kind::Int, M_GA, 0, 0, 2, nullptr },          { "bucket_lambda", Kind::Double, M_GA, 0, 0, NOLIM, nullptr },
      { "bucket_margin", Kind::Double, M_GA, 0, 0, NOLIM, nullptr }, { "ga_normal", Kind::Int, M_GA, 0, 0, 1, nullptr },
      { "ga_normal_check", Kind::Int, M_GA, 0, 0, 1, nullptr },      { "early_stop", Kind::Int, M_GA, 0, 0, 1, nullptr },
   };

   if ( mbit == M_GA )
   {
      for ( const ParamSpec& spec : GA_DEBUG_PARAMS )
      {
         bool          found = false;
         const QString value = debug_value( spec.key, &found );
         if ( !found )
         {
            continue;
         }
         const QString problem = check_value( spec, value );
         if ( !problem.isEmpty() )
         {
            US_DebugText::Source src = US_DebugText::Source::User;
            dbg_res.source_of( spec.key, &src );
            if ( src == US_DebugText::Source::User )
            {
               errors << QString( "debug_text %1" ).arg( problem );
            }
            else
            {
               warnings << QString( "debug_text %1: the default is used%2" ).arg( problem, source_suffix( spec.key ) );
            }
         }
      }
   }

   // debug_text SimCache only turns the simulation cache on or off
   bool          sc_found = false;
   const QString sc_value = debug_value( "SimCache", &sc_found );
   if ( sc_found &&
        !QStringList( { "on", "off", "1", "0", "true", "false", "yes", "no" } ).contains( sc_value, Qt::CaseInsensitive ) )
   {
      warnings << QString( "debug_text SimCache \"%1\" is not on or off: the cache stays on%2" )
                     .arg( sc_value, source_suffix( "SimCache" ) );
   }

   // debug_text SimFloat and SimFloatNNLS turn the float modes on (any value
   //  but on, 1, true or yes leaves them off). They are read as
   //  US_SimCache::float_sims() and US_SolveSim::float_nnls() read them:
   //  the first entry whose name before "=" is the key, in any case
   const QStringList effective_debug = dbg_res.texts();
   for ( const QString key : { QString( "SimFloat" ), QString( "SimFloatNNLS" ) } )
   {
      bool    sf_found = false;
      QString sf_value;
      QString sf_spaced; // an entry "key value", which the switch ignores

      for ( const QString& entry : effective_debug )
      {
         const QString name = entry.section( "=", 0, 0 ).trimmed();
         if ( name.compare( key, Qt::CaseInsensitive ) == 0 )
         {
            sf_found = true;
            sf_value = entry.section( "=", 1, 1 ).trimmed();
            break;
         }
         if ( sf_spaced.isEmpty() && !entry.contains( '=' ) && name.section( ' ', 0, 0 ).compare( key, Qt::CaseInsensitive ) == 0 )
         {
            sf_spaced = entry;
         }
      }

      if ( sf_found &&
           !QStringList( { "on", "off", "1", "0", "true", "false", "yes", "no" } ).contains( sf_value, Qt::CaseInsensitive ) )
      {
         warnings << QString( "debug_text %1 \"%2\" is not on or off: the fit stays in double precision%3" )
                        .arg( key, sf_value, source_suffix( key ) );
      }
      else if ( !sf_found && !sf_spaced.isEmpty() )
      {
         warnings << QString( "debug_text \"%1\" is not %2=on or %2=off: the fit stays in double precision%3" )
                        .arg( sf_spaced, key, source_suffix( key ) );
      }
   }

   // debug_text SimCachePolicy chooses what the full cache keeps
   const QString sp_value = debug_value( "SimCachePolicy", &sc_found );
   if ( sc_found && !QStringList( { "first", "recent" } ).contains( sp_value, Qt::CaseInsensitive ) )
   {
      warnings << QString( "debug_text SimCachePolicy \"%1\" is not first or recent: the method's default is used%2" )
                     .arg( sp_value, source_suffix( "SimCachePolicy" ) );
   }

   // Solute column cutoffs in US_SolveSim
   bool          rms_found = false;
   const QString rms_value = debug_value( "rmsCutoff", &rms_found );
   if ( rms_found )
   {
      const bool   is_off = QStringList( { "off", "false", "no" } ).contains( rms_value, Qt::CaseInsensitive );
      bool         ok     = false;
      const double val    = rms_value.toDouble( &ok );
      if ( !is_off && ( !ok || !std::isfinite( val ) || val < 0.0 ) )
      {
         warnings << QString( "debug_text rmsCutoff \"%1\" is not off or a non-negative number: it is ignored%2" )
                        .arg( rms_value, source_suffix( "rmsCutoff" ) );
      }
   }

   bool          norm_found = false;
   const QString norm_value = debug_value( "normCutoff", &norm_found );
   if ( norm_found )
   {
      bool         ok  = false;
      const double val = norm_value.toDouble( &ok );
      if ( !ok || !std::isfinite( val ) || val < 0.0 )
      {
         warnings << QString( "debug_text normCutoff \"%1\" is not a non-negative number: it is ignored%2" )
                        .arg( norm_value, source_suffix( "normCutoff" ) );
      }
   }

   bool          nc_found = false;
   const QString nc_value = debug_value( "noiseCancelCutoff", &nc_found );
   if ( nc_found )
   {
      const bool   is_off = QStringList( { "off", "false", "no" } ).contains( nc_value, Qt::CaseInsensitive );
      bool         ok     = false;
      const double val    = nc_value.toDouble( &ok );
      if ( !is_off && ( !ok || !std::isfinite( val ) || val <= 0.0 || val > 100.0 ) )
      {
         warnings << QString( "debug_text noiseCancelCutoff \"%1\" is not off or a number in (0, 100]: it is ignored%2" )
                        .arg( nc_value, source_suffix( "noiseCancelCutoff" ) );
      }
   }

   // Ranges given by a pair of parameters; allow_equal admits a range of
   //  one value (e.g. a fixed f/f0)
   auto check_range = [this]( const char* kmin, const char* kmax, const bool allow_equal )
   {
      bool         okn, okx;
      const double vmin = parameters.value( kmin ).toDouble( &okn );
      const double vmax = parameters.value( kmax ).toDouble( &okx );
      if ( okn && okx && ( allow_equal ? vmin > vmax : vmin >= vmax ) )
      {
         errors << QString( "%1 (%2) must be %3 %4 (%5)" )
                      .arg( kmin )
                      .arg( vmin )
                      .arg( allow_equal ? "at most" : "less than" )
                      .arg( kmax )
                      .arg( vmax );
      }
   };

   if ( mbit == M_2DSA && !parameters.contains( "CG_model" ) )
   { // A 2DSA grid: s and f/f0 limits
      for ( const char* key : { "s_min", "s_max", "ff0_min", "ff0_max" } )
      {
         if ( parameters.value( key ).trimmed().isEmpty() )
         {
            errors << QString( "%1: required for %2" ).arg( key, method );
         }
      }
      // Equal limits: main never finishes such a grid
      check_range( "s_min", "s_max", false );
      check_range( "ff0_min", "ff0_max", false );
   }

   if ( mbit == M_PCSA )
   { // Equal limits (e.g. a fixed f/f0) are valid; the LIMS form allows them
      check_range( "x_min", "x_max", true );
      check_range( "y_min", "y_max", true );
   }

   // GA buckets
   for ( int ii = 0; ii < buckets.size(); ii++ )
   {
      const Bucket& b = buckets[ii];
      if ( !b.unreadable.isEmpty() )
      {
         errors << QString( "Bucket %1: %2 missing or not a number" ).arg( ii + 1 ).arg( b.unreadable.join( ", " ) );
      }
      // Equal limits are valid: limitBucket() widens them
      else if ( !std::isfinite( b.x_min ) || !std::isfinite( b.x_max ) || !std::isfinite( b.y_min ) || !std::isfinite( b.y_max ) ||
                b.x_min > b.x_max || b.y_min > b.y_max )
      {
         errors << QString( "Bucket %1: limits x %2 to %3, y %4 to %5 are inverted" )
                      .arg( ii + 1 )
                      .arg( b.x_min )
                      .arg( b.x_max )
                      .arg( b.y_min )
                      .arg( b.y_max );
      }
   }

   // Datasets
   if ( datasets.isEmpty() )
   {
      errors << "No dataset";
   }
   if ( dataset_count && *dataset_count != datasets.size() )
   {
      errors << QString( "datasetCount is %1, but %2 datasets were read" ).arg( *dataset_count ).arg( datasets.size() );
   }

   for ( int ii = 0; ii < datasets.size(); ii++ )
   {
      const DatasetSpec& ds = datasets[ii];
      const QString      dx = QString( "Dataset %1: " ).arg( ii + 1 );

      if ( ds.auc_file.isEmpty() )
      {
         errors << dx + "no auc file";
      }
      if ( ds.edit_file.isEmpty() )
      {
         errors << dx + "no edit file";
      }
      if ( !ds.rotor_stretch[0] )
      {
         errors << dx + "no rotor_stretch";
      }
      if ( !ds.centerpiece_bottom )
      {
         errors << dx + "no centerpiece_bottom";
      }
      else if ( *ds.centerpiece_bottom == 7.3 )
      { // The value of the LIMS for a bottom not set
         errors << dx + "the bottom is set to the invalid default value of 7.3";
      }
      if ( !ds.density || !ds.viscosity )
      {
         errors << dx + "no buffer density and viscosity";
      }
      if ( ds.total_concentrations.size() > 1 )
      {
         errors << dx + "more than one total_concentration";
      }
      if ( !ds.cosed_components.isEmpty() )
      {
         if ( ds.has_nonzero_compress || ( ds.compress && ( !std::isfinite( *ds.compress ) || std::abs( *ds.compress ) > 0.0 ) ) )
         {
            errors << dx + "co-sedimenting buffer components cannot be combined with buffer compressibility";
         }
         if ( mbit == M_GA || mbit == M_DMGA )
         {
            errors << dx + QString( "co-sedimenting buffer components are not supported for analysis method \"%1\"" ).arg( method );
         }

         QMap<QString, US_CosedComponent> upper;
         QMap<QString, US_CosedComponent> lower;
         QMap<QString, US_CosedComponent> equal;
         QString                          split_error;
         if ( !US_Buffer::split_cosed_layers( ds.cosed_components, upper, lower, equal, &split_error ) )
         {
            errors << dx + split_error;
         }

         QMap<QString, QString> guid_names;
         for ( const US_CosedComponent& cc : ds.cosed_components )
         {
            if ( cc.GUID.isEmpty() )
            {
               continue;
            }
            const QString other = guid_names.value( cc.GUID );
            if ( !other.isEmpty() && other != cc.name )
            {
               errors
                  << dx + QString( "co-sedimenting components \"%1\" and \"%2\" share the GUID %3" ).arg( other, cc.name, cc.GUID );
            }
            guid_names[cc.GUID] = cc.name;
         }
      }
   }
}

QString US_MPI_JobConfig::debug_value( const QString& key, bool* found ) const
{
   for ( const QString& entry : debug_text() )
   { // "key=value", "key = value", "key value" or "key"
      bool          removed = false;
      QString       value;
      const QString ekey = US_DebugText::entry_key( entry, &removed, &value );

      if ( !removed && ekey.compare( key, Qt::CaseInsensitive ) == 0 )
      {
         if ( found )
         {
            *found = true;
         }
         return value;
      }
   }

   if ( found )
   {
      *found = false;
   }
   return QString();
}
