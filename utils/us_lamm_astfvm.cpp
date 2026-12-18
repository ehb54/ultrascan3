//! \file us_lamm_astfvm.cpp
#include "us_lamm_astfvm.h"
#include "us_math2.h"
#include "us_constants.h"
#include "us_astfem_rsa.h"
#include "us_settings.h"
#include "us_dataIO.h"

#include <QCoreApplication>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>
#ifndef NO_DB
#include <QThread>
#endif
#include <atomic>
#include <cmath>
#include <memory>

/////////////////////////
//
// Mesh
//
/////////////////////////
US_LammAstfvm::Mesh::Mesh( double xl, double xr, int Nelem, int Opt )
{
   int i;
   dbg_level    = US_Settings::us_debug();

   // constants
   MaxRefLev    = 20;
   MonScale     = 1;
   MonCutoff    = 1000;
   SmoothingWt  = 0.7;
   SmoothingCyl = 4;
 
   Ne      = Nelem;
   Nv      = Ne + 1;
   Eid     = new int    [ Ne ];
   RefLev  = new int    [ Ne ];
   Mark    = new int    [ Ne ];
   MeshDen = new double [ Ne ];
   x       = new double [ Nv ];

   // uniform
   if ( Opt == 0 )
   {
      for ( i = 0; i < Nv; i++ ) 
      {
         x[ i ] = xl + (double)i / (double)Ne * ( xr - xl );
      }

      for ( i = 0; i < Ne; i += 2 )  Eid[ i ]    = 1 ;
      for ( i = 1; i < Ne; i += 2 )  Eid[ i ]    = 4 ;
      for ( i = 0; i < Ne; i++ )     RefLev[ i ] = 0;
    }
}

/////////////////////////
//
// ~Mesh
//
/////////////////////////
US_LammAstfvm::Mesh::~Mesh()
{
    delete [] x;
    delete [] Eid;
    delete [] RefLev;
    delete [] MeshDen;
    delete [] Mark;
}

/////////////////////////
//
// ComputeMeshDen_D3
//
/////////////////////////
void US_LammAstfvm::Mesh::ComputeMeshDen_D3( const double* u0, const double* u1 ) const
{
   if ( Ne < 2 )
   {
      for ( int i = 0; i < Ne; i++ )
      {
         MeshDen[i] = 1.0;
      }
      return;
   }

   int     i;
   int     i2;
   double  h;

   thread_local QVector<double> D20_buf;
   thread_local QVector<double> D21_buf;
   thread_local QVector<double> D30_buf;
   thread_local QVector<double> D31_buf;
   D20_buf.resize( Ne );
   D21_buf.resize( Ne );
   D30_buf.resize( Nv );
   D31_buf.resize( Nv );
   double* D20 = D20_buf.data();
   double* D21 = D21_buf.data();
   double* D30 = D30_buf.data();
   double* D31 = D31_buf.data();
   // 2nd derivative on elems
   for ( i = 0; i < Ne; i++ )
   {
      h        = ( x[ i + 1 ] - x[ i ] ) / 2;
      i2       = i * 2; 
      D20[ i ] = ( u0[ i2 + 2 ] - 2 * u0[ i2 + 1 ] + u0[ i2 ] ) / ( h * h );
      D21[ i ] = ( u1[ i2 + 2 ] - 2 * u1[ i2 + 1 ] + u1[ i2 ] ) / ( h * h );
   }

   // 3rd derivative at nodes
   for ( i = 1; i < Nv - 1; i++ )
   {
      h        = ( x[ i + 1 ] - x[ i - 1 ] ) / 2;
      D30[ i ] = ( D20[ i ] - D20[ i - 1 ] ) / h;
      D31[ i ] = ( D21[ i ] - D21[ i - 1 ] ) / h;
   }

   // 3rd derivative on elems = average D3u at nodes
   // here use D2 to store 3rd order derivatives
   for ( i = 1; i < Ne - 1; i++ )
   {
      D20[ i ] = ( D30[ i + 1 ] + D30[ i ] ) / 2;
      D21[ i ] = ( D31[ i + 1 ] + D31[ i ] ) / 2;
   }

   D20[ 0      ] = D20[ 1 ];    // Extropolate 3rd derivative to end pts
   D21[ 0      ] = D21[ 1 ]; 
   D20[ Ne - 1 ] = D20[ Ne - 2 ];
   D21[ Ne - 1 ] = D21[ Ne - 2 ];

   // level-off and smoothing
   for ( i = 0; i < Ne; i++ )
   {
      MeshDen[i] = std::cbrt( 1.0 + MonScale * ( fabs( D20[i] ) + fabs( D21[i] ) ) );

      if ( MeshDen[ i ] > MonCutoff ) MeshDen[ i ] = MonCutoff;
   }

   Smoothing( Ne, MeshDen, SmoothingWt, SmoothingCyl );
}




////////////////////////////////////////////////////////////////////////////
//             y[i] = (1-Wt)/2 * y1 +
// Smoothing:         Wt       * y2 +   // for y1,y2,y3 unsmoothed points 
//                    (1-Wt)/2 * y3;    //  around y[i]
////////////////////////////////////////////////////////////////////////////
void US_LammAstfvm::Mesh::Smoothing( int n, double *y, double Wt, int Cycle )
{
   if ( n < 2 )
   {
      return;
   }

   int     s;
   int     i;
   double  Wt1;
   double  Wt2;
   Wt1        = 1. - Wt;                           // sum of outside pt. weights
   Wt2        = Wt1 * 0.5;                         // weight, each outside pt.

   for ( s = 0; s < Cycle; s++ )
   {
      double y1;
      double y2  = y[ 0 ];
      double y3  = y[ 1 ];

      y[ 0 ]     = Wt * y3 + Wt1 * y2;              // 1st smoothed point

      for ( i = 1; i < n - 1; i++ ) 
      {  // smooth all points except first and last
         y1         = y2;                           // cycle the 3 points
         y2         = y3;                           //  around the current one
         y3         = y[ i + 1 ];

         y[ i ]     = Wt * y2 + Wt2 * ( y1 + y3 );  // smoothed point
      }
    
      y[ n - 1 ] = Wt * y2 + Wt1 * y3;              // last smoothed point
   }
}

/////////////////////////
//
// Unrefine
//
/////////////////////////
void US_LammAstfvm::Mesh::Unrefine( double alpha )
{
   int     i;
   int     i1;
   int     Nv1;
   int     Ne1;
   double* x1;
   int*    Eid1;          // elem id
   int*    RefLev1;       // refinement level of an elem
   double* MeshDen1;      // desired mesh density

   while( 1 )
   {
      // set unref mark on each elem
      for ( i = 0; i < Ne; i++ )  Mark[ i ] = 0;

      Ne1      = Ne;

      for ( i = 0; i < Ne - 1; i++ )
      {
         if ( RefLev[ i ] == RefLev[ i + 1 ] && 
              ( Eid[ i ] / 2 ) == ( Eid[ i + 1 ] / 2 ) && 
              ( x[ i + 1 ] - x[ i     ] ) * MeshDen[ i     ] < alpha &&
              ( x[ i + 2 ] - x[ i + 1 ] ) * MeshDen[ i + 1 ] < alpha )
         {
             Mark[ i ]     = 1;
             Mark[ i + 1 ] = 1;
             Ne1 --;
             i ++; 
         } 
      }

      if ( Ne1 == Ne ) return;     // no more unrefine

      // reallocate memory for the new mesh
      Nv1      = Ne1 + 1;
      Eid1     = new int    [ Ne1 ];
      RefLev1  = new int    [ Ne1 ];
      MeshDen1 = new double [ Ne1 ];
      x1       = new double [ Nv1 ];
      
      // loop to combine eligible elem pairs
      x1[ 0 ]  = x[ 0 ];
      i1       = 0;

      for ( i = 0; i < Ne; i++ )
      {
         if ( Mark[ i ] == 1  &&  Mark[ i + 1 ] == 1 )
         {  // combine two elems
            x1[ i1 + 1 ]   = x[ i + 2 ];
            Eid1[ i1 ]     = Eid[ i ] / 2;
            RefLev1[ i1 ]  = RefLev[ i ] - 1;
            MeshDen1[ i1 ] = ( MeshDen[ i ] + MeshDen[ i + 1 ] ) / 2;
            i1++;
            i++;
         }
         
         else
         {  // no change
            x1[ i1 + 1 ]   = x[ i + 1 ];
            Eid1[ i1 ]     = Eid[ i ];
            RefLev1[ i1 ]  = RefLev[ i ];
            MeshDen1[ i1 ] = MeshDen[ i ];
            i1++;
          }
      }
       
      // delete memory for old mesh  
      delete [] x;
      delete [] Eid;
      delete [] RefLev;
      delete [] MeshDen;
      delete [] Mark;

      Ne      = Ne1;
      Nv      = Nv1;
      x       = x1;
      Eid     = Eid1;
      MeshDen = MeshDen1;
      RefLev  = RefLev1;
      Mark    = new int [ Ne1 ];

   } // while

}


/////////////////////////
//
// Refine
//
/////////////////////////
void US_LammAstfvm::Mesh::Refine( double beta )
{
   int     k;
   int     ke;
   int     Nv1;
   int     Ne1;           // number of elements
   int*    Eid1;          // element id
   int*    RefLev1;       // refinement level of an element
   double* MeshDen1;      // desired mesh density
   double* x1;
  
   while( 1 )
   {

      // set marker for elements that need to be refined
      for ( k = 0; k < Ne; k++ )
      {
         if ( ( x[ k + 1 ] - x[ k ] ) * MeshDen[ k ] > beta  &&
                RefLev[ k ] < MaxRefLev )
            Mark[ k ] = 1;

         else
            Mark[ k ] = 0;
      }

      for ( k = 0; k < Ne - 1; k++ )
      {    // RefLev differs at most 2 for nabos
         int rldiff = RefLev[ k ] - RefLev[ k + 1 ];

         if ( rldiff < (-1) )
            Mark[ k     ] = 1; 
        
         else if ( rldiff > 1 )
            Mark[ k + 1 ] = 1;
      }

      Ne1 = Ne;

      for ( k = 0; k < Ne; k++ )
         if ( Mark[ k ] == 1 ) Ne1++;
     
      if ( Ne1 == Ne ) return;     // no more elements need refine

      // allocate memory for new mesh
      Nv1      = Ne1 + 1;
      x1       = new double [ Nv1 ];
      Eid1     = new int    [ Ne1 ];
      RefLev1  = new int    [ Ne1 ];
      MeshDen1 = new double [ Ne1 ];

      ke       = 0;
      x1[ 0 ]  = x[ 0 ];

      for ( k = 0; k < Ne; k++ )
      {
         if ( Mark[ k ] == 0 )
         {     // no refine on elem-k
            x1[ ke + 1 ]   = x[ k + 1 ];
            Eid1[ ke ]     = Eid[ k ];
            RefLev1[ ke ]  = RefLev[ k ];
            MeshDen1[ ke ] = MeshDen[ k ];
            ke++;
         }
        
         else
         {      // refine k-th elem
            x1[ ke + 1 ]       = ( x[ k ] + x[ k + 1 ] ) / 2;
            Eid1[ ke ]         = Eid[ k ] * 2;
            RefLev1[ ke ]      = RefLev[ k ] + 1;
            MeshDen1[ ke ]     = MeshDen[ k ];

            x1[ ke + 2 ]       = x[ k + 1 ];
            Eid1[ ke + 1 ]     = Eid1[ ke ] + 1;
            RefLev1[ ke + 1 ]  = RefLev1[ ke ];
            MeshDen1[ ke + 1 ] = MeshDen[ k ];
            ke += 2;
         } // if 
      } // for

      delete [] x;
      delete [] Eid;
      delete [] RefLev;
      delete [] Mark;
      delete [] MeshDen;

      Ne      = Ne1;
      Nv      = Nv1;
      x       = x1;
      Eid     = Eid1;
      RefLev  = RefLev1;
      MeshDen = MeshDen1;
      Mark    = new int [ Ne1 ];
   } // while
}

/////////////////////////
//
// RefineMesh
//
/////////////////////////
void US_LammAstfvm::Mesh::RefineMesh( double *u0, double *u1, double ErrTol )
{
   const double sqrt3    = sqrt( 3.0 );
   const double onethird = 1.0 / 3.0;
   // refinement threshhold: h*|D_3u|^(1/3) > beta
   //double beta  = pow( ErrTol * 6 / ( 2 * sqrt( 3 ) / 72 ), 1. / 3. );
   // Simplify the above:
   double beta  = 6.0 * pow( ErrTol / sqrt3, onethird );

   // coarsening threshhold: h*|D_3u|^(1/3) < alpha
   double alpha = beta / 4;
//DbgLv(3) << "RefMesh: beta alpha" << beta << alpha;

   ComputeMeshDen_D3( u0, u1 );
   Smoothing        ( Ne, MeshDen, 0.7, 4 );
   Unrefine         ( alpha );
   Refine           ( beta  );
}

/////////////////////////
//
// RefineAround
//
/////////////////////////
void US_LammAstfvm::Mesh::RefineAround( double r_min, double width, double ErrTol )
{
   if ( Ne <= 0 || ErrTol <= 0.0 )
   {
      return;
   }

   const double r_max = r_min + qMax( width, 0.0 );
   const double sqrt3 = sqrt( 3.0 );
   const double beta  = 6.0 * std::cbrt( ErrTol / sqrt3 );

   for ( int k = 0; k < Ne; k++ )
   {
      if ( ( x[k + 1] >= r_min || qFuzzyCompare( x[k + 1], r_min ) ) && ( x[k] <= r_max || qFuzzyCompare( x[k], r_max ) ) )
      {
         MeshDen[k] = 1000.0;
      }
      else
      {
         MeshDen[k] = 1.0;
      }
   }

   Refine( beta );
}

/////////////////////////
//
// InitMesh
//
/////////////////////////
void US_LammAstfvm::Mesh::InitMesh( double s, double D, double w2 )
{
   if ( D <= 0.0 || s <= 0.0 || w2 <= 0.0 )
   {
      return;
   }

   int     j; 
   double  D0;
   double  nu0;
   double  nu1;
   double  nu;
   double  t;
   double  m2;
   double  b2;
   double  x2;
   double* u0;
   double* u1;

   D0  = 1.e-4;
   nu0 = s * w2 / D0;
   nu1 = s * w2 / D;

   m2  = x[ 0 ]  * x[ 0 ];
   b2  = x[ Ne ] * x[ Ne ];

   // FILE *fout;
   // fout = fopen("ti.tmp", "w");

   for ( t = 0; t < 1; t = t + 0.1 ) 
   {
      u0 = new double [ 2 * Nv - 1 ];
      u1 = new double [ 2 * Nv - 1 ];

      nu = pow( nu1, t ) * pow( nu0, 1 - t );

      for ( j = 0; j < Nv; j++ )
      {
         x2          = x[ j ] * x[ j ];
         u0[ 2 * j ] = exp( nu * ( m2 - x2 ) ) * ( nu * nu * m2 );
         u1[ 2 * j ] = exp( nu * ( x2 - b2 ) ) * ( nu * nu * b2 );
      }

      for ( j = 0; j < Ne; j++ )
      {
         x2              = ( x[ j ] + x[ j + 1 ] ) / 2;
         x2              = x2 * x2;
         u0[ 2 * j + 1 ] = exp( nu * ( m2 - x2 ) ) * ( nu * nu * m2 );
         u1[ 2 * j + 1 ] = exp( nu * ( x2 - b2 ) ) * ( nu * nu * b2 );
      }

      RefineMesh( u0, u1, 1.e-4 );

      delete [] u0;
      delete [] u1;
   }
}

// construct empty co-sedimenting data container
US_LammAstfvm::CosedData::CosedData()
{
   is_empty = true;
}

