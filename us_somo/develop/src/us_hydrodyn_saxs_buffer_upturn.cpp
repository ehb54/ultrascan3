#include "../include/us3_defines.h"
#include "../include/us_hydrodyn.h"
#include "../include/us_hydrodyn_saxs_buffer.h"
#include "../include/us_hydrodyn_saxs_buffer_upturn.h"
#include "../include/us_lm.h"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QHeaderView>
#include <QScrollBar>
#include <QResizeEvent>
#include <QTimer>
#include <QScreen>
#include <QGuiApplication>
#include <QMessageBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QCloseEvent>
#include <qwt_symbol.h>
#include <qwt_scale_engine.h>
#include <qwt_legend.h>
#include <algorithm>
#include <cmath>

// the norm lmmin uses (defined in us_lm.cpp; set by lmcurve_fit, which is not used here)
namespace LM
{
   extern thread_local double ( *lm_use_norm )( int n, const double * x );
}

// The model, with parameters transformed so that the fit is unconstrained:
//   p[ 0 ] = ln G   solute I(0)             p[ 3 ] = ln Ra  large-scatterer Rg
//   p[ 1 ] = ln Rg  solute Rg               p[ 4 ] = ln Ba  power-law amplitude
//   p[ 2 ] = ln Ga  large-scatterer I(0)    p[ 5 ] = t, power-law slope Pa = 1 + 3.5 / ( 1 + exp( -t ) )
// I( q ) = G exp( -q^2 Rg^2 / 3 )                                       (solute)
//        + Ga exp( -q^2 Ra^2 / 3 ) + Ba exp( -q^2 Rg^2 / 3 ) ( erf( q Ra / sqrt 6 )^3 / q )^Pa   (large scatterer)
// The large-scatterer term is a Beaucage unified level whose power law is cut off at the solute's size.

#define UPT_NPAR 6

struct us_upturn_data
{
   const double * q;
   const double * I;
   const double * s;
};

static void us_upturn_par( const double * p, double & G, double & Rg, double & Ga, double & Ra, double & Ba, double & Pa )
{
   G  = exp( p[ 0 ] );
   Rg = exp( p[ 1 ] );
   Ga = exp( p[ 2 ] );
   Ra = exp( p[ 3 ] );
   Ba = exp( p[ 4 ] );
   Pa = 1e0 + 3.5e0 / ( 1e0 + exp( -p[ 5 ] ) );
}

static double us_upturn_solute( double q, const double * p )
{
   double G, Rg, Ga, Ra, Ba, Pa;
   us_upturn_par( p, G, Rg, Ga, Ra, Ba, Pa );
   return G * exp( -q * q * Rg * Rg / 3e0 );
}

static double us_upturn_large( double q, const double * p )
{
   double G, Rg, Ga, Ra, Ba, Pa;
   us_upturn_par( p, G, Rg, Ga, Ra, Ba, Pa );
   if ( q <= 0e0 )
   {
      return Ga;
   }
   double x = erf( q * Ra / sqrt( 6e0 ) );
   x = x * x * x / q;
   return Ga * exp( -q * q * Ra * Ra / 3e0 ) + Ba * exp( -q * q * Rg * Rg / 3e0 ) * pow( x, Pa );
}

static void us_upturn_eval( const double * p, int m, const void * data, double * fvec, int * )
{
   const us_upturn_data * d = (const us_upturn_data *) data;
   for ( int i = 0; i < m; i++ )
   {
      double v = us_upturn_solute( d->q[ i ], p ) + us_upturn_large( d->q[ i ], p );
      double r = ( v - d->I[ i ] ) / d->s[ i ];
      fvec[ i ] = std::isfinite( r ) ? r : 1e10;
   }
}

static double us_upturn_chi2( const double * p, const us_upturn_data & d, int m )
{
   vector < double > f( m );
   int info = 0;
   us_upturn_eval( p, m, (const void *) &d, &f[ 0 ], &info );
   double c = 0e0;
   for ( int i = 0; i < m; i++ )
   {
      c += f[ i ] * f[ i ];
   }
   return c;
}

// inverse of a small symmetric matrix by Gauss-Jordan elimination with partial pivoting; false if singular
static bool us_upturn_invert( vector < double > a, int n, vector < double > & inv )
{
   inv.assign( n * n, 0e0 );
   for ( int i = 0; i < n; i++ )
   {
      inv[ i * n + i ] = 1e0;
   }
   for ( int c = 0; c < n; c++ )
   {
      int    piv  = c;
      double best = fabs( a[ c * n + c ] );
      for ( int r = c + 1; r < n; r++ )
      {
         if ( fabs( a[ r * n + c ] ) > best )
         {
            best = fabs( a[ r * n + c ] );
            piv  = r;
         }
      }
      if ( best < 1e-300 )
      {
         return false;
      }
      if ( piv != c )
      {
         for ( int k = 0; k < n; k++ )
         {
            swap( a  [ c * n + k ], a  [ piv * n + k ] );
            swap( inv[ c * n + k ], inv[ piv * n + k ] );
         }
      }
      double d = a[ c * n + c ];
      for ( int k = 0; k < n; k++ )
      {
         a  [ c * n + k ] /= d;
         inv[ c * n + k ] /= d;
      }
      for ( int r = 0; r < n; r++ )
      {
         if ( r != c && a[ r * n + c ] != 0e0 )
         {
            double f = a[ r * n + c ];
            for ( int k = 0; k < n; k++ )
            {
               a  [ r * n + k ] -= f * a  [ c * n + k ];
               inv[ r * n + k ] -= f * inv[ c * n + k ];
            }
         }
      }
   }
   return true;
}

// fields of the csv file: a text in double quotes (those in it doubled); a number with 8 digits
static QString us_upturn_csv_text( const QString & text )
{
   return "\"" + QString( text ).replace( "\"", "\"\"" ) + "\"";
}

static QString us_upturn_csv_num( double v )
{
   return QString::number( v, 'g', 8 );
}

US_Hydrodyn_Saxs_Buffer_Upturn::US_Hydrodyn_Saxs_Buffer_Upturn(
                                                                US_Hydrodyn_Saxs_Buffer * buffer,
                                                                QStringList               files,
                                                                QWidget *                 p
                                                                ) : QFrame( p, Qt::Window )
{
   this->buffer = buffer;
   this->files  = files;
   setAttribute( Qt::WA_DeleteOnClose );
   USglobal = new US_Config();
   setPalette( PALET_FRAME );
   setWindowTitle( us_tr( "US-SOMO: SAXS Data Utility : Upturn correction" ) );

   setupGUI();

   global_Xpos += 30;
   global_Ypos += 30;
   // no larger than the screen, so that the buttons at the bottom can be reached
   int want_w = 1050;
   int want_h = 760;
   int x0     = global_Xpos;
   int y0     = global_Ypos;
   {
      QScreen * screen = buffer ? QGuiApplication::screenAt( buffer->frameGeometry().center() ) : (QScreen *) 0;
      if ( !screen )
      {
         screen = QGuiApplication::primaryScreen();
      }
      if ( screen )
      {
         // room for this window's frame: about 20 pixels in width, 40 in height with its title
         QRect area  = screen->availableGeometry();
         int   max_w = area.width() - 20;
         int   max_h = area.height() - 40;
         if ( max_w > 400 && want_w > max_w )
         {
            want_w = max_w;
         }
         if ( max_h > 200 && want_h > max_h )
         {
            want_h = max_h;
         }
         x0 = qMax( area.x() + 10, qMin( x0, area.x() + area.width() - want_w - 10 ) );
         y0 = qMax( area.y() + 30, qMin( y0, area.y() + area.height() - want_h - 10 ) );
      }
   }
   setGeometry( x0, y0, want_w, want_h );

   fit();
}

US_Hydrodyn_Saxs_Buffer_Upturn::~US_Hydrodyn_Saxs_Buffer_Upturn()
{
}

QTableWidgetItem * US_Hydrodyn_Saxs_Buffer_Upturn::cell( const QString & text, bool numeric )
{
   QTableWidgetItem * it = new QTableWidgetItem( text );
   it->setFlags( Qt::ItemIsEnabled );
   it->setTextAlignment( numeric ? ( Qt::AlignRight | Qt::AlignVCenter ) : ( Qt::AlignLeft | Qt::AlignVCenter ) );
   return it;
}

