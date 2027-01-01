#include "../include/us3_defines.h"
#include "../include/us_hydrodyn.h"
#include "../include/us_revision.h"
#include "../include/us_hydrodyn_saxs_buffer.h"
#include "../include/us_hydrodyn_saxs_buffer_nth.h"
#include "../include/us_hydrodyn_saxs_buffer_frames.h"
#include "../include/us_plot_util.h"
#include <qwt_plot_intervalcurve.h>
#include <qwt_interval_symbol.h>
#include <qwt_symbol.h>
#include "../include/us_hydrodyn_saxs_buffer_dilutions.h"
#include "../include/us_hydrodyn_saxs_buffer_upturn.h"
#include "../include/us_hydrodyn_zero_sd.h"
#include "../include/us_hydrodyn_saxs_conc.h"
#if QT_VERSION >= 0x040000
#include <qwt_scale_engine.h>
//Added by qt3to4:
#include <QBoxLayout>
#include <QMenu>
#include <QActionGroup>
#include <QVBoxLayout>
#include <QFrame>
#include <QLabel>
 //#include <Q3PopupMenu>
#include <QHBoxLayout>
#include <QTextStream>
#include <QMouseEvent>
#include <QCloseEvent>
#include <QGridLayout>
#include <QDialog>
#include <QDoubleValidator>
#endif
#include <QRegularExpression>
#include <QTimer>
#include <QFormLayout>
#include <QLineEdit>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QSpinBox>
#include <QCheckBox>
#include <QCryptographicHash>
#include <random>
#include <algorithm>

// note: this program uses cout and/or cerr and this should be replaced

static std::basic_ostream<char>& operator<<(std::basic_ostream<char>& os, const QString& str) { 
   return os << qPrintable(str);
}

#define SLASH QDir::separator()
#define Q_VAL_TOL 5e-6

US_Hydrodyn_Saxs_Buffer::US_Hydrodyn_Saxs_Buffer(
                                               csv csv1,
                                               void *us_hydrodyn, 
                                               QWidget *p, 
                                               const char *
                                               ) : QFrame( p )
{
   this->csv1 = csv1;
   this->us_hydrodyn = us_hydrodyn;
   USglobal = new US_Config();
   title = us_tr( "US-SOMO: SAXS: Data Utility" );
   setPalette( PALET_FRAME );
   setWindowTitle( title );
   order_ascending = false;
   conc_widget     = false;
#if QT_VERSION >= 0x040000
   legend_vis      = false;
#endif

   QDir::setCurrent( ((US_Hydrodyn *)us_hydrodyn)->somo_dir + QDir::separator() + "saxs" );

   saxs_widget = &(((US_Hydrodyn *) us_hydrodyn)->saxs_plot_widget);
   saxs_window = ((US_Hydrodyn *) us_hydrodyn)->saxs_plot_window;
   ((US_Hydrodyn *) us_hydrodyn)->saxs_buffer_widget = true;
   plot_dist_zoomer = (ScrollZoomer *) 0;

   best_fitness = 1e99;
   disable_updates = false;
   shared_on       = false;
   avg_options_load();
   setupGUI();
   avg_options_tooltips();
   running = false;
   axis_y_log = true;
   axis_x_log = false;
   pen_width  = 1;
   pb_axis_y->setText( axis_y_log ? us_tr( "Lin Y" ) : us_tr( "Log Y" ) );
   pb_axis_x->setText( axis_x_log ? us_tr( "Lin X" ) : us_tr( "Log X" ) );
   join_adjust_lowq = true;

   update_enables();

   global_Xpos += 30;
   global_Ypos += 30;

   t_csv->horizontalHeader()->setMaximumHeight( 23 );
   unsigned int csv_height = 38;
   unsigned int csv_width = t_csv->columnWidth(0) + 49;
   for ( int i = 0; i < t_csv->rowCount(); i++ )
   {
      csv_height += t_csv->rowHeight(i);
   }
   for ( int i = 1; i < t_csv->columnCount(); i++ )
   {
      csv_width += t_csv->columnWidth(i);
   }
   if ( csv_height > 800 )
   {
      csv_height = 800;
   }
   if ( csv_width > 1100 )
   {
      csv_width = 1100;
   }

   t_csv->setMinimumHeight( csv_height );

   // cout << QString("csv size %1 %2\n").arg(csv_height).arg(csv_width);
#if defined(DOES_WORK)
   lb_files        ->setMaximumWidth( 3 * csv_width / 7 );
   lb_created_files->setMaximumWidth( 3 * csv_width / 7 );
   editor          ->setMaximumWidth( 3 * csv_width / 7 );
   plot_dist    ->setMinimumWidth( 2 * csv_width / 3 );
#endif
   //    lb_files        ->setMaximumWidth( csv_width / 3 );
   //    lb_created_files->setMaximumWidth( csv_width / 3 );
   //    editor          ->setMaximumWidth( csv_width / 3 );

   int percharwidth = 1 + ( 7 * ( USglobal->config_list.fontSize - 1 ) / 10 );

   {
      vector < QPushButton * > pbs;
      // pbs.push_back( pb_add_files );
      // pbs.push_back( pb_conc );
      // pbs.push_back( pb_clear_files );

      // pbs.push_back( pb_select_all );
      pbs.push_back( pb_similar_files );
      pbs.push_back( pb_regex_load );
      pbs.push_back( pb_invert );
      // pbs.push_back( pb_adjacent );
      pbs.push_back( pb_select_nth );
      pbs.push_back( pb_color_rotate );
      pbs.push_back( pb_to_saxs );
      pbs.push_back( pb_view );
      pbs.push_back( pb_rescale );
      pbs.push_back( pb_normalize );

      pbs.push_back( pb_legend );
      pbs.push_back( pb_width );
      pbs.push_back( pb_axis_x );
      pbs.push_back( pb_axis_y );
      pbs.push_back( pb_wheel_cancel );
      pbs.push_back( pb_wheel_save );
      pbs.push_back( pb_wheel_save );
      pbs.push_back( pb_crop_undo );
      pbs.push_back( pb_join_start );
      pbs.push_back( pb_join_swap );
      pbs.push_back( pb_join_fit_scaling );
      pbs.push_back( pb_join_fit_linear );

      // pbs.push_back( pb_avg );
      // pbs.push_back( pb_conc_avg );
      // pbs.push_back( pb_select_all_created );
      // pbs.push_back( pb_adjacent_created );
      // pbs.push_back( pb_save_created_csv );
      // pbs.push_back( pb_save_created );
      // pbs.push_back( pb_show_created );
      // pbs.push_back( pb_show_only_created );
        
      for ( unsigned int i = 0; i < pbs.size(); i++ )
      {
         pbs[ i ]->setMaximumWidth( percharwidth * ( pbs[ i ]->text().length() + 2 ) );
      }
   }
   
   // lbl_dir        ->setMaximumWidth( lb_files->width() - cb_lock_dir->width() );
   // lbl_created_dir->setMaximumWidth( lb_files->width() );

   // int left_over = ( csv_width / 3 ) - pb_regex_load->maximumWidth();
   // le_regex->setMaximumWidth( left_over / 3 );
   // le_regex_args->setMaximumWidth( left_over - le_regex->maximumWidth() );

   // progress        ->setMaximumWidth( csv_width / 3 );
   pb_help         ->setMinimumWidth( csv_width / 3 );
   pb_cancel       ->setMinimumWidth( csv_width / 3 );

   setGeometry(global_Xpos, global_Ypos, csv_width, 100 + csv_height );
   pb_set_buffer->setMaximumWidth ( pb_select_all->width() + 10 );
   pb_set_empty ->setMaximumWidth ( pb_select_all->width() + 10 );
   pb_set_signal->setMaximumWidth ( pb_select_all->width() + 10 );
   plot_colors.clear( );

   QColor bgc = plot_dist->canvasBackground().color();

   push_back_color_if_ok( bgc, Qt::yellow );
   push_back_color_if_ok( bgc, Qt::green );
   push_back_color_if_ok( bgc, Qt::cyan );
   push_back_color_if_ok( bgc, Qt::blue );
   push_back_color_if_ok( bgc, Qt::red );
   push_back_color_if_ok( bgc, Qt::magenta );
   push_back_color_if_ok( bgc, Qt::darkYellow );
   push_back_color_if_ok( bgc, Qt::darkGreen );
   push_back_color_if_ok( bgc, Qt::darkCyan );
   push_back_color_if_ok( bgc, Qt::darkBlue );
   push_back_color_if_ok( bgc, Qt::darkRed );
   push_back_color_if_ok( bgc, Qt::darkMagenta );
   push_back_color_if_ok( bgc, Qt::white );
   push_back_color_if_ok( bgc, QColor( 240, 248, 255 ) ); /* Alice Blue */
   push_back_color_if_ok( bgc, QColor( 250, 235, 215 ) ); /* Antique White */
   push_back_color_if_ok( bgc, QColor( 0, 255, 255 ) ); /* Aqua* */
   push_back_color_if_ok( bgc, QColor( 127, 255, 212 ) ); /* Aquamarine */
   push_back_color_if_ok( bgc, QColor( 240, 255, 255 ) ); /* Azure */
   push_back_color_if_ok( bgc, QColor( 245, 245, 220 ) ); /* Beige */
   push_back_color_if_ok( bgc, QColor( 255, 228, 196 ) ); /* Bisque */
   push_back_color_if_ok( bgc, QColor( 0, 0, 0 ) ); /* Black* */
   push_back_color_if_ok( bgc, QColor( 255, 235, 205 ) ); /* Blanched Almond */
   push_back_color_if_ok( bgc, QColor( 0, 0, 255 ) ); /* Blue* */
   push_back_color_if_ok( bgc, QColor( 138, 43, 226 ) ); /* Blue-Violet */
   push_back_color_if_ok( bgc, QColor( 165, 42, 42 ) ); /* Brown */
   push_back_color_if_ok( bgc, QColor( 222, 184, 135 ) ); /* Burlywood */
   push_back_color_if_ok( bgc, QColor( 95, 158, 160 ) ); /* Cadet Blue */
   push_back_color_if_ok( bgc, QColor( 127, 255, 0 ) ); /* Chartreuse */
   push_back_color_if_ok( bgc, QColor( 210, 105, 30 ) ); /* Chocolate */
   push_back_color_if_ok( bgc, QColor( 255, 127, 80 ) ); /* Coral */
   push_back_color_if_ok( bgc, QColor( 100, 149, 237 ) ); /* Cornflower Blue */
   push_back_color_if_ok( bgc, QColor( 255, 248, 220 ) ); /* Cornsilk */
   push_back_color_if_ok( bgc, QColor( 0, 255, 255 ) ); /* Cyan */
   push_back_color_if_ok( bgc, QColor( 0, 0, 139 ) ); /* Dark Blue */
   push_back_color_if_ok( bgc, QColor( 0, 139, 139 ) ); /* Dark Cyan */
   push_back_color_if_ok( bgc, QColor( 184, 134, 11 ) ); /* Dark Goldenrod */
   push_back_color_if_ok( bgc, QColor( 169, 169, 169 ) ); /* Dark Gray */
   push_back_color_if_ok( bgc, QColor( 0, 100, 0 ) ); /* Dark Green */
   push_back_color_if_ok( bgc, QColor( 189, 183, 107 ) ); /* Dark Khaki */
   push_back_color_if_ok( bgc, QColor( 139, 0, 139 ) ); /* Dark Magenta */
   push_back_color_if_ok( bgc, QColor( 85, 107, 47 ) ); /* Dark Olive Green */
   push_back_color_if_ok( bgc, QColor( 255, 140, 0 ) ); /* Dark Orange */
   push_back_color_if_ok( bgc, QColor( 153, 50, 204 ) ); /* Dark Orchid */
   push_back_color_if_ok( bgc, QColor( 139, 0, 0 ) ); /* Dark Red */
   push_back_color_if_ok( bgc, QColor( 233, 150, 122 ) ); /* Dark Salmon */
   push_back_color_if_ok( bgc, QColor( 143, 188, 143 ) ); /* Dark Sea Green */
   push_back_color_if_ok( bgc, QColor( 72, 61, 139 ) ); /* Dark Slate Blue */
   push_back_color_if_ok( bgc, QColor( 47, 79, 79 ) ); /* Dark Slate Gray */
   push_back_color_if_ok( bgc, QColor( 0, 206, 209 ) ); /* Dark Turquoise */
   push_back_color_if_ok( bgc, QColor( 148, 0, 211 ) ); /* Dark Violet */
   push_back_color_if_ok( bgc, QColor( 255, 20, 147 ) ); /* Deep Pink */
   push_back_color_if_ok( bgc, QColor( 0, 191, 255 ) ); /* Deep Sky Blue */
   push_back_color_if_ok( bgc, QColor( 105, 105, 105 ) ); /* Dim Gray */
   push_back_color_if_ok( bgc, QColor( 30, 144, 255 ) ); /* Dodger Blue */
   push_back_color_if_ok( bgc, QColor( 178, 34, 34 ) ); /* Firebrick */
   push_back_color_if_ok( bgc, QColor( 255, 250, 240 ) ); /* Floral White */
   push_back_color_if_ok( bgc, QColor( 34, 139, 34 ) ); /* Forest Green */
   push_back_color_if_ok( bgc, QColor( 255, 0, 255 ) ); /* Fuschia* */
   push_back_color_if_ok( bgc, QColor( 220, 220, 220 ) ); /* Gainsboro */
   push_back_color_if_ok( bgc, QColor( 255, 250, 250 ) ); /* Ghost White */
   push_back_color_if_ok( bgc, QColor( 255, 215, 0 ) ); /* Gold */
   push_back_color_if_ok( bgc, QColor( 218, 165, 32 ) ); /* Goldenrod */
   push_back_color_if_ok( bgc, QColor( 128, 128, 128 ) ); /* Gray* */
   push_back_color_if_ok( bgc, QColor( 0, 128, 0 ) ); /* Green* */
   push_back_color_if_ok( bgc, QColor( 173, 255, 47 ) ); /* Green-Yellow */
   push_back_color_if_ok( bgc, QColor( 240, 255, 240 ) ); /* Honeydew */
   push_back_color_if_ok( bgc, QColor( 255, 105, 180 ) ); /* Hot Pink */
   push_back_color_if_ok( bgc, QColor( 205, 92, 92 ) ); /* Indian Red */
   push_back_color_if_ok( bgc, QColor( 255, 255, 240 ) ); /* Ivory */
   push_back_color_if_ok( bgc, QColor( 240, 230, 140 ) ); /* Khaki */
   push_back_color_if_ok( bgc, QColor( 230, 230, 250 ) ); /* Lavender */
   push_back_color_if_ok( bgc, QColor( 255, 240, 245 ) ); /* Lavender Blush */
   push_back_color_if_ok( bgc, QColor( 124, 252, 0 ) ); /* Lawn Green */
   push_back_color_if_ok( bgc, QColor( 255, 250, 205 ) ); /* Lemon Chiffon */
   push_back_color_if_ok( bgc, QColor( 173, 216, 230 ) ); /* Light Blue */
   push_back_color_if_ok( bgc, QColor( 240, 128, 128 ) ); /* Light Coral */
   push_back_color_if_ok( bgc, QColor( 224, 255, 255 ) ); /* Light Cyan */
   push_back_color_if_ok( bgc, QColor( 238, 221, 130 ) ); /* Light Goldenrod */
   push_back_color_if_ok( bgc, QColor( 250, 250, 210 ) ); /* Light Goldenrod Yellow */
   push_back_color_if_ok( bgc, QColor( 211, 211, 211 ) ); /* Light Gray */
   push_back_color_if_ok( bgc, QColor( 144, 238, 144 ) ); /* Light Green */
   push_back_color_if_ok( bgc, QColor( 255, 182, 193 ) ); /* Light Pink */
   push_back_color_if_ok( bgc, QColor( 255, 160, 122 ) ); /* Light Salmon */
   push_back_color_if_ok( bgc, QColor( 32, 178, 170 ) ); /* Light Sea Green */
   push_back_color_if_ok( bgc, QColor( 135, 206, 250 ) ); /* Light Sky Blue */
   push_back_color_if_ok( bgc, QColor( 132, 112, 255 ) ); /* Light Slate Blue */
   push_back_color_if_ok( bgc, QColor( 119, 136, 153 ) ); /* Light Slate Gray */
   push_back_color_if_ok( bgc, QColor( 176, 196, 222 ) ); /* Light Steel Blue */
   push_back_color_if_ok( bgc, QColor( 255, 255, 224 ) ); /* Light Yellow */
   push_back_color_if_ok( bgc, QColor( 0, 255, 0 ) ); /* Lime* */
   push_back_color_if_ok( bgc, QColor( 50, 205, 50 ) ); /* Lime Green */
   push_back_color_if_ok( bgc, QColor( 250, 240, 230 ) ); /* Linen */
   push_back_color_if_ok( bgc, QColor( 255, 0, 255 ) ); /* Magenta */
   push_back_color_if_ok( bgc, QColor( 128, 0, 0 ) ); /* Maroon* */
   push_back_color_if_ok( bgc, QColor( 102, 205, 170 ) ); /* Medium Aquamarine */
   push_back_color_if_ok( bgc, QColor( 0, 0, 205 ) ); /* Medium Blue */
   push_back_color_if_ok( bgc, QColor( 186, 85, 211 ) ); /* Medium Orchid */
   push_back_color_if_ok( bgc, QColor( 147, 112, 219 ) ); /* Medium Purple */
   push_back_color_if_ok( bgc, QColor( 60, 179, 113 ) ); /* Medium Sea Green */
   push_back_color_if_ok( bgc, QColor( 123, 104, 238 ) ); /* Medium Slate Blue */
   push_back_color_if_ok( bgc, QColor( 0, 250, 154 ) ); /* Medium Spring Green */
   push_back_color_if_ok( bgc, QColor( 72, 209, 204 ) ); /* Medium Turquoise */
   push_back_color_if_ok( bgc, QColor( 199, 21, 133 ) ); /* Medium Violet-Red */
   push_back_color_if_ok( bgc, QColor( 25, 25, 112 ) ); /* Midnight Blue */
   push_back_color_if_ok( bgc, QColor( 245, 255, 250 ) ); /* Mint Cream */
   push_back_color_if_ok( bgc, QColor( 255, 228, 225 ) ); /* Misty Rose */
   push_back_color_if_ok( bgc, QColor( 255, 228, 181 ) ); /* Moccasin */
   push_back_color_if_ok( bgc, QColor( 255, 222, 173 ) ); /* Navajo White */
   push_back_color_if_ok( bgc, QColor( 0, 0, 128 ) ); /* Navy* */
   push_back_color_if_ok( bgc, QColor( 253, 245, 230 ) ); /* Old Lace */
   push_back_color_if_ok( bgc, QColor( 128, 128, 0 ) ); /* Olive* */
   push_back_color_if_ok( bgc, QColor( 107, 142, 35 ) ); /* Olive Drab */
   push_back_color_if_ok( bgc, QColor( 255, 165, 0 ) ); /* Orange */
   push_back_color_if_ok( bgc, QColor( 255, 69, 0 ) ); /* Orange-Red */
   push_back_color_if_ok( bgc, QColor( 218, 112, 214 ) ); /* Orchid */
   push_back_color_if_ok( bgc, QColor( 238, 232, 170 ) ); /* Pale Goldenrod */
   push_back_color_if_ok( bgc, QColor( 152, 251, 152 ) ); /* Pale Green */
   push_back_color_if_ok( bgc, QColor( 175, 238, 238 ) ); /* Pale Turquoise */
   push_back_color_if_ok( bgc, QColor( 219, 112, 147 ) ); /* Pale Violet-Red */
   push_back_color_if_ok( bgc, QColor( 255, 239, 213 ) ); /* Papaya Whip */
   push_back_color_if_ok( bgc, QColor( 255, 218, 185 ) ); /* Peach Puff */
   push_back_color_if_ok( bgc, QColor( 205, 133, 63 ) ); /* Peru */
   push_back_color_if_ok( bgc, QColor( 255, 192, 203 ) ); /* Pink */
   push_back_color_if_ok( bgc, QColor( 221, 160, 221 ) ); /* Plum */
   push_back_color_if_ok( bgc, QColor( 176, 224, 230 ) ); /* Powder Blue */
   push_back_color_if_ok( bgc, QColor( 128, 0, 128 ) ); /* Purple* */
   push_back_color_if_ok( bgc, QColor( 255, 0, 0 ) ); /* Red* */
   push_back_color_if_ok( bgc, QColor( 188, 143, 143 ) ); /* Rosy Brown */
   push_back_color_if_ok( bgc, QColor( 65, 105, 225 ) ); /* Royal Blue */
   push_back_color_if_ok( bgc, QColor( 139, 69, 19 ) ); /* Saddle Brown */
   push_back_color_if_ok( bgc, QColor( 250, 128, 114 ) ); /* Salmon */
   push_back_color_if_ok( bgc, QColor( 244, 164, 96 ) ); /* Sandy Brown */
   push_back_color_if_ok( bgc, QColor( 46, 139, 87 ) ); /* Sea Green */
   push_back_color_if_ok( bgc, QColor( 255, 245, 238 ) ); /* Seashell */
   push_back_color_if_ok( bgc, QColor( 160, 82, 45 ) ); /* Sienna */
   push_back_color_if_ok( bgc, QColor( 192, 192, 192 ) ); /* Silver* */
   push_back_color_if_ok( bgc, QColor( 135, 206, 235 ) ); /* Sky Blue */
   push_back_color_if_ok( bgc, QColor( 106, 90, 205 ) ); /* Slate Blue */
   push_back_color_if_ok( bgc, QColor( 112, 128, 144 ) ); /* Slate Gray */
   push_back_color_if_ok( bgc, QColor( 255, 250, 250 ) ); /* Snow */
   push_back_color_if_ok( bgc, QColor( 0, 255, 127 ) ); /* Spring Green */
   push_back_color_if_ok( bgc, QColor( 70, 130, 180 ) ); /* Steel Blue */
   push_back_color_if_ok( bgc, QColor( 210, 180, 140 ) ); /* Tan */
   push_back_color_if_ok( bgc, QColor( 0, 128, 128 ) ); /* Teal* */
   push_back_color_if_ok( bgc, QColor( 216, 191, 216 ) ); /* Thistle */
   push_back_color_if_ok( bgc, QColor( 255, 99, 71 ) ); /* Tomato */
   push_back_color_if_ok( bgc, QColor( 64, 224, 208 ) ); /* Turquoise */
   push_back_color_if_ok( bgc, QColor( 238, 130, 238 ) ); /* Violet */
   push_back_color_if_ok( bgc, QColor( 208, 32, 144 ) ); /* Violet-Red */
   push_back_color_if_ok( bgc, QColor( 245, 222, 179 ) ); /* Wheat */
   push_back_color_if_ok( bgc, QColor( 255, 255, 255 ) ); /* White* */
   push_back_color_if_ok( bgc, QColor( 245, 245, 245 ) ); /* White Smoke */
   push_back_color_if_ok( bgc, QColor( 255, 255, 0 ) ); /* Yellow* */
   push_back_color_if_ok( bgc, QColor( 154, 205, 50 ) ); /* Yellow-Green */
}

US_Hydrodyn_Saxs_Buffer::~US_Hydrodyn_Saxs_Buffer()
{
   ((US_Hydrodyn *)us_hydrodyn)->saxs_buffer_widget = false;
}


void US_Hydrodyn_Saxs_Buffer::cancel()
{
   close();
}

void US_Hydrodyn_Saxs_Buffer::help()
{
   US_Help *online_help;
   online_help = new US_Help(this);
   online_help->show_help("manual/somo/somo_SAS_data_utility.html");
}

void US_Hydrodyn_Saxs_Buffer::closeEvent(QCloseEvent *e)
{
   QStringList created_not_saved_list;

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( created_files_not_saved.count( lb_files->item( i )->text() ) )
      {
         created_not_saved_list << lb_files->item( i )->text();
      }
   }

   if ( created_not_saved_list.size() )
   {
      QStringList qsl;
      for ( int i = 0; i < (int)created_not_saved_list.size() && i < 15; i++ )
      {
         qsl << created_not_saved_list[ i ];
      }

      if ( qsl.size() < created_not_saved_list.size() )
      {
         qsl << QString( us_tr( "... and %1 more not listed" ) ).arg( created_not_saved_list.size() - qsl.size() );
      }

      switch ( QMessageBox::warning(this, 
                                    title,
                                    QString( us_tr( "Please note:\n\n"
                                                 "These files were created but not saved as .dat files:\n"
                                                 "%1\n\n"
                                                 "What would you like to do?\n" ) )
                                    .arg( qsl.join( "\n" ) ),
                                    us_tr( "&Save them now" ), 
                                    us_tr( "&Close the window anyway" ), 
                                    us_tr( "&Quit from closing" ), 
                                    0, // Stop == button 0
                                    0 // Escape == button 0
                                    ) )
      {
      case 0 : // save them now
         // set the ones listed to selected
         if ( !save_files( created_not_saved_list ) )
         {
            e->ignore();
            return;
         }
         break;
      case 1 : // just ignore them
         break;
      case 2 : // quit
         e->ignore();
         return;
         break;
      }
   }

   ((US_Hydrodyn *)us_hydrodyn)->saxs_buffer_widget = false;
   ((US_Hydrodyn *)us_hydrodyn)->last_saxs_buffer_csv = current_csv();
   if ( conc_widget )
   {
      conc_window->close();
   }

   fit_widget->close();

   global_Xpos -= 30;
   global_Ypos -= 30;
   e->accept();
}

void US_Hydrodyn_Saxs_Buffer::showEvent( QShowEvent *e )
{
   // the subtraction window is no longer opened with this one: the Buffer subtraction button opens it
   QFrame::showEvent( e );
}

// the buffer subtraction window: opened, or brought to the front if it already is
void US_Hydrodyn_Saxs_Buffer::show_subtraction()
{
   fit_widget->show();
   fit_widget->raise();
   fit_widget->activateWindow();
}

// the selected curves other than the buffer and the blank
static QStringList us_buffer_selected_solutions( QListWidget * lb, const QString & buffer, const QString & empty )
{
   QStringList files;
   for ( int i = 0; i < lb->count(); i++ )
   {
      if ( lb->item( i )->isSelected() &&
           lb->item( i )->text() != buffer &&
           lb->item( i )->text() != empty )
      {
         files << lb->item( i )->text();
      }
   }
   return files;
}

void US_Hydrodyn_Saxs_Buffer::check_dilutions()
{
   QStringList files = us_buffer_selected_solutions( lb_files, lbl_buffer->text(), lbl_empty->text() );
   if ( files.size() < 2 )
   {
      return;
   }
   US_Hydrodyn_Saxs_Buffer_Dilutions * w = new US_Hydrodyn_Saxs_Buffer_Dilutions( this, files, this );
   w->show();
}

void US_Hydrodyn_Saxs_Buffer::upturn()
{
   QStringList files = us_buffer_selected_solutions( lb_files, lbl_buffer->text(), lbl_empty->text() );
   if ( !files.size() )
   {
      return;
   }
   US_Hydrodyn_Saxs_Buffer_Upturn * w = new US_Hydrodyn_Saxs_Buffer_Upturn( this, files, this );
   w->show();
}

void US_Hydrodyn_Saxs_Buffer::table_value( int row, int col )
{
   cout << "table value\n";
   if ( col == 2 || col == 3 || col == 5 || col == 6 )
   {
      if (
          !t_csv->item( row, col )->text().isEmpty() &&
          t_csv->item( row, col )->text() != QString( "%1" ).arg(  t_csv->item( row, col )->text().toDouble() )
          )
      {
         t_csv->setItem( row, col , new QTableWidgetItem( QString( "%1" ).arg(  t_csv->item( row, col )->text().toDouble() ) ) );
      }
   }
   if ( col == 4 )
   {
      if (
          !t_csv->item( row, col )->text().isEmpty() &&
          t_csv->item( row, col )->text() != QString( "%1" ).arg(  t_csv->item( row, col )->text().toUInt() )
          )
      {
         t_csv->setItem( row, col , new QTableWidgetItem( QString( "%1" ).arg(  t_csv->item( row, col )->text().toUInt() ) ) );
      }
   }

   if ( col == 4 || col == 2 || col == 3 )
   {
      recompute_interval_from_points();
   }
   if ( col == 5 )
   {
      recompute_points_from_interval();
   }
   if ( col == 1 )
   {
      if ( ( row == 1 || row == 2 ) &&
           ((QCheckBox *)(t_csv->cellWidget( row, 1 )))->isChecked() &&
           ((QCheckBox *)(t_csv->cellWidget( 0, 1 )))->isChecked()  )
      {
         ((QCheckBox *)(t_csv->cellWidget( 0, 1 )))->setChecked( false );
      }
      if ( row == 0 && ((QCheckBox *)(t_csv->cellWidget( row, 1 )))->isChecked() )
      {
         if ( ((QCheckBox *)(t_csv->cellWidget( 1, 1 )))->isChecked() )
         {
            ((QCheckBox *)(t_csv->cellWidget( 1, 1 )))->setChecked( false );
         }
         if ( ((QCheckBox *)(t_csv->cellWidget( 2, 1 )))->isChecked() )
         {
            ((QCheckBox *)(t_csv->cellWidget( 2, 1 )))->setChecked( false );
         }
      }
   }
   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::clear_display()
{
   editor->clear( );
   editor->append("\n\n");
}

void US_Hydrodyn_Saxs_Buffer::update_font()
{
   bool ok;
   QFont newFont;
   newFont = QFontDialog::getFont( &ok, ft, this );
   if ( ok )
   {
      ft = newFont;
   }
   editor->setFont(ft);
}

void US_Hydrodyn_Saxs_Buffer::save()
{
   QString fn;
   fn = QFileDialog::getSaveFileName( this , windowTitle() , QString() , QString() );
   if(!fn.isEmpty() )
   {
      QString text = editor->toPlainText();
      QFile f( fn );
      if ( !f.open( QIODevice::WriteOnly | QIODevice::Text) )
      {
         return;
      }
      QTextStream t( &f );
      t << text;
      f.close();
 //      editor->setModified( false );
      setWindowTitle( fn );
   }
}

void US_Hydrodyn_Saxs_Buffer::start()
{
   // the curves made selected and shown at the end (US_Hydrodyn_Saxs_Buffer_Produced)
   US_Hydrodyn_Saxs_Buffer_Produced produced( this );
   if ( !validate() ||
        !any_to_run() )
   {
      return;
   }

   running = true;
   update_enables();

   map < unsigned int, double >       starts;
   map < unsigned int, double >       ends;
   map < unsigned int, unsigned int > points;
   map < unsigned int, double >       increments;
   map < unsigned int, unsigned int > offsets;
   map < unsigned int, unsigned int > next_offsets;

   unsigned int current_offset = 0;

   for ( unsigned int i = 0; i < (unsigned int)t_csv->rowCount(); i++ )
   {
      if ( ((QCheckBox *)(t_csv->cellWidget( i, 1 )))->isChecked() )
      {
         starts    [i]   =  t_csv->item(i, 2)->text().toDouble();
         ends      [i]   =  t_csv->item(i, 3)->text().toDouble();
         points    [i]   =  t_csv->item(i, 4)->text().toUInt();
         offsets   [i]   =  current_offset;
         current_offset +=  points[i];
         next_offsets[i] =  current_offset;

         if ( points[i] > 1 )
         {
            increments[i] = (ends[i] - starts[i]) / ( points[i] - 1 );
         } else {
            increments[i] = 0;
         }
      }
   }
   
   unsigned int total_points = 1;
   for ( map < unsigned int, unsigned int >::iterator it = points.begin();
         it != points.end();
         it++ )
   {
      total_points *= it->second;
   }

   editor_msg("black", QString( us_tr( "Total points %1\n").arg( total_points ) ) );

   // linearization of an arbitrary number of loops

   for ( unsigned int i = 0; i < total_points; i++ )
   {
      if ( !running )
      {
         break;
      }
      progress->setValue( i ); progress->setMaximum( total_points );
      unsigned int pos = i;
      QString msg = "";
      for ( map < unsigned int, unsigned int >::iterator it = points.begin();
            it != points.end();
            it++ )
      {
         {
            QString val = QString("%1").arg(starts[it->first] + ( pos % it->second ) * increments[it->first]);
            t_csv->setItem(it->first, 6, new QTableWidgetItem( val ) );
         }
         pos /= it->second;
         msg += QString("%1 %2; ").arg(t_csv->item(it->first, 0)->text()).arg(t_csv->item(it->first, 6)->text());
      }
      editor_msg( "black", us_tr( "Running:" ) + msg );
      run_current();
   }

   running = false;
   progress->setValue( 1 ); progress->setMaximum( 1 );
   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::run_current()
{
   // the curves made selected and shown at the end (US_Hydrodyn_Saxs_Buffer_Produced); within Buffer subtraction
   // over range (running), which shows all of its curves at its end, not each run's
   US_Hydrodyn_Saxs_Buffer_Produced produced( this, !running );
   if ( cb_multi_sub->isChecked() )
   {
      bool is_running = running;
      if ( !is_running )
      {
         running = true;
         update_enables();
      }

      QString save_signal = lbl_signal->text();
      map < QString, bool > selected_non_buffer_non_empty;
      QStringList created_files;
      
      for ( int i = 0; i < lb_files->count(); i++ )
      {
         if ( lb_files->item( i )->isSelected() && 
              lb_files->item( i )->text() != lbl_buffer->text() &&
              lb_files->item( i )->text() != lbl_empty->text() )
         {
            selected_non_buffer_non_empty[ lb_files->item( i )->text() ] = true;
         }
      }
      unsigned int total_points = selected_non_buffer_non_empty.size() + 1;
      unsigned int pos = 1;
      // the curves made share the buffer and blank, for the average of them below
      shared_clear();
      shared_on = true;
      for ( map < QString, bool >::iterator it = selected_non_buffer_non_empty.begin();
            it != selected_non_buffer_non_empty.end();
            it++ )
      {
         if ( !is_running )
         {
            progress->setValue( pos++ ); progress->setMaximum( total_points );
         }
         lbl_signal->setText( it->first );
         qApp->processEvents();
         run_one( false );
         if ( !last_created_file.isEmpty() )
         {
            created_files << last_created_file;
         }
         if ( !running )
         {
            lbl_signal->setText( save_signal );
            shared_clear();
            return;
         }
      }
      lbl_signal->setText( save_signal );
      if ( cb_multi_sub_avg->isChecked() )
      {
         avg( created_files );
      }
      if ( cb_multi_sub_conc_avg->isChecked() )
      {
         conc_avg( created_files );
      }
      shared_clear();
      if ( plot_dist_zoomer )
      {
         delete plot_dist_zoomer;
         plot_dist_zoomer = (ScrollZoomer *) 0;
      }
      plot_files();

      if ( !is_running )
      {
         running = false;
         update_enables();
         progress->setValue( 1 ); progress->setMaximum( 1 );
      }

   } else {
      run_one();
   }
}

void US_Hydrodyn_Saxs_Buffer::run_divide()
{
   // the curves made selected and shown at the end (US_Hydrodyn_Saxs_Buffer_Produced); within Buffer subtraction
   // over range (running), which shows all of its curves at its end, not each run's
   US_Hydrodyn_Saxs_Buffer_Produced produced( this, !running );
   if ( cb_multi_sub->isChecked() )
   {
      bool is_running = running;
      if ( !is_running )
      {
         running = true;
         update_enables();
      }

      QString save_signal = lbl_signal->text();
      map < QString, bool > selected_non_buffer_non_empty;
      QStringList created_files;
      
      for ( int i = 0; i < lb_files->count(); i++ )
      {
         if ( lb_files->item( i )->isSelected() && 
              lb_files->item( i )->text() != lbl_buffer->text() &&
              lb_files->item( i )->text() != lbl_empty->text() )
         {
            selected_non_buffer_non_empty[ lb_files->item( i )->text() ] = true;
         }
      }
      unsigned int total_points = selected_non_buffer_non_empty.size() + 1;
      unsigned int pos = 1;
      // the curves made share the buffer and blank, for the average of them below
      shared_clear();
      shared_on = true;
      for ( map < QString, bool >::iterator it = selected_non_buffer_non_empty.begin();
            it != selected_non_buffer_non_empty.end();
            it++ )
      {
         if ( !is_running )
         {
            progress->setValue( pos++ ); progress->setMaximum( total_points );
         }
         lbl_signal->setText( it->first );
         qApp->processEvents();
         run_one_divide();
         if ( !last_created_file.isEmpty() )
         {
            created_files << last_created_file;
         }
         if ( !running )
         {
            lbl_signal->setText( save_signal );
            shared_clear();
            return;
         }
      }
      lbl_signal->setText( save_signal );
      if ( cb_multi_sub_avg->isChecked() )
      {
         avg( created_files );
      }
      if ( cb_multi_sub_conc_avg->isChecked() )
      {
         conc_avg( created_files );
      }
      shared_clear();
      if ( !is_running )
      {
         running = false;
         update_enables();
         progress->setValue( 1 ); progress->setMaximum( 1 );
      }
   } else {
      run_one_divide();
   }
}

void US_Hydrodyn_Saxs_Buffer::run_one( bool do_plot )
{
   // subtract buffer
   QString buffer   = lbl_buffer  ->text();
   QString solution = lbl_signal  ->text();
   QString empty    = lbl_empty   ->text();
   last_created_file = "";

   map < QString, bool > current_files;

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      QString this_file = lb_files->item( i )->text();
      current_files[ this_file ] = true;
   }

   if ( !current_files.count( buffer ) )
   {
      editor_msg( "red", QString( us_tr( "Error: no data found for buffer %1" ) ).arg( buffer ) );
      return;
   } 

   if ( !current_files.count( solution ) )
   {
      editor_msg( "red", QString( us_tr( "Error: no data found for solution %1" ) ).arg( solution ) );
      return;
   } 

   if ( !empty.isEmpty() && !current_files.count( empty ) )
   {
      editor_msg( "red", QString( us_tr( "Error: no data found for blank %1" ) ).arg( empty ) );
      return;
   } 

   if ( f_qs[ buffer ].size() != f_qs[ solution ].size() ||
        ( !empty.isEmpty() && f_qs[ buffer ].size() != f_qs[ empty ].size() ) )
   {
      editor_msg( "red", us_tr( "Error: incompatible grids, the files selected do not have the same number of points" ) );
      return;
   }

   vector < QString > bsub_q_string = f_qs_string [ solution ];
   vector < double >  bsub_q        = f_qs        [ solution ];
   vector < double >  bsub_I        = f_Is        [ solution ];
   vector < double >  bsub_error    = f_errors    [ solution ];

   bool solution_has_errors = f_errors[ solution ].size();
   bool buffer_has_errors   = f_errors[ buffer   ].size();
   bool empty_has_errors    = !empty.isEmpty() && f_errors[ empty ].size();

   for ( unsigned int j = 0; j < f_Is[ buffer ].size(); j++ )
   {
      if ( fabs( bsub_q[ j ] - f_qs[ buffer ][ j ] ) > Q_VAL_TOL ||
           ( !empty.isEmpty() && bsub_q[ j ] != f_qs[ empty ][ j ] ) )
      {
         editor_msg( "red", us_tr( "Error: incompatible grids, the q values differ between selected files" ) );
         return;
      }
   }
   
   // determine parameters
   bool use_alpha = ((QCheckBox *)(t_csv->cellWidget( 0, 1 )))->isChecked();
   bool use_psv   = ((QCheckBox *)(t_csv->cellWidget( 1, 1 )))->isChecked();

   if ( ( !use_alpha && !use_psv ) || ( use_alpha && use_psv ) )
   {
      editor_msg( "red", us_tr( "Internal error: both alpha & psv methods active" ) );
      return;
   }

   if (
       ( use_alpha && t_csv->item( 0, 6 )->text().isEmpty() ) ||
       (
        use_psv && ( t_csv->item( 1, 6 )->text().isEmpty() ||
                     t_csv->item( 2, 6 )->text().isEmpty() )
        )
       )
   {
      editor_msg( "red", us_tr( "Internal error: method selected does not have current values" ) );
      return;
   }
      
   double alpha  = t_csv->item( 0, 6 )->text().toDouble();
   double psv    = t_csv->item( 1, 6 )->text().toDouble();
   double gamma  = t_csv->item( 2, 6 )->text().toDouble();

   map < QString, double > concs = current_concs();
   double this_conc = concs.count( solution ) ? concs[ solution ] : 0e0;

   QString msg;
   QString tag;

   if ( use_psv )
   {
      if ( !concs.count( solution ) || concs[ solution ] == 0e0 )
      {
         editor_msg( "dark red", us_tr( "Warning: the solution has zero concentration" ) );
      }
         
      alpha = 1e0 - gamma * this_conc * psv / 1000;
      msg = QString( us_tr( "alpha %1 gamma %2 conc %3 psv %4" ) )
         .arg( alpha )
         .arg( gamma )
         .arg( this_conc )
         .arg( psv );
   } else {
      msg = QString( us_tr( "alpha %1" ) ).arg( alpha );
   }

   // assuming zero covariance for now
   if ( buffer_has_errors && !solution_has_errors )
   {
      editor_msg( "dark red", us_tr( "Warning: the buffer has errors defined but not the solution" ) );
      
      bsub_error = f_errors[ buffer ];
   } else {
      if ( !buffer_has_errors && !solution_has_errors && empty_has_errors )
      {
         // this is a strange case
         editor_msg( "dark red", us_tr( "Warning: the blank has errors defined but not the solution or buffer!" ) );
         bsub_error = f_errors[ empty ];
      }
   }

   for ( unsigned int i = 0; i < bsub_q.size(); i++ )
   {
      bsub_I[ i ] -= alpha * f_Is[ buffer ][ i ];
      if ( solution_has_errors && buffer_has_errors )
      {
         bsub_error[ i ] = sqrt( bsub_error[ i ] * bsub_error[ i ] +
                                 alpha * alpha * f_errors[ buffer ][ i ] * f_errors[ buffer ][ i ] );
      } else {
         if ( buffer_has_errors )
         {
            bsub_error[ i ] *= alpha;
         }
      }
            
      if ( !empty.isEmpty() )
      {
         bsub_I[ i ] -= ( 1e0 - alpha ) * f_Is[ empty ][ i ];
         if ( ( buffer_has_errors || solution_has_errors ) && empty_has_errors )
         {
            bsub_error[ i ] = sqrt( bsub_error[ i ] * bsub_error[ i ] +
                                    ( 1e0 - alpha ) * ( 1e0 - alpha )
                                    * f_errors[ empty ][ i ] * f_errors[ empty ][ i ] );
         }
      }
   }         

   // ok now we have a bsub!
   bool         any_negative   = false;
   unsigned int negative_pos   = 0;
   unsigned int negative_count = 0;
   double       minimum_positive = bsub_I[ 0 ];
   QString      np_note;

   for ( unsigned int i = 0; i < bsub_I.size(); i++ )
   {
      if ( minimum_positive > bsub_I[ i ] )
      {
         minimum_positive = bsub_I[ i ];
      }
      if ( bsub_I[ i ] <= 0e0 )
      {
         negative_count++;
         if ( !any_negative )
         {
            negative_pos = i;
            any_negative = true;
         }
      }
   }

   if ( any_negative )
   {
      int result;
      if ( rb_np_crop->isChecked() )
      {
         editor_msg( "dark red", QString( us_tr( "Warning: non-positive values caused cropping at q = %1" ) ).arg( bsub_q[ negative_pos ] ) );
         result = 0;
      }
      if ( rb_np_min->isChecked() )
      {
         editor_msg( "dark red", QString( us_tr( "Warning: non-positive values caused %1 minimum values set" ) ).arg( negative_count ) );
         result = 1;
      }
      if ( rb_np_ignore->isChecked() )
      {
         editor_msg( "dark red", QString( us_tr( "Warning: %1 non-positive values ignored" ) ).arg( negative_count ) );
         result = 2;
      }
      if ( rb_np_ask->isChecked() )
      {
         result = QMessageBox::warning(this, 
                                       title,
                                       QString( us_tr( "Please note:\n\n"
                                                    "The buffer subtraction causes %1 points be non-positive\n"
                                                    "Starting at a q value of %2\n\n"
                                                    "What would you like to do?\n" ) )
                                       .arg( negative_count )
                                       .arg( bsub_q[ negative_pos ] ),
                                       us_tr( "&Crop the data" ), 
                                       us_tr( "&Set to the minimum positive value" ), 
                                       us_tr( "&Leave them negative or zero" ), 
                                       0, // Stop == button 0
                                       0 // Escape == button 0
                                       );
      }
         
      switch( result )
      {
      case 0 : // crop
         {
            if ( negative_pos < 2 )
            {
               if ( rb_np_ask->isChecked() )
               {
                  QMessageBox::warning(this, 
                                       title,
                                       us_tr("Insufficient data left after cropping"));
               } else {
                  editor_msg( "red", us_tr( "Notice: Cropping left nothing" ) );
               }
               return;
            }
               
            np_note = QString( ", %1 non-positive points, cropped from q %2" ).arg( negative_count ).arg( bsub_q[ negative_pos ] );
            bsub_q_string.resize( negative_pos );
            bsub_q       .resize( negative_pos );
            bsub_I       .resize( negative_pos );
            if ( bsub_error.size() )
            {
               bsub_error.resize( negative_pos );
            }
         }
         break;
      case 1 : // use absolute value
         np_note = QString( ", %1 non-positive points set to %2" ).arg( negative_count ).arg( minimum_positive );
         for ( unsigned int i = 0; i < bsub_I.size(); i++ )
         {
            if ( bsub_I[ i ] <= 0e0 )
            {
               bsub_I[ i ] = minimum_positive;
            }
         }
         break;
      case 2 : // ignore
         np_note = QString( ", %1 non-positive points left as they are" ).arg( negative_count );
         break;
      }
   }

   QString head = solution + QString( "_bsub_a%1" ).arg( alpha ).replace( ".", "_" );
   unsigned int ext = 0;

   QString bsub_name = head;

   while ( current_files.count( bsub_name ) )
   {
      bsub_name = head + QString( "-%1" ).arg( ++ext );
   }

   lb_created_files->addItem( bsub_name );
   lb_created_files->scrollToItem( lb_created_files->item( lb_created_files->count() - 1 ) );
   lb_files->addItem( bsub_name );
   lb_files->scrollToItem( lb_files->item( lb_files->count() - 1 ) );
   created_files_not_saved[ bsub_name ] = true;
   last_created_file = bsub_name;
   
   f_pos       [ bsub_name ] = f_qs.size();
   f_qs_string [ bsub_name ] = bsub_q_string;
   f_qs        [ bsub_name ] = bsub_q;
   f_Is        [ bsub_name ] = bsub_I;
   f_errors    [ bsub_name ] = bsub_error;
   f_header    [ bsub_name ] = QString( " Buffer subtracted: %1 - %2 * %3%4%5%6" )
      .arg( solution )
      .arg( alpha )
      .arg( buffer )
      .arg( empty.isEmpty() ? QString( "" ) : QString( " - %1 * %2" ).arg( 1e0 - alpha ).arg( empty ) )
      .arg( use_psv ? QString( ", alpha from gamma %1, conc %2, psv %3" ).arg( gamma ).arg( this_conc ).arg( psv ) : QString( "" ) )
      .arg( np_note );
   copy_psv_I0se( bsub_name, solution );

   if ( shared_on && ( solution_has_errors || buffer_has_errors ) )
   {
      // subtracting the same buffer from every selected file: this curve's own variance (the solution's) and
      // its derivatives with respect to the buffer and blank, for the average of the curves made (shared_mean_var())
      unsigned int n = bsub_q.size();
      vector < double > own_var( n, 0e0 );
      if ( solution_has_errors )
      {
         for ( unsigned int i = 0; i < n; i++ )
         {
            own_var[ i ] = f_errors[ solution ][ i ] * f_errors[ solution ][ i ];
         }
      }
      map < QString, vector < double > > d;
      if ( buffer_has_errors )
      {
         d[ buffer ]         = vector < double >( n, -alpha );
         shared_sd[ buffer ] = f_errors[ buffer ];
      }
      if ( empty_has_errors )
      {
         d[ empty ]         = vector < double >( n, alpha - 1e0 );
         shared_sd[ empty ] = f_errors[ empty ];
      }
      shared_own_var[ bsub_name ] = own_var;
      shared_d      [ bsub_name ] = d;
   }
   
   // we could check if it has changed and then delete
   if ( do_plot )
   {
      if ( plot_dist_zoomer )
      {
         delete plot_dist_zoomer;
         plot_dist_zoomer = (ScrollZoomer *) 0;
      }
      plot_files();
   }

   update_csv_conc();
   for ( unsigned int i = 0; i < csv_conc.data.size(); i++ )
   {
      if ( csv_conc.data[ i ].size() > 1 &&
           csv_conc.data[ i ][ 0 ] == bsub_name )
      {
         csv_conc.data[ i ][ 1 ] = QString( "%1" ).arg( this_conc );
      }
   }

   if ( conc_widget )
   {
      conc_window->refresh( csv_conc );
   }

   if ( !running )
   {
      update_enables();
   }
}

void US_Hydrodyn_Saxs_Buffer::run_best()
{
}

void US_Hydrodyn_Saxs_Buffer::stop()
{
   running = false;
   saxs_window->stopFlag = true;
   editor_msg("red", "Stopped by user request\n");
   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::update_enables()
{
   // cout << "US_Hydrodyn_Saxs_Buffer::update_enables()\n";
   // cout << QString("saxs_window->qsl_plotted_iq_names.size() %1\n").arg(saxs_window->qsl_plotted_iq_names.size());

   unsigned int files_selected_count                      = 0;
   unsigned int non_buffer_non_empty_files_selected_count = 0;
   unsigned int last_selected_pos                         = 0;

   map < QString, bool > selected_map;

   QString last_selected_file;

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         selected_map[ lb_files->item( i )->text() ] = true;
         last_selected_pos = i;
         last_selected_file = lb_files->item( i )->text();
         files_selected_count++;
         if ( lb_files->item( i )->text() != lbl_buffer->text() &&
              lb_files->item( i )->text() != lbl_empty->text() )
         {
            non_buffer_non_empty_files_selected_count++;
         }
      }
   }

   lbl_selected->setText( QString( us_tr( "%1 of %2 files selected" ) )
                          .arg( files_selected_count )
                          .arg( lb_files->count() ) );

   unsigned int files_created_selected_not_saved_count = 0;
   unsigned int files_created_selected_count           = 0;
   unsigned int files_created_selected_not_shown_count = 0;
   map < QString, bool > created_selected_map;

   QString last_created_selected_file;

   for ( int i = 0; i < lb_created_files->count(); i++ )
   {
      if ( lb_created_files->item( i )->isSelected() )
      {
         last_created_selected_file = lb_created_files->item( i )->text();
         created_selected_map[ lb_created_files->item( i )->text() ] = true;
         files_created_selected_count++;
         if ( !selected_map.count( lb_created_files->item( i )->text() ) )
         {
            files_created_selected_not_shown_count++;
         } 
         if ( created_files_not_saved.count( lb_created_files->item( i )->text() ) )
         {
            files_created_selected_not_saved_count++;
         }
      }
   }

   lbl_selected_created->setText( QString( us_tr( "%1 of %2 files selected" ) )
                                  .arg( files_created_selected_count )
                                  .arg( lb_created_files->count() ) );

   unsigned int files_selected_not_created           = 0;
   for ( map < QString, bool >::iterator it = selected_map.begin();
         it != selected_map.end();
         it++ )
   {
      if ( !created_selected_map.count( it->first ) )
      {
         files_selected_not_created++;
      }
   }

   pb_similar_files      ->setEnabled( files_selected_count == 1 );
   pb_conc               ->setEnabled( lb_files->count() > 0 );
   pb_psv_i0             ->setEnabled( files_selected_count > 0 );
   pb_clear_files        ->setEnabled( files_selected_count > 0 );
   pb_frames             ->setEnabled( files_selected_count >= 3 );
   pb_subtract_buffer    ->setEnabled( !lbl_buffer->text().isEmpty() && f_qs.count( lbl_buffer->text() ) &&
                                       non_buffer_non_empty_files_selected_count > 0 );
   pb_avg                ->setEnabled( files_selected_count > 1 );
   pb_asum               ->setEnabled( files_selected_count );
   pb_noise              ->setEnabled( files_selected_count );
   pb_normalize          ->setEnabled( all_selected_have_nonzero_conc( 1 ) );
   pb_conc_avg           ->setEnabled( all_selected_have_nonzero_conc( 2 ) );
   pb_check_dilutions    ->setEnabled( non_buffer_non_empty_files_selected_count > 1 );
   pb_upturn             ->setEnabled( non_buffer_non_empty_files_selected_count > 0 );
   pb_set_buffer         ->setEnabled( files_selected_count == 1 &&
                                       lb_files->item( last_selected_pos )->text() != lbl_buffer->text() &&
                                       lb_files->item( last_selected_pos )->text() != lbl_empty ->text() &&
                                       lb_files->item( last_selected_pos )->text() != lbl_signal->text()
                                       );
   pb_set_signal         ->setEnabled( files_selected_count == 1 && 
                                       lb_files->item( last_selected_pos )->text() != lbl_buffer->text() &&
                                       lb_files->item( last_selected_pos )->text() != lbl_empty ->text() &&
                                       lb_files->item( last_selected_pos )->text() != lbl_signal->text() );
   pb_set_empty          ->setEnabled( files_selected_count == 1 && 
                                       lb_files->item( last_selected_pos )->text() != lbl_buffer->text() &&
                                       lb_files->item( last_selected_pos )->text() != lbl_empty ->text() &&
                                       lb_files->item( last_selected_pos )->text() != lbl_signal->text() );
   pb_select_all         ->setEnabled( lb_files->count() > 0 );
   pb_invert             ->setEnabled( lb_files->count() > 0 );
   pb_color_rotate       ->setEnabled( files_selected_count );
   //    pb_join               ->setEnabled( files_selected_count == 2 );
   pb_join_start         ->setEnabled( files_selected_count == 2 );
   // pb_adjacent           ->setEnabled( lb_files->count() > 1 );
   pb_select_nth         ->setEnabled( lb_files->count() > 2 );
   pb_to_saxs            ->setEnabled( files_selected_count );
   pb_view               ->setEnabled( files_selected_count && files_selected_count <= 10 );
   pb_rescale            ->setEnabled( files_selected_count > 0 );

   pb_select_all_created ->setEnabled( lb_created_files->count() > 0 );
   pb_adjacent_created   ->setEnabled( lb_created_files->count() > 1 );
   pb_save_created_csv   ->setEnabled( files_created_selected_count > 0 );
   pb_save_created       ->setEnabled( files_created_selected_not_saved_count > 0 );

   pb_show_created       ->setEnabled( files_created_selected_not_shown_count > 0 );
   pb_show_only_created  ->setEnabled( files_created_selected_count > 0 &&
                                       files_selected_not_created > 0 );

   bool any_best_empty    = false;
   bool any_current_empty = false;
   bool any_selected      = 
      ( ((QCheckBox *)(t_csv->cellWidget( 0, 1 )))->isChecked() ||
        ( ((QCheckBox *)(t_csv->cellWidget( 1, 1 )))->isChecked() &&
          ( ((QCheckBox *)(t_csv->cellWidget( 2, 1 )))->isChecked() ||
            !t_csv->item( 2, 6 )->text().isEmpty() ) )
        );
   if ( !running )
   {
      for ( unsigned int i = 0; i < (unsigned int)t_csv->rowCount(); i++ )
      {
         if ( ((QCheckBox *)(t_csv->cellWidget( i, 1 )))->isChecked() )
         {
            if ( t_csv->item(i, 7)->text().isEmpty() )
            {
               any_best_empty = true;
            }
            if ( t_csv->item(i, 6)->text().isEmpty() )
            {
               any_current_empty = true;
            }
         }
      }
   }
   pb_start            ->setEnabled( !running && any_selected &&
                                     ( !lbl_signal->text().isEmpty() ||
                                       ( cb_multi_sub->isChecked() && 
                                         non_buffer_non_empty_files_selected_count > 0 ) ) &&
                                     !lbl_buffer->text().isEmpty() );
   pb_run_current      ->setEnabled( !running && any_selected &&
                                     ( !lbl_signal->text().isEmpty() ||
                                       ( cb_multi_sub->isChecked() && 
                                         non_buffer_non_empty_files_selected_count > 0 ) ) &&
                                     !lbl_buffer->text().isEmpty() &&
                                     !any_current_empty
                                     );
   pb_run_divide       ->setEnabled( !running && any_selected &&
                                     ( !lbl_signal->text().isEmpty() ||
                                       ( cb_multi_sub->isChecked() && 
                                         non_buffer_non_empty_files_selected_count > 0 ) ) &&
                                     !lbl_buffer->text().isEmpty() &&
                                     !any_current_empty
                                     );
   pb_run_best         ->setEnabled( !running && 
                                     ( !lbl_signal->text().isEmpty() ||
                                       ( cb_multi_sub->isChecked() && 
                                         non_buffer_non_empty_files_selected_count > 0 ) ) &&
                                     !lbl_buffer->text().isEmpty() &&
                                     !any_best_empty && any_selected);
   pb_stop             ->setEnabled( running );

   cb_multi_sub          ->setEnabled( !running );
   cb_multi_sub_avg      ->setEnabled( !running && cb_multi_sub->isChecked() );
   cb_multi_sub_conc_avg ->setEnabled( !running && cb_multi_sub->isChecked() );

   pb_select_vis       ->setEnabled( 
                                    files_selected_count &&
                                    plot_dist_zoomer && 
                                    plot_dist_zoomer->zoomRect() != plot_dist_zoomer->zoomBase() 
                                    );
   pb_remove_vis       ->setEnabled( 
                                    files_selected_count &&
                                    plot_dist_zoomer && 
                                    plot_dist_zoomer->zoomRect() != plot_dist_zoomer->zoomBase() 
                                    );
   pb_crop_common      ->setEnabled( files_selected_count );
   pb_crop_vis         ->setEnabled( 
                                    files_selected_count &&
                                    plot_dist_zoomer && 
                                    plot_dist_zoomer->zoomRect() != plot_dist_zoomer->zoomBase()
                                    );
   pb_crop_zero         ->setEnabled( 
                                    files_selected_count
                                    );
   pb_crop_left        ->setEnabled( 
                                    files_selected_count &&
                                    plot_dist_zoomer && 
                                    plot_dist_zoomer->zoomRect() != plot_dist_zoomer->zoomBase()
                                    );
   pb_crop_undo        ->setEnabled( crop_undos.size() );
   pb_crop_right       ->setEnabled( 
                                    files_selected_count &&
                                    plot_dist_zoomer && 
                                    plot_dist_zoomer->zoomRect() != plot_dist_zoomer->zoomBase()
                                    );
   pb_legend           ->setEnabled( lb_files->count() && files_selected_count <= 20 );
   pb_axis_x           ->setEnabled( lb_files->count() );
   pb_width            ->setEnabled( lb_files->count() );
   pb_axis_y           ->setEnabled( lb_files->count() );
   pb_color_rotate     ->setEnabled( true );
   // cb_guinier          ->setEnabled( files_selected_count );
   legend_set();

   if ( *saxs_widget )
   {
      saxs_window->update_iqq_suffix();
   }
}

bool US_Hydrodyn_Saxs_Buffer::any_to_run()
{
   for ( unsigned int i = 0; i < (unsigned int)t_csv->rowCount(); i++ )
   {
      if ( ((QCheckBox *)(t_csv->cellWidget( i, 1 )))->isChecked() )
      {
         return true;
      }
   }
   editor_msg("dark red", "Nothing to do: At least one of the rows must have Active set to Y");
   return false;
}

void US_Hydrodyn_Saxs_Buffer::editor_msg( QString color, QString msg )
{
   QColor save_color = editor->textColor();
   editor->setTextColor(color);
   editor->append(msg);
   editor->setTextColor(save_color);
}

void US_Hydrodyn_Saxs_Buffer::editor_msg_qc( QColor qcolor, QString msg )
{
   QColor save_color = editor->textColor();
   editor->setTextColor(qcolor);
   editor->append(msg);
   editor->setTextColor(save_color);
}

bool US_Hydrodyn_Saxs_Buffer::validate()
{
   bool errors = false;

   for ( unsigned int i = 0; i < (unsigned int)t_csv->rowCount(); i++ )
   {
      if ( t_csv->item( i, 2 )->text().toDouble() >
           t_csv->item( i, 3 )->text().toDouble() )
      {
         editor_msg("red", QString("Row %1 column \"Low value\" can not be greater than \"High value\"\n").arg(i));
         errors = true;
      }
      if ( t_csv->item( i, 4 )->text().toInt() < 1 )
      {
         editor_msg("red", QString("Row %1 column \"Points\" must be greater or equal to one\n").arg(i));
         errors = true;
      }
      if ( t_csv->item( i, 4 )->text().toDouble() == 1  &&
           t_csv->item( i, 2 )->text().toDouble() >
           t_csv->item( i, 3 )->text().toDouble() )
      {
         editor_msg("red", QString("Row %1 one \"Points\" requires \"Low value\" equals \"High value\"\n").arg(i));
         errors = true;
      }
   }

   return !errors;
}

bool US_Hydrodyn_Saxs_Buffer::activate_saxs_window()
{
   if ( !*saxs_widget )
   {
      ((US_Hydrodyn *)us_hydrodyn)->pdb_saxs();
      raise();
      setFocus();
      if ( !*saxs_widget )
      {
         editor_msg("red", us_tr("Could not activate SAXS window!\n"));
         return false;
      }
   }
   saxs_window = ((US_Hydrodyn *) us_hydrodyn)->saxs_plot_window;
   return true;
}

csv US_Hydrodyn_Saxs_Buffer::current_csv()
{
   csv tmp_csv = csv1;
   
   for ( unsigned int i = 0; i < csv1.data.size(); i++ )
   {
      for ( unsigned int j = 0; j < csv1.data[i].size(); j++ )
      {
         if ( csv1.data[i][j] == "Y" || csv1.data[i][j] == "N" )
         {
            tmp_csv.data[i][j] = ((QCheckBox *)(t_csv->cellWidget( i, j )))->isChecked() ? "Y" : "N";
         } else {
            tmp_csv.data[i][j] = t_csv->item( i, j )->text();
         }
         tmp_csv.num_data[i][j] = tmp_csv.data[i][j].toDouble();
      }
   }
   return tmp_csv;
}
  
void US_Hydrodyn_Saxs_Buffer::recompute_interval_from_points()
{
   for ( unsigned int i = 0; i < (unsigned int)t_csv->rowCount(); i++ )
   {
      QString toset =
         t_csv->item(i, 4)->text().toDouble() == 0e0 ?
         ""
         :
         QString("%1")
         .arg( ( t_csv->item(i, 3)->text().toDouble() -
                 t_csv->item(i, 2)->text().toDouble() )
               / ( t_csv->item(i, 4)->text().toDouble() - 1e0 ) )
         ;
         
      t_csv->setItem( i, 5, new QTableWidgetItem( toset ) );
   }
}


void US_Hydrodyn_Saxs_Buffer::recompute_points_from_interval()
{
   for ( unsigned int i = 0; i < (unsigned int)t_csv->rowCount(); i++ )
   {
      QString toset =
         t_csv->item(i, 5)->text().toDouble() == 0e0 ?
         ""
         :
         QString("%1")
         .arg( 1 + (unsigned int)(( t_csv->item(i, 3)->text().toDouble() -
                                    t_csv->item(i, 2)->text().toDouble() )
                                  / t_csv->item(i, 5)->text().toDouble() + 0.5) )
         ;
      t_csv->setItem( i, 4, new QTableWidgetItem( toset ) );
   }
}

void US_Hydrodyn_Saxs_Buffer::clear_files()
{
   QStringList files;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         files << lb_files->item( i )->text();
      }
   }
   clear_files( files );
   update_enables();
}
void US_Hydrodyn_Saxs_Buffer::clear_files( QStringList files )
{
   disable_updates = true;

   QStringList           created_not_saved_list;
   map < QString, bool > created_not_saved_map;
   map < QString, bool > selected_map;

   for ( int i = 0; i < (int)files.size(); i++ )
   {
      QString this_file = files[ i ];
      selected_map[ this_file ] = true;
      if ( created_files_not_saved.count( this_file ) )
      {
         created_not_saved_list << this_file;
         created_not_saved_map[ this_file ] = true;
      }
   }

   if ( created_not_saved_list.size() )
   {
      QStringList qsl;
      for ( int i = 0; i < (int)created_not_saved_list.size() && i < 15; i++ )
      {
         qsl << created_not_saved_list[ i ];
      }

      if ( qsl.size() < created_not_saved_list.size() )
      {
         qsl << QString( us_tr( "... and %1 more not listed" ) ).arg( created_not_saved_list.size() - qsl.size() );
      }

      switch ( QMessageBox::warning(this, 
                                    title + us_tr( " Remove Files" ),
                                    QString( us_tr( "Please note:\n\n"
                                                 "These files were created but not saved as .dat files:\n"
                                                 "%1\n\n"
                                                 "What would you like to do?\n" ) )
                                    .arg( qsl.join( "\n" ) ),
                                    us_tr( "&Save them now" ), 
                                    us_tr( "&Remove them anyway" ), 
                                    us_tr( "&Quit from removing files" ), 
                                    0, // Stop == button 0
                                    0 // Escape == button 0
                                    ) )
      {
      case 0 : // save them now
         // set the ones listed to selected
         if ( !save_files( created_not_saved_list ) )
         {
            return;
         }
      case 1 : // just remove them
         break;
      case 2 : // quit
         disable_updates = false;
         return;
         break;
      }

   }

   // remove them now
   lb_created_files->setUpdatesEnabled( false );

   for ( int i = lb_created_files->count() - 1; i >= 0; i-- )
   {
      if ( selected_map.count( lb_created_files->item( i )->text() ) )
      {
         created_files_not_saved.erase( lb_created_files->item( i )->text() );
         delete lb_created_files->takeItem( i );
      }
   }

   lb_created_files->setUpdatesEnabled( true );

   lb_files->setUpdatesEnabled( false );

   QString msg = "";

   for ( int i = lb_files->count() - 1; i >= 0; i-- )
   {
      if ( selected_map.count( lb_files->item( i )->text() ) )
      {
         msg += QString( us_tr( "Removed %1\n" ) ).arg( lb_files->item( i )->text() );
         if ( lbl_buffer->text() == lb_files->item( i )->text() )
         {
            lbl_buffer->setText( "" );
         }
         if ( lbl_signal->text() == lb_files->item( i )->text() )
         {
            lbl_signal->setText( "" );
         }
         if ( lbl_empty->text() == lb_files->item( i )->text() )
         {
            lbl_empty->setText( "" );
         }
         f_qs_string.erase( lb_files->item( i )->text() );
         f_qs       .erase( lb_files->item( i )->text() );
         f_Is       .erase( lb_files->item( i )->text() );
         f_errors   .erase( lb_files->item( i )->text() );
         f_pos      .erase( lb_files->item( i )->text() );
         f_name     .erase( lb_files->item( i )->text() );
         f_psv      .erase( lb_files->item( i )->text() );
         f_I0se     .erase( lb_files->item( i )->text() );
         f_conc     .erase( lb_files->item( i )->text() );
         f_extc     .erase( lb_files->item( i )->text() );
         f_header   .erase( lb_files->item( i )->text() );
         f_saved_as .erase( lb_files->item( i )->text() );
         delete lb_files->takeItem( i );
      }
   }

   lb_files->setUpdatesEnabled( true );

   if ( !msg.isEmpty() ) {
      editor_msg( "black", msg );
   }

   disable_updates = false;
   plot_files();
   if ( !lb_files->count() &&
        plot_dist_zoomer )
   {
      delete plot_dist_zoomer;
      plot_dist_zoomer = (ScrollZoomer *) 0;
   }
   update_csv_conc();
   if ( conc_widget )
   {
      if ( lb_files->count() )
      {
         conc_window->refresh( csv_conc );
      } else {
         conc_window->cancel();
      }
   }
   qApp->processEvents();
   repaint();
}

class hplc_sortable_qstring {
public:
   double       x;
   QString      name;
   bool operator < (const hplc_sortable_qstring& objIn) const
   {
      return x < objIn.x;
   }
};

void US_Hydrodyn_Saxs_Buffer::add_files()
{
   map < QString, bool > existing_items;
   if ( !( ( US_Hydrodyn * ) us_hydrodyn )->saxs_options.iq_scale_angstrom ) {
      editor_msg( "blue", us_tr( "Notice: Unless specifically marked in the header, q values of I(q) files loaded will be converted from 1/nm to 1/Angstrom." ) );
   }
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      existing_items[ lb_files->item( i )->text() ] = true;
   }

   if ( cb_lock_dir->isChecked() )
   {
      QDir::setCurrent( lbl_dir->text() );
   }

   QString use_dir = QDir::currentPath();
   
   if ( !*saxs_widget )
   {
      // try and activate
      ((US_Hydrodyn *)us_hydrodyn)->pdb_saxs();
      raise();
   }

   // if ( *saxs_widget )
   // {
   if ( cb_lock_dir->isChecked() )
   {
      ((US_Hydrodyn  *)us_hydrodyn)->add_to_directory_history( lbl_dir->text() );
   }
   ((US_Hydrodyn  *)us_hydrodyn)->select_from_directory_history( use_dir, this );
   raise();
   // }

   QStringList filenames = QFileDialog::getOpenFileNames( this , "Add files" , use_dir , "dat files [foxs / other] (*.dat);;"
                                                         "All files (*);;"
                                                         "ssaxs files (*.ssaxs);;"
                                                         
                                                         
                                                         
                                                         "txt files [specify q, I, sigma columns] (*.txt)" );

   
   QStringList add_filenames;
   
   if ( filenames.size() )
   {
      last_load_dir = QFileInfo( filenames[ 0 ] ).path();
      if ( !cb_lock_dir->isChecked() )
      {
         QDir::setCurrent( last_load_dir );
         lbl_dir        ->setText( QDir::currentPath() );
         lbl_created_dir->setText( QDir::currentPath() + "/produced" ); 
      }
      editor_msg( "black", QString( us_tr( "loaded from %1:" ) ).arg( last_load_dir ) );
   }


   map < QString, double > found_times;

   // #define DEBUG_LOAD_REORDER

   if ( filenames.size() > 1 )
   {
      bool reorder = true;

      QRegularExpression rx_cap( "(\\d+)_(\\d+)(\\D|$)" );
      rx_cap.setPatternOptions(QRegularExpression::InvertedGreedinessOption);

      list < hplc_sortable_qstring > svals;

      QString head = qstring_common_head( filenames, true );
      QString tail = qstring_common_tail( filenames, true );

      bool add_dp = head.contains( QRegularExpression( QStringLiteral( "\\d_$" ) ) );

#ifdef DEBUG_LOAD_REORDER
      us_qdebug( QString( "sort head <%1> tail <%2>  dp %3 " ).arg( head ).arg( tail ).arg( add_dp ? "yes" : "no" ) );
#endif
      
      set < QString > used;

      for ( int i = 0; i < (int) filenames.size(); ++i )
      {
         QString tmp = filenames[ i ].mid( head.length() );
         tmp = tmp.mid( 0, tmp.length() - tail.length() );
         QRegularExpressionMatch rx_cap_m = rx_cap.match( tmp );
         if ( rx_cap_m.hasMatch() )
         {
#ifdef DEBUG_LOAD_REORDER
            us_qdebug( QString( "rx_cap search tmp %1 found" ).arg( tmp ) );
#endif
            tmp = rx_cap_m.captured(1) + "." + rx_cap_m.captured( 2 );
#ifdef DEBUG_LOAD_REORDER
         } else {
            us_qdebug( QString( "rx_cap search tmp %1 NOT found" ).arg( tmp ) );
#endif
         }

         if ( add_dp )
         {
            tmp = "0." + tmp;
         }

#ifdef DEBUG_LOAD_REORDER
         us_qdebug( QString( "tmp is now %1 double is %2" ).arg( tmp ).arg( tmp.toDouble() ) );
#endif

         if ( used.count( tmp ) )
         {
#ifdef DEBUG_LOAD_REORDER
            us_qdebug( QString( "rx_cap used exit <%1>" ).arg( tmp ) );
#endif
            reorder = false;
            break;
         }
         used.insert( tmp );

         hplc_sortable_qstring sval;
         sval.x     = tmp.toDouble();
         sval.name  = filenames[ i ];
         svals      .push_back( sval );
#ifdef DEBUG_LOAD_REORDER
         us_qdebug( QString( "sort tmp <%1> xval <%2>" ).arg( tmp ).arg( sval.x ) );
#endif
      }
      if ( reorder )
      {
#ifdef DEBUG_LOAD_REORDER
         us_qdebug( "reordered" );
#endif
         svals.sort();

         filenames.clear( );
         for ( list < hplc_sortable_qstring >::iterator it = svals.begin();
               it != svals.end();
               ++it )
         {
            filenames << it->name;
            found_times[ it->name ] = it->x;
         }
      }
   }

   QString errors;

   for ( int i = 0; i < (int)filenames.size(); i++ )
   {
      if ( *saxs_widget )
      {
         saxs_window->add_to_directory_history( filenames[ i ] );
      }

      QString basename = QFileInfo( filenames[ i ] ).completeBaseName();
      if ( !existing_items.count( basename ) )
      {
         if ( !load_file( filenames[ i ] ) )
         {
            errors += errormsg + "\n";
         } else {
            editor_msg( "black", QString( us_tr( "%1" ) ).arg( basename ) );
            add_filenames << basename;
         }
         qApp->processEvents();
      } else {
         errors += QString( us_tr( "Duplicate name not loaded %1%2" ) ).arg( basename ).arg( errors.isEmpty() ? "" : "\n" );
      }
   }

   zero_sd_resolve();

   if ( errors.isEmpty() )
   {
      editor_msg( "blue", us_tr( "Files loaded ok" ) );
   } else {
      editor_msg( "red", errors );
   }

   lb_files->addItems( add_filenames );

   if ( add_filenames.size() &&
        existing_items.size() )
   {
      lb_files->scrollToItem( lb_files->item( existing_items.size() ) );
   }

   if ( add_filenames.size() && plot_dist_zoomer )
   {
      // we should only do this if the ranges are changed
      plot_dist_zoomer->zoom ( 0 );
      delete plot_dist_zoomer;
      plot_dist_zoomer = (ScrollZoomer *) 0;
      plot_files();
   }
   update_csv_conc();
   if ( conc_widget )
   {
      conc_window->refresh( csv_conc );
   }
   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::add_files( QStringList filenames )
{
   map < QString, bool > existing_items;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      existing_items[ lb_files->item( i )->text() ] = true;
   }

   QString use_dir = QDir::currentPath();
   
   QStringList add_filenames;
   
   if ( filenames.size() )
   {
      last_load_dir = QFileInfo( filenames[ 0 ] ).path();
      if ( !cb_lock_dir->isChecked() )
      {
         QDir::setCurrent( last_load_dir );
         lbl_dir        ->setText( QDir::currentPath() );
         lbl_created_dir->setText( QDir::currentPath() + "/produced" ); 
      }
      editor_msg( "black", QString( us_tr( "loaded from %1:" ) ).arg( last_load_dir ) );
   }

   QString errors;

   for ( int i = 0; i < (int)filenames.size(); i++ )
   {
      if ( *saxs_widget )
      {
         saxs_window->add_to_directory_history( filenames[ i ] );
      }

      QString basename = QFileInfo( filenames[ i ] ).completeBaseName();
      if ( !existing_items.count( basename ) )
      {
         if ( !load_file( filenames[ i ] ) )
         {
            errors += errormsg + "\n";
         } else {
            editor_msg( "black", QString( us_tr( "%1" ) ).arg( basename ) );
            add_filenames << basename;
         }
         qApp->processEvents();
      } else {
         errors += QString( us_tr( "Duplicate name not loaded %1%2" ) ).arg( basename ).arg( errors.isEmpty() ? "" : "\n" );
      }
   }

   zero_sd_resolve();

   if ( errors.isEmpty() )
   {
      editor_msg( "blue", us_tr( "Files loaded ok" ) );
   } else {
      editor_msg( "red", errors );
   }

   lb_files->addItems( add_filenames );

   if ( add_filenames.size() &&
        existing_items.size() )
   {
      lb_files->scrollToItem( lb_files->item( existing_items.size() ) );
   }

   if ( add_filenames.size() && plot_dist_zoomer )
   {
      // we should only do this if the ranges are changed
      plot_dist_zoomer->zoom ( 0 );
      delete plot_dist_zoomer;
      plot_dist_zoomer = (ScrollZoomer *) 0;
      plot_files();
   }
   update_csv_conc();
   if ( conc_widget )
   {
      conc_window->refresh( csv_conc );
   }
   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::plot_files()
{
   plot_dist->detachItems( QwtPlotItem::Rtti_PlotCurve ); plot_dist->detachItems( QwtPlotItem::Rtti_PlotMarker );;
   plot_dist->detachItems( QwtPlotItem::Rtti_PlotIntervalCurve );
   //bool any_selected = false;
   double minx = 0e0;
   double maxx = 1e0;
   double miny = 0e0;
   double maxy = 1e0;

   double file_minx;
   double file_maxx;
   double file_miny;
   double file_maxy;
   
   bool first = true;

   plotted_curves.clear( );

   if ( all_selected_files().size() > 20 &&
#if QT_VERSION < 0x040000
        plot_dist->autoLegend() 
#else
        legend_vis
#endif
        )
   {
      legend();
   }

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         //any_selected = true;
         if ( plot_file( lb_files->item( i )->text(), file_minx, file_maxx, file_miny, file_maxy ) )
         {
            if ( first )
            {
               minx = file_minx;
               maxx = file_maxx;
               miny = file_miny;
               maxy = file_maxy;
               first = false;
            } else {
               if ( file_minx < minx )
               {
                  minx = file_minx;
               }
               if ( file_maxx > maxx )
               {
                  maxx = file_maxx;
               }
               if ( file_miny < miny )
               {
                  miny = file_miny;
               }
               if ( file_maxy > maxy )
               {
                  maxy = file_maxy;
               }
            }
         }
      } else {
         if ( get_min_max( lb_files->item( i )->text(), file_minx, file_maxx, file_miny, file_maxy ) )
         {
            if ( first )
            {
               minx = file_minx;
               maxx = file_maxx;
               miny = file_miny;
               maxy = file_maxy;
               first = false;
            } else {
               if ( file_minx < minx )
               {
                  minx = file_minx;
               }
               if ( file_maxx > maxx )
               {
                  maxx = file_maxx;
               }
               if ( file_miny < miny )
               {
                  miny = file_miny;
               }
               if ( file_maxy > maxy )
               {
                  maxy = file_maxy;
               }
            }
         }
      }
   }

   // cout << QString( "plot range x [%1:%2] y [%3:%4]\n" ).arg(minx).arg(maxx).arg(miny).arg(maxy);

   // enable zooming
   
   if ( !plot_dist_zoomer )
   {
      plot_dist->setAxisScale( QwtPlot::xBottom, minx, maxx );
      plot_dist->setAxisScale( QwtPlot::yLeft  , miny * 0.9e0 , maxy * 1.1e0 );
      plot_dist_zoomer = new ScrollZoomer(plot_dist->canvas());
      plot_dist_zoomer->setRubberBandPen(QPen(Qt::yellow, 0, Qt::DotLine));
      plot_dist_zoomer->setTrackerPen(QPen(Qt::red));
#if QT_VERSION < 0x040000
      plot_dist_zoomer->setCursorLabelPen(QPen(Qt::yellow));
#endif
      connect( plot_dist_zoomer, SIGNAL( zoomed( const QRectF & ) ), SLOT( plot_zoomed( const QRectF & ) ) );
   }
   
   legend_set();
   plot_dist->replot();
}

bool US_Hydrodyn_Saxs_Buffer::plot_file( QString file,
                                         double &minx,
                                         double &maxx,
                                         double &miny,
                                         double &maxy )
{
   if ( !f_qs_string .count( file ) ||
        !f_qs        .count( file ) ||
        !f_Is        .count( file ) ||
        !f_pos       .count( file ) )
   {
      editor_msg( "red", QString( us_tr( "Internal error: request to plot %1, but not found in data" ) ).arg( file ) );
      return false;
   }

   get_min_max( file, minx, maxx, miny, maxy );

#if QT_VERSION < 0x040000
   long Iq = plot_dist->insertCurve( file );
   plotted_curves[ file ] = Iq;
   plot_dist->setCurveStyle( Iq, QwtCurve::Lines );
#else
   QwtPlotCurve *curve = new QwtPlotCurve( file );
   plotted_curves[ file ] = curve;
   curve->setStyle( QwtPlotCurve::Lines );
#endif

   unsigned int q_points = f_qs[ file ].size();

   if ( !axis_y_log )
   {
#if QT_VERSION < 0x040000
      plot_dist->setCurveData( Iq, 
                               /* cb_guinier->isChecked() ? (double *)&(plotted_q2[p][0]) : */
                               (double *)&( f_qs[ file ][ 0 ] ),
                               (double *)&( f_Is[ file ][ 0 ] ),
                               q_points
                               );
      plot_dist->setCurvePen( Iq, QPen( plot_colors[ f_pos[ file ] % plot_colors.size()], pen_width, SolidLine));
#else
      curve->setSamples(
                     /* cb_guinier->isChecked() ?
                        (double *)&(plotted_q2[p][0]) : */
                     (double *)&( f_qs[ file ][ 0 ] ),
                     (double *)&( f_Is[ file ][ 0 ] ),
                     q_points
                     );

      curve->setPen( QPen( plot_colors[ f_pos[ file ] % plot_colors.size() ], pen_width, Qt::SolidLine ) );
      curve->attach( plot_dist );
#endif
   } else {
      vector < double > q;
      vector < double > I;
      for ( unsigned int i = 0; i < q_points; i++ )
      {
         if ( f_Is[ file ][ i ] > 0e0 )
         {
            q.push_back( f_qs[ file ][ i ] );
            I.push_back( f_Is[ file ][ i ] );
         }
      }
      q_points = ( unsigned int )q.size();
#if QT_VERSION < 0x040000
      plot_dist->setCurveData( Iq, 
                               /* cb_guinier->isChecked() ? (double *)&(plotted_q2[p][0]) : */
                               (double *)&( q[ 0 ] ),
                               (double *)&( I[ 0 ] ),
                               q_points
                               );
      plot_dist->setCurvePen( Iq, QPen( plot_colors[ f_pos[ file ] % plot_colors.size()], pen_width, SolidLine));
#else
      curve->setSamples(
                     /* cb_guinier->isChecked() ?
                        (double *)&(plotted_q2[p][0]) : */
                     (double *)&( q[ 0 ] ),
                     (double *)&( I[ 0 ] ),
                     q_points
                     );

      curve->setPen( QPen( plot_colors[ f_pos[ file ] % plot_colors.size() ], pen_width, Qt::SolidLine ) );
      curve->attach( plot_dist );
#endif
   }
#if QT_VERSION >= 0x040000
   // Err: a curve with sd as points (diamonds in the curve's color, fill and outline), its sd as bars (plot_eb(),
   // drawn below the points); a curve without sd stays a line
   bool as_points =
      cb_eb->isChecked() &&
      f_errors.count( file ) &&
      f_errors[ file ].size() == f_qs[ file ].size() &&
      f_Is[ file ].size() == f_qs[ file ].size();
   if ( as_points )
   {
      as_points = false;
      for ( double e : f_errors[ file ] )
      {
         if ( e > 0e0 )
         {
            as_points = true;
            break;
         }
      }
   }
   if ( as_points )
   {
      curve->setStyle( QwtPlotCurve::NoCurve );
      QColor color = plot_colors[ f_pos[ file ] % plot_colors.size() ];
      curve->setSymbol( new QwtSymbol( QwtSymbol::Diamond,
                                       QBrush( color ),
                                       QPen( color, 1, Qt::SolidLine ),
                                       QSize( 6, 6 ) ) );
   }
#endif
   plot_eb( file );
   return true;
}


void US_Hydrodyn_Saxs_Buffer::update_files()
{
   if ( !disable_updates )
   {
      plot_files();
      update_enables();
   }
}

bool US_Hydrodyn_Saxs_Buffer::get_min_max( QString file,
                                           double &minx,
                                           double &maxx,
                                           double &miny,
                                           double &maxy )
{
   if ( !f_qs_string .count( file ) ||
        !f_qs        .count( file ) ||
        !f_Is        .count( file ) ||
        !f_pos       .count( file ) )
   {
      // editor_msg( "red", QString( us_tr( "Internal error: requested %1, but not found in data" ) ).arg( file ) );
      return false;
   }

   minx = f_qs[ file ][ 0 ];
   maxx = f_qs[ file ][ f_qs[ file ].size() - 1 ];

   miny = f_Is[ file ][ 0 ];
   maxy = f_Is[ file ][ 0 ];
   if ( axis_y_log )
   {
      unsigned int i = 0;
      while ( miny <= 0e0 && i < f_Is[ file ].size() )
      {
         miny = f_Is[ file ][ i ];
         maxy = f_Is[ file ][ i ];
         minx = f_qs[ file ][ i ];
         maxx = f_qs[ file ][ i ];
         i++;
      }
      for ( ; i < f_Is[ file ].size(); i++ )
      {
         if ( miny > f_Is[ file ][ i ] && f_Is[ file ][ i ] > 0e0 )
         {
            miny = f_Is[ file ][ i ];
         }
         if ( maxy < f_Is[ file ][ i ] )
         {
            maxy = f_Is[ file ][ i ];
         }
         if ( maxx < f_qs[ file ][ i ] )
         {
            maxx = f_qs[ file ][ i ];
         }
      }
   } else {
      for ( unsigned int i = 1; i < f_Is[ file ].size(); i++ )
      {
         if ( miny > f_Is[ file ][ i ] )
         {
            miny = f_Is[ file ][ i ];
         }
         if ( maxy < f_Is[ file ][ i ] )
         {
            maxy = f_Is[ file ][ i ];
         }
      }
   }
   return true;
}

void US_Hydrodyn_Saxs_Buffer::invert()
{
   set < int > was_selected;
   for ( int i = 0; i < lb_files->count(); i++ ) {
      if ( lb_files->item( i )->isSelected() ) {
         was_selected.insert( i );
      }
   }

   disable_updates = true;
   for ( int i = 0; i < lb_files->count(); i++ ) {
      lb_files->item( i)->setSelected( !was_selected.count( i ) );
   }
   disable_updates = false;
   plot_files();
   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::select_all()
{
   bool all_selected = true;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( !lb_files->item( i )->isSelected() )
      {
         all_selected = false;
         break;
      }
   }

   disable_updates = true;
   !all_selected ? lb_files->selectAll() : lb_files->clearSelection();

   // for ( int i = 0; i < lb_files->count(); i++ )
   // {
   //    lb_files->item( i)->setSelected( !all_selected );
   // }

   disable_updates = false;
   plot_files();
   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::select_all_created()
{
   bool all_selected = true;
   for ( int i = 0; i < lb_created_files->count(); i++ )
   {
      if ( !lb_created_files->item( i )->isSelected() )
      {
         all_selected = false;
         break;
      }
   }

   disable_updates = true;
   for ( int i = 0; i < lb_created_files->count(); i++ )
   {
      lb_created_files->item( i)->setSelected( !all_selected );
   }
   disable_updates = false;
   update_enables();
}

bool US_Hydrodyn_Saxs_Buffer::load_file( QString filename )
{
   errormsg = "";
   QFile f( filename );
   if ( !f.exists() )
   {
      errormsg = QString("Error: %1 does not exist").arg( filename );
      return false;
   }
   //   cout << QString( "opening %1\n" ).arg( filename ) << flush;
   
   QString ext = QFileInfo( filename ).suffix().toLower();

   QRegularExpression rx_valid_ext (
                         "^("
                         "dat|"
                         "int|"
                         "txt|"
                         // "out|"
                         "ssaxs)$" );

   QRegularExpressionMatch rx_valid_ext_m = rx_valid_ext.match( ext );
   if ( !rx_valid_ext_m.hasMatch() )
   {
      errormsg = QString("Error: %1 unsupported file extension %2").arg( filename ).arg( ext );
      return false;
   }
      
   if ( !f.open( QIODevice::ReadOnly ) )
   {
      errormsg = QString("Error: can not open %1, check permissions ").arg( filename );
      return false;
   }

   QTextStream ts(&f);
   vector < QString > qv;
   QStringList qsl;

   while ( !ts.atEnd() )
   {
      QString qs = ts.readLine();
      qv.push_back( qs );
      qsl << qs;
   }
   f.close();

   if ( !qv.size() )
   {
      errormsg = QString("Error: the file %1 is empty ").arg( filename );
      return false;
   }

   double this_conc = 0e0;
   double this_psv  = 0e0;
   double this_I0se = 0e0;
   QString this_scaling;

   double use_units = ( ( US_Hydrodyn * ) us_hydrodyn )->saxs_options.iq_scale_angstrom ? 1.0 : 0.1;

   if ( ext == "dat" )
   {
      QRegularExpression rx_conc      ( "Conc:\\s*(\\S+)(\\s|$)" );
      QRegularExpression rx_psv       ( "PSV:\\s*(\\S+)(\\s|$)" );
      QRegularExpression rx_I0se      ( "I0se:\\s*(\\S+)(\\s|$)" );
      QRegularExpression rx_unit      ( "Units:\\s*(\\S+)(\\s|$)" );
      QRegularExpressionMatch rx_unit_m = rx_unit.match( qv[ 0 ] );
      if ( rx_unit_m.hasMatch() )
      {
         QString unitstr = rx_unit_m.captured(1).toLower();
         bool ok = false;
         if ( !ok && unitstr.contains( QRegularExpression( QStringLiteral( "^(1/nm|nm^-1)$" ) ) ) ) {
            use_units = 0.1;
            ok = true;
         }
         if ( !ok && unitstr.contains( QRegularExpression( QStringLiteral( "^(1/a|a^-1)$" ) ) ) ) {
            use_units = 1.0;
            ok = true;
         }
         if ( !ok ) {
            editor_msg( "black", QString( us_tr( "%1 - unknown Units: %2 specified, must be 1/A or 1/NM, using specified default conversion of %3") ).arg( filename ).arg( rx_unit_m.captured( 1 ) ).arg( use_units ) );
         }
      }
      QRegularExpressionMatch rx_conc_m = rx_conc.match( qv[ 0 ] );
      if ( rx_conc_m.hasMatch() )
      {
         this_conc = rx_conc_m.captured(1).toDouble();
         // cout << QString( "found conc %1\n" ).arg( this_conc );
      }
      QRegularExpressionMatch rx_psv_m = rx_psv.match( qv[ 0 ] );
      if ( rx_psv_m.hasMatch() )
      {
         this_psv = rx_psv_m.captured(1).toDouble();
      }
      QRegularExpressionMatch rx_I0se_m = rx_I0se.match( qv[ 0 ] );
      if ( rx_I0se_m.hasMatch() )
      {
         this_I0se = rx_I0se_m.captured(1).toDouble();
      }
      this_scaling = US_Hydrodyn_Saxs::scaling_in_header( qv[ 0 ] );
   }

   // we should make some configuration for matches & offsets or column mapping
   // just an ad-hoc fix for APS 5IDD
   int offset = 0;
   if ( ext == "txt" && qv[ 0 ].contains( "# File Encoding (File origin in Excel)" ) )
   {
      offset = 1;
   }      

   vector < QString > q_string;
   vector < double >  q;
   vector < double >  I;
   vector < double >  e;
   vector < double >  e_all;   // the standard deviations as read, zero or less included

   // a line of numbers, tested one character at a time: it accepts exactly the lines that
   // ^(\s+(-|)|\d+|\.|\d(E|e)(\+|-|\d))+$ did, without that pattern's exponential backtracking on lines that fail
   QRegularExpression rx_ok_line( "^(?:[\\s\\d.]|(?<=\\s)-|(?<=[Ee])[+-]|(?<=\\d)(?<![Ee]\\d)[Ee](?=[+\\-\\d]))+$" );
   // built once, not for every line
   QRegularExpression rxl_hash( QStringLiteral( "^#" ) );
   QRegularExpression rxl_lead( QStringLiteral( "^\\s+" ) );
   QRegularExpression rxl_ws  ( QStringLiteral( "\\s+" ) );
   // a file without a header line starts with its first point (the SAS window's loader reads it so too)
   int first_line = US_Saxs_Util::first_line_is_data( qv, offset, 2 + offset ) ? 0 : 1;
   for ( int i = first_line; i < (int) qv.size(); i++ )
   {
      QRegularExpressionMatch rx_ok_line_m = rx_ok_line.match( qv[i] );
      if ( qv[i].contains( rxl_hash ) ||
           !rx_ok_line_m.hasMatch() )
      {
         continue;
      }
      
      // QStringList tokens = (qv[i].replace(QRegularExpression( QStringLiteral( "^\\s+" ) ).split( QRegularExpression( QStringLiteral( "\\s+" ) ) , Qt::SkipEmptyParts ),""));
      QStringList tokens;
      {
         QString qs = qv[i].replace( rxl_lead, "" );
         tokens = qs.split( rxl_ws, Qt::SkipEmptyParts );
      }

      if ( (int)tokens.size() > 1 + offset )
      {
         QString this_q_string = tokens[ 0 + offset ];
         double this_q         = tokens[ 0 + offset ].toDouble();
         double this_I         = tokens[ 1 + offset ].toDouble();
         double this_e = 0e0;
         if ( use_units != 1 ) {
            this_q *= use_units;
            this_q_string = QString( "%1" ).arg( this_q );
         }
         if ( (int)tokens.size() > 2 + offset)
         {
            this_e = tokens[ 2 + offset ].toDouble();
            if ( this_e < 0e0 )
            {
               this_e = 0e0;
            }
         }
         if ( q.size() && this_q <= q[ q.size() - 1 ] )
         {
            cout << QString(" breaking %1 %2\n").arg( this_q ).arg( q[ q.size() - 1 ] );
            break;
         }
         if ( this_I != 0e0 )
         {
            q_string.push_back( this_q_string );
            q       .push_back( this_q );
            I       .push_back( this_I );
            if ( (int)tokens.size() > 2 + offset && this_e )
            {
               e.push_back( this_e );
            }
            if ( (int)tokens.size() > 2 + offset )
            {
               e_all.push_back( this_e );
            }
         }
      }
   }

   if ( !q.size() )
   {
      editor_msg( "red", QString( us_tr( "Error: File %1 has no data" ) ).arg( filename ) );
      return false;
   }
                  
   if ( is_zero_vector( I ) )
   {
      editor_msg( "red", QString( us_tr( "Error: File %1 has only zero signal" ) ).arg( filename ) );
      return false;
   }

   // cout << QString( "opened %1\n" ).arg( filename ) << flush;
   QString basename = QFileInfo( filename ).completeBaseName();
   set_scaling( basename, this_scaling );
   f_name      [ basename ] = filename;
   f_pos       [ basename ] = f_qs.size();
   f_qs_string [ basename ] = q_string;
   f_qs        [ basename ] = q;
   f_Is        [ basename ] = I;

   if ( this_conc )
   {
      f_conc[ basename ] = this_conc;
      update_csv_conc();
   }
   if ( this_psv )
   {
      f_psv [ basename ] = this_psv;
   }
   if ( this_I0se )
   {
      f_I0se[ basename ] = this_I0se;
   }
      
   if ( e.size() == q.size() )
   {
      f_errors        [ basename ] = e;
   } else {
      if ( e.size() && e_all.size() == q.size() )
      {
         // every point has one, some are zero or less: zero_sd_resolve() asks what to do, after the load
         if ( !zero_sd_pending.count( basename ) )
         {
            zero_sd_names << basename;
         }
         zero_sd_pending[ basename ] = e_all;
      }
      else if ( e.size() )
      {
         editor->append( 
                        QString( us_tr( "Notice: File %1 appeared to have standard deviations, but some were missing, so all were dropped\n" ) 
                                 ).arg( filename ) 
                        );
      }
      f_errors    .erase( basename );
   }
   return true;
}

void US_Hydrodyn_Saxs_Buffer::zero_sd_resolve()
{
   if ( !zero_sd_names.size() )
   {
      zero_sd_pending.clear();
      return;
   }

   QStringList lines;   // for the question: one per file
   QStringList descs;   // for the messages
   for ( int k = 0; k < (int) zero_sd_names.size(); k++ )
   {
      QString line;
      QString notice;
      US_Hydrodyn_Zero_SD::describe( zero_sd_names[ k ], f_qs[ zero_sd_names[ k ] ], zero_sd_pending[ zero_sd_names[ k ] ],
                                     line, notice );
      lines << line;
      descs << notice;
   }

   US_Hydrodyn_Zero_SD::choice choice = US_Hydrodyn_Zero_SD::ask( this, windowTitle(), lines );

   for ( int k = 0; k < (int) zero_sd_names.size(); k++ )
   {
      const QString & name = zero_sd_names[ k ];
      vector < double > e = zero_sd_pending[ name ];
      bool keep_e = false;
      QString what = US_Hydrodyn_Zero_SD::apply( choice, f_qs_string[ name ], f_qs[ name ], f_Is[ name ], e, keep_e );
      if ( keep_e )
      {
         f_errors[ name ] = e;
         // corrected: also a produced curve, not saved yet, its header saying what was done, so Save can write it
         f_header[ name ] = " " + descs[ k ] + ": " + what;
         to_created( name );
         what += us_tr( "; the curve is also in the produced data, not saved yet" );
      }
      else
      {
         f_errors.erase( name );
      }
      editor_msg( "dark red", QString( us_tr( "Notice: %1: %2" ) ).arg( descs[ k ] ).arg( what ) );
   }
   zero_sd_names.clear();
   zero_sd_pending.clear();
}

void US_Hydrodyn_Saxs_Buffer::set_buffer()
{
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         lbl_buffer->setText( lb_files->item( i )->text() );
      }
   }
   update_csv_conc();
   if ( conc_widget )
   {
      conc_window->refresh( csv_conc );
   }
   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::set_signal()
{
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         lbl_signal->setText( lb_files->item( i )->text() );
      }
   }
   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::set_empty()
{
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         lbl_empty->setText( lb_files->item( i )->text() );
      }
   }
   update_csv_conc();
   if ( conc_widget )
   {
      conc_window->refresh( csv_conc );
   }
   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::update_created_files()
{
   if ( !disable_updates )
   {
      update_enables();
   }
}

void US_Hydrodyn_Saxs_Buffer::avg()
{
   // the curves made selected and shown at the end (US_Hydrodyn_Saxs_Buffer_Produced)
   US_Hydrodyn_Saxs_Buffer_Produced produced( this );
   QStringList files;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() && 
           lb_files->item( i )->text() != lbl_buffer->text() &&
           lb_files->item( i )->text() != lbl_empty->text() )
      {
         files << lb_files->item( i )->text();
      }
   }
   avg( files );
}

void US_Hydrodyn_Saxs_Buffer::asum()
{
   // the curves made selected and shown at the end (US_Hydrodyn_Saxs_Buffer_Produced)
   US_Hydrodyn_Saxs_Buffer_Produced produced( this );
   QStringList files;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         files << lb_files->item( i )->text();
      }
   }
   asum( files );
}

// Noise (expert mode): copies of the selected curves with a standard deviation, for tests on synthetic data, noisy or
// with I(q) unchanged; asks for the standard deviation's source, a factor and, for noise, the number of copies and a seed
void US_Hydrodyn_Saxs_Buffer::noise()
{
   // the curves made selected and shown at the end (US_Hydrodyn_Saxs_Buffer_Produced)
   US_Hydrodyn_Saxs_Buffer_Produced produced( this );
   QStringList files;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         files << lb_files->item( i )->text();
      }
   }
   if ( !files.size() )
   {
      return;
   }
   // the curves a relative SD can be taken from: some point with a positive SD and a non-zero I(q)
   QStringList likes;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      QString f = lb_files->item( i )->text();
      if ( !f_qs.count( f ) || !f_Is.count( f ) || !f_errors.count( f ) )
      {
         continue;
      }
      for ( int j = 0; j < (int) f_errors[ f ].size() && j < (int) f_Is[ f ].size(); j++ )
      {
         if ( f_errors[ f ][ j ] > 0e0 && f_Is[ f ][ j ] != 0e0 )
         {
            likes << f;
            break;
         }
      }
   }

   QDialog dlg( this );
   dlg.setWindowTitle( windowTitle() + us_tr( ": Noise" ) );
   QFormLayout * fl = new QFormLayout( &dlg );
   QLabel * lbl = new QLabel( QString( us_tr( "Copies of %1 curve(s) with the standard deviation below as their own. With Add noise, "
                                              "each copy is I(q) plus that standard deviation times a value drawn from a standard "
                                              "Gaussian at each point; without, one copy of each curve with I(q) unchanged." ) )
                              .arg( files.size() ), &dlg );
   lbl->setWordWrap( true );
   fl->addRow( lbl );
   QComboBox * cmb_source = new QComboBox( &dlg );
   cmb_source->setObjectName( "noise_source" );
   cmb_source->addItem( us_tr( "each curve's own" ) );
   cmb_source->addItem( us_tr( "a fraction of |I(q)|" ) );
   cmb_source->addItem( us_tr( "|I(q)| x the relative SD of a loaded curve" ) );
   fl->addRow( us_tr( "Standard deviation:" ), cmb_source );
   QLineEdit * le_fraction = new QLineEdit( "0.01", &dlg );
   le_fraction->setObjectName( "noise_fraction" );
   fl->addRow( us_tr( "Fraction:" ), le_fraction );
   QComboBox * cmb_like = new QComboBox( &dlg );
   cmb_like->setObjectName( "noise_like" );
   cmb_like->addItems( likes );
   cmb_like->setToolTip( us_tr( "Interpolated linearly at each q; beyond its q range, its first or last value" ) );
   fl->addRow( us_tr( "Relative SD of:" ), cmb_like );
   QLineEdit * le_scale = new QLineEdit( "1", &dlg );
   le_scale->setObjectName( "noise_scale" );
   fl->addRow( us_tr( "Times:" ), le_scale );
   QCheckBox * cb_add = new QCheckBox( us_tr( "Add noise" ), &dlg );
   cb_add->setObjectName( "noise_add" );
   cb_add->setChecked( true );
   cb_add->setToolTip( us_tr( "Unchecked: one copy of each curve, <name>_sd, with I(q) unchanged and the standard deviation above" ) );
   fl->addRow( cb_add );
   QSpinBox * sb_copies = new QSpinBox( &dlg );
   sb_copies->setObjectName( "noise_copies" );
   sb_copies->setRange( 1, 1000 );
   sb_copies->setValue( 5 );
   fl->addRow( us_tr( "Copies of each curve:" ), sb_copies );
   QSpinBox * sb_seed = new QSpinBox( &dlg );
   sb_seed->setObjectName( "noise_seed" );
   sb_seed->setRange( 0, 2147483647 );
   sb_seed->setValue( 1 );
   sb_seed->setToolTip( us_tr( "The noise depends only on the seed, the curve's name and the copy's number:\n"
                               "the same seed gives the same copies; different curves and copies get independent noise" ) );
   fl->addRow( us_tr( "Seed:" ), sb_seed );
   QDialogButtonBox * bb = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg );
   connect( bb, SIGNAL( accepted() ), &dlg, SLOT( accept() ) );
   connect( bb, SIGNAL( rejected() ), &dlg, SLOT( reject() ) );
   fl->addRow( bb );
   auto enables = [ le_fraction, cmb_like ]( int source ) {
      le_fraction->setEnabled( source == 1 );
      cmb_like   ->setEnabled( source == 2 );
   };
   enables( 0 );
   connect( cmb_source, QOverload< int >::of( &QComboBox::currentIndexChanged ), &dlg, enables );
   connect( cb_add, &QCheckBox::toggled, &dlg, [ sb_copies, sb_seed ]( bool on ) {
         sb_copies->setEnabled( on );
         sb_seed  ->setEnabled( on );
      } );
   if ( dlg.exec() != QDialog::Accepted )
   {
      return;
   }

   int    source = cmb_source->currentIndex();
   bool   ok_fraction;
   bool   ok_scale;
   double fraction = le_fraction->text().trimmed().toDouble( &ok_fraction );
   double scale    = le_scale->text().trimmed().toDouble( &ok_scale );
   if ( source == 1 && !( ok_fraction && fraction > 0e0 ) )
   {
      editor_msg( "red", us_tr( "Noise: the fraction must be a number above 0: no copies made" ) );
      return;
   }
   if ( !( ok_scale && scale > 0e0 ) )
   {
      editor_msg( "red", us_tr( "Noise: the factor must be a number above 0: no copies made" ) );
      return;
   }
   if ( source == 2 && !likes.size() )
   {
      editor_msg( "red", us_tr( "Noise: no loaded curve has standard deviations to take relative ones from: no copies made" ) );
      return;
   }
   noise_copies( files, source, fraction, cmb_like->currentText(), scale, sb_copies->value(), sb_seed->value(),
                 cb_add->isChecked() );
}

// Noise: for each curve and copy k = 1 .. copies, <curve>_noise_<k> = I(q) + sd(q) x g, g drawn from a standard
// Gaussian independently at each point, with sd(q) as its standard deviation; without add_noise, one copy <curve>_sd
// with I(q) unchanged. sd(q) is the curve's own SD (source 0, every point positive, else the curve is skipped),
// rel x |I(q)| (1) or |I(q)| x the relative SD of the curve like at the same q (2: linear interpolation; beyond its q
// range, its first or last value), each times scale. The noise depends only on the seed, the curve's name and k (a
// 64-bit Mersenne Twister seeded from their SHA-256, Box-Muller pairs), so a run can be repeated, and different curves
// and copies get independent noise.
int US_Hydrodyn_Saxs_Buffer::noise_copies( QStringList files, int source, double rel, QString like, double scale,
                                           int copies, int seed, bool add_noise )
{
   vector < double > lq;
   vector < double > lr;
   if ( source == 2 )
   {
      if ( f_qs.count( like ) && f_Is.count( like ) && f_errors.count( like ) )
      {
         const vector < double > & q = f_qs    [ like ];
         const vector < double > & I = f_Is    [ like ];
         const vector < double > & e = f_errors[ like ];
         for ( int i = 0; i < (int) q.size() && i < (int) I.size() && i < (int) e.size(); i++ )
         {
            if ( e[ i ] > 0e0 && I[ i ] != 0e0 && std::isfinite( e[ i ] / fabs( I[ i ] ) ) )
            {
               lq.push_back( q[ i ] );
               lr.push_back( e[ i ] / fabs( I[ i ] ) );
            }
         }
      }
      if ( !lq.size() )
      {
         editor_msg( "red", QString( us_tr( "Noise: %1 has no standard deviations to take relative ones from: no copies made" ) ).arg( like ) );
         return 0;
      }
   }
   auto rel_sd_at = [ &lq, &lr ]( double x ) {
      if ( x <= lq.front() )
      {
         return lr.front();
      }
      if ( x >= lq.back() )
      {
         return lr.back();
      }
      int j = (int) ( std::upper_bound( lq.begin(), lq.end(), x ) - lq.begin() );   // lq[ j - 1 ] <= x < lq[ j ]
      double t = ( x - lq[ j - 1 ] ) / ( lq[ j ] - lq[ j - 1 ] );
      return lr[ j - 1 ] + t * ( lr[ j ] - lr[ j - 1 ] );
   };

   QString what =
      source == 0 ? us_tr( "its own SD" )
      : source == 1 ? QString( us_tr( "%1 x |I(q)|" ) ).arg( rel )
      : QString( us_tr( "|I(q)| x the relative SD of %1" ) ).arg( like );
   if ( scale != 1e0 )
   {
      what += QString( us_tr( ", times %1" ) ).arg( scale );
   }

   map < QString, bool > existing;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      existing[ lb_files->item( i )->text() ] = true;
   }
   map < QString, double > concs = current_concs( true );
   if ( !add_noise )
   {
      copies = 1;
   }
   const double two_pi = 2e0 * acos( -1e0 );
   const double two_m53 = 1e0 / 9007199254740992e0;   // 2^-53

   int made = 0;
   for ( int f = 0; f < (int) files.size(); f++ )
   {
      QString file = files[ f ];
      if ( !f_qs.count( file ) || !f_Is.count( file ) )
      {
         continue;
      }
      const vector < double > & q = f_qs[ file ];
      const vector < double > & I = f_Is[ file ];
      int n = (int) min( q.size(), I.size() );
      if ( !n )
      {
         continue;
      }
      vector < double > sd( n );
      if ( source == 0 )
      {
         bool ok = f_errors.count( file ) && (int) f_errors[ file ].size() >= n;
         for ( int i = 0; ok && i < n; i++ )
         {
            ok = f_errors[ file ][ i ] > 0e0 && std::isfinite( f_errors[ file ][ i ] );
         }
         if ( !ok )
         {
            editor_msg( "dark red", QString( us_tr( "Noise: %1: not every point has a positive standard deviation; use a fraction "
                                                    "of |I(q)| or another curve's relative SD for it. Skipped" ) ).arg( file ) );
            continue;
         }
      }
      int n_zero  = 0;
      int outside = 0;
      for ( int i = 0; i < n; i++ )
      {
         sd[ i ] =
            source == 0 ? f_errors[ file ][ i ] * scale
            : source == 1 ? fabs( I[ i ] ) * rel * scale
            : fabs( I[ i ] ) * rel_sd_at( q[ i ] ) * scale;
         n_zero += sd[ i ] == 0e0 ? 1 : 0;
         outside += source == 2 && ( q[ i ] < lq.front() || q[ i ] > lq.back() ) ? 1 : 0;
      }
      vector < QString > qs( n );
      for ( int i = 0; i < n; i++ )
      {
         qs[ i ] = f_qs_string.count( file ) && i < (int) f_qs_string[ file ].size() ? f_qs_string[ file ][ i ] : QString::number( q[ i ] );
      }

      for ( int k = 1; k <= copies; k++ )
      {
         QString base = add_noise ? file + QString( "_noise_%1" ).arg( k ) : file + "_sd";
         QString name = base;
         int ext = 0;
         while ( existing.count( name ) )
         {
            name = base + QString( "-%1" ).arg( ++ext );
         }
         existing[ name ] = true;

         QByteArray digest = QCryptographicHash::hash( QString( "%1|%2|%3" ).arg( seed ).arg( file ).arg( k ).toUtf8(),
                                                       QCryptographicHash::Sha256 );
         quint64 key = 0;
         for ( int b = 0; b < 8; b++ )
         {
            key = ( key << 8 ) | (quint64) (unsigned char) digest[ b ];
         }
         std::mt19937_64 gen( key );
         vector < double > nI( I.begin(), I.begin() + n );
         for ( int i = 0; add_noise && i < n; i += 2 )
         {
            double u1 = ( (double) ( gen() >> 11 ) + 0.5 ) * two_m53;   // in (0, 1)
            double u2 = (double) ( gen() >> 11 ) * two_m53;             // in [0, 1)
            double r  = sqrt( -2e0 * log( u1 ) );
            nI[ i ] = I[ i ] + sd[ i ] * r * cos( two_pi * u2 );
            if ( i + 1 < n )
            {
               nI[ i + 1 ] = I[ i + 1 ] + sd[ i + 1 ] * r * sin( two_pi * u2 );
            }
         }

         lb_created_files->addItem( name );
         lb_created_files->scrollToItem( lb_created_files->item( lb_created_files->count() - 1 ) );
         lb_files->addItem( name );
         lb_files->scrollToItem( lb_files->item( lb_files->count() - 1 ) );
         created_files_not_saved[ name ] = true;
         f_pos      [ name ] = f_qs.size();
         f_qs_string[ name ] = qs;
         f_qs       [ name ] = vector < double >( q.begin(), q.begin() + n );
         f_Is       [ name ] = nI;
         f_errors   [ name ] = sd;
         if ( f_psv.count( file ) )
         {
            f_psv[ name ] = f_psv[ file ];
         }
         if ( f_I0se.count( file ) )
         {
            f_I0se[ name ] = f_I0se[ file ];
         }
         if ( f_conc.count( file ) )
         {
            f_conc[ name ] = f_conc[ file ];
         }
         f_header[ name ] = add_noise
            ? QString( us_tr( " Noise added: %1 plus SD x a standard Gaussian drawn at each point, SD = %2 "
                              "(seed %3, copy %4 of %5)" ) )
            .arg( file ).arg( what ).arg( seed ).arg( k ).arg( copies )
            : QString( us_tr( " SD set: %1 with I(q) unchanged, SD = %2" ) ).arg( file ).arg( what );
         update_csv_conc();
         if ( concs.count( file ) && concs[ file ] != 0e0 )
         {
            for ( int i = 0; i < (int) csv_conc.data.size(); i++ )
            {
               if ( csv_conc.data[ i ].size() > 1 && csv_conc.data[ i ][ 0 ] == name )
               {
                  csv_conc.data[ i ][ 1 ] = QString( "%1" ).arg( concs[ file ] );
               }
            }
         }
         made++;
      }
      editor_msg( "black", add_noise
                  ? QString( us_tr( "Noise: %1 noisy cop%2 of %3 made, SD = %4" ) )
                  .arg( copies ).arg( copies == 1 ? "y" : "ies" ).arg( file ).arg( what )
                  : QString( us_tr( "Noise: a copy of %1 made with I(q) unchanged, SD = %2" ) ).arg( file ).arg( what ) );
      if ( n_zero )
      {
         editor_msg( "dark red", QString( us_tr( "Noise: %1: %2 point(s) with a zero standard deviation" ) )
                     .arg( file ).arg( n_zero ) );
      }
      if ( outside )
      {
         editor_msg( "dark red", QString( us_tr( "Noise: %1: %2 point(s) outside the q range of %3 took its end values" ) )
                     .arg( file ).arg( outside ).arg( like ) );
      }
   }
   if ( conc_widget )
   {
      conc_window->refresh( csv_conc );
   }
   update_enables();
   return made;
}

void US_Hydrodyn_Saxs_Buffer::avg( QStringList files )
{
   // create average of selected

   vector < QString > avg_qs_string;
   vector < double >  avg_qs;
   vector < double >  avg_Is;
   vector < double >  avg_Is2;

   QStringList selected_files;

   unsigned int selected_count = 0;

   update_csv_conc();
   map < QString, double > concs = current_concs();
   double avg_conc = 0e0;

   // copies for potential cropping:

   map < QString, vector < QString > > t_qs_string;
   map < QString, vector < double > >  t_qs;
   map < QString, vector < double > >  t_Is;
   map < QString, vector < double > >  t_errors;

   bool first = true;
   bool crop  = false;
   unsigned int min_q_len = 0;

   bool all_nonzero_errors = true;

   for ( int i = 0; i < (int)files.size(); i++ )
   {
      QString this_file = files[ i ];

      t_qs_string[ this_file ] = f_qs_string[ this_file ];
      t_qs       [ this_file ] = f_qs       [ this_file ];
      t_Is       [ this_file ] = f_Is       [ this_file ];
      if ( f_errors[ this_file ].size() )
      {
         t_errors [ this_file ] = f_errors[ this_file ];
      } else {
         all_nonzero_errors = false;
      }

      if ( first )
      {
         first = false;
         min_q_len = t_qs[ this_file ].size();
      } else {
         if ( min_q_len > t_qs[ this_file ].size() )
         {
            min_q_len = t_qs[ this_file ].size();
            crop = true;
         } else {
            if ( min_q_len != t_qs[ this_file ].size() )
            {
               crop = true;
            }
         }  
      }
   }

   if ( crop )
   {
      editor_msg( "dark red", QString( us_tr( "Notice: averaging requires cropping to %1 points" ) ).arg( min_q_len ) );
      for ( map < QString, vector < double > >::iterator it = t_qs.begin();
            it != t_qs.end();
            it++ )
      {
         t_qs_string[ it->first ].resize( min_q_len );
         t_qs       [ it->first ].resize( min_q_len );
         t_Is       [ it->first ].resize( min_q_len );
         if ( t_errors[ it->first ].size() )
         {
            t_errors   [ it->first ].resize( min_q_len );
         } 
      }
   } 

   if ( all_nonzero_errors )
   {
      for ( map < QString, vector < double > >::iterator it = t_qs.begin();
            it != t_qs.end();
            it++ )
      {
         if ( t_errors[ it->first ].size() )
         {
            if ( all_nonzero_errors &&
                 !is_nonzero_vector ( t_errors[ it->first ] ) )
            {
               all_nonzero_errors = false;
               break;
            }
         } else {
            all_nonzero_errors = false;
            break;
         }
      }      
   }

   first = true;

   vector < double > sum_weight;
   vector < double > sum_weight2;

   if ( all_nonzero_errors )
   {
      editor_msg( "black" ,
                  us_tr( "Notice: using standard deviation in mean calculation" ) );
   } else {
      editor_msg( "black" ,
                  us_tr( "Notice: NOT using standard deviation in mean calculation, since some sd's were zero or missing" ) );
   }

   for ( int i = 0; i < (int)files.size(); i++ )
   {
      QString this_file = files[ i ];

      selected_count++;
      selected_files << this_file;
      if ( all_nonzero_errors )
      {
         for ( int j = 0; j < (int)t_Is[ this_file ].size(); j++ )
         {
            t_Is[ this_file ][ j ] /= t_errors[ this_file ][ j ] * t_errors[ this_file ][ j ];
         }
      }         

      if ( first )
      {
         first = false;
         avg_qs_string = t_qs_string[ this_file ];
         avg_qs        = t_qs       [ this_file ];
         avg_Is        = t_Is       [ this_file ];
         avg_Is2       .resize( t_Is[ this_file ].size() );
         sum_weight    .resize( avg_qs.size() );
         sum_weight2   .resize( avg_qs.size() );
         for ( int j = 0; j < (int)t_Is[ this_file ].size(); j++ )
         {
            double weight    = all_nonzero_errors ? 1e0 / ( t_errors[ this_file ][ j ] * t_errors[ this_file ][ j ] ) : 1e0;
            sum_weight[ j ]  = weight;
            sum_weight2[ j ] = weight * weight;
            avg_Is2[ j ]     = t_Is[ this_file ][ j ] * t_Is[ this_file ][ j ];
         }
         avg_conc = 
            concs.count( this_file ) ?
            concs[ this_file ] :
            0e0;
      } else {
         if ( avg_qs.size() != t_qs[ this_file ].size() )
         {
            editor_msg( "red", us_tr( "Error: incompatible grids, the files selected do not have the same number of points" ) );
            return;
         }
         for ( int j = 0; j < (int)t_Is[ this_file ].size(); j++ )
         {
            if ( fabs( avg_qs[ j ] - t_qs[ this_file ][ j ] ) > Q_VAL_TOL )
            {
               editor_msg( "red", us_tr( "Error: incompatible grids, the q values differ between selected files" ) );
               cout << QString( "val1 %1 val2 %2 fabs diff %3\n" ).arg( avg_qs[ j ] ).arg(  t_qs[ this_file ][ j ]  ).arg(fabs( avg_qs[ j ] - t_qs[ this_file ][ j ] ) );
               return;
            }
            avg_Is [ j ]     += t_Is[ this_file ][ j ];
            double weight    = all_nonzero_errors ? 1e0 / ( t_errors[ this_file ][ j ] * t_errors[ this_file ][ j ] ) : 1e0;
            sum_weight[ j ]  += weight;
            sum_weight2[ j ] += weight * weight;
            avg_Is2[ j ]     += t_Is[ this_file ][ j ] * t_Is[ this_file ][ j ];
         }
         avg_conc +=
            concs.count( this_file ) ?
            concs[ this_file ] :
            0e0;
      }            
   }

   if ( selected_count < 2 )
   {
      editor_msg( "red", us_tr( "Error: not at least 2 files selected so there is nothing to average" ) );
      return;
   }      

   // the sd of the mean: propagated from the curves' own sd when every curve has one (counting a buffer and
   // blank they share once, see shared_mean_var()), or from their scatter (avg_sd_scatter); without sd on every
   // curve, estimated from their scatter, sample sd / sqrt( n ). With sd, spikes can be left out (avg_point()),
   // and the reduced chi^2 of the curves about their mean tells whether they agree within their own sd.
   bool               use_shared  = all_nonzero_errors && shared_usable( files, avg_qs.size() );
   double             chi2        = 0e0;
   int                chi2_dof    = 0;
   unsigned int       chi2_points = 0;
   vector < double >  y    ( files.size() );
   vector < double >  w    ( files.size() );
   vector < double >  own  ( files.size() );
   vector < double >  scale( files.size(), 1e0 );
   vector < bool >    kept;
   vector < int >     n_out( files.size(), 0 );
   int                total_out   = 0;
   vector < double >  avg_sd( avg_qs.size() );
   if ( avg_spikes && !all_nonzero_errors )
   {
      editor_msg( "dark red", us_tr( "Notice: spikes are looked for only when every curve has sd" ) );
   }
   for ( int i = 0; i < (int)avg_qs.size(); i++ )
   {
      avg_Is[ i ] /= sum_weight[ i ];

      if ( all_nonzero_errors )
      {
         for ( int j = 0; j < (int)files.size(); j++ )
         {
            QString this_file = files[ j ];
            double  var       = t_errors[ this_file ][ i ] * t_errors[ this_file ][ i ];
            y  [ j ] = var * t_Is[ this_file ][ i ];
            w  [ j ] = 1e0 / var;
            own[ j ] = use_shared ? shared_own_var[ this_file ][ i ] : var;
         }
         double mean, sd, c2;
         int    dof;
         avg_point( files, i, y, w, own, scale, use_shared, mean, sd, c2, dof, kept );
         avg_Is[ i ] = mean;
         avg_sd[ i ] = sd;
         if ( dof > 0 )
         {
            chi2     += c2;
            chi2_dof += dof;
            chi2_points++;
         }
         for ( int j = 0; j < (int)files.size(); j++ )
         {
            if ( !kept[ j ] )
            {
               n_out[ j ]++;
               total_out++;
            }
         }
      } else {
         double sum = 0e0;
         for ( int j = 0; j < (int)files.size(); j++ )
         {
            double dev = t_Is[ files[ j ] ][ i ] - avg_Is[ i ];
            sum += dev * dev;
         }
         avg_sd[ i ] = sqrt( sum / ( ( (double) files.size() - 1e0 ) * (double) files.size() ) );
      }
   }
   if ( chi2_points )
   {
      editor_msg( "black",
                  QString( us_tr( "Average: reduced chi^2 of the %1 curves about their mean %2 over %3 points"
                                  " (about 1 when they agree within their sd)" ) )
                  .arg( files.size() )
                  .arg( chi2 / chi2_dof, 0, 'g', 4 )
                  .arg( chi2_points ) );
   }
   if ( total_out )
   {
      editor_msg( "dark red", us_tr( "Average: " ) + spikes_note( files, n_out, total_out ) );
   }
   // the header says which sd the average has; the name's code too: avgp propagated, avgs from the scatter,
   // a trailing d when spikes were left out
   bool sd_propagated = all_nonzero_errors && !avg_sd_scatter;
   QString sd_note =
      all_nonzero_errors ?
      QString( ", weighted by 1/sd^2" ) +
      ( sd_propagated ? QString( ", sd of the mean propagated from their sd" ) : QString( ", sd of the mean from their scatter" ) ) +
      ( total_out ? QString( ", %1 point%2 left out as spikes (more than %3 sd from the other curves): %4" )
        .arg( total_out ).arg( total_out == 1 ? "" : "s" ).arg( avg_spike_sd ).arg( spikes_list( files, n_out ) ) : QString( "" ) ) :
      QString( ", sd of the mean from their scatter" );
   QString code   = QString( "avg" ) + ( sd_propagated ? "p" : "s" ) + ( total_out ? "d" : "" );
   QString frames = frame_list( selected_files );

   avg_conc /= files.size();

   // determine name
   // find common header & tail substrings

   QString head = qstring_common_head( selected_files, true );
   QString tail = qstring_common_tail( selected_files, true );

   int ext = 0;

   if ( !head.isEmpty() &&
        !head.contains( QRegularExpression( QStringLiteral( "_$" ) ) ) )
   {
      head += "_";
   }
   if ( !tail.isEmpty() &&
        !tail.contains( QRegularExpression( QStringLiteral( "^_" ) ) ) )
   {
      tail = "_" + tail;
   }

   QString range = frame_range( selected_files );
   if ( !range.isEmpty() )
   {
      tail = "_" + range + tail;
   }

   QString avg_name = head + code + tail;

   map < QString, bool > current_files;
   for ( int i = 0; i < (int)lb_files->count(); i++ )
   {
      current_files[ lb_files->item( i )->text() ] = true;
   }

   while ( current_files.count( avg_name ) )
   {
      avg_name = head + QString( "%1-%2" ).arg( code ).arg( ++ext ) + tail;
   }

   lb_created_files->addItem( avg_name );
   lb_created_files->scrollToItem( lb_created_files->item( lb_created_files->count() - 1 ) );
   lb_files->addItem( avg_name );
   lb_files->scrollToItem( lb_files->item( lb_files->count() - 1 ) );
   created_files_not_saved[ avg_name ] = true;
   
   f_pos       [ avg_name ] = f_qs.size();
   f_qs_string [ avg_name ] = avg_qs_string;
   f_qs        [ avg_name ] = avg_qs;
   f_Is        [ avg_name ] = avg_Is;
   f_errors    [ avg_name ] = avg_sd;
   // numbered frames are given as ranges, other curves by name
   f_header    [ avg_name ] = QString( " Average of %1 files%2%3%4%5" )
      .arg( selected_files.size() )
      .arg( frames.isEmpty() ? QString( "" ) : QString( " (frames %1)" ).arg( frames ) )
      .arg( sd_note )
      .arg( crop ? QString( ", cropped to %1 points" ).arg( min_q_len ) : QString( "" ) )
      .arg( frames.isEmpty() ? ": " + selected_files.join( "," ) : QString( "" ) );
   
   mean_psv_I0se( avg_name, selected_files );

   // we could check if it has changed and then delete
   // if ( plot_dist_zoomer )
   // {
   // delete plot_dist_zoomer;
   // plot_dist_zoomer = (ScrollZoomer *) 0;
   // }
   update_csv_conc();
   for ( int i = 0; i < (int)csv_conc.data.size(); i++ )
   {
      if ( csv_conc.data[ i ].size() > 1 &&
           csv_conc.data[ i ][ 0 ] == avg_name )
      {
         csv_conc.data[ i ][ 1 ] = QString( "%1" ).arg( avg_conc );
      }
   }

   if ( conc_widget )
   {
      conc_window->refresh( csv_conc );
   }
   update_enables();
}


QString US_Hydrodyn_Saxs_Buffer::qstring_common_head( QStringList qsl, bool strip_digits )
{
   if ( !qsl.size() )
   {
      return "";
   }
   if ( qsl.size() == 1 )
   {
      return qsl[ 0 ];
   }
   QString s = qsl[ 0 ];
   for ( int i = 1; i < (int)qsl.size(); i++ )
   {
      s = qstring_common_head( s, qsl[ i ] );
   }

   if ( strip_digits )
   {
      s.replace( QRegularExpression( QStringLiteral( "\\d+$" ) ), "" );
   }
   return s;
}

QString US_Hydrodyn_Saxs_Buffer::qstring_common_tail( QStringList qsl, bool strip_digits )
{
   if ( !qsl.size() )
   {
      return "";
   }
   if ( qsl.size() == 1 )
   {
      return qsl[ 0 ];
   }
   QString s = qsl[ 0 ];
   for ( int i = 1; i < (int)qsl.size(); i++ )
   {
      s = qstring_common_tail( s, qsl[ i ] );
   }
   if ( strip_digits )
   {
      s.replace( QRegularExpression( QStringLiteral( "^\\d+" ) ), "" );
   }
   return s;
}

// when the names differ only by a number (e.g. frames lyz_00010 ... lyz_00050), its range ("00010-00050"), else empty
QString US_Hydrodyn_Saxs_Buffer::frame_range( QStringList qsl )
{
   if ( qsl.size() < 2 )
   {
      return "";
   }

   int head_len = (int) qstring_common_head( qsl, true ).length();
   int tail_len = (int) qstring_common_tail( qsl, true ).length();

   QRegularExpression rx_number( QStringLiteral( "^\\d+$" ) );

   QString first;
   QString last;

   for ( int i = 0; i < (int) qsl.size(); i++ )
   {
      if ( head_len + tail_len >= (int) qsl[ i ].length() )
      {
         return "";
      }
      QString number = qsl[ i ].mid( head_len, qsl[ i ].length() - head_len - tail_len );
      if ( !rx_number.match( number ).hasMatch() )
      {
         return "";
      }
      if ( first.isEmpty() || number.toULongLong() < first.toULongLong() )
      {
         first = number;
      }
      if ( last.isEmpty() || number.toULongLong() > last.toULongLong() )
      {
         last = number;
      }
   }
   return first + "-" + last;
}

// the frame number of each name, as written in it ( name = common head + digits + common tail ); false when the
// names are not numbered frames
bool US_Hydrodyn_Saxs_Buffer::frame_numbers( const QStringList & qsl, QStringList & numbers )
{
   numbers.clear();
   if ( qsl.size() < 2 )
   {
      return false;
   }

   int head_len = (int) qstring_common_head( qsl, true ).length();
   int tail_len = (int) qstring_common_tail( qsl, true ).length();

   QRegularExpression rx_number( QStringLiteral( "^\\d+$" ) );

   for ( int i = 0; i < (int) qsl.size(); i++ )
   {
      if ( head_len + tail_len >= (int) qsl[ i ].length() )
      {
         numbers.clear();
         return false;
      }
      QString number = qsl[ i ].mid( head_len, qsl[ i ].length() - head_len - tail_len );
      if ( !rx_number.match( number ).hasMatch() )
      {
         numbers.clear();
         return false;
      }
      numbers << number;
   }
   return true;
}

// numbered frames as ranges in increasing order, e.g. "00104-00110,00115,00120-00125"; empty when the names are
// not numbered frames
QString US_Hydrodyn_Saxs_Buffer::frame_list( const QStringList & qsl )
{
   QStringList numbers;
   if ( !frame_numbers( qsl, numbers ) )
   {
      return "";
   }
   map < unsigned long long, QString > sorted;
   for ( int i = 0; i < (int) numbers.size(); i++ )
   {
      sorted[ numbers[ i ].toULongLong() ] = numbers[ i ];
   }
   QStringList ranges;
   auto it = sorted.begin();
   while ( it != sorted.end() )
   {
      auto first = it;
      auto last  = it;
      ++it;
      while ( it != sorted.end() && it->first == last->first + 1 )
      {
         last = it;
         ++it;
      }
      ranges << ( first == last ? first->second : first->second + "-" + last->second );
   }
   return ranges.join( "," );
}

// the curves with points left out as spikes and how many, by frame number when the names are numbered frames
QString US_Hydrodyn_Saxs_Buffer::spikes_list( const QStringList & files, const vector < int > & n_out )
{
   QStringList numbers;
   bool numbered = frame_numbers( files, numbers );
   QStringList per;
   for ( int j = 0; j < (int) files.size() && j < (int) n_out.size(); ++j )
   {
      if ( n_out[ j ] )
      {
         per << QString( "%1 %2 %3" )
            .arg( numbered ? us_tr( "frame" ) : us_tr( "curve" ) )
            .arg( numbered ? numbers[ j ] : files[ j ] )
            .arg( n_out[ j ] );
      }
   }
   return per.join( ", " );
}

QString US_Hydrodyn_Saxs_Buffer::qstring_common_head( QString s1, 
                                                      QString s2 )
{
   int min_len = (int)s1.length();
   if ( min_len > (int)s2.length() )
   {
      min_len = (int)s2.length();
   }

   // could do this more efficiently via "divide & conquer"
   // i.e. split the distance in halfs and compare 
   
   int match_max = 0;
   for ( int i = 1; i <= min_len; i++ )
   {
      match_max = i;
      if ( s1.left( i ) != s2.left( i ) )
      {
         match_max = i - 1;
         break;
      }
   }
   return s1.left( match_max );
}

QString US_Hydrodyn_Saxs_Buffer::qstring_common_tail( QString s1, 
                                                      QString s2 )
{
   int min_len = (int)s1.length();
   if ( min_len > (int)s2.length() )
   {
      min_len = (int)s2.length();
   }

   // could do this more efficiently via "divide & conquer"
   // i.e. split the distance in halfs and compare 
   
   int match_max = 0;
   for ( int i = 1; i <= min_len; i++ )
   {
      match_max = i;
      if ( s1.right( i ) != s2.right( i ) )
      {
         match_max = i - 1;
         break;
      }
   }
   return s1.right( match_max );
}

void US_Hydrodyn_Saxs_Buffer::save_created()
{
   QStringList           created_not_saved_list;

   for ( int i = 0; i < lb_created_files->count(); i++ )
   {
      if ( lb_created_files->item( i )->isSelected() && 
           created_files_not_saved.count( lb_created_files->item( i )->text() ) )
      {
         created_not_saved_list << lb_created_files->item( i )->text();
      }
   }
   save_files( created_not_saved_list );
}

void US_Hydrodyn_Saxs_Buffer::save_created_csv()
{
   QStringList           created_not_saved_list;

   for ( int i = 0; i < lb_created_files->count(); i++ )
   {
      if ( lb_created_files->item( i )->isSelected() ) // &&
           // created_files_not_saved.count( lb_created_files->item( i )->text() ) )
      {
         created_not_saved_list << lb_created_files->item( i )->text();
      }
   }
   save_files_csv( created_not_saved_list );
}

bool US_Hydrodyn_Saxs_Buffer::save_files_csv( QStringList files )
{
   if ( !files.size() )
   {
      editor_msg( "red", us_tr( "Internal error: save_files_csv called empty" ) );
      return false;
   }

   {
      QDir dir1( lbl_created_dir->text() );
      if ( !dir1.exists() )
      {
         if ( dir1.mkdir( lbl_created_dir->text() ) )
         {
            editor_msg( "black", QString( us_tr( "Created directory %1" ) ).arg( lbl_created_dir->text() ) );
         } else {
            editor_msg( "red", QString( us_tr( "Error: Can not create directory %1 Check permissions." ) ).arg( lbl_created_dir->text() ) );
            return false;
         }
      }
   }         

   if ( !QDir::setCurrent( lbl_created_dir->text() ) )
   {
      editor_msg( "red", QString( us_tr( "Error: can not set directory %1" ) ).arg( lbl_created_dir->text() ) );
      return false;
   }

   for ( int i = 0; i < (int)files.size(); i++ )
   {
      if ( !f_qs.count( files[ i ] ) )
      {
         editor_msg( "red", QString( us_tr( "Error: no data found for %1" ) ).arg( files[ i ] ) );
         return false;
      } 
   }

   QString head = qstring_common_head( files, true );

   QString use_filename = head + ".csv";

   editor_msg( "black", QString( us_tr( "Current directory is %1" ) ).arg( QDir::current().canonicalPath() ) );

   if ( QFile::exists( use_filename ) )
   {
      use_filename = ((US_Hydrodyn *)us_hydrodyn)->fileNameCheck( use_filename, 0, this );
      raise();
   }

   QFile f( use_filename );
   if ( !f.open( QIODevice::WriteOnly ) )
   {
      editor_msg( "red", QString( us_tr( "Error: can not open %1 for writing" ) ).arg( use_filename ) );
      return false;
   }

   QTextStream ts( &f );

   // copies for potential cropping:

   map < QString, vector < QString > > t_qs_string;
   map < QString, vector < double > >  t_qs;
   map < QString, vector < double > >  t_Is;
   map < QString, vector < double > >  t_errors;

   bool crop  = false;

   map < QString, bool > selected_files;
   vector < vector < double > > grids;

   for ( int i = 0; i < (int)files.size(); i++ )
   {
      QString this_file = files[ i ];

      if ( !f_qs.count( this_file ) ||
           !f_qs_string.count( this_file ) ||
           !f_Is.count( this_file ) ||
           !f_errors.count( this_file ) )
      {
         editor_msg( "red", QString( us_tr( "Internal error: requested %1, but not found in data" ) ).arg( this_file ) );
         f.close();
         return false;
      }

      selected_files[ this_file ] = true;
      grids.push_back( f_qs[ this_file ] );

      t_qs_string[ this_file ] = f_qs_string[ this_file ];
      t_qs       [ this_file ] = f_qs       [ this_file ];
      t_Is       [ this_file ] = f_Is       [ this_file ];
      t_errors   [ this_file ] = f_errors   [ this_file ];
   }

   vector < double > v_union = US_Vector::vunion( grids );
   vector < double > v_int   = US_Vector::intersection( grids );

   crop = v_union != v_int;

   if ( crop )
   {
      editor_msg( "dark red", QString( us_tr( "Notice: output contains versions cropped to identical grids for compatibility" ) ) );

      map < double, bool > map_int;
      for ( unsigned int i = 0; i < ( unsigned int )v_int.size(); i++ )
      {
         map_int[ v_int[ i ] ] = true;
      }

      for ( map < QString, bool >::iterator it = selected_files.begin();
            it != selected_files.end();
            it++ )
      {
         vector < QString > new_q_string;
         vector < double  > new_q;
         vector < double  > new_I;
         vector < double  > new_e;

         for ( unsigned int i = 0; i < f_qs[ it->first ].size(); i++ )
         {
            if ( map_int.count( f_qs[ it->first ][ i ] ) )
            {
               new_q_string.push_back( t_qs_string[ it->first ][ i ] );
               new_q       .push_back( t_qs       [ it->first ][ i ] );
               new_I       .push_back( t_Is       [ it->first ][ i ] );

               if ( t_errors.count( it->first ) &&
                    t_errors[ it->first ].size() )
               {
                  new_e       .push_back( t_errors   [ it->first ][ i ] );
               }
            }
         }
         t_qs_string[ it->first ] = new_q_string;
         t_qs       [ it->first ] = new_q;
         t_Is       [ it->first ] = new_I;
         if ( t_errors.count( it->first ) &&
              t_errors[ it->first ].size() )
         {
            t_errors[ it->first ] = new_e;
         }
      }
   }

   if ( !t_qs.count( files[ 0 ] ) )
   {
      editor_msg( "red", QString( us_tr( "Internal error: requested %1, but not found in data" ) ).arg( files[ 0 ] ) );
      f.close();
      return false;
   }

   QStringList qline;
   for ( unsigned int i = 0; i < t_qs_string[ files[ 0 ] ].size(); i++ )
   {
      qline << t_qs_string[ files[ 0 ] ][ i ];
   }

   ts << 
      QString( "\"Name\",\"Type; q:\",%1,\"%2%3\"\n" )
      .arg( qline.join( "," ) )
      .arg( title + us_tr( " utility output" ) )
      .arg( crop ? us_tr( " cropped" ) : "" );

   for ( int i = 0; i < (int)files.size(); i++ )
   {
      if ( !t_qs.count( files[ i ] ) )
      {
         editor_msg( "red", QString( us_tr( "Internal error: requested %1, but not found in data" ) ).arg( files[ i ] ) );
         f.close();
         return false;
      }
      ts << 
         QString( "\"%1\",\"%2\",%3\n" )
         .arg( files[ i ] )
         .arg( "I(q)" )
         .arg( vector_double_to_csv( t_Is[ files[ i ] ] ) );
      if ( t_errors.count( files[ i ] ) && t_errors[ files[ i ] ].size() )
      {
         ts << 
            QString( "\"%1\",\"%2\",%3\n" )
            .arg( files[ i ] )
            .arg( "I(q) sd" )
            .arg( vector_double_to_csv( t_errors[ files[ i ] ] ) );
      }
   }

   f.close();
   editor_msg( "black", QString( us_tr( "%1 written as %2" ) )
               .arg( files.join( " " ) )
               .arg( use_filename ) );
   return true;
}

bool US_Hydrodyn_Saxs_Buffer::save_files( QStringList files )
{
   bool errors = false;
   bool overwrite_all = false;
   bool cancel        = false;
   for ( int i = 0; i < (int)files.size(); i++ )
   {
      if ( !save_file( files[ i ], cancel, overwrite_all ) )
      {
         errors = true;
      }
      if ( cancel )
      {
         editor_msg( "red", us_tr( "save cancelled" ) );
         break;
      }
   }
   update_enables();
   return !errors;
}

bool US_Hydrodyn_Saxs_Buffer::save_file( QString file, bool &cancel, bool &overwrite_all )
{
   if ( !f_qs.count( file ) )
   {
      editor_msg( "red", QString( us_tr( "Error: no data found for %1" ) ).arg( file ) );
      return false;
   } 

   {
      QDir dir1( lbl_created_dir->text() );
      if ( !dir1.exists() )
      {
         if ( dir1.mkdir( lbl_created_dir->text() ) )
         {
            editor_msg( "black", QString( us_tr( "Created directory %1" ) ).arg( lbl_created_dir->text() ) );
         } else {
            editor_msg( "red", QString( us_tr( "Error: Can not create directory %1 Check permissions." ) ).arg( lbl_created_dir->text() ) );
            return false;
         }
      }
   }         

   if ( !QDir::setCurrent( lbl_created_dir->text() ) )
   {
      editor_msg( "red", QString( us_tr( "Error: can not set directory %1" ) ).arg( lbl_created_dir->text() ) );
      return false;
   }

   QString use_filename;
   if ( f_name.count( file ) )
   {
      use_filename = QFileInfo( f_name[ file ] ).fileName();
   } else {
      use_filename = file + ".dat";
   }

   if ( QFile::exists( use_filename ) )
   {
      use_filename = ((US_Hydrodyn *)us_hydrodyn)->fileNameCheck2( use_filename, cancel, overwrite_all, 0, this );
      raise();
      if ( cancel )
      {
         return false;
      }
   }

   QFile f( use_filename );
   if ( !f.open( QIODevice::WriteOnly ) )
   {
      editor_msg( "red", QString( us_tr( "Error: can not open %1 for writing" ) ).arg( use_filename ) );
      return false;
   }

   QTextStream ts( &f );

   map < QString, double > concs = current_concs();

   QString use_conc;
   if ( concs.count( file ) && concs[ file ] != 0e0 )
   {
      use_conc = QString( " Conc:%1" ).arg( concs[ file ] );
   } else {
      if ( f_conc.count( file ) && f_conc[ file ] != 0e0 ) 
      {
         use_conc = QString( " Conc:%1" ).arg( f_conc[ file ] );
      }
   }

   ts << QString( title + us_tr( " output: %1%2%3%4 Units:1/a%5\n" ) )
      .arg( file )
      .arg( f_psv .count( file ) ? QString( " PSV:%1"  ).arg( f_psv [ file ] ) : QString( "" ) )
      .arg( f_I0se.count( file ) ? QString( " I0se:%1" ).arg( f_I0se[ file ] ) : QString( "" ) )
      .arg( use_conc )
      .arg( f_header.count( file ) ? f_header[ file ] : QString( "" ) )
      ;

   bool use_errors = ( f_errors.count( file ) && 
                       f_errors[ file ].size() > 0 );

   if ( use_errors )
   {
      ts << "q (1/Angstrom)    \tI(q)         \tsd\n";
   } else {
      ts << "q (1/Angstrom)    \tI(q)\n";
   }

   for ( int i = 0; i < (int)f_qs[ file ].size(); i++ )
   {
      if ( use_errors &&
           (int)f_errors[ file ].size() > i )
      {
         ts << QString::asprintf( "%-18s\t%.6e\t%.6e\n",
                                  f_qs_string[ file ][ i ].toLatin1( ).data(),
                                  f_Is       [ file ][ i ],
                                  f_errors   [ file ][ i ] );
      } else {
         ts << QString::asprintf( "%-18s\t%.6e\n",
                                  f_qs_string[ file ][ i ].toLatin1( ).data(),
                                  f_Is       [ file ][ i ] );
      }
   }

   f.close();
   editor_msg( "black", QString( us_tr( "%1 written as %2" ) )
               .arg( file )
               .arg( use_filename ) );
   created_files_not_saved.erase( file );
   f_saved_as[ file ] = QFileInfo( use_filename ).absoluteFilePath();
   created_show_saved( file, f_saved_as[ file ] );
   return true;
}

void US_Hydrodyn_Saxs_Buffer::update_csv_conc()
{
   map < QString, bool > skip;
   if ( !lbl_buffer->text().isEmpty() )
   {
      skip[ lbl_buffer->text() ] = true;
   }
   if ( !lbl_empty->text().isEmpty() )
   {
      skip[ lbl_empty->text() ] = true;
   }

   if ( !csv_conc.data.size() )
   {
      // setup & add all
      csv_conc.name = "Solution Concentrations ";

      csv_conc.header.clear( );
      csv_conc.header_map.clear( );
      csv_conc.data.clear( );
      csv_conc.num_data.clear( );
      csv_conc.prepended_names.clear( );
      
      csv_conc.header.push_back("File");
      csv_conc.header.push_back("Concentration\nmg/ml");
      
      for ( int i = 0; i < lb_files->count(); i++ )
      {
         if ( !skip.count( lb_files->item( i )->text() ) )
         {
            vector < QString > tmp_data;
            tmp_data.push_back( lb_files->item( i )->text() );
            // a new row starts from the concentration in the curve's file header, if it had one
            tmp_data.push_back( ( f_conc.count( tmp_data[ 0 ] ) && f_conc[ tmp_data[ 0 ] ] != 0e0 )
                                ? QString::number( f_conc[ tmp_data[ 0 ] ], 'g', 10 ) : QString( "" ) );
            
            csv_conc.prepended_names.push_back(tmp_data[0]);
            csv_conc.data.push_back(tmp_data);
         }
      }
   } else {
      map < QString, bool > current_files;
      map < QString, bool > csv_files;
      for ( int i = 0; i < lb_files->count(); i++ )
      {
         if ( !skip.count( lb_files->item( i )->text() ) )
         {
            current_files[ lb_files->item( i )->text() ] = true;
         }
      }
      csv new_csv = csv_conc;
      new_csv.data.clear( );
      new_csv.num_data.clear( );
      new_csv.prepended_names.clear( );
      for ( unsigned int i = 0; i < csv_conc.data.size(); i++ )
      {
         csv_files[ csv_conc.data[ i ][ 0 ] ] = true;
         if ( current_files.count( csv_conc.data[ i ][ 0 ] ) )
         {
            new_csv.data.push_back( csv_conc.data[ i ] );
            new_csv.prepended_names.push_back( csv_conc.data[ i ][ 0 ] );
         }
      }
      // add new ones
      for ( int i = 0; i < lb_files->count(); i++ )
      {
         if ( !skip.count( lb_files->item( i )->text() ) &&
              !csv_files.count( lb_files->item( i )->text() ) )
         {
            vector < QString > tmp_data;
            tmp_data.push_back( lb_files->item( i )->text() );
            // a new row starts from the concentration in the curve's file header, if it had one
            tmp_data.push_back( ( f_conc.count( tmp_data[ 0 ] ) && f_conc[ tmp_data[ 0 ] ] != 0e0 )
                                ? QString::number( f_conc[ tmp_data[ 0 ] ], 'g', 10 ) : QString( "" ) );
            
            new_csv.prepended_names.push_back(tmp_data[0]);
            new_csv.data.push_back(tmp_data);
         }
      }
      csv_conc = new_csv;
   }      

   for ( unsigned int i = 0; i < csv_conc.data.size(); i++ )
   {
      vector < double > tmp_num_data;
      for ( unsigned int j = 0; j < csv_conc.data[i].size(); j++ )
      {
         tmp_num_data.push_back(csv_conc.data[i][j].toDouble());
      }
      csv_conc.num_data.push_back(tmp_num_data);
   }
}   

void US_Hydrodyn_Saxs_Buffer::conc()
{
   update_csv_conc();
   if ( conc_widget )
   {
      if ( conc_window->isVisible() )
      {
         conc_window->raise();
      } else {
         conc_window->show();
      }
   } else {
      conc_window = new US_Hydrodyn_Saxs_Buffer_Conc( csv_conc,
                                                      this );
      conc_window->show();
   }
}

void US_Hydrodyn_Saxs_Buffer::psv_i0()
{
   QStringList files = all_selected_files();
   if ( !files.size() )
   {
      return;
   }

   // start from the selection's values when all of its curves share them, else from the defaults
   auto common = [ & ]( map < QString, double > & values, double fallback, bool & mixed )
   {
      mixed = false;
      bool   any = false;
      double v   = 0e0;
      for ( int i = 0; i < (int) files.size(); ++i )
      {
         double this_v = ( values.count( files[ i ] ) && values[ files[ i ] ] > 0e0 ) ? values[ files[ i ] ] : 0e0;
         if ( !any )
         {
            v   = this_v;
            any = true;
         } else if ( this_v != v ) {
            mixed = true;
         }
      }
      return ( mixed || v <= 0e0 ) ? fallback : v;
   };

   bool mixed_psv;
   bool mixed_I0se;
   double psv  = common( f_psv,  ((US_Hydrodyn *)us_hydrodyn)->saxs_options.psv,    mixed_psv  );
   double I0se = common( f_I0se, ((US_Hydrodyn *)us_hydrodyn)->saxs_options.I0_exp, mixed_I0se );

   QDialog dialog( this );
   dialog.setObjectName( "psv_i0_dialog" );
   dialog.setWindowTitle( title + us_tr( ": PSV and I0 standard" ) );
   dialog.setPalette( PALET_FRAME );

   QFont font( USglobal->config_list.fontFamily, USglobal->config_list.fontSize - 1 );

   QLabel * lbl_info = new QLabel( QString( us_tr( "PSV and I0 standard (experimental) for the %1 selected curves." ) )
                                   .arg( files.size() )
                                   + ( mixed_psv || mixed_I0se ?
                                       us_tr( "\nThey have different values now: Ok gives all of them the values below." ) : QString( "" ) ),
                                   &dialog );
   lbl_info->setWordWrap( true );
   lbl_info->setFont( font );
   lbl_info->setPalette( PALET_NORMAL );
   AUTFBACK( lbl_info );

   QLabel * lbl_psv  = new QLabel( us_tr( "PSV [cm^3/g]:" ), &dialog );
   QLabel * lbl_I0se = new QLabel( us_tr( "I0 standard experimental [a.u.]:" ), &dialog );
   for ( QLabel * l : { lbl_psv, lbl_I0se } )
   {
      l->setFont( font );
      l->setPalette( PALET_NORMAL );
      AUTFBACK( l );
   }

   QLineEdit * le_psv  = new QLineEdit( QString( "%1" ).arg( psv ), &dialog );
   QLineEdit * le_I0se = new QLineEdit( QString( "%1" ).arg( I0se ), &dialog );
   le_psv ->setObjectName( "le_psv" );
   le_I0se->setObjectName( "le_I0se" );
   for ( QLineEdit * le : { le_psv, le_I0se } )
   {
      QDoubleValidator * v = new QDoubleValidator( le );
      v->setLocale( QLocale::c() );
      v->setBottom( 0e0 );
      le->setValidator( v );
      le->setFont( font );
      le->setPalette( PALET_NORMAL );
      AUTFBACK( le );
   }

   QPushButton * pb_ok     = new QPushButton( us_tr( "Ok" ), &dialog );
   QPushButton * pb_cancel = new QPushButton( us_tr( "Cancel" ), &dialog );
   QPushButton * pb_save_into_files = new QPushButton( us_tr( "Save into data files" ), &dialog );
   pb_ok->setObjectName( "pb_ok" );
   pb_save_into_files->setObjectName( "pb_save_into_files" );
   pb_save_into_files->setToolTip( us_tr( "Set the values, as Ok does, and also write them into the first line of the data file\n"
                                          "each selected curve was loaded from or saved as, where they are read when the file\n"
                                          "is loaded again. The files are listed before anything is written." ) );
   for ( QPushButton * pb : { pb_ok, pb_cancel, pb_save_into_files } )
   {
      pb->setFont( font );
      pb->setPalette( PALET_PUSHB );
   }
   pb_ok->setDefault( true );
   bool into_files = false;
   connect( pb_ok,     SIGNAL( clicked() ), &dialog, SLOT( accept() ) );
   connect( pb_cancel, SIGNAL( clicked() ), &dialog, SLOT( reject() ) );
   connect( pb_save_into_files, &QPushButton::clicked, &dialog, [ & ]() { into_files = true; dialog.accept(); } );

   // both values must be positive numbers
   auto ok_enable = [ = ]()
   {
      bool ok =
         le_psv ->text().toDouble() > 0e0 && le_psv ->hasAcceptableInput() &&
         le_I0se->text().toDouble() > 0e0 && le_I0se->hasAcceptableInput();
      pb_ok->setEnabled( ok );
      pb_save_into_files->setEnabled( ok );
   };
   connect( le_psv,  &QLineEdit::textChanged, &dialog, ok_enable );
   connect( le_I0se, &QLineEdit::textChanged, &dialog, ok_enable );
   ok_enable();

   QGridLayout * gl = new QGridLayout;
   gl->addWidget( lbl_psv,  0, 0 );
   gl->addWidget( le_psv,   0, 1 );
   gl->addWidget( lbl_I0se, 1, 0 );
   gl->addWidget( le_I0se,  1, 1 );

   QHBoxLayout * hbl = new QHBoxLayout;
   hbl->addWidget( pb_cancel );
   hbl->addWidget( pb_save_into_files );
   hbl->addWidget( pb_ok );

   QVBoxLayout * vbl = new QVBoxLayout( &dialog );
   vbl->addWidget( lbl_info );
   vbl->addLayout( gl );
   vbl->addLayout( hbl );

   if ( dialog.exec() != QDialog::Accepted )
   {
      return;
   }

   QString psv_text  = le_psv ->text().trimmed();
   QString I0se_text = le_I0se->text().trimmed();
   psv  = psv_text .toDouble();
   I0se = I0se_text.toDouble();

   for ( int i = 0; i < (int) files.size(); ++i )
   {
      f_psv [ files[ i ] ] = psv;
      f_I0se[ files[ i ] ] = I0se;
   }
   editor_msg( "dark blue", QString( us_tr( "PSV %1 [cm^3/g] and I0 standard %2 [a.u.] set for %3 curves" ) )
               .arg( psv )
               .arg( I0se )
               .arg( files.size() ) );

   if ( into_files )
   {
      QStringList none;
      QStringList psvs;
      QStringList I0ses;
      for ( int i = 0; i < (int) files.size(); ++i )
      {
         none  << "";
         psvs  << psv_text;
         I0ses << I0se_text;
      }
      save_values_into_files( this, files, none, psvs, I0ses, QStringList() );
   }
}

QString US_Hydrodyn_Saxs_Buffer::values_file( const QString & curve, QString & why )
{
   QString file;
   if ( created_files_not_saved.count( curve ) )
   {
      why = us_tr( "not saved yet (Save writes its values with it)" );
      return "";
   }
   if ( f_saved_as.count( curve ) )
   {
      file = f_saved_as[ curve ];
   } else if ( f_name.count( curve ) ) {
      file = f_name[ curve ];
   } else {
      why = us_tr( "no data file recorded for this curve" );
      return "";
   }
   // the Data Utility reads the values from the first line of .dat files only
   if ( QFileInfo( file ).suffix().toLower() != "dat" )
   {
      why = QString( us_tr( "%1: the values are read from .dat files only" ) ).arg( file );
      return "";
   }
   return file;
}

bool US_Hydrodyn_Saxs_Buffer::save_values_into_files( QWidget           * parent,
                                                      const QStringList & curves,
                                                      const QStringList & concs,
                                                      const QStringList & psvs,
                                                      const QStringList & I0ses,
                                                      QStringList         not_written )
{
   QString wtitle = parent->windowTitle();

   // which file each curve's values go to
   QStringList                    files;
   map < QString, int >           file_row;
   map < QString, QStringList >   file_curves;
   map < QString, bool >          file_conflict;

   for ( int i = 0; i < (int) curves.size(); ++i )
   {
      QString why;
      QString file = values_file( curves[ i ], why );
      if ( file.isEmpty() )
      {
         not_written << curves[ i ] + ": " + why;
         continue;
      }
      file_curves[ file ] << curves[ i ];
      if ( !file_row.count( file ) )
      {
         file_row[ file ] = i;
         files << file;
         continue;
      }
      // the same file for more than one curve: it can only hold one set of values
      int j = file_row[ file ];
      if ( concs[ i ] != concs[ j ] || psvs[ i ] != psvs[ j ] || I0ses[ i ] != I0ses[ j ] )
      {
         file_conflict[ file ] = true;
      }
   }

   for ( auto it = file_conflict.begin(); it != file_conflict.end(); ++it )
   {
      files.removeAll( it->first );
      not_written << file_curves[ it->first ].join( ", " ) + us_tr( ": the same file with different values: " ) + it->first;
   }

   if ( !files.size() )
   {
      QMessageBox::information( parent,
                                wtitle,
                                us_tr( "No data file can be written:\n\n" ) + US_Hydrodyn_Saxs_Conc::list_text( not_written ) );
      return false;
   }

   {
      QString msg =
         QString( us_tr( "The values will be written into the first line of %1 data file%2:\n\n%3\n\n"
                         "No other line is changed.\n" ) )
         .arg( files.size() )
         .arg( files.size() > 1 ? "s" : "" )
         .arg( US_Hydrodyn_Saxs_Conc::list_text( files ) );
      if ( not_written.size() )
      {
         msg += us_tr( "\nNot written:\n" ) + US_Hydrodyn_Saxs_Conc::list_text( not_written ) + "\n";
      }
      msg += us_tr( "\nContinue?" );
      if ( QMessageBox::question( parent,
                                  wtitle,
                                  msg,
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No ) != QMessageBox::Yes )
      {
         return false;
      }
   }

   QStringList written;
   QStringList failed;
   for ( const QString & file : files )
   {
      int     i = file_row[ file ];
      QString error;
      if ( US_Hydrodyn_Saxs_Conc::write_values_into_file( file, concs[ i ], psvs[ i ], I0ses[ i ], error ) )
      {
         written << file;
         QStringList what;
         if ( !concs[ i ].isEmpty() )
         {
            what << QString( us_tr( "concentration %1" ) ).arg( concs[ i ] );
         }
         if ( !psvs[ i ].isEmpty() )
         {
            what << QString( us_tr( "PSV %1" ) ).arg( psvs[ i ] );
         }
         if ( !I0ses[ i ].isEmpty() )
         {
            what << QString( us_tr( "I0 standard %1" ) ).arg( I0ses[ i ] );
         }
         editor_msg( "black", QString( us_tr( "%1 written into %2" ) ).arg( what.join( ", " ) ).arg( file ) );
         // the file's header now has them, as if it had been loaded with them
         for ( const QString & curve : file_curves[ file ] )
         {
            if ( !concs[ i ].isEmpty() )
            {
               f_conc[ curve ] = concs[ i ].toDouble();
            }
         }
      } else {
         failed << file + ": " + error;
         editor_msg( "red", QString( us_tr( "Not written: %1: %2" ) ).arg( file ).arg( error ) );
      }
   }

   QString msg = QString( us_tr( "Values written into %1 data file%2.\n" ) )
      .arg( written.size() )
      .arg( written.size() == 1 ? "" : "s" );
   if ( failed.size() )
   {
      msg += us_tr( "\nFailed:\n" ) + US_Hydrodyn_Saxs_Conc::list_text( failed ) + "\n";
   }
   if ( not_written.size() )
   {
      msg += us_tr( "\nNot written:\n" ) + US_Hydrodyn_Saxs_Conc::list_text( not_written ) + "\n";
   }
   if ( failed.size() )
   {
      QMessageBox::warning( parent, wtitle, msg );
   } else {
      QMessageBox::information( parent, wtitle, msg );
   }
   return true;
}

map < QString, double > US_Hydrodyn_Saxs_Buffer::current_concs( bool quiet )
{
   map < QString, double > concs;
   map < QString, double > concs_in_widget;
   for ( unsigned int i = 0; i < csv_conc.data.size(); i++ )
   {
      if ( csv_conc.data[ i ].size() > 1 )
      {
         concs[ csv_conc.data[ i ][ 0 ] ] =  csv_conc.data[ i ][ 1 ].toDouble();
      }
   }
   if ( conc_widget )
   {
      csv tmp_csv = conc_window->current_csv();
      bool any_different = false;
      for ( unsigned int i = 0; i < tmp_csv.data.size(); i++ )
      {
         if ( tmp_csv.data[ i ].size() > 1 )
         {
            if ( concs.count( tmp_csv.data[ i ][ 0 ] ) &&
                 concs[ tmp_csv.data[ i ][ 0 ] ] != tmp_csv.data[ i ][ 1 ].toDouble() )
            {
               any_different = true;
               break;
            }
         }
      }
      if ( !quiet && any_different )
      {
         QMessageBox::warning( this, 
                               title,
                               us_tr( "There are unsaved updates in the open Solution Concentration window\n"
                                   "This will cause the concentration values used by the current calculation\n"
                                   "to differ from those shown in the Solution Concentration window\n"
                                   "You probably want to save the values in the Solution Concentration window and repeat the computation."
                                   ) );
      }
   }
   return concs;
}

map < QString, double > US_Hydrodyn_Saxs_Buffer::window_concs()
{
   map < QString, double > concs;
   if ( conc_widget )
   {
      csv tmp_csv = conc_window->current_csv();
      for ( unsigned int i = 0; i < tmp_csv.data.size(); i++ )
      {
         if ( tmp_csv.data[ i ].size() > 1 )
         {
            concs[ tmp_csv.data[ i ][ 0 ] ] = tmp_csv.data[ i ][ 1 ].toDouble();
         }
      }
   }
   return concs;
}
   
void US_Hydrodyn_Saxs_Buffer::conc_avg()
{
   // the curves made selected and shown at the end (US_Hydrodyn_Saxs_Buffer_Produced)
   US_Hydrodyn_Saxs_Buffer_Produced produced( this );
   QStringList files;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() && 
           lb_files->item( i )->text() != lbl_buffer->text() &&
           lb_files->item( i )->text() != lbl_empty->text() )
      {
         files << lb_files->item( i )->text();
      }
   }
   conc_avg( files );
}

void US_Hydrodyn_Saxs_Buffer::conc_avg( QStringList files )
{
   // create average of selected
   vector < QString > avg_qs_string;
   vector < double >  avg_qs;
   vector < double >  avg_Is;
   vector < double >  avg_Is2;

   QStringList selected_files;

   unsigned int selected_count = 0;

   update_csv_conc();
   map < QString, double > concs = current_concs();
   map < QString, double > inv_concs;

   for ( map < QString, double >::iterator it = concs.begin();
         it != concs.end();
         it++ )
   {
      if ( it->second != 0e0 )
      {
         inv_concs[ it->first ] = 1e0 / it->second;
      }
   }

   double avg_conc = 0e0;

   vector < double > nIs;

   // double tot_conc;
   // double tot_conc2;

   // copies for potential cropping:

   map < QString, vector < QString > > t_qs_string;
   map < QString, vector < double > >  t_qs;
   map < QString, vector < double > >  t_Is;
   map < QString, vector < double > >  t_errors;

   bool first = true;
   bool crop  = false;
   unsigned int min_q_len = 0;

   bool all_nonzero_errors = true;

   for ( int i = 0; i < (int)files.size(); i++ )
   {
      QString this_file = files[ i ];
      t_qs_string[ this_file ] = f_qs_string[ this_file ];
      t_qs       [ this_file ] = f_qs       [ this_file ];
      t_Is       [ this_file ] = f_Is       [ this_file ];
      if ( f_errors[ this_file ].size() )
      {
         t_errors [ this_file ] = f_errors[ this_file ];
      } else {
         all_nonzero_errors = false;
      }

      if ( first )
      {
         first = false;
         min_q_len = t_qs[ this_file ].size();
      } else {
         if ( min_q_len > t_qs[ this_file ].size() )
         {
            min_q_len = t_qs[ this_file ].size();
            crop = true;
         } else {
            if ( min_q_len != t_qs[ this_file ].size() )
            {
               crop = true;
            }
         }  
      }
   }

   if ( crop )
   {
      editor_msg( "dark red", QString( us_tr( "Notice: averaging requires cropping to %1 points" ) ).arg( min_q_len ) );
      for ( map < QString, vector < double > >::iterator it = t_qs.begin();
            it != t_qs.end();
            it++ )
      {
         t_qs_string[ it->first ].resize( min_q_len );
         t_qs       [ it->first ].resize( min_q_len );
         t_Is       [ it->first ].resize( min_q_len );
         if ( t_errors[ it->first ].size() )
         {
            t_errors   [ it->first ].resize( min_q_len );
         }
      }
   }

   if ( all_nonzero_errors )
   {
      for ( map < QString, vector < double > >::iterator it = t_qs.begin();
            it != t_qs.end();
            it++ )
      {
         if ( t_errors[ it->first ].size() )
         {
            if ( all_nonzero_errors &&
                 !is_nonzero_vector ( t_errors[ it->first ] ) )
            {
               all_nonzero_errors = false;
               break;
            }
         } else {
            all_nonzero_errors = false;
            break;
         }
      }      
   }

   first = true;

   vector < double > sum_weight;
   vector < double > sum_weight2;

   if ( all_nonzero_errors )
   {
      editor_msg( "black" ,
                  us_tr( "Notice: using standard deviation in mean calculation" ) );
   } else {
      editor_msg( "black" ,
                  us_tr( "Notice: NOT using standard deviation in mean calculation, since some sd's were zero or missing" ) );
   }

   for ( int i = 0; i < (int)files.size(); i++ )
   {
      QString this_file = files[ i ];

      selected_count++;
      selected_files << this_file;

      if ( all_nonzero_errors )
      {
         for ( int j = 0; j < (int)t_Is[ this_file ].size(); j++ )
         {
            t_Is[ this_file ][ j ] /= t_errors[ this_file ][ j ] * t_errors[ this_file ][ j ];
         }
      }         

      if ( !inv_concs.count( this_file ) )
      {
         editor_msg( "red", QString( us_tr( "Error: found zero or no concentration for %1" ) ).arg( this_file ) );
         return;
      }
      // with sd, each normalized curve I / c is weighted by 1 / its own variance, c^2 / sd^2
      double conc_i = 1e0 / inv_concs[ this_file ];
      double nscale = all_nonzero_errors ? conc_i : inv_concs[ this_file ];
      if ( first )
      {
         first = false;
         // tot_conc  = inv_concs[ this_file ];
         // tot_conc2 = tot_conc * tot_conc;
         avg_qs_string = t_qs_string[ this_file ];
         avg_qs        = t_qs       [ this_file ];
         nIs           = t_Is       [ this_file ];
         sum_weight    .resize( avg_qs.size() );
         sum_weight2   .resize( avg_qs.size() );
         for ( int j = 0; j < (int)nIs.size(); j++ )
         {
            nIs[ j ] *= nscale;
         }
         
         avg_Is        = nIs;
         avg_Is2       .resize( nIs.size() );
         for ( int j = 0; j < (int)nIs.size(); j++ )
         {
            double weight    = all_nonzero_errors ? conc_i * conc_i / ( t_errors[ this_file ][ j ] * t_errors[ this_file ][ j ] ) : 1e0;
            sum_weight[ j ]  = weight;
            sum_weight2[ j ] = weight * weight;
            avg_Is2[ j ] = nIs[ j ] * nIs[ j ];
         }
         avg_conc = 
            concs.count( this_file ) ?
            concs[ this_file ] :
            0e0;
      } else {
         if ( avg_qs.size() != t_qs[ this_file ].size() )
         {
            editor_msg( "red", us_tr( "Error: incompatible grids, the files selected do not have the same number of points" ) );
            return;
         }
         // tot_conc  += inv_concs[ this_file ];
         // tot_conc2 += inv_concs[ this_file ] * inv_concs[ this_file ];
         nIs       = t_Is     [ this_file ];
         for ( int j = 0; j < (int)nIs.size(); j++ )
         {
            if ( fabs( avg_qs[ j ] - t_qs[ this_file ][ j ] ) > Q_VAL_TOL )
            {
               cout << QString( "val1 %1 val2 %2 fabs diff %3\n" ).arg( avg_qs[ j ] ).arg(  t_qs[ this_file ][ j ]  ).arg(fabs( avg_qs[ j ] - t_qs[ this_file ][ j ] ) );
               editor_msg( "red", us_tr( "Error: incompatible grids, the q values differ between selected files" ) );
               return;
            }
            nIs[ j ] *= nscale;
            avg_Is [ j ] += nIs[ j ];
            double weight    = all_nonzero_errors ? conc_i * conc_i / ( t_errors[ this_file ][ j ] * t_errors[ this_file ][ j ] ) : 1e0;
            sum_weight[ j ]  += weight;
            sum_weight2[ j ] += weight * weight;
            avg_Is2[ j ] += nIs[ j ] * nIs[ j ];
         }
         avg_conc +=
            concs.count( this_file ) ?
            concs[ this_file ] :
            0e0;
      }            
   }

   if ( selected_count < 2 )
   {
      editor_msg( "red", us_tr( "Error: not at least 2 files selected so there is nothing to average" ) );
      return;
   }      

   vector < double > avg_sd( avg_qs.size() );

   avg_conc /= files.size();

   // the sd of the mean of the normalized curves, as in avg(): propagated from their own sd (counting a shared
   // buffer and blank once) or from their scatter, with spikes left out if asked; without sd on every curve,
   // from their scatter, sample sd / sqrt( n ); then times the mean concentration
   bool               use_shared  = all_nonzero_errors && shared_usable( files, avg_qs.size() );
   double             chi2        = 0e0;
   int                chi2_dof    = 0;
   unsigned int       chi2_points = 0;
   vector < double >  y    ( files.size() );
   vector < double >  w    ( files.size() );
   vector < double >  own  ( files.size() );
   vector < double >  scale( files.size() );
   vector < bool >    kept;
   vector < int >     n_out( files.size(), 0 );
   int                total_out   = 0;
   for ( int j = 0; j < (int)files.size(); j++ )
   {
      scale[ j ] = inv_concs[ files[ j ] ];
   }
   if ( avg_spikes && !all_nonzero_errors )
   {
      editor_msg( "dark red", us_tr( "Notice: spikes are looked for only when every curve has sd" ) );
   }

   for ( int i = 0; i < (int)avg_qs.size(); i++ )
   {
      avg_Is[ i ] /= sum_weight[ i ];

      if ( all_nonzero_errors )
      {
         for ( int j = 0; j < (int)files.size(); j++ )
         {
            QString this_file = files[ j ];
            double  var       = t_errors[ this_file ][ i ] * t_errors[ this_file ][ i ];
            y  [ j ] = var * t_Is[ this_file ][ i ] * scale[ j ];
            w  [ j ] = 1e0 / ( scale[ j ] * scale[ j ] * var );
            own[ j ] = scale[ j ] * scale[ j ] * ( use_shared ? shared_own_var[ this_file ][ i ] : var );
         }
         double mean, sd, c2;
         int    dof;
         avg_point( files, i, y, w, own, scale, use_shared, mean, sd, c2, dof, kept );
         avg_Is[ i ] = mean;
         avg_sd[ i ] = avg_conc * sd;
         if ( dof > 0 )
         {
            chi2     += c2;
            chi2_dof += dof;
            chi2_points++;
         }
         for ( int j = 0; j < (int)files.size(); j++ )
         {
            if ( !kept[ j ] )
            {
               n_out[ j ]++;
               total_out++;
            }
         }
      } else {
         double sum = 0e0;
         for ( int j = 0; j < (int)files.size(); j++ )
         {
            double dev = t_Is[ files[ j ] ][ i ] * scale[ j ] - avg_Is[ i ];
            sum += dev * dev;
         }
         avg_sd[ i ] = avg_conc * sqrt( sum / ( ( (double) files.size() - 1e0 ) * (double) files.size() ) );
      }

      avg_Is[ i ] *= avg_conc;
   }
   if ( chi2_points )
   {
      editor_msg( "black",
                  QString( us_tr( "Concentration normalized average: reduced chi^2 of the %1 normalized curves about their mean"
                                  " %2 over %3 points (about 1 when they agree within their sd)" ) )
                  .arg( files.size() )
                  .arg( chi2 / chi2_dof, 0, 'g', 4 )
                  .arg( chi2_points ) );
   }
   if ( total_out )
   {
      editor_msg( "dark red", us_tr( "Concentration normalized average: " ) + spikes_note( files, n_out, total_out ) );
   }
   // the header says which sd the average has; the name's code too (see avg())
   bool sd_propagated = all_nonzero_errors && !avg_sd_scatter;
   QString sd_note =
      all_nonzero_errors ?
      QString( ", weighted by 1/sd^2 of the normalized curves" ) +
      ( sd_propagated ? QString( ", sd of the mean propagated from their sd" ) : QString( ", sd of the mean from their scatter" ) ) +
      ( total_out ? QString( ", %1 point%2 left out as spikes (more than %3 sd from the other curves): %4" )
        .arg( total_out ).arg( total_out == 1 ? "" : "s" ).arg( avg_spike_sd ).arg( spikes_list( files, n_out ) ) : QString( "" ) ) :
      QString( ", sd of the mean from their scatter" );
   QString code   = QString( "cnavg" ) + ( sd_propagated ? "p" : "s" ) + ( total_out ? "d" : "" );
   QString frames = frame_list( selected_files );
   // determine name
   // find common header & tail substrings

   QString head = qstring_common_head( selected_files, true );
   QString tail = qstring_common_tail( selected_files, true );

   unsigned int ext = 0;

   if ( !head.isEmpty() &&
        !head.contains( QRegularExpression( QStringLiteral( "_$" ) ) ) )
   {
      head += "_";
   }
   if ( !tail.isEmpty() &&
        !tail.contains( QRegularExpression( QStringLiteral( "^_" ) ) ) )
   {
      tail = "_" + tail;
   }

   QString range = frame_range( selected_files );
   if ( !range.isEmpty() )
   {
      tail = "_" + range + tail;
   }

   QString avg_name = head + code + tail;

   map < QString, bool > current_files;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      current_files[ lb_files->item( i )->text() ] = true;
   }

   while ( current_files.count( avg_name ) )
   {
      avg_name = head + QString( "%1-%2" ).arg( code ).arg( ++ext ) + tail;
   }

   lb_created_files->addItem( avg_name );
   lb_created_files->scrollToItem( lb_created_files->item( lb_created_files->count() - 1 ) );
   lb_files->addItem( avg_name );
   lb_files->scrollToItem( lb_files->item( lb_files->count() - 1 ) );
   created_files_not_saved[ avg_name ] = true;
   
   f_pos       [ avg_name ] = f_qs.size();
   f_qs_string [ avg_name ] = avg_qs_string;
   f_qs        [ avg_name ] = avg_qs;
   f_Is        [ avg_name ] = avg_Is;
   f_errors    [ avg_name ] = avg_sd;
   {
      QStringList used_concs;
      for ( int i = 0; i < (int) selected_files.size(); i++ )
      {
         used_concs << QString( "%1" ).arg( concs.count( selected_files[ i ] ) ? concs[ selected_files[ i ] ] : 0e0 );
      }
      f_header [ avg_name ] = QString( " Concentration normalized average of %1 files%2%3%4%5,"
                                       " each divided by its concentration (%6 mg/ml), then multiplied by their mean %7 mg/ml" )
         .arg( selected_files.size() )
         .arg( frames.isEmpty() ? QString( "" ) : QString( " (frames %1)" ).arg( frames ) )
         .arg( sd_note )
         .arg( crop ? QString( ", cropped to %1 points" ).arg( min_q_len ) : QString( "" ) )
         .arg( frames.isEmpty() ? ": " + selected_files.join( "," ) : QString( "" ) )
         .arg( used_concs.join( "," ) )
         .arg( avg_conc );
   }
   mean_psv_I0se( avg_name, selected_files );
   
   // we could check if it has changed and then delete
   // if ( plot_dist_zoomer )
   // {
   // delete plot_dist_zoomer;
   // plot_dist_zoomer = (ScrollZoomer *) 0;
   // }
   update_csv_conc();
   // cout << QString( "trying to set csv_conc to conc %1 for %2\n" ).arg( avg_conc ).arg( avg_name );
   for ( unsigned int i = 0; i < csv_conc.data.size(); i++ )
   {
      if ( csv_conc.data[ i ].size() > 1 &&
           csv_conc.data[ i ][ 0 ] == avg_name )
      {
         csv_conc.data[ i ][ 1 ] = QString( "%1" ).arg( avg_conc );
         // cout << QString( "Found & set csv_conc to conc %1 for %2\n" ).arg( avg_conc ).arg( avg_name );
      }
   }

   if ( conc_widget )
   {
      conc_window->refresh( csv_conc );
   }
   update_enables();
}

bool US_Hydrodyn_Saxs_Buffer::all_selected_have_nonzero_conc( unsigned int min_selected )
{
   map < QString, double > concs = current_concs( true );
   map < QString, double > nonzero_concs;

   for ( map < QString, double >::iterator it = concs.begin();
         it != concs.end();
         it++ )
   {
      if ( it->second != 0e0 )
      {
         nonzero_concs[ it->first ] = it->second;
      }
   }

   unsigned int selected_count = 0;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected()  && 
           lb_files->item( i )->text() != lbl_buffer->text() &&
           lb_files->item( i )->text() != lbl_empty->text() )
      {
         selected_count++;
         if ( !nonzero_concs.count( lb_files->item( i )->text() ) )
         {
            return false;
         }
      }
   }

   return selected_count >= min_selected;
}

void US_Hydrodyn_Saxs_Buffer::delete_zoomer_if_ranges_changed()
{
}

void US_Hydrodyn_Saxs_Buffer::select_produced( int before )
{
   if ( before < 0 || before >= lb_files->count() )
   {
      return;
   }
   disable_updates = true;
   lb_files->clearSelection();
   lb_files->setCurrentItem( lb_files->item( before ), QItemSelectionModel::NoUpdate );
   for ( int i = before; i < lb_files->count(); i++ )
   {
      lb_files->item( i )->setSelected( true );
   }
   lb_files->scrollToItem( lb_files->item( before ) );
   disable_updates = false;
   plot_files();
   rescale();
}

US_Hydrodyn_Saxs_Buffer_Produced::US_Hydrodyn_Saxs_Buffer_Produced( US_Hydrodyn_Saxs_Buffer * buffer, bool active )
{
   this->buffer = buffer;
   before       = active && buffer ? buffer->lb_files->count() : -1;
}

US_Hydrodyn_Saxs_Buffer_Produced::~US_Hydrodyn_Saxs_Buffer_Produced()
{
   if ( before >= 0 )
   {
      buffer->select_produced( before );
   }
}

void US_Hydrodyn_Saxs_Buffer::show_created()
{
   map < QString, bool > created_selected;

   for ( int i = 0; i < lb_created_files->count(); i++ )
   {
      if ( lb_created_files->item( i )->isSelected() )
      {
         created_selected[ lb_created_files->item( i )->text() ] = true;
      }
   }

   disable_updates = true;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( !lb_files->item( i )->isSelected() && 
           created_selected.count( lb_files->item( i )->text() ) )
      {
         lb_files->item( i)->setSelected( true );
      }
   }
   disable_updates = false;
   plot_files();
   update_enables();
      
}

void US_Hydrodyn_Saxs_Buffer::show_only_created()
{
   disable_updates = true;
   lb_files->clearSelection();
   show_created();
}


QString US_Hydrodyn_Saxs_Buffer::vector_double_to_csv( vector < double > vd )
{
   QString result;
   for ( unsigned int i = 0; i < vd.size(); i++ )
   {
      result += QString("%1,").arg(vd[i]);
   }
   return result;
}

void US_Hydrodyn_Saxs_Buffer::rescale()
{
   //bool any_selected = false;
   double minx = 0e0;
   double maxx = 1e0;
   double miny = 0e0;
   double maxy = 1e0;

   double file_minx;
   double file_maxx;
   double file_miny;
   double file_maxy;
   
   bool first = true;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         //any_selected = true;
         if ( get_min_max( lb_files->item( i )->text(), file_minx, file_maxx, file_miny, file_maxy ) )
         {
            if ( first )
            {
               minx = file_minx;
               maxx = file_maxx;
               miny = file_miny;
               maxy = file_maxy;
               first = false;
            } else {
               if ( file_minx < minx )
               {
                  minx = file_minx;
               }
               if ( file_maxx > maxx )
               {
                  maxx = file_maxx;
               }
               if ( file_miny < miny )
               {
                  miny = file_miny;
               }
               if ( file_maxy > maxy )
               {
                  maxy = file_maxy;
               }
            }
         }
      }
   }
   
   if ( plot_dist_zoomer )
   {
      plot_dist_zoomer->zoom ( 0 );
      delete plot_dist_zoomer;
   }

   plot_dist->setAxisScale( QwtPlot::xBottom, minx, maxx );
   plot_dist->setAxisScale( QwtPlot::yLeft  , miny * 0.9e0 , maxy * 1.1e0 );
   plot_dist_zoomer = new ScrollZoomer(plot_dist->canvas());
   plot_dist_zoomer->setRubberBandPen(QPen(Qt::yellow, 0, Qt::DotLine));
   plot_dist_zoomer->setTrackerPen(QPen(Qt::red));
#if QT_VERSION < 0x040000
   plot_dist_zoomer->setCursorLabelPen(QPen(Qt::yellow));
#endif
   connect( plot_dist_zoomer, SIGNAL( zoomed( const QRectF & ) ), SLOT( plot_zoomed( const QRectF & ) ) );
   
   legend_set();
   plot_dist->replot();
   update_enables();
}

bool US_Hydrodyn_Saxs_Buffer::adjacent_ok( QString name )
{
   if ( name.contains( "_bsub_a" ) ||
        name.contains( QRegularExpression( QStringLiteral( "\\d+$" ) ) ) )
   {

      return true;
   }
   return false;
}

void US_Hydrodyn_Saxs_Buffer::adjacent_created()
{
   QString match_name;
   int     match_pos = 0;
   QStringList turn_on;

   disable_all();

   for ( int i = 0; i < lb_created_files->count(); i++ )
   {
      if ( lb_created_files->item( i )->isSelected() )
      {
         match_name = lb_created_files->item( i )->text();
         turn_on << match_name;
         match_pos = i;
         break;
      }
   }

   QRegularExpression rx;

   bool found = false;
   // if we have bsub
   if ( match_name.contains( "_bsub_a" ) )
   {
      found = true;
      rx.setPattern(
                    QString( "^%1" )
                    .arg( match_name )
                    .replace( QRegularExpression( QStringLiteral( "_bsub_a.*$" ) ), "" )
                    .replace( QRegularExpression( QStringLiteral( "\\d+$" ) ), "\\d+" )
                    + 
                    QString( "%1$" )
                    .arg( match_name )
                    .replace( QRegularExpression( QStringLiteral( "^.*_bsub" ) ), "_bsub" ) 
                    );
   }

   if ( !found && match_name.contains( QRegularExpression( QStringLiteral( "_cn\\d+.*$" ) ) ) )
   {
      found = true;
      rx.setPattern(
                    QString( "^%1" )
                    .arg( match_name )
                    .replace( QRegularExpression( QStringLiteral( "_cn\\d+.*$" ) ), "" )
                    );
   }

   if ( !found && match_name.contains( QRegularExpression( QStringLiteral( "\\d+$" ) ) ) )
   {
      found = true;
      rx.setPattern(
                    QString( "^%1" )
                    .arg( match_name )
                    .replace( QRegularExpression( QStringLiteral( "\\d+$" ) ), "" ) 
                    );
   }

   cout << "rx: " << rx.pattern() << endl;

   unsigned int newly_set = 0;

   if ( found )
   {
      disable_updates = true;
      
      for ( int i = match_pos - 1; i >= 0; i-- )
      {
         if ( lb_created_files->item( i )->text().contains( rx ) )
         {
            if ( !lb_created_files->item( i )->isSelected() )
            {
               lb_created_files->item( i)->setSelected( true );
               newly_set++;
            }
         }
      }
      
      for ( int i = match_pos + 1; i < lb_created_files->count(); i++ )
      {
         if ( lb_created_files->item( i )->text().contains( rx ) )
         {
            if ( !lb_created_files->item( i )->isSelected() )
            {
               lb_created_files->item( i)->setSelected( true );
               newly_set++;
            }
         }
      }

      if ( !newly_set )
      {
         adjacent_select( lb_created_files, match_name );
         return;
      }
      disable_updates = false;
      update_files();
   } else {
      adjacent_select( lb_files, match_name );
      return;
   }      

   update_enables();
}

bool US_Hydrodyn_Saxs_Buffer::adjacent_select( QListWidget *lb, QString match )
{
   bool ok;
   static QString last_match;
   if ( match.isEmpty() )
   {
      match = last_match;
   }

   match = US_Static::getText(
                                 windowTitle() + us_tr( ": Select by pattern" ), 
                                 us_tr( "Regular expression search\n"
                                     "\n"
                                     "Special matches:\n"
                                     " ^ beginning of a line\n"
                                     " $ end of a line\n"
                                     " \\d any digit\n"
                                     " \\d+ one or more digits\n"
                                     " \\d* zero or more digits\n"
                                     " \\d? zero or one digit\n"
                                     " \\d{3} exactly 3 digits\n"
                                     " \\d{1,5} one true five digits\n"
                                     " \\D any non digit\n"
                                     " \\s whitespace\n"
                                     " \\S non-whitespace\n"
                                     " [X-Z] a range of characters\n"
                                     " () group\n"
                                     "e.g.:\n"
                                     " ^([A-B]\\d){2} would match anything that started with A or B followed by a digit twice,\n"
                                     " i.e. A1B2 would match\n\n"
                                     "Enter regular expression pattern:\n"                                     
                                     ), 
                                 QLineEdit::Normal,
                                 match, 
                                 &ok, 
                                 this 
                                 );
   if ( !ok )
   {
      update_enables();
      return false;
   }

   disable_updates = true;

   last_match = match;
      
   QRegularExpression rx( match );
   bool any_set = false;

   for ( int i = 0; i < lb->count(); i++ )
   {
      if ( lb->item( i )->text().contains( rx ) )
      {
         if ( !lb->item( i )->isSelected() )
         {
            lb->item( i)->setSelected( true );
            any_set = true;
         }
      }
   }
   disable_updates = false;
   update_files();
   update_enables();
   return any_set;
}

void US_Hydrodyn_Saxs_Buffer::join()
{
   vector < QString > selected;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         selected.push_back( lb_files->item( i )->text() );
      }
   }

   if ( selected.size() != 2 )
   {
      return;
   }

   // swap if 1 ends last
   if ( f_qs[ selected[ 0 ] ].back() > f_qs[ selected[ 1 ] ].back() )
   {
      QString tmp   = selected[ 0 ];
      selected[ 0 ] = selected[ 1 ];
      selected[ 1 ] = tmp;
   }

   // find q intersection

   double q0_min = f_qs[ selected[ 0 ] ][ 0 ];
   double q0_max = f_qs[ selected[ 0 ] ].back();

   double q1_min = f_qs[ selected[ 1 ] ][ 0 ];
   double q1_max = f_qs[ selected[ 1 ] ].back();

   double q_max_min = q0_min < q1_min ? q1_min : q0_min;
   double q_min_max = q0_max < q1_max ? q0_max : q1_max;

   double q_join;

   // do we have overlap?
   if ( q_max_min < q_min_max )
   {
      // ask for overlap point
      bool ok;
      double res = US_Static::getDouble(
                                           title + us_tr( ": Join" ),
                                           QString( us_tr( "The curves %1 and %2\n"
                                                        "have an overlap q-range of %3 to %4.\n"
                                                        "Enter the join q-value:" ) )
                                           .arg( selected[ 0 ] )
                                           .arg( selected[ 1 ] )
                                           .arg( q_max_min )
                                           .arg( q_min_max )
                                           ,
                                           q_max_min,
                                           q_max_min,
                                           q_min_max,
                                           4,
                                           &ok,
                                           this
                                           );
      if ( ok ) {
         // user entered something and pressed OK
         q_join = res;
      } else {
         // user pressed Cancel
         return;
      }
   } else {
      q_join = q0_max;
   }

   double avg_conc = 0e0;
   double avg_psv  = 0e0;
   double avg_I0se = 0e0;

   // join them
   vector < QString > q_string;
   vector < double >  q;
   vector < double >  I;
   vector < double >  e;

   bool use_errors = f_errors[ selected[ 0 ] ].size() && f_errors[ selected[ 1 ] ].size();
   bool error_warn = !use_errors && ( f_errors[ selected[ 0 ] ].size() || f_errors[ selected[ 1 ] ].size() );
   if ( error_warn )
   {
      editor_msg( "dark red",
                  QString( us_tr( "Warning: no errors will be stored because %1 does not contain any error information" ) )
                  .arg( f_errors[ selected[ 0 ] ].size() ? selected[ 1 ] : selected[ 0 ] ) );
   }

   for ( unsigned int i = 0; i < f_qs[ selected[ 0 ] ].size(); i++ )
   {
      if ( f_qs[ selected[ 0 ] ][ i ] <= q_join )
      {
         q_string.push_back( f_qs_string[ selected[ 0 ] ][ i ] );
         q       .push_back( f_qs       [ selected[ 0 ] ][ i ] );
         I       .push_back( f_Is       [ selected[ 0 ] ][ i ] );
         if ( use_errors )
         {
            e       .push_back( f_errors   [ selected[ 0 ] ][ i ] );
         }
      }
   }

   for ( unsigned int i = 0; i < f_qs[ selected[ 1 ] ].size(); i++ )
   {
      if ( f_qs[ selected[ 1 ] ][ i ] > q_join )
      {
         q_string.push_back( f_qs_string[ selected[ 1 ] ][ i ] );
         q       .push_back( f_qs       [ selected[ 1 ] ][ i ] );
         I       .push_back( f_Is       [ selected[ 1 ] ][ i ] );
         if ( use_errors )
         {
            e       .push_back( f_errors   [ selected[ 1 ] ][ i ] );
         }
      }
   }

   map < QString, double > concs = current_concs( true );

   avg_conc = concs.count( selected[ 0 ] ) ? concs[ selected[ 0 ] ] : 0e0;
   avg_conc += concs.count( selected[ 1 ] ) ? concs[ selected[ 1 ] ] : 0e0;
   avg_conc /= 2e0;

   avg_psv = f_psv.count( selected[ 0 ] ) ? f_psv[ selected[ 0 ] ] : 0e0;
   avg_psv += f_psv.count( selected[ 1 ] ) ? f_psv[ selected[ 1 ] ] : 0e0;
   avg_psv /= 2e0;

   avg_I0se = f_I0se.count( selected[ 0 ] ) ? f_I0se[ selected[ 0 ] ] : 0e0;
   avg_I0se += f_I0se.count( selected[ 1 ] ) ? f_I0se[ selected[ 1 ] ] : 0e0;
   avg_I0se /= 2e0;

   QString basename = 
      QString( "%1-%2-join%3" )
      .arg( selected[ 0 ] )
      .arg( selected[ 1 ] )
      .arg( QString( "%1" ).arg( q_join ).replace( "." , "_" ) );

   QString use_basename = basename;

   unsigned int ext = 0;
   
   while ( f_qs.count( use_basename ) )
   {
      use_basename = QString( "%1-%2" ).arg( basename ).arg( ++ext );
   }

   lb_created_files->addItem( use_basename );
   lb_created_files->scrollToItem( lb_created_files->item( lb_created_files->count() - 1 ) );
   lb_files->addItem( use_basename );
   lb_files->scrollToItem( lb_files->item( lb_files->count() - 1 ) );

   created_files_not_saved[ use_basename ] = true;
   
   f_pos       [ use_basename ] = f_qs.size();
   f_qs_string [ use_basename ] = q_string;
   f_qs        [ use_basename ] = q;
   f_Is        [ use_basename ] = I;
   if ( use_errors )
   {
      f_errors    [ use_basename ] = e;
   }
   f_header    [ use_basename ] = QString( " Joined: %1 up to q %2, %3 above" )
      .arg( selected[ 0 ] )
      .arg( q_join )
      .arg( selected[ 1 ] );
   if ( avg_conc )
   {
      f_conc      [ use_basename ] = avg_conc;
   }
   if ( avg_psv )
   {
      f_psv       [ use_basename ] = avg_psv;
   }
   if ( avg_I0se )
   {
      f_I0se      [ use_basename ] = avg_I0se;
   }

   lb_files        ->clearSelection();
   lb_created_files->item( lb_created_files->count() - 1)->setSelected( true );
   show_created();

   editor_msg( "black", 
               QString( us_tr( "Created %1 as join of %2 and %3 at q %4" ) )
               .arg( use_basename )
               .arg( selected[ 0 ] )
               .arg( selected[ 1 ] )
               .arg( q_join ) );
}

// Err: the sd of a plotted curve as bars, one interval curve per curve (cheap with many curves), not listed in the
// legend; on a log intensity axis only the bars that stay positive, as in HPLC/KIN
void US_Hydrodyn_Saxs_Buffer::plot_eb( const QString & file )
{
   if ( !cb_eb->isChecked() ||
        !f_errors.count( file ) ||
        f_errors[ file ].size() != f_qs[ file ].size() ||
        f_Is[ file ].size() != f_qs[ file ].size() )
   {
      return;
   }
   QVector < QwtIntervalSample > bars;
   for ( int i = 0; i < (int) f_qs[ file ].size(); i++ )
   {
      double I = f_Is    [ file ][ i ];
      double e = f_errors[ file ][ i ];
      if ( !( e > 0e0 ) || ( axis_y_log && !( I - e > 0e0 ) ) )
      {
         continue;
      }
      bars.push_back( QwtIntervalSample( f_qs[ file ][ i ], I - e, I + e ) );
   }
   if ( !bars.size() )
   {
      return;
   }
   QColor color = plot_colors[ f_pos[ file ] % plot_colors.size() ];
   QwtPlotIntervalCurve * eb = new QwtPlotIntervalCurve( UPU_EB_PREFIX + file );
   eb->setStyle( QwtPlotIntervalCurve::NoCurve );
   QwtIntervalSymbol * symbol = new QwtIntervalSymbol( QwtIntervalSymbol::Bar );
   symbol->setWidth( 0 );
   symbol->setPen( QPen( color, 1, Qt::SolidLine ) );
   eb->setSymbol( symbol );
   eb->setSamples( bars );
   eb->setItemAttribute( QwtPlotItem::Legend, false );
   eb->attach( plot_dist );
}

void US_Hydrodyn_Saxs_Buffer::set_eb()
{
   plot_files();
}

// Width: the plotted lines one pixel wider, back to 1 after 5
void US_Hydrodyn_Saxs_Buffer::set_width()
{
   pen_width++;
   if ( pen_width > 5 )
   {
      pen_width = 1;
   }
   plot_files();
}

// SEC-SAXS buffer frames: I(t) of the selected curves and the choice of stable buffer frames
void US_Hydrodyn_Saxs_Buffer::frames()
{
   QStringList files;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() &&
           f_qs.count( lb_files->item( i )->text() ) &&
           f_qs[ lb_files->item( i )->text() ].size() )
      {
         files << lb_files->item( i )->text();
      }
   }
   if ( files.size() < 3 )
   {
      editor_msg( "red", us_tr( "Buffer frames: select at least 3 frames" ) );
      return;
   }
   US_Hydrodyn_Saxs_Buffer_Frames * w = new US_Hydrodyn_Saxs_Buffer_Frames( this, files, this );
   w->show();
}

void US_Hydrodyn_Saxs_Buffer::to_saxs()
{
   // copy selected to saxs window
   if ( !activate_saxs_window() )
   {
      return;
   }

   update_csv_conc();
   map < QString, double > concs = current_concs();

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         QString this_file = lb_files->item( i )->text();
         if ( f_qs.count( this_file ) &&
              f_Is.count( this_file ) )
         {
            if ( f_errors.count( this_file ) &&
                 f_errors[ this_file ].size() )
            {
               saxs_window->plot_one_iqq( f_qs    [ this_file ],
                                          f_Is    [ this_file ],
                                          f_errors[ this_file ],
                                          this_file );
            } else {
               saxs_window->plot_one_iqq( f_qs    [ this_file ],
                                          f_Is    [ this_file ],
                                          this_file );
            }

            if ( f_header.count( this_file ) )
            {
               saxs_window->keep_scaling( saxs_window->qsl_plotted_iq_names.back(), US_Hydrodyn_Saxs::scaling_in_header( f_header[ this_file ] ) );
            }

            // the curve's PSV and I0se, else the defaults
            saxs_window->update_conc_csv(
                                         saxs_window->qsl_plotted_iq_names.back(),
                                         ( concs.count( this_file ) && concs[ this_file ] != 0e0 ) ? concs[ this_file ] : ((US_Hydrodyn *)us_hydrodyn)->saxs_options.conc,
                                         ( f_psv.count( this_file ) && f_psv[ this_file ] > 0e0 ) ? f_psv[ this_file ] : ((US_Hydrodyn *)us_hydrodyn)->saxs_options.psv,
                                         ( f_I0se.count( this_file ) && f_I0se[ this_file ] > 0e0 ) ? f_I0se[ this_file ] : ((US_Hydrodyn *)us_hydrodyn)->saxs_options.I0_exp
                                         );
            

         } else {
            editor_msg( "red", QString( us_tr( "Internal error: requested %1, but not found in data" ) ).arg( this_file ) );
         }
      }
   }
   // the curves are plotted as plain lines: redraw the error bars Err asks for
   if ( saxs_window->cb_eb->isChecked() )
   {
      saxs_window->set_eb();
   }
   saxs_window->rescale_plot();
}

void US_Hydrodyn_Saxs_Buffer::plot_zoomed( const QRectF & /* rect */ )
{
   //   cout << QString( "zoomed: %1 %2 %3 %4\n" )
   // .arg( rect.x1() )
   // .arg( rect.x2() )
   // .arg( rect.y1() )
   // .arg( rect.y2() );
   update_enables();
}


void US_Hydrodyn_Saxs_Buffer::zoom_info()
{
   if ( plot_dist_zoomer )
   {
#if QT_VERSION < 0x040000
      cout << QString( "zoomrect: %1 %2 %3 %4\n" )
         .arg( plot_dist_zoomer->zoomRect().x1() )
         .arg( plot_dist_zoomer->zoomRect().x2() )
         .arg( plot_dist_zoomer->zoomRect().y1() )
         .arg( plot_dist_zoomer->zoomRect().y2() );
      cout << QString( "zoombase: %1 %2 %3 %4\n" )
         .arg( plot_dist_zoomer->zoomBase().x1() )
         .arg( plot_dist_zoomer->zoomBase().x2() )
         .arg( plot_dist_zoomer->zoomBase().y1() )
         .arg( plot_dist_zoomer->zoomBase().y2() );
#else
      cout << QString( "zoomrect: %1 %2 %3 %4\n" )
         .arg( plot_dist_zoomer->zoomRect().left() )
         .arg( plot_dist_zoomer->zoomRect().right() )
         .arg( plot_dist_zoomer->zoomRect().top() )
         .arg( plot_dist_zoomer->zoomRect().bottom() );
      cout << QString( "zoombase: %1 %2 %3 %4\n" )
         .arg( plot_dist_zoomer->zoomBase().left() )
         .arg( plot_dist_zoomer->zoomBase().right() )
         .arg( plot_dist_zoomer->zoomBase().top() )
         .arg( plot_dist_zoomer->zoomBase().bottom() );
#endif
   } else {
      cout << "no current zoomer\n";
   }
}

void US_Hydrodyn_Saxs_Buffer::plot_mouse( const QMouseEvent & /* me */ )
{
   // cout << "mouse event\n";
   // zoom_info();
   if ( plot_dist_zoomer )
   {
      // cout << QString( "is base %1\n" ).arg( plot_dist_zoomer->zoomBase() == 
      // plot_dist_zoomer->zoomRect() ? "yes" : "no" );
      update_enables();
   }
}

void US_Hydrodyn_Saxs_Buffer::select_vis()
{
#if QT_VERSION < 0x040000
   double zrx1  = plot_dist_zoomer->zoomRect().x1();
   double zrx2  = plot_dist_zoomer->zoomRect().x2();
   double zry1  = plot_dist_zoomer->zoomRect().y1();
   double zry2  = plot_dist_zoomer->zoomRect().y2();
#else
   double zrx1  = plot_dist_zoomer->zoomRect().left();
   double zrx2  = plot_dist_zoomer->zoomRect().right();
   double zry1  = plot_dist_zoomer->zoomRect().top();
   double zry2  = plot_dist_zoomer->zoomRect().bottom();
#endif
   // find curves within zoomRect & select only them
   map < QString, bool > selected_files;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         QString this_file = lb_files->item( i )->text();
         if ( f_qs.count( this_file ) &&
              f_Is.count( this_file ) )
         {
            for ( unsigned int i = 0; i < f_qs[ this_file ].size(); i++ )
            {
               if ( f_qs[ this_file ][ i ] >= zrx1 &&
                    f_qs[ this_file ][ i ] <= zrx2 &&
                    f_Is[ this_file ][ i ] >= zry1 &&
                    f_Is[ this_file ][ i ] <= zry2 )
               {
                  selected_files[ this_file ] = true;
                  break;
               }
            }
         } 
      }
   }

   disable_updates = true;
   lb_files->clearSelection();
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( selected_files.count( lb_files->item( i )->text() ) )
      {
         lb_files->item( i)->setSelected( true );
      }
   }
   disable_updates = false;
   update_files();
}

void US_Hydrodyn_Saxs_Buffer::remove_vis()
{
#if QT_VERSION < 0x040000
   double zrx1  = plot_dist_zoomer->zoomRect().x1();
   double zrx2  = plot_dist_zoomer->zoomRect().x2();
   double zry1  = plot_dist_zoomer->zoomRect().y1();
   double zry2  = plot_dist_zoomer->zoomRect().y2();
#else
   double zrx1  = plot_dist_zoomer->zoomRect().left();
   double zrx2  = plot_dist_zoomer->zoomRect().right();
   double zry1  = plot_dist_zoomer->zoomRect().top();
   double zry2  = plot_dist_zoomer->zoomRect().bottom();
#endif
   // find curves within zoomRect & select only them
   cout << "select visible\n";
   QStringList selected_files;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         QString this_file = lb_files->item( i )->text();
         if ( f_qs.count( this_file ) &&
              f_Is.count( this_file ) )
         {
            for ( unsigned int i = 0; i < f_qs[ this_file ].size(); i++ )
            {
               if ( f_qs[ this_file ][ i ] >= zrx1  &&
                    f_qs[ this_file ][ i ] <= zrx2  &&
                    f_Is[ this_file ][ i ] >= zry1  &&
                    f_Is[ this_file ][ i ] <= zry2 )
               {
                  selected_files << this_file;
                  break;
               }
            }
         } 
      }
   }

   clear_files( selected_files );
   update_files();
   if ( plot_dist_zoomer &&
        plot_dist_zoomer->zoomRectIndex() )
   {
      plot_dist_zoomer->zoom( -1 );
   }
}

void US_Hydrodyn_Saxs_Buffer::crop_left()
{
   // first make left visible,
   // of no left movement needed, then start cropping points
   
   // find selected curves & their left most position:
   bool all_lefts_visible = true;
   map < QString, bool > selected_files;

   double minx = 0e0;
   double maxx = 0e0;
   double miny = 0e0;
   double maxy = 0e0;

   bool first = true;

   unsigned show_pts = 5;
   // unsigned show_pts_min = show_pts - 3;

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         QString this_file = lb_files->item( i )->text();
         if ( f_qs.count( this_file ) &&
              f_Is.count( this_file ) &&
              f_qs[ this_file ].size() > show_pts - 1 &&
              f_Is[ this_file ].size() )
         {
            selected_files[ this_file ] = true;
            double this_minx = f_qs[ this_file ][ 0 ];
            double this_maxx = f_qs[ this_file ][ show_pts - 1 ];
            double this_miny = f_Is[ this_file ][ 0 ];
            double this_maxy = f_Is[ this_file ][ 0 ];

            for ( unsigned int j = 1; j < show_pts; j++ )
            {
               if ( this_miny > f_Is[ this_file ][ j ] )
               {
                  this_miny = f_Is[ this_file ][ j ];
               }
               if ( this_maxy < f_Is[ this_file ][ j ] )
               {
                  this_maxy = f_Is[ this_file ][ j ];
               }
            }

            if ( first )
            {
               first = false;
               minx = this_minx;
               maxx = this_maxx;
               miny = this_miny;
               maxy = this_maxy;
            } else {
               if ( minx > this_minx )
               {
                  minx = this_minx;
               }
               if ( maxx < this_maxx )
               {
                  maxx = this_maxx;
               }
               if ( miny > this_miny )
               {
                  miny = this_miny;
               }
               if ( maxy < this_maxy )
               {
                  maxy = this_maxy;
               }
            }
         } else {
            editor_msg( "red", QString( us_tr( "Crop left: curves need at least %1 points to crop" ) ).arg( show_pts ) );
            return;
         }            
      }
   }

   // is the rectangle contained?
   if ( 
#if QT_VERSION < 0x040000
       minx < plot_dist_zoomer->zoomRect().x1() ||
       maxx > plot_dist_zoomer->zoomRect().x2() ||
       miny < plot_dist_zoomer->zoomRect().y1() ||
       maxy > plot_dist_zoomer->zoomRect().y2()
#else
       minx < plot_dist_zoomer->zoomRect().left()  ||
       maxx > plot_dist_zoomer->zoomRect().right() ||
       miny < plot_dist_zoomer->zoomRect().top()   ||
       maxy > plot_dist_zoomer->zoomRect().bottom()
#endif
       )
   {
      all_lefts_visible = false;
   }

   if ( !all_lefts_visible )
   {
      editor_msg( "black", us_tr( "Crop left: press again to crop one point" ) );
      // will our current zoom rectangle show all the points?
      // if so, simply move it
      double dx = maxx - minx;
      double dy = maxy - miny;

#if QT_VERSION < 0x040000
      double zdx = plot_dist_zoomer->zoomRect().x2() - plot_dist_zoomer->zoomRect().x1();
      double zdy = plot_dist_zoomer->zoomRect().y2() - plot_dist_zoomer->zoomRect().y1();
#else
      double zdx = plot_dist_zoomer->zoomRect().right()  - plot_dist_zoomer->zoomRect().left();
      double zdy = plot_dist_zoomer->zoomRect().bottom() - plot_dist_zoomer->zoomRect().top();
#endif
      if ( zdx > dx * 1.1 && zdy > dy * 1.1 )
      {
         // we can fit
         double newx = minx - .05 * dx;
         double newy = miny - .05 * dy;
         if ( newx < 0e0 )
         {
            newx = 0e0;
         }
         if ( newy < 0e0 )
         {
            newy = 0e0;
         }
         cout << QString( "just move to %1 %2\n" ).arg( newx ).arg( newy );
         plot_dist_zoomer->moveTo( QPointF( newx, newy ) );
         return;
      }

      // ok, we are going to have to make a rectangle
      QRectF dr = plot_dist_zoomer->zoomRect();

      double newminx = minx - .05 * dx;
      double newminy = miny - .05 * dy;
      if ( newminx < 0e0 )
      {
         newminx = 0e0;
      }
      if ( newminy < 0e0 )
      {
         newminy = 0e0;
      }
#if QT_VERSION < 0x040000
      dr.setX1( newminx );
      dr.setY1( newminy );

      if ( zdx > dx * 1.1 )
      {
         dr.setX2( newminx + zdx );
      } else {         
         dr.setX2( newminx + dx * 1.1 );
      }
      if ( zdy > dy * 1.1 )
      {
         dr.setY2( newminy + zdy );
      } else {         
         dr.setY2( newminy + dy * 1.1 );
      }
#else
      dr.setLeft( newminx );
      dr.setTop ( newminy );

      if ( zdx > dx * 1.1 )
      {
         dr.setRight( newminx + zdx );
      } else {         
         dr.setRight( newminx + dx * 1.1 );
      }
      if ( zdy > dy * 1.1 )
      {
         dr.setBottom( newminy + zdy );
      } else {         
         dr.setBottom( newminy + dy * 1.1 );
      }
#endif

      plot_dist_zoomer->zoom( dr );
      return;
   }
   // remove the first point from each of and replot

   crop_undo_data cud;
   cud.is_left   = true;
   cud.is_common = false;

   for ( map < QString, bool >::iterator it = selected_files.begin();
         it != selected_files.end();
         it++ )
   {
      unsigned int org_len = f_qs[ it->first ].size();
      cud.files   .push_back( it->first );
      cud.q_string.push_back( f_qs_string[ it->first ][ 0 ] );
      cud.q       .push_back( f_qs       [ it->first ][ 0 ] );
      cud.I       .push_back( f_Is       [ it->first ][ 0 ] );
      if ( f_errors.count( it->first ) &&
           f_errors[ it->first ].size() )
      {
         cud.has_e   .push_back( true );
         cud.e       .push_back( f_errors   [ it->first ][ 0 ] );
      } else {
         cud.has_e   .push_back( false );
         cud.e       .push_back( 0 );
      }

      for ( unsigned int i = 1; i < f_qs[ it->first ].size(); i++ )
      {

         f_qs_string[ it->first ][ i - 1 ] = f_qs_string[ it->first ][ i ];
         f_qs       [ it->first ][ i - 1 ] = f_qs       [ it->first ][ i ];
         f_Is       [ it->first ][ i - 1 ] = f_Is       [ it->first ][ i ];
         if ( f_errors.count( it->first ) &&
              f_errors[ it->first ].size() )
         {
            f_errors[ it->first ][ i - 1 ] = f_errors[ it->first ][ i ];
         }
      }

      f_qs_string[ it->first ].resize( org_len - 1 );
      f_qs       [ it->first ].resize( org_len - 1 );
      f_Is       [ it->first ].resize( org_len - 1 );
      if ( f_errors.count( it->first ) &&
           f_errors[ it->first ].size() )
      {
         f_errors[ it->first ].resize( org_len - 1 );
      }
      to_created( it->first );
   }
   crop_undos.push_back( cud );
   editor_msg( "blue", us_tr( "Crop left: cropped 1 point" ) );

   update_files();
}

void US_Hydrodyn_Saxs_Buffer::crop_right()
{
   // find selected curves & their right most position:
   bool all_rights_visible = true;
   map < QString, bool > selected_files;

   double minx = 0e0;
   double maxx = 0e0;
   double miny = 0e0;
   double maxy = 0e0;

   bool first = true;

   unsigned show_pts = 5;
   // unsigned show_pts_min = show_pts - 3;

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         QString this_file = lb_files->item( i )->text();
         if ( f_qs.count( this_file ) &&
              f_Is.count( this_file ) &&
              f_qs[ this_file ].size() > show_pts - 1 &&
              f_Is[ this_file ].size() )
         {
            selected_files[ this_file ] = true;
            unsigned int size = f_qs[ this_file ].size();
            double this_minx = f_qs[ this_file ][ size - show_pts - 1 ];
            double this_maxx = f_qs[ this_file ][ size - 1 ];
            double this_miny = f_Is[ this_file ][ size - show_pts - 1 ];
            double this_maxy = f_Is[ this_file ][ size - show_pts - 1 ];

            for ( unsigned int j = size - show_pts; j < size; j++ )
            {
               if ( this_miny > f_Is[ this_file ][ j ] )
               {
                  this_miny = f_Is[ this_file ][ j ];
               }
               if ( this_maxy < f_Is[ this_file ][ j ] )
               {
                  this_maxy = f_Is[ this_file ][ j ];
               }
            }

            if ( first )
            {
               first = false;
               minx = this_minx;
               maxx = this_maxx;
               miny = this_miny;
               maxy = this_maxy;
            } else {
               if ( minx > this_minx )
               {
                  minx = this_minx;
               }
               if ( maxx < this_maxx )
               {
                  maxx = this_maxx;
               }
               if ( miny > this_miny )
               {
                  miny = this_miny;
               }
               if ( maxy < this_maxy )
               {
                  maxy = this_maxy;
               }
            }
         } else {
            editor_msg( "red", QString( us_tr( "Crop right: curves need at least %1 points to crop" ) ).arg( show_pts ) );
            return;
         }            
      }
   }

   // is the rectangle contained?
   if ( 
#if QT_VERSION < 0x040000
       minx < plot_dist_zoomer->zoomRect().x1() ||
       maxx > plot_dist_zoomer->zoomRect().x2() ||
       miny < plot_dist_zoomer->zoomRect().y1() ||
       maxy > plot_dist_zoomer->zoomRect().y2() )
#else
       minx < plot_dist_zoomer->zoomRect().left()  ||
       maxx > plot_dist_zoomer->zoomRect().right() ||
       miny < plot_dist_zoomer->zoomRect().top()   ||
       maxy > plot_dist_zoomer->zoomRect().bottom() )
#endif
   {
      all_rights_visible = false;
   }

   if ( !all_rights_visible )
   {
      editor_msg( "black", us_tr( "Crop right: press again to crop one point" ) );
      // will our current zoom rectangle show all the points?
      // if so, simply move it
      double dx = maxx - minx;
      double dy = maxy - miny;

#if QT_VERSION < 0x040000
      double zdx = plot_dist_zoomer->zoomRect().x2() - plot_dist_zoomer->zoomRect().x1();
      double zdy = plot_dist_zoomer->zoomRect().y2() - plot_dist_zoomer->zoomRect().y1();
#else
      double zdx = plot_dist_zoomer->zoomRect().right()  - plot_dist_zoomer->zoomRect().left();
      double zdy = plot_dist_zoomer->zoomRect().bottom() - plot_dist_zoomer->zoomRect().top();
#endif
      if ( zdx > dx * 1.1 && zdy > dy * 1.1 )
      {
         // we can fit
         double newx = minx - .05 * dx;
         double newy = miny - .05 * dy;
         if ( newx < 0e0 )
         {
            newx = 0e0;
         }
         if ( newy < 0e0 )
         {
            newy = 0e0;
         }
         cout << QString( "just move to %1 %2\n" ).arg( newx ).arg( newy );
         plot_dist_zoomer->moveTo( QPointF( newx, newy ) );
         return;
      }

      // ok, we are going to have to make a rectangle
      QRectF dr = plot_dist_zoomer->zoomRect();

      double newminx = minx - .05 * dx;
      double newminy = miny - .05 * dy;
      if ( newminx < 0e0 )
      {
         newminx = 0e0;
      }
      if ( newminy < 0e0 )
      {
         newminy = 0e0;
      }
#if QT_VERSION < 0x040000
      dr.setX1( newminx );
      dr.setY1( newminy );

      if ( zdx > dx * 1.1 )
      {
         dr.setX2( newminx + zdx );
      } else {         
         dr.setX2( newminx + dx * 1.1 );
      }
      if ( zdy > dy * 1.1 )
      {
         dr.setY2( newminy + zdy );
      } else {         
         dr.setY2( newminy + dy * 1.1 );
      }
#else
      dr.setLeft( newminx );
      dr.setTop ( newminy );

      if ( zdx > dx * 1.1 )
      {
         dr.setRight( newminx + zdx );
      } else {         
         dr.setRight( newminx + dx * 1.1 );
      }
      if ( zdy > dy * 1.1 )
      {
         dr.setBottom( newminy + zdy );
      } else {         
         dr.setBottom( newminy + dy * 1.1 );
      }
#endif

      plot_dist_zoomer->zoom( dr );
      return;
   }
   // remove the first point from each of and replot

   crop_undo_data cud;
   cud.is_left   = false;
   cud.is_common = false;

   for ( map < QString, bool >::iterator it = selected_files.begin();
         it != selected_files.end();
         it++ )
   {
      unsigned int org_len = f_qs[ it->first ].size();
      cud.files   .push_back( it->first );
      cud.q_string.push_back( f_qs_string[ it->first ][ org_len - 1 ] );
      cud.q       .push_back( f_qs       [ it->first ][ org_len - 1 ] );
      cud.I       .push_back( f_Is       [ it->first ][ org_len - 1 ] );
      if ( f_errors.count( it->first ) &&
           f_errors[ it->first ].size() )
      {
         cud.has_e   .push_back( true );
         cud.e       .push_back( f_errors   [ it->first ][ org_len - 1 ] );
      } else {
         cud.has_e   .push_back( false );
         cud.e       .push_back( 0 );
      }

      f_qs_string[ it->first ].pop_back();
      f_qs       [ it->first ].pop_back();
      f_Is       [ it->first ].pop_back();
      if ( f_errors.count( it->first ) &&
           f_errors[ it->first ].size() )
      {
         f_errors[ it->first ].pop_back();
      }
      to_created( it->first );
   }
   crop_undos.push_back( cud );
   editor_msg( "blue", us_tr( "Crop right: cropped 1 point" ) );

   update_files();
}

void US_Hydrodyn_Saxs_Buffer::crop_undo()
{
   if ( !crop_undos.size() )
   {
      return;
   }

   map < QString, bool > current_files;

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      current_files[ lb_files->item( i )->text() ] = true;
   }

   crop_undo_data cud = crop_undos.back();
   crop_undos.pop_back();

   if ( cud.is_common )
   {
      // full restore
      for ( map < QString, vector < double > >::iterator it = cud.f_qs.begin();
            it != cud.f_qs.end();
            it++ )
      {
         if ( !f_qs.count( it->first ) )
         {
            editor_msg( "red", QString( us_tr( "Error: can not undo crop to missing file %1" ) ).arg( it->first ) );
         } else {
            f_qs_string[ it->first ] = cud.f_qs_string[ it->first ];
            f_qs       [ it->first ] = cud.f_qs       [ it->first ];
            f_Is       [ it->first ] = cud.f_Is       [ it->first ];
            if ( cud.f_errors.count( it->first ) && cud.f_errors[ it->first ].size() )
            {
               f_errors   [ it->first ] = cud.f_errors   [ it->first ];
            } else {
               if ( f_errors.count( it->first ) && f_errors[ it->first ].size() )
               {
                  editor_msg( "dark red", QString( us_tr( "Warning: file %1 had no errors before crop common but somehow has errors now (?), removing them" ) ).arg( it->first ) );
                  f_errors.erase( it->first );
               }
            }
         }
      }
   } else {
      for ( unsigned int i = 0; i < cud.files.size(); i++ )
      {
         if ( !current_files.count( cud.files[ i ] ) )
         {
            editor_msg( "red", QString( us_tr( "Error: can not undo crop to missing file %1" ) ).arg( cud.files[ i ] ) );
         } else {
            if ( cud.is_left )
            {
               unsigned int org_len = f_qs[ cud.files[ i ] ].size();
               f_qs_string[ cud.files[ i ] ].resize( org_len + 1 );
               f_qs       [ cud.files[ i ] ].resize( org_len + 1 );
               f_Is       [ cud.files[ i ] ].resize( org_len + 1 );
               if ( f_errors.count( cud.files[ i ] ) &&
                    f_errors[ cud.files[ i ] ].size() )
               {
                  f_errors[ cud.files[ i ] ].resize( org_len + 1 );
               }
               
               for ( int j = org_len - 1; j >= 0; j-- )
               {
                  f_qs_string[ cud.files[ i ] ][ j + 1 ] = f_qs_string[ cud.files[ i ] ][ j ];
                  f_qs       [ cud.files[ i ] ][ j + 1 ] = f_qs       [ cud.files[ i ] ][ j ];
                  f_Is       [ cud.files[ i ] ][ j + 1 ] = f_Is       [ cud.files[ i ] ][ j ];
                  if ( f_errors.count( cud.files[ i ] ) &&
                       f_errors[ cud.files[ i ] ].size() )
                  {
                     f_errors[ cud.files[ i ] ][ j + 1 ] = f_errors[ cud.files[ i ] ][ j ];
                  }
               }
               
               f_qs_string[ cud.files[ i ] ][ 0 ] = cud.q_string[ i ];
               f_qs       [ cud.files[ i ] ][ 0 ] = cud.q       [ i ];
               f_Is       [ cud.files[ i ] ][ 0 ] = cud.I       [ i ];
               if ( f_errors.count( cud.files[ i ] ) &&
                    f_errors[ cud.files[ i ] ].size() )
               {
                  f_errors[ cud.files[ i ] ][ 0 ] = cud.e       [ i ];
               }
            } else {
               f_qs_string[ cud.files[ i ] ].push_back( cud.q_string[ i ] );
               f_qs       [ cud.files[ i ] ].push_back( cud.q       [ i ] );
               f_Is       [ cud.files[ i ] ].push_back( cud.I       [ i ] );
               if ( f_errors.count( cud.files[ i ] ) &&
                    f_errors[ cud.files[ i ] ].size() )
               {
                  f_errors[ cud.files[ i ] ].push_back( cud.e       [ i ] );
               }
            }
         }
      }
      editor_msg( "blue", us_tr( "Crop undo: restored 1 point" ) );
   }
   update_files();
}

void US_Hydrodyn_Saxs_Buffer::guinier()
{
}

void US_Hydrodyn_Saxs_Buffer::crop_common()
{
   map < QString, bool > selected_files;

   vector < vector < double > > grids;

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         QString this_file = lb_files->item( i )->text();
         if ( f_qs.count( this_file ) &&
              f_Is.count( this_file ) &&
              f_qs[ this_file ].size() &&
              f_Is[ this_file ].size() )
         {
            selected_files[ this_file ] = true;
            grids.push_back( f_qs[ lb_files->item( i )->text() ] );
         }
      }
   }

   // Merge q values that differ only by last-digit rounding (e.g. 0.00547318 vs
   // 0.00547317) so they match as one grid point; retained points keep their
   // original q/I/sd (see ehb54/ultrascan-tickets#962).
   const double crop_common_reltol = 1e-4;
   map < double, double > q_canonical = US_Vector::canonical_map( grids, crop_common_reltol );
   for ( unsigned int g = 0; g < ( unsigned int ) grids.size(); g++ )
   {
      for ( unsigned int i = 0; i < ( unsigned int ) grids[ g ].size(); i++ )
      {
         grids[ g ][ i ] = q_canonical[ grids[ g ][ i ] ];
      }
   }

   vector < double > v_union = US_Vector::vunion( grids );
   vector < double > v_int   = US_Vector::intersection( grids );

   editor_msg( "black",
               QString( us_tr( "Crop common:\n"
                            "Current selected files have a maximal q-range of (%1:%2) with %3 points\n"
                            "Current selected files have a common  q-range of (%4:%5) with %6 points\n"
                            ) )
               .arg( v_union.size() ? QString( "%1" ).arg( v_union[ 0 ] ) : QString( "empty" ) )
               .arg( v_union.size() ? QString( "%1" ).arg( v_union.back() ) : QString( "empty" ) )
               .arg( v_union.size() )
               .arg( v_int.size() ? QString( "%1" ).arg( v_int[ 0 ] ) : QString( "empty" ) )
               .arg( v_int.size() ? QString( "%1" ).arg( v_int.back() ) : QString( "empty" ) )
               .arg( v_int.size() )
               );

   bool any_differences = v_union != v_int;

   if ( !any_differences )
   {
      editor_msg( "black", us_tr( "Crop common: no differences between selected grids" ) );
      return;
   }

   if ( !v_int.size() )
   {
      editor_msg( "black", us_tr( "Crop common: grids have no common points" ) );
      return;
   }

   map < double, bool > map_int;
   for ( unsigned int i = 0; i < ( unsigned int )v_int.size(); i++ )
   {
      map_int[ v_int[ i ] ] = true;
   }

   crop_undo_data cud;
   cud.is_left   = false;
   cud.is_common = true;

   for ( map < QString, bool >::iterator it = selected_files.begin();
         it != selected_files.end();
         it++ )
   {
      // save undo data
      cud.f_qs_string[ it->first ] = f_qs_string[ it->first ];
      cud.f_qs       [ it->first ] = f_qs       [ it->first ];
      cud.f_Is       [ it->first ] = f_Is       [ it->first ];
      if ( f_errors.count( it->first ) &&
           f_errors[ it->first ].size() )
      {
         cud.f_errors   [ it->first ] = f_errors   [ it->first ];
      }

      vector < QString > new_q_string;
      vector < double  > new_q;
      vector < double  > new_I;
      vector < double  > new_e;

      for ( unsigned int i = 0; i < f_qs[ it->first ].size(); i++ )
      {
         if ( map_int.count( q_canonical[ f_qs[ it->first ][ i ] ] ) )
         {
            new_q_string.push_back( f_qs_string[ it->first ][ i ] );
            new_q       .push_back( f_qs       [ it->first ][ i ] );
            new_I       .push_back( f_Is       [ it->first ][ i ] );

            if ( f_errors.count( it->first ) &&
                 f_errors[ it->first ].size() )
            {
               new_e       .push_back( f_errors   [ it->first ][ i ] );
            }
         }
      }

      f_qs_string[ it->first ] = new_q_string;
      f_qs       [ it->first ] = new_q;
      f_Is       [ it->first ] = new_I;
      if ( f_errors.count( it->first ) &&
           f_errors[ it->first ].size() )
      {
         f_errors[ it->first ] = new_e;
      }
      // a file already on the common grid is unchanged, so it keeps its saved state and is not added to the produced files
      if ( new_q.size() != cud.f_qs[ it->first ].size() )
      {
         to_created( it->first );
      }
   }
   crop_undos.push_back( cud );
   editor_msg( "blue", us_tr( "Crop common: done" ) );

   update_files();
}

void US_Hydrodyn_Saxs_Buffer::view()
{
   int dsp_count = 0;

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         QString file = lb_files->item( i )->text();

         QString text;

         text += QString( title + us_tr( " output: %1\n" ) ).arg( file );

         bool use_errors = ( f_errors.count( file ) && 
                             f_errors[ file ].size() > 0 );
         
         if ( use_errors )
         {
            text += "q                  \tI(q)         \tsd\n";
         } else {
            text += "q                  \tI(q)\n";
         }

         for ( int i = 0; i < (int)f_qs[ file ].size(); i++ )
         {
            if ( use_errors &&
                 (int)f_errors[ file ].size() > i )
            {
               text += QString::asprintf( "%-18s\t%.6e\t%.6e\n",
                                          f_qs_string[ file ][ i ].toLatin1( ).data(),
                                          f_Is       [ file ][ i ],
                                          f_errors   [ file ][ i ] );
            } else {
               text += QString::asprintf( "%-18s\t%.6e\n",
                                          f_qs_string[ file ][ i ].toLatin1( ).data(),
                                          f_Is       [ file ][ i ] );
            }
         }

#if QT_VERSION < 0x040000
         TextEdit *edit;
         edit = new TextEdit( this, qPrintable( file ) );
         edit->setFont    ( QFont( "Courier" ) );
         edit->setPalette ( PALET_NORMAL );
         AUTFBACK( edit );
         edit->setGeometry( global_Xpos + 30, global_Ypos + 30, 685, 600 );
         // edit->setTitle( file );
         if ( QFile::exists( file + ".dat" ) )
         {
            edit->load( file + ".dat", file );
         } else {
            edit->load_text( text );
         }
         //   edit->setTextFormat( PlainText );
         edit->show();
#else
         US3i_Editor * edit = new US3i_Editor( US3i_Editor::DEFAULT, true, QString(), 0 );
         edit->setWindowTitle( file );
         edit->resize( 685, 700 );
         // QPoint p = g.global_position();
         // edit->move( p.x() + 30, p.y() + 30 );
         ++dsp_count;
         edit->move( this->pos().x() + 10 + 7 * dsp_count, this->pos().y() + 10 + 7 * dsp_count );
         edit->e->setFont( QFont( "monospace",
                                  US3i_GuiSettings::fontSize() ) );
         edit->e->setText( text );
         edit->show();
#endif
      }
   }
}

bool US_Hydrodyn_Saxs_Buffer::is_nonzero_vector( vector < double > &v )
{
   bool non_zero = v.size() > 0;
   for ( int i = 0; i < (int)v.size(); i++ )
   {
      if ( v[ i ] == 0e0 )
      {
         non_zero = false;
         break;
      }
   }
   return non_zero;
}

void US_Hydrodyn_Saxs_Buffer::to_created( QString file )
{
   bool in_created = false;
   for ( int i = 0; i < (int)lb_created_files->count(); i++ )
   {
      if ( file == lb_created_files->item( i )->text() )
      {
         created_files_not_saved[ file ] = true;
         in_created = true;
      }
   }

   if ( !in_created )
   {
      lb_created_files->addItem( file );
      lb_created_files->scrollToItem( lb_created_files->item( lb_created_files->count() - 1 ) );
      created_files_not_saved[ file ] = true;
   }
   // made again: the file it was saved as no longer holds it
   f_saved_as.erase( file );
   created_show_saved( file, "" );
}

// show a produced file as saved (grey italics, with where it was saved as its tooltip), or as not saved when saved_as is empty
void US_Hydrodyn_Saxs_Buffer::created_show_saved( const QString & file, const QString & saved_as )
{
   for ( int i = 0; i < (int)lb_created_files->count(); i++ )
   {
      QListWidgetItem * item = lb_created_files->item( i );
      if ( item->text() != file )
      {
         continue;
      }
      if ( saved_as.isEmpty() )
      {
         item->setData( Qt::FontRole, QVariant() );
         item->setData( Qt::ForegroundRole, QVariant() );
         item->setToolTip( "" );
      } else {
         QFont font = lb_created_files->font();
         font.setItalic( true );
         item->setFont( font );
         item->setForeground( QBrush( Qt::darkGray ) );
         item->setToolTip( QString( us_tr( "Saved as %1" ) ).arg( saved_as ) );
      }
   }
}

void US_Hydrodyn_Saxs_Buffer::crop_vis()
{
   // find curves within zoomRect & select only them
#if QT_VERSION < 0x040000
   double minx = plot_dist_zoomer->zoomRect().x1();
   double maxx = plot_dist_zoomer->zoomRect().x2();
   double miny = plot_dist_zoomer->zoomRect().y1();
   double maxy = plot_dist_zoomer->zoomRect().y2();
#else
   double minx = plot_dist_zoomer->zoomRect().left();
   double maxx = plot_dist_zoomer->zoomRect().right();
   double miny = plot_dist_zoomer->zoomRect().top();
   double maxy = plot_dist_zoomer->zoomRect().bottom();
#endif

   map < QString, bool > selected_files;

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         QString this_file = lb_files->item( i )->text();
         if ( f_qs.count( this_file ) &&
              f_Is.count( this_file ) )
         {
            for ( unsigned int i = 0; i < f_qs[ this_file ].size(); i++ )
            {
               if ( f_qs[ this_file ][ i ] >= minx &&
                    f_qs[ this_file ][ i ] <= maxx &&
                    f_Is[ this_file ][ i ] >= miny &&
                    f_Is[ this_file ][ i ] <= maxy )
               {
                  selected_files[ this_file ] = true;
                  break;
               }
            }
         } 
      }
   }

   if ( !selected_files.size() )
   {
      editor_msg( "red", us_tr( "Crop visible: The current visible plot is empty" ) );
      return;
   }


   // make sure we don't leave a gap
   map < QString, bool > crop_left_side;

   for ( map < QString, bool >::iterator it = selected_files.begin();
         it != selected_files.end();
         it++ )
   {
      if ( f_qs[ it->first ][ 0 ]   < minx &&
           f_qs[ it->first ].back() > maxx )
      {
         editor_msg( "red", us_tr( "Crop visible: error: you can not crop out the middle of a curve" ) );
         return;
      }
      if ( f_qs[ it->first ][ 0 ]   < minx )
      {
         crop_left_side[ it->first ] = false;
      }
      if ( f_qs[ it->first ].back() > maxx )
      {
         crop_left_side[ it->first ] = true;
      }
   }

   
   {
      map < QString, bool >::iterator it = crop_left_side.begin();
      bool last_crop = it->second;
      it++;
      for ( ; it!= crop_left_side.end(); it++ )
      {
         if ( it->second != last_crop )
         {
            editor_msg( "dark red", us_tr( "Crop visible: warning: you are cropping the left of some curves and the right of others. " ) );
            break;
         }
      }
   }
   
   editor_msg( "black",
               QString( us_tr( "Crop visible:\n"
                            "Cropping out q-range of (%1:%2)\n" ) )
               .arg( minx )
               .arg( maxx ) );

   crop_undo_data cud;
   cud.is_left   = false;
   cud.is_common = true;

   for ( map < QString, bool >::iterator it = selected_files.begin();
         it != selected_files.end();
         it++ )
   {
      // save undo data
      cud.f_qs_string[ it->first ] = f_qs_string[ it->first ];
      cud.f_qs       [ it->first ] = f_qs       [ it->first ];
      cud.f_Is       [ it->first ] = f_Is       [ it->first ];
      if ( f_errors.count( it->first ) &&
           f_errors[ it->first ].size() )
      {
         cud.f_errors   [ it->first ] = f_errors   [ it->first ];
      }

      vector < QString > new_q_string;
      vector < double  > new_q;
      vector < double  > new_I;
      vector < double  > new_e;

      for ( unsigned int i = 0; i < f_qs[ it->first ].size(); i++ )
      {
         if ( f_qs[ it->first ][ i ] < minx ||
              f_qs[ it->first ][ i ] > maxx )
         {
            new_q_string.push_back( f_qs_string[ it->first ][ i ] );
            new_q       .push_back( f_qs       [ it->first ][ i ] );
            new_I       .push_back( f_Is       [ it->first ][ i ] );

            if ( f_errors.count( it->first ) &&
                 f_errors[ it->first ].size() )
            {
               new_e       .push_back( f_errors   [ it->first ][ i ] );
            }
         }
      }

      f_qs_string[ it->first ] = new_q_string;
      f_qs       [ it->first ] = new_q;
      f_Is       [ it->first ] = new_I;
      if ( f_errors.count( it->first ) &&
           f_errors[ it->first ].size() )
      {
         f_errors[ it->first ] = new_e;
      }
      to_created( it->first );
   }
   crop_undos.push_back( cud );
   editor_msg( "blue", us_tr( "Crop visible: done" ) );

   update_files();

   if ( plot_dist_zoomer &&
        plot_dist_zoomer->zoomRectIndex() )
   {
      plot_dist_zoomer->zoom( -1 );
   }
}

void US_Hydrodyn_Saxs_Buffer::legend()
{
#if QT_VERSION < 0x040000
   if ( plot_dist->autoLegend() )
   {
      plot_dist->setAutoLegend( false );
      plot_dist->enableLegend ( false, -1 );
   } else {
      plot_dist->setAutoLegend( true );
      plot_dist->enableLegend ( true, -1 );
   }
#else
   legend_vis = !legend_vis;
   legend_set();
#endif
}

void US_Hydrodyn_Saxs_Buffer::axis_y()
{
   axis_y_log = !axis_y_log;

   pb_axis_y->setText( axis_y_log ? us_tr( "Lin Y" ) : us_tr( "Log Y" ) );

   if ( axis_y_log )
   {
      plot_dist->setAxisTitle(QwtPlot::yLeft, us_tr("I(q) (log scale)") );
#if QT_VERSION < 0x040000
      plot_dist->setAxisOptions(QwtPlot::yLeft, QwtAutoScale::Logarithmic);
#else
      plot_dist->setAxisScaleEngine(QwtPlot::yLeft, new QwtLogScaleEngine(10));
#endif
   } else {
      plot_dist->setAxisTitle(QwtPlot::yLeft, us_tr("I(q)") );
#if QT_VERSION < 0x040000
      plot_dist->setAxisOptions(QwtPlot::yLeft, QwtAutoScale::None);
#else
      // actually need to test this, not sure what the correct version is
      plot_dist->setAxisScaleEngine(QwtPlot::yLeft, new QwtLinearScaleEngine );
#endif
   }
   if ( plot_dist_zoomer )
   {
      plot_dist_zoomer->zoom ( 0 );
      delete plot_dist_zoomer;
      plot_dist_zoomer = (ScrollZoomer *) 0;
   }
   plot_files();
   plot_dist->replot();
}

void US_Hydrodyn_Saxs_Buffer::axis_x()
{
   axis_x_log = !axis_x_log;

   pb_axis_x->setText( axis_x_log ? us_tr( "Lin X" ) : us_tr( "Log X" ) );

   if ( axis_x_log )
   {
      plot_dist->setAxisTitle(QwtPlot::xBottom,  us_tr("q (1/Angstrom) (log scale)") );
#if QT_VERSION < 0x040000
      plot_dist->setAxisOptions(QwtPlot::xBottom, QwtAutoScale::Logarithmic);
#else
      plot_dist->setAxisScaleEngine(QwtPlot::xBottom, new QwtLogScaleEngine(10));
#endif
   } else {
      plot_dist->setAxisTitle(QwtPlot::xBottom,  us_tr("q (1/Angstrom)") );
#if QT_VERSION < 0x040000
      plot_dist->setAxisOptions(QwtPlot::xBottom, QwtAutoScale::None);
#else
      // actually need to test this, not sure what the correct version is
      plot_dist->setAxisScaleEngine(QwtPlot::xBottom, new QwtLinearScaleEngine );
#endif
   }
   plot_dist->replot();
}

void US_Hydrodyn_Saxs_Buffer::legend_set()
{
#if QT_VERSION >= 0x040000
# if QT_VERSION >= 0x050000
   if ( legend_vis ) {
      QwtLegend* legend_saxs = new QwtLegend;
      // legend_saxs->setFrameStyle( QFrame::Box | QFrame::Sunken );
      plot_dist->insertLegend( legend_saxs, QwtPlot::BottomLegend );
   } else {      
      plot_dist->insertLegend( NULL );
   }
# else
   QwtPlotItemList ilist = plot_dist->itemList();
   for ( int ii = 0; ii < ilist.size(); ii++ )
   {
      QwtPlotItem* plitem = ilist[ ii ];
      if ( plitem->rtti() != QwtPlotItem::Rtti_PlotCurve )
         continue;
      plitem->setItemAttribute( QwtPlotItem::Legend, legend_vis );
   }
   plot_dist->legend()->setVisible( legend_vis );
# endif
#endif
}

void US_Hydrodyn_Saxs_Buffer::similar_files()
{
   vector < QString > selected;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         selected.push_back( lb_files->item( i )->text() );
      }
   }

   if ( selected.size() != 1 )
   {
      return;
   }

   if ( !f_name.count( selected[ 0 ] ) )
   {
      editor_msg( 
                 "red", 
                 QString( us_tr( "Error: count not find disk reference for %1" ) )
                 .arg( selected[ 0 ] ) );
      return;
   }

   QString similar = QFileInfo( f_name[ selected[ 0 ] ] ).fileName();
   QString dir     = QFileInfo( f_name[ selected[ 0 ] ] ).path();
   QString match   = similar;
   match.replace( QRegularExpression( QStringLiteral( "\\d{2,}" ) ), "\\d+" );

   cout << QString( "select to match <%1> in directory <%2> using regexp <%3>\n" )
      .arg( similar )
      .arg( dir )
      .arg( match )
      .toLatin1().data();
   // go to that directory and get file list
   // turn basename into regexp \\d{2,} into \\d+
   // load unloaded files found with match
   QDir::setCurrent( dir );
   if ( !cb_lock_dir->isChecked() )
   {
      lbl_dir->setText( QDir::currentPath() );
   }
   QDir qd;
   add_files( qd.entryList( QStringList() << "*" ).filter( QRegularExpression( match ) ) );
}

void US_Hydrodyn_Saxs_Buffer::regex_load()
{
   // make list of lbl_dir all files
   // filter with regex for each # in list
   QString dir     = lbl_dir->text();

   QDir::setCurrent( dir );
   lbl_dir->setText( QDir::currentPath() );
   QDir qd;


   // QStringList regexs = (le_regex->text().split( QRegularExpression( QStringLiteral( "\\s+" ) ) , Qt::SkipEmptyParts )      );
   // QStringList args   = (le_regex_args->text().split( QRegularExpression( QStringLiteral( "\\s+" ) ) , Qt::SkipEmptyParts ) );
   QStringList regexs;
   QStringList args;

   {
      QString qs = le_regex->text();
      regexs = (qs ).split( QRegularExpression( QStringLiteral( "\\s+" ) ) , Qt::SkipEmptyParts );
      qs = le_regex_args->text();
      args   = (qs ).split( QRegularExpression( QStringLiteral( "\\s+" ) ) , Qt::SkipEmptyParts );
   }

   for ( int i = 0; i < (int)args.size(); i++ )
   {
      for ( int j = 0; j < (int)regexs.size(); j++ )
      {
         QString match   = QString( regexs[ j ] ).arg( args[ i ] );
         editor_msg( "dark blue", 
                     QString( us_tr( "Load %1 using %2 " ) ).arg( args[ i ] ).arg( match ) );
         add_files( qd.entryList( QStringList() << "*" ).filter( QRegularExpression( match ) ) );
      }
   }
}

void US_Hydrodyn_Saxs_Buffer::rename_from_context( const QPoint & pos ) {
#if QT_VERSION >= 0x040000
   QListWidgetItem * lwi = lb_created_files->itemAt( pos );
   if ( lwi ) {
      return rename_created( lwi, pos );
   }
#endif
}

void US_Hydrodyn_Saxs_Buffer::rename_created( QListWidgetItem *lbi, const QPoint & )
{
   map < QString, bool > existing_items;
   for ( int i = 0; i < (int)lb_files->count(); i++ )
   {
      existing_items[ lb_files->item( i )->text() ] = true;
   }

   QString dupmsg;
   bool ok;
   QString text = lbi->text();
   do {
      text = US_Static::getText(
                                   us_tr("US-SOMO: Copy File"),
                                   dupmsg + "New name:", 
                                   QLineEdit::Normal,
                                   text, 
                                   &ok, 
                                   this );
      text.replace( QRegularExpression( QStringLiteral( "\\s" ) ), "_" );
      if ( ok && !text.isEmpty() )
      {
         // user entered something and pressed OK
         dupmsg = "";
         if ( existing_items.count( text ) )
         {
            dupmsg = us_tr( "Name already exists, choose a unique name\n" );
         }
      } 
   } while ( ok && !text.isEmpty() && !dupmsg.isEmpty() );

   if ( !ok || text.isEmpty() )
   {
      return;
   }
   if ( existing_items.count( text ) )
   {
      editor_msg( "red", us_tr( "Internal error: duplicate name" ) );
      return;
   }

   // just a copy right now, since lbi is "protected within this context"

   lb_created_files->addItem( text );
   lb_created_files->scrollToItem( lb_created_files->item( lb_created_files->count() - 1 ) );
   lb_files->addItem( text );
   lb_files->scrollToItem( lb_files->item( lb_files->count() - 1 ) );
   created_files_not_saved[ text ] = true;

   f_pos      [ text ] = f_qs.size(); // pos      [ lbi->text() ];
   f_qs_string[ text ] = f_qs_string[ lbi->text() ];
   f_qs       [ text ] = f_qs       [ lbi->text() ];
   f_Is       [ text ] = f_Is       [ lbi->text() ];
   if ( f_errors.count( lbi->text() ))
   {
      f_errors   [ text ] = f_errors   [ lbi->text() ];
   }
   if ( f_header.count( lbi->text() ))
   {
      f_header   [ text ] = f_header   [ lbi->text() ];
   }
   copy_psv_I0se( text, lbi->text() );

   update_csv_conc();
   map < QString, double > concs = current_concs();
   double lbi_conc = 
      concs.count( lbi->text() ) ?
      concs[ lbi->text() ] :
      0e0;

   for ( unsigned int i = 0; i < csv_conc.data.size(); i++ )
   {
      if ( csv_conc.data[ i ].size() > 1 &&
           csv_conc.data[ i ][ 0 ] == text )
      {
         csv_conc.data[ i ][ 1 ] = QString( "%1" ).arg( lbi_conc );
      }
   }

   if ( conc_widget )
   {
      conc_window->refresh( csv_conc );
   }

   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::normalize()
{
   // the curves made selected and shown at the end (US_Hydrodyn_Saxs_Buffer_Produced)
   US_Hydrodyn_Saxs_Buffer_Produced produced( this );
   QStringList files;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() && 
           lb_files->item( i )->text() != lbl_buffer->text() &&
           lb_files->item( i )->text() != lbl_empty->text() )
      {
         files << lb_files->item( i )->text();
      }
   }

   update_csv_conc();
   map < QString, double > concs = current_concs();
   map < QString, double > inv_concs;

   for ( map < QString, double >::iterator it = concs.begin();
         it != concs.end();
         it++ )
   {
      if ( it->second != 0e0 )
      {
         inv_concs[ it->first ] = 1e0 / it->second;
      }
   }

   map < QString, bool > existing_items;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      existing_items[ lb_files->item( i )->text() ] = true;
   }

   for ( int i = 0; i < (int)files.size(); i++ )
   {
      
      QString norm_name = files[ i ] + "_n";
      unsigned int ext = 0;
      while ( existing_items.count( norm_name ) )
      {
         norm_name = files[ i ] + QString( "_n%1" ).arg( ++ext );
      }

      lb_created_files->addItem( norm_name );
      lb_created_files->scrollToItem( lb_created_files->item( lb_created_files->count() - 1 ) );
      lb_files->addItem( norm_name );
      lb_files->scrollToItem( lb_files->item( lb_files->count() - 1 ) );
      created_files_not_saved[ norm_name ] = true;

      f_pos      [ norm_name ] = f_qs.size(); 
      f_qs_string[ norm_name ] = f_qs_string[ files[ i ] ];
      f_qs       [ norm_name ] = f_qs       [ files[ i ] ];
      f_Is       [ norm_name ] = f_Is       [ files[ i ] ];
      for ( unsigned int j = 0; j < f_Is[ norm_name ].size(); j++ )
      {
         f_Is[ norm_name ][ j ] *= inv_concs[ files[ i ] ];
      }
      if ( f_errors.count( files[ i ] ))
      {
         f_errors   [ norm_name ] = f_errors   [ files[ i ] ];
         for ( unsigned int j = 0; j < f_errors[ norm_name ].size(); j++ )
         {
            f_errors[ norm_name ][ j ] *= inv_concs[ files[ i ] ];
         }
      }
      f_header   [ norm_name ] = QString( " Concentration normalized: %1 / %2 mg/ml" )
         .arg( files[ i ] )
         .arg( concs.count( files[ i ] ) ? concs[ files[ i ] ] : 0e0 );
      copy_psv_I0se( norm_name, files[ i ] );

      update_csv_conc();

      for ( unsigned int i = 0; i < csv_conc.data.size(); i++ )
      {
         if ( csv_conc.data[ i ].size() > 1 &&
              csv_conc.data[ i ][ 0 ] == norm_name )
         {
            csv_conc.data[ i ][ 1 ] = "1";
         }
      }

      if ( conc_widget )
      {
         conc_window->refresh( csv_conc );
      }
   }

   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::copy_psv_I0se( const QString & to, const QString & from )
{
   mean_psv_I0se( to, QStringList() << from );
}

void US_Hydrodyn_Saxs_Buffer::mean_psv_I0se( const QString & to, const QStringList & from )
{
   // the mean over the curves that have a value, so a curve without one does not count as 0
   double sum_psv  = 0e0;
   double sum_I0se = 0e0;
   int    n_psv    = 0;
   int    n_I0se   = 0;
   for ( int i = 0; i < (int) from.size(); i++ )
   {
      if ( f_psv.count( from[ i ] ) && f_psv[ from[ i ] ] != 0e0 )
      {
         sum_psv += f_psv[ from[ i ] ];
         n_psv++;
      }
      if ( f_I0se.count( from[ i ] ) && f_I0se[ from[ i ] ] != 0e0 )
      {
         sum_I0se += f_I0se[ from[ i ] ];
         n_I0se++;
      }
   }
   if ( n_psv )
   {
      f_psv[ to ] = sum_psv / n_psv;
   } else {
      f_psv.erase( to );
   }
   if ( n_I0se )
   {
      f_I0se[ to ] = sum_I0se / n_I0se;
   } else {
      f_I0se.erase( to );
   }
}

void US_Hydrodyn_Saxs_Buffer::set_created_conc( const QString & name, double conc )
{
   update_csv_conc();
   for ( int i = 0; i < (int) csv_conc.data.size(); i++ )
   {
      if ( csv_conc.data[ i ].size() > 1 &&
           csv_conc.data[ i ][ 0 ] == name )
      {
         csv_conc.data[ i ][ 1 ] = conc != 0e0 ? QString::number( conc, 'g', 10 ) : QString( "" );
         if ( i < (int) csv_conc.num_data.size() && csv_conc.num_data[ i ].size() > 1 )
         {
            csv_conc.num_data[ i ][ 1 ] = conc;
         }
      }
   }
   if ( conc_widget )
   {
      conc_window->refresh( csv_conc );
   }
}

void US_Hydrodyn_Saxs_Buffer::shared_clear()
{
   shared_on = false;
   shared_own_var.clear();
   shared_d      .clear();
   shared_sd     .clear();
}

bool US_Hydrodyn_Saxs_Buffer::shared_usable( const QStringList & files, unsigned int points )
{
   // every curve was made by the current subtraction or division of every selected file
   if ( !shared_on || !files.size() )
   {
      return false;
   }
   for ( int j = 0; j < (int) files.size(); j++ )
   {
      if ( !shared_own_var.count( files[ j ] ) ||
           shared_own_var[ files[ j ] ].size() < points ||
           !shared_d.count( files[ j ] ) )
      {
         return false;
      }
      for ( map < QString, vector < double > >::iterator it = shared_d[ files[ j ] ].begin();
            it != shared_d[ files[ j ] ].end();
            ++it )
      {
         if ( it->second.size() < points ||
              !shared_sd.count( it->first ) ||
              shared_sd[ it->first ].size() < points )
         {
            return false;
         }
      }
   }
   return true;
}

double US_Hydrodyn_Saxs_Buffer::shared_mean_var( const QStringList & files,
                                                 unsigned int i,
                                                 const vector < double > & w,
                                                 const vector < double > & scale,
                                                 double * own_part )
{
   // own parts are independent; each shared curve enters once, through the weighted sum of the derivatives
   double sum_w   = 0e0;
   double own_var = 0e0;
   map < QString, double > d_sum;
   for ( int j = 0; j < (int) files.size(); j++ )
   {
      double ws = w[ j ] * scale[ j ];
      sum_w   += w[ j ];
      own_var += ws * ws * shared_own_var[ files[ j ] ][ i ];
      for ( map < QString, vector < double > >::iterator it = shared_d[ files[ j ] ].begin();
            it != shared_d[ files[ j ] ].end();
            ++it )
      {
         d_sum[ it->first ] += ws * it->second[ i ];
      }
   }
   double var = own_var;
   for ( map < QString, double >::iterator it = d_sum.begin();
         it != d_sum.end();
         ++it )
   {
      var += it->second * it->second * shared_sd[ it->first ][ i ] * shared_sd[ it->first ][ i ];
   }
   if ( own_part )
   {
      *own_part = own_var / ( sum_w * sum_w );
   }
   return var / ( sum_w * sum_w );
}

void US_Hydrodyn_Saxs_Buffer::avg_options_load()
{
   map < QString, QString > & gp = ( ( US_Hydrodyn * ) us_hydrodyn )->gparams;
   avg_sd_scatter = gp.count( "buffer_avg_sd_scatter" ) && gp[ "buffer_avg_sd_scatter" ] == "1";
   avg_spikes     = gp.count( "buffer_avg_spikes" )     && gp[ "buffer_avg_spikes" ]     == "1";
   avg_spike_sd   = gp.count( "buffer_avg_spike_sd" ) ? gp[ "buffer_avg_spike_sd" ].toDouble() : 6e0;
   if ( !( avg_spike_sd > 0e0 ) )
   {
      avg_spike_sd = 6e0;
   }
}

void US_Hydrodyn_Saxs_Buffer::avg_options_save()
{
   map < QString, QString > & gp = ( ( US_Hydrodyn * ) us_hydrodyn )->gparams;
   gp[ "buffer_avg_sd_scatter" ] = avg_sd_scatter ? "1" : "0";
   gp[ "buffer_avg_spikes" ]     = avg_spikes ? "1" : "0";
   gp[ "buffer_avg_spike_sd" ]   = QString::number( avg_spike_sd, 'g', 6 );
}

void US_Hydrodyn_Saxs_Buffer::avg_options_tooltips()
{
   QString opts =
      QString( avg_sd_scatter ?
               us_tr( "The sd of the result is that of the mean estimated from the curves' scatter about it." ) :
               us_tr( "The sd of the result is that of the mean, propagated from the curves' own sd\n"
                      "(estimated from their scatter for curves without sd)." ) )
      + "\n"
      + ( avg_spikes ?
          QString( us_tr( "Spikes are left out: points more than %1 sd from the mean of the other curves." ) ).arg( avg_spike_sd ) :
          QString( us_tr( "Spikes are not left out." ) ) )
      + "\n" + us_tr( "Right-click for these options." );
   pb_avg     ->setToolTip( us_tr( "Average the selected curves, weighted by 1/sd^2 when every curve has sd.\n" ) + opts );
   pb_conc_avg->setToolTip( us_tr( "Divide each selected curve by its concentration, average them (weighted by 1/sd^2 of\n"
                                   "the normalized curves when every curve has sd) and multiply by their mean concentration.\n" ) + opts );
}

void US_Hydrodyn_Saxs_Buffer::avg_options_menu( const QPoint & pos )
{
   QWidget * from = qobject_cast < QWidget * >( sender() );
   if ( !from )
   {
      from = pb_avg;
   }
   QMenu menu( this );
   QActionGroup group( &menu );
   QAction * a_prop = menu.addAction( us_tr( "sd of the mean propagated from the curves' own sd" ) );
   QAction * a_scat = menu.addAction( us_tr( "sd of the mean from the curves' scatter" ) );
   a_prop->setCheckable( true );
   a_scat->setCheckable( true );
   group.addAction( a_prop );
   group.addAction( a_scat );
   ( avg_sd_scatter ? a_scat : a_prop )->setChecked( true );
   menu.addSeparator();
   QAction * a_spikes = menu.addAction( QString( us_tr( "Leave out spikes (more than %1 sd from the other curves)" ) ).arg( avg_spike_sd ) );
   a_spikes->setCheckable( true );
   a_spikes->setChecked( avg_spikes );
   QAction * a_level = menu.addAction( us_tr( "Spike threshold..." ) );
   // acting on the actions' signals, so that they also work when triggered without the menu's own event loop
   connect( a_prop, &QAction::triggered, this, [ this ]() { avg_sd_scatter = false; } );
   connect( a_scat, &QAction::triggered, this, [ this ]() { avg_sd_scatter = true; } );
   connect( a_spikes, &QAction::toggled, this, [ this ]( bool on ) { avg_spikes = on; } );
   connect( a_level, &QAction::triggered, this, [ this ]() {
         bool ok;
         double v = US_Static::getDouble( title + us_tr( ": Spike threshold" ),
                                          us_tr( "Leave out points more than this many sd from the mean of the other curves:" ),
                                          avg_spike_sd, 2e0, 1e3, 1, &ok, this );
         if ( ok )
         {
            avg_spike_sd = v;
         }
      } );
   menu.exec( from->mapToGlobal( pos ) );
   avg_options_save();
   avg_options_tooltips();
}

void US_Hydrodyn_Saxs_Buffer::avg_point( const QStringList & files,
                                         unsigned int i,
                                         const vector < double > & y,
                                         const vector < double > & w,
                                         const vector < double > & own,
                                         const vector < double > & scale,
                                         bool use_shared,
                                         double & mean,
                                         double & sd,
                                         double & chi2,
                                         int & dof,
                                         vector < bool > & kept )
{
   int n = (int) y.size();
   kept.assign( n, true );
   int n_kept = n;

   // spikes: the point farthest from the mean of the other curves, in sd of their difference (own parts, so that
   // a shared buffer, the same in every curve, does not count), is left out while it is more than avg_spike_sd
   // away and three or more curves remain
   while ( avg_spikes && n_kept >= 3 )
   {
      int    worst   = -1;
      double worst_z = 0e0;
      for ( int j = 0; j < n; ++j )
      {
         if ( !kept[ j ] )
         {
            continue;
         }
         double sw = 0e0, swy = 0e0, sw2v = 0e0;
         for ( int k = 0; k < n; ++k )
         {
            if ( k != j && kept[ k ] )
            {
               sw   += w[ k ];
               swy  += w[ k ] * y[ k ];
               sw2v += w[ k ] * w[ k ] * own[ k ];
            }
         }
         double others = swy / sw;
         double var    = own[ j ] + sw2v / ( sw * sw );
         double z      = var > 0e0 ? fabs( y[ j ] - others ) / sqrt( var ) : 0e0;
         if ( z > worst_z )
         {
            worst_z = z;
            worst   = j;
         }
      }
      if ( worst < 0 || worst_z <= avg_spike_sd )
      {
         break;
      }
      kept[ worst ] = false;
      n_kept--;
   }

   // the weighted mean of the curves kept
   double sw = 0e0, swy = 0e0;
   vector < double > wk( n, 0e0 );
   for ( int j = 0; j < n; ++j )
   {
      if ( kept[ j ] )
      {
         wk[ j ] = w[ j ];
         sw     += w[ j ];
         swy    += w[ j ] * y[ j ];
      }
   }
   mean = swy / sw;

   // chi^2 of the curves kept about it, with their own variances
   chi2 = 0e0;
   bool own_ok = true;
   for ( int j = 0; j < n; ++j )
   {
      if ( kept[ j ] )
      {
         if ( own[ j ] > 0e0 )
         {
            chi2 += ( y[ j ] - mean ) * ( y[ j ] - mean ) / own[ j ];
         } else {
            own_ok = false;
         }
      }
   }
   dof = own_ok ? n_kept - 1 : 0;
   if ( !own_ok )
   {
      chi2 = 0e0;
   }

   // the sd of the mean: propagated (the own parts and, counted once, a shared buffer and blank), or with the own
   // parts estimated from the scatter: scaled by this point's reduced chi^2
   double own_part = 1e0 / sw;
   double var      = own_part;
   if ( use_shared )
   {
      var = shared_mean_var( files, i, wk, scale, &own_part );
   }
   if ( avg_sd_scatter && dof > 0 )
   {
      var += ( chi2 / dof - 1e0 ) * own_part;
   }
   sd = sqrt( var );
}

QString US_Hydrodyn_Saxs_Buffer::spikes_note( const QStringList & files, const vector < int > & n_out, int total )
{
   QStringList per;
   for ( int j = 0; j < (int) files.size(); ++j )
   {
      if ( n_out[ j ] )
      {
         per << QString( "%1 %2" ).arg( files[ j ] ).arg( n_out[ j ] );
      }
   }
   return QString( us_tr( "%1 point%2 left out as spikes (more than %3 sd from the other curves)%4" ) )
      .arg( total )
      .arg( total == 1 ? "" : "s" )
      .arg( avg_spike_sd )
      .arg( per.size() ? ": " + per.join( ", " ) : QString( "" ) );
}

void US_Hydrodyn_Saxs_Buffer::subtract_buffer()
{
   // the curves made selected and shown at the end (US_Hydrodyn_Saxs_Buffer_Produced)
   US_Hydrodyn_Saxs_Buffer_Produced produced( this );
   // the buffer subtracted from every selected curve point by point, alpha 1 (the Buffer subtraction window has
   // the scaling, blank and ranges); the sd add in quadrature; non-positive results are left as they are
   QString buffer = lbl_buffer->text();
   if ( buffer.isEmpty() || !f_qs.count( buffer ) )
   {
      editor_msg( "red", us_tr( "Error: no buffer set" ) );
      return;
   }
   QStringList files;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() &&
           lb_files->item( i )->text() != buffer &&
           lb_files->item( i )->text() != lbl_empty->text() )
      {
         files << lb_files->item( i )->text();
      }
   }
   map < QString, bool > current_files;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      current_files[ lb_files->item( i )->text() ] = true;
   }
   update_csv_conc();
   map < QString, double > concs = current_concs();
   bool buffer_has_errors = f_errors[ buffer ].size() == f_qs[ buffer ].size() && is_nonzero_vector( f_errors[ buffer ] );
   int made = 0;
   for ( int f = 0; f < (int) files.size(); ++f )
   {
      QString solution = files[ f ];
      if ( f_qs[ solution ].size() != f_qs[ buffer ].size() )
      {
         editor_msg( "red", QString( us_tr( "Error: %1 and the buffer do not have the same number of points, not subtracted" ) ).arg( solution ) );
         continue;
      }
      bool grid_ok = true;
      for ( int i = 0; i < (int) f_qs[ buffer ].size(); ++i )
      {
         if ( fabs( f_qs[ solution ][ i ] - f_qs[ buffer ][ i ] ) > Q_VAL_TOL )
         {
            grid_ok = false;
            break;
         }
      }
      if ( !grid_ok )
      {
         editor_msg( "red", QString( us_tr( "Error: the q values of %1 and the buffer differ, not subtracted" ) ).arg( solution ) );
         continue;
      }
      bool solution_has_errors = f_errors[ solution ].size() == f_qs[ solution ].size() && is_nonzero_vector( f_errors[ solution ] );
      vector < double > I = f_Is[ solution ];
      vector < double > e;
      int non_positive = 0;
      for ( int i = 0; i < (int) I.size(); ++i )
      {
         I[ i ] -= f_Is[ buffer ][ i ];
         if ( I[ i ] <= 0e0 )
         {
            non_positive++;
         }
      }
      if ( solution_has_errors || buffer_has_errors )
      {
         e.resize( I.size() );
         for ( int i = 0; i < (int) I.size(); ++i )
         {
            double v = 0e0;
            if ( solution_has_errors )
            {
               v += f_errors[ solution ][ i ] * f_errors[ solution ][ i ];
            }
            if ( buffer_has_errors )
            {
               v += f_errors[ buffer ][ i ] * f_errors[ buffer ][ i ];
            }
            e[ i ] = sqrt( v );
         }
      }

      QString head = solution + "_bsub_a1";
      QString name = head;
      int ext = 0;
      while ( current_files.count( name ) )
      {
         name = head + QString( "-%1" ).arg( ++ext );
      }
      current_files[ name ] = true;

      lb_created_files->addItem( name );
      lb_created_files->scrollToItem( lb_created_files->item( lb_created_files->count() - 1 ) );
      lb_files->addItem( name );
      lb_files->scrollToItem( lb_files->item( lb_files->count() - 1 ) );
      created_files_not_saved[ name ] = true;
      last_created_file = name;

      f_pos       [ name ] = f_qs.size();
      f_qs_string [ name ] = f_qs_string[ solution ];
      f_qs        [ name ] = f_qs       [ solution ];
      f_Is        [ name ] = I;
      f_errors    [ name ] = e;
      f_header    [ name ] = QString( " Buffer subtracted: %1 - 1 * %2%3" )
         .arg( solution )
         .arg( buffer )
         .arg( non_positive ? QString( ", %1 non-positive points left as they are" ).arg( non_positive ) : QString( "" ) );
      copy_psv_I0se( name, solution );
      set_created_conc( name, concs.count( solution ) ? concs[ solution ] : 0e0 );
      if ( concs.count( solution ) && concs[ solution ] != 0e0 )
      {
         f_conc[ name ] = concs[ solution ];
      }
      made++;
   }
   editor_msg( "black", QString( us_tr( "Subtract: the buffer %1 subtracted from %2 curve%3" ) )
               .arg( buffer ).arg( made ).arg( made == 1 ? "" : "s" ) );
   if ( plot_dist_zoomer )
   {
      delete plot_dist_zoomer;
      plot_dist_zoomer = (ScrollZoomer *) 0;
   }
   plot_files();
   update_enables();
}

// a curve that the SAS window scaled to another one is not on its original scale any more: said when it arrives here, and
// kept as its description, which is written into its header if it is saved
void US_Hydrodyn_Saxs_Buffer::set_scaling( QString name, QString scaling )
{
   if ( scaling.isEmpty() )
   {
      f_header.erase( name );
      return;
   }
   f_header[ name ] = scaling;
   editor_msg( "dark red", QString( us_tr( "%1 was scaled to another curve in the SAS window:%2" ) ).arg( name ).arg( scaling ) );
}

void US_Hydrodyn_Saxs_Buffer::add_plot( QString           name,
                                        vector < double > q,
                                        vector < double > I,
                                        double            conc,
                                        double            psv,
                                        double            I0se,
                                        QString           scaling )
{
   vector < double > errors( I.size() );
   for ( unsigned int i = 0; i < ( unsigned int ) errors.size(); i++ )
   {
      errors[ i ] = 0e0;
   }
   add_plot( name, q, I, errors, conc, psv, I0se, scaling );
}

void US_Hydrodyn_Saxs_Buffer::add_plot( QString           name,
                                        vector < double > q,
                                        vector < double > I,
                                        vector < double > errors,
                                        double            conc,
                                        double            psv,
                                        double            I0se,
                                        QString           scaling )
{
   name.replace( QRegularExpression( "(\\s+|\"|'|\\/|\\.)" ), "_" );
   
   QString bsub_name = name;
   unsigned int ext = 0;

   map < QString, bool > current_files;

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      QString this_file = lb_files->item( i )->text();
      current_files[ this_file ] = true;
   }

   while ( current_files.count( bsub_name ) )
   {
      bsub_name = name + QString( "-%1" ).arg( ++ext );
   }

   vector < QString > q_string( q.size() );
   for ( unsigned int i = 0; i < ( unsigned int ) q_string.size(); i++ )
   {
      q_string[ i ] = QString( "%1" ).arg( q[ i ] );
   }
   
   lb_created_files->addItem( bsub_name );
   lb_created_files->scrollToItem( lb_created_files->item( lb_created_files->count() - 1 ) );
   lb_files->addItem( bsub_name );
   lb_files->scrollToItem( lb_files->item( lb_files->count() - 1 ) );
   created_files_not_saved[ bsub_name ] = true;
   last_created_file = bsub_name;
   
   f_pos       [ bsub_name ] = f_qs.size();
   f_qs_string [ bsub_name ] = q_string;
   f_qs        [ bsub_name ] = q;
   f_Is        [ bsub_name ] = I;
   f_errors    [ bsub_name ] = errors;

   // the concentration, PSV and I0se the sending window holds for the curve, as a file header would give them
   if ( conc > 0e0 )
   {
      f_conc[ bsub_name ] = conc;
   } else {
      f_conc.erase( bsub_name );
   }
   if ( psv > 0e0 )
   {
      f_psv[ bsub_name ] = psv;
   } else {
      f_psv.erase( bsub_name );
   }
   if ( I0se > 0e0 )
   {
      f_I0se[ bsub_name ] = I0se;
   } else {
      f_I0se.erase( bsub_name );
   }
   set_created_conc( bsub_name, conc > 0e0 ? conc : 0e0 );
   set_scaling( bsub_name, scaling );

   // we could check if it has changed and then delete
   if ( plot_dist_zoomer )
   {
      delete plot_dist_zoomer;
      plot_dist_zoomer = (ScrollZoomer *) 0;
   }
   plot_files();
   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::run_one_divide()
{
   // subtract buffer
   QString buffer   = lbl_buffer  ->text();
   QString solution = lbl_signal  ->text();
   QString empty    = lbl_empty   ->text();
   last_created_file = "";

   map < QString, bool > current_files;

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      QString this_file = lb_files->item( i )->text();
      current_files[ this_file ] = true;
   }

   if ( !current_files.count( buffer ) )
   {
      editor_msg( "red", QString( us_tr( "Error: no data found for buffer %1" ) ).arg( buffer ) );
      return;
   } 

   if ( !current_files.count( solution ) )
   {
      editor_msg( "red", QString( us_tr( "Error: no data found for solution %1" ) ).arg( solution ) );
      return;
   } 

   if ( !empty.isEmpty() && !current_files.count( empty ) )
   {
      editor_msg( "red", QString( us_tr( "Error: no data found for blank %1" ) ).arg( empty ) );
      return;
   } 

   if ( f_qs[ buffer ].size() != f_qs[ solution ].size() ||
        ( !empty.isEmpty() && f_qs[ buffer ].size() != f_qs[ empty ].size() ) )
   {
      editor_msg( "red", us_tr( "Error: incompatible grids, the files selected do not have the same number of points" ) );
      return;
   }

   vector < QString > bsub_q_string = f_qs_string [ solution ];
   vector < double >  bsub_q        = f_qs        [ solution ];
   vector < double >  bsub_I        = f_Is        [ solution ];
   vector < double >  bsub_error    = f_errors    [ solution ];

   bool solution_has_errors = f_errors[ solution ].size();
   bool buffer_has_errors   = f_errors[ buffer   ].size();
   bool empty_has_errors    = !empty.isEmpty() && f_errors[ empty ].size();

   for ( unsigned int j = 0; j < f_Is[ buffer ].size(); j++ )
   {
      if ( fabs( bsub_q[ j ] - f_qs[ buffer ][ j ] ) > Q_VAL_TOL ||
           ( !empty.isEmpty() && bsub_q[ j ] != f_qs[ empty ][ j ] ) )
      {
         editor_msg( "red", us_tr( "Error: incompatible grids, the q values differ between selected files" ) );
         return;
      }
   }
   
   // determine parameters
   bool use_alpha = ((QCheckBox *)(t_csv->cellWidget( 0, 1 )))->isChecked();
   bool use_psv   = ((QCheckBox *)(t_csv->cellWidget( 1, 1 )))->isChecked();

   if ( ( !use_alpha && !use_psv ) || ( use_alpha && use_psv ) )
   {
      editor_msg( "red", us_tr( "Internal error: both alpha & psv methods active" ) );
      return;
   }

   if ( ( use_alpha && t_csv->item( 0, 6 )->text().isEmpty() ) ||
        ( use_psv && ( t_csv->item( 1, 6 )->text().isEmpty() ||
                       t_csv->item( 2, 6 )->text().isEmpty() ) ) )
   {
      editor_msg( "red", us_tr( "Internal error: method selected does not have current values" ) );
      return;
   }
      
   double alpha  = t_csv->item( 0, 6 )->text().toDouble();
   double psv    = t_csv->item( 1, 6 )->text().toDouble();
   double gamma  = t_csv->item( 2, 6 )->text().toDouble();

   map < QString, double > concs = current_concs();
   double this_conc = concs.count( solution ) ? concs[ solution ] : 0e0;

   QString msg;
   QString tag;

   if ( use_psv )
   {
      if ( !concs.count( solution ) || concs[ solution ] == 0e0 )
      {
         editor_msg( "dark red", us_tr( "Warning: the solution has zero concentration" ) );
      }
         
      alpha = 1e0 - gamma * this_conc * psv / 1000;
      msg = QString( us_tr( "alpha %1 gamma %2 conc %3 psv %4" ) )
         .arg( alpha )
         .arg( gamma )
         .arg( this_conc )
         .arg( psv );
   } else {
      msg = QString( us_tr( "alpha %1" ) ).arg( alpha );
   }

   // assuming zero covariance for now
   if ( buffer_has_errors && !solution_has_errors )
   {
      editor_msg( "dark red", us_tr( "Warning: the buffer has errors defined but not the solution" ) );
      
      bsub_error = f_errors[ buffer ];
   } else {
      if ( !buffer_has_errors && !solution_has_errors && empty_has_errors )
      {
         // this is a strange case
         editor_msg( "dark red", us_tr( "Warning: the blank has errors defined but not the solution or buffer!" ) );
         bsub_error = f_errors[ empty ];
      }
   }

   for ( unsigned int i = 0; i < bsub_q.size(); i++ )
   {
      // the sd of a ratio R = S / ( alpha B ): dR/dS = 1 / ( alpha B ), dR/dB = - R / B
      double alpha_B = alpha * f_Is[ buffer ][ i ];
      bsub_I[ i ] /= alpha_B;
      if ( solution_has_errors || buffer_has_errors )
      {
         double var = 0e0;
         if ( solution_has_errors )
         {
            var += f_errors[ solution ][ i ] * f_errors[ solution ][ i ] / ( alpha_B * alpha_B );
         }
         if ( buffer_has_errors )
         {
            double dR = bsub_I[ i ] * f_errors[ buffer ][ i ] / f_Is[ buffer ][ i ];
            var += dR * dR;
         }
         bsub_error[ i ] = sqrt( var );
      }

      if ( !empty.isEmpty() )
      {
         bsub_I[ i ] -= ( 1e0 - alpha ) * f_Is[ empty ][ i ];
         if ( ( buffer_has_errors || solution_has_errors ) && empty_has_errors )
         {
            bsub_error[ i ] = sqrt( bsub_error[ i ] * bsub_error[ i ] +
                                    ( 1e0 - alpha ) * ( 1e0 - alpha )
                                    * f_errors[ empty ][ i ] * f_errors[ empty ][ i ] );
         }
      }
   }         

   // ok now we have a bsub!
   bool         any_negative   = false;
   unsigned int negative_pos   = 0;
   unsigned int negative_count = 0;
   double       minimum_positive = bsub_I[ 0 ];
   QString      np_note;

   for ( unsigned int i = 0; i < bsub_I.size(); i++ )
   {
      if ( minimum_positive > bsub_I[ i ] )
      {
         minimum_positive = bsub_I[ i ];
      }
      if ( bsub_I[ i ] <= 0e0 )
      {
         negative_count++;
         if ( !any_negative )
         {
            negative_pos = i;
            any_negative = true;
         }
      }
   }

   if ( any_negative )
   {
      int result;
      if ( rb_np_crop->isChecked() )
      {
         editor_msg( "dark red", QString( us_tr( "Warning: non-positive values caused cropping at q = %1" ) ).arg( bsub_q[ negative_pos ] ) );
         result = 0;
      }
      if ( rb_np_min->isChecked() )
      {
         editor_msg( "dark red", QString( us_tr( "Warning: non-positive values caused %1 minimum values set" ) ).arg( negative_count ) );
         result = 1;
      }
      if ( rb_np_ignore->isChecked() )
      {
         editor_msg( "dark red", QString( us_tr( "Warning: %1 non-positive values ignored" ) ).arg( negative_count ) );
         result = 2;
      }
      if ( rb_np_ask->isChecked() )
      {
         result = QMessageBox::warning(this, 
                                       title,
                                       QString( us_tr( "Please note:\n\n"
                                                    "The buffer subtraction causes %1 points be non-positive\n"
                                                    "Starting at a q value of %2\n\n"
                                                    "What would you like to do?\n" ) )
                                       .arg( negative_count )
                                       .arg( bsub_q[ negative_pos ] ),
                                       us_tr( "&Crop the data" ), 
                                       us_tr( "&Set to the minimum positive value" ), 
                                       us_tr( "&Leave them negative or zero" ), 
                                       0, // Stop == button 0
                                       0 // Escape == button 0
                                       );
      }
         
      switch( result )
      {
      case 0 : // crop
         {
            if ( negative_pos < 2 )
            {
               if ( rb_np_ask->isChecked() )
               {
                  QMessageBox::warning(this, 
                                       title,
                                       us_tr("Insufficient data left after cropping"));
               } else {
                  editor_msg( "red", us_tr( "Notice: Cropping left nothing" ) );
               }
               return;
            }
               
            np_note = QString( ", %1 non-positive points, cropped from q %2" ).arg( negative_count ).arg( bsub_q[ negative_pos ] );
            bsub_q_string.resize( negative_pos );
            bsub_q       .resize( negative_pos );
            bsub_I       .resize( negative_pos );
            if ( bsub_error.size() )
            {
               bsub_error.resize( negative_pos );
            }
         }
         break;
      case 1 : // use absolute value
         np_note = QString( ", %1 non-positive points set to %2" ).arg( negative_count ).arg( minimum_positive );
         for ( unsigned int i = 0; i < bsub_I.size(); i++ )
         {
            if ( bsub_I[ i ] <= 0e0 )
            {
               bsub_I[ i ] = minimum_positive;
            }
         }
         break;
      case 2 : // ignore
         np_note = QString( ", %1 non-positive points left as they are" ).arg( negative_count );
         break;
      }
   }

   QString head = solution + QString( "_bdiv_a%1" ).arg( alpha ).replace( ".", "_" );
   unsigned int ext = 0;

   QString bsub_name = head;

   while ( current_files.count( bsub_name ) )
   {
      bsub_name = head + QString( "-%1" ).arg( ++ext );
   }

   lb_created_files->addItem( bsub_name );
   lb_created_files->scrollToItem( lb_created_files->item( lb_created_files->count() - 1 ) );
   lb_files->addItem( bsub_name );
   lb_files->scrollToItem( lb_files->item( lb_files->count() - 1 ) );
   created_files_not_saved[ bsub_name ] = true;
   last_created_file = bsub_name;
   
   f_pos       [ bsub_name ] = f_qs.size();
   f_qs_string [ bsub_name ] = bsub_q_string;
   f_qs        [ bsub_name ] = bsub_q;
   f_Is        [ bsub_name ] = bsub_I;
   f_errors    [ bsub_name ] = bsub_error;
   f_header    [ bsub_name ] = QString( " Buffer divided: %1 / ( %2 * %3 )%4%5%6" )
      .arg( solution )
      .arg( alpha )
      .arg( buffer )
      .arg( empty.isEmpty() ? QString( "" ) : QString( " - %1 * %2" ).arg( 1e0 - alpha ).arg( empty ) )
      .arg( use_psv ? QString( ", alpha from gamma %1, conc %2, psv %3" ).arg( gamma ).arg( this_conc ).arg( psv ) : QString( "" ) )
      .arg( np_note );
   copy_psv_I0se( bsub_name, solution );

   if ( shared_on && ( solution_has_errors || buffer_has_errors ) )
   {
      // dividing every selected file by the same buffer: this curve's own variance and its derivatives with
      // respect to the buffer and blank, for the average of the curves made (shared_mean_var())
      unsigned int n = bsub_q.size();
      vector < double > own_var ( n, 0e0 );
      vector < double > d_buffer( n, 0e0 );
      for ( unsigned int i = 0; i < n; i++ )
      {
         double alpha_B = alpha * f_Is[ buffer ][ i ];
         if ( solution_has_errors )
         {
            own_var[ i ] = f_errors[ solution ][ i ] * f_errors[ solution ][ i ] / ( alpha_B * alpha_B );
         }
         d_buffer[ i ] = - f_Is[ solution ][ i ] / ( alpha_B * f_Is[ buffer ][ i ] );
      }
      map < QString, vector < double > > d;
      if ( buffer_has_errors )
      {
         d[ buffer ]         = d_buffer;
         shared_sd[ buffer ] = f_errors[ buffer ];
      }
      if ( empty_has_errors )
      {
         d[ empty ]         = vector < double >( n, alpha - 1e0 );
         shared_sd[ empty ] = f_errors[ empty ];
      }
      shared_own_var[ bsub_name ] = own_var;
      shared_d      [ bsub_name ] = d;
   }
   
   // we could check if it has changed and then delete
   if ( plot_dist_zoomer )
   {
      delete plot_dist_zoomer;
      plot_dist_zoomer = (ScrollZoomer *) 0;
   }
   plot_files();

   update_csv_conc();
   for ( unsigned int i = 0; i < csv_conc.data.size(); i++ )
   {
      if ( csv_conc.data[ i ].size() > 1 &&
           csv_conc.data[ i ][ 0 ] == bsub_name )
      {
         csv_conc.data[ i ][ 1 ] = QString( "%1" ).arg( this_conc );
      }
   }

   if ( conc_widget )
   {
      conc_window->refresh( csv_conc );
   }

   if ( !running )
   {
      update_enables();
   }
}

void US_Hydrodyn_Saxs_Buffer::crop_zero()
{
   // delete points < zero of selected curves

   if ( QMessageBox::Ok != 
        QMessageBox::warning(
                             this,
                             this->windowTitle() + us_tr(": Crop zeros" ),
                             us_tr(
                                "Noisy intensity data that sometimes get negative values are physically meaningful.\n"
                                "The curves are a subtraction between two positive and very close intensity curves." ),
                             QMessageBox::Ok,
                             QMessageBox::Cancel | QMessageBox::Default
                             ) )
   {
      return;
   }

   map < QString, bool > selected_files;

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         QString this_file = lb_files->item( i )->text();

         vector < QString > new_q_string;
         vector < double > new_q;
         vector < double > new_I;
         vector < double > new_errors;

         bool has_errors  = f_errors[ this_file ].size();

         if ( f_qs.count( this_file ) &&
              f_Is.count( this_file ) )
         {
            for ( unsigned int i = 0; i < f_qs[ this_file ].size(); i++ )
            {
               if ( f_Is[ this_file ][ i ] > 0e0 )
               {
                  // the q strings are what save_file() writes, so they must lose the same points
                  if ( i < f_qs_string[ this_file ].size() )
                  {
                     new_q_string.push_back( f_qs_string[ this_file ][ i ] );
                  }
                  new_q.push_back( f_qs[ this_file ][ i ] );
                  new_I.push_back( f_Is[ this_file ][ i ] );
                  if ( has_errors )
                  {
                     new_errors.push_back( f_errors[ this_file ][ i ] );
                  }
               }
            }
            // a changed file is not saved any more
            if ( new_q.size() != f_qs[ this_file ].size() )
            {
               to_created( this_file );
            }
            f_qs_string[ this_file ] = new_q_string;
            f_qs    [ this_file ] = new_q;
            f_Is    [ this_file ] = new_I;
            f_errors[ this_file ] = new_errors;
         }
      }
   }
      
   // we could check if it has changed and then delete
   if ( plot_dist_zoomer )
   {
      delete plot_dist_zoomer;
      plot_dist_zoomer = (ScrollZoomer *) 0;
   }
   plot_files();
}

void US_Hydrodyn_Saxs_Buffer::adjust_wheel( double pos )
{
   cout << QString("pos is now %1\n").arg(pos);

   if ( le_join_offset->hasFocus() )
   {
      cout << "aw: join offset\n";
      le_last_focus = le_join_offset;
   }
   if ( le_join_mult->hasFocus() )
   {
      cout << "aw: join mult\n";
      le_last_focus = le_join_mult;
   }
   if ( le_join_start->hasFocus() )
   {
      cout << "aw: join start\n";
      le_last_focus = le_join_start;
   }
   if ( le_join_point->hasFocus() )
   {
      cout << "aw: join point\n";
      le_last_focus = le_join_point;
   }
   if ( le_join_end->hasFocus() )
   {
      cout << "aw: join end\n";
      le_last_focus = le_join_end;
   }

   if ( !le_last_focus )
   {
      return;
   }

   le_last_focus->setText( QString( "%1" ).arg( pos ) );

   lbl_wheel_pos->setText( QString( "%1" ).arg( pos ) );

}

void US_Hydrodyn_Saxs_Buffer::join_offset_focus( bool hasFocus )
{
   cout << QString( "join_offset_focus %1\n" ).arg( hasFocus ? "true" : "false" );
   if ( hasFocus )
   {
      le_last_focus = le_join_offset;
      disconnect( qwtw_wheel, SIGNAL( valueChanged( double ) ), 0, 0 );
      qwtw_wheel->setRange( join_offset_start, join_offset_end); qwtw_wheel->setSingleStep( join_offset_delta );
      connect( qwtw_wheel, SIGNAL( valueChanged( double ) ), SLOT( adjust_wheel( double ) ) );
      qwtw_wheel->setValue( le_join_offset->text().toDouble() );
      qwtw_wheel->setEnabled( true );
   }
}

void US_Hydrodyn_Saxs_Buffer::join_mult_focus( bool hasFocus )
{
   cout << QString( "join_mult_focus %1\n" ).arg( hasFocus ? "true" : "false" );
   if ( hasFocus )
   {
      le_last_focus = le_join_mult;
      disconnect( qwtw_wheel, SIGNAL( valueChanged( double ) ), 0, 0 );
      qwtw_wheel->setRange( join_mult_start, join_mult_end); qwtw_wheel->setSingleStep( join_mult_delta );
      connect( qwtw_wheel, SIGNAL( valueChanged( double ) ), SLOT( adjust_wheel( double ) ) );
      qwtw_wheel->setValue( le_join_mult->text().toDouble() );
      qwtw_wheel->setEnabled( true );
   }
}

void US_Hydrodyn_Saxs_Buffer::join_start_focus( bool hasFocus )
{
   cout << QString( "join_start_focus %1\n" ).arg( hasFocus ? "true" : "false" );
   if ( hasFocus )
   {
      le_last_focus = le_join_start;
      disconnect( qwtw_wheel, SIGNAL( valueChanged( double ) ), 0, 0 );
      qwtw_wheel->setRange( join_low_q, join_high_q); qwtw_wheel->setSingleStep( 0.00005 );
      connect( qwtw_wheel, SIGNAL( valueChanged( double ) ), SLOT( adjust_wheel( double ) ) );
      qwtw_wheel->setValue( le_join_start->text().toDouble() );
      qwtw_wheel->setEnabled( true );
   }
}

void US_Hydrodyn_Saxs_Buffer::join_point_focus( bool hasFocus )
{
   cout << QString( "join_point_focus %1\n" ).arg( hasFocus ? "true" : "false" );
   if ( hasFocus )
   {
      le_last_focus = le_join_point;
      disconnect( qwtw_wheel, SIGNAL( valueChanged( double ) ), 0, 0 );
      qwtw_wheel->setRange( join_low_q, join_high_q); qwtw_wheel->setSingleStep( 0.00005 );
      connect( qwtw_wheel, SIGNAL( valueChanged( double ) ), SLOT( adjust_wheel( double ) ) );
      qwtw_wheel->setValue( le_join_point->text().toDouble() );
      qwtw_wheel->setEnabled( true );
   }
}

void US_Hydrodyn_Saxs_Buffer::join_end_focus( bool hasFocus )
{
   cout << QString( "join_end_focus %1\n" ).arg( hasFocus ? "true" : "false" );
   if ( hasFocus )
   {
      le_last_focus = le_join_end;
      disconnect( qwtw_wheel, SIGNAL( valueChanged( double ) ), 0, 0 );
      qwtw_wheel->setRange( join_low_q, join_high_q); qwtw_wheel->setSingleStep( 0.00005 );
      connect( qwtw_wheel, SIGNAL( valueChanged( double ) ), SLOT( adjust_wheel( double ) ) );
      qwtw_wheel->setValue( le_join_end->text().toDouble() );
      qwtw_wheel->setEnabled( true );
   }
}


void US_Hydrodyn_Saxs_Buffer::wheel_cancel()
{
   lbl_wheel_pos->setText( QString( "%1" ).arg( 0 ) );
#if QT_VERSION < 0x040000
   plot_dist->setCurveData( wheel_curve, 
                            /* cb_guinier->isChecked() ? (double *)&(plotted_q2[p][0]) : */
                            (double *)&( f_qs[ wheel_file ][ 0 ] ),
                            (double *)&( f_Is[ wheel_file ][ 0 ] ),
                            f_qs[ wheel_file ].size()
                            );
   plot_dist->setCurveData( join_curve, 
                            /* cb_guinier->isChecked() ? (double *)&(plotted_q2[p][0]) : */
                            (double *)&( f_qs[ join_file ][ 0 ] ),
                            (double *)&( f_Is[ join_file ][ 0 ] ),
                            f_qs[ join_file ].size()
                            );
#else
   wheel_curve->setSamples(
                        /* cb_guinier->isChecked() ?
                           (double *)&(plotted_q2[p][0]) : */
                        (double *)&( f_qs[ wheel_file ][ 0 ] ),
                        (double *)&( f_Is[ wheel_file ][ 0 ] ),
                        f_qs[ wheel_file ].size()
                        );
   join_curve->setSamples(
                       /* cb_guinier->isChecked() ?
                          (double *)&(plotted_q2[p][0]) : */
                       (double *)&( f_qs[ join_file ][ 0 ] ),
                       (double *)&( f_Is[ join_file ][ 0 ] ),
                       f_qs[ join_file ].size()
                        );
#endif

   join_delete_markers();

   if ( plotted_curves.count( wheel_file ) &&
        f_pos.count( wheel_file ) )
   {
#if QT_VERSION < 0x040000
      plot_dist->setCurvePen( plotted_curves[ wheel_file ], QPen( plot_colors[ f_pos[ wheel_file ] % plot_colors.size()], pen_width, SolidLine));
#else
      plotted_curves[ wheel_file ]->setPen( QPen( plot_colors[ f_pos[ wheel_file ] % plot_colors.size() ], pen_width, Qt::SolidLine ) );
#endif
   }

   if ( plotted_curves.count( join_file ) &&
        f_pos.count( join_file ) )
   {
#if QT_VERSION < 0x040000
      plot_dist->setCurvePen( plotted_curves[ join_file ], QPen( plot_colors[ f_pos[ join_file ] % plot_colors.size()], pen_width, SolidLine));
#else
      plotted_curves[ join_file ]->setPen( QPen( plot_colors[ f_pos[ join_file ] % plot_colors.size() ], pen_width, Qt::SolidLine ) );
#endif
   }

   plot_dist->replot();

   disable_all();

   qwtw_wheel            ->setEnabled( false );
   pb_wheel_save         ->setEnabled( false );
   pb_wheel_cancel       ->setEnabled( false );

   pb_add_files          ->setEnabled( true );

   lb_files              ->setEnabled( true );
   lb_created_files      ->setEnabled( true );

   running               = false;

   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::join_offset_text( const QString & text )
{
   if ( !wheel_is_pressed && qwtw_wheel->value() != text.toDouble() )
   {
      qwtw_wheel->setValue( text.toDouble() );
   }
   join_do_replot();
}

void US_Hydrodyn_Saxs_Buffer::join_do_replot()
{
   vector < double > offset_I = f_Is[ join_adjust_lowq ? wheel_file : join_file ];
   double pos  = le_join_offset->text().toDouble();
   double mult = le_join_mult  ->text().toDouble();
   for ( unsigned int i = 0; i < ( unsigned int ) offset_I.size(); i++ )
   {
      offset_I[ i ] = mult * offset_I[ i ] + pos;
   }
#if QT_VERSION < 0x040000
   plot_dist->setCurveData( join_adjust_lowq ? wheel_curve : join_curve, 
                            /* cb_guinier->isChecked() ? (double *)&(plotted_q2[p][0]) : */
                            (double *)&( f_qs[ wheel_file ][ 0 ] ),
                            (double *)&( offset_I[ 0 ] ),
                            offset_I.size()
                            );
#else
   ( join_adjust_lowq ? wheel_curve : join_curve )->setSamples(
                                                            /* cb_guinier->isChecked() ?
                                                               (double *)&(plotted_q2[p][0]) : */
                                                            (double *)&( f_qs[ wheel_file ][ 0 ] ),
                                                            (double *)&( offset_I[ 0 ] ),
                                                            offset_I.size()
                                                            );
#endif
   plot_dist->replot();
}


void US_Hydrodyn_Saxs_Buffer::join_mult_text( const QString & text )
{
   if ( !wheel_is_pressed && qwtw_wheel->value() != text.toDouble() )
   {
      qwtw_wheel->setValue( text.toDouble() );
   }
   join_do_replot();
}

void US_Hydrodyn_Saxs_Buffer::join_start_text( const QString & text )
{
#if QT_VERSION < 0x040000
   plot_dist->setMarkerPos( plotted_markers[ 0 ], text.toDouble(), 0e0 );
#else
   plotted_markers[ 0 ]->setXValue( text.toDouble() );
#endif
   if ( !wheel_is_pressed && qwtw_wheel->value() != text.toDouble() )
   {
      qwtw_wheel->setValue( text.toDouble() );
   }
   replot_join();
   plot_dist->replot();
}

void US_Hydrodyn_Saxs_Buffer::join_point_text( const QString & text )
{
#if QT_VERSION < 0x040000
   plot_dist->setMarkerPos( plotted_markers[ 1 ], text.toDouble(), 0e0 );
#else
   plotted_markers[ 1 ]->setXValue( text.toDouble() );
#endif
   if ( !wheel_is_pressed && qwtw_wheel->value() != text.toDouble() )
   {
      qwtw_wheel->setValue( text.toDouble() );
   }
   replot_join();
   plot_dist->replot();
}

void US_Hydrodyn_Saxs_Buffer::join_end_text( const QString & text )
{
#if QT_VERSION < 0x040000
   plot_dist->setMarkerPos( plotted_markers[ 2 ], text.toDouble(), 0e0 );
#else
   plotted_markers[ 2 ]->setXValue( text.toDouble() );
#endif
   if ( !wheel_is_pressed && qwtw_wheel->value() != text.toDouble() )
   {
      qwtw_wheel->setValue( text.toDouble() );
   }
   replot_join();
   plot_dist->replot();
}


void US_Hydrodyn_Saxs_Buffer::disable_all()
{
   pb_similar_files      ->setEnabled( false );
   pb_conc               ->setEnabled( false );
   pb_psv_i0             ->setEnabled( false );
   pb_clear_files        ->setEnabled( false );
   pb_subtract_buffer    ->setEnabled( false );
   pb_frames             ->setEnabled( false );
   pb_asum               ->setEnabled( false );
   pb_noise              ->setEnabled( false );
   pb_avg                ->setEnabled( false );
   pb_normalize          ->setEnabled( false );
   pb_conc_avg           ->setEnabled( false );
   pb_check_dilutions    ->setEnabled( false );
   pb_upturn             ->setEnabled( false );
   pb_set_buffer         ->setEnabled( false );
   pb_set_signal         ->setEnabled( false );
   pb_set_empty          ->setEnabled( false );
   pb_select_all         ->setEnabled( false );
   pb_invert             ->setEnabled( false );
   // pb_join               ->setEnabled( false );
   // pb_adjacent           ->setEnabled( false );
   pb_select_nth         ->setEnabled( false );
   pb_to_saxs            ->setEnabled( false );
   pb_view               ->setEnabled( false );
   pb_rescale            ->setEnabled( false );
   pb_select_all_created ->setEnabled( false );
   pb_adjacent_created   ->setEnabled( false );
   pb_save_created_csv   ->setEnabled( false );
   pb_save_created       ->setEnabled( false );
   pb_show_created       ->setEnabled( false );
   pb_show_only_created  ->setEnabled( false );
   pb_select_vis         ->setEnabled( false );
   pb_remove_vis         ->setEnabled( false ); 
   pb_crop_common        ->setEnabled( false ); 
   pb_crop_vis           ->setEnabled( false ); 
   pb_crop_zero          ->setEnabled( false ); 
   pb_crop_left          ->setEnabled( false ); 
   pb_crop_undo          ->setEnabled( false );
   pb_crop_right         ->setEnabled( false ); 
   pb_legend             ->setEnabled( false );
   pb_width              ->setEnabled( false );
   pb_axis_x             ->setEnabled( false );
   pb_axis_y             ->setEnabled( false );
   pb_add_files          ->setEnabled( false );

   lb_files              ->setEnabled( false );
   lb_created_files      ->setEnabled( false );

   qwtw_wheel            ->setEnabled( false );
   pb_wheel_save         ->setEnabled( false );
   pb_wheel_cancel       ->setEnabled( false );

   pb_join_start         ->setEnabled( false );
   pb_join_swap          ->setEnabled( false );
   le_join_offset        ->setEnabled( false );
   le_join_mult          ->setEnabled( false );
   le_join_start         ->setEnabled( false );
   le_join_point         ->setEnabled( false );
   le_join_end           ->setEnabled( false );
   pb_join_fit_scaling   ->setEnabled( false );
   pb_join_fit_linear    ->setEnabled( false );

   pb_color_rotate       ->setEnabled( false );
}


void US_Hydrodyn_Saxs_Buffer::join_enables()
{
   pb_join_start         ->setEnabled( false );
   pb_join_swap          ->setEnabled( true  );
   pb_wheel_cancel       ->setEnabled( true  );
   pb_wheel_save         ->setEnabled( true  );
   le_join_offset        ->setEnabled( true  );
   le_join_mult          ->setEnabled( true  );
   le_join_start         ->setEnabled( true  );
   le_join_point         ->setEnabled( true  );
   le_join_end           ->setEnabled( true  );
   pb_join_fit_scaling   ->setEnabled( true  );
   // pb_join_fit_linear    ->setEnabled( true  );
   qwtw_wheel            ->setEnabled( 
                                      le_join_offset->hasFocus() || 
                                      le_join_mult  ->hasFocus() || 
                                      le_join_start ->hasFocus() || 
                                      le_join_point ->hasFocus() || 
                                      le_join_end   ->hasFocus() 
                                      );
}

void US_Hydrodyn_Saxs_Buffer::join_fit_linear()
{
   // needs common grid or interpolation!

   vector < double > wheel_t;
   vector < double > wheel_y;
   vector < double > wheel_e;

   vector < double > join_t;
   vector < double > join_y;
   vector < double > join_e;

   double join_start = le_join_start->text().toDouble();
   double join_end   = le_join_end  ->text().toDouble();

   bool use_errors = 
      f_errors.count( join_file ) && 
      f_errors[ join_file ].size() > 0 &&
      f_errors.count( wheel_file ) && 
      f_errors[ wheel_file ].size() > 0;

   for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ wheel_file ].size(); i++ )
   {
      if ( f_qs[ wheel_file ][ i ] >= join_start &&
           f_qs[ wheel_file ][ i ] <= join_end )
      {
         wheel_t.push_back( f_qs[ wheel_file ][ i ] );
         wheel_y.push_back( f_Is[ wheel_file ][ i ] );
         if ( use_errors )
         {
            wheel_e.push_back( f_errors[ wheel_file ][ i ] );
         }
      }
   }

   for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ join_file ].size(); i++ )
   {
      if ( f_qs[ join_file ][ i ] >= join_start &&
           f_qs[ join_file ][ i ] <= join_end )
      {
         join_t.push_back( f_qs[ join_file ][ i ] );
         join_y.push_back( f_Is[ join_file ][ i ] );
         if ( use_errors )
         {
            join_e.push_back( f_errors[ join_file ][ i ] );
         }
      }
   }

   if ( wheel_t != join_t )
   {
      editor_msg( "red", "not yet supported: incompatible grids" );
      return;
   }

   US_Saxs_Util usu;
   double a;
   double b;
   double siga;
   double sigb;
   double chi2;

   usu.linear_fit( wheel_y, join_y, a, b, siga, sigb, chi2 );
   le_join_offset->setText( QString( "%1" ).arg( a ) );
   le_join_mult  ->setText( QString( "%1" ).arg( b ) );

   replot_join();
}

void US_Hydrodyn_Saxs_Buffer::join_fit_scaling()
{
   // needs common grid or interpolation!

   vector < double > wheel_t;
   vector < double > wheel_y;
   vector < double > wheel_e;

   vector < double > join_t;
   vector < double > join_y;
   vector < double > join_e;

   double join_start = le_join_start->text().toDouble();
   double join_end   = le_join_end  ->text().toDouble();

   bool use_errors = 
      f_errors.count( join_file ) && 
      f_errors[ join_file ].size() > 0 &&
      f_errors.count( wheel_file ) && 
      f_errors[ wheel_file ].size() > 0;

   for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ wheel_file ].size(); i++ )
   {
      if ( f_qs[ wheel_file ][ i ] >= join_start &&
           f_qs[ wheel_file ][ i ] <= join_end )
      {
         wheel_t.push_back( f_qs[ wheel_file ][ i ] );
         wheel_y.push_back( f_Is[ wheel_file ][ i ] );
         if ( use_errors )
         {
            wheel_e.push_back( f_errors[ wheel_file ][ i ] );
         }
      }
   }

   for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ join_file ].size(); i++ )
   {
      if ( f_qs[ join_file ][ i ] >= join_start &&
           f_qs[ join_file ][ i ] <= join_end )
      {
         join_t.push_back( f_qs[ join_file ][ i ] );
         join_y.push_back( f_Is[ join_file ][ i ] );
         if ( use_errors )
         {
            join_e.push_back( f_errors[ join_file ][ i ] );
         }
      }
   }

   if ( wheel_t != join_t )
   {
      editor_msg( "red", "not yet supported: incompatible grids" );
      return;
   }

   US_Saxs_Util usu;
   double a;
   double chi2;

   if ( join_adjust_lowq )
   {
      if ( use_errors )
      {
         if ( !usu.scaling_fit( wheel_y, join_y, wheel_e, a, chi2 ) )
         {
            editor_msg( "red", "not Fit error: " + usu.errormsg );
            return;
         }
         
      } else {
         if ( !usu.scaling_fit( wheel_y, join_y, a, chi2 ) )
         {
            editor_msg( "red", "not Fit error: " + usu.errormsg );
            return;
         }
      }
   } else {
      if ( use_errors )
      {
         if ( !usu.scaling_fit( join_y, wheel_y, join_e, a, chi2 ) )
         {
            editor_msg( "red", "not Fit error: " + usu.errormsg );
            return;
         }
         
      } else {
         if ( !usu.scaling_fit( join_y, wheel_y, a, chi2 ) )
         {
            editor_msg( "red", "not Fit error: " + usu.errormsg );
            return;
         }
      }
   }

   le_join_offset->setText( "0" );
   le_join_mult  ->setText( QString( "%1" ).arg( a ) );

   replot_join();
}

void US_Hydrodyn_Saxs_Buffer::join_swap()
{

#if QT_VERSION < 0x040000
   plot_dist->setCurveData( wheel_curve, 
                            /* cb_guinier->isChecked() ? (double *)&(plotted_q2[p][0]) : */
                            (double *)&( f_qs[ wheel_file ][ 0 ] ),
                            (double *)&( f_Is[ wheel_file ][ 0 ] ),
                            f_qs[ wheel_file ].size()
                            );
   plot_dist->setCurveData( join_curve, 
                            /* cb_guinier->isChecked() ? (double *)&(plotted_q2[p][0]) : */
                            (double *)&( f_qs[ join_file ][ 0 ] ),
                            (double *)&( f_Is[ join_file ][ 0 ] ),
                            f_qs[ join_file ].size()
                            );
#else
   wheel_curve->setSamples(
                        /* cb_guinier->isChecked() ?
                           (double *)&(plotted_q2[p][0]) : */
                        (double *)&( f_qs[ wheel_file ][ 0 ] ),
                        (double *)&( f_Is[ wheel_file ][ 0 ] ),
                        f_qs[ wheel_file ].size()
                        );
   join_curve->setSamples(
                       /* cb_guinier->isChecked() ?
                          (double *)&(plotted_q2[p][0]) : */
                       (double *)&( f_qs[ join_file ][ 0 ] ),
                       (double *)&( f_Is[ join_file ][ 0 ] ),
                       f_qs[ join_file ].size()
                        );
#endif

   join_adjust_lowq = !join_adjust_lowq;
   pb_join_swap->setText( join_adjust_lowq ? us_tr("Scale high-q") : us_tr("Scale low-q") );
   // disconnect( le_join_offset, SIGNAL( textChanged( const QString & ) ) );
   // disconnect( le_join_mult  , SIGNAL( textChanged( const QString & ) ) );
   le_join_offset->setText( QString( "%1" ).arg( -le_join_offset->text().toDouble() ) );
   le_join_mult  ->setText( QString( "%1" ).arg( 1e0 / le_join_mult->text().toDouble() ) );
   // connect( le_join_offset, SIGNAL( textChanged( const QString & ) ), SLOT( join_offset_text( const QString & ) ) );
   // connect( le_join_mult  , SIGNAL( textChanged( const QString & ) ), SLOT( join_mult_text  ( const QString & ) ) );
   // replot_join();
}

void US_Hydrodyn_Saxs_Buffer::join_set_wheel_range()
{

   // find the range:

   double min_wheel_I = 0e0;
   double max_wheel_I = 0e0;
   double min_join_I  = 0e0;
   double max_join_I  = 0e0;

   bool any_set = false;

   for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ wheel_file ].size(); i++ )
   {
      if ( f_qs[ wheel_file ][ i ] >= join_low_q &&
           f_qs[ wheel_file ][ i ] <= join_high_q )
      {
         if ( !any_set ||  min_wheel_I > f_Is[ wheel_file ][ i ] )
         {
            min_wheel_I = f_Is[ wheel_file ][ i ];
         }           
         if ( !any_set || max_wheel_I < f_Is[ wheel_file ][ i ] )
         {
            max_wheel_I = f_Is[ wheel_file ][ i ];
         }           
         any_set = true;
      }
   }
      
   any_set = false;

   for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ join_file ].size(); i++ )
   {
      if ( f_qs[ join_file ][ i ] >= join_low_q &&
           f_qs[ join_file ][ i ] <= join_high_q )
      {
         if ( !any_set || min_join_I > f_Is[ join_file ][ i ] )
         {
            min_join_I = f_Is[ join_file ][ i ];
         }           
         if ( !any_set || max_join_I < f_Is[ join_file ][ i ] )
         {
            max_join_I = f_Is[ join_file ][ i ];
         }           
         any_set = true;
      }
   }
      
   // maybe recompute based upon range

   if ( join_adjust_lowq )
   {
      join_offset_start = min_join_I - max_wheel_I;
      join_offset_end   = max_join_I - min_wheel_I;
   } else {
      join_offset_start = min_wheel_I - max_join_I;
      join_offset_end   = max_wheel_I - min_join_I;
   }      

   join_offset_delta = ( join_offset_end - join_offset_start ) / 10000000e0;

   join_mult_start = 1e-1;
   join_mult_end   = 1e1;
   join_mult_delta = ( join_mult_end - join_mult_start ) / 10000000e0;

   cout << QString(
                   "join vals:\n"
                   "           join_I %1 %2\n"
                   "          wheel_I %3 %4\n"
                   "     offset range %5 %6\n"
                   "            delta  %7\n" )
      .arg( min_join_I )
      .arg( max_join_I )
      .arg( min_wheel_I )
      .arg( max_wheel_I )
      .arg( join_offset_start )
      .arg( join_offset_end )
      .arg( join_offset_delta )
      ;
      
   if ( le_join_offset->text().isEmpty() )
   {
      disconnect( le_join_offset, SIGNAL( textChanged( const QString & ) ), 0, 0 );
      le_join_offset->setText( "0" );
      connect( le_join_offset, SIGNAL( textChanged( const QString & ) ), SLOT( join_offset_text( const QString & ) ) );
   }

   if ( le_join_mult->text().isEmpty() )
   {
      disconnect( le_join_mult, SIGNAL( textChanged( const QString & ) ), 0, 0 );
      le_join_mult->setText( "1" );
      connect( le_join_mult, SIGNAL( textChanged( const QString & ) ), SLOT( join_mult_text( const QString & ) ) );
   }

   if ( le_join_start->text().isEmpty() ||
        le_join_start->text().toDouble() < join_low_q )
   {
      disconnect( le_join_start, SIGNAL( textChanged( const QString & ) ), 0, 0 );
      le_join_start->setText( QString( "%1" ).arg( join_low_q ) );
      connect( le_join_start, SIGNAL( textChanged( const QString & ) ), SLOT( join_start_text( const QString & ) ) );
   }

   if ( le_join_point->text().isEmpty() ||
        le_join_point->text().toDouble() < join_low_q )
   {
      disconnect( le_join_point, SIGNAL( textChanged( const QString & ) ), 0, 0 );
      le_join_point->setText( QString( "%1" ).arg( ( join_low_q + join_high_q ) / 2 ) );
      connect( le_join_point, SIGNAL( textChanged( const QString & ) ), SLOT( join_point_text( const QString & ) ) );
   }

   if ( le_join_end->text().isEmpty() ||
        le_join_end->text().toDouble() > join_high_q )
   {
      cout << "setting join end\n";
      disconnect( le_join_end, SIGNAL( textChanged( const QString & ) ), 0, 0 );
      le_join_end->setText( QString( "%1" ).arg( join_high_q ) );
      connect( le_join_end, SIGNAL( textChanged( const QString & ) ), SLOT( join_end_text( const QString & ) ) );
   }
}

void US_Hydrodyn_Saxs_Buffer::join_start()
{
   QStringList selected_files;
   lbl_wheel_pos->setText( QString( "%1" ).arg( 0 ) );
   pb_join_swap->setText( join_adjust_lowq ? us_tr("Scale low-q") : us_tr("Scale high-q") );

   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         selected_files << lb_files->item( i )->text();
      }
   }

   if ( selected_files.size() != 2 )
   {
      editor_msg( "red", us_tr( "Internal error: not exactly 2 curves to join" ) );
      return;
   }

   bool ok;

   wheel_file = US_Static::getItem(
                                      us_tr( "SOMO: Buffer join: select file" ),
                                      us_tr("Select the low-q valued curve:\n" ),
                                      selected_files, 
                                      0, 
                                      false, 
                                      &ok,
                                      this );
   if ( !ok ) {
      return;
   }

   join_file = selected_files[ selected_files[ 0 ] == wheel_file ? 1 : 0 ];
      
   le_last_focus = (mQLineEdit *) 0;
   
   for ( unsigned int i = 0; i < ( unsigned int ) selected_files.size(); i++ )
   {
      if ( !plotted_curves.count( selected_files[ i ] ) )
      {
         editor_msg( "red", QString( us_tr( "Internal error: curve %1 not found in data" ) ).arg( selected_files[ i ] ) );
         return;
      }

      if ( !f_qs.count( selected_files[ i ] ) )
      {
         editor_msg( "red", QString( us_tr( "Internal error: %1 not found in data" ) ).arg( selected_files[ i ] ) );
         return;
      }

      if ( f_qs[ selected_files[ i ] ].size() < 2 )
      {
         editor_msg( "red", QString( us_tr( "Internal error: %1 almost empty data" ) ).arg( selected_files[ i ] ) );
         return;
      }

      if ( !f_Is.count( selected_files[ i ] ) )
      {
         editor_msg( "red", QString( us_tr( "Internal error: %1 not found in y data" ) ).arg( selected_files[ i ] ) );
         return;
      }

      if ( !f_Is[ selected_files[ i ] ].size() )
      {
         editor_msg( "red", QString( us_tr( "Internal error: %1 empty y data" ) ).arg( selected_files[ i ] ) );
         return;
      }
   }

   wheel_curve           = plotted_curves[ wheel_file ];
   join_curve            = plotted_curves[ join_file ];

#if QT_VERSION < 0x040000
   plot_dist->setCurvePen( plotted_curves[ wheel_file ], QPen( Qt::cyan  , 1, SolidLine));
   plot_dist->setCurvePen( plotted_curves[ join_file  ], QPen( Qt::yellow, 1, SolidLine));
#else
   plotted_curves[ wheel_file ]->setPen( QPen( Qt::cyan  , 1, Qt::SolidLine ) );
   plotted_curves[ join_file  ]->setPen( QPen( Qt::yellow, 1, Qt::SolidLine ) );
#endif

   join_low_q = 
      f_qs[ wheel_file ][ 0 ] > f_qs[ join_file ][ 0 ] ?
      f_qs[ wheel_file ][ 0 ] : f_qs[ join_file ][ 0 ];

   join_high_q = 
      f_qs[ wheel_file ].back() < f_qs[ join_file ].back() ?
      f_qs[ wheel_file ].back() : f_qs[ join_file ].back();

   if ( join_low_q >= join_high_q )
   {
      editor_msg( "red", QString( us_tr( "Error: no overlap for join" ) ) );
      return;
   }
      
   running       = true;

   join_set_wheel_range();

   join_init_markers();
   replot_join();
   disable_all();
   join_enables();
}


void US_Hydrodyn_Saxs_Buffer::join_delete_markers()
{
#if QT_VERSION < 0x040000
   plot_dist->removeMarkers();
#else
   plot_dist->detachItems( QwtPlotItem::Rtti_PlotMarker );
#endif
}

void US_Hydrodyn_Saxs_Buffer::join_init_markers()
{
   join_delete_markers();

   plotted_markers.clear( );

   join_add_marker( le_join_start->text().toDouble(), Qt::red, us_tr( "Start" ) );
   join_add_marker( le_join_point->text().toDouble(), Qt::magenta, us_tr( "Join point" ) );
   join_add_marker( le_join_end  ->text().toDouble(), Qt::red, us_tr( "End"   ), Qt::AlignLeft | Qt::AlignTop );

   plot_dist->replot();
}

void US_Hydrodyn_Saxs_Buffer::join_add_marker( double pos, 
                                               QColor color, 
                                               QString text, 
#if QT_VERSION < 0x040000
                                               int 
#else
                                               Qt::Alignment
#endif
                                               align )
{
#if QT_VERSION < 0x040000
   long marker = plot_dist->insertMarker();
   plot_dist->setMarkerLineStyle ( marker, QwtMarker::VLine );
   plot_dist->setMarkerPos       ( marker, pos, 0e0 );
   plot_dist->setMarkerLabelAlign( marker, align );
   plot_dist->setMarkerPen       ( marker, QPen( color, 2, DashDotDotLine));
   plot_dist->setMarkerFont      ( marker, QFont("Helvetica", 11, QFont::Bold));
   plot_dist->setMarkerLabelText ( marker, text );
#else
   QwtPlotMarker * marker = new QwtPlotMarker;
   marker->setLineStyle       ( QwtPlotMarker::VLine );
   marker->setLinePen         ( QPen( color, 2, Qt::DashDotDotLine ) );
   marker->setLabelOrientation( Qt::Horizontal );
   marker->setXValue          ( pos );
   marker->setLabelAlignment  ( align );
   {
      QwtText qwtt( text );
      qwtt.setFont( QFont("Helvetica", 11, QFont::Bold ) );
      marker->setLabel           ( qwtt );
   }
   marker->attach             ( plot_dist );
#endif
   plotted_markers.push_back( marker );
}   

void US_Hydrodyn_Saxs_Buffer::replot_join()
{
   // recompute rmsd and display ?
   vector < double > wheel_t;
   vector < double > wheel_y;
   vector < double > wheel_e;

   vector < double > join_t;
   vector < double > join_y;
   vector < double > join_e;

   double join_start = le_join_start->text().toDouble();
   double join_end   = le_join_end  ->text().toDouble();

   double offset  = le_join_offset->text().toDouble();
   double mult    = le_join_mult  ->text().toDouble();

   bool use_errors = 
      f_errors.count( join_file ) && 
      f_errors[ join_file ].size() > 0 &&
      f_errors.count( wheel_file ) && 
      f_errors[ wheel_file ].size() > 0;

   if ( join_adjust_lowq )
   {
      for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ wheel_file ].size(); i++ )
      {
         if ( f_qs[ wheel_file ][ i ] >= join_start &&
              f_qs[ wheel_file ][ i ] <= join_end )
         {
            wheel_t.push_back( f_qs[ wheel_file ][ i ] );
            wheel_y.push_back( mult * f_Is[ wheel_file ][ i ] + offset );
            if ( use_errors )
            {
               // which one's errors to use?, what about compatible grids etc?
               // wheel_y.push_back( ( mult * f_Is[ wheel_file ][ i ] + offset ) / f_errors[ wheel_file ][ i ] );
               wheel_e.push_back( mult * f_errors[ wheel_file ][ i ] );
            }
         }
      }

      for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ join_file ].size(); i++ )
      {
         if ( f_qs[ join_file ][ i ] >= join_start &&
              f_qs[ join_file ][ i ] <= join_end )
         {
            join_t.push_back( f_qs[ join_file ][ i ] );
            join_y.push_back( f_Is[ join_file ][ i ] );
            if ( use_errors )
            {
               join_e.push_back( f_errors[ join_file ][ i ] );
            }
         }
      }
   } else {
      for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ wheel_file ].size(); i++ )
      {
         if ( f_qs[ wheel_file ][ i ] >= join_start &&
              f_qs[ wheel_file ][ i ] <= join_end )
         {
            wheel_t.push_back( f_qs[ wheel_file ][ i ] );
            wheel_y.push_back( f_Is[ wheel_file ][ i ] );
            if ( use_errors )
            {
               // which one's errors to use?, what about compatible grids etc?
               // nwheel_y.push_back( ( mult * f_Is[ wheel_file ][ i ] + offset ) / f_errors[ wheel_file ][ i ] );
               wheel_e.push_back( f_errors[ wheel_file ][ i ] );
            }
         }
      }

      for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ join_file ].size(); i++ )
      {
         if ( f_qs[ join_file ][ i ] >= join_start &&
              f_qs[ join_file ][ i ] <= join_end )
         {
            join_t.push_back( f_qs[ join_file ][ i ] );
            join_y.push_back( mult * f_Is[ join_file ][ i ] + offset );
            if ( use_errors )
            {
               join_e.push_back( mult * f_errors[ join_file ][ i ] );
            }
         }
      }
   }

   lbl_join_rmsd->setText( QString( "%1" ).arg( US_Saxs_Util::calc_rmsd( join_y, wheel_y ) ) );
}

void US_Hydrodyn_Saxs_Buffer::wheel_save()
{
   disable_all();

   if ( le_join_offset->text().toDouble() != 0e0 )
   {
      QMessageBox::information( this,
                                title,
                                us_tr( 
                                   "You have a non-zero linear offset\n"
                                   "Quoting P. Vachette:\n"
                                   "This additional constant is to be avoided and if introduced,\n"
                                   "requires great care because it can hide an experimental problem\n"
                                   "which is thus swept under the carpet but could lead to erroneous interpretation." )
                                );
   }

   lbl_wheel_pos->setText( QString( "%1" ).arg( qwtw_wheel->value() ) );

   // join the adjusted curves and save

   map < QString, bool > current_files;

   int wheel_pos = -1;
   int join_pos = -1;

   for ( int i = 0; i < (int)lb_files->count(); i++ )
   {
      current_files[ lb_files->item( i )->text() ] = true;
      if ( lb_files->item( i )->text() == wheel_file )
      {
         wheel_pos = i;
      }
      if ( lb_files->item( i )->text() == join_file )
      {
         join_pos = i;
      }
   }

   QString save_name = join_file + "-" + wheel_file + 
      QString( "_j%1-%2-%3" )
      .arg( le_join_offset->text() )
      .arg( le_join_mult->text() )
      .arg( le_join_point->text() )
      .replace( ".", "_" );

   int ext = 0;
   while ( current_files.count( save_name ) )
   {
      save_name = join_file + "-" + wheel_file + 
      QString( "_j%1-%2-%3-%4" )
      .arg( le_join_offset->text() )
      .arg( le_join_mult->text() )
      .arg( le_join_point->text() )
      .arg( ++ext )
      .replace( ".", "_" );
   }
   
   cout << QString( "new name is %1\n" ).arg( save_name );

   vector < double >  q;
   vector < QString > q_string;
   vector < double >  I;
   vector < double >  errors;

   bool use_errors = 
      f_errors.count( join_file ) && 
      f_errors[ join_file ].size() > 0 &&
      f_errors.count( wheel_file ) && 
      f_errors[ wheel_file ].size() > 0;

   double offset = le_join_offset->text().toDouble();
   double mult   = le_join_mult  ->text().toDouble();
   double point  = le_join_point ->text().toDouble();

   bool was_equal_point = false;

   if ( join_adjust_lowq )
   {
      for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ wheel_file ].size(); i++ )
      {
         if ( f_qs[ wheel_file ][ i ] <= point )
         {
            if ( f_qs[ wheel_file ][ i ] == point )
            {
               was_equal_point = true;
            }
            q.push_back( f_qs[ wheel_file ][ i ] );
            q_string.push_back( f_qs_string[ wheel_file ][ i ] );
            I.push_back( mult * f_Is[ wheel_file ][ i ] + offset );
            if ( use_errors )
            {
               errors.push_back( mult * f_errors[ wheel_file ][ i ] );
            }
         }
      }

      for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ join_file ].size(); i++ )
      {
         if ( f_qs[ join_file ][ i ] > point ||
              ( !was_equal_point && f_qs[ join_file ][ i ] == point ) )
         {
            q.push_back( f_qs[ join_file ][ i ] );
            q_string.push_back( f_qs_string[ join_file ][ i ] );
            I.push_back( f_Is[ join_file ][ i ] );
            if ( use_errors )
            {
               errors.push_back( f_errors[ join_file ][ i ] );
            }
         }
      }
   } else {
      for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ wheel_file ].size(); i++ )
      {
         if ( f_qs[ wheel_file ][ i ] <= point )
         {
            if ( f_qs[ wheel_file ][ i ] == point )
            {
               was_equal_point = true;
            }
            q.push_back( f_qs[ wheel_file ][ i ] );
            q_string.push_back( f_qs_string[ wheel_file ][ i ] );
            I.push_back( f_Is[ wheel_file ][ i ] );
            if ( use_errors )
            {
               errors.push_back( f_errors[ wheel_file ][ i ] );
            }
         }
      }

      for ( unsigned int i = 0; i < ( unsigned int ) f_qs[ join_file ].size(); i++ )
      {
         if ( f_qs[ join_file ][ i ] > point ||
              ( !was_equal_point && f_qs[ join_file ][ i ] == point ) )
         {
            q.push_back( f_qs[ join_file ][ i ] );
            q_string.push_back( f_qs_string[ join_file ][ i ] );
            I.push_back( mult * f_Is[ join_file ][ i ] + offset );
            if ( use_errors )
            {
               errors.push_back( mult * f_errors[ join_file ][ i ] );
            }
         }
      }
   }

   lb_created_files->addItem( save_name );

   lb_created_files->scrollToItem( lb_created_files->item( lb_created_files->count() - 1 ) );
   lb_files->addItem( save_name );
   lb_files->scrollToItem( lb_files->item( lb_files->count() - 1 ) );
   created_files_not_saved[ save_name ] = true;

   f_pos       [ save_name ] = f_qs.size();
   f_qs        [ save_name ] = q;
   f_qs_string [ save_name ] = q_string;
   f_Is        [ save_name ] = I;
   f_errors    [ save_name ] = errors;
   {
      QString scaled = QString( "%1 * %2 + %3" ).arg( mult ).arg( join_adjust_lowq ? wheel_file : join_file ).arg( offset );
      f_header    [ save_name ] = QString( " Joined: %1 up to q %2, %3 above" )
         .arg( join_adjust_lowq ? scaled : wheel_file )
         .arg( point )
         .arg( join_adjust_lowq ? join_file : scaled );
   }
   {
      // the joined curve is on the scale of the curve that was not scaled: keep its concentration, PSV and I0se
      QString kept = join_adjust_lowq ? join_file : wheel_file;
      update_csv_conc();
      map < QString, double > concs = current_concs();
      copy_psv_I0se( save_name, kept );
      set_created_conc( save_name, concs.count( kept ) ? concs[ kept ] : 0e0 );
   }

   lb_files->item( f_pos[ save_name ])->setSelected( true );

   if ( wheel_pos != -1 )
   {
      lb_files->item( wheel_pos)->setSelected( false );
   }
   if ( join_pos != -1 )
   {
      lb_files->item( join_pos)->setSelected( false );
   }

   plot_dist->replot();

   pb_add_files          ->setEnabled( true );

   lb_files              ->setEnabled( true );
   lb_created_files      ->setEnabled( true );

   running               = false;

   update_enables();

}

void US_Hydrodyn_Saxs_Buffer::color_rotate()
{
   vector < QColor >  new_plot_colors;

   for ( unsigned int i = 1; i < ( unsigned int )plot_colors.size(); i++ )
   {
      new_plot_colors.push_back( plot_colors[ i ] );
   }
   new_plot_colors.push_back( plot_colors[ 0 ] );
   plot_colors = new_plot_colors;
   plot_files();
}

void US_Hydrodyn_Saxs_Buffer::push_back_color_if_ok( QColor bg, QColor set )
{
   double sum = 
      fabs( (float) bg.red  () - (float) set.red  () ) +
      fabs( (float) bg.green() - (float) set.green() ) +
      fabs( (float) bg.blue () - (float) set.blue () );
   if ( sum > 150 )
   {
      if ( plot_colors.size() )
      {
         bg = plot_colors.back();
         double sum = 
            fabs( (float) bg.red  () - (float) set.red  () ) +
            fabs( (float) bg.green() - (float) set.green() ) +
            fabs( (float) bg.blue () - (float) set.blue () );
         if ( sum > 100 )
         {
            plot_colors.push_back( set );
         }
      } else {
         plot_colors.push_back( set );
      }
   }
}

void US_Hydrodyn_Saxs_Buffer::dir_pressed()
{
   QString use_dir = lbl_dir->text();
   ((US_Hydrodyn  *)us_hydrodyn)->select_from_directory_history( use_dir, this );
   QString s = QFileDialog::getExistingDirectory( this , us_tr( "Choose a new base directory" ) , use_dir , QFileDialog::ShowDirsOnly );

   if ( !s.isEmpty() )
   {
      QDir::setCurrent( s );
      lbl_dir->setText(  QDir::currentPath() );
      ((US_Hydrodyn *)us_hydrodyn)->add_to_directory_history( s );
   }
}

void US_Hydrodyn_Saxs_Buffer::created_dir_pressed()
{
   QString use_dir = lbl_dir->text();
   ((US_Hydrodyn  *)us_hydrodyn)->select_from_directory_history( use_dir, this );
   QString s = QFileDialog::getExistingDirectory( this , us_tr( "Choose a new base directory for saving files" ) , use_dir , QFileDialog::ShowDirsOnly );

   if ( !s.isEmpty() )
   {
      lbl_created_dir->setText( s );
      ((US_Hydrodyn *)us_hydrodyn)->add_to_directory_history( s );
   }
}

QStringList US_Hydrodyn_Saxs_Buffer::all_selected_files()
{
   QStringList files;
   for ( int i = 0; i < lb_files->count(); i++ )
   {
      if ( lb_files->item( i )->isSelected() )
      {
         files << lb_files->item( i )->text();
      }
   }
   return files;
}

bool US_Hydrodyn_Saxs_Buffer::is_zero_vector( vector < double > &v )
{
   bool is_zero = true;
   for ( int i = 0; i < (int)v.size(); i++ )
   {
      if ( v[ i ] != 0e0 )
      {
         is_zero = false;
         break;
      }
   }
   return is_zero;
}

// a weighted sum's name: what the curves' names have in common, and between them the code and, for each curve, its weight and the rest of
// its name. The common parts end and start at a _ or -, so the rest is not cut inside a word. Empty for more than 4 curves, or when
// it would be too long for a file name
static QString weighted_sum_name( const QStringList & files, const vector < double > & mults, const QString & code )
{
   if ( files.size() < 2 || files.size() > 4 || (int) mults.size() != (int) files.size() )
   {
      return "";
   }
   auto separator = []( QChar c ) { return c == '_' || c == '-'; };
   const QString & name = files[ 0 ];
   int  shortest = (int) name.size();
   for ( const QString & file : files )
   {
      shortest = qMin( shortest, (int) file.size() );
   }
   auto same = [ & ]( int from_start, int from_end ) {
      for ( const QString & file : files )
      {
         if ( from_end ? file[ (int) file.size() - from_end ] != name[ (int) name.size() - from_end ] : file[ from_start ] != name[ from_start ] )
         {
            return false;
         }
      }
      return true;
   };
   int head = 0;
   while ( head < shortest && same( head, 0 ) )
   {
      head++;
   }
   while ( head > 0 && !separator( name[ head - 1 ] ) )
   {
      head--;
   }
   int tail = 0;
   while ( tail < shortest - head && same( 0, tail + 1 ) )
   {
      tail++;
   }
   while ( tail > 0 && !separator( name[ (int) name.size() - tail ] ) )
   {
      tail--;
   }

   QStringList terms;
   for ( int i = 0; i < (int) files.size(); i++ )
   {
      QString weight = QString::number( mults[ i ], 'f', 5 );   // the decimals that can be entered
      while ( weight.endsWith( "0" ) )
      {
         weight.chop( 1 );
      }
      if ( weight.endsWith( "." ) )
      {
         weight.chop( 1 );
      }
      QString rest = files[ i ].mid( head, (int) files[ i ].size() - head - tail );
      terms << weight.replace( ".", "_" ) + ( rest.isEmpty() ? "" : "-" + rest );
   }
   QString sum_name = name.left( head ) + code + "_" + terms.join( "_" ) + name.right( tail );
   return sum_name.size() > 200 ? QString( "" ) : sum_name;
}

void US_Hydrodyn_Saxs_Buffer::asum( QStringList files )
{
   // create average of selected

   vector < QString > avg_qs_string;
   vector < double >  avg_qs;
   vector < double >  avg_Is;
   vector < double >  avg_Is2;

   QStringList selected_files;

   unsigned int selected_count = 0;

   update_csv_conc();
   map < QString, double > concs = current_concs();
   double avg_conc = 0e0;

   // copies for potential cropping:

   map < QString, vector < QString > > t_qs_string;
   map < QString, vector < double > >  t_qs;
   map < QString, vector < double > >  t_Is;
   map < QString, vector < double > >  t_errors;

   bool first = true;
   bool crop  = false;
   unsigned int min_q_len = 0;

   bool all_nonzero_errors = true;

   for ( int i = 0; i < (int)files.size(); i++ )
   {
      QString this_file = files[ i ];

      t_qs_string[ this_file ] = f_qs_string[ this_file ];
      t_qs       [ this_file ] = f_qs       [ this_file ];
      t_Is       [ this_file ] = f_Is       [ this_file ];
      if ( f_errors[ this_file ].size() )
      {
         t_errors [ this_file ] = f_errors[ this_file ];
      } else {
         all_nonzero_errors = false;
      }

      if ( first )
      {
         first = false;
         min_q_len = t_qs[ this_file ].size();
      } else {
         if ( min_q_len > t_qs[ this_file ].size() )
         {
            min_q_len = t_qs[ this_file ].size();
            crop = true;
         } else {
            if ( min_q_len != t_qs[ this_file ].size() )
            {
               crop = true;
            }
         }  
      }
   }

   if ( crop )
   {
      editor_msg( "dark red", QString( us_tr( "Notice: averaging requires cropping to %1 points" ) ).arg( min_q_len ) );
      for ( map < QString, vector < double > >::iterator it = t_qs.begin();
            it != t_qs.end();
            it++ )
      {
         t_qs_string[ it->first ].resize( min_q_len );
         t_qs       [ it->first ].resize( min_q_len );
         t_Is       [ it->first ].resize( min_q_len );
         if ( t_errors[ it->first ].size() )
         {
            t_errors   [ it->first ].resize( min_q_len );
         } 
      }
   } 

   if ( all_nonzero_errors )
   {
      for ( map < QString, vector < double > >::iterator it = t_qs.begin();
            it != t_qs.end();
            it++ )
      {
         if ( t_errors[ it->first ].size() )
         {
            if ( all_nonzero_errors &&
                 !is_nonzero_vector ( t_errors[ it->first ] ) )
            {
               all_nonzero_errors = false;
               break;
            }
         } else {
            all_nonzero_errors = false;
            break;
         }
      }      
   }

   first = true;

   vector < double > sum_weight;
   vector < double > sum_weight2;

   if ( all_nonzero_errors )
   {
      editor_msg( "black" ,
                  us_tr( "Notice: using standard deviation in mean calculation" ) );
   } else {
      editor_msg( "black" ,
                  us_tr( "Notice: NOT using standard deviation in mean calculation, since some sd's were zero or missing" ) );
   }

   vector < double > mults;
   // double mults_sum = 0e0;

   for ( int i = 0; i < (int)files.size(); i++ )
   {
      QString txt = QString( us_tr( "Enter a weight for %1" ) ).arg( files[ i ] );

      bool ok;
      double res = US_Static::getDouble(
                                           title + us_tr( ": Weighted sum" ),
                                           txt,
                                           1,
                                           1e-5,
                                           1e8,
                                           5,
                                           &ok,
                                           this
                                           );
      if ( ok ) {
         // user entered something and pressed OK
         mults.push_back( res );
         // mults_sum += res;
      } else {
         // user pressed Cancel
         return;
      }
   }      

   for ( int i = 0; i < (int)files.size(); i++ )
   {
      QString this_file = files[ i ];

      for ( int j = 0; j < (int) t_Is[ this_file ].size(); ++j )
      {
         t_Is[ this_file ][ j ] *= mults[ i ];
         if ( j < (int) t_errors[ this_file ].size() )
         {
            t_errors [ this_file ][ j ] *= mults[ i ];
         }
      }
   }

   vector < double > avg_sd( avg_qs.size() );

   for ( int i = 0; i < (int)files.size(); i++ )
   {
      QString this_file = files[ i ];

      selected_count++;
      selected_files << this_file;

      if ( first )
      {
         first = false;
         avg_qs_string = t_qs_string[ this_file ];
         avg_qs        = t_qs       [ this_file ];
         avg_Is        = t_Is       [ this_file ];
         // the variances of the weighted terms add up (independent curves); the sd is their square root below
         avg_sd        = t_errors   [ this_file ];
         for ( int j = 0; j < (int) avg_sd.size(); j++ )
         {
            avg_sd[ j ] *= avg_sd[ j ];
         }
         avg_conc =
            concs.count( this_file ) ?
            mults[ i ] * concs[ this_file ] :
            0e0;

      } else {
         if ( avg_qs.size() != t_qs[ this_file ].size() )
         {
            editor_msg( "red", us_tr( "Error: incompatible grids, the files selected do not have the same number of points" ) );
            return;
         }
         for ( int j = 0; j < (int)t_Is[ this_file ].size(); j++ )
         {
            if ( fabs( avg_qs[ j ] - t_qs[ this_file ][ j ] ) > Q_VAL_TOL )
            {
               editor_msg( "red", us_tr( "Error: incompatible grids, the q values differ between selected files" ) );
               cout << QString( "val1 %1 val2 %2 fabs diff %3\n" ).arg( avg_qs[ j ] ).arg(  t_qs[ this_file ][ j ]  ).arg(fabs( avg_qs[ j ] - t_qs[ this_file ][ j ] ) );
               return;
            }
            avg_Is [ j ]     += t_Is[ this_file ][ j ];
            if ( j < (int) t_errors[ this_file ].size() &&
                 j < (int) avg_sd.size() )
            {
               avg_sd[ j ] += t_errors[ this_file ][ j ] * t_errors[ this_file ][ j ];
            }
         }
         avg_conc +=
            concs.count( this_file ) ?
            mults[ i ] * concs[ this_file ] :
            0e0;
      }
   }

   for ( int j = 0; j < (int) avg_sd.size(); j++ )
   {
      avg_sd[ j ] = sqrt( avg_sd[ j ] );
   }

   // determine name
   // find common header & tail substrings

   QString head = qstring_common_head( selected_files, true );
   QString tail = qstring_common_tail( selected_files, true );

   int ext = 0;

   if ( !head.isEmpty() &&
        !head.contains( QRegularExpression( QStringLiteral( "_$" ) ) ) )
   {
      head += "_";
   }
   if ( !tail.isEmpty() &&
        !tail.contains( QRegularExpression( QStringLiteral( "^_" ) ) ) )
   {
      tail = "_" + tail;
   }

   auto wsum_named = [ & ]( const QString & code ) {
      QString name = weighted_sum_name( files, mults, code );
      return name.isEmpty() ? head + code + tail : name;
   };
   QString wsum_name = wsum_named( "wsum" );

   map < QString, bool > current_files;
   for ( int i = 0; i < (int)lb_files->count(); i++ )
   {
      current_files[ lb_files->item( i )->text() ] = true;
   }

   while ( current_files.count( wsum_name ) )
   {
      wsum_name = wsum_named( QString( "wsum-%1" ).arg( ++ext ) );
   }

   lb_created_files->addItem( wsum_name );
   lb_created_files->scrollToItem( lb_created_files->item( lb_created_files->count() - 1 ) );
   lb_files->addItem( wsum_name );
   lb_files->scrollToItem( lb_files->item( lb_files->count() - 1 ) );
   created_files_not_saved[ wsum_name ] = true;
   
   f_pos       [ wsum_name ] = f_qs.size();
   f_qs_string [ wsum_name ] = avg_qs_string;
   f_qs        [ wsum_name ] = avg_qs;
   f_Is        [ wsum_name ] = avg_Is;
   f_errors    [ wsum_name ] = avg_sd;
   {
      QStringList terms;
      for ( int i = 0; i < (int) files.size() && i < (int) mults.size(); i++ )
      {
         terms << QString( "%1 * %2" ).arg( mults[ i ] ).arg( files[ i ] );
      }
      f_header [ wsum_name ] = QString( " Weighted sum of %1 files%2: %3" )
         .arg( files.size() )
         .arg( crop ? QString( ", cropped to %1 points" ).arg( min_q_len ) : QString( "" ) )
         .arg( terms.join( " + " ) );
   }
   
   mean_psv_I0se( wsum_name, selected_files );

   // we could check if it has changed and then delete
   // if ( plot_dist_zoomer )
   // {
   // delete plot_dist_zoomer;
   // plot_dist_zoomer = (ScrollZoomer *) 0;
   // }
   update_csv_conc();
   for ( int i = 0; i < (int)csv_conc.data.size(); i++ )
   {
      if ( csv_conc.data[ i ].size() > 1 &&
           csv_conc.data[ i ][ 0 ] == wsum_name )
      {
         csv_conc.data[ i ][ 1 ] = QString( "%1" ).arg( avg_conc );
      }
   }

   if ( conc_widget )
   {
      conc_window->refresh( csv_conc );
   }
   update_enables();
}

void US_Hydrodyn_Saxs_Buffer::select_these( map < QString, QString > & parameters, bool reenable )
{
   disable_updates = true;
   lb_files->clearSelection();
   for ( int i = 0; i < lb_files->count(); ++i )
   {
      if ( parameters.count( QString( "%1" ).arg( i ) ) )
      {
         lb_files->item( i)->setSelected( true );
      }
   }
   disable_updates = false;
   plot_files();
   if ( reenable )
   {
      update_enables();
   }
}

void US_Hydrodyn_Saxs_Buffer::select_nth()
{
   map < QString, QString > parameters;

   parameters[ "buffer_nth_contains"   ] = 
      ( ( US_Hydrodyn * ) us_hydrodyn )->gparams.count( "buffer_nth_contains" ) ?
      ( ( US_Hydrodyn * ) us_hydrodyn )->gparams[ "buffer_nth_contains" ] : "";

   parameters[ "buffer_nth_shown"  ] = 
      ( ( US_Hydrodyn * ) us_hydrodyn )->gparams.count( "buffer_nth_shown" ) ?
      ( ( US_Hydrodyn * ) us_hydrodyn )->gparams[ "buffer_nth_shown" ] : "";

   US_Hydrodyn_Saxs_Buffer_Nth *buffer_nth = 
      new US_Hydrodyn_Saxs_Buffer_Nth(
                                   this,
                                   & parameters,
                                   this );
   US_Hydrodyn::fixWinButtons( buffer_nth );
   buffer_nth->exec();
   delete buffer_nth;

   ( ( US_Hydrodyn * ) us_hydrodyn )->gparams[ "buffer_nth_shown" ] =
      parameters.count( "buffer_nth_shown" ) ? parameters[ "buffer_nth_shown" ] : "";

   if ( !parameters.count( "go" ) )
   {
      return;
   }

   ( ( US_Hydrodyn * ) us_hydrodyn )->gparams[ "buffer_nth_contains" ] =
      parameters.count( "buffer_nth_contains" ) ? parameters[ "buffer_nth_contains" ] : "";

   select_these( parameters );
   lb_files              ->setEnabled( true );
   lb_created_files      ->setEnabled( true );
}

double US_Hydrodyn_Saxs_Buffer::tot_intensity( QString &file, double q_min, double q_max )
{
   if ( !f_qs_string .count( file ) ||
        !f_qs        .count( file ) ||
        !f_Is        .count( file ) ||
        !f_pos       .count( file ) )
   {
      editor_msg( "red", QString( us_tr( "Total intensity compute internal error: no curve named %1" ) ).arg( file ) );
      return -9e99;
   }

   double tot_i = 0e0;
   for ( int i = 0; i < (int) f_qs[ file ].size(); ++i )
   {
      if ( f_qs[ file ][ i ] >= q_min &&
           f_qs[ file ][ i ] <= q_max )
      {
         tot_i += f_Is[ file ][ i ];
      }
   }
   return tot_i;
}

void US_Hydrodyn_Saxs_Buffer::wheel_pressed() {
   // qDebug() << "wheel_pressed()";
   wheel_is_pressed = true;
}

void US_Hydrodyn_Saxs_Buffer::wheel_released() {
   // qDebug() << "wheel_released()";
   wheel_is_pressed = false;
}

void US_Hydrodyn_Saxs_Buffer::usp_config_plot_dist( const QPoint & ) {
   US_PlotChoices *uspc = new US_PlotChoices( usp_plot_dist );
   uspc->exec();
   delete uspc;
}