// create salt data set by solving ideal astfem equations (legacy single solute)
US_LammAstfvm::CosedData::CosedData( const US_Model& amodel, const US_SimulationParameters& asparms, US_DataIO::RawData* asim_data )
{
   dbg_level = US_Settings::us_debug();
   model     = amodel;
   simparms  = asparms;

   if ( asim_data == nullptr || amodel.coSedSolute < 0 || amodel.coSedSolute >= amodel.components.size() ||
        asim_data->scanCount() == 0 || asim_data->pointCount() < 2 )
   {
      is_empty = true;
      return;
   }

   sa_data = *asim_data;
   DbgLv( 2 ) << "SaltD: sa_data avg.temp." << sa_data.average_temperature();
   DbgLv( 2 ) << "SaltD: asim_data avg.temp." << asim_data->average_temperature();

   Nt = sa_data.scanCount();
   Nx = sa_data.pointCount();

   model.components.resize( 1 );
   model.components[ 0 ] = amodel.components[ amodel.coSedSolute ];
   model.coSedSolute     = -1;
   model.associations.clear();
   // use salt's molar concentration, if possible, for initial concentration
   double conc0                               = model.components[0].molar_concentration;
   conc0                                      = ( conc0 < 0.01 ) ? model.components[0].signal_concentration : conc0;
   conc0                                      = ( conc0 < 0.01 ) ? 2.5 : conc0;
   model.components[ 0 ].signal_concentration = conc0;

   simparms.meshType = US_SimulationParameters::ASTFEM;
   simparms.gridType = US_SimulationParameters::MOVING;

   simparms.radial_resolution        = ( sa_data.radius( Nx - 1 ) - sa_data.radius( 0 ) ) / static_cast<double>( Nx - 1 );
   simparms.firstScanIsConcentration = false;
   DbgLv( 2 ) << "SaltD: Nx" << Nx << "r0 rn ri" << sa_data.radius( 0 ) << sa_data.radius( Nx - 1 ) << simparms.radial_resolution;

   US_Astfem_RSA* astfem = new US_Astfem_RSA( model, simparms );

   astfem->setTimeInterpolation( false );
   astfem->set_debug_flag( dbg_level );

   for ( int ii = 0; ii < Nt; ii++ )
   {
      for ( int jj = 0; jj < Nx; jj++ )
      {
         sa_data.setValue( ii, jj, 0.0 );
      }
   }

   DbgLv( 2 ) << "SaltD: model comps" << model.components.size();
   DbgLv( 2 ) << "SaltD: amodel comps" << amodel.components.size();
   DbgLv( 2 ) << "SaltD: comp0 s d s_conc" << model.components[0].s << model.components[0].D
              << model.components[0].signal_concentration;
   DbgLv( 2 ) << "SaltD:fem: m b  s D  rpm" << simparms.meniscus << simparms.bottom << model.components[0].s
              << model.components[0].D << simparms.speed_step[0].rotorspeed;
   DbgLv( 2 ) << "SaltD: (0)Nt Nx" << Nt << Nx << "temperature" << sa_data.scanData[0].temperature;
   if ( dbg_level > 0 )
   {
      qDebug() << "SaltD: model";
      model.debug();
      qDebug() << "SaltD: simparms:";
      simparms.debug();
   }

   astfem->set_simout_flag( true ); // set flag to output raw simulation
   DbgLv( 2 ) << "SaltD: (2)Nx" << Nx << "r0 r1 rm rn" << sa_data.radius( 0 ) << sa_data.radius( 1 ) << sa_data.radius( Nx - 2 )
              << sa_data.radius( Nx - 1 );

   const int rc = astfem->calculate( sa_data ); // solve equations to create data

   Nt = sa_data.scanCount();
   Nx = sa_data.pointCount();
   if ( rc != 0 || Nt < 2 || Nx < 2 )
   {
      delete astfem;
      sa_data  = US_DataIO::RawData();
      Nt       = 0;
      Nx       = 0;
      is_empty = true;
      return;
   }

   DbgLv( 2 ) << "SaltD: (3)Nx" << Nx << "r0 r1 rm rn" << sa_data.radius( 0 ) << sa_data.radius( 1 ) << sa_data.radius( Nx - 2 )
              << sa_data.radius( Nx - 1 );
   DbgLv( 2 ) << "SaltD: Nt Nx" << Nt << Nx << "temp" << sa_data.scanData[0].temperature;
   DbgLv( 2 ) << "SaltD: sa sc0 sec omg" << sa_data.scanData[0].seconds << sa_data.scanData[0].omega2t;
   // Limit salt amplitudes to reasonable values
   const double maxsalt = 1e100;
   const double minsalt = -9e99;
   const double minsala = 1e-100;
   const double minsaln = -1e-100;
   int          nchg    = 0;
   for ( int ii = 0; ii < Nt; ii++ )
   {
      for ( int jj = 0; jj < Nx; jj++ )
      {
         double saltv = sa_data.value( ii, jj );
         double salta = qAbs( saltv );
         if ( ii < 2 && ( jj + 3 ) > Nx )
         {
            DbgLv( 2 ) << "SaltD:  ii jj" << ii << jj << "saltv salta" << saltv << salta;
         }

         if ( std::isnan( saltv ) )
         { // NaN
            nchg++;
            if ( jj > 0 )
            {
               saltv = sa_data.value( ii, jj - 1 );
            }
            else
            {
               saltv = 0.0;
               for ( int kk = 1; kk < Nx; kk++ )
               {
                  const double v = sa_data.value( ii, kk );
                  if ( !std::isnan( v ) )
                  {
                     saltv = v;
                     break;
                  }
               }
            }
            sa_data.setValue( ii, jj, saltv );
            DbgLv( 2 ) << "SaltD:  salt *NaN* ii jj adj-saltv" << ii << jj << saltv;
         }

         else if ( salta > maxsalt || saltv < minsalt )
         { // Amplitude too large
            nchg++;
            salta = qMin( maxsalt, qMax( minsalt, salta ) );
            saltv = saltv > 0 ? salta : -salta;
            sa_data.setValue( ii, jj, saltv );
         }

         else if ( salta < minsala )
         { // Amplitude too small
            nchg++;
            saltv = saltv >= 0.0 ? minsala : minsaln;
            sa_data.setValue( ii, jj, saltv );
         }
      }
   }
   DbgLv( 2 ) << "SaltD:  salt ampl limit changes" << nchg;

   xsVec.fill( 0.0, Nx );
   Cs0Vec.fill( 0.0, Nx );
   Cs1Vec.fill( 0.0, Nx );
   xs  = xsVec.data();
   Cs0 = Cs0Vec.data();
   Cs1 = Cs1Vec.data();

   if ( dbg_level > 2 )
   { // save a copy of the salt data set so that it may be plotted for QC
      QString safile = US_Settings::resultDir() + "/salt_data";
      QDir    dir;

      dir.mkpath( safile );
      safile    = safile + "/salt_data.RA.1.S.260.auc";
      int wstat = US_DataIO::writeRawData( safile, sa_data );

      if ( wstat != US_DataIO::OK )
      { // Report the QC write failure without interrupting the solve.
         qDebug() << "*ERROR* Unable to write salt QC data" << safile
                  << ":" << US_DataIO::errorString( wstat );
      }
   }

   delete astfem; // astfem solver no longer needed
   if ( simparms.tsobj != asparms.tsobj )
   {
      delete simparms.tsobj;
      simparms.tsobj = nullptr;
   }

   for ( int jj = 0; jj < Nx; jj++ )
   { // set salt radius array
      xs[jj] = sa_data.radius( jj );
   }
   DbgLv( 2 ) << "SaltD:  Nx" << Nx << "xs sme" << xs[0] << xs[1] << xs[2] << xs[Nx / 2 - 1] << xs[Nx / 2] << xs[Nx - 2 + 1]
              << xs[Nx - 3] << xs[Nx - 2] << xs[Nx - 1];
   is_empty = false;
}

// create salt data set by solving ideal astfem equations for explicit co-sedimenting buffer components
US_LammAstfvm::CosedData::CosedData( const US_Model&                 amodel,
                                     US_SimulationParameters         asparms,
                                     US_DataIO::RawData*             asim_data,
                                     const QList<US_CosedComponent>* cosed_comps,
                                     double                          density_in,
                                     double                          viscosity_in )
{
   dbg_level       = US_Settings::us_debug();
   model           = amodel;
   simparms        = std::move( asparms );
   dens            = density_in;
   visc            = viscosity_in;
   meniscus        = simparms.meniscus;
   bottom          = simparms.bottom;
   bottom_position = simparms.bottom_position;
   rotorcoeffs[0]  = simparms.rotorcoeffs[0];
   rotorcoeffs[1]  = simparms.rotorcoeffs[1];
   band_forming    = simparms.band_forming;
   overlay_volume  = simparms.band_forming ? simparms.band_volume : 0.0;
   cp_angle        = simparms.cp_angle;
   cp_pathlen      = simparms.cp_pathlen;
   temperature     = simparms.temperature;
   speed_step      = simparms.speed_step;

   if ( cosed_comps != nullptr )
   {
      cosed_components = normalizeSedComponents( *cosed_comps );
   }

   if ( asim_data == nullptr || model.components.isEmpty() || asim_data->scanCount() == 0 || asim_data->pointCount() < 2 ||
        simparms.speed_step.size() > 1 || simparms.sim_speed_prof.size() > 1 )
   {
      is_empty = true;
      return;
   }

   sa_data = *asim_data;
   Nt      = sa_data.scanCount();
   Nx      = sa_data.pointCount();

   model.components.resize( 1 );
   model.coSedSolute = -1;
   model.associations.clear();

   // Preserve small legitimate concentrations; only fall back to signal_concentration when molar == 0
   double conc0 = model.components[0].molar_concentration;
   if ( conc0 == 0.0 )
   {
      conc0 = model.components[0].signal_concentration;
   }
   model.components[0].signal_concentration = conc0;

   // Solve the salt table on a local copy so CosedData::simparms retains the caller's
   // original simpoints/sim_speed_prof for is_suitable(), any caller-supplied tsobj is
   // preserved and honored, and only a newly allocated TimeState is freed.
   US_SimulationParameters rsa_simparms  = simparms;
   US_TimeState* const     caller_tsobj  = rsa_simparms.tsobj;
   rsa_simparms.meshType                 = US_SimulationParameters::ASTFEM;
   rsa_simparms.gridType                 = US_SimulationParameters::MOVING;
   rsa_simparms.radial_resolution        = ( sa_data.radius( Nx - 1 ) - sa_data.radius( 0 ) ) / static_cast<double>( Nx - 1 );
   rsa_simparms.firstScanIsConcentration = false;

   US_Astfem_RSA astfem( model, rsa_simparms );
   astfem.setTimeInterpolation( false );
   astfem.set_debug_flag( dbg_level );

   US_Buffer base_buf;
   base_buf.viscosity   = viscosity_in;
   base_buf.density     = density_in;
   base_buf.manual      = true;
   base_buf.description = QStringLiteral( "Cosed Buffer Base" );
   astfem.set_buffer( base_buf );
   astfem.set_simout_flag( true );
   astfem.set_clamp_final_step( true );

   // A slow salt's moving mesh step can exceed the whole run.  When band-forming,
   // cap the step so that the salt diffuses at most three simulation point spacings
   // h = ( bottom - meniscus ) / simpoints in it (sqrt( 2 D dt ) <= 3 h), within 5
   // to 600 s.  A uniform salt has no sharp step to resolve:  200 s, the solver's
   // own step limit, is enough there.  Only longer steps are capped;  their cell
   // Peclet number is small, so the fixed mesh suits.
   const double salt_D = model.components[0].D;
   if ( salt_D > 0.0 && rsa_simparms.simpoints > 0 )
   {
      double salt_max_dt = 200.0;
      if ( rsa_simparms.band_forming )
      {
         const double h = ( rsa_simparms.bottom - rsa_simparms.meniscus ) / static_cast<double>( rsa_simparms.simpoints );
         salt_max_dt    = qBound( 5.0, 4.5 * h * h / salt_D, 600.0 );
      }
      astfem.set_max_dt( salt_max_dt );
   }

   for ( int ii = 0; ii < Nt; ii++ )
   {
      for ( int jj = 0; jj < Nx; jj++ )
      {
         sa_data.setValue( ii, jj, 0.0 );
      }
   }

   const int                     rc = astfem.calculate( sa_data, cosed_components );
   std::unique_ptr<US_TimeState> ts_guard( rsa_simparms.tsobj != caller_tsobj ? rsa_simparms.tsobj : nullptr );
   rsa_simparms.tsobj = nullptr;
   Nt                 = sa_data.scanCount();
   Nx                 = sa_data.pointCount();
   if ( rc != 0 || Nt < 2 || Nx < 2 )
   {
      cosed_comp_data.clear();
      sa_data  = US_DataIO::RawData();
      Nt       = 0;
      Nx       = 0;
      is_empty = true;
      return;
   }

   constexpr double max_salt = 1e100;
   constexpr double min_salt = -9e99;
   for ( int ii = 0; ii < Nt; ii++ )
   {
      for ( int jj = 0; jj < Nx; jj++ )
      {
         double saltv = sa_data.value( ii, jj );
         if ( std::isnan( saltv ) )
         {
            saltv = 0.0;
            if ( jj > 0 )
            {
               saltv = sa_data.value( ii, jj - 1 );
            }
            else
            {
               for ( int kk = 1; kk < Nx; kk++ )
               {
                  const double v = sa_data.value( ii, kk );
                  if ( !std::isnan( v ) )
                  {
                     saltv = v;
                     break;
                  }
               }
            }
            sa_data.setValue( ii, jj, saltv );
         }
         else if ( saltv > max_salt )
         {
            sa_data.setValue( ii, jj, max_salt );
         }
         else if ( saltv < min_salt )
         {
            sa_data.setValue( ii, jj, min_salt );
         }
      }
   }

   const QString key    = !model.components[0].analyteGUID.isEmpty() ? QStringLiteral( "G:" ) + model.components[0].analyteGUID
                                                                     : QStringLiteral( "N:" ) + model.components[0].name;
   cosed_comp_data[key] = sa_data;
   is_empty             = false;
}

US_LammAstfvm::CosedData::~CosedData()
{
   xsVec.clear();
   Cs0Vec.clear();
   Cs1Vec.clear();
}

std::unique_ptr<US_LammAstfvm::CosedData> US_LammAstfvm::CosedData::create(
   const US_Model&                                   model,
   const US_SimulationParameters&                    simparams,
   US_DataIO::RawData*                               auc_data,
   const US_Buffer&                                  buffer,
   QString*                                          error,
   const std::function<bool( const QString& name )>& proceed )
{
   if ( error != nullptr )
   {
      error->clear();
   }
   auto fail = [error]( const QString& text )
   {
      if ( error != nullptr )
      {
         *error = text;
      }
      return std::unique_ptr<CosedData>();
   };

   const US_Math_BF::CosedPartition part = US_Math_BF::partition_cosed_components( buffer.cosed_component );
   if ( !part.is_valid )
   {
      return fail( QObject::tr( "A co-sedimenting buffer component is listed twice in one layer." ) );
   }
   if ( part.sed_comps.isEmpty() )
   {
      return nullptr;
   }

   const QList<US_CosedComponent> sed_comps = normalizeSedComponents( buffer.cosed_component );
   if ( sed_comps.isEmpty() )
   {
      return nullptr;
   }
   if ( simparams.speed_step.size() > 1 || simparams.sim_speed_prof.size() > 1 )
   {
      return fail( QObject::tr( "Multi-speed simulations with co-sedimenting buffer components are not yet supported." ) );
   }
   if ( auc_data == nullptr || auc_data->scanCount() == 0 || auc_data->pointCount() < 2 )
   {
      return fail( QObject::tr( "No simulation scans to build the co-sedimenting data for." ) );
   }

   // One table per component is stored under its key: two components may not share one
   QSet<QString> keys;
   for ( const US_CosedComponent& cosed_comp : sed_comps )
   {
      const QString key = cosedCompKey( cosed_comp );
      if ( keys.contains( key ) )
      {
         return fail(
            QObject::tr( "Co-sedimenting buffer components \"%1\" and another share the same GUID." ).arg( cosed_comp.name ) );
      }
      keys.insert( key );
   }

   double base_density   = 0.0;
   double base_viscosity = 0.0;
   effectiveBaseProperties( part, buffer, simparams.temperature, base_density, base_viscosity );

   US_Model cosed_model    = model;
   cosed_model.coSedSolute = -1;
   cosed_model.associations.clear();
   cosed_model.components.clear();

   US_Model cosed_model_tmp    = model;
   cosed_model_tmp.coSedSolute = -1;
   cosed_model_tmp.associations.clear();

   US_Math2::SolutionData sol_data;
   sol_data.density   = base_density;
   sol_data.viscosity = base_viscosity;
   sol_data.manual    = false; // effective base buffer properties are 20 C-referenced

   QMap<QString, US_DataIO::RawData> comp_data;
   std::unique_ptr<CosedData>        target_csd;
   for ( const US_CosedComponent& cosed_comp : sed_comps )
   {
      if ( proceed && !proceed( cosed_comp.name ) )
      {
         return nullptr;
      }

      US_Model::SimulationComponent tmp;
      tmp.name                 = cosed_comp.name;
      tmp.analyteGUID          = cosed_comp.GUID;
      tmp.molar_concentration  = cosed_comp.concentration_offset + cosed_comp.conc;
      tmp.signal_concentration = tmp.molar_concentration;
      tmp.vbar20               = cosed_comp.vbar;
      tmp.f_f0                 = 0.0;
      tmp.analyte_type         = 4;

      sol_data.vbar20 = cosed_comp.vbar;
      sol_data.vbar   = cosed_comp.vbar;
      US_Math2::data_correction( simparams.temperature, sol_data );

      tmp.s = ( std::isfinite( sol_data.s20w_correction ) && std::abs( sol_data.s20w_correction ) > 1.0e-12 )
                 ? ( cosed_comp.s_coeff / sol_data.s20w_correction )
                 : 0.0;
      tmp.D = ( std::isfinite( sol_data.D20w_correction ) && sol_data.D20w_correction > 0.0 )
                 ? ( cosed_comp.d_coeff / sol_data.D20w_correction )
                 : 0.0;

      cosed_model.components << tmp;

      cosed_model_tmp.components.clear();
      cosed_model_tmp.components << tmp;
      cosed_model_tmp.update_coefficients();

      target_csd.reset( new CosedData( cosed_model_tmp, simparams, auc_data, &sed_comps, base_density, base_viscosity ) );
      if ( target_csd->is_empty )
      {
         return fail( QObject::tr( "The simulation of co-sedimenting component \"%1\" failed." ).arg( cosed_comp.name ) );
      }
      comp_data[cosedCompKey( cosed_comp )] = target_csd->sa_data;
   }

   cosed_model.update_coefficients();
   target_csd->model           = cosed_model;
   target_csd->cosed_comp_data = comp_data;
   target_csd->cosed_comp_data.detach();
   target_csd->sa_data = comp_data.first();
   return target_csd;
}