void US_Hydrodyn_Saxs_Buffer_Upturn::setupGUI()
{
   int minHeight1 = 24;

   lbl_info = new QLabel( us_tr( "Each curve's low-q region is fitted with a Guinier term for the solute plus a large-scatterer term, "
                                 "the upturn (Guinier knee and power-law tail), up to the end of the solute's Guinier range. The corrected "
                                 "copy has the upturn subtracted, up to where it falls below a fraction of the data's SD "
                                 "(the splice); above that the curve is unchanged.\n"
                                 "Where the upturn is large next to the solute's I(q) the subtraction depends on the model (orange in the "
                                 "plot): Make corrected copies asks whether to cut those points or keep them, noted in the header. "
                                 "A curve without an upturn is left as it is.\n"
                                 "With All copies start at q set, every copy starts at that q instead, and each curve without an upturn "
                                 "is copied unchanged from it, so a series keeps one q range; the points kept below a curve's reliable "
                                 "limit have their SD increased by how much the upturn exceeds the reliable fraction of the solute's I(q), "
                                 "at most to a multiple of the SD at that limit." ), this );
   lbl_info->setWordWrap( true );
   lbl_info->setPalette( PALET_LABEL );
   AUTFBACK( lbl_info );
   lbl_info->setFont( QFont( USglobal->config_list.fontFamily, USglobal->config_list.fontSize - 1 ) );

   QLabel * lbl_q_from = new QLabel( us_tr( " Fit from q" ), this );
   QLabel * lbl_qrg    = new QLabel( us_tr( "  up to q Rg =" ), this );
   QLabel * lbl_end    = new QLabel( us_tr( "  Subtract until the upturn is below" ), this );
   QLabel * lbl_end2   = new QLabel( us_tr( "x the data's SD" ), this );
   QLabel * lbl_rel    = new QLabel( us_tr( "  Reliable where the upturn is at most" ), this );
   QLabel * lbl_rel2   = new QLabel( us_tr( "x the solute's I(q)" ), this );
   QLabel * lbl_start  = new QLabel( us_tr( "  All copies start at q" ), this );
   QLabel * lbl_sd_max = new QLabel( us_tr( "  SDs below the reliable limit at most" ), this );
   QLabel * lbl_sd_max2 = new QLabel( us_tr( "x the SD at the limit" ), this );
   QLabel * labels[]   = { lbl_q_from, lbl_qrg, lbl_end, lbl_end2, lbl_rel, lbl_rel2, lbl_start, lbl_sd_max, lbl_sd_max2 };
   for ( int k = 0; k < 9; k++ )
   {
      labels[ k ]->setPalette( PALET_NORMAL );
      AUTFBACK( labels[ k ] );
      labels[ k ]->setFont( QFont( USglobal->config_list.fontFamily, USglobal->config_list.fontSize - 1 ) );
   }

   le_q_from = new QLineEdit( "", this );
   le_qrg    = new QLineEdit( "1.3", this );
   le_end_sd = new QLineEdit( "0.5", this );
   le_rel    = new QLineEdit( "0.25", this );
   le_start  = new QLineEdit( "", this );
   le_sd_max = new QLineEdit( "4", this );
   le_q_from->setToolTip( us_tr( "First q of the fit [1/Angstrom], marked in the plot (fit start); empty: the curve's first point" ) );
   le_qrg   ->setToolTip( us_tr( "The fit ends at q = this / (the solute's fitted Rg): the end of its Guinier range" ) );
   le_end_sd->setToolTip( us_tr( "The upturn is subtracted below the q from which it stays under this many of the data's standard deviations\n"
                                 "(but at least up to the end of the fit); above that the curve is unchanged" ) );
   le_rel   ->setToolTip( us_tr( "Below the q where the upturn exceeds this fraction of the solute's fitted I(q),\n"
                                 "the corrected points depend too much on the model to be trusted" ) );
   le_start ->setToolTip( us_tr( "Empty: Make corrected copies asks whether to cut each copy below its reliable limit or keep all points.\n"
                                 "Set [1/Angstrom]: every copy starts at this q, and each curve without an upturn is copied unchanged from it,\n"
                                 "so a series keeps one q range. The points kept below a curve's reliable limit have their SD increased\n"
                                 "by how much the upturn exceeds the reliable fraction of the solute's I(q), in quadrature, at most to a\n"
                                 "multiple of the SD at that limit" ) );
   le_sd_max->setToolTip( us_tr( "With All copies start at q set: the SD of a point kept below a curve's reliable limit is increased at most\n"
                                 "to this many times the SD at the limit (the mean SD of the copy's first 5 reliable points), and never\n"
                                 "below its SD without the increase. Empty: no limit" ) );
   QLineEdit * edits[] = { le_q_from, le_qrg, le_end_sd, le_rel, le_start, le_sd_max };
   for ( int k = 0; k < 6; k++ )
   {
      edits[ k ]->setPalette( PALET_NORMAL );
      AUTFBACK( edits[ k ] );
      edits[ k ]->setFont( QFont( USglobal->config_list.fontFamily, USglobal->config_list.fontSize - 1 ) );
      edits[ k ]->setMinimumHeight( minHeight1 );
      edits[ k ]->setMaximumWidth( 70 );
      if ( edits[ k ] != le_start && edits[ k ] != le_sd_max && edits[ k ] != le_q_from )
      {
         connect( edits[ k ], SIGNAL( textChanged( const QString & ) ), SLOT( inputs_changed() ) );
      }
   }
   connect( le_start, SIGNAL( textChanged( const QString & ) ), SLOT( start_changed() ) );
   connect( le_q_from, SIGNAL( textChanged( const QString & ) ), SLOT( q_from_changed() ) );
   connect( le_sd_max, SIGNAL( textChanged( const QString & ) ), SLOT( start_changed() ) );
   le_sd_max->setEnabled( false );   // with All copies start at q set

   pb_fit = new QPushButton( us_tr( "Fit" ), this );
   pb_fit->setFont( QFont( USglobal->config_list.fontFamily, USglobal->config_list.fontSize - 1 ) );
   pb_fit->setMinimumHeight( minHeight1 );
   pb_fit->setPalette( PALET_PUSHB );
   connect( pb_fit, SIGNAL( clicked() ), SLOT( fit() ) );

   QStringList hdr;
   hdr << us_tr( "Curve" ) << us_tr( "Fit q range" ) << us_tr( "Solute\nI(0)" ) << us_tr( "Solute\nRg [A]" )
       << us_tr( "Large scatterer\nRg [A]" ) << us_tr( "Power-law\nslope" ) << us_tr( "Reduced\nchi^2" )
       << us_tr( "Reliable\nfrom q" ) << us_tr( "Subtracted\nbelow q" ) << us_tr( "Term SD /\ncorrected I" ) << us_tr( "Result" );
   t_results = new QTableWidget( (int) files.size(), hdr.size(), this );
   t_results->setHorizontalHeaderLabels( hdr );
   t_results->verticalHeader()->hide();
   t_results->setPalette( PALET_EDIT );
   AUTFBACK( t_results );
   t_results->setFont( QFont( USglobal->config_list.fontFamily, USglobal->config_list.fontSize - 1 ) );
   t_results->setEditTriggers( QAbstractItemView::NoEditTriggers );
   t_results->setSelectionBehavior( QAbstractItemView::SelectRows );
   t_results->setSelectionMode( QAbstractItemView::SingleSelection );
   for ( int i = 0; i < (int) files.size(); i++ )
   {
      t_results->setItem( i, 0, cell( files[ i ], false ) );
   }
   t_results->horizontalHeader()->setSectionResizeMode( QHeaderView::ResizeToContents );
   // the Result: the width the other columns leave (at least about 40 characters), its lines wrapped to it, each
   // row as tall as its text; the table's height shared with the plot (set by size_table and the handle); scrolled by
   // pixel, so that a row taller than the table can be read
   t_results->horizontalHeader()->setStretchLastSection( false );
   t_results->horizontalHeader()->setSectionResizeMode( hdr.size() - 1, QHeaderView::Fixed );
   t_results->setWordWrap( true );
   t_results->setTextElideMode( Qt::ElideNone );
   t_results->verticalHeader()->setSectionResizeMode( QHeaderView::ResizeToContents );
   t_results->setVerticalScrollMode( QAbstractItemView::ScrollPerPixel );
   sizing_table  = false;
   split_moved   = false;
   split_pending = true;
   split_width   = -1;
   split_fitted  = 0;

   cmb_curve = new QComboBox( this );
   cmb_curve->setPalette( PALET_NORMAL );
   AUTFBACK( cmb_curve );
   cmb_curve->setFont( QFont( USglobal->config_list.fontFamily, USglobal->config_list.fontSize - 1 ) );
   cmb_curve->addItems( files );
   cmb_curve->setToolTip( us_tr( "The curve shown in the plot" ) );
   connect( cmb_curve, SIGNAL( currentIndexChanged( int ) ), SLOT( show_curve( int ) ) );
   connect( t_results, SIGNAL( cellClicked( int, int ) ), cmb_curve, SLOT( setCurrentIndex( int ) ) );

   usp_plot = new US_Plot( plot, "", "", "", this );
   connect( (QWidget *) plot->titleLabel(), SIGNAL( customContextMenuRequested( const QPoint & ) ), SLOT( usp_config_plot( const QPoint & ) ) );
   ( (QWidget *) plot->titleLabel() )->setContextMenuPolicy( Qt::CustomContextMenu );
   plot->setCanvasBackground( USglobal->global_colors.plot );
   plot->setAxisTitle( QwtPlot::xBottom, us_tr( "q [1/Angstrom]" ) );
   plot->setAxisTitle( QwtPlot::yLeft, us_tr( "I(q)" ) );
   plot->setAxisScaleEngine( QwtPlot::xBottom, new QwtLogScaleEngine( 10 ) );
   plot->setAxisScaleEngine( QwtPlot::yLeft, new QwtLogScaleEngine( 10 ) );
   plot->setAxisFont( QwtPlot::yLeft, QFont( USglobal->config_list.fontFamily, USglobal->config_list.fontSize - 1 ) );
   plot->setAxisFont( QwtPlot::xBottom, QFont( USglobal->config_list.fontFamily, USglobal->config_list.fontSize - 1 ) );
   plot->insertLegend( new QwtLegend(), QwtPlot::BottomLegend );
   grid = new QwtPlotGrid;
   grid->enableXMin( true );
   grid->enableYMin( true );
   grid->setMajorPen( QPen( USglobal->global_colors.major_ticks, 0, Qt::DotLine ) );
   grid->setMinorPen( QPen( USglobal->global_colors.minor_ticks, 0, Qt::DotLine ) );
   grid->attach( plot );
   plot->setMinimumHeight( 200 );

   lbl_status = new QLabel( "", this );
   lbl_status->setWordWrap( true );
   lbl_status->setPalette( PALET_NORMAL );
   AUTFBACK( lbl_status );
   lbl_status->setFont( QFont( USglobal->config_list.fontFamily, USglobal->config_list.fontSize - 1 ) );

   pb_help  = new QPushButton( us_tr( "Help" ), this );
   pb_make  = new QPushButton( us_tr( "Make corrected copies" ), this );
   pb_close = new QPushButton( us_tr( "Close" ), this );
   QPushButton * buttons[] = { pb_help, pb_make, pb_close };
   for ( int k = 0; k < 3; k++ )
   {
      buttons[ k ]->setFont( QFont( USglobal->config_list.fontFamily, USglobal->config_list.fontSize - 1 ) );
      buttons[ k ]->setMinimumHeight( minHeight1 );
      buttons[ k ]->setPalette( PALET_PUSHB );
   }
   pb_make->setToolTip( us_tr( "Add a corrected copy (<name>_upc) of each curve with an upturn to the produced data;\n"
                               "with All copies start at q set, also an unchanged copy of each curve without an upturn" ) );
   cb_csv = new QCheckBox( us_tr( "Save settings and results to a csv file" ), this );
   cb_csv->setFont( QFont( USglobal->config_list.fontFamily, USglobal->config_list.fontSize - 1 ) );
   cb_csv->setMinimumHeight( minHeight1 );
   cb_csv->setPalette( PALET_NORMAL );
   AUTFBACK( cb_csv );
   cb_csv->setToolTip( us_tr( "Make corrected copies also saves a csv file with a row for each curve: the settings above, the table's values,\n"
                              "the copy made and the points cut or with their SD increased. The rows can be added to a file saved before,\n"
                              "to compare different settings" ) );
   connect( pb_help,  SIGNAL( clicked() ), SLOT( help() ) );
   connect( pb_make,  SIGNAL( clicked() ), SLOT( make() ) );
   connect( pb_close, SIGNAL( clicked() ), SLOT( close() ) );

   QHBoxLayout * hbl_opts = new QHBoxLayout; hbl_opts->setContentsMargins( 0, 0, 0, 0 ); hbl_opts->setSpacing( 2 );
   hbl_opts->addWidget( lbl_q_from );
   hbl_opts->addWidget( le_q_from );
   hbl_opts->addWidget( lbl_qrg );
   hbl_opts->addWidget( le_qrg );
   hbl_opts->addWidget( lbl_end );
   hbl_opts->addWidget( le_end_sd );
   hbl_opts->addWidget( lbl_end2 );
   hbl_opts->addStretch( 1 );
   hbl_opts->addWidget( pb_fit );

   QHBoxLayout * hbl_opts2 = new QHBoxLayout; hbl_opts2->setContentsMargins( 0, 0, 0, 0 ); hbl_opts2->setSpacing( 2 );
   hbl_opts2->addWidget( lbl_rel );
   hbl_opts2->addWidget( le_rel );
   hbl_opts2->addWidget( lbl_rel2 );
   hbl_opts2->addStretch( 1 );
   hbl_opts2->addWidget( cmb_curve, 1 );

   QHBoxLayout * hbl_opts3 = new QHBoxLayout; hbl_opts3->setContentsMargins( 0, 0, 0, 0 ); hbl_opts3->setSpacing( 2 );
   hbl_opts3->addWidget( lbl_start );
   hbl_opts3->addWidget( le_start );
   hbl_opts3->addWidget( lbl_sd_max );
   hbl_opts3->addWidget( le_sd_max );
   hbl_opts3->addWidget( lbl_sd_max2 );
   hbl_opts3->addStretch( 1 );

   QHBoxLayout * hbl_bottom = new QHBoxLayout; hbl_bottom->setContentsMargins( 0, 0, 0, 0 ); hbl_bottom->setSpacing( 0 );
   hbl_bottom->addWidget( pb_help );
   hbl_bottom->addWidget( pb_make, 1 );
   hbl_bottom->addWidget( cb_csv );
   hbl_bottom->addWidget( pb_close );

   // the table and the plot share the height left by the fields and the text, by the handle between them (where it
   // starts: size_table); a taller or shorter window changes the plot only, until it is at its minimum
   qs_split = new QSplitter( Qt::Vertical, this );
   qs_split->addWidget( t_results );
   qs_split->addWidget( plot );
   qs_split->setChildrenCollapsible( false );
   qs_split->setStretchFactor( 0, 0 );
   qs_split->setStretchFactor( 1, 1 );
   qs_split->handle( 1 )->setToolTip( us_tr( "Drag to share the height between the table and the plot" ) );
   connect( qs_split, SIGNAL( splitterMoved( int, int ) ), SLOT( split_handle_moved( int, int ) ) );

   QVBoxLayout * background = new QVBoxLayout( this ); background->setContentsMargins( 0, 0, 0, 0 ); background->setSpacing( 1 );
   background->addWidget( lbl_info );
   background->addLayout( hbl_opts );
   background->addLayout( hbl_opts2 );
   background->addLayout( hbl_opts3 );
   background->addWidget( qs_split, 1 );
   background->addWidget( lbl_status );
   background->addLayout( hbl_bottom );
}

