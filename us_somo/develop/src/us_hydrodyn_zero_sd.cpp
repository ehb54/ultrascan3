#include "../include/us_hydrodyn_zero_sd.h"
#include "../include/us_util.h"
#include <QMessageBox>
#include <QPushButton>
#include <algorithm>

bool US_Hydrodyn_Zero_SD::some_zero( const vector < double > & e )
{
   bool positive = false;
   bool not_pos  = false;
   for ( int i = 0; i < (int) e.size(); i++ )
   {
      if ( e[ i ] > 0e0 )
      {
         positive = true;
      }
      else
      {
         not_pos = true;
      }
   }
   return positive && not_pos;
}

bool US_Hydrodyn_Zero_SD::none_positive( const vector < double > & e )
{
   for ( int i = 0; i < (int) e.size(); i++ )
   {
      if ( e[ i ] > 0e0 )
      {
         return false;
      }
   }
   return true;
}

bool US_Hydrodyn_Zero_SD::fill( const vector < double > & x, vector < double > & e )
{
   int n = (int) e.size();
   if ( (int) x.size() != n )
   {
      return false;
   }
   vector < int > pos;
   for ( int i = 0; i < n; i++ )
   {
      if ( e[ i ] > 0e0 )
      {
         pos.push_back( i );
      }
   }
   if ( !pos.size() )
   {
      return false;
   }
   vector < double > filled = e;
   int k = 0;                    // pos[ k ]: the first positive one after i
   for ( int i = 0; i < n; i++ )
   {
      if ( e[ i ] > 0e0 )
      {
         continue;
      }
      while ( k < (int) pos.size() && pos[ k ] < i )
      {
         k++;
      }
      if ( k == 0 )
      {
         filled[ i ] = e[ pos[ 0 ] ];
      }
      else if ( k == (int) pos.size() )
      {
         filled[ i ] = e[ pos.back() ];
      }
      else
      {
         int a = pos[ k - 1 ];
         int b = pos[ k ];
         filled[ i ] = e[ a ] + ( x[ i ] - x[ a ] ) / ( x[ b ] - x[ a ] ) * ( e[ b ] - e[ a ] );
      }
   }
   e = filled;
   return true;
}

void US_Hydrodyn_Zero_SD::describe( const QString &           name,
                                    const vector < double > & x,
                                    const vector < double > & e,
                                    QString &                 line,
                                    QString &                 notice )
{
   int count   = 0;
   int run     = 0;
   int longest = 0;
   int first   = -1;
   int last    = -1;
   for ( int i = 0; i < (int) e.size(); i++ )
   {
      if ( e[ i ] > 0e0 )
      {
         run = 0;
         continue;
      }
      count++;
      run++;
      longest = max( longest, run );
      if ( first < 0 )
      {
         first = i;
      }
      last = i;
   }
   QString where;
   if ( first >= 0 && last < (int) x.size() )
   {
      where = first == last
         ? QString( us_tr( "at q %1" ) ).arg( x[ first ], 0, 'g', 5 )
         : QString( us_tr( "q %1 to %2, longest run %3" ) ).arg( x[ first ], 0, 'g', 5 ).arg( x[ last ], 0, 'g', 5 ).arg( longest );
   }
   line   = QString( us_tr( "%1: %2 of %3 points, %4" ) ).arg( name ).arg( count ).arg( (int) e.size() ).arg( where );
   notice = QString( us_tr( "%1 has %2 of %3 standard deviations at zero or less (%4)" ) )
      .arg( name ).arg( count ).arg( (int) e.size() ).arg( where );
}

US_Hydrodyn_Zero_SD::choice US_Hydrodyn_Zero_SD::ask( QWidget * parent, const QString & title, const QStringList & lines )
{
   const int max_shown = 12;
   QString list = QStringList( lines.mid( 0, max_shown ) ).join( "\n" );
   if ( lines.size() > max_shown )
   {
      list += QString( us_tr( "\n... and %1 more file(s), listed in the messages" ) ).arg( lines.size() - max_shown );
   }
   QMessageBox mb( QMessageBox::Question, title,
                   QString( us_tr( "Some standard deviations are zero or less in %1 file(s):\n\n%2\n\n"
                                   "Interpolate them in q between the nearest positive ones (at the start or the end of a "
                                   "curve, the nearest one), drop those points, or drop all of the file's standard deviations?" ) )
                   .arg( lines.size() ).arg( list ),
                   QMessageBox::NoButton, parent );
   QPushButton * b_interp = mb.addButton( us_tr( "Interpolate" ), QMessageBox::AcceptRole );
   QPushButton * b_points = mb.addButton( us_tr( "Drop those points" ), QMessageBox::AcceptRole );
   QPushButton * b_all    = mb.addButton( us_tr( "Drop all SDs" ), QMessageBox::RejectRole );
   mb.setDefaultButton( b_interp );
   mb.setEscapeButton( b_all );
   mb.exec();
   if ( mb.clickedButton() == b_interp )
   {
      return INTERPOLATE;
   }
   if ( mb.clickedButton() == b_points )
   {
      return DROP_POINTS;
   }
   return DROP_ALL;
}

QString US_Hydrodyn_Zero_SD::apply( choice               c,
                                    vector < QString > & x_string,
                                    vector < double >  & x,
                                    vector < double >  & I,
                                    vector < double >  & e,
                                    bool               & keep_e )
{
   if ( c == INTERPOLATE && fill( x, e ) )
   {
      keep_e = true;
      return us_tr( "interpolated" );
   }
   if ( c == DROP_POINTS &&
        x.size() == e.size() &&
        I.size() == e.size() &&
        x_string.size() == e.size() &&
        !none_positive( e ) )
   {
      vector < QString > nxs;
      vector < double >  nx;
      vector < double >  nI;
      vector < double >  ne;
      for ( int i = 0; i < (int) e.size(); i++ )
      {
         if ( e[ i ] > 0e0 )
         {
            nxs.push_back( x_string[ i ] );
            nx .push_back( x       [ i ] );
            nI .push_back( I       [ i ] );
            ne .push_back( e       [ i ] );
         }
      }
      x_string = nxs;
      x        = nx;
      I        = nI;
      e        = ne;
      keep_e   = true;
      return us_tr( "those points dropped" );
   }
   e.clear();
   keep_e = false;
   return us_tr( "all of its standard deviations dropped" );
}