namespace
{
bool hasPopulatedSpeedProf( const QVector<US_SimulationParameters::SimSpeedProf>& prof )
{
   if ( prof.isEmpty() )
   {
      return false;
   }
   if ( prof.size() == 1 )
   {
      const US_SimulationParameters::SimSpeedProf& p = prof[0];
      if ( p.rpm_timestate.isEmpty() && p.w2t_timestate.isEmpty() && qFuzzyCompare( 1.0 + p.acceleration, 1.0 + 400.0 ) &&
           qFuzzyIsNull( p.w2t_b_accel ) && qFuzzyIsNull( p.w2t_e_accel ) && qFuzzyIsNull( p.w2t_e_step ) &&
           qFuzzyIsNull( p.avg_speed ) && p.rotorspeed == 0 && p.duration == 0 && p.time_b_accel == 0 && p.time_e_accel == 0 &&
           p.time_f_scan == 0 && p.time_l_scan == 0 && p.time_e_step == 0 )
      {
         return false;
      }
   }
   return true;
}

bool speedProfEqual( const QVector<US_SimulationParameters::SimSpeedProf>& a_prof,
                     const QVector<US_SimulationParameters::SimSpeedProf>& b_prof )
{
   const bool a_pop = hasPopulatedSpeedProf( a_prof );
   const bool b_pop = hasPopulatedSpeedProf( b_prof );
   if ( a_pop != b_pop )
   {
      return false;
   }
   if ( !a_pop )
   {
      return true;
   }
   if ( a_prof.size() != b_prof.size() )
   {
      return false;
   }
   for ( int ii = 0; ii < a_prof.size(); ii++ )
   {
      const auto& a = a_prof[ii];
      const auto& b = b_prof[ii];
      if ( !qFuzzyCompare( 1.0 + a.acceleration, 1.0 + b.acceleration ) ||
           !qFuzzyCompare( 1.0 + a.w2t_b_accel, 1.0 + b.w2t_b_accel ) ||
           !qFuzzyCompare( 1.0 + a.w2t_e_accel, 1.0 + b.w2t_e_accel ) || !qFuzzyCompare( 1.0 + a.w2t_e_step, 1.0 + b.w2t_e_step ) ||
           !qFuzzyCompare( 1.0 + a.avg_speed, 1.0 + b.avg_speed ) || a.rotorspeed != b.rotorspeed || a.duration != b.duration ||
           a.time_b_accel != b.time_b_accel || a.time_e_accel != b.time_e_accel || a.time_f_scan != b.time_f_scan ||
           a.time_l_scan != b.time_l_scan || a.time_e_step != b.time_e_step )
      {
         return false;
      }
      if ( a.rpm_timestate.size() != b.rpm_timestate.size() || a.w2t_timestate.size() != b.w2t_timestate.size() )
      {
         return false;
      }
      for ( int jj = 0; jj < a.rpm_timestate.size(); jj++ )
      {
         if ( !qFuzzyCompare( 1.0 + a.rpm_timestate[jj], 1.0 + b.rpm_timestate[jj] ) )
         {
            return false;
         }
      }
      for ( int jj = 0; jj < a.w2t_timestate.size(); jj++ )
      {
         if ( !qFuzzyCompare( 1.0 + a.w2t_timestate[jj], 1.0 + b.w2t_timestate[jj] ) )
         {
            return false;
         }
      }
   }
   return true;
}
} // namespace

bool US_LammAstfvm::CosedData::is_suitable( const US_SimulationParameters& sp, const US_Buffer& buffer, double t_end ) const
{
   const US_Math_BF::CosedPartition part = US_Math_BF::partition_cosed_components( buffer.cosed_component );
   if ( !part.is_valid || part.sed_comps.isEmpty() )
   {
      return false;
   }

   double base_density   = 0.0;
   double base_viscosity = 0.0;
   effectiveBaseProperties( part, buffer, sp.temperature, base_density, base_viscosity );
   return is_suitable( sp, normalizeSedComponents( buffer.cosed_component ), base_density, base_viscosity, t_end, sp.temperature );
}

bool US_LammAstfvm::CosedData::is_suitable( const US_SimulationParameters&  sp,
                                            const QList<US_CosedComponent>& sed_comps,
                                            double                          base_density,
                                            double                          base_viscosity,
                                            double                          t_end,
                                            double                          temp ) const
{
   if ( is_empty || sed_comps.isEmpty() || cosed_components.size() != sed_comps.size() ||
        cosed_comp_data.size() != sed_comps.size() )
   {
      return false;
   }

   const double overlay_vol = sp.band_forming ? sp.band_volume : 0.0;
   if ( !qFuzzyCompare( meniscus, sp.meniscus ) || !qFuzzyCompare( bottom, sp.bottom ) ||
        !qFuzzyCompare( bottom_position, sp.bottom_position ) || !qFuzzyCompare( rotorcoeffs[0], sp.rotorcoeffs[0] ) ||
        !qFuzzyCompare( rotorcoeffs[1], sp.rotorcoeffs[1] ) || band_forming != sp.band_forming ||
        !qFuzzyCompare( overlay_volume, overlay_vol ) || !qFuzzyCompare( cp_angle, sp.cp_angle ) ||
        !qFuzzyCompare( cp_pathlen, sp.cp_pathlen ) || !qFuzzyCompare( 1.0 + temperature, 1.0 + temp ) ||
        !qFuzzyCompare( dens, base_density ) || !qFuzzyCompare( visc, base_viscosity ) )
   {
      return false;
   }

   if ( simparms.simpoints != sp.simpoints )
   {
      return false;
   }

   if ( !speedProfEqual( simparms.sim_speed_prof, sp.sim_speed_prof ) )
   {
      return false;
   }

   if ( speed_step.size() != sp.speed_step.size() )
   {
      return false;
   }
   for ( int ii = 0; ii < speed_step.size(); ii++ )
   {
      const auto& a = speed_step[ii];
      const auto& b = sp.speed_step[ii];
      if ( a.rotorspeed != b.rotorspeed || a.acceleration != b.acceleration || a.acceleration_flag != b.acceleration_flag ||
           a.duration_hours != b.duration_hours || a.duration_minutes != b.duration_minutes || a.delay_hours != b.delay_hours ||
           !qFuzzyCompare( 1.0 + a.delay_minutes, 1.0 + b.delay_minutes ) || a.time_first != b.time_first ||
           a.time_last != b.time_last || !qFuzzyCompare( 1.0 + a.w2t_first, 1.0 + b.w2t_first ) )
      {
         return false;
      }
   }

   for ( int ii = 0; ii < sed_comps.size(); ii++ )
   {
      if ( !( cosed_components[ii] == sed_comps[ii] ) || cosed_components[ii].GUID != sed_comps[ii].GUID )
      {
         return false;
      }

      const QString key = cosedCompKey( sed_comps[ii] );
      auto          it  = cosed_comp_data.constFind( key );
      if ( it == cosed_comp_data.constEnd() )
      {
         return false;
      }
      const US_DataIO::RawData& sdata = it.value();
      if ( sdata.scanData.size() < 2 || sdata.xvalues.size() < 2 )
      {
         return false;
      }
      if ( t_end > 0.0 && sdata.scanData.constLast().seconds < t_end - 1.0e-6 )
      {
         return false;
      }
   }

   return true;
}

void US_LammAstfvm::CosedData::initSalt()
{
   if ( sa_data.scanCount() < 2 || Nx <= 0 )
   {
      return;
   }

   t0  = sa_data.scanData[0].seconds; // times of 1st 2 salt scans
   t1  = sa_data.scanData[1].seconds;
   scn = 2;                       // index to next scan to use
   Nt  = sa_data.scanCount() - 2; // scan count less two used here

   for ( int j = 0; j < Nx; j++ )
   { // get 1st two salt arrays from 1st two salt scans
      Cs0[j] = sa_data.value( 0, j );
      Cs1[j] = sa_data.value( 1, j );
   }
   int k = Nx / 2;
   int n = Nx - 1;
   DbgLv( 2 ) << "initSalt: t0 t1" << t0 << t1;
   DbgLv( 2 ) << "initSalt:  xs Cs0 Cs1 j" << xs[0] << Cs0[0] << Cs1[0] << 0;
   DbgLv( 2 ) << "initSalt:  xs Cs0 Cs1 j" << xs[k] << Cs0[k] << Cs1[k] << k;
   DbgLv( 2 ) << "initSalt:  xs Cs0 Cs1 j" << xs[n] << Cs0[n] << Cs1[n] << n;
}

void US_LammAstfvm::CosedData::InterpolateCSalt( int N, const double* x, double t, double* Csalt )
{
   if ( N <= 0 || x == nullptr || Csalt == nullptr || Nx < 2 || Cs0 == nullptr || Cs1 == nullptr || xs == nullptr )
   {
      return;
   }

   double* tmp;
   DbgLv( 2 ) << "SaltD:ntrp:  N t t1 Nt Nx" << N << t << t1 << Nt << Nx << "Cs0N Cs1N" << Cs0[Nx - 1] << Cs1[Nx - 1];

   while ( ( t1 < t ) && ( Nt > 0 ) )
   { // walk down salt scans until we are straddling desired time value
      t0  = t1;
      tmp = Cs0;
      Cs0 = Cs1;
      Cs1 = tmp; // swap Cs0 and Cs1

      t1 = sa_data.scanData[scn].seconds;

      for ( int j = 0; j < Nx; j++ )
      {
         Cs1[j] = sa_data.value( scn, j );
      }

      Nt--; // Nt = time level left
      scn++;
      DbgLv( 3 ) << "SaltD:ntrp:      0 t 1" << t0 << t << t1 << "  N s" << Nt << scn;
   }
   DbgLv( 2 ) << "SaltD:ntrp:   t0 t t1" << t0 << t << t1 << "  Nt scn" << Nt << scn;

   // interpolate between t0 and t1
   double et1 = ( t1 > t0 ) ? qBound( 0.0, ( t - t0 ) / ( t1 - t0 ), 1.0 ) : ( ( t >= t1 ) ? 1.0 : 0.0 );
   double et0 = 1.0 - et1;

   // interpolate between xs[k-1] and xs[k]
   int k  = 1;
   int    Lx = Nx - 1;

   for ( int j = 0; j < N; j++ ) // loop for all x[m]
   {
      double xj = x[j];
      while ( xj > xs[k] && k < Lx )
      {
         k++; // radial point
      }

      // linear interpolation
      int          m   = k - 1;
      const double dx  = xs[k] - xs[m];
      double       xik = ( dx > 0.0 ) ? qBound( 0.0, ( xj - xs[m] ) / dx, 1.0 ) : 0.0;
      double       xim = 1.0 - xik;
      // interpolate linearly in both time and radius
      Csalt[j]         = et0 * ( xim * Cs0[m] + xik * Cs0[k] ) + et1 * ( xim * Cs1[m] + xik * Cs1[k] );
   }

   DbgLv( 2 ) << "SaltD:ntrp:  scn" << scn << "N Nx" << N << Nx << "Csalt0 CsaltM CsaltN" << Csalt[0] << Csalt[N / 2]
              << Csalt[N - 1];
   DbgLv( 2 ) << "SaltD:ntrp:    Cs00 Cs0M Cs0N" << Cs0[0] << Cs0[Nx / 2] << Cs0[Nx - 1];
   DbgLv( 2 ) << "SaltD:ntrp:    Cs10 Cs1M Cs1N" << Cs1[0] << Cs1[Nx / 2] << Cs1[Nx - 1];
}

void US_LammAstfvm::CosedData::InterpolateCCosed( int N, const double* x, double t, double* DensCosed, double* ViscCosed ) const
{
   if ( N <= 0 || x == nullptr || DensCosed == nullptr || ViscCosed == nullptr )
   {
      return;
   }

   for ( const US_Model::SimulationComponent& comp : model.components )
   {
      const QString key =
         !comp.analyteGUID.isEmpty() ? QStringLiteral( "G:" ) + comp.analyteGUID : QStringLiteral( "N:" ) + comp.name;
      auto cit = cosed_comp_data.constFind( key );
      if ( cit == cosed_comp_data.constEnd() && !comp.analyteGUID.isEmpty() )
      {
         cit = cosed_comp_data.constFind( comp.analyteGUID );
      }
      if ( cit == cosed_comp_data.constEnd() )
      {
         continue;
      }

      const US_DataIO::RawData& sdata  = cit.value();
      const int                 nscans = static_cast<int>( sdata.scanData.size() );
      const int                 Lx     = static_cast<int>( sdata.xvalues.size() );
      if ( nscans < 2 || Lx < 2 )
      {
         continue;
      }

      double scan_t0  = sdata.scanData.at( 0 ).seconds;
      double scan_t1  = sdata.scanData.at( 1 ).seconds;
      int    scan_idx = 2;
      while ( ( scan_t1 < t ) && ( scan_idx < nscans ) )
      {
         scan_t0 = scan_t1;
         scan_t1 = sdata.scanData.at( scan_idx ).seconds;
         scan_idx++;
      }

      if ( sdata.scanData.at( scan_idx - 2 ).rvalues.size() < Lx || sdata.scanData.at( scan_idx - 1 ).rvalues.size() < Lx )
      {
         continue;
      }

      const double* cs_prev = sdata.scanData.at( scan_idx - 2 ).rvalues.constData();
      const double* cs_curr = sdata.scanData.at( scan_idx - 1 ).rvalues.constData();
      const double* rxs     = sdata.xvalues.constData();

      double        et1 = 0.0;
      if ( scan_t1 > scan_t0 )
      {
         et1 = qBound( 0.0, ( t - scan_t0 ) / ( scan_t1 - scan_t0 ), 1.0 );
      }
      else if ( t >= scan_t1 )
      {
         et1 = 1.0;
      }
      const double et0 = 1.0 - et1;

      double       dens_coeff[6] = { 0.0 };
      double       visc_coeff[6] = { 0.0 };
      for ( const US_CosedComponent& cosed_comp : cosed_components )
      {
         const bool matched = !comp.analyteGUID.isEmpty() ? ( cosed_comp.GUID == comp.analyteGUID )
                                                          : ( cosed_comp.GUID.isEmpty() && cosed_comp.name == comp.name );
         if ( matched )
         {
            for ( int iii = 0; iii < 6; iii++ )
            {
               dens_coeff[iii] = cosed_comp.dens_coeff[iii];
               visc_coeff[iii] = cosed_comp.visc_coeff[iii];
            }
            break;
         }
      }

      int k = 1;
      for ( int jf = 0; jf < N; jf++ )
      {
         const double xj = x[jf];
         while ( k < Lx - 1 && xj > rxs[k] )
         {
            k++;
         }

         const int    m   = k - 1;
         const double dx  = rxs[k] - rxs[m];
         const double xik = ( dx > 0.0 ) ? qBound( 0.0, ( xj - rxs[m] ) / dx, 1.0 ) : 0.0;
         const double xim = 1.0 - xik;

         double       Cm = et0 * ( xim * cs_prev[m] + xik * cs_prev[k] ) + et1 * ( xim * cs_curr[m] + xik * cs_curr[k] );
         if ( !std::isfinite( Cm ) || Cm < 0.0 )
         {
            Cm = 0.0;
         }

         const double Cm_root   = std::sqrt( Cm );
         const double Cm_square = Cm * Cm;
         const double Cm_cubic  = Cm * Cm_square;
         const double Cm_quad   = Cm * Cm_cubic;

         const double rho = Cm_root * dens_coeff[1] + Cm * dens_coeff[2] + Cm_square * dens_coeff[3] + Cm_cubic * dens_coeff[4] +
                            Cm_quad * dens_coeff[5];
         const double phi = Cm_root * visc_coeff[1] + Cm * visc_coeff[2] + Cm_square * visc_coeff[3] + Cm_cubic * visc_coeff[4] +
                            Cm_quad * visc_coeff[5];
         DensCosed[jf] += rho;
         ViscCosed[jf] += phi;
      }
   }
}


// construct Lamm solver for finite volume method
US_LammAstfvm::US_LammAstfvm( US_Model&                rmodel,
                              US_SimulationParameters& rsimparms,
                              QObject*                 parent /*=0*/ )
   : QObject( parent ), model( rmodel ), simparams( rsimparms )
{
   comp_x   = 0;           // initial model component index
   saltdata = nullptr;     // made only for a co-sedimenting model it solves

   dbg_level       = US_Settings::us_debug();
   stopFlag        = false;
   movieFlag       = false;
   const double speed = simparams.speed_step.isEmpty() ? 0.0 : simparams.speed_step[0].rotorspeed;
   // Callers pass simparams.meniscus and simparams.bottom already stretched for
   // the dataset's initial speed step (matching US_Astfem_RSA, Band_Forming_Gradient, and CosedData).
   param_m            = simparams.meniscus;
   param_b            = simparams.bottom;
   param_w2           = sq( speed * M_PI / 30.0 );
   param_w2_t0        = param_w2;
   param_w2_t0dt      = param_w2;
   DbgLv( 2 ) << "LFvm: m b w2" << param_m << param_b << param_w2;

   MeshSpeedFactor = 1;    // default mesh moving option
   MeshRefineOpt   = 1;    // default mesh refinement option

   NonIdealCaseNo  = 0;    // default case: ideal with constant s, D

   sigma           = 0.;   // default: s=s_0
   delta           = 0.;   // default: D=D_0
   density         = DENS_20W;
   compressib      = 0.0;
   d_coeff[ 0 ]    = DENS_20W;
   v_coeff[ 0 ]    = VISC_20W;
   for ( int ii = 1; ii < 6; ii++ )
   {
      d_coeff[ ii ]   = 0.0;
      v_coeff[ ii ]   = 0.0;
   }

   //err_tol         = 1.0e-4;
   err_tol         = 1.0e-5;
}

// destroy
US_LammAstfvm::~US_LammAstfvm()
{
   set_bfg( nullptr, false );
   set_csd( nullptr, false );
}