void US_Hydrodyn_Saxs_Buffer_Upturn::usp_config_plot( const QPoint & )
{
   US_PlotChoices * uspc = new US_PlotChoices( usp_plot );
   uspc->exec();
   delete uspc;
}

// The Result column: the width the other columns leave, at least about 40 characters (the table then scrolls
// sideways), less the vertical scroll bar when the rows are taller than the table.
// The table's height, shared with the plot by the handle between them: until the handle is moved, the table is
// fitted to its rows when the window is first shown, after each fit and when its width changes: as tall as its rows,
// up to six, but no taller than leaves the plot 300 pixels; more rows scroll. As the window's height changes, it
// keeps that height, less what the plot needs for its minimum. Once the handle is moved, the table keeps the height
// set by it (the splitter keeps it, less what the plot needs). It keeps at least its header and one line.
void US_Hydrodyn_Saxs_Buffer_Upturn::size_table()
{
   if ( sizing_table )
   {
      return;
   }
   sizing_table = true;
   fit_texts();
   int last   = t_results->columnCount() - 1;
   int others = 0;
   for ( int c = 0; c < last; c++ )
   {
      t_results->resizeColumnToContents( c );
      others += t_results->columnWidth( c );
   }
   int frame      = 2 * t_results->frameWidth();
   int header     = t_results->horizontalHeader()->sizeHint().height();
   int h_bar      = t_results->horizontalScrollBar()->sizeHint().height();
   int v_bar      = t_results->verticalScrollBar()->sizeHint().width();
   int result_min = 40 * t_results->fontMetrics().averageCharWidth();
   int line       = t_results->fontMetrics().lineSpacing();
   // the height of the table and the plot together (not the handle)
   QList < int > sizes = qs_split->sizes();
   int  split_h   = sizes.size() == 2 ? sizes[ 0 ] + sizes[ 1 ] : 0;
   bool auto_h    = !split_moved && isVisible() && split_h > 0;
   bool fit_rows  = auto_h && ( split_pending || t_results->width() != split_width );
   int  height    = t_results->height();
   bool h_scroll  = false;
   // without the vertical scroll bar, then with it when the rows are taller than the table
   for ( int pass = 0; pass < 2; pass++ )
   {
      int avail  = t_results->width() - frame - ( pass ? v_bar : 0 );
      int result = max( avail - others, result_min );
      t_results->setColumnWidth( last, result );
      t_results->resizeRowsToContents();
      h_scroll = others + result > avail;
      int rows_all = 0;
      int rows_six = 0;
      for ( int i = 0; i < t_results->rowCount(); i++ )
      {
         rows_all += t_results->rowHeight( i );
         rows_six += i < 6 ? t_results->rowHeight( i ) : 0;
      }
      int around = header + frame + ( h_scroll ? h_bar : 0 );
      if ( fit_rows )
      {
         height = min( around + rows_six, max( split_h - 300, around + line ) );
      }
      else if ( auto_h )
      {
         height = max( min( split_fitted, split_h - plot->minimumHeight() ), around + line );
      }
      if ( around + rows_all <= height )
      {
         break;
      }
   }
   t_results->setMinimumHeight( header + frame + ( h_scroll ? h_bar : 0 ) + line );
   if ( fit_rows )
   {
      split_pending = false;
      split_width   = t_results->width();
      split_fitted  = height;
   }
   if ( auto_h && height != sizes[ 0 ] )
   {
      qs_split->setSizes( QList < int >() << height << split_h - height );
   }
   sizing_table = false;
}

void US_Hydrodyn_Saxs_Buffer_Upturn::resizeEvent( QResizeEvent * e )
{
   QFrame::resizeEvent( e );
   QTimer::singleShot( 0, this, SLOT( size_table() ) );
}

// from now on the table keeps the height set by the handle; the Result's width follows the vertical scroll bar
void US_Hydrodyn_Saxs_Buffer_Upturn::split_handle_moved( int, int )
{
   split_moved = true;
   QTimer::singleShot( 0, this, SLOT( size_table() ) );
}

// The wrapped texts (the explanation above and the status line) kept at least as tall as their lines at their
// width: a label's minimum height does not follow its width, and the window's minimum height is the sum of its parts'
// minimums, so that the window could otherwise be made too short for what it holds (the plot over the buttons)
void US_Hydrodyn_Saxs_Buffer_Upturn::fit_texts()
{
   if ( !isVisible() )
   {
      return;
   }
   QLabel * texts[] = { lbl_info, lbl_status };
   for ( int k = 0; k < 2; k++ )
   {
      texts[ k ]->setMinimumHeight( texts[ k ]->heightForWidth( texts[ k ]->width() ) );
   }
}

// a text or a part changed its size: the wrapped texts' heights again (a change of width: size_table)
bool US_Hydrodyn_Saxs_Buffer_Upturn::event( QEvent * e )
{
   if ( e->type() == QEvent::LayoutRequest )
   {
      QTimer::singleShot( 0, this, SLOT( fit_texts() ) );
   }
   return QFrame::event( e );
}

void US_Hydrodyn_Saxs_Buffer_Upturn::inputs_changed()
{
   lbl_status->setText( us_tr( "Settings changed: press Fit to update." ) );
   pb_make->setEnabled( false );
}

// Fit from q: a new fit is needed, and the plot marks the value at once
void US_Hydrodyn_Saxs_Buffer_Upturn::q_from_changed()
{
   inputs_changed();
   show_curve( cmb_curve->currentIndex() );
}

// the common start and the SD limit need no new fit: the plot shows the common start
void US_Hydrodyn_Saxs_Buffer_Upturn::start_changed()
{
   double q_start = 0e0;
   double sd_max  = 0e0;
   bool   start_ok = common_start( q_start );
   le_sd_max->setEnabled( start_ok && q_start > 0e0 );
   if ( !start_ok )
   {
      lbl_status->setText( us_tr( "All copies start at q is not a valid q." ) );
   }
   else if ( q_start > 0e0 && !sd_max_factor( sd_max ) )
   {
      lbl_status->setText( us_tr( "SDs below the reliable limit at most is not a valid factor." ) );
   }
   else if ( lbl_status->text().startsWith( us_tr( "All copies start at q is not a valid q" ) ) ||
             lbl_status->text().startsWith( us_tr( "SDs below the reliable limit at most is not a valid factor" ) ) )
   {
      lbl_status->setText( "" );
   }
   show_curve( cmb_curve->currentIndex() );
}

double US_Hydrodyn_Saxs_Buffer_Upturn::rel_fraction()
{
   bool   ok;
   double rel = le_rel->text().toDouble( &ok );
   return ( !ok || rel <= 0e0 ) ? 0.25 : rel;
}

double US_Hydrodyn_Saxs_Buffer_Upturn::splice_factor()
{
   bool   ok;
   double end_sd = le_end_sd->text().toDouble( &ok );
   return ( !ok || end_sd <= 0e0 ) ? 0.5 : end_sd;
}

bool US_Hydrodyn_Saxs_Buffer_Upturn::sd_max_factor( double & k )
{
   k = 0e0;
   if ( le_sd_max->text().trimmed().isEmpty() )
   {
      return true;
   }
   bool ok;
   k = le_sd_max->text().toDouble( &ok );
   if ( !ok || !( k > 0e0 ) || !std::isfinite( k ) )
   {
      k = 0e0;
      return false;
   }
   return true;
}

bool US_Hydrodyn_Saxs_Buffer_Upturn::common_start( double & q_start )
{
   q_start = 0e0;
   if ( le_start->text().trimmed().isEmpty() )
   {
      return true;
   }
   bool ok;
   q_start = le_start->text().toDouble( &ok );
   if ( !ok || !( q_start > 0e0 ) )
   {
      q_start = 0e0;
      return false;
   }
   return true;
}

// fit one curve; the fit range starts at "Fit from q" and ends at q = ( q Rg ) / Rg, iterated as Rg changes
bool US_Hydrodyn_Saxs_Buffer_Upturn::fit_one( const QString & file, fit_result & r )
{
   r = fit_result();
   const vector < double > & q = buffer->f_qs[ file ];
   const vector < double > & I = buffer->f_Is[ file ];
   int n = (int) q.size();
   bool have_err = buffer->f_errors.count( file ) && (int) buffer->f_errors[ file ].size() == n;
   if ( n < 20 )
   {
      r.msg = us_tr( "too few points" );
      return false;
   }
   vector < double > s( n, 1e0 );
   if ( have_err )
   {
      s = buffer->f_errors[ file ];
      for ( int i = 0; i < n; i++ )
      {
         if ( !( s[ i ] > 0e0 ) )
         {
            have_err = false;
            s.assign( n, 1e0 );
            break;
         }
      }
   }

   bool   ok;
   double q_from = le_q_from->text().toDouble( &ok );
   if ( !ok || le_q_from->text().trimmed().isEmpty() )
   {
      q_from = q[ 0 ];
   }
   double qrg_max = le_qrg->text().toDouble( &ok );
   if ( !ok || qrg_max <= 0e0 )
   {
      r.msg = us_tr( "q Rg is not valid" );
      return false;
   }
   int i0 = 0;
   while ( i0 < n && q[ i0 ] < q_from )
   {
      i0++;
   }
   if ( i0 > n - 12 )
   {
      r.msg = us_tr( "too few points above the first q of the fit" );
      return false;
   }

   double q_to = min( 0.06, q[ n - 1 ] );
   if ( q_to <= q[ i0 + 11 ] )
   {
      q_to = q[ min( n - 1, i0 + 40 ) ];
   }

   vector < double > best;
   double best_chi2 = 1e300;
   int    i1        = i0;
   for ( int iter = 0; iter < 5; iter++ )
   {
      i1 = i0;
      while ( i1 + 1 < n && q[ i1 + 1 ] <= q_to )
      {
         i1++;
      }
      int m = i1 - i0 + 1;
      us_upturn_data d;
      d.q = &q[ i0 ];
      d.I = &I[ i0 ];
      d.s = &s[ i0 ];

      // starting points: the solute from the upper part of the range (Guinier corrected), the
      // large scatterer from the excess at the first point, for a few sizes and slopes
      double Rg0 = qrg_max / q_to;
      vector < double > g0;
      for ( int i = i0 + (int) ( 0.7 * ( m - 1 ) ); i <= i1; i++ )
      {
         g0.push_back( I[ i ] * exp( q[ i ] * q[ i ] * Rg0 * Rg0 / 3e0 ) );
      }
      sort( g0.begin(), g0.end() );
      double G0 = g0.size() ? g0[ g0.size() / 2 ] : I[ i1 ];
      if ( !( G0 > 0e0 ) )
      {
         G0 = fabs( I[ i1 ] ) + 1e-30;
      }
      double q0 = q[ i0 ];
      double E0 = I[ i0 ] - G0 * exp( -q0 * q0 * Rg0 * Rg0 / 3e0 );
      if ( !( E0 > 0e0 ) )
      {
         E0 = 0.01 * G0;
      }
      // the starting power laws' amplitude is set at the first point above q = 0: at q = 0 it would be 0 / 0
      int ip = i0;
      while ( ip < i1 && !( q[ ip ] > 0e0 ) )
      {
         ip++;
      }
      double qp = q[ ip ];

      vector < vector < double > > starts;
      if ( best.size() )
      {
         starts.push_back( best );
      }
      double Ras[] = { 150e0, 400e0, 1000e0 };
      double Pas[] = { 3e0, 4e0 };
      for ( int a = 0; a < 3; a++ )
      {
         for ( int b = 0; b < 2; b++ )
         {
            double Ra0 = Ras[ a ];
            double Pa0 = Pas[ b ];
            double ex  = min( 50e0, q0 * q0 * Ra0 * Ra0 / 3e0 );
            double x   = erf( qp * Ra0 / sqrt( 6e0 ) );
            x = x * x * x / qp;
            double pw  = exp( -qp * qp * Rg0 * Rg0 / 3e0 ) * pow( x, Pa0 );
            vector < double > p( UPT_NPAR );
            p[ 0 ] = log( G0 );
            p[ 1 ] = log( Rg0 );
            p[ 2 ] = log( 0.5 * E0 * exp( ex ) );
            p[ 3 ] = log( Ra0 );
            p[ 4 ] = log( ( pw > 0e0 && std::isfinite( pw ) ) ? 0.5 * E0 / pw : 1e-30 );
            p[ 5 ] = log( ( Pa0 - 1e0 ) / ( 4.5e0 - Pa0 ) );
            starts.push_back( p );
         }
      }

      best_chi2 = 1e300;
      for ( int k = 0; k < (int) starts.size(); k++ )
      {
         vector < double > p = starts[ k ];
         LM::lm_control_struct control = LM::lm_control_double;
         control.printflags = 0;
         control.maxcall    = 300;
         LM::lm_status_struct status;
         LM::lm_use_norm = LM::lm_enorm;
         LM::lmmin( UPT_NPAR, &p[ 0 ], m, (const void *) &d, us_upturn_eval,
                    (const LM::lm_control_struct *) &control, &status, 0 );
         double c2 = us_upturn_chi2( &p[ 0 ], d, m );
         if ( std::isfinite( c2 ) && c2 < best_chi2 )
         {
            best_chi2 = c2;
            best      = p;
         }
      }
      if ( !best.size() )
      {
         r.msg = us_tr( "the fit failed" );
         return false;
      }
      double G, Rg, Ga, Ra, Ba, Pa;
      us_upturn_par( &best[ 0 ], G, Rg, Ga, Ra, Ba, Pa );
      double q_new = qrg_max / Rg;
      q_new = max( q_new, q[ min( n - 1, i0 + 11 ) ] );
      q_new = min( q_new, q[ n - 1 ] );
      if ( fabs( q_new - q_to ) < 0.01 * q_to )
      {
         q_to = q_new;
         break;
      }
      q_to = q_new;
   }
   // the final range
   i1 = i0;
   while ( i1 + 1 < n && q[ i1 + 1 ] <= q_to )
   {
      i1++;
   }
   int m = i1 - i0 + 1;
   us_upturn_data d;
   d.q = &q[ i0 ];
   d.I = &I[ i0 ];
   d.s = &s[ i0 ];
   best_chi2 = us_upturn_chi2( &best[ 0 ], d, m );

   r.ok         = true;
   r.par        = best;
   r.q_fit_from = q[ i0 ];
   r.ra_min     = 1.3e0 / q[ i0 ];
   r.q_fit_to   = q[ i1 ];
   r.npts       = m;
   r.chi2r      = best_chi2 / (double) max( 1, m - UPT_NPAR );
   us_upturn_par( &best[ 0 ], r.G, r.Rg, r.Ga, r.Ra, r.Ba, r.Pa );

   // the parameters' covariance from the Jacobian of the residuals (central differences), scaled up by
   // the reduced chi^2 when that is above 1 (or by it, without errors)
   vector < double > jac( m * UPT_NPAR );
   vector < double > hstep( UPT_NPAR );
   {
      vector < double > fp( m );
      vector < double > fm( m );
      int info = 0;
      for ( int j = 0; j < UPT_NPAR; j++ )
      {
         vector < double > pp = best;
         vector < double > pm = best;
         hstep[ j ] = 1e-5 * max( 1e0, fabs( best[ j ] ) );
         pp[ j ] += hstep[ j ];
         pm[ j ] -= hstep[ j ];
         us_upturn_eval( &pp[ 0 ], m, (const void *) &d, &fp[ 0 ], &info );
         us_upturn_eval( &pm[ 0 ], m, (const void *) &d, &fm[ 0 ], &info );
         for ( int i = 0; i < m; i++ )
         {
            jac[ i * UPT_NPAR + j ] = ( fp[ i ] - fm[ i ] ) / ( 2e0 * hstep[ j ] );
         }
      }
   }
   vector < double > jtj( UPT_NPAR * UPT_NPAR, 0e0 );
   for ( int a = 0; a < UPT_NPAR; a++ )
   {
      for ( int b = 0; b < UPT_NPAR; b++ )
      {
         double sum = 0e0;
         for ( int i = 0; i < m; i++ )
         {
            sum += jac[ i * UPT_NPAR + a ] * jac[ i * UPT_NPAR + b ];
         }
         jtj[ a * UPT_NPAR + b ] = sum;
      }
   }
   vector < double > cov;
   bool have_cov = us_upturn_invert( jtj, UPT_NPAR, cov );
   if ( !have_cov )
   {
      // a parameter with no effect (e.g. a power law that has vanished): a tiny ridge gives it a huge
      // variance, which its zero derivative then keeps out of the propagated error
      double dmax = 0e0;
      for ( int a = 0; a < UPT_NPAR; a++ )
      {
         dmax = max( dmax, jtj[ a * UPT_NPAR + a ] );
      }
      vector < double > jtj_r = jtj;
      for ( int a = 0; a < UPT_NPAR; a++ )
      {
         jtj_r[ a * UPT_NPAR + a ] += 1e-12 * dmax;
      }
      have_cov = dmax > 0e0 && us_upturn_invert( jtj_r, UPT_NPAR, cov );
   }
   double cov_scale = have_err ? max( 1e0, r.chi2r ) : r.chi2r;

   r.large     .resize( n );
   r.large_sd  .resize( n );
   r.solute    .resize( n );
   r.sd_bounded.assign( n, false );
   for ( int i = 0; i < n; i++ )
   {
      r.large [ i ] = us_upturn_large ( q[ i ], &best[ 0 ] );
      r.solute[ i ] = us_upturn_solute( q[ i ], &best[ 0 ] );
      double var = 0e0;
      if ( have_cov )
      {
         double g[ UPT_NPAR ];
         for ( int j = 0; j < UPT_NPAR; j++ )
         {
            vector < double > pp = best;
            vector < double > pm = best;
            pp[ j ] += hstep[ j ];
            pm[ j ] -= hstep[ j ];
            g[ j ] = ( us_upturn_large( q[ i ], &pp[ 0 ] ) - us_upturn_large( q[ i ], &pm[ 0 ] ) ) / ( 2e0 * hstep[ j ] );
         }
         for ( int a = 0; a < UPT_NPAR; a++ )
         {
            for ( int b = 0; b < UPT_NPAR; b++ )
            {
               var += g[ a ] * cov[ a * UPT_NPAR + b ] * g[ b ];
            }
         }
         var *= cov_scale;
      }
      // linearized from the covariance, the term's SD can exceed anything the data allow when the fit is poorly
      // determined; with both parts not negative, the term is off by at most the larger of itself and the rest of the
      // intensity (and an SD that is not finite is taken as that)
      double bound = max( fabs( r.large[ i ] ), fabs( I[ i ] - r.large[ i ] ) );
      double sd    = ( var > 0e0 && std::isfinite( var ) ) ? sqrt( var ) : 0e0;
      if ( ( have_cov && !std::isfinite( var ) ) || sd > bound )
      {
         sd = bound;
         r.sd_bounded[ i ] = true;
      }
      r.large_sd[ i ] = sd;
   }

   // an upturn: the term is well above the noise and not negligible next to the solute at the first point
   double noise0 = have_err ? s[ i0 ] : sqrt( r.chi2r );
   r.upturn = r.large[ i0 ] > 3e0 * noise0 && r.large[ i0 ] > 0.05 * r.solute[ i0 ];
   if ( !r.upturn )
   {
      r.msg        = us_tr( "no upturn: left unchanged" );
      r.i_reliable = 0;
      r.i_end      = 0;
      return true;
   }

   // the splice: subtract below the point from which the term stays under the threshold (in the data's
   // standard deviations), but at least up to the end of the fit
   double end_sd = splice_factor();
   int last_big = i0;
   for ( int i = i0; i < n; i++ )
   {
      double noise = have_err ? s[ i ] : sqrt( r.chi2r );
      if ( r.large[ i ] >= end_sd * noise )
      {
         last_big = i;
      }
   }
   r.i_end = min( n, max( last_big + 1, i1 + 1 ) );

   // reliable from the point above which the term stays at most rel times the solute's intensity
   double rel = rel_fraction();
   r.i_reliable = i0;
   for ( int i = i0; i < r.i_end; i++ )
   {
      if ( r.large[ i ] > rel * r.solute[ i ] )
      {
         r.i_reliable = i + 1;
      }
   }
   if ( r.i_reliable >= r.i_end )
   {
      r.msg = us_tr( "the upturn dominates the whole fitted range: no reliable correction" );
      r.upturn = false;
      r.ok     = false;
      return false;
   }
   r.msg = r.i_reliable
      ? QString( us_tr( "upturn; %1 point(s) below q %2 not reliable" ) ).arg( r.i_reliable ).arg( q[ r.i_reliable ], 0, 'g', 4 )
      : us_tr( "upturn; corrected throughout" );
   r.msg_lines = QStringList() << r.msg;

   // above the reliable limit, the term's SD against the corrected intensity: above half of it, the fit can not tell
   // how much of the low-q intensity belongs to each term
   r.sd_ratio   = 0e0;
   r.q_sd_ratio = 0e0;
   for ( int i = r.i_reliable; i < r.i_end; i++ )
   {
      double rest = fabs( I[ i ] - r.large[ i ] );
      if ( rest > 0e0 && r.large_sd[ i ] / rest > r.sd_ratio )
      {
         r.sd_ratio   = r.large_sd[ i ] / rest;
         r.q_sd_ratio = q[ i ];
      }
   }
   r.poor = r.sd_ratio > 0.5;
   if ( r.poor )
   {
      r.msg_lines << QString( us_tr( "poorly determined: the term's SD is up to %1 x the corrected I(q) (q %2)" ) )
         .arg( r.sd_ratio, 0, 'g', 3 ).arg( r.q_sd_ratio, 0, 'g', 4 );
      r.msg += "; " + r.msg_lines.back();
   }
   // the large scatterer's Rg is measured by its Guinier region (q Ra below about 1.3): with Ra above 1.3 / the first
   // fitted q, that region is below the fitted data, and Ra is set by where the model's term turns into its power law,
   // which depends on the model's shape
   r.ra_undetermined = r.Ra > r.ra_min;
   if ( r.ra_undetermined )
   {
      r.msg_lines << QString( us_tr( "the large scatterer's Rg is not determined: it is above %1 A (1.3 / the first fitted q), "
                                     "its Guinier region below the fitted data" ) ).arg( r.ra_min, 0, 'f', 0 );
      r.msg += "; " + r.msg_lines.back();
   }
   return true;
}