void US_LammAstfvm::set_bfg( US_Math_BF::Band_Forming_Gradient* bfg, bool owned )
{
   if ( owns_bfg && bandFormingGradient != bfg )
   {
      delete bandFormingGradient;
   }
   bandFormingGradient = bfg;
   owns_bfg            = owned && ( bfg != nullptr );
}

void US_LammAstfvm::set_csd( CosedData* csd, bool owned )
{
   if ( owns_saltdata && saltdata != csd )
   {
      delete saltdata;
   }
   saltdata      = csd;
   owns_saltdata = owned && ( csd != nullptr );
}

QString US_LammAstfvm::cosedCompKey( const US_CosedComponent& comp )
{
   return !comp.GUID.isEmpty() ? QStringLiteral( "G:" ) + comp.GUID : QStringLiteral( "N:" ) + comp.name;
}

QList<US_CosedComponent> US_LammAstfvm::normalizeSedComponents( const QList<US_CosedComponent>& comps )
{
   QMap<QString, int> name_counts;
   for ( const US_CosedComponent& cc : comps )
   {
      name_counts[cc.name]++;
   }

   QList<US_CosedComponent>         to_split;
   QMap<QString, US_CosedComponent> already_normalized;
   for ( const US_CosedComponent& cc : comps )
   {
      if ( name_counts.value( cc.name ) == 1 && cc.concentration_offset != 0.0 )
      {
         if ( cc.s_coeff != 0.0 )
         {
            already_normalized.insert( cc.name, cc );
         }
      }
      else
      {
         to_split.append( cc );
      }
   }

   QMap<QString, US_CosedComponent> upper_cosed;
   QMap<QString, US_CosedComponent> lower_cosed;
   QMap<QString, US_CosedComponent> equal_cosed;
   US_Buffer::split_cosed_layers( to_split, upper_cosed, lower_cosed, equal_cosed );

   QMap<QString, US_CosedComponent> normalized_map = already_normalized;
   for ( auto it = upper_cosed.constBegin(); it != upper_cosed.constEnd(); ++it )
   {
      if ( it.value().s_coeff != 0.0 )
      {
         normalized_map.insert( it.key(), it.value() );
      }
   }
   for ( auto it = lower_cosed.constBegin(); it != lower_cosed.constEnd(); ++it )
   {
      if ( it.value().s_coeff != 0.0 )
      {
         normalized_map.insert( it.key(), it.value() );
      }
   }
   for ( auto it = equal_cosed.constBegin(); it != equal_cosed.constEnd(); ++it )
   {
      if ( it.value().s_coeff != 0.0 )
      {
         US_CosedComponent eq    = it.value();
         eq.overlaying           = false;
         eq.concentration_offset = eq.conc;
         eq.conc                 = 0.0;
         normalized_map.insert( it.key(), eq );
      }
   }

   return normalized_map.values();
}

void US_LammAstfvm::effectiveBaseProperties( const US_Math_BF::CosedPartition& part,
                                             const US_Buffer&                  buffer,
                                             double                            temperature,
                                             double&                           base_density,
                                             double&                           base_viscosity )
{
   double dens_wt = DENS_20W;
   double visc_wt = VISC_20W;
   if ( buffer.manual && ( part.base_density == 0.0 || part.base_viscosity == 0.0 ) )
   {
      US_Math2::water_properties( temperature, dens_wt, visc_wt );
   }

   // part.base_density / part.base_viscosity are 20 C-referenced (coefficient[0]);
   // fallback to buffer.density / buffer.viscosity when manual == true is already at run temp.
   base_density   = ( part.base_density != 0.0 )
                       ? part.base_density
                       : ( ( buffer.manual && dens_wt > 0.0 ) ? ( buffer.density * DENS_20W / dens_wt ) : buffer.density );
   base_viscosity = ( part.base_viscosity != 0.0 )
                       ? part.base_viscosity
                       : ( ( buffer.manual && visc_wt > 0.0 ) ? ( buffer.viscosity * VISC_20W / visc_wt ) : buffer.viscosity );
}

// primary method to calculate solutions for all species
int US_LammAstfvm::calculate( US_DataIO::RawData& sim_data )
{
   if ( !model.associations.isEmpty() )
   {
      qDebug() << "US_LammAstfvm::calculate: interacting models (model.associations) are not supported by ASTFVM";
      return 1;
   }

   if ( model.components.isEmpty() || sim_data.scanData.isEmpty() || sim_data.xvalues.isEmpty() || simparams.speed_step.isEmpty() )
   {
      qDebug() << "US_LammAstfvm::calculate: no model components, scans, radii or speed steps";
      return 1;
   }

   if ( !cosed_components.isEmpty() && !US_Math_BF::partition_cosed_components( cosed_components ).is_valid )
   {
      return 1; // a component listed twice in one layer: the gradients cannot be formed
   }

   auc_data = &sim_data;

   // use given data to create form for internal data; zero initial concs.
   load_mfem_data( sim_data, af_data, true );

   // set up to report progress to any listener (e.g., us_astfem_sim)
   int nsteps = af_data.scan.size() * model.components.size();

   if ( model.coSedSolute >= 0 )
   {  // for co-sedimenting, reduce total steps by one scan
      nsteps    -= af_data.scan.size();
   }

#ifndef NO_DB
   emit calc_start( nsteps );
   if ( qApp != nullptr && QThread::currentThread() == qApp->thread() )
   {
      qApp->processEvents();
   }
#endif

   // The solver steps through the rotor speed second by second. Without a
   //  timestate (data that has none, or simulation parameters built from speed
   //  steps alone) make one from the speed steps, as the 2DSA does.
   rpm_timestate.clear();
   w2t_timestate.clear();

   bool has_nonzero_speed = false;
   for ( const auto& step : simparams.speed_step )
   {
      if ( step.rotorspeed > 0 )
      {
         has_nonzero_speed = true;
         break;
      }
   }

   // writetimestate() has one record per whole second of the speed steps, and
   // the first is at rest: under one second there is no speed to read back.
   double total_seconds = 0.0;
   for ( const auto& step : simparams.speed_step )
   {
      total_seconds += ( step.duration_hours * 3600.0 ) + ( step.duration_minutes * 60.0 );
   }
   const bool has_duration = std::isfinite( total_seconds ) && total_seconds >= 1.0;

   if ( has_nonzero_speed )
   {
      static QMutex timestate_mutex;
      QMutexLocker  lock( &timestate_mutex );

      auto          flatten_speed_prof = [&]( const QVector<US_SimulationParameters::SimSpeedProf>& speed_prof )
      {
         if ( speed_prof.isEmpty() )
         {
            return;
         }
         const int timestate_size = speed_prof.last().time_e_step;
         if ( timestate_size > 0 )
         {
            rpm_timestate.reserve( timestate_size );
            w2t_timestate.reserve( timestate_size );
         }
         for ( int j = 0; j < speed_prof.size(); j++ )
         {
            const auto& ssp = speed_prof[j];
            const int   n   = qMin( ssp.rpm_timestate.size(), ssp.w2t_timestate.size() );
            for ( int i = 0; i < n; i++ )
            {
               if ( timestate_size > 0 && rpm_timestate.size() >= timestate_size )
               {
                  break;
               }
               rpm_timestate.append( ssp.rpm_timestate[i] );
               w2t_timestate.append( ssp.w2t_timestate[i] );
            }
         }
      };

      bool have_timestate = !simparams.sim_speed_prof.isEmpty();
      for ( const auto& ssp : simparams.sim_speed_prof )
      {
         have_timestate = have_timestate && !ssp.rpm_timestate.isEmpty() && !ssp.w2t_timestate.isEmpty();
      }

      if ( have_timestate )
      {
         flatten_speed_prof( simparams.sim_speed_prof );
      }
      else if ( has_duration || simparams.speed_step[0].rotorspeed <= 0 )
      {
         bool any_no_accel = false;
         bool any_accel    = false;
         for ( const auto& step : simparams.speed_step )
         {
            if ( step.acceleration_flag )
            {
               any_accel = true;
            }
            else
            {
               any_no_accel = true;
            }
         }

         if ( any_no_accel )
         {
            // Synthesize the per-second speed profile locally so
            // acceleration_flag == false is honored without changing shared
            // writetimestate()/ssProfFromTimeState() (ssProfFromTimeState
            // collapses instant multi-speed jumps into a single step).
            double duration   = 0.0;
            double omega2t    = 0.0;
            double prvs_speed = 0.0;
            double rpm        = 0.0;
            double accel_rate = 0.0;
            if ( any_accel && !simparams.sim )
            {
               US_AstfemMath::low_acceleration( simparams.speed_step, 0.0, accel_rate );
            }

            for ( int step_idx = 0; step_idx < simparams.speed_step.size(); step_idx++ )
            {
               const auto&  step  = simparams.speed_step[step_idx];
               const double speed = static_cast<double>( step.rotorspeed );
               const int    d1    = rpm_timestate.size();
               duration += ( step.duration_hours * 3600.0 ) + ( step.duration_minutes * 60.0 );
               const int d2 = static_cast<int>( duration ) + 1;

               int       t_acc = 0;
               double    rate  = 0.0;
               if ( step.acceleration_flag )
               {
                  const double step_rate = simparams.sim ? static_cast<double>( step.acceleration ) : accel_rate;
                  if ( std::isfinite( step_rate ) && step_rate > 0.0 )
                  {
                     const double dv = ( step_idx == 0 ) ? speed : qAbs( speed - prvs_speed );
                     t_acc           = ( step_idx == 0 && simparams.sim ) ? static_cast<int>( qCeil( dv / step_rate ) )
                                                                          : static_cast<int>( qRound( dv / step_rate ) );
                     rate            = ( step_idx == 0 ) ? step_rate
                                                         : ( ( t_acc > 0 ) ? ( speed - prvs_speed ) / static_cast<double>( t_acc ) : 0.0 );
                  }
               }

               if ( step_idx == 0 )
               {
                  rpm = step.acceleration_flag ? -rate : speed;
               }
               else if ( !step.acceleration_flag )
               {
                  rpm = speed;
               }

               const int tacc = d1 + t_acc;
               for ( int ii = d1; ii < d2; ii++ )
               {
                  if ( ii < tacc )
                  {
                     rpm += rate;
                  }
                  else
                  {
                     rpm = speed;
                  }
                  omega2t += sq( rpm * M_PI / 30.0 );
                  rpm_timestate.append( rpm );
                  w2t_timestate.append( omega2t );
               }
               prvs_speed = speed;
            }
         }
         else
         {
            // Keep caller's simparams immutable and own the temporary TimeState.
            US_SimulationParameters local_simparams = simparams;
            local_simparams.tsobj                   = nullptr;
            local_simparams.sim_speed_prof.clear();
            const int                     rc_ts = US_AstfemMath::timestate_from_speedsteps( local_simparams, sim_data );
            std::unique_ptr<US_TimeState> ts_guard( local_simparams.tsobj );
            local_simparams.tsobj = nullptr;
            if ( rc_ts < 1 )
            {
               qDebug() << "US_LammAstfvm::calculate: no timestate and none could be made from the speed steps";
               return 1;
            }
            flatten_speed_prof( local_simparams.sim_speed_prof );
         }
      }
      // Otherwise the profile stays empty: the first step's speed, constant
      // from time zero over the scan times.
   }

   if ( codiff_needed && !validate_bfg() )
   {
      return 1;
   }
   if ( cosed_needed )
   {
      validate_csd();
      if ( saltdata == nullptr || saltdata->is_empty )
      {
         return 1;
      }
   }

   // update concentrations for each model component
   for ( int ii = 0; ii < model.components.size(); ii++ )
   {
      int rc = solve_component( ii );

      if ( rc != 0 )
         return rc;
   }

#ifndef NO_DB
   emit calc_done();
   if ( qApp != nullptr && QThread::currentThread() == qApp->thread() )
   {
      qApp->processEvents();
   }
#endif

   // populate user's data set from calculated simulation
   store_mfem_data( sim_data, af_data );

   return 0;
}