void US_Hydrodyn_Saxs_Buffer_Upturn::fit()
{
   results.clear();
   int n_corr = 0;
   int n_poor = 0;
   for ( int k = 0; k < (int) files.size(); k++ )
   {
      fit_result r;
      bool ok = fit_one( files[ k ], r );
      results[ files[ k ] ] = r;
      for ( int c = 1; c < t_results->columnCount(); c++ )
      {
         t_results->setItem( k, c, cell( "" ) );
      }
      if ( r.par.size() )
      {
         const vector < double > & q = buffer->f_qs[ files[ k ] ];
         t_results->setItem( k, 1, cell( QString( "%1 - %2" ).arg( r.q_fit_from, 0, 'g', 4 ).arg( r.q_fit_to, 0, 'g', 4 ) ) );
         t_results->setItem( k, 2, cell( QString::number( r.G, 'g', 4 ) ) );
         t_results->setItem( k, 3, cell( QString::number( r.Rg, 'f', 1 ) ) );
         if ( r.ra_undetermined )
         {
            QTableWidgetItem * it = cell( QString( us_tr( "%1 (not determined)" ) ).arg( r.Ra, 0, 'f', 0 ) );
            it->setToolTip( QString( us_tr( "Above %1 A (1.3 / the first fitted q, %2), the large scatterer's Guinier region (q Rg below about 1.3)\n"
                                            "is below the fitted data: its Rg is then set by where the model's term turns into its power law,\n"
                                            "which depends on the model's shape. It is not a measured Rg; the subtraction over the data can still be right." ) )
                            .arg( r.ra_min, 0, 'f', 0 ).arg( r.q_fit_from, 0, 'g', 4 ) );
            t_results->setItem( k, 4, it );
         }
         else
         {
            t_results->setItem( k, 4, cell( QString::number( r.Ra, 'f', 0 ) ) );
         }
         t_results->setItem( k, 5, cell( QString::number( r.Pa, 'f', 2 ) ) );
         t_results->setItem( k, 6, cell( QString::number( r.chi2r, 'f', 2 ) ) );
         if ( ok && r.upturn )
         {
            t_results->setItem( k, 7, cell( QString::number( q[ r.i_reliable ], 'g', 4 ) ) );
            t_results->setItem( k, 8, cell( r.i_end < (int) q.size() ? QString::number( q[ r.i_end ], 'g', 4 ) : us_tr( "all" ) ) );
            t_results->setItem( k, 9, cell( QString::number( r.sd_ratio, 'g', 3 ) ) );
            n_corr++;
            n_poor += r.poor ? 1 : 0;
         }
      }
      // the outcome and each note on a line of its own (the main window gets the one-line message)
      QString result = r.msg_lines.size() ? r.msg_lines.join( "\n" ) : r.msg;
      QTableWidgetItem * it_result = cell( result, false );
      it_result->setToolTip( result );
      t_results->setItem( k, 10, it_result );
   }
   split_pending = true;
   size_table();
   lbl_status->setText( QString( us_tr( "%1 of %2 curve(s) have an upturn to correct." ) ).arg( n_corr ).arg( files.size() )
                        + ( n_poor
                            ? QString( us_tr( " %1 of them poorly determined: the term's SD is above half the corrected I(q) "
                                              "above the reliable limit (see the table)." ) ).arg( n_poor )
                            : QString( "" ) ) );
   pb_make->setEnabled( n_corr > 0 );
   show_curve( cmb_curve->currentIndex() );
}

void US_Hydrodyn_Saxs_Buffer_Upturn::clear_plot()
{
   for ( int i = 0; i < (int) plot_curves.size(); i++ )
   {
      plot_curves[ i ]->detach();
      delete plot_curves[ i ];
   }
   plot_curves.clear();
   for ( int i = 0; i < (int) plot_markers.size(); i++ )
   {
      plot_markers[ i ]->detach();
      delete plot_markers[ i ];
   }
   plot_markers.clear();
}

void US_Hydrodyn_Saxs_Buffer_Upturn::show_curve( int k )
{
   clear_plot();
   if ( k < 0 || k >= (int) files.size() || !results.count( files[ k ] ) )
   {
      plot->replot();
      return;
   }
   const QString & file = files[ k ];
   const fit_result & r = results[ file ];
   const vector < double > & q = buffer->f_qs[ file ];
   const vector < double > & I = buffer->f_Is[ file ];
   int n = (int) q.size();
   // show up to a few times the splice (or the fit's end)
   double q_show = r.par.size() ? 3e0 * ( r.upturn && r.i_end < n ? q[ r.i_end ] : r.q_fit_to ) : q[ n - 1 ];
   int n_show = 0;
   while ( n_show < n && q[ n_show ] <= q_show )
   {
      n_show++;
   }

   auto add_curve = [ & ]( const QString & title, const vector < double > & x, const vector < double > & y,
                           QPen pen, bool dots ) {
      vector < double > xs;
      vector < double > ys;
      for ( int i = 0; i < (int) x.size(); i++ )
      {
         if ( x[ i ] > 0e0 && y[ i ] > 0e0 && std::isfinite( y[ i ] ) )
         {
            xs.push_back( x[ i ] );
            ys.push_back( y[ i ] );
         }
      }
      if ( !xs.size() )
      {
         return;
      }
      QwtPlotCurve * c = new QwtPlotCurve( title );
      if ( dots )
      {
         c->setStyle( QwtPlotCurve::NoCurve );
         c->setSymbol( new QwtSymbol( QwtSymbol::Ellipse, QBrush( pen.color() ), QPen( pen.color() ), QSize( 3, 3 ) ) );
      }
      else
      {
         c->setStyle( QwtPlotCurve::Lines );
         c->setPen( pen );
      }
      c->setSamples( &xs[ 0 ], &ys[ 0 ], (int) xs.size() );
      c->attach( plot );
      plot_curves.push_back( c );
   };
   auto add_marker = [ & ]( double x, QColor color, const QString & label ) {
      QwtPlotMarker * mk = new QwtPlotMarker;
      mk->setLineStyle( QwtPlotMarker::VLine );
      mk->setLinePen( QPen( color, 1, Qt::DashLine ) );
      mk->setXValue( x );
      mk->setLabel( QwtText( label ) );
      mk->setLabelAlignment( Qt::AlignRight | Qt::AlignTop );
      mk->attach( plot );
      plot_markers.push_back( mk );
   };

   vector < double > xq( q.begin(), q.begin() + n_show );
   vector < double > yI( I.begin(), I.begin() + n_show );

   // the intensity axis spans the data shown; the model terms are drawn only within it
   double y_lo = 1e300;
   double y_hi = 0e0;
   for ( int i = 0; i < n_show; i++ )
   {
      if ( I[ i ] > 0e0 )
      {
         y_lo = min( y_lo, I[ i ] );
         y_hi = max( y_hi, I[ i ] );
      }
   }
   if ( !( y_hi > 0e0 ) )
   {
      y_lo = 1e-3;
      y_hi = 1e0;
   }
   y_lo /= 3e0;
   y_hi *= 3e0;
   auto clip = [ & ]( vector < double > v ) {
      for ( int i = 0; i < (int) v.size(); i++ )
      {
         if ( v[ i ] < y_lo )
         {
            v[ i ] = 0e0;                       // not drawn
         }
      }
      return v;
   };

   add_curve( us_tr( "data" ), xq, yI, QPen( Qt::lightGray ), true );
   if ( r.par.size() )
   {
      vector < double > tot( n_show );
      vector < double > lg( r.large.begin(), r.large.begin() + n_show );
      vector < double > so( r.solute.begin(), r.solute.begin() + n_show );
      for ( int i = 0; i < n_show; i++ )
      {
         tot[ i ] = r.large[ i ] + r.solute[ i ];
      }
      if ( r.upturn )
      {
         // corrected points up to the splice (above it the curve is the data)
         vector < double > xc;
         vector < double > yc;
         vector < double > xu;
         vector < double > yu;
         for ( int i = 0; i < min( n_show, r.i_end ); i++ )
         {
            double v = I[ i ] - r.large[ i ];
            if ( i < r.i_reliable )
            {
               xu.push_back( q[ i ] );
               yu.push_back( v );
            }
            else
            {
               xc.push_back( q[ i ] );
               yc.push_back( v );
            }
         }
         add_curve( us_tr( "corrected" ), xc, yc, QPen( Qt::yellow ), true );
         add_curve( us_tr( "corrected, not reliable" ), xu, yu, QPen( QColor( 255, 140, 0 ) ), true );
      }
      add_curve( us_tr( "fit" ), xq, clip( tot ), QPen( Qt::green, 2 ), false );
      add_curve( us_tr( "upturn (large scatterer)" ), xq, clip( lg ), QPen( Qt::red, 1, Qt::DashLine ), false );
      add_curve( us_tr( "solute" ), xq, clip( so ), QPen( Qt::cyan, 1, Qt::DashDotLine ), false );
      if ( r.upturn )
      {
         add_marker( q[ r.i_reliable ], Qt::red, us_tr( "reliable" ) );
      }
      bool at_fit_end = r.upturn && r.i_end < n && fabs( q[ r.i_end ] - r.q_fit_to ) < 0.02 * r.q_fit_to;
      if ( r.upturn && r.i_end < n && !at_fit_end )
      {
         add_marker( q[ r.i_end ], Qt::yellow, us_tr( "splice" ) );
      }
      add_marker( r.q_fit_to, Qt::green, at_fit_end ? us_tr( "fit end = splice" ) : us_tr( "fit end" ) );
   }
   // Fit from q, as entered (before Fit is pressed too), when above the curve's first point
   bool   from_ok = false;
   double q_from  = le_q_from->text().trimmed().toDouble( &from_ok );
   if ( from_ok && n_show > 0 && q_from > q[ 0 ] && q_from <= q[ n_show - 1 ] )
   {
      add_marker( q_from, Qt::green, us_tr( "fit start" ) );
      plot_markers.back()->setLabelAlignment( Qt::AlignRight | Qt::AlignVCenter );   // the other labels are at the top or the bottom
   }
   double q_start = 0e0;
   if ( common_start( q_start ) && q_start > 0e0 )
   {
      add_marker( q_start, Qt::magenta, us_tr( "common start" ) );
      plot_markers.back()->setLabelAlignment( Qt::AlignRight | Qt::AlignBottom );   // clear of the reliable limit's label
   }
   plot->setTitle( QwtText( file, QwtText::PlainText ) );
   plot->setAxisAutoScale( QwtPlot::xBottom );
   plot->setAxisScale( QwtPlot::yLeft, y_lo, y_hi );
   plot->replot();
}