// get a solution for a component and update concentrations
int US_LammAstfvm::solve_component( int compx )
{
   if ( compx < 0 || compx >= model.components.size() || af_data.scan.isEmpty() || af_data.radius.isEmpty() || param_m <= 0.0 ||
        param_b <= param_m )
   {
      return 1;
   }

   comp_x = compx;

   if ( nonIdealCaseNo() != 0 ) // set non-ideal case number
   {                            // if multiple cases, abort
      return 1;
   }

   if ( cosed_needed && ( saltdata == nullptr || saltdata->is_empty ) )
   {
      return 1;
   }

   US_Math2::SolutionData sol_data;
   sol_data.density   = density;
   sol_data.viscosity = viscosity;
   sol_data.vbar20    = model.components[compx].vbar20;
   sol_data.vbar      = model.components[compx].vbar20;
   sol_data.manual    = manual;
   US_Math2::data_correction( simparams.temperature, sol_data );

   param_dens_tb     = sol_data.density_tb;
   param_visc_tb     = sol_data.viscosity_tb;
   param_wdens_ratio = sol_data.density_wt / DENS_20W;
   param_wvisc_ratio = sol_data.viscosity_wt / VISC_20W;

   if ( !cosed_components.isEmpty() )
   {
      param_s20w = model.components[compx].s;
      param_D20w = model.components[compx].D;
      param_s    = ( std::isfinite( sol_data.s20w_correction ) && std::abs( sol_data.s20w_correction ) > 1.0e-12 )
                      ? ( param_s20w / sol_data.s20w_correction )
                      : 0.0;
      param_D    = ( std::isfinite( sol_data.D20w_correction ) && sol_data.D20w_correction > 0.0 )
                      ? ( param_D20w / sol_data.D20w_correction )
                      : 0.0;
   }
   else
   {
      param_s    = model.components[compx].s;
      param_D    = model.components[compx].D;
      param_s20w = param_s * sol_data.s20w_correction;
      param_D20w = param_D * sol_data.D20w_correction;
   }

   double dt_w2 = param_w2;
   for ( const auto& step : simparams.speed_step )
   {
      dt_w2 = qMax( dt_w2, sq( static_cast<double>( step.rotorspeed ) * M_PI / 30.0 ) );
   }
   for ( const double rpm : rpm_timestate )
   {
      dt_w2 = qMax( dt_w2, sq( rpm * M_PI / 30.0 ) );
   }

   double  t0  = 0.;
   double  t1  = 100.;
   QVector<double> x0_vec;
   QVector<double> u0_vec;
   QVector<double> x1_vec;
   QVector<double> u1_vec;
   QVector<double> u1p0_vec;
   QVector<double> u1p_vec;
   double* x0;
   double* u0;
   double* x1;
   double* u1;
   double* u1p0;
   double*         u1p;

   int jt    = 0; 
   int nts   = af_data.scan.size();            // nbr. output times (scans)
   int kt    = 0; 
   int ncs   = af_data.radius.size();          // nbr. concentrations each scan
   int N0;
   int N1;
   int N0u;
   int N1u;
   int istep = comp_x * nts;

   double  solut_t  = af_data.scan[ nts - 1 ].time;  // true total time
   double          total_t  = solut_t;
   double          dt       = 1.0;
   if ( dt_w2 > 0.0 && param_s != 0.0 )
   {
      total_t = ( param_b - param_m ) * 2.0 / ( std::abs( param_s ) * dt_w2 * param_m );
      dt      = log( param_b / param_m ) / ( dt_w2 * std::abs( param_s ) * 100.0 );
   }
   else if ( solut_t > 0.0 )
   {
      dt = solut_t / 100.0;
   }
   dt                     = qMax( dt, 1.0e-6 );
   int               ntcc = (int) ( total_t / dt ) + 1;                         // nbr. times in calculations
   int               ntc  = ( solut_t > 0.0 ) ? (int) ( solut_t / dt ) + 1 : 1; // nbr. times in calculations

   QVector< double > conc0;
   QVector< double > conc1;
   QVector< double > rads;

#ifndef NO_DB
   emit comp_progress( compx + 1 );
   if ( qApp != nullptr && QThread::currentThread() == qApp->thread() )
   {
      qApp->processEvents();
   }
#endif

   if ( nonIdealCaseNo() != 0 )            // set non-ideal case number
   {  // if multiple cases, abort
      return 1;
   }

   if ( NonIdealCaseNo == 3 )
   {  // compressibility:  8-fold smaller delta-t and greater time points
      dt        /= 8.0;
      ntc = ( solut_t > 0.0 ) ? (int) ( solut_t / dt ) + 1 : 1;
   }

DbgLv(2) << "LAsc:  CX=" << comp_x
 << "  ntcc ntc nts ncs nicase" << ntcc << ntc << nts << ncs << NonIdealCaseNo;
DbgLv(2) << "LAsc:    tot_t dt sol_t" << total_t << dt << solut_t;
DbgLv(2) << "LAsc:     m b s w2" << param_m << param_b << param_s << param_w2;

   if ( NonIdealCaseNo == 2 )
   { // co-sedimenting / band-forming
      if ( !cosed_components.isEmpty() )
      {
         double gradient_dt = 200.0;
         if ( bandFormingGradient != nullptr && !bandFormingGradient->is_empty && bandFormingGradient->dt > 0.0 )
         {
            gradient_dt = qMin( gradient_dt, bandFormingGradient->dt );
         }
         // Sedimenting salts need the same short steps;  when every salt
         // sediments, there is no gradient to limit the analyte's step
         if ( saltdata != nullptr && !saltdata->cosed_components.isEmpty() )
         {
            if ( simparams.band_forming )
            {
               double max_D = 0.0;
               for ( const US_CosedComponent& cosed_comp : saltdata->cosed_components )
               {
                  if ( cosed_comp.conc != 0.0 && cosed_comp.d_coeff > 0.0 )
                  {
                     max_D = qMax( max_D, cosed_comp.d_coeff );
                  }
               }
               // The radial spacing of the band-forming gradient grid
               const int    r_points = static_cast<int>( ( param_b - param_m ) / 0.001 + 1 );
               const double dr =
                  ( r_points > 1 ) ? ( param_b - param_m ) / static_cast<double>( r_points - 1 ) : simparams.radial_resolution;
               const double cosed_diff_dt = ( max_D > 0.0 ) ? qMax( dr * dr / ( 6.0 * max_D ), 5.0 ) : 5.0;
               gradient_dt                = qMin( gradient_dt, cosed_diff_dt );
            }

            // Follow the salt table's own time steps
            if ( saltdata->sa_data.scanCount() >= 2 )
            {
               const double salt_dt = saltdata->sa_data.scanData[1].seconds - saltdata->sa_data.scanData[0].seconds;
               if ( salt_dt > 0.0 )
               {
                  gradient_dt = qMin( gradient_dt, qMax( salt_dt, 5.0 ) );
               }
            }
         }
         dt  = qMax( qMin( gradient_dt, dt ), 1.0e-6 );
         ntc = ( solut_t > 0.0 ) ? static_cast<int>( solut_t / dt ) + 1 : 1;
      }
      else
      {
         if ( comp_x == model.coSedSolute )
         { // if this component is the salt, skip solving for it
            if ( comp_x == 0 )
            {
               DbgLv( 2 ) << "NonIdeal2: new saltdata  comp_x" << comp_x;
               set_csd( new CosedData( model, simparams, auc_data ), true );
               if ( saltdata == nullptr || saltdata->is_empty )
               {
                  return 1;
               }
               vbar_salt = model.components[0].vbar20;
            }

            //saltdata->initSalt();
            return 0;
         }

         else if ( compx > model.coSedSolute )
         { // if beyond the salt component, adjust step count
            istep -= nts;
         }
      }
   }

   conc0.resize( ncs );
   conc1.resize( ncs );
   rads. resize( ncs );

   std::unique_ptr<Mesh> local_msh( new Mesh( param_m, param_b, 100, 0 ) );

   local_msh->InitMesh( param_s, param_D, dt_w2 );
   int mropt = 1;                   // mesh refine option;

   // make settings based on non-ideal case type
   if ( NonIdealCaseNo == 1 )                   // concentration-dependent
   {
      SetNonIdealCase_1( model.components[ comp_x ].sigma,
                         model.components[ comp_x ].delta );
DbgLv(2) << "LAsc:   sigma delta" << model.components[comp_x].sigma
 << model.components[comp_x].delta << "  comp_x" << comp_x;
   }

   else if ( NonIdealCaseNo == 2 )              // co-sedimenting
   {
      SetNonIdealCase_2( );
      if ( ( cosed_needed || ( cosed_components.isEmpty() && model.coSedSolute >= 0 ) ) &&
           ( saltdata == nullptr || saltdata->is_empty ) )
      {
         return 1;
      }
   }

   else if ( NonIdealCaseNo == 3 )              // compressibility
   {
      SetNonIdealCase_3( mropt, err_tol );
   }

   else
   {
      NonIdealCaseNo = 0;
   }

   SetMeshRefineOpt( mropt );    // mesh refine option
   SetMeshSpeedFactor( 1.0 );    // mesh speed factor


   // get initial concentration for this component
   double sig_conc = model.components[ comp_x ].signal_concentration;

   QElapsedTimer timer;
   int ktime1=0;
   int ktime2=0;
   int ktime3=0;
   int ktime4=0;
   int ktime5=0;
   int ktime6=0;
   timer.start();

   const double conc_profile_startpoint = param_m;
   double       conc_profile_endpoint   = param_b;
   if ( simparams.band_forming )
   {
      const double angle         = ( simparams.cp_angle != 0.0 ) ? simparams.cp_angle : 2.5;
      const double path_length   = ( simparams.cp_pathlen != 0.0 ) ? simparams.cp_pathlen : 1.2;
      const double base          = sq( param_m ) + simparams.band_volume * 360.0 / ( angle * path_length * M_PI );
      const double lamella_width = ( base > sq( param_m ) ) ? ( sqrt( base ) - param_m ) : 0.0;
      conc_profile_endpoint      = conc_profile_startpoint + lamella_width;

      if ( MeshRefineOpt == 1 && lamella_width > 0.0 )
      {
         local_msh->RefineAround( conc_profile_startpoint, lamella_width * 2.0, err_tol );
      }
   }

   // initialization
   N0    = local_msh->Nv;
   N0u   = N0 + N0 - 1;
   x0_vec.resize( N0 );
   u0_vec.resize( N0u );
   N1    = N0;
   N1u   = N0u;
   x1_vec.resize( N1 );
   u1_vec.resize( N1u );
   x0 = x0_vec.data();
   u0 = u0_vec.data();
   x1 = x1_vec.data();
   u1 = u1_vec.data();

   for ( int jj = 0; jj < N0; jj++ )
   {  // initialize X and U values
      const int    kk      = jj + jj;
      const double r_value = local_msh->x[jj];

      x0[jj] = r_value; // r value
      x1[jj] = r_value;
      if ( simparams.band_forming )
      {
         if ( r_value <= conc_profile_endpoint && r_value >= conc_profile_startpoint )
         {
            u0[kk] = r_value * sig_conc;
         }
         else
         {
            u0[kk] = 0.0;
         }
      }
      else
      {
         u0[kk] = r_value * sig_conc; // C*r value
      }
      u1[kk] = u0[kk];
   }

   for ( int kk = 1; kk < N0u - 1; kk+=2 )
   {  // fill in mid-point U values
      u0[ kk ]   = ( u0[ kk - 1 ] + u0[ kk + 1 ] ) * 0.5;
      u1[ kk ]   = u0[ kk ];
   }
DbgLv(2) << "LAsc:  u0 0,1,2...,N" << u0[0] << u0[1] << u0[2]
   << u0[N0u-3] << u0[N0u-2] << u0[N0u-1];

   for ( int jj = 0; jj < ncs; jj++ )
   {  // get output radius vector
      rads[ jj ] = af_data.radius[ jj ];
   }
DbgLv(2) << "LAsc:  r0 rn ncs rsiz" << rads[0] << rads[ncs-1]
   << ncs << af_data.radius.size() << rads.size();

   const double u0max = 1e+100;
   const double u0min = -u0max;

   for ( int jj = 0; jj < N0u; jj++ )
   {
      u0[ jj ]    = qMin( u0max, qMax( u0min, u0[ jj ] ) );
      u1[ jj ]    = qMin( u0max, qMax( u0min, u1[ jj ] ) );
   }
DbgLv(2) << "LAsc:   u0 0,1,2...,N" << u0[0] << u0[1] << u0[2]
   << u0[N0u-3] << u0[N0u-2] << u0[N0u-1];

#ifndef NO_DB
   int    ktinc = 5;                        // signal progress every 5th scan
   if ( nts > 10000 )
      ktinc        = qMax( 2, ( ( nts + 5000 ) / 10000 ) );
   if ( nts < 100 )
      ktinc        = 1;
DbgLv(2) << "LAsc:   nts ktinc" << nts << ktinc;
#endif
   double ts;
   double u_ttl;
#ifndef NO_DB
   QElapsedTimer pump_timer; // throttles the event-loop pump in the time loop
   pump_timer.start();
#endif

   static std::atomic<quint64> dbg_seq{ 0 };
   QFile                       ftto;
   QTextStream                 tso;
   if ( dbg_level > 0 )
   {
      QDir          dir;
      const QString tmpDir = US_Settings::tmpDir();
      bool          dir_ok = dir.exists( tmpDir );
      if ( !dir_ok )
      {
         dir_ok = dir.mkpath( tmpDir );
         if ( !dir_ok )
         {
            qDebug() << "Could not create directory:" << tmpDir;
         }
      }

      if ( dir_ok )
      {
         const QString fname = QString( "%1/tt0-ufvm-%2-%3-c%4" )
                                  .arg( tmpDir )
                                  .arg( QCoreApplication::applicationPid() )
                                  .arg( dbg_seq.fetch_add( 1, std::memory_order_relaxed ) + 1 )
                                  .arg( compx );
         ftto.setFileName( fname );
         if ( !ftto.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
         {
            qDebug() << "*ERROR* Unable to open" << fname;
         }
         else
         {
            tso.setDevice( &ftto );
            tso << ntc << "\n";
         }
      }
   }

   // main loop for time
   for ( jt = 0, kt = 0; jt < ntc; jt++ )
   {
timer.restart();
      t0    = dt * (double)jt;
      t1    = t0 + dt;
      N0u   = N0 + N0 - 1;

      const int tmst_size = rpm_timestate.size();
      if ( tmst_size > 0 )
      {
         const int    time_index_t0    = qBound( 0, static_cast<int>( t0 ), tmst_size - 1 );
         const int    time_index_t01   = qMin( time_index_t0 + 1, tmst_size - 1 );
         const int    time_index_t0dt  = qBound( 0, static_cast<int>( t0 + dt ), tmst_size - 1 );
         const int    time_index_t0dt1 = qMin( time_index_t0dt + 1, tmst_size - 1 );

         double       rpm_prior = rpm_timestate[time_index_t0];
         double       rpm_after = rpm_timestate[time_index_t01];
         double       a         = qBound( 0.0, t0 - static_cast<double>( time_index_t0 ), 1.0 );
         double       b         = 1.0 - a;
         const double rpm_t0    = rpm_prior * b + rpm_after * a;

         rpm_prior             = rpm_timestate[time_index_t0dt];
         rpm_after             = rpm_timestate[time_index_t0dt1];
         a                     = qBound( 0.0, t0 + dt - static_cast<double>( time_index_t0dt ), 1.0 );
         b                     = 1.0 - a;
         const double rpm_t0dt = rpm_prior * b + rpm_after * a;
         param_w2_t0           = sq( rpm_t0 * M_PI / 30.0 );
         param_w2_t0dt         = sq( rpm_t0dt * M_PI / 30.0 );
      }
      else
      {
         param_w2_t0   = param_w2;
         param_w2_t0dt = param_w2;
      }

      // The step takes omega-squared as linear in time between its ends. A
      // step longer than the rotor's changes of speed would integrate
      // omega-squared-t wrongly across acceleration or speed transitions.
      // Where trapezoidal omega-squared misses the exact per-second integral
      // mean by more than 0.1 %, use the mean at both ends.
      bool speed_varies = false;
      if ( tmst_size > 1 && dt > 0.0 )
      {
         const double w2_mean = w2_integral( t0, t0 + dt ) / dt;
         const double w2_trap = 0.5 * ( param_w2_t0 + param_w2_t0dt );
         if ( std::fabs( w2_trap - w2_mean ) > 1.0e-3 * qMax( w2_mean, w2_trap ) )
         {
            param_w2_t0   = w2_mean;
            param_w2_t0dt = w2_mean;
            speed_varies  = true;
         }
      }

      if ( dbg_level > 0  &&  ( ( jt / 10 ) * 10 ) == jt )
      {
         u_ttl = IntQs( x0, u0, 0, -1, N0-2, 1 );
DbgLv(2) << "LAsc:    jt,kt,t0=" << jt << kt << t0 << " Nv=" << N0
   << "u_ttl=" << u_ttl;
DbgLv(2) << "LAsc:  u0 0,1,2...,N" << u0[0] << u0[1] << u0[2]
   << u0[N0u-3] << u0[N0u-2] << u0[N0u-1];
if ( ftto.isOpen() )
{
   tso << QString::asprintf( "%12.5e %d %12.5e\n", t0, N0, u_ttl );
   for ( int j = 0; j < N0; j++ )
   {
      tso << QString::asprintf( "%10.6e \n", x0[j] );
   }
   tso << QString::asprintf( "\n" );
   for ( int j = 0; j < N0u; j++ )
   {
      tso << QString::asprintf( "%15.7e \n", u0[j] );
   }
   tso << QString::asprintf( "\n\n" );
}
      }
ktime1+=timer.restart();

u1p0_vec.resize( N0u );
u1p0 = u1p0_vec.data();
LammStepSedDiff_P( t0, dt, N0 - 1, x0, u0, u1p0 );
ktime2+=timer.restart();

      if ( MeshRefineOpt == 1 )
      {
         local_msh->RefineMesh( u0, u1p0, err_tol );
         ktime3 += timer.restart();

         N1    = local_msh->Nv;
         N1u   = N1 + N1 - 1;
         u1p_vec.resize( N1u );
         u1p = u1p_vec.data();

         x1_vec.resize( N1 );
         x1 = x1_vec.data();

         for ( int jj = 0; jj < N1; jj++ )
            x1[jj] = local_msh->x[jj];

         ProjectQ( N0-1, x0, u1p0, N1-1, x1, u1p );

         u1_vec.resize( N1u );
         u1 = u1_vec.data();

         ktime4 += timer.restart();
         LammStepSedDiff_C( t0, dt, N0 - 1, x0, u0, N1 - 1, x1, u1p, u1 );
      }

      else
      {
ktime4+=timer.restart();
         LammStepSedDiff_C( t0, dt, N0-1, x0, u0, N1-1, x1, u1p0, u1 );
      }

ktime5+=timer.restart();
// Output all scans that fall into (or before) this [t0, t1] step
if ( kt < nts && af_data.scan[kt].time <= t1 )
{
   // do quadratic interpolation to fill out concentrations at time t0 and t1
   quadInterpolate( x0, u0, N0, rads, conc0 );
   quadInterpolate( x1, u1, N1, rads, conc1 );
   DbgLv( 2 ) << "LAsc:  x0[0] x0[H] x0[N]" << x0[0] << x0[N0 / 2] << x0[N0 - 1];
   DbgLv( 2 ) << "LAsc:  x1[0] x1[H] x1[N]" << x1[0] << x1[N1 / 2] << x1[N1 - 1];
   DbgLv( 2 ) << "LAsc:   r[0]  r[H]  r[N]" << rads[0] << rads[ncs / 2] << rads[ncs - 1];
   DbgLv( 2 ) << "LAsc:  u0[0] u0[H] u0[N]" << u0[0] << u0[N0u / 2] << u0[N0u - 1];
   DbgLv( 2 ) << "LAsc:  u1[0] u1[H] u1[N]" << u1[0] << u1[N1u / 2] << u1[N1u - 1];
   DbgLv( 2 ) << "LAsc:  c0[0] c0[H] c0[N]" << conc0[0] << conc0[ncs / 2] << conc0[ncs - 1];
   DbgLv( 2 ) << "LAsc:  c1[0] c1[H] c1[N]" << conc1[0] << conc1[ncs / 2] << conc1[ncs - 1];
   double utt0 = IntQs( x0, u0, 0, -1, N0 - 2, 1 );
   double utt1 = IntQs( x1, u1, 0, -1, N1 - 2, 1 );
   DbgLv( 2 ) << "LAsc:   utt0 utt1" << utt0 << utt1;
   DbgLv( 2 ) << "LAsc:stopFlag" << stopFlag.load();

   const double whole_w2 = speed_varies ? w2_integral( t0, t1 ) : 0.0;

   while ( kt < nts && af_data.scan[kt].time <= t1 )
   {
      ts        = af_data.scan[kt].time;
      double f1 = ( t1 > t0 ) ? qBound( 0.0, ( ts - t0 ) / ( t1 - t0 ), 1.0 ) : 1.0;
      double f0 = 1.0 - f1;
      if ( speed_varies && whole_w2 > 0.0 )
      {
         f1 = qBound( 0.0, w2_integral( t0, ts ) / whole_w2, 1.0 );
         f0 = 1.0 - f1;
      }

      DbgLv( 2 ) << "LAsc: call qI  t0 ts t1" << t0 << ts << t1;
      double cmax = 0.0;
      double rmax = 0.0;

      for ( int jj = 0; jj < ncs; jj++ )
      { // update concentration vector with linear interpolation for time
         af_data.scan[kt].conc[jj] += ( conc0[jj] * f0 + conc1[jj] * f1 );
         double Cm = af_data.scan[kt].conc[jj];
         if ( Cm > cmax )
         {
            cmax = Cm;
            rmax = af_data.radius[jj];
         }
      }
      DbgLv( 2 ) << "LAsc: t=" << ts << "Cmax=" << cmax << " r=" << rmax;
      DbgLv( 2 ) << "LAsc:   co[0] co[H] co[N]  kt" << af_data.scan[kt].conc[0] << af_data.scan[kt].conc[ncs / 2]
                 << af_data.scan[kt].conc[ncs - 1] << kt;

      istep++; // bump progress step

#ifndef NO_DB
      if ( ( ( kt / ktinc ) * ktinc ) == kt || ( kt + 1 ) == nts )
      { // signal progress at every "ktinc'th" scan or final one
         emit calc_progress( istep );
         if ( qApp != nullptr && QThread::currentThread() == qApp->thread() )
         {
            qApp->processEvents();
         }
         DbgLv( 2 ) << "LAsc: istep" << istep;
      }
#endif
#ifndef NO_DB
      if ( movieFlag )
      {
         emit new_scan( &af_data.radius, af_data.scan[kt].conc.data() );
         emit new_time( t0 );
      }
#endif

      kt++; // bump output time(scan) index

      if ( stopFlag )
      {
         break;
      }
   }
}

      if ( kt >= nts )
         break;   // if all scans updated, we are done

#ifndef NO_DB
      if ( pump_timer.elapsed() >= 100 && qApp != nullptr && QThread::currentThread() == qApp->thread() )
      { // let the GUI thread see a stop request between widely spaced scans
         qApp->processEvents();
         pump_timer.restart();
      }
#endif
      if ( stopFlag )  break;
      // switch x,u arrays for next iteration using QVector swap
      N0    = N1;
      N0u   = N1u;
      x0_vec.swap( x1_vec );
      x0 = x0_vec.data();
      x1 = x1_vec.data();
      u0_vec.swap( u1_vec );
      u0 = u0_vec.data();
      u1 = u1_vec.data();
   }

   if ( ftto.isOpen() )
   {
      ftto.close();
   }

   if ( dbg_level > 0 )
   { // calculate and print the integral of scan curves
      double cimn = 9e+14;
      double cimx = 0.0;
      double ciav = 0.0;
      double dltr = ( af_data.radius.size() > 1 ) ? ( af_data.radius[1] - af_data.radius[0] ) * 0.5 : 0.0;

      for ( int ii = 0; ii < af_data.scan.size(); ii++ )
      {
         double csum = 0.0;
         double pval = af_data.scan[ ii ].conc[ 0 ];

         for ( int jj = 1; jj < af_data.scan[ ii ].conc.size(); jj++ )
         {
            double cval = af_data.scan[ ii ].conc[ jj ];
            csum       += ( ( cval + pval ) * dltr );
            pval        = cval;
//if ( ii < 19  &&  ( (jj/100)*100 == jj || (jj+5)>nconc ) )
// DbgLv(3) << "   jj cval dltr csum" << jj << cval << dltr << csum;
         }

         DbgLv(2) << "Scan" << ii + 1 << "  Integral" << csum;
         cimn        = ( cimn < csum ) ? cimn : csum;
         cimx        = ( cimx > csum ) ? cimx : csum;
         ciav       += csum;
      }

      ciav       /= (double)af_data.scan.size();
      double cidf = cimx - cimn;
      double cidp = ( ciav != 0.0 ) ? (double) ( qRound( 10000.0 * cidf / ciav ) ) / 100.0 : 0.0;
      DbgLv(2) << "  Integral Min Max Mean" << cimn << cimx << ciav;
      DbgLv(2) << "  ( range of" << cidf << "=" << cidp << " percent of mean )";
   }

ktime6+=timer.elapsed();
DbgLv(2) << "compx" << comp_x << "times 1-6"
 << ktime1 << ktime2 << ktime3 << ktime4 << ktime5 << ktime6;
   return 0;
}

void US_LammAstfvm::set_buffer( US_Buffer buffer, US_Math_BF::Band_Forming_Gradient* bfg, CosedData* csD )
{
   buffer_    = buffer;
   density    = buffer.density; // for compressibility
   viscosity  = buffer.viscosity;
   compressib = buffer.compressibility;
   manual     = buffer.manual;

   buffer.compositeCoeffs( d_coeff, v_coeff );
   DbgLv( 2 ) << "buff d_coeff" << d_coeff[0] << d_coeff[1] << d_coeff[2] << d_coeff[3] << d_coeff[4] << d_coeff[5];
   DbgLv( 2 ) << "buff v_coeff" << v_coeff[0] << v_coeff[1] << v_coeff[2] << v_coeff[3] << v_coeff[4] << v_coeff[5];

   cosed_components.clear();
   cosed_comp_data.clear();
   cosed_needed  = false;
   codiff_needed = false;
   set_bfg( nullptr, false );
   set_csd( nullptr, false );

   if ( buffer.cosed_component.isEmpty() )
   {
      return;
   }

   cosed_components                      = buffer.cosed_component;
   const US_Math_BF::CosedPartition part = US_Math_BF::partition_cosed_components( cosed_components );
   cosed_needed                          = !part.sed_comps.isEmpty();
   codiff_needed                         = part.needs_codiff();

   if ( cosed_needed && csD != nullptr && !csD->is_empty )
   {
      set_csd( csD, false );
      cosed_comp_data = saltdata->cosed_comp_data;
      cosed_comp_data.detach();
   }

   const double overlay_vol = simparams.band_forming ? simparams.band_volume : 0.0;
   if ( codiff_needed && bfg != nullptr && !bfg->is_empty )
   {
      if ( bfg->is_suitable(
              simparams.meniscus, simparams.bottom, overlay_vol, simparams.cp_pathlen, simparams.cp_angle, cosed_components, 0 ) )
      {
         set_bfg( bfg, false );
      }
   }
}

void US_LammAstfvm::SetNonIdealCase_1( double sigma_k, double delta_k )
{
   sigma       = sigma_k;                   // for concentration dependency
   delta       = delta_k;
}

void US_LammAstfvm::SetNonIdealCase_2( )
{
   if ( !cosed_components.isEmpty() )
   {
      prepare_cosed_data();
      return;
   }

   if ( comp_x == 0 && ( saltdata == nullptr || saltdata->is_empty ) )
   {
      DbgLv( 2 ) << "NonIdeal2: create saltdata";
      set_csd( new CosedData( model, simparams, auc_data ), true );
      if ( !model.components.isEmpty() )
      {
         vbar_salt = model.components[0].vbar20;
      }
   }

   if ( saltdata != nullptr && !saltdata->is_empty )
   {
      DbgLv( 2 ) << "NonIdeal2: initSalt  comp_x" << comp_x;
      saltdata->initSalt();
   }
}

void US_LammAstfvm::prepare_cosed_data()
{
   const US_Math_BF::CosedPartition part = US_Math_BF::partition_cosed_components( cosed_components );
   cosed_needed                          = !part.sed_comps.isEmpty();
   codiff_needed                         = codiff_needed || part.needs_codiff();
   if ( !cosed_needed )
   {
      return;
   }

   const double t_end = ( auc_data != nullptr && !auc_data->scanData.isEmpty() ) ? auc_data->scanData.constLast().seconds : 0.0;

   if ( saltdata != nullptr && !saltdata->is_empty && saltdata->is_suitable( simparams, buffer_, t_end ) )
   {
      cosed_comp_data = saltdata->cosed_comp_data;
      cosed_comp_data.detach();
      return;
   }

   set_csd( nullptr, false );
   cosed_comp_data.clear();

   QString error;
   auto    csd = CosedData::create( model, simparams, auc_data, buffer_, &error );
   if ( csd == nullptr )
   {
      if ( !error.isEmpty() )
      {
         qDebug() << "US_LammAstfvm::prepare_cosed_data:" << error;
      }
      return;
   }

   cosed_comp_data = csd->cosed_comp_data;
   cosed_comp_data.detach();
   set_csd( csd.release(), true );
}

bool US_LammAstfvm::validate_bfg()
{
   const US_Math_BF::CosedPartition part = US_Math_BF::partition_cosed_components( cosed_components );
   codiff_needed                         = part.needs_codiff();
   if ( !codiff_needed )
   {
      set_bfg( nullptr, false );
      return true;
   }

   const double overlay_vol = simparams.band_forming ? simparams.band_volume : 0.0;
   const bool   same_geom =
      bandFormingGradient != nullptr && !bandFormingGradient->is_empty &&
      cosed_components == bandFormingGradient->cosed_component &&
      bandFormingGradient->is_suitable(
         simparams.meniscus, simparams.bottom, overlay_vol, simparams.cp_pathlen, simparams.cp_angle, cosed_components, 0 );

   const bool   have_auc_end = ( auc_data != nullptr && !auc_data->scanData.isEmpty() );
   const double auc_last_sec = have_auc_end ? auc_data->scanData.constLast().seconds : 0.0;
   const bool   stale_table  = same_geom && ( !qFuzzyCompare( simparams.temperature, bandFormingGradient->simparms.temperature ) ||
                                           bandFormingGradient->dens_bfg_data.scanCount() == 0 ||
                                           ( have_auc_end && !bandFormingGradient->dens_bfg_data.scanData.isEmpty() &&
                                             auc_last_sec > bandFormingGradient->dens_bfg_data.scanData.constLast().seconds ) );

   bool         table_ok = true;
   if ( !same_geom || stale_table )
   {
      if ( !( stale_table && owns_bfg ) )
      {
         set_bfg(
            new US_Math_BF::Band_Forming_Gradient(
               simparams.meniscus, simparams.bottom, overlay_vol, cosed_components, simparams.cp_pathlen, simparams.cp_angle ),
            true );
      }
      if ( !bandFormingGradient->is_empty )
      {
         if ( bandFormingGradient->needs_eigenvalues() && bandFormingGradient->eigenvalues.isEmpty() )
         {
            bandFormingGradient->get_eigenvalues();
         }
         if ( auc_data != nullptr )
         {
            table_ok = bandFormingGradient->calculate_gradient( simparams, auc_data );
         }
      }
   }

   if ( bandFormingGradient == nullptr || bandFormingGradient->is_empty )
   {
      return false;
   }
   if ( bandFormingGradient->needs_eigenvalues() && bandFormingGradient->eigenvalues.isEmpty() )
   {
      return false;
   }
   // With a single scan there is no table to make: the gradient is evaluated directly
   return table_ok || auc_data == nullptr || auc_data->scanCount() <= 1;
}

void US_LammAstfvm::validate_csd()
{
   const US_Math_BF::CosedPartition part = US_Math_BF::partition_cosed_components( cosed_components );
   cosed_needed                          = !part.sed_comps.isEmpty();
   if ( part.needs_codiff() )
   {
      codiff_needed = true;
   }

   if ( !cosed_needed )
   {
      set_csd( nullptr, false );
      cosed_comp_data.clear();
      return;
   }

   const double t_end = ( auc_data != nullptr && !auc_data->scanData.isEmpty() ) ? auc_data->scanData.constLast().seconds : 0.0;

   if ( saltdata != nullptr && !saltdata->is_empty && saltdata->is_suitable( simparams, buffer_, t_end ) )
   {
      cosed_comp_data = saltdata->cosed_comp_data;
      cosed_comp_data.detach();
      return;
   }

   set_csd( nullptr, false );
   cosed_comp_data.clear();

   prepare_cosed_data();
}

void US_LammAstfvm::SetNonIdealCase_3( int& mropt, double& err_tol_out )
{
   mropt           = 0;
   err_tol_out     = 1.0e-5;
}

void US_LammAstfvm::SetMeshSpeedFactor( double speed )
{
   MeshSpeedFactor = speed;
}

void US_LammAstfvm::SetMeshRefineOpt( int Opt )
{
   MeshRefineOpt   = Opt;
}

///////////////////////////////////////////////////////////////
//
// LammStepSedDiff_P: 
//  prediction step of solving Lamm equation (sedimentation-diffusion only)
//
// Given solution (x0, u0) at t, to find solution (x1, u1) at time t+dt
// use u1p = u0
//
// M0 = number of elems in x0
// u0 = piecewise quadratic solution at t on mesh x0
// u1 = piecewise quadratic solution at t+dt on mesh x1
//
///////////////////////////////////////////////////////////////
void US_LammAstfvm::LammStepSedDiff_P( double t, double dt, int M0, const double* x0, const double* u0, double* u1 ) const
{
   LammStepSedDiff_C( t, dt, M0, x0, u0, M0, x0, u0, u1 );
}


///////////////////////////////////////////////////////////////
//
// LammStepSedDiff_C: 
//  Correction step of solving Lamm equation (sedimentation-diffusion only)
//
// Given solution (x0, u0) at t, and estimate (x0, u_est) of 
// solution at t+dt, and mesh x1, to find solution (x1, u1)
// at time t+dt
//
// M0, M1 = number of elems in x0, x1
// u0 = piecewise quadratic solution at t on mesh x0
// u1 = piecewise quadratic solution at t+dt on mesh x1
// u1p = piecewise quadratic estimated solution at t+dt on mesh x1
//
///////////////////////////////////////////////////////////////
void US_LammAstfvm::LammStepSedDiff_C( double        t,
                                       double        dt,
                                       int           M0,
                                       const double* x0,
                                       const double* u0,
                                       int           M1,
                                       const double* x1,
                                       const double* u1p,
                                       double*       u1 ) const
{
   int     Ng        = 2 * M1;     // number of x_star points
   scratch_ke_.resize( Ng );
   int* ke = scratch_ke_.data();
   scratch_mem_.resize( 12 * Ng + 15 );
   double*      MemDouble = scratch_mem_.data();
   double* flux_p[ 3 ];

   // Time weighting of the predictor and corrector time steps
   // (LammStepSedDiff_P delegates here): dtI on fluxes at t+dt (matrix),
   // dtE on fluxes at t (rhs). theta_impl = 0.5 is Crank-Nicolson, which
   // leaves stiff diffusive grid modes (D*dt/h^2 >> 1) undamped; theta_impl
   // slightly above 0.5 damps them.
   const double dtI             = dt * theta_impl;
   const double dtE             = dt - dtI;
   double* xt      = MemDouble;
   double* xi      = xt          + Ng; 
   double* xg0     = xi          + Ng;
   double* xg1     = xg0         + Ng; 
   double* ug0     = xg1         + Ng;
   double* ug1     = ug0         + Ng; 
   double* Sv      = ug1         + Ng;
   double* Dv      = Sv          + Ng; 
   double* flux_u  = Dv          + Ng; 
   flux_p[ 0 ]     = flux_u      + Ng;
   flux_p[ 1 ]     = flux_p[ 0 ] + Ng;
   flux_p[ 2 ]     = flux_p[ 1 ] + Ng;
   double* phi     = flux_p[ 2 ] + Ng; 
   double* phiL    = phi         + 3;
   double* phiR    = phiL        + 6; 
QElapsedTimer timer;
// Debug timing, per thread (solves may run in threads)
static thread_local int ktim1 = 0;
static thread_local int ktim2 = 0;
static thread_local int ktim3 = 0;
static thread_local int ktim4 = 0;
static thread_local int ktim5 = 0;
static thread_local int ktim6 = 0;
static thread_local int ktim7 = 0;
static thread_local int ktim8 = 0;
timer.start();

   // calculate Sv, Dv at t+dt on xg=(xl, xr)
   for ( int j = 0; j < Ng; j += 2 )
   {
      int j2       = j / 2;
      xg1[ j     ] = x1[ j2 ] * 0.75 + x1[ j2 + 1 ] * 0.25;    // xl
      xg1[ j + 1 ] = x1[ j2 ] * 0.25 + x1[ j2 + 1 ] * 0.75;    // xr
      ug1[ j     ] = ( 3. * u1p[ j ] + 6. * u1p[ j + 1 ] - u1p[ j + 2 ] ) / 8.;
      ug1[ j + 1 ] = ( 3. * u1p[ j + 2 ] + 6. * u1p[ j + 1 ] - u1p[ j ] ) / 8.;
   }

   AdjustSD( t + dt, Ng, xg1, ug1, Sv, Dv );
ktim1+=timer.restart();
DbgLv(2) << "  xg1 0 1 M Nm N" << xg1[0] << xg1[1] << xg1[Ng/2]
   << xg1[Ng-2] << xg1[Ng-1];
DbgLv(2) << "  Sv 0 1 M Nm N" << Sv[0] << Sv[1] << Sv[Ng/2]
   << Sv[Ng-2] << Sv[Ng-1];

   // determine xg0=(xls, xrs)
   for ( int j = 0; j < Ng; j++ )
   {
      double sw2 = Sv[j] * param_w2_t0dt;
      xg0[ j ]   = xg1[ j ] - dt * MeshSpeedFactor * sw2 * xg1[ j ]
                   * exp( -qAbs( sw2 ) * dt / 2 );

      xg0[ j ]   = qMax( param_m, qMin( param_b, xg0[ j ] ) );

      xt[ j ]    = ( xg1[ j ] - xg0[ j ] ) / dt;
   }
DbgLv(2) << "  xg0 0 1 M Nm N" << xg0[0] << xg0[1] << xg0[Ng/2]
   << xg0[Ng-2] << xg0[Ng-1] << "Ng" << Ng;

   // redistribute xgs so that in between [m,b] and in increasing order
   double bl     = param_m;

   for ( int j = 0; j < Ng; j++ )
   {
      int    cnt  = 1;

      while ( xg0[ j ] < bl  &&  ( j + 1 ) < Ng )
      {
         j++;
         cnt++;
      }

      double br   = qMin( xg0[ j ], param_b );

      for ( int jm = 0; jm < cnt; jm++ )
      {  
        xg0[ j - jm ] = br - (double)jm / (double)cnt * ( br - bl );
        xt[  j - jm ] = ( xg1[ j - jm ] - xg0[ j - jm ] ) / dt;
      }

      bl = br;
   }
DbgLv(2) << "   xg0 0 1 M Nm N" << xg0[0] << xg0[1] << xg0[Ng/2]
   << xg0[Ng-2] << xg0[Ng-1] << "Ng" << Ng;
ktim2+=timer.restart();

   // calculate Flux(phi, t+dt) at all xg1
   fun_dphi( -0.5, phiL );  // basis at xi=-1/2
   fun_dphi(  0.5, phiR );

   for ( int j = 0; j < Ng; j++ )
   {
      int    j2 = j / 2;
      double h  = 0.5 * ( x1[ j2 + 1 ] - x1[ j2 ] );

      for ( int jm = 0; jm < 3; jm++ )    // at xl
      {
         flux_p[jm][j] = ( xt[j] - Sv[j] * param_w2_t0dt * xg1[j] - Dv[j] / xg1[j] ) * phiL[jm] + Dv[j] * phiL[jm + 3] / h;
      }
      j++;

      for ( int jm = 0; jm < 3; jm++ )     // at xr
      {
         flux_p[jm][j] = ( xt[j] - Sv[j] * param_w2_t0dt * xg1[j] - Dv[j] / xg1[j] ) * phiR[jm] + Dv[j] * phiR[jm + 3] / h;
      }
   }


   // calculate Sv, Dv at (xg0, t)

   LocateStar( M0 + 1, x0, Ng, xg0, ke, xi );    // position of xg0 on mesh x0

   for ( int j = 0; j < Ng; j++ )
   {
      fun_phi( xi[ j ], phi );

      int j2   = 2 * ke[ j ];
      ug0[ j ] = u0[ j2 ]     * phi[ 0 ]
               + u0[ j2 + 1 ] * phi[ 1 ]
               + u0[ j2 + 2 ] * phi[ 2 ];
   }

   // calculate s, D at xg0 on time t
   ktim3 += timer.restart();
   AdjustSD( t, Ng, xg0, ug0, Sv, Dv );
   ktim4 += timer.restart();

   // calculate Flux(u0,t) at all xg0
   // (i) Compute ux at nodes as average of Du from left and right

   scratch_ux_.resize( M0 + 1 );
   double* ux = scratch_ux_.data(); // D_x(u0) at all x0

   for ( int j = 1; j < M0; j++ )         // internal nodes
   {
      int j2   = 2 * j;
      ux[ j ]  = ( ( u0[ j2 - 2 ] - 4. * u0[ j2 - 1 ] + 3. * u0[ j2 ] )
                 / ( x0[ j ] - x0[ j - 1 ] )
                 - ( 3. * u0[ j2 ] - 4. * u0[ j2 + 1 ] + u0[ j2 + 2 ] )
                 / ( x0[ j + 1 ] - x0[ j ] ) ) / 2.;
   }

   int j2   = 2 * M0;
   ux[ 0 ]  = -( 3. * u0[ 0 ] - 4. * u0[ 1 ] + u0[ 2 ] )
              / ( x0[ 1 ] - x0[ 0 ] ) / 2.;
   ux[ M0 ] = ( u0[ j2 - 2 ] - 4. * u0[ j2 - 1 ] + 3. * u0[ j2 ] )
              / ( x0[ M0 ] - x0[ M0 - 1 ] ) / 2.;

   // (ii) flux(u0,t) at all xg0
   for ( int j = 0; j < Ng; j++ )
   {
      double wt  = ( 1. - xi[ j ] ) / 2.;
      double uxs = ux[ ke[ j ]     ] * wt
                   + ux[ ke[ j ] + 1 ] * ( 1. - wt );    // Du0 at xg0

      if ( ( xg0[ j ] <= ( param_m + 1.e-14 ) ) ||
           ( xg0[ j ] >= ( param_b - 1.e-14 ) ) ) 
      {
         flux_u[ j ] = 0.;
      }

      else
      {
         flux_u[j] = -( Sv[j] * param_w2_t0 * xg0[j] + Dv[j] / xg0[j] ) * ug0[j] + Dv[j] * uxs + xt[j] * ug0[j];
      }
   }

   //
   // assemble the linear system of equations
   //
   scratch_mtx_data_.resize( ( Ng + 1 ) * 5 );
   scratch_mtx_.resize( Ng + 1 );
   scratch_rhs_.resize( Ng + 1 );
   double*  Mtx_data = scratch_mtx_data_.data();
   double** Mtx      = scratch_mtx_.data();
   double*  rhs      = scratch_rhs_.data();
   for ( int i = 0; i <= Ng; i++ )
      Mtx[i] = &Mtx_data[i * 5];

ktim5+=timer.restart();
   // Assemble the coefficient matrix
   for ( int i = 1; i < Ng; i += 2 ) 
   {
      int    k       = ( i - 1 ) / 2;
      double h       = 0.5 * ( x1[ k + 1 ] - x1[ k ] );
      Mtx[ i ][ 0 ]  = 0.;
      Mtx[i][1]      = h / 24. + dtI * ( flux_p[0][i - 1] - flux_p[0][i] );
      Mtx[i][2]      = h * 22. / 24. + dtI * ( flux_p[1][i - 1] - flux_p[1][i] );
      Mtx[i][3]      = h / 24. + dtI * ( flux_p[2][i - 1] - flux_p[2][i] );
      Mtx[ i ][ 4 ]  = 0.;
   }

   for ( int i = 2; i < Ng; i += 2 ) 
   {
      int    k       = i / 2;

      double h       = 0.5 * ( x1[ k ] - x1[ k - 1 ] );
      Mtx[i][0]      = -h / 24. + dtI * flux_p[0][i - 1];
      Mtx[i][1]      = h * 5. / 24. + dtI * flux_p[1][i - 1];
      Mtx[i][2]      = h * 8. / 24. + dtI * flux_p[2][i - 1];

      h              = 0.5 * ( x1[ k + 1 ] - x1[ k ] );
      Mtx[i][2] += h * 8. / 24. - dtI * flux_p[0][i];
      Mtx[i][3] = h * 5. / 24. - dtI * flux_p[1][i];
      Mtx[i][4] = -h / 24. - dtI * flux_p[2][i];
   }

   int i         = 0;
   double h      = 0.5 * ( x1[ 1 ] - x1[ 0 ] );
   Mtx[i][2]        = h * 8. / 24. - dtI * flux_p[0][0];
   Mtx[i][3]        = h * 5. / 24. - dtI * flux_p[1][0];
   Mtx[i][4]        = -h / 24. - dtI * flux_p[2][0];

   i             = Ng;
   h             = 0.5 * ( x1[ M1 ] - x1[ M1 - 1 ] );
   Mtx[i][0]     = -h / 24. + dtI * flux_p[0][i - 1];
   Mtx[i][1]     = h * 5. / 24. + dtI * flux_p[1][i - 1];
   Mtx[i][2]     = h * 8. / 24. + dtI * flux_p[2][i - 1];

   ktim6 += timer.restart();

   // assemble the right hand side
   i        = 0;
   rhs[i]   = IntQs( x0, u0, 0, -1., ke[i], xi[i] ) + dtE * flux_u[i];

   for ( i = 1; i < Ng; i++ )
   {
      rhs[i] = IntQs( x0, u0, ke[i - 1], xi[i - 1], ke[i], xi[i] ) + dtE * ( flux_u[i] - flux_u[i - 1] );
   }

   i        = Ng;
   rhs[i]   = IntQs( x0, u0, ke[i - 1], xi[i - 1], M0 - 1, 1. ) + dtE * ( -flux_u[i - 1] );

   ktim7 += timer.restart();
   LsSolver53( Ng, Mtx, rhs, u1 );
   ktim8 += timer.restart();
   DbgLv( 2 ) << " Diff_C times 1-8" << ktim1 << ktim2 << ktim3 << ktim4 << ktim5 << ktim6 << ktim7 << ktim8;
}



////////////////////////////////////////////////////////////
//
// find in the mesh x0 the index of elem containing each xs, 
// and the xi-coordinates of xs in the elem 
//
// Note: xs has to be in increasing order
//       N0 = number of points in x0
//       Ns = number of points in xs
//
////////////////////////////////////////////////////////////

void US_LammAstfvm::LocateStar( int N0, const double* x0, int Ns, const double* xs, int* ke, double* xi )
{
   int eix = 1;

   for ( int j = 0; j < Ns; j++ )
   {
      while ( xs[ j ] > x0[ eix ]  &&  eix < ( N0 - 1 ) ) eix ++;

      ke[ j ] = eix - 1;
      xi[ j ] = ( xs[ j ]   - x0[ eix - 1 ] )
              / ( x0[ eix ] - x0[ eix - 1 ] ) * 2. - 1.;
   }
}
    
///////////////////////////////////////////////////////////////
//
//  Find the adjusted s and D values according to time t, location x,
//  and concentration C = u/x 
//  (note: the input is u=r*C)
//
///////////////////////////////////////////////////////////////
void US_LammAstfvm::AdjustSD( double t, int Nv, const double* x, const double* u, double* s_adj, double* D_adj ) const
{
   const double  Tempt  = 293.15;    // temperature in K
   const double  vbar_w = 0.72;
   const double  rho_w  = 0.998234;  //  density of water
   int     jj;
   QVector< double > CsaltVec( Nv );
   double* Csalt;
   double  Cm     = 0.0;
   double  rho;
   double  visc;
   //double  vbar   = 0.251;
   //double  vbar   = 0.72;      // 0.251; 
   //double  vbar   = model.components[ 0 ].vbar20;
   double  vbar   = model.components[ comp_x ].vbar20;
   QElapsedTimer timer;
   static thread_local int kst1 = 0; // Debug timing, per thread
   static thread_local int kst2 = 0;

   switch ( NonIdealCaseNo )
   {
      case 0:      // ideal, s=s_0, D=D_0

         for ( jj = 0; jj < Nv; jj++ ) 
         {
            s_adj[ jj ] = param_s ;
            D_adj[ jj ] = param_D ;
         }
         break;

      case 1:      // concentration dependent
         for ( jj = 0; jj < Nv; jj++ ) 
         {
            s_adj[ jj ] = param_s / ( 1. + sigma * u[ jj ] / x[ jj ] );
            D_adj[ jj ] = param_D / ( 1. + delta * u[ jj ] / x[ jj ] );
         }
         break;

      case 2: // co-sedimenting / band-forming
         if ( !cosed_components.isEmpty() )
         {
            scratch_visc_.resize( Nv );
            scratch_dens_.resize( Nv );
            double* Visc = scratch_visc_.data();
            double* Dens = scratch_dens_.data();

            // Accumulate 20 C-referenced density and viscosity increments only
            std::fill( Dens, Dens + Nv, 0.0 );
            std::fill( Visc, Visc + Nv, 0.0 );

            if ( cosed_needed && saltdata != nullptr )
            {
               saltdata->InterpolateCCosed( Nv, x, t, Dens, Visc );
            }
            if ( codiff_needed && bandFormingGradient != nullptr )
            {
               bandFormingGradient->interpolateCCodiff( Nv, x, t, simparams.temperature + K0, Dens, Visc );
            }

            const double D20w_correction_stem = ( simparams.temperature + K0 ) * VISC_20W / K20 * param_D20w;
            const double buoy_20w             = 1.0 - vbar * DENS_20W;
            const bool   buoy_20w_valid       = std::isfinite( buoy_20w ) && std::abs( buoy_20w ) >= 1.0e-12;
            const double s20w_correction_stem = buoy_20w_valid ? ( ( VISC_20W / buoy_20w ) * param_s20w ) : 0.0;

            const double sigmas    = qFuzzyIsNull( model.components[comp_x].sigma ) ? 0.0 : model.components[comp_x].sigma;
            const double deltas    = qFuzzyIsNull( model.components[comp_x].delta ) ? 0.0 : model.components[comp_x].delta;
            const bool   sigma_pos = sigmas > 0.0;
            const bool   delta_pos = deltas > 0.0;

            for ( jj = 0; jj < Nv; jj++ )
            {
               const double curDens = param_dens_tb + Dens[jj] * param_wdens_ratio;
               const double curVisc = param_visc_tb + Visc[jj] * param_wvisc_ratio;
               if ( !( curVisc > 0.0 ) || !std::isfinite( curVisc ) || !std::isfinite( curDens ) )
               {
                  s_adj[jj] = 0.0;
                  D_adj[jj] = 0.0;
                  continue;
               }

               const double inv_curVisc = 1.0 / curVisc;
               const double curConc     = ( x[jj] != 0.0 ) ? ( u[jj] / x[jj] ) : 0.0;

               double       sigma_corr = 1.0;
               if ( sigma_pos )
               {
                  const double denom = 1.0 + sigmas * curConc;
                  sigma_corr         = ( denom > 0.0 ) ? ( 1.0 / denom ) : 1.0;
               }

               double delta_corr = 1.0;
               if ( delta_pos )
               {
                  const double denom = 1.0 + deltas * curConc;
                  delta_corr         = ( denom > 0.0 ) ? ( 1.0 / denom ) : 1.0;
               }

               s_adj[jj] = buoy_20w_valid ? ( s20w_correction_stem * inv_curVisc * ( 1.0 - vbar * curDens ) * sigma_corr ) : 0.0;
               D_adj[jj] = D20w_correction_stem * inv_curVisc * delta_corr;
            }
            break;
         }

         //** salt-protein (legacy model.coSedSolute)
         timer.start();

         CsaltVec.resize( Nv );
         Csalt   = CsaltVec.data();
  
DbgLv(2) << "NonIdeal2: ntrp Salt";
         saltdata->InterpolateCSalt( Nv, x, t, Csalt );    // Csalt at (x, t)
kst1+=timer.restart();
         {
double rho0=0.0;
double rhom=0.0;
double rhoe=0.0;
double vis0=0.0;
double vism=0.0;
double vise=0.0;
double cms0=0.0;
double cmsm=0.0;
double cmse=0.0;
            double sA     = param_s * 1.00194 / ( 1.0 - vbar * rho_w );
            double dA     = param_D * Tempt * 1.00194 / 293.15;
            double Cmrt   = 0.0;
            double Cmsq   = 0.0;
            double Cmcu   = 0.0;
            double Cmqu   = 0.0;
           
            for ( jj = 0; jj < Nv; jj++ )
            {
               // The calculations below are a more efficient version of the
               //  following original computations:
               //
               //rho  = 0.998234 + Cm*( 12.68641e-2 + Cm*( 1.27445e-3 + 
               //        Cm*( -11.954e-4 + Cm*258.866e-6 ) ) ) + 6.e-6;
               //visc = 1.00194 - 19.4104e-3*sqrt(Cm) + Cm*( -4.07863e-2 + 
               //        Cm*( 11.5489e-3  + Cm*(-21.774e-4) ) ) - 0.00078;
               //s_adj[j] =(1-vbar*rho)*1.00194/((1-vbar_w*rho_w)*visc)*param_s;
               //D_adj[j] =(Tempt*1.00194)/(293.15*visc) * param_D;
      
               Cm         = Csalt[ jj ];            // Salt concentration
               Cmrt       = sqrt( Cm );             //  and powers of it
               Cmsq       = Cm * Cm;
               Cmcu       = Cm * Cmsq;
               Cmqu       = Cm * Cmcu;

               rho        =          d_coeff[ 0 ]
                            + Cmrt * d_coeff[ 1 ]
                            + Cm   * d_coeff[ 2 ]
                            + Cmsq * d_coeff[ 3 ]
                            + Cmcu * d_coeff[ 4 ]
                            + Cmqu * d_coeff[ 5 ];

               visc       =          v_coeff[ 0 ]
                            + Cmrt * v_coeff[ 1 ]
                            + Cm   * v_coeff[ 2 ]
                            + Cmsq * v_coeff[ 3 ]
                            + Cmcu * v_coeff[ 4 ]
                            + Cmqu * v_coeff[ 5 ];
               visc       = qAbs( visc );

               s_adj[ jj ] = sA * ( 1.0 - vbar * rho ) / visc;

               D_adj[ jj ] = dA / visc;
               //D_adj[ jj ] = qAbs( dA / visc );

if(jj==0){rho0=rho;vis0=visc;cms0=Cm;}
if(jj==Nv/2){rhom=rho;vism=visc;cmsm=Cm;}
if(jj==Nv-1){rhoe=rho;vise=visc;cmse=Cm;}
            }
DbgLv(2) << "AdjSD:   Csalt0 CsaltN Cm" << Csalt[0] << Csalt[Nv-1] << Cm;
DbgLv(2) << "AdjSD:    sadj 0 m n" << s_adj[0] << s_adj[Nv/2] << s_adj[Nv-1];
DbgLv(2) << "AdjSD:    Dadj 0 m n" << D_adj[0] << D_adj[Nv/2] << D_adj[Nv-1];
DbgLv(2) << "AdjSD:     rho 0,m,e" << rho0 << rhom << rhoe;
DbgLv(2) << "AdjSD:     visc 0,m,e" << vis0 << vism << vise;
DbgLv(2) << "AdjSD:     Cm   0,m,e" << cms0 << cmsm << cmse;
DbgLv(2) << "AdjSD:      vbar vbar_w rho_w" << vbar << vbar_w << rho_w;
DbgLv(2) << "AdjSD:       cmrt cm^2 cm^3 cm^4" << Cmrt << Cmsq << Cmcu << Cmqu;
DbgLv(2) << "AdjSD:        d_coeff[0] rho" << d_coeff[0] << rhoe;
DbgLv(2) << "AdjSD:        v_coeff[0] vis" << v_coeff[0] << vise;
         }

kst2+=timer.restart();
DbgLv(3) << "AdjSD:  times 1 2" << kst1 << kst2;
         break;

      case 3:      // compressibility
         {
            const int tmst_size = rpm_timestate.size();
            double    rpm_t0    = 0.0;
            if ( tmst_size > 0 )
            {
               const int    time_index_t0  = qBound( 0, static_cast<int>( t ), tmst_size - 1 );
               const int    time_index_t01 = qMin( time_index_t0 + 1, tmst_size - 1 );
               const double rpm_prior      = rpm_timestate[time_index_t0];
               const double rpm_after      = rpm_timestate[time_index_t01];
               const double at             = qBound( 0.0, t - static_cast<double>( time_index_t0 ), 1.0 );
               const double bt             = 1.0 - at;
               rpm_t0                      = rpm_prior * bt + rpm_after * at;
            }
            else if ( !simparams.speed_step.isEmpty() )
            {
               rpm_t0 = simparams.speed_step[0].rotorspeed;
            }

            const double rpm_rad  = rpm_t0 * M_PI / 30.0;
            const double dens_ref = density;
            const double factn    = 0.5 * dens_ref * ( rpm_rad * rpm_rad ) * compressib;
            const double msq      = param_m * param_m;
            const double buoy_ref = 1.0 - vbar * dens_ref;

            if ( std::abs( buoy_ref ) <= 1.0e-12 )
            {
               for ( jj = 0; jj < Nv; jj++ )
               {
                  s_adj[jj] = 0.0;
                  D_adj[jj] = param_D;
               }
               break;
            }

            const double inv_buoy_ref = 1.0 / buoy_ref;
            for ( jj = 0; jj < Nv; jj++ )
            {
               const double denom = 1.0 - factn * ( x[jj] * x[jj] - msq );
               if ( denom <= 0.0 )
               {
                  s_adj[jj] = 0.0;
                  D_adj[jj] = param_D;
                  continue;
               }
               rho         = dens_ref / denom;
               double beta = ( 1.0 - vbar * rho ) * inv_buoy_ref;
               s_adj[jj]   = param_s * beta;
               D_adj[jj]   = param_D;
            }
            DbgLv( 3 ) << "AdjSD: compr dens" << compressib << dens_ref;
            DbgLv( 3 ) << "AdjSD:    factn msq buoy" << factn << msq << buoy_ref;
            DbgLv( 3 ) << "AdjSD:   sadj 0 m n" << s_adj[0] << s_adj[Nv / 2] << s_adj[Nv - 1];
            DbgLv( 3 ) << "AdjSD:   Dadj 0 m n" << D_adj[0] << D_adj[Nv / 2] << D_adj[Nv - 1];
         }
         break;

      default:
         qDebug( "invalid case number for non-ideal sedimentation" );
         break;

   } // switch

   return;
}


///////////////////////////////////////////////////////////////////
//
// function [u1] = ProjectQ(x0, u0, x1)
//      Project piecewise quadratic solution u0 at x0 onto mesh x1
//      Note: u1 is defined so that mass conserved locally in each x1-elem
//
// Cao: 07/10/2009
//
///////////////////////////////////////////////////////////////////

void US_LammAstfvm::fun_phi( double x, double* y )
{
   double x2 = x * x;
   y[ 0 ] = 0.5 * ( x2 - x );
   y[ 1 ] = 1.0 - x2;
   y[ 2 ] = 0.5 * ( x2 + x );
}

void US_LammAstfvm::fun_dphi( double x, double* y )
{
   // quadratic basis
   double x2 = x * x;
   y[ 0 ] = 0.5 * ( x2 - x );
   y[ 1 ] = 1.0 - x2;
   y[ 2 ] = 0.5 * ( x2 + x );

   // derivatives
   y[ 3 ] = x - 0.5;
   y[ 4 ] = -2. * x;
   y[ 5 ] = x + 0.5;
}

void US_LammAstfvm::fun_Iphi( double x, double* y )
{
   double x2  = x * x;
   double x3  = x * x2 / 6.0;
          x2 *= 0.25;
   y[ 0 ] = x3 - x2;
   y[ 1 ] = x  - x3 * 2.0;
   y[ 2 ] = x3 + x2;
}

////////////////////////////////////////////
//
// integrate a quadratic function defined on (x[0], x[1])
// by nodal values u[0], u[1], u[2] from xi=xia to xib
// here x=x[0]+(x[1]-x[0])*(xi+1)/2
//
////////////////////////////////////////////
double US_LammAstfvm::IntQ( const double* x, const double* u, double xia, double xib )
{
   double intgrl;
   double phia[ 3 ];
   double phib[ 3 ];

   fun_Iphi( xia, phia );
   fun_Iphi( xib, phib );

   intgrl = ( x[ 1 ] - x[ 0 ] ) / 2. * (
              u[ 0 ] * ( phib[ 0 ] - phia[ 0 ] ) + 
              u[ 1 ] * ( phib[ 1 ] - phia[ 1 ] ) +
              u[ 2 ] * ( phib[ 2 ] - phia[ 2 ] ) );

   return( intgrl );
}

//////////////////////////////////////////////////////////////////
//
// integrate a piecewise quadratic function defined on mesh *x
// by nodal values *u from xia in elem ka to xib in elem kb
//
//////////////////////////////////////////////////////////////////
double US_LammAstfvm::IntQs( const double* x, const double* u, int ka, double xia, int kb, double xib )
{
   double intgrl;
   
   if ( ka == kb )
   {
      intgrl =  IntQ( x + ka, u + 2 * ka, xia, xib );
   }

   else       // integral across different elems of mesh x
   {
      intgrl  = IntQ( x + ka, u + 2 * ka, xia, 1.  );
      intgrl += IntQ( x + kb, u + 2 * kb, -1., xib );

      for ( int k = ka + 1; k <= kb - 1; k++ )
      {
         int k2  = k + k;
         intgrl += ( x[ k + 1 ] - x[ k ] )
            * ( u[ k2 ] + u[ k2 + 2 ] + 4. * u[ k2 + 1 ] ) / 6.;
      }
   }

   return ( intgrl );
}

/////////////////////////////////////////////////////////////////
//
// Interpolation-projection of a piecewise quadratic u0 on x0
// onto piecewise quadratic on mesh x1
//
// M0, M1 = number of elems in x0 and x1
//
/////////////////////////////////////////////////////////////////
void US_LammAstfvm::ProjectQ( int M0, const double* x0, const double* u0, int M1, const double* x1, double* u1 ) const
{
   double  intgrl;
   double  phi[ 3 ];

   scratch_ke_.resize( M1 + 1 );
   scratch_xi_.resize( M1 + 1 );
   int*    ke = scratch_ke_.data();
   double* xi = scratch_xi_.data();

   LocateStar( M0 + 1, x0, M1 + 1, x1, ke, xi );

   // u1 = u0 at all nodes 
   for ( int j = 0; j <= M1; j++ ) 
   {
      fun_phi( xi[ j ], phi );

      int idx     = 2 * ke[ j ];
      u1[ 2 * j ] = phi[ 0 ] * u0[ idx     ]
                  + phi[ 1 ] * u0[ idx + 1 ]
                  + phi[ 2 ] * u0[ idx + 2 ];
   }

   for ( int j = 0; j < M1; j++ ) 
   {
      int j2 = 2 * j; 

      intgrl = IntQs( x0, u0, ke[ j ], xi[ j ], ke[ j + 1 ], xi[ j + 1 ] );

      u1[ j2 + 1 ] =  1.5  * intgrl / ( x1[ j + 1 ] - x1[ j ] )
                    - 0.25 * ( u1[ j2 ] + u1[ j2 + 2 ] );
   }
}


///////////////////////////////////////////////////////
//
// LsSolver53
// Matrix A[m+1][5]: with A[i][2]=a_ii diagonal
//                        A[i][0]=A[i][4]=0, for i = odd
// m must be even
//
///////////////////////////////////////////////////////
void US_LammAstfvm::LsSolver53( int m, double **A, double *b, double *x )
{

  for ( int j = 0; j < m - 1; j += 2 )
  {
     int j1 = j + 1;
     int j2 = j + 2;

     double multi  = -A[ j1 ][ 1 ] / A[ j ][ 2 ];
     A[ j1 ][ 2 ] += multi * A[ j ][ 3 ];
     A[ j1 ][ 3 ] += multi * A[ j ][ 4 ];
     b[ j1 ]      += multi * b[ j ];

     multi         = -A[ j2 ][ 0 ] / A[ j ][ 2 ]; 
     A[ j2 ][ 1 ] += multi * A[ j ][ 3 ]; 
     A[ j2 ][ 2 ] += multi * A[ j ][ 4 ]; 
     b[ j2 ]      += multi * b[ j ]; 

     multi         = -A[ j2 ][ 1 ] / A[ j1 ][ 2 ]; 
     A[ j2 ][ 2 ] += multi * A[ j1 ][ 3 ]; 
     b[ j2 ]      += multi * b[ j1 ]; 
  }
    
  // Back-substitution 
  x[ m ]   = b[ m ] / A[ m ][ 2 ];

  for ( int j = m - 1; j > 0; j -= 2 )
  {
     int jm  = j - 1;
     int jp  = j + 1;

     x[ j  ] = ( b[ j  ] - A[ j  ][ 3 ] * x[ jp ] )
                         / A[ j  ][ 2 ];

     x[ jm ] = ( b[ jm ] - A[ jm ][ 3 ] * x[ j  ]
                         - A[ jm ][ 4 ] * x[ jp ] )
                         / A[ jm ][ 2 ];
  }

}

// Integral of omega-squared from ta to tb, s: rpm linear between the
// timestate's seconds, the integral of its square exact over each piece
double US_LammAstfvm::w2_integral( double ta, double tb ) const
{
   if ( tb <= ta )
   {
      return 0.0;
   }

   const int nn = rpm_timestate.size();
   if ( nn < 2 )
   {
      const double w2_fallback =
         ( nn == 1 ) ? sq( rpm_timestate[0] * M_PI / 30.0 )
                     : ( simparams.speed_step.isEmpty() ? param_w2 : sq( simparams.speed_step[0].rotorspeed * M_PI / 30.0 ) );
      return w2_fallback * ( tb - ta );
   }

   const double t_end  = static_cast<double>( nn - 1 );
   const auto   rpm_at = [&]( double tt )
   {
      const int    ii = qBound( 0, static_cast<int>( tt ), nn - 2 );
      const double ff = qBound( 0.0, tt - ii, 1.0 );
      return rpm_timestate[ii] * ( 1.0 - ff ) + rpm_timestate[ii + 1] * ff;
   };

   double       integral = 0.0;
   double       tt       = qBound( 0.0, ta, t_end );
   double       rr       = rpm_at( tt );
   const double te       = qBound( 0.0, tb, t_end );
   while ( tt < te )
   {
      const double tn = qMin( te, std::floor( tt ) + 1.0 );
      const double rn = rpm_at( tn );
      integral += ( rr * rr + rr * rn + rn * rn ) / 3.0 * ( tn - tt );
      tt = tn;
      rr = rn;
   }
   // Past the timestate's end, its last speed
   if ( tb > t_end )
   {
      integral += sq( rpm_timestate[nn - 1] ) * ( tb - qMax( ta, t_end ) );
   }
   return integral * sq( M_PI / 30.0 );
}

// determine the non-ideal case number: 0/1/2/3
int US_LammAstfvm::nonIdealCaseNo()
{
   int rc = 0;

   if ( comp_x > 0 && cosed_components.isEmpty() )
   {
      return rc;
   }

   NonIdealCaseNo = 0; // ideal

   const US_Model::SimulationComponent* sc = &model.components[comp_x];

   if ( sc->sigma != 0.0 || sc->delta != 0.0 )
   { // non-zero sigma or delta given: concentration-dependent
      NonIdealCaseNo = 1;
   }

   if ( model.coSedSolute >= 0 )
   { // co-sedimentation solute index not -1: co-sedimenting
      if ( NonIdealCaseNo != 0 )
      {
         rc = 2;
      }

      NonIdealCaseNo = 2;
   }

   if ( compressib > 0.0 )
   { // compressibility factor positive: compressibility
      if ( NonIdealCaseNo != 0 )
      {
         rc = 3;
      }

      NonIdealCaseNo = 3;
   }

   if ( !cosed_components.isEmpty() )
   { // explicit co-sedimenting/band-forming buffer components
      if ( NonIdealCaseNo != 0 && NonIdealCaseNo != 1 )
      {
         rc = 2;
      }

      NonIdealCaseNo = 2;
   }

   return rc;
}

// perform quadratic interpolation to fill out full concentration vector
void US_LammAstfvm::quadInterpolate( const double*          x0,
                                     const double*          u0,
                                     int                    N0,
                                     const QVector<double>& xout,
                                     QVector<double>&       cout )
{
   int    nout = xout.size();         // output concentrations count
   if ( nout == 0 || N0 < 2 )
   {
      return;
   }
   int    kk   = 0;                   // initial output index
   double xv   = xout[ 0 ];           // first output X
   double yv;                         // output Y

   int    ii   = 2;                   // next x0 index to x3
   int    jj   = 3;                   // next u0 index to y2
   double x1   = x0[ 0 ];             // initial start X
   double x3   = x0[ 1 ];             // initial end X
   double x2   = ( x1 + x3 ) * 0.5;   // initial mid-point X
   double y1   = u0[ 0 ];             // initial start Y
   double y2   = u0[ 1 ];             // initial mid-point Y
   double y3   = u0[ 2 ];             // initial end Y

   cout.resize( nout );

   while ( kk < nout )
   {  // loop to output interpolated concentrations
      xv   = xout[ kk ];              // X for which we need a Y

      while ( xv > x3  &&  ii < N0 )
      {  // if need be, walk up input until between x values
         x1   = x3;                   // start x (previous end)
         x3   = x0[ ii++ ];           // end (next) x
         y1   = y3;                   // y at start x
         y2   = u0[ jj++ ];           // y at mid-point
         y3   = u0[ jj++ ];           // y at end (next) x

      }
      x2   = ( x1 + x3 ) * 0.5;    // mid-point x
//y1 /= x1;
//y2 /= x2;
//y3 /= x3;

      // do the quadratic interpolation of this Y (C*r)
      yv    =
         (( ( xv - x2 ) * ( xv - x3 ) ) / ( ( x1 - x2 ) * ( x1 - x3 ) )) * y1 +
         (( ( xv - x1 ) * ( xv - x3 ) ) / ( ( x2 - x1 ) * ( x2 - x3 ) )) * y2 +
         (( ( xv - x1 ) * ( xv - x2 ) ) / ( ( x3 - x1 ) * ( x3 - x2 ) )) * y3;
//y1 *= x1;
//y2 *= x2;
//y3 *= x3;

      // output interpolated concentration with r factor removed (C = (C*r)/r)
      cout[ kk++ ] = yv / xv;
//cout[ kk++ ] = yv;
   }

}

// load MfemData object used internally from caller's RawData object
void US_LammAstfvm::load_mfem_data( US_DataIO::RawData& edata, US_AstfemMath::MfemData& fdata, bool zeroout ) const
{
   int  nscan  = edata.scanData.size();  // scan count
//   int  nconc  = edata.x.size();         // concentrations count
   int  nconc  = edata.xvalues.size();   // concentrations count
   if ( nscan == 0 || nconc == 0 )
   {
      return;
   }
   fdata.id    = edata.description;
   fdata.cell  = edata.cell;
   fdata.scan  .resize( nscan );         // mirror number of scans
   fdata.radius.resize( nconc );         // mirror number of radius values

   for ( int ii = 0; ii < nscan; ii++ )
   {  // copy over all scans
      US_AstfemMath::MfemScan* fscan = &fdata.scan[ ii ];

      fscan->temperature = edata.scanData[ ii ].temperature;
      fscan->rpm         = edata.scanData[ ii ].rpm;
      fscan->time        = edata.scanData[ ii ].seconds;
      fscan->omega_s_t   = edata.scanData[ ii ].omega2t;
#if 0
      fscan->conc.resize( nconc );        // mirror number of concentrations

      if ( zeroout )
      {  // if so specified, set concentrations to zero
         fscan->conc.fill( 0.0 );
      }

      else
      {  // otherwise, copy input
         for ( int jj = 0; jj < nconc; jj++ )
         {  // copy all concentrations for a scan
            fscan->conc[ ii ] = edata.value( ii, jj );
         }
      }
   }

   for ( int jj = 0; jj < nconc; jj++ )
   {  // copy all radius values
      fdata.radius[ jj ] = edata.radius( jj );
   }
#endif
#if 1
      if ( zeroout )
         fscan->conc.fill( 0.0, nconc ); // if so specified, set concentrations to zero

      else                        // Otherwise, copy concentrations
         fscan->conc        = edata.scanData[ ii ].rvalues;
   }
   fdata.radius       = edata.xvalues;
int nn=fdata.radius.size() - 1;
int mm=nn/2;
DbgLv(2) << "LdDa:  n r0 rm rn" << nn << fdata.radius[0] << fdata.radius[mm] << fdata.radius[nn];
#endif
}