void US_Hydrodyn_Saxs_Buffer_Upturn::make()
{
   // the copies made selected and shown in the Data Utility at the end (US_Hydrodyn_Saxs_Buffer_Produced)
   US_Hydrodyn_Saxs_Buffer_Produced produced( buffer );
   // a common start: every copy starts there (curves without an upturn copied unchanged), no question asked
   double q_start = 0e0;
   if ( !common_start( q_start ) )
   {
      lbl_status->setText( us_tr( "All copies start at q is not a valid q: no copies made." ) );
      return;
   }
   bool    start_set = q_start > 0e0;
   double  rel       = rel_fraction();
   QString rel_text  = QString::number( rel, 'g', 4 );
   // the limit on the SD increase below the reliable limit (with a common start; 0: none)
   double  sd_max    = 0e0;
   if ( start_set && !sd_max_factor( sd_max ) )
   {
      lbl_status->setText( us_tr( "SDs below the reliable limit at most is not a valid factor: no copies made." ) );
      return;
   }
   QString sd_max_text = QString::number( sd_max, 'g', 4 );

   map < QString, bool > existing;
   for ( int i = 0; i < buffer->lb_files->count(); i++ )
   {
      existing[ buffer->lb_files->item( i )->text() ] = true;
   }
   map < QString, double > concs = buffer->current_concs( true );

   // the points below the reliable limit: proposed to the user, cut or keep
   QStringList unreliable;
   for ( int k = 0; !start_set && k < (int) files.size(); k++ )
   {
      if ( results.count( files[ k ] ) && results[ files[ k ] ].ok && results[ files[ k ] ].upturn && results[ files[ k ] ].i_reliable > 0 )
      {
         const fit_result & r = results[ files[ k ] ];
         unreliable << QString( us_tr( "%1: %2 point(s) below q %3" ) ).arg( files[ k ] ).arg( r.i_reliable )
            .arg( buffer->f_qs[ files[ k ] ][ r.i_reliable ], 0, 'g', 4 );
      }
   }
   bool cut = true;
   if ( unreliable.size() )
   {
      QMessageBox mb( QMessageBox::Question, windowTitle(),
                      QString( us_tr( "Below these points the upturn is more than %1 x the solute's I(q), so the "
                                      "corrected values depend on the model (orange in the plot):\n\n%2\n\n"
                                      "Cut them from the corrected copies, or keep them (corrected, and noted in the header)?" ) )
                      .arg( rel_text ).arg( unreliable.join( "\n" ) ),
                      QMessageBox::NoButton, this );
      QPushButton * b_cut  = mb.addButton( us_tr( "Cut them" ), QMessageBox::AcceptRole );
      QPushButton * b_keep = mb.addButton( us_tr( "Keep them, noted" ), QMessageBox::AcceptRole );
      mb.addButton( QMessageBox::Cancel );
      mb.setDefaultButton( b_cut );
      mb.exec();
      if ( mb.clickedButton() == b_cut )
      {
         cut = true;
      }
      else if ( mb.clickedButton() == b_keep )
      {
         cut = false;
      }
      else
      {
         return;
      }
   }
   // the csv file's rows: the curve, its copy, the settings as used, the results and what was done to the copy's points
   QString csv_settings;
   {
      bool   ok;
      double q_from = le_q_from->text().toDouble( &ok );
      csv_settings = QString( "%1,%2,%3,%4,%5,%6" )
         .arg( ok ? us_upturn_csv_num( q_from ) : QString( "" ) )
         .arg( us_upturn_csv_num( le_qrg->text().toDouble() ) )
         .arg( us_upturn_csv_num( splice_factor() ) )
         .arg( us_upturn_csv_num( rel ) )
         .arg( start_set ? us_upturn_csv_num( q_start ) : QString( "" ) )
         .arg( sd_max > 0e0 ? us_upturn_csv_num( sd_max ) : QString( "" ) );
   }
   QStringList csv_rows;
   auto add_csv_row = [ & ]( const QString & file, const QString & copy, const QString & below, const QString & points, const QString & note ) {
      csv_rows << QStringList( { us_upturn_csv_text( file ), us_upturn_csv_text( copy ), csv_settings, us_upturn_csv_text( below ), csv_results( file ), points,
                                 us_upturn_csv_text( results[ file ].msg + note ) } ).join( "," );
   };
   const QString no_points = ",,,";   // no copy: its first q and the numbers of points are empty

   int n_made   = 0;
   int n_copied = 0;
   for ( int k = 0; k < (int) files.size(); k++ )
   {
      const QString & file = files[ k ];
      if ( !results.count( file ) )
      {
         continue;
      }
      const fit_result & r = results[ file ];
      bool copy_only = start_set && r.ok && !r.upturn;   // no upturn: copied unchanged from the common start
      if ( ( !r.ok || !r.upturn ) && !copy_only )
      {
         buffer->editor_msg( "dark blue", QString( us_tr( "Upturn correction: %1: %2" ) ).arg( file ).arg( r.msg ) );
         add_csv_row( file, "", "", no_points, "" );
         continue;
      }
      const vector < double > & q  = buffer->f_qs[ file ];
      const vector < double > & I  = buffer->f_Is[ file ];
      const vector < QString > & qs = buffer->f_qs_string[ file ];
      bool have_err = buffer->f_errors.count( file ) && buffer->f_errors[ file ].size() == q.size();
      int n = (int) q.size();

      int i_first = cut ? r.i_reliable : 0;
      if ( start_set )
      {
         i_first = 0;
         while ( i_first < n && q[ i_first ] < q_start )
         {
            i_first++;
         }
         if ( i_first >= n )
         {
            buffer->editor_msg( "dark red", QString( us_tr( "Upturn correction: %1: no point at or above q %2 (the common start): no copy made" ) )
                                .arg( file ).arg( q_start, 0, 'g', 5 ) );
            add_csv_row( file, "", "", no_points, us_tr( "; no point at or above the common start: no copy made" ) );
            continue;
         }
      }

      QString name = file + "_upc";
      int ext = 0;
      while ( existing.count( name ) )
      {
         name = file + QString( "_upc%1" ).arg( ++ext );
      }
      existing[ name ] = true;

      // the SD at the reliable limit: the mean SD of the copy's first (up to) 5 reliable points; the SDs increased below
      // it are limited to sd_max times that
      double sd_ref = 0e0;
      int    n_ref  = 0;
      if ( start_set && sd_max > 0e0 && have_err && !copy_only && i_first < r.i_reliable )
      {
         for ( int i = r.i_reliable; i < n && n_ref < 5; i++, n_ref++ )
         {
            double e = buffer->f_errors[ file ][ i ];
            double v = e * e + ( i < r.i_end ? r.large_sd[ i ] * r.large_sd[ i ] : 0e0 );
            sd_ref += sqrt( v );
         }
         if ( n_ref )
         {
            sd_ref /= (double) n_ref;
         }
      }
      double sd_lim = sd_max * sd_ref;

      vector < double > nq;
      vector < double > nI;
      vector < double > ne;
      vector < QString > nqs;
      int n_raised  = 0;
      int n_limited = 0;
      for ( int i = i_first; i < n; i++ )
      {
         nq.push_back( q[ i ] );
         nqs.push_back( i < (int) qs.size() ? qs[ i ] : QString::number( q[ i ] ) );
         if ( !copy_only && i < r.i_end )
         {
            nI.push_back( I[ i ] - r.large[ i ] );
            if ( have_err )
            {
               double e = buffer->f_errors[ file ][ i ];
               double v = e * e + r.large_sd[ i ] * r.large_sd[ i ];
               // kept below the reliable limit by the common start: the term's excess over the reliable fraction added
               double x = r.large[ i ] - rel * r.solute[ i ];
               if ( start_set && i < r.i_reliable && x > 0e0 )
               {
                  double v0 = v;   // without the increase
                  v += x * x;
                  n_raised++;
                  if ( sd_lim > 0e0 && v > sd_lim * sd_lim )
                  {
                     v = max( v0, sd_lim * sd_lim );
                     n_limited++;
                  }
               }
               ne.push_back( sqrt( v ) );
            }
         }
         else
         {
            nI.push_back( I[ i ] );
            if ( have_err )
            {
               ne.push_back( buffer->f_errors[ file ][ i ] );
            }
         }
      }

      buffer->lb_created_files->addItem( name );
      buffer->lb_created_files->scrollToItem( buffer->lb_created_files->item( buffer->lb_created_files->count() - 1 ) );
      buffer->lb_files->addItem( name );
      buffer->lb_files->scrollToItem( buffer->lb_files->item( buffer->lb_files->count() - 1 ) );
      buffer->created_files_not_saved[ name ] = true;
      buffer->f_pos      [ name ] = buffer->f_qs.size();
      buffer->f_qs_string[ name ] = nqs;
      buffer->f_qs       [ name ] = nq;
      buffer->f_Is       [ name ] = nI;
      if ( have_err )
      {
         buffer->f_errors[ name ] = ne;
      }
      if ( buffer->f_psv.count( file ) )
      {
         buffer->f_psv[ name ] = buffer->f_psv[ file ];
      }
      if ( buffer->f_I0se.count( file ) )
      {
         buffer->f_I0se[ name ] = buffer->f_I0se[ file ];
      }
      if ( buffer->f_conc.count( file ) )
      {
         buffer->f_conc[ name ] = buffer->f_conc[ file ];
      }
      QString below;
      if ( start_set )
      {
         if ( i_first > 0 )
         {
            below = QString( us_tr( "; the %1 point(s) below q %2 (the common start) cut" ) ).arg( i_first ).arg( q_start, 0, 'g', 5 );
         }
         if ( !copy_only && i_first < r.i_reliable )
         {
            below += QString( us_tr( "; from q %1 to below q %2, where the term exceeds %3 x the solute, the correction is not reliable" ) )
               .arg( q[ i_first ], 0, 'g', 5 ).arg( q[ r.i_reliable ], 0, 'g', 5 ).arg( rel_text );
            below += have_err
               ? QString( us_tr( ": the SD of %1 point(s) there increased by the term's excess over %2 x the solute, in quadrature" ) )
               .arg( n_raised ).arg( rel_text )
               : QString( us_tr( ": no SD to increase" ) );
            if ( have_err && sd_lim > 0e0 )
            {
               below += QString( us_tr( ", at most to %1 x %2 (the mean SD of the first %3 reliable points): %4 limited" ) )
                  .arg( sd_max_text ).arg( sd_ref, 0, 'g', 5 ).arg( n_ref ).arg( n_limited );
            }
         }
      }
      else
      {
         below = cut
            ? QString( us_tr( "; the %1 point(s) below q %2, where the term exceeds %3 x the solute, cut" ) )
            .arg( r.i_reliable ).arg( q[ r.i_reliable ], 0, 'g', 5 ).arg( rel_text )
            : QString( us_tr( "; below q %1, where the term exceeds %2 x the solute, the correction is not reliable" ) )
            .arg( q[ r.i_reliable ], 0, 'g', 5 ).arg( rel_text );
      }
      // the term's SD: where the copy has it bounded; a poorly determined fit
      if ( !copy_only )
      {
         int n_bounded = 0;
         for ( int i = i_first; i < r.i_end && i < (int) r.sd_bounded.size(); i++ )
         {
            n_bounded += r.sd_bounded[ i ] ? 1 : 0;
         }
         if ( have_err && n_bounded )
         {
            below += QString( us_tr( "; the term's SD limited at %1 point(s) to the larger of the term and the rest of the intensity" ) )
               .arg( n_bounded );
         }
         if ( r.poor )
         {
            below += QString( us_tr( "; poorly determined: above the reliable limit, the term's SD is up to %1 x the corrected I(q) (at q %2)" ) )
               .arg( r.sd_ratio, 0, 'g', 3 ).arg( r.q_sd_ratio, 0, 'g', 5 );
         }
      }
      if ( copy_only )
      {
         buffer->f_header[ name ] = QString( us_tr( " Upturn correction: %1 has no upturn; copied unchanged%2" ) ).arg( file ).arg( below );
      }
      else
      {
         buffer->f_header[ name ] = QString( us_tr( " Upturn corrected: %1 minus a large-scatterer term (Guinier + power law, Rg %2, "
                                                    "slope %3) fitted with a solute Guinier (Rg %4 A) over q %5 to %6, subtracted below q %7%8" ) )
            .arg( file )
            .arg( r.ra_undetermined
                  ? QString( us_tr( "%1 A (not determined: above 1.3 / the first fitted q = %2 A)" ) ).arg( r.Ra, 0, 'f', 0 ).arg( r.ra_min, 0, 'f', 0 )
                  : QString( us_tr( "%1 A" ) ).arg( r.Ra, 0, 'f', 0 ) )
            .arg( r.Pa, 0, 'f', 2 )
            .arg( r.Rg, 0, 'f', 2 )
            .arg( r.q_fit_from, 0, 'g', 5 )
            .arg( r.q_fit_to, 0, 'g', 5 )
            .arg( r.i_end < n ? QString::number( q[ r.i_end ], 'g', 5 ) : us_tr( "the end" ) )
            .arg( below );
      }

      buffer->update_csv_conc();
      if ( concs.count( file ) && concs[ file ] != 0e0 )
      {
         for ( unsigned int i = 0; i < buffer->csv_conc.data.size(); i++ )
         {
            if ( buffer->csv_conc.data[ i ].size() > 1 && buffer->csv_conc.data[ i ][ 0 ] == name )
            {
               buffer->csv_conc.data[ i ][ 1 ] = QString( "%1" ).arg( concs[ file ] );
            }
         }
      }
      add_csv_row( file, name,
                   copy_only || !r.i_reliable ? "" :
                   ( i_first >= r.i_reliable ? "cut" : ( start_set ? "kept from the common start" : "kept" ) ),
                   QString( "%1,%2,%3,%4" ).arg( us_upturn_csv_num( q[ i_first ] ) ).arg( i_first ).arg( n_raised ).arg( n_limited ),
                   copy_only ? us_tr( "; copied unchanged" ) : QString( "" ) );
      if ( copy_only )
      {
         buffer->editor_msg( "black", QString( us_tr( "Upturn correction: %1 copied unchanged from %2 (no upturn)%3" ) ).arg( name ).arg( file ).arg( below ) );
         n_copied++;
      }
      else
      {
         buffer->editor_msg( "black", QString( us_tr( "Upturn correction: %1 made from %2%3" ) ).arg( name ).arg( file ).arg( below ) );
         n_made++;
      }
   }
   if ( buffer->conc_widget )
   {
      buffer->conc_window->refresh( buffer->csv_conc );
   }
   buffer->update_enables();
   QString csv_done = cb_csv->isChecked() ? " " + save_csv( csv_rows ) : QString( "" );
   lbl_status->setText( ( n_copied
                        ? QString( us_tr( "%1 corrected cop(ies) and %2 unchanged cop(ies) of curves without an upturn, all from q %3, "
                                          "added to the produced data." ) ).arg( n_made ).arg( n_copied ).arg( q_start, 0, 'g', 5 )
                        : QString( us_tr( "%1 corrected cop(ies) added to the produced data." ) ).arg( n_made ) ) + csv_done );
}

// the csv file's columns; rows are added only to a file with the same ones
QString US_Hydrodyn_Saxs_Buffer_Upturn::csv_header()
{
   return
      "\"Curve\",\"Copy\","
      // the settings
      "\"Fit from q [1/A]\",\"Fit up to q Rg\",\"Subtract until the upturn is below [x SD]\","
      "\"Reliable where the upturn is at most [x solute I(q)]\",\"All copies start at q [1/A]\","
      "\"SDs below the reliable limit at most [x SD at the limit]\",\"Points below the reliable limit\","
      // csv_results()
      "\"Fit q min [1/A]\",\"Fit q max [1/A]\",\"Fitted points\",\"Solute I(0)\",\"Solute Rg [A]\","
      "\"Large scatterer I(0)\",\"Large scatterer Rg [A]\",\"Large scatterer Rg determined\","
      "\"Power-law amplitude\",\"Power-law slope\",\"Reduced chi^2\",\"Reliable from q [1/A]\","
      "\"Subtracted below q [1/A]\",\"Largest term SD / corrected I\",\"Largest term SD / corrected I at q [1/A]\","
      // the copy
      "\"Copy from q [1/A]\",\"Points cut\",\"Points with SD increased\",\"SD increases limited\",\"Result\"";
}

QString US_Hydrodyn_Saxs_Buffer_Upturn::csv_results( const QString & file )
{
   const fit_result & r = results[ file ];
   const vector < double > & q = buffer->f_qs[ file ];
   QStringList v;
   if ( r.par.size() )
   {
      v << us_upturn_csv_num( r.q_fit_from ) << us_upturn_csv_num( r.q_fit_to ) << QString::number( r.npts )
        << us_upturn_csv_num( r.G ) << us_upturn_csv_num( r.Rg ) << us_upturn_csv_num( r.Ga ) << us_upturn_csv_num( r.Ra )
        << ( r.upturn ? us_upturn_csv_text( r.ra_undetermined ? "no" : "yes" ) : QString( "" ) )
        << us_upturn_csv_num( r.Ba ) << us_upturn_csv_num( r.Pa ) << us_upturn_csv_num( r.chi2r );
   }
   if ( r.ok && r.upturn )
   {
      v << us_upturn_csv_num( q[ r.i_reliable ] )
        << ( r.i_end < (int) q.size() ? us_upturn_csv_num( q[ r.i_end ] ) : us_upturn_csv_text( "all" ) )
        << us_upturn_csv_num( r.sd_ratio ) << us_upturn_csv_num( r.q_sd_ratio );
   }
   while ( v.size() < 15 )
   {
      v << "";
   }
   return v.join( "," );
}

QString US_Hydrodyn_Saxs_Buffer_Upturn::save_csv( const QStringList & rows )
{
   // the last file again, so that the rows of another run can be added to it
   QString name = QFileDialog::getSaveFileName( this,
                                                windowTitle() + us_tr( ": Save settings and results" ),
                                                csv_file.isEmpty() ? QDir( QDir::currentPath() ).filePath( files[ 0 ] + "_upturn_results.csv" ) : csv_file,
                                                us_tr( "csv files (*.csv);;All files (*)" ),
                                                0,
                                                QFileDialog::DontConfirmOverwrite );   // asked below
   if ( name.isEmpty() )
   {
      return us_tr( "No csv file saved (cancelled)." );
   }
   if ( !name.endsWith( ".csv", Qt::CaseInsensitive ) )
   {
      name += ".csv";
   }

   bool add      = false;
   bool new_line = false;   // the file's last line is not ended
   if ( QFile::exists( name ) )
   {
      // the same columns, also after a spreadsheet has saved the file without the quotes
      bool  same = false;
      QFile f( name );
      if ( f.open( QIODevice::ReadOnly ) )
      {
         same = QString::fromUtf8( f.readLine() ).trimmed().remove( '"' ) == csv_header().remove( '"' );
         if ( same && f.seek( f.size() - 1 ) )
         {
            new_line = f.read( 1 ) != "\n";
         }
         f.close();
      }
      QMessageBox mb( QMessageBox::Question, windowTitle(),
                      QString( same
                               ? us_tr( "%1 already exists.\n\nAdd the new rows to it, or replace it?" )
                               : us_tr( "%1 already exists, and its columns are not those of this csv file, so the new rows can not be added to it.\n\nReplace it?" ) )
                      .arg( name ),
                      QMessageBox::NoButton, this );
      QPushButton * b_add     = same ? mb.addButton( us_tr( "Add the rows" ), QMessageBox::AcceptRole ) : (QPushButton *) 0;
      QPushButton * b_replace = mb.addButton( us_tr( "Replace it" ), QMessageBox::AcceptRole );
      QPushButton * b_cancel  = mb.addButton( QMessageBox::Cancel );
      mb.setDefaultButton( same ? b_add : b_cancel );
      mb.exec();
      add = same && mb.clickedButton() == b_add;
      if ( !add && mb.clickedButton() != b_replace )
      {
         return us_tr( "No csv file saved (cancelled)." );
      }
   }

   QByteArray out = ( ( add ? QString( new_line ? "\n" : "" ) : csv_header() + "\n" ) + rows.join( "\n" ) + "\n" ).toUtf8();
   QFile f( name );
   if ( !f.open( add ? QIODevice::WriteOnly | QIODevice::Append : QIODevice::WriteOnly ) || f.write( out ) != out.size() || !f.flush() )
   {
      buffer->editor_msg( "red", QString( us_tr( "Upturn correction: can not write %1: %2" ) ).arg( name ).arg( f.errorString() ) );
      return QString( us_tr( "No csv file saved: can not write %1." ) ).arg( name );
   }
   f.close();
   csv_file = name;
   QString done = QString( add ? us_tr( "%1 row(s) added to %2." ) : us_tr( "%1 row(s) saved in %2." ) ).arg( rows.size() ).arg( name );
   buffer->editor_msg( "black", us_tr( "Upturn correction: settings and results: " ) + done );
   return done;
}

void US_Hydrodyn_Saxs_Buffer_Upturn::help()
{
   US_Help * online_help = new US_Help( this );
   online_help->show_help( "manual/somo/somo_SAS_data_utility.html" );
}

void US_Hydrodyn_Saxs_Buffer_Upturn::closeEvent( QCloseEvent * e )
{
   global_Xpos -= 30;
   global_Ypos -= 30;
   e->accept();
}