// store MfemData object used internally into caller's RawData object
void US_LammAstfvm::store_mfem_data( US_DataIO::RawData& edata, US_AstfemMath::MfemData& fdata ) const
{
   int  nscan  = fdata.scan.size();     // scan count
   int  nconc  = fdata.radius.size();   // concentrations count
   if ( nscan == 0 || nconc == 0 )
   {
      return;
   }

   edata.description = fdata.id;
   edata.cell        = fdata.cell;
   edata.xvalues     = fdata.radius;
   edata.scanData.resize( nscan );      // mirror number of scans

   for ( int ii = 0; ii < nscan; ii++ )
   {  // copy over each scan
      US_AstfemMath::MfemScan* fscan = &fdata.scan    [ ii ];
      US_DataIO::Scan*         escan = &edata.scanData[ ii ];

      escan->temperature = fscan->temperature;
      escan->rpm         = fscan->rpm;
      escan->seconds     = fscan->time;
      escan->omega2t     = fscan->omega_s_t;
      escan->plateau     = fdata.radius[ nconc - 1 ];
      escan->rvalues     = fscan->conc;
   }
}

void US_LammAstfvm::setStopFlag( bool flag )
{
   stopFlag  = flag;
   DbgLv( 2 ) << "setStopFlag" << stopFlag.load();
}

void US_LammAstfvm::setMovieFlag( bool flag )
{
   movieFlag = flag;
#ifndef NO_DB
   if ( qApp != nullptr && QThread::currentThread() == qApp->thread() )
   {
      qApp->processEvents();
   }
#endif
   DbgLv( 2 ) << "setMovieFlag" << movieFlag;
}

void US_LammAstfvm::setImplicitWeight( const double theta )
{
   if ( !std::isfinite( theta ) )
   {
      return;
   }
   theta_impl = qBound( 0.5, theta, 1.0 );
}
