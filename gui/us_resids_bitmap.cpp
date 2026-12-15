//! \file us_resids_bitmap.cpp

#include "us_resids_bitmap.h"

#include <complex>
#include "us_settings.h"
#include <QApplication>
#include <QClipboard>
#include <QEvent>
#include <QHeaderView>
#include <QMouseEvent>
#include <QPushButton>
#include <QResizeEvent>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <qmath.h>
#include <qwt_legend.h>

#include "qwt_color_map.h"
#include "qwt_scale_map.h"
#include "us_gui_settings.h"
#include "us_gui_util.h"


// constructor:  residuals bitmap widget
US_ResidsBitmap::US_ResidsBitmap( QVector<QVector<double>>& resids, QWidget* wparent ) :
    US_WidgetsDialog( wparent, Qt::WindowFlags() )
{

   setWindowTitle( tr( "Spatio-Temporal Residuals Analysis" ) );
   setPalette( US_GuiSettings::frameColor() );

   QVBoxLayout* main_layout = new QVBoxLayout( this );
   main_layout->setSpacing( 2 );
   main_layout->setContentsMargins( 2, 2, 2, 2 );

   // Create tab widget
   tab_widget = new QTabWidget( this );
   main_layout->addWidget( tab_widget );

   // ========================================================================
   // TAB 1: GENERAL (Original UI)
   // ========================================================================
   QWidget*     general_tab = new QWidget();
   QGridLayout* main        = new QGridLayout( general_tab );
   main->setSpacing( 2 );
   main->setContentsMargins( 2, 2, 2, 2 );

   // Row 0: Bitmap (visual context) - responsive sizing
   lb_bitmap = new QLabel();
   lb_bitmap->setAccessibleName( tr( "Residuals Pixel Map" ) );
   lb_bitmap->setAccessibleDescription( tr( "Color-coded image; not navigable by coordinate." ) );
   lb_bitmap->setScaledContents( false ); // We'll handle scaling manually for better quality
   lb_bitmap->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Fixed );
   lb_bitmap->setMinimumHeight( 100 );
   lb_bitmap->setMaximumHeight( 200 );
   lb_bitmap->setAlignment( Qt::AlignCenter );
   lb_bitmap->setFrameStyle( QFrame::Box | QFrame::Sunken );
   main->addWidget( lb_bitmap, 0, 0, 1, 3 );

   // Row 1: Three diagnostic plots
   // Left: Spatial Profile (shows "bad pixels")
   US_Plot* uplot_spatial = new US_Plot( plot_spatial, tr( "Spatial Profile (Sensor Check)" ), tr( "Position Index" ),
                                         tr( "Signed Mean Residual" ) );
   plot_spatial->insertLegend( new QwtLegend(), QwtPlot::BottomLegend );
   main->addLayout( uplot_spatial, 1, 0 );

   // Middle: Temporal Trend (shows "drift")
   US_Plot* uplot_temporal = new US_Plot( plot_temporal, tr( "Temporal Trend (Drift Check)" ),
                                          tr( "Scan Index (Time)" ), tr( "Signed Mean Residual" ) );
   plot_temporal->insertLegend( new QwtLegend(), QwtPlot::BottomLegend );
   main->addLayout( uplot_temporal, 1, 1 );

   // Right: FFT Spectrum (shows "vibration/noise")
   US_Plot* uplot_fft =
      new US_Plot( plot_fft, tr( "FFT Spectrum (Oscillation)" ), tr( "Frequency (normalized)" ), tr( "Magnitude" ) );
   plot_fft->insertLegend( new QwtLegend(), QwtPlot::TopLegend );
   main->addLayout( uplot_fft, 1, 2 );

   // Row 2: Histogram (global distribution)
   US_Plot* uplot_histogram =
      new US_Plot( plot_histogram, tr( "Global Histogram" ), tr( "Residual Value" ), tr( "Frequency" ) );
   plot_histogram->insertLegend( new QwtLegend(), QwtPlot::TopLegend );
   main->addLayout( uplot_histogram, 2, 0, 1, 3 );

   // Row 3: Status bar with metrics (clickable to copy)
   lb_status = new QLabel();
   lb_status->setFrameStyle( QFrame::Box | QFrame::Sunken );
   lb_status->setAlignment( Qt::AlignLeft | Qt::AlignVCenter );
   lb_status->setCursor( Qt::PointingHandCursor );
   lb_status->setToolTip( tr( "Click to copy metrics to clipboard" ) );
   QFont status_font = lb_status->font();
   status_font.setPointSize( 10 );
   status_font.setBold( true );
   lb_status->setFont( status_font );

   // Make label clickable
   lb_status->installEventFilter( this );

   main->addWidget( lb_status, 3, 0, 1, 3 );

   // Add General tab to tab widget
   tab_widget->addTab( general_tab, tr( "General" ) );

   // ========================================================================
   // TAB 2: ADVANCED DIAGNOSTICS (Unified 2x2 Grid)
   // ========================================================================
   advanced_tab         = new QWidget();
   advanced_grid_layout = new QGridLayout( advanced_tab );
   is_expanded          = false;
   expanded_widget      = nullptr;

   // --- QQ PLOT (Top-Left) ---
   qq_widget              = new QWidget();
   QVBoxLayout* qq_layout = new QVBoxLayout( qq_widget );
   qq_layout->setContentsMargins( 2, 2, 2, 2 );

   US_Plot* uplot_qq = new US_Plot( plot_qq, tr( "Q-Q Plot (Quantile-Quantile)" ), tr( "Theoretical Quantiles" ),
                                    tr( "Sample Quantiles" ) );
   plot_qq->insertLegend( new QwtLegend(), QwtPlot::TopLegend );
   qq_layout->addLayout( uplot_qq );

   QLabel* qq_help = new QLabel();
   qq_help->setText( tr( "<b>Interpretation:</b> Straight line = Normal. S-shape = Thin tails. "
                         "U/n curve = Skewed. Diverging ends = Heavy tails." ) );
   qq_help->setTextFormat( Qt::RichText );
   qq_help->setWordWrap( true );
   qq_help->setStyleSheet( "QLabel { background-color: #ffffcc; padding: 5px; border: 1px solid #cccc00; color: #000000; }" );
   qq_layout->addWidget( qq_help );

   qq_widget->installEventFilter( this );
   qq_widget->setCursor( Qt::PointingHandCursor );

   // --- RESIDUALS VS PREDICTED (Top-Right) ---
   rvp_widget              = new QWidget();
   QVBoxLayout* rvp_layout = new QVBoxLayout( rvp_widget );
   rvp_layout->setContentsMargins( 2, 2, 2, 2 );

   US_Plot* uplot_rvp =
      new US_Plot( plot_resid_vs_pred, tr( "Residuals vs. Predicted" ), tr( "Predicted Signal" ), tr( "Residual" ) );
   rvp_layout->addLayout( uplot_rvp );

   QLabel* rvp_help = new QLabel();
   rvp_help->setText( tr( "<b>Interpretation:</b> Random scatter = Good. Fan shape = Shot noise. "
                          "Curved pattern = Nonlinearity." ) );
   rvp_help->setTextFormat( Qt::RichText );
   rvp_help->setWordWrap( true );
   rvp_help->setStyleSheet( "QLabel { background-color: #ffffcc; padding: 5px; border: 1px solid #cccc00; color: #000000; }" );
   rvp_layout->addWidget( rvp_help );

   rvp_widget->installEventFilter( this );
   rvp_widget->setCursor( Qt::PointingHandCursor );

   // --- SPLIT-HALF STABILITY (Bottom-Left) ---
   split_widget              = new QWidget();
   QVBoxLayout* split_layout = new QVBoxLayout( split_widget );
   split_layout->setContentsMargins( 2, 2, 2, 2 );

   QLabel* split_title = new QLabel();
   split_title->setText( tr( "<b>Split-Half Stability</b>" ) );
   split_title->setTextFormat( Qt::RichText );
   split_layout->addWidget( split_title );

   // Control for split point
   QHBoxLayout* split_control_layout = new QHBoxLayout();
   QLabel*      split_label          = new QLabel( tr( "Split at scan:" ) );
   split_control_layout->addWidget( split_label );

   QSpinBox* spin_split_scan = new QSpinBox( split_widget );
   spin_split_scan->setMinimum( 1 );
   spin_split_scan->setMaximum( resids.length() );
   spin_split_scan->setValue( resids.length() / 2  );
   spin_split_scan->setObjectName( "spin_split_scan" );
   split_control_layout->addWidget( spin_split_scan );

   QPushButton* btn_update_split = new QPushButton( tr( "Update" ), split_widget );
   split_control_layout->addWidget( btn_update_split );
   split_control_layout->addStretch();

   split_layout->addLayout( split_control_layout );

   table_split_half = new QTableWidget( 4, 3, split_widget );
   table_split_half->setHorizontalHeaderLabels( QStringList()
                                                << tr( "Metric" ) << tr( "First Half" ) << tr( "Second Half" ) );
   table_split_half->verticalHeader()->setVisible( false );
   table_split_half->setEditTriggers( QAbstractItemView::NoEditTriggers );
   table_split_half->horizontalHeader()->setSectionResizeMode( QHeaderView::Stretch );
   split_layout->addWidget( table_split_half );

   QLabel* split_help = new QLabel();
   split_help->setText( tr( "<b>Interpretation:</b> If variance differs significantly, "
                            "data is non-stationary. Consider Weighted Least Squares." ) );
   split_help->setTextFormat( Qt::RichText );
   split_help->setWordWrap( true );
   split_help->setStyleSheet( "QLabel { background-color: #ffffcc; padding: 5px; border: 1px solid #cccc00; color: #000000; }" );
   split_layout->addWidget( split_help );

   connect( btn_update_split, &QPushButton::clicked, this,
            [this]()
            {
               if ( !cached_resids_matrix.isEmpty() )
               {
                  draw_split_half_table( cached_resids_matrix );
               }
            } );

   split_widget->installEventFilter( this );
   split_widget->setCursor( Qt::PointingHandCursor );

   // --- CORRELATION MATRIX (Bottom-Right) ---
   corr_widget              = new QWidget();
   QVBoxLayout* corr_layout = new QVBoxLayout( corr_widget );
   corr_layout->setContentsMargins( 2, 2, 2, 2 );

   US_Plot* uplot_corr =
      new US_Plot( plot_corr_matrix, tr( "Autocorrelation Matrix" ), tr( "Spatial Lag" ), tr( "Temporal Lag" ) );
   corr_layout->addLayout( uplot_corr );

   QLabel* corr_help = new QLabel();
   corr_help->setText( tr( "<b>Interpretation:</b> Center spot only = White noise. "
                           "Horizontal line = Spatial crosstalk. Vertical line = Temporal memory." ) );
   corr_help->setTextFormat( Qt::RichText );
   corr_help->setWordWrap( true );
   corr_help->setStyleSheet( "QLabel { background-color: #ffffcc; padding: 5px; border: 1px solid #cccc00; color: #000000; }" );
   corr_layout->addWidget( corr_help );

   corr_widget->installEventFilter( this );
   corr_widget->setCursor( Qt::PointingHandCursor );

   // Add all 4 widgets to grid layout (2x2)
   advanced_grid_layout->addWidget( qq_widget, 0, 0 );
   advanced_grid_layout->addWidget( rvp_widget, 0, 1 );
   advanced_grid_layout->addWidget( split_widget, 1, 0 );
   advanced_grid_layout->addWidget( corr_widget, 1, 1 );

   tab_widget->addTab( advanced_tab, tr( "Advanced" ) );

   // ========================================================================
   // TAB 3: SPATIO-TEMPORAL SVD
   // ========================================================================
   svd_tab                 = new QWidget();
   // Main grid: 3 columns for 3 modes
   svd_grid = new QGridLayout( svd_tab );

   svd_stacked_layout = new QStackedLayout( svd_tab );
   svd_stacked_layout->setContentsMargins( 0, 0, 0, 0 );
   svd_mode_widget_all = new QWidget(svd_tab);
   svd_mode_widget_all->setContentsMargins( 0, 0, 0, 0 );
   svd_mode_widget_all->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Expanding );
   svd_mode_widget_one = new QWidget(svd_tab);
   svd_mode_widget_one->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Expanding );
   svd_mode_widget_one->setContentsMargins( 0, 0, 0, 0 );
   svd_mode_widget_one_layout = new QVBoxLayout(svd_tab);
   svd_mode_widget_one_layout->setContentsMargins(0,0,0,0);
   svd_mode_widget_all_layout = new QVBoxLayout(svd_tab);
   svd_mode_widget_all_layout->setContentsMargins(0,0,0,0);

   // Scree plot at top (row 0)
   uplot_scree =
      new US_Plot( plot_scree, tr( "Scree Plot (Variance Explained)" ), tr( "Mode Number" ), tr( "Singular Value" ) );
   QLabel* svd_help = new QLabel();
   svd_help->setText( tr( "<b>Interpretation Guide:</b> "
                          "<span style='color:#00A'>Decaying Temporal + Curved Spatial = Thermal Drift</span> | "
                          "<span style='color:#0A0'>Oscillating Temporal + Flat Spatial = Power Ripple</span> | "
                          "<span style='color:#A00'>Flat Temporal + Stripes Spatial = Fixed Pattern Noise</span>" ) );
   svd_help->setTextFormat( Qt::RichText );
   svd_help->setWordWrap( true );
   svd_help->setStyleSheet( "QLabel { background-color: #ffffcc; padding: 5px; border: 1px solid #cccc00; color: black; }" );

   svd_mode_widget_all_layout->addLayout( uplot_scree, 1 );
   svd_mode_widget_all_layout->addWidget( svd_help );
   svd_mode_widget_all->setLayout( svd_mode_widget_all_layout );
   svd_stacked_layout->addWidget( svd_mode_widget_all );

   // Shared bitmap label that replaces scree plot when a mode is clicked (row 0, hidden by default)
   lb_svd_mode_bitmap = new QLabel();
   lb_svd_mode_bitmap->setScaledContents( false );
   lb_svd_mode_bitmap->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Expanding );
   lb_svd_mode_bitmap->setAlignment( Qt::AlignCenter );
   lb_svd_mode_bitmap->setFrameStyle( QFrame::Box | QFrame::Sunken );
   lb_svd_mode_bitmap_remaining = new QLabel();
   lb_svd_mode_bitmap_remaining->setScaledContents( false );
   lb_svd_mode_bitmap_remaining->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Expanding );
   lb_svd_mode_bitmap_remaining->setAlignment( Qt::AlignCenter );
   lb_svd_mode_bitmap_remaining->setFrameStyle( QFrame::Box | QFrame::Sunken );
   lb_svd_mode_bitmap_label = new QLabel("Label");
   lb_svd_mode_bitmap_label->setAlignment(Qt::AlignCenter);
   lb_svd_mode_bitmap_label->setWordWrap(true);
   lb_svd_mode_bitmap_label->setStyleSheet("QLabel { color: black; padding: 5px; border: 1px solid #cccc00; }");
   lb_svd_mode_bitmap_label->setFrameStyle(QFrame::Panel | QFrame::Sunken);

   svd_mode_widget_one_layout->addWidget( lb_svd_mode_bitmap_label );
   svd_mode_widget_one_layout->addWidget( lb_svd_mode_bitmap, 1 );
   svd_mode_widget_one_layout->addWidget( lb_svd_mode_bitmap_remaining, 1 );
   svd_mode_widget_one->setLayout( svd_mode_widget_one_layout );
   svd_stacked_layout->addWidget( svd_mode_widget_one );
   svd_stacked_layout->setCurrentWidget( svd_mode_widget_all );
   svd_grid->addLayout( svd_stacked_layout, 0, 0, 1, 3 );

   int row = 1;

   // Mode 1 (Column 0)
   QLabel* mode1_label = new QLabel( tr( "<b>Mode 1 (Dominant)</b>" ) );
   mode1_label->setTextFormat( Qt::RichText );
   mode1_label->setAlignment( Qt::AlignCenter );
   svd_grid->addWidget( mode1_label, row, 0 );

   US_Plot* uplot_s1 = new US_Plot( plot_svd_spatial_1, tr( "Spatial Map (u₁)" ), tr( "Position" ), tr( "Amplitude" ) );
   svd_grid->addLayout( uplot_s1, row + 1, 0 );

   US_Plot* uplot_t1 =
      new US_Plot( plot_svd_temporal_1, tr( "Temporal Trend (σ₁·v₁)" ), tr( "Scan" ), tr( "Intensity" ) );
   svd_grid->addLayout( uplot_t1, row + 2, 0 );

   // Mode 2 (Column 1)
   QLabel* mode2_label = new QLabel( tr( "<b>Mode 2 (Secondary)</b>" ) );
   mode2_label->setTextFormat( Qt::RichText );
   mode2_label->setAlignment( Qt::AlignCenter );
   svd_grid->addWidget( mode2_label, row, 1 );

   US_Plot* uplot_s2 = new US_Plot( plot_svd_spatial_2, tr( "Spatial Map (u₂)" ), tr( "Position" ), tr( "Amplitude" ) );
   svd_grid->addLayout( uplot_s2, row + 1, 1 );

   US_Plot* uplot_t2 =
      new US_Plot( plot_svd_temporal_2, tr( "Temporal Trend (σ₂·v₂)" ), tr( "Scan" ), tr( "Intensity" ) );
   svd_grid->addLayout( uplot_t2, row + 2, 1 );

   // Mode 3 (Column 2)
   QLabel* mode3_label = new QLabel( tr( "<b>Mode 3 (Tertiary)</b>" ) );
   mode3_label->setTextFormat( Qt::RichText );
   mode3_label->setAlignment( Qt::AlignCenter );
   svd_grid->addWidget( mode3_label, row, 2 );

   US_Plot* uplot_s3 = new US_Plot( plot_svd_spatial_3, tr( "Spatial Map (u₃)" ), tr( "Position" ), tr( "Amplitude" ) );
   svd_grid->addLayout( uplot_s3, row + 1, 2 );

   US_Plot* uplot_t3 =
      new US_Plot( plot_svd_temporal_3, tr( "Temporal Trend (σ₃·v₃)" ), tr( "Scan" ), tr( "Intensity" ) );
   svd_grid->addLayout( uplot_t3, row + 2, 2 );

   tab_widget->addTab( svd_tab, tr( "Spatio-Temporal SVD" ) );

   // ========================================================================
   // TAB 4: DYNAMIC MODE DECOMPOSITION
   // ========================================================================
   dmd_tab                 = new QWidget();
   dmd_layout = new QVBoxLayout( dmd_tab );
   dmd_layout->setContentsMargins( 0, 0, 0, 0 );

   QVBoxLayout* dmd_eigs_layout = new QVBoxLayout(dmd_tab);
   dmd_eigs_layout->setContentsMargins(0,0,0,0);

   // Eigenvalue plot at top
   uplot_dmd_eigenvalues =
      new US_Plot( plot_dmd_eigenvalues, tr( "DMD Eigenvalues (Dynamics)" ), tr( "Real(λ) - Growth/Decay" ),
                   tr( "Imag(λ) - Oscillation" ) );
   plot_dmd_eigenvalues->insertLegend( new QwtLegend(), QwtPlot::RightLegend );
   dmd_eigs_layout->addLayout( uplot_dmd_eigenvalues );

   // Interpretation guide
   QLabel* dmd_help = new QLabel();
   dmd_help->setText( tr( "<b>Interpretation Guide:</b> "
                          "<span style='color:#00A'>Unit circle = Stable</span> | "
                          "<span style='color:#A00'>Outside = Growing</span> | "
                          "<span style='color:#0A0'>Inside = Decaying</span> | "
                          "Real axis = Non-oscillatory | Off-axis = Periodic" ) );
   dmd_help->setTextFormat( Qt::RichText );
   dmd_help->setWordWrap( true );
   dmd_help->setStyleSheet( "QLabel { color: black; padding: 5px; border: 1px solid #cccc00; }" );
   dmd_eigs_layout->addWidget( dmd_help );
   dmd_eigenvalue_widget = new QWidget( dmd_tab );
   dmd_eigenvalue_widget->setContentsMargins( 0, 0, 0, 0 );
   dmd_eigenvalue_widget->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Expanding );
   dmd_eigenvalue_widget->setLayout( dmd_eigs_layout );

   QVBoxLayout* dmd_bitmap_layout = new QVBoxLayout(dmd_tab);
   dmd_bitmap_layout->setContentsMargins(0,0,0,0);



   // Shared bitmap label that replaces eigenvalue plot when a mode is clicked (hidden by default)
   lb_dmd_mode_bitmap = new QLabel();
   lb_dmd_mode_bitmap->setScaledContents( false );
   lb_dmd_mode_bitmap->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Expanding );
   lb_dmd_mode_bitmap->setAlignment( Qt::AlignCenter );
   lb_dmd_mode_bitmap->setFrameStyle( QFrame::Box | QFrame::Sunken );

   lb_dmd_mode_bitmap_remaining = new QLabel();
   lb_dmd_mode_bitmap_remaining->setScaledContents( false );
   lb_dmd_mode_bitmap_remaining->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Expanding );
   lb_dmd_mode_bitmap_remaining->setAlignment( Qt::AlignCenter );
   lb_dmd_mode_bitmap_remaining->setFrameStyle( QFrame::Box | QFrame::Sunken );

   lb_dmd_mode_bitmap_label = new QLabel("Bitmap Label");
   lb_dmd_mode_bitmap_label->setAlignment(Qt::AlignCenter);
   lb_dmd_mode_bitmap_label->setWordWrap(true);
   lb_dmd_mode_bitmap_label->setStyleSheet("QLabel { color: black; padding: 5px; border: 1px solid #cccc00; }");
   lb_dmd_mode_bitmap_label->setFrameStyle(QFrame::Panel | QFrame::Sunken);

   dmd_bitmap_layout->addWidget( lb_dmd_mode_bitmap_label );
   dmd_bitmap_layout->addWidget( lb_dmd_mode_bitmap );
   dmd_bitmap_layout->addWidget( lb_dmd_mode_bitmap_remaining );

   dmd_bitmap_container = new QWidget( dmd_tab );
   dmd_bitmap_container->setContentsMargins( 0, 0, 0, 0 );
   dmd_bitmap_container->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Expanding );
   dmd_bitmap_container->setLayout( dmd_bitmap_layout );

   QWidget* dmd_top_container = new QWidget( dmd_tab );
   dmd_top_container->setContentsMargins( 0, 0, 0, 0 );
   dmd_top_container->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Expanding );
   dmd_stacked_layout = new QStackedLayout( dmd_top_container );
   dmd_stacked_layout->setContentsMargins( 0, 0, 0, 0 );
   dmd_stacked_layout->addWidget( dmd_eigenvalue_widget );
   dmd_stacked_layout->addWidget( dmd_bitmap_container );
   dmd_stacked_layout->setCurrentWidget( dmd_eigenvalue_widget ); // start with plot visible

   dmd_layout->addWidget( dmd_top_container, 1);

   // Main grid: 3 columns for 3 dominant modes
   QGridLayout* dmd_grid = new QGridLayout();

   // Mode 1 (Column 0)
   lb_dmd_mode_1_info = new QLabel( tr( "<b>Mode 1</b>" ) );
   lb_dmd_mode_1_info->setTextFormat( Qt::RichText );
   lb_dmd_mode_1_info->setAlignment( Qt::AlignCenter );
   lb_dmd_mode_1_info->setWordWrap( true );
   dmd_grid->addWidget( lb_dmd_mode_1_info, 0, 0 );

   US_Plot* uplot_dmd_s1 =
      new US_Plot( plot_dmd_spatial_1, tr( "Spatial Pattern (Φ₁)" ), tr( "Position" ), tr( "Amplitude" ) );
   dmd_grid->addLayout( uplot_dmd_s1, 1, 0 );

   US_Plot* uplot_dmd_t1 =
      new US_Plot( plot_dmd_temporal_1, tr( "Temporal Evolution" ), tr( "Scan" ), tr( "Intensity" ) );
   dmd_grid->addLayout( uplot_dmd_t1, 2, 0 );

   // Mode 2 (Column 1)
   lb_dmd_mode_2_info = new QLabel( tr( "<b>Mode 2</b>" ) );
   lb_dmd_mode_2_info->setTextFormat( Qt::RichText );
   lb_dmd_mode_2_info->setAlignment( Qt::AlignCenter );
   lb_dmd_mode_2_info->setWordWrap( true );
   dmd_grid->addWidget( lb_dmd_mode_2_info, 0, 1 );

   US_Plot* uplot_dmd_s2 =
      new US_Plot( plot_dmd_spatial_2, tr( "Spatial Pattern (Φ₂)" ), tr( "Position" ), tr( "Amplitude" ) );
   dmd_grid->addLayout( uplot_dmd_s2, 1, 1 );

   US_Plot* uplot_dmd_t2 =
      new US_Plot( plot_dmd_temporal_2, tr( "Temporal Evolution" ), tr( "Scan" ), tr( "Intensity" ) );
   dmd_grid->addLayout( uplot_dmd_t2, 2, 1 );

   // Mode 3 (Column 2)
   lb_dmd_mode_3_info = new QLabel( tr( "<b>Mode 3</b>" ) );
   lb_dmd_mode_3_info->setTextFormat( Qt::RichText );
   lb_dmd_mode_3_info->setAlignment( Qt::AlignCenter );
   lb_dmd_mode_3_info->setWordWrap( true );
   dmd_grid->addWidget( lb_dmd_mode_3_info, 0, 2 );

   US_Plot* uplot_dmd_s3 =
      new US_Plot( plot_dmd_spatial_3, tr( "Spatial Pattern (Φ₃)" ), tr( "Position" ), tr( "Amplitude" ) );
   dmd_grid->addLayout( uplot_dmd_s3, 1, 2 );

   US_Plot* uplot_dmd_t3 =
      new US_Plot( plot_dmd_temporal_3, tr( "Temporal Evolution" ), tr( "Scan" ), tr( "Intensity" ) );
   dmd_grid->addLayout( uplot_dmd_t3, 2, 2 );

   dmd_layout->addLayout( dmd_grid );

   tab_widget->addTab( dmd_tab, tr( "Dynamic Mode Decomposition" ) );

   // Initialize mode selection tracking (no mode selected by default)
   selected_svd_mode = -1;
   selected_dmd_mode = -1;

   // Install event filter on scree plot and eigenvalue plot canvases for click handling
   plot_scree->canvas()->installEventFilter( this );
   plot_dmd_eigenvalues->canvas()->installEventFilter( this );
   // Also install on the bitmap labels for click-to-hide functionality
   lb_svd_mode_bitmap->installEventFilter( this );
   lb_svd_mode_bitmap_remaining->installEventFilter( this );
   lb_svd_mode_bitmap_label->installEventFilter( this );
   lb_dmd_mode_bitmap->installEventFilter( this );
   lb_dmd_mode_bitmap_remaining->installEventFilter( this );
   lb_dmd_mode_bitmap_label->installEventFilter( this );

   // Initial replot
   replot( resids );

//   resize( 1400, 1000 );

   setAttribute( Qt::WA_DeleteOnClose, true );
}

void US_ResidsBitmap::replot( QVector<QVector<double>>& resids )
{
   // get standard deviation of residuals
   const int        scanCount = resids.size();
   const int        valCount  = resids[0].size();
   double           sigma     = 0.0;
   constexpr double kfactor   = 2.0;

   for ( int ii = 0; ii < scanCount; ii++ )
   { // get sum of squares for sigma (std.dev.)
      for ( int jj = 0; jj < valCount; jj++ )
      {
         sigma += pow( resids[ii][jj], 2.0 );
      }
   }

   sigma = sqrt( sigma / static_cast<double>( scanCount * valCount ) );
   sigma *= kfactor; // standard deviation times k-factor

   int red   = 0;
   int green = 0;

   // Build image with pixel values colored by residual relation to stdev
   cached_bitmap_image = QImage( valCount, scanCount, QImage::Format_ARGB32 );

   for ( int ii = 0; ii < scanCount; ii++ )
   {
      for ( int jj = 0; jj < valCount; jj++ )
      {
         constexpr int blue = 0;
         const double  vres = resids[ii][jj];
         int           kres = qRound( 255.0 * vres / sigma );

         if ( kres >= 0 )
         { // positive: scaled redish or red
            red   = kres < 255 ? kres : 255;
            green = 0;
         }

         else
         { // negative: scaled greenish or green
            kres  = -kres;
            red   = 0;
            green = kres < 255 ? kres : 255;
         }

         // set pixel
         cached_bitmap_image.setPixel( jj, ii, QColor( red, green, blue ).rgb() );
      }
   }

   // Scale bitmap to fill available width
   update_bitmap_scaling();

   // Cache residuals matrix for advanced diagnostics
   cached_resids_matrix = resids;

   // Calculate all metrics using spatio-temporal analysis
   const QVector<double> residuals_flat = US_StatsEngine::flatten_residuals( resids );

   cached_global_metrics                        = US_StatsEngine::calculateGlobalMetrics( residuals_flat );
   cached_temporal_metrics                      = US_StatsEngine::calculateTemporalMetrics( resids );
   const US_StatsEngine::SpatialMetrics spatial = US_StatsEngine::calculateSpatialMetrics( resids );

   // Calculate predicted values for Resid vs Predicted plot
   calculate_predicted_values( resids );

   // Update General tab visualizations
   draw_histogram( resids );
   draw_spatial_profile( spatial );
   draw_temporal_trend( cached_temporal_metrics );
   draw_fft_spectrum( cached_temporal_metrics );
   update_status_bar( cached_global_metrics, cached_temporal_metrics );

   // Update advanced diagnostic tabs
   draw_qq_plot( residuals_flat );
   draw_resid_vs_predicted( residuals_flat, cached_predicted_values );
   draw_split_half_table( resids );
   draw_correlation_matrix( resids );

   // Update SVD tab
   cached_svd_results = US_StatsEngine::calculateSVD( resids, 5 );
   if ( cached_svd_results.valid && cached_svd_results.modes.size() >= 3 )
   {
      draw_scree_plot( cached_svd_results );
      draw_svd_mode( cached_svd_results.modes[0], plot_svd_spatial_1, plot_svd_temporal_1, scanCount, valCount );
      draw_svd_mode( cached_svd_results.modes[1], plot_svd_spatial_2, plot_svd_temporal_2, scanCount, valCount );
      draw_svd_mode( cached_svd_results.modes[2], plot_svd_spatial_3, plot_svd_temporal_3, scanCount, valCount );
   }

   // Update DMD tab
   cached_dmd_results = US_StatsEngine::calculateDMD( resids, 5, 0 );
   if ( cached_dmd_results.valid && cached_dmd_results.modes.size() >= 3 )
   {
      draw_dmd_eigenvalue_plot( cached_dmd_results );
      draw_dmd_mode( cached_dmd_results.modes[0], 1, plot_dmd_spatial_1, plot_dmd_temporal_1, scanCount, valCount );
      draw_dmd_mode( cached_dmd_results.modes[1], 2, plot_dmd_spatial_2, plot_dmd_temporal_2, scanCount, valCount );
      draw_dmd_mode( cached_dmd_results.modes[2], 3, plot_dmd_spatial_3, plot_dmd_temporal_3, scanCount, valCount );
   }

   // Reset mode selection when data changes
   selected_svd_mode = -1;
   selected_dmd_mode = -1;
   if ( dmd_stacked_layout && dmd_eigenvalue_widget )
   {
      dmd_stacked_layout->setCurrentWidget( dmd_eigenvalue_widget );
   }
   if (svd_stacked_layout && svd_mode_widget_all )
   {
      svd_stacked_layout->setCurrentWidget( svd_mode_widget_all );
   }
}
void US_ResidsBitmap::save_all( const QString& filename, bool surpress_dialog )
{
   // save all plots to filename + plotname.csv
   if (plot_histogram != nullptr)
   {
      US_GuiUtil::save_csv( filename + "-histogram.csv", plot_histogram );
   }
   if (plot_spatial != nullptr)
   {
      US_GuiUtil::save_csv( filename + "-spatial.csv", plot_spatial );
   }
   if (plot_temporal != nullptr)
   {
      US_GuiUtil::save_csv( filename + "-temporal.csv", plot_temporal );
   }
   if (plot_fft != nullptr)
   {
      US_GuiUtil::save_csv( filename + "-fft.csv", plot_fft );
   }
   if (plot_qq != nullptr)
   {
      US_GuiUtil::save_csv( filename + "-qq.csv", plot_qq );
   }
   if (plot_resid_vs_pred != nullptr)
   {
      US_GuiUtil::save_csv( filename + "-resid_vs_predicted.csv", plot_resid_vs_pred );
   }
   if (plot_corr_matrix != nullptr)
   {
      US_GuiUtil::save_csv( filename + "-correlation_matrix.csv", plot_corr_matrix );
   }
   // save status bar and table_split_have into one html file
   QFile file( filename + "-diagnostics.txt" );
   if (file.open(QIODevice::WriteOnly | QIODevice::Text))
   {
      file.write(build_diagnostic_text().toUtf8());
      file.close();
   }
   if (surpress_dialog)
   {
      return;
   }
   QMessageBox::information(this, tr("Saved"), tr("All plots saved to %1").arg(filename));
}

void US_ResidsBitmap::draw_histogram( QVector<QVector<double>>& resids )
{
   const int scanCount = resids.size();
   const int valCount  = resids[0].size();
   const int npoints   = scanCount * valCount;
   double    rmsd      = 0.0;
   double    rmin      = 1.0e+99;
   double    rmax      = -1.0e+99;

   for ( int ii = 0; ii < scanCount; ii++ )
   {
      for ( int jj = 0; jj < valCount; jj++ )
      {
         double vres = resids[ii][jj];
         rmsd += ( vres * vres );
         rmin = qMin( rmin, vres );
         rmax = qMax( rmax, vres );
      }
   }

   rmsd = sqrt( rmsd / static_cast<double>( npoints ) );

   // Determine number of bins. Aim for ~100-200 bins.
   int nbins = 100;
   if ( npoints > 10000 )
   {
      nbins = qMin( 500, npoints / 100 );
   }

   QVector<double> x_vals( nbins );
   QVector<double> y_obs( nbins );
   QVector<double> y_exp( nbins );

   double span = rmax - rmin;
   if ( span <= 0.0 )
   {
      rmin -= 1.0e-6;
      rmax += 1.0e-6;
      span = rmax - rmin;
   }

   const double bwid   = span / static_cast<double>( nbins );
   const double bstart = rmin;

   // Initialize bins
   for ( int ii = 0; ii < nbins; ii++ )
   {
      x_vals[ii] = bstart + ( static_cast<double>( ii ) + 0.5 ) * bwid;
      y_obs[ii]  = 0.0;
   }

   // Count observed frequencies
   for ( int ii = 0; ii < scanCount; ii++ )
   {
      for ( int jj = 0; jj < valCount; jj++ )
      {
         int kk = static_cast<int>( ( resids[ii][jj] - bstart ) / bwid );
         kk     = qBound( 0, kk, nbins - 1 );
         y_obs[kk] += 1.0;
      }
   }

   // Calculate expected frequencies (normal distribution)
   // f(x) = (1 / (sigma * sqrt(2*pi))) * exp( -0.5 * (x/sigma)^2 )
   // Expected in bin [x1, x2] is N * f(x_mid) * bwid
   const double constant = static_cast<double>( npoints ) * bwid / ( rmsd * sqrt( 2.0 * M_PI ) );
   double       h_num    = 0.0;
   double       h_den    = 0.0;

   for ( int ii = 0; ii < nbins; ii++ )
   {
      const double xval = x_vals[ii];
      y_exp[ii]         = constant * exp( -0.5 * pow( xval / rmsd, 2.0 ) );

      const double diff = y_obs[ii] - y_exp[ii];
      h_num += ( diff * diff );
      h_den += ( y_exp[ii] * y_exp[ii] );
   }

   // Plot
   plot_histogram->detachItems();

   QwtPlotCurve* curve_obs = us_curve( plot_histogram, tr( "Observed" ) );
   curve_obs->setSamples( x_vals.data(), y_obs.data(), nbins );
   curve_obs->setPen( QPen( Qt::red, 2.0 ) );
   curve_obs->setStyle( QwtPlotCurve::Sticks );

   QwtPlotCurve* curve_exp = us_curve( plot_histogram, tr( "Expected Normal" ) );
   curve_exp->setSamples( x_vals.data(), y_exp.data(), nbins );
   curve_exp->setPen( QPen( Qt::yellow, 2.0 ) );

   plot_histogram->replot();
}

void US_ResidsBitmap::draw_spatial_profile( const US_StatsEngine::SpatialMetrics& spatial )
{
   if ( !spatial.valid )
   {
      return;
   }

   plot_spatial->detachItems();

   const int       nPositions = spatial.meanPerPosition.size();
   QVector<double> x_vals( nPositions );

   for ( int i = 0; i < nPositions; i++ )
   {
      x_vals[i] = static_cast<double>( i );
   }

   // Plot signed mean per position (shows bias direction)
   QwtPlotCurve* curve_mean = us_curve( plot_spatial, tr( "Signed Mean (Bias)" ) );
   curve_mean->setSamples( x_vals.data(), spatial.meanPerPosition.data(), nPositions );
   curve_mean->setPen( QPen( Qt::yellow, 2.0 ) );
   curve_mean->setStyle( QwtPlotCurve::Lines );

   // Plot stddev per position (shows error magnitude, as envelope)

   QwtPlotCurve* curve_upper = us_curve( plot_spatial, tr( "RMSD" ) );
   curve_upper->setSamples( x_vals.data(), spatial.rmsdPerPosition.data(), nPositions );
   curve_upper->setPen( QPen( Qt::cyan, 1.5, Qt::DotLine ) );

   QwtPlotCurve* curve_lower = us_curve( plot_spatial, QString("Std dev") ); // No legend for lower
   curve_lower->setSamples( x_vals.data(), spatial.stddevPerPosition.data(), nPositions );
   curve_lower->setPen( QPen( Qt::red, 1.5, Qt::DotLine ) );

   // Add zero reference line
   QVector<double> zero_line( nPositions, 0.0 );
   QwtPlotCurve*   curve_zero = us_curve( plot_spatial, tr( "Zero" ) );
   curve_zero->setSamples( x_vals.data(), zero_line.data(), nPositions );
   curve_zero->setPen( QPen( Qt::gray, 1.0, Qt::DashLine ) );

   plot_spatial->replot();
}

void US_ResidsBitmap::draw_temporal_trend( const US_StatsEngine::TemporalMetrics& temporal )
{
   if ( !temporal.valid )
   {
      return;
   }

   plot_temporal->detachItems();

   const int       nScans = temporal.meanPerScan.size();
   QVector<double> x_vals( nScans );

   for ( int i = 0; i < nScans; i++ )
   {
      x_vals[i] = static_cast<double>( i );
   }

   // Plot signed mean per scan (shows bias direction and drift)
   QwtPlotCurve* curve_mean = us_curve( plot_temporal, tr( "Signed Mean (Bias)" ) );
   curve_mean->setSamples( x_vals.data(), temporal.meanPerScan.data(), nScans );
   curve_mean->setPen( QPen( Qt::yellow, 2.0 ) );
   curve_mean->setStyle( QwtPlotCurve::Lines );

   // Plot RMSD per scan (shows error magnitude)
   QwtPlotCurve* curve_rmsd = us_curve( plot_temporal, tr( "RMSD (Magnitude)" ) );
   curve_rmsd->setSamples( x_vals.data(), temporal.rmsdPerScan.data(), nScans );
   curve_rmsd->setPen( QPen( Qt::cyan, 1.5, Qt::DotLine ) );

   QwtPlotCurve* curve_stddev = us_curve( plot_temporal, tr( "Std dev" ) );
   curve_stddev->setSamples( x_vals.data(), temporal.stddevPerScan.data(), nScans );
   curve_stddev->setPen( QPen( Qt::red, 1.5, Qt::DotLine ) );

   // Add zero reference line
   QVector<double> zero_line( nScans, 0.0 );
   QwtPlotCurve*   curve_zero = us_curve( plot_temporal, tr( "Zero" ) );
   curve_zero->setSamples( x_vals.data(), zero_line.data(), nScans );
   curve_zero->setPen( QPen( Qt::gray, 1.0, Qt::DashLine ) );

   plot_temporal->replot();
}

void US_ResidsBitmap::draw_fft_spectrum( const US_StatsEngine::TemporalMetrics& temporal )
{
   if ( !temporal.valid )
   {
      return;
   }

   plot_fft->detachItems();

   if ( temporal.fftMagnitude.isEmpty() || temporal.fftMagnitudeRaw.isEmpty() )
   {
      return;
   }

   const int nFreqs = temporal.fftMagnitude.size();

   // Plot both FFT curves
   // 1. DC Removed (primary curve - darker, thicker)
   QwtPlotCurve* curve_dc_removed = us_curve( plot_fft, tr( "DC Removed (scaled)" ) );
   curve_dc_removed->setSamples( temporal.fftFrequency.data(), temporal.fftMagnitude.data(), nFreqs );
   curve_dc_removed->setPen( QPen( Qt::darkGreen, 2.0 ) );
   curve_dc_removed->setStyle( QwtPlotCurve::Lines );

   // 2. With DC (reference curve - lighter, thinner, dashed)
   QwtPlotCurve* curve_with_dc = us_curve( plot_fft, tr( "With DC (reference)" ) );
   curve_with_dc->setSamples( temporal.fftFrequency.data(), temporal.fftMagnitudeRaw.data(), nFreqs );
   curve_with_dc->setPen( QPen( QColor( 150, 150, 150 ), 1.0, Qt::DashLine ) ); // Gray dashed
   curve_with_dc->setStyle( QwtPlotCurve::Lines );

   // Set axis scale to fit DC-removed curve (ignore DC spike in raw data)
   // Find max of DC-removed curve for optimal scaling
   double max_dc_removed = 0.0;
   for ( int i = 1; i < nFreqs; i++ ) // Skip k=0
   {
      if ( temporal.fftMagnitude[i] > max_dc_removed )
      {
         max_dc_removed = temporal.fftMagnitude[i];
      }
   }

   // Set Y-axis to show DC-removed curve optimally
   plot_fft->setAxisScale( QwtPlot::yLeft, 0.0, max_dc_removed * 1.1 );

   plot_fft->replot();
}

void US_ResidsBitmap::update_status_bar( const US_StatsEngine::GlobalMetrics&   global,
                                         const US_StatsEngine::TemporalMetrics& temporal ) const
{
   if ( !global.valid || !temporal.valid )
   {
      lb_status->setText( tr( "ERROR: Invalid metrics" ) );
      lb_status->setStyleSheet( "QLabel { background-color: #ffcccc; color: black; padding: 5px; }" );
      return;
   }

   // Build status text with color coding
   QString status_html = "<span style='font-weight:bold;'>";

   // Global RMSD (always first, most important)
   status_html += QString( "<span style='color:blue;'>RMSD: %1</span>" ).arg( temporal.globalRMSD, 0, 'f', 4 );
   status_html += " | ";

   // Excess Kurtosis
   if ( std::abs( global.excessKurtosis ) > 1.0 )
   {
      status_html +=
         QString( "<span style='color:red;'>⚠ Kurtosis: %1</span>" ).arg( global.excessKurtosis, 0, 'f', 3 );
   }
   else
   {
      status_html +=
         QString( "<span style='color:green;'>✓ Kurtosis: %1</span>" ).arg( global.excessKurtosis, 0, 'f', 3 );
   }

   status_html += " | ";

   // KS Statistic
   if ( global.ksStatistic > 0.05 )
   {
      status_html += QString( "<span style='color:red;'>⚠ KS: %1</span>" ).arg( global.ksStatistic, 0, 'f', 4 );
   }
   else
   {
      status_html += QString( "<span style='color:green;'>✓ KS: %1</span>" ).arg( global.ksStatistic, 0, 'f', 4 );
   }

   status_html += " | ";

   // H Metric
   if ( global.hMetric > 1.0 )
   {
      status_html += QString( "<span style='color:red;'>⚠ H: %1</span>" ).arg( global.hMetric, 0, 'f', 3 );
   }
   else if ( global.hMetric > 0.5 )
   {
      status_html += QString( "<span style='color:orange;'>⚠ H: %1</span>" ).arg( global.hMetric, 0, 'f', 3 );
   }
   else
   {
      status_html += QString( "<span style='color:green;'>✓ H: %1</span>" ).arg( global.hMetric, 0, 'f', 3 );
   }

   status_html += " | ";

   status_html += " | ";

   // Durbin-Watson
   if ( temporal.durbin_watson < 1.5 )
   {
      status_html +=
         QString( "<span style='color:red;'>⚠ DW: %1 (Autocorr+)</span>" ).arg( temporal.durbin_watson, 0, 'f', 3 );
   }
   else if ( temporal.durbin_watson > 2.5 )
   {
      status_html +=
         QString( "<span style='color:orange;'>⚠ DW: %1 (Autocorr-)</span>" ).arg( temporal.durbin_watson, 0, 'f', 3 );
   }
   else
   {
      status_html += QString( "<span style='color:green;'>✓ DW: %1</span>" ).arg( temporal.durbin_watson, 0, 'f', 3 );
   }

   status_html += "</span>";

   lb_status->setText( status_html );
   lb_status->setStyleSheet( "QLabel { background-color: #f0f0f0; padding: 5px; }" );
}

bool US_ResidsBitmap::eventFilter( QObject* obj, QEvent* event )
{
   if ( obj == lb_status && event->type() == QEvent::MouseButtonPress )
   {
      copy_metrics_to_clipboard();
      return true;
   }

   // Handle clicks on plot widgets for expansion/collapse
   if ( event->type() == QEvent::MouseButtonPress )
   {
      QWidget* clicked = qobject_cast<QWidget*>( obj );
      if ( clicked == qq_widget || clicked == rvp_widget || clicked == split_widget || clicked == corr_widget )
      {
         toggle_plot_expansion( clicked );
         return true;
      }

      // Handle clicks on SVD scree plot canvas to toggle mode bitmap visibility
      if ( obj == plot_scree->canvas() )
      {
         QMouseEvent* mouseEvent = static_cast<QMouseEvent*>( event );
         const int mode_index = get_clicked_svd_mode( mouseEvent->pos() );
         if ( mode_index >= 0 )
         {
            toggle_svd_bitmap( mode_index );
            return true;
         }
      }

      // Handle clicks on DMD eigenvalue plot canvas to toggle mode bitmap visibility
      if ( obj == plot_dmd_eigenvalues->canvas() )
      {
         QMouseEvent* mouseEvent = static_cast<QMouseEvent*>( event );
         const int mode_index = get_clicked_dmd_mode( mouseEvent->pos() );
         if ( mode_index >= 0 )
         {
            toggle_dmd_bitmap( mode_index );
            return true;
         }
      }

      // Handle clicks on SVD mode bitmap to hide it and show scree plot
      if ( obj == lb_svd_mode_bitmap && selected_svd_mode >= 0 )
      {
         toggle_svd_bitmap( selected_svd_mode );
         return true;
      }

      // Handle clicks on DMD mode bitmap to hide it and show eigenvalue plot
      if ( obj == lb_dmd_mode_bitmap && selected_dmd_mode >= 0 )
      {
         toggle_dmd_bitmap( selected_dmd_mode );
         return true;
      }
   }

   return US_WidgetsDialog::eventFilter( obj, event );
}

QString US_ResidsBitmap::build_diagnostic_text( bool full_text ) const
{
   // Build plain text version for clipboard
   QString clipboard_text;
   if ( !full_text )
   {
      clipboard_text += QString( "%1\t").arg(cached_global_metrics.hMetric, 0, 'f', 6);
      clipboard_text += QString( "%1\t").arg(cached_global_metrics.durbin_watson, 0, 'f', 6);
      clipboard_text += QString( "%1\t").arg(cached_global_metrics.excessKurtosis, 0, 'f', 6);
      clipboard_text += QString( "%1").arg(cached_global_metrics.ksStatistic, 0, 'f', 6);
      return clipboard_text;
   }

   clipboard_text += QString( "=== Residuals Analysis Metrics ===\n\n" );

   clipboard_text += QString( "Global Metrics:\n" );
   clipboard_text += QString( "  RMSD:            %1\n" ).arg( cached_temporal_metrics.globalRMSD, 0, 'f', 6 );
   clipboard_text += QString( "  Excess Kurtosis: %1\n" ).arg( cached_global_metrics.excessKurtosis, 0, 'f', 6 );
   clipboard_text += QString( "  KS Statistic:    %1\n" ).arg( cached_global_metrics.ksStatistic, 0, 'f', 6 );
   clipboard_text += QString( "  H Metric:        %1\n" ).arg( cached_global_metrics.hMetric, 0, 'f', 6 );
   clipboard_text += QString( "  Durbin-Watson:   %1\n" ).arg( cached_temporal_metrics.durbin_watson, 0, 'f', 6 );

   clipboard_text += QString( "\nInterpretation:\n" );

   if ( std::abs( cached_global_metrics.excessKurtosis ) > 1.0 )
   {
      clipboard_text += QString( "  ⚠ Excess Kurtosis > 1.0: Fat tails detected (outliers present)\n" );
   }
   else
   {
      clipboard_text += QString( "  ✓ Excess Kurtosis acceptable\n" );
   }

   if ( cached_global_metrics.ksStatistic > 0.05 )
   {
      clipboard_text += QString( "  ⚠ KS Statistic > 0.05: Non-normal distribution\n" );
   }
   else
   {
      clipboard_text += QString( "  ✓ KS Statistic acceptable (normal distribution)\n" );
   }

   if ( cached_global_metrics.hMetric > 1.0 )
   {
      clipboard_text += QString( "  ⚠ H Metric > 1.0: Significant deviation from normality\n" );
   }
   else if ( cached_global_metrics.hMetric > 0.5 )
   {
      clipboard_text += QString( "  ⚠ H Metric > 0.5: Marginal deviation from normality\n" );
   }
   else
   {
      clipboard_text += QString( "  ✓ H Metric acceptable\n" );
   }

   if ( cached_temporal_metrics.durbin_watson < 1.5 )
   {
      clipboard_text += QString( "  ⚠ DW < 1.5: Positive autocorrelation (systematic drift)\n" );
   }
   else if ( cached_temporal_metrics.durbin_watson > 2.5 )
   {
      clipboard_text += QString( "  ⚠ DW > 2.5: Negative autocorrelation\n" );
   }
   else
   {
      clipboard_text += QString( "  ✓ Durbin-Watson acceptable (no autocorrelation)\n" );
   }
   return clipboard_text;
}


void US_ResidsBitmap::copy_metrics_to_clipboard() const
{
   if ( !cached_global_metrics.valid || !cached_temporal_metrics.valid )
   {
      return;
   }

   const QString clipboard_text = build_diagnostic_text( false );

   // Copy to clipboard
   QClipboard* clipboard = QApplication::clipboard();
   clipboard->setText( clipboard_text );

   // Briefly change status bar to show copy confirmation
   QString original_text = lb_status->text();
   lb_status->setText( tr( "✓ Metrics copied to clipboard!" ) );
   lb_status->setStyleSheet( "QLabel { background-color: #ccffcc; color: black; padding: 5px; }" );

   // Restore after 2 seconds (using QTimer would be cleaner, but this is simpler)
   QTimer::singleShot( 2000, this,
                       [this, original_text]()
                       {
                          lb_status->setText( original_text );
                          lb_status->setStyleSheet( "QLabel { background-color: #f0f0f0; padding: 5px; }" );
                       } );
}

// ============================================================================
// Advanced Diagnostic Plots
// ============================================================================

void US_ResidsBitmap::calculate_predicted_values( const QVector<QVector<double>>& resids )
{
   // For residuals, Predicted = Observation - Residual
   // We'll estimate predicted values using the row-wise mean (temporal average)
   // as a simple proxy for signal intensity
   cached_predicted_values.clear();

   const int nScans     = resids.size();
   const int nPositions = resids[0].size();
   cached_predicted_values.reserve( nScans * nPositions );

   for ( int t = 0; t < nScans; t++ )
   {
      for ( int s = 0; s < nPositions; s++ )
      {
         // Simple estimate: use position-wise mean as predicted value
         double sum = 0.0;
         for ( int tt = 0; tt < nScans; tt++ )
         {
            sum += resids[tt][s];
         }
         double predicted = sum / nScans;
         cached_predicted_values.append( predicted );
      }
   }
}

void US_ResidsBitmap::draw_qq_plot( const QVector<double>& residuals_flat )
{
   plot_qq->detachItems();

   QVector<double> sorted_data = US_StatsEngine::filterFiniteValues( residuals_flat );
   if ( sorted_data.size() < 2 )
   {
      return;
   }

   std::sort( sorted_data.begin(), sorted_data.end() );

   const int       n = sorted_data.size();
   QVector<double> theoretical_quantiles( n );
   QVector<double> sample_quantiles( n );

   // Calculate mean and stddev
   double sum = 0.0;
   for ( const double val : sorted_data )
   {
      sum += val;
   }
   const double mean = sum / n;

   double var = 0.0;
   for ( const double val : sorted_data )
   {
      const double diff = val - mean;
      var += diff * diff;
   }
   const double stddev = std::sqrt( var / n );

   // Calculate epsilon for jitter based on data precision
   // Use smallest non-zero difference between consecutive sorted values
   double epsilon = stddev * 0.001;           // Start with small fraction of stddev
   for ( int i = 1; i < qMin( 100, n ); i++ ) // Check first 100 differences
   {
      const double diff = sorted_data[i] - sorted_data[i - 1];
      if ( diff > 1e-12 )
      {
         epsilon = diff * 0.1; // 10% of typical quantization step
         break;
      }
   }

   // Seed random number generator with a fixed seed for reproducibility
   std::srand( 42 );

   // Generate theoretical and sample quantiles
   for ( int i = 0; i < n; i++ )
   {
      const double p = ( i + 0.5 ) / n; // Probability
      // Inverse normal CDF (approximation using probit function)
      const double z           = std::sqrt( 2.0 ) * std::erf( 2.0 * p - 1.0 ); // Simplified approximation
      theoretical_quantiles[i] = mean + z * stddev;

      // Add jitter to sample quantiles to smooth quantization
      const double jitter = ( static_cast<double>( std::rand() ) / RAND_MAX - 0.5 ) * 2.0 * epsilon;
      sample_quantiles[i] = sorted_data[i] + jitter;
   }

   // Plot Q-Q
   QwtPlotCurve* curve_qq = us_curve( plot_qq, tr( "Data vs Normal" ) );
   curve_qq->setSamples( theoretical_quantiles.data(), sample_quantiles.data(), n );
   curve_qq->setPen( QPen( Qt::yellow, 1.0 ) );
   curve_qq->setStyle( QwtPlotCurve::Dots );

   // Add reference line y=x
   const double min_val = qMin( *std::min_element( theoretical_quantiles.begin(), theoretical_quantiles.end() ),
                                *std::min_element( sample_quantiles.begin(), sample_quantiles.end() ) );
   const double max_val = qMax( *std::max_element( theoretical_quantiles.begin(), theoretical_quantiles.end() ),
                                *std::max_element( sample_quantiles.begin(), sample_quantiles.end() ) );

   QVector<double> ref_line( 2 );
   ref_line[0] = min_val;
   ref_line[1] = max_val;

   QwtPlotCurve* curve_ref = us_curve( plot_qq, tr( "Perfect Normal (y=x)" ) );
   curve_ref->setSamples( ref_line.data(), ref_line.data(), 2 );
   curve_ref->setPen( QPen( Qt::red, 2.0, Qt::DashLine ) );

   plot_qq->replot();
}

void US_ResidsBitmap::draw_resid_vs_predicted( const QVector<double>& residuals_flat, const QVector<double>& predicted )
{
   plot_resid_vs_pred->detachItems();

   if ( predicted.size() != residuals_flat.size() || predicted.isEmpty() )
   {
      return;
   }

   // Plot scatter
   QwtPlotCurve* curve_scatter = us_curve( plot_resid_vs_pred, tr( "Residuals" ) );
   curve_scatter->setSamples( predicted.data(), residuals_flat.data(), predicted.size() );
   curve_scatter->setPen( QPen( Qt::yellow, 1.0 ) );
   curve_scatter->setStyle( QwtPlotCurve::Dots );

   // Add zero reference line
   const double min_pred = *std::min_element( predicted.begin(), predicted.end() );
   const double max_pred = *std::max_element( predicted.begin(), predicted.end() );

   QVector<double> zero_line_x( 2 );
   QVector<double> zero_line_y( 2 );
   zero_line_x[0] = min_pred;
   zero_line_x[1] = max_pred;
   zero_line_y[0] = 0.0;
   zero_line_y[1] = 0.0;

   QwtPlotCurve* curve_zero = us_curve( plot_resid_vs_pred, tr( "Zero" ) );
   curve_zero->setSamples( zero_line_x.data(), zero_line_y.data(), 2 );
   curve_zero->setPen( QPen( Qt::red, 2.0, Qt::DashLine ) );

   plot_resid_vs_pred->replot();
}

void US_ResidsBitmap::draw_split_half_table( const QVector<QVector<double>>& resids_matrix ) const
{
   const int nScans     = resids_matrix.size();
   const int nPositions = resids_matrix[0].size();

   // Get split point from spinbox
   QSpinBox* spin = findChild<QSpinBox*>( "spin_split_scan" );
   const int half = spin ? spin->value() : nScans / 2;

   // Update spinbox maximum to nScans if needed
   if ( spin && spin->maximum() != nScans - 1 )
   {
      spin->setMaximum( nScans - 1 );
      if ( spin->value() >= nScans )
      {
         spin->setValue( nScans / 2 );
      }
   }

   // Calculate statistics for each half
   double    mean1 = 0.0, mean2 = 0.0;
   double    var1 = 0.0, var2 = 0.0;
   const int count1 = half * nPositions;
   const int count2 = ( nScans - half ) * nPositions;

   // First half
   for ( int t = 0; t < half; t++ )
   {
      for ( int s = 0; s < nPositions; s++ )
      {
         mean1 += resids_matrix[t][s];
      }
   }
   mean1 /= count1;

   for ( int t = 0; t < half; t++ )
   {
      for ( int s = 0; s < nPositions; s++ )
      {
         var1 += std::pow( resids_matrix[t][s] - mean1, 2.0 );
      }
   }
   var1 /= count1;
   const double stddev1 = std::sqrt( var1 );

   // Second half
   for ( int t = half; t < nScans; t++ )
   {
      for ( int s = 0; s < nPositions; s++ )
      {
         mean2 += resids_matrix[t][s];
      }
   }
   mean2 /= count2;

   for ( int t = half; t < nScans; t++ )
   {
      for ( int s = 0; s < nPositions; s++ )
      {
         var2 += std::pow( resids_matrix[t][s] - mean2, 2.0 );
      }
   }
   var2 /= count2;
   const double stddev2 = std::sqrt( var2 );

   // Calculate kurtosis for each half
   double kurt1 = 0.0, kurt2 = 0.0;
   for ( int t = 0; t < half; t++ )
   {
      for ( int s = 0; s < nPositions; s++ )
      {
         kurt1 += std::pow( ( resids_matrix[t][s] - mean1 ) / stddev1, 4.0 );
      }
   }
   kurt1 = kurt1 / count1 - 3.0;

   for ( int t = half; t < nScans; t++ )
   {
      for ( int s = 0; s < nPositions; s++ )
      {
         kurt2 += std::pow( ( resids_matrix[t][s] - mean2 ) / stddev2, 4.0 );
      }
   }
   kurt2 = kurt2 / count2 - 3.0;

   // Populate table
   table_split_half->setItem( 0, 0, new QTableWidgetItem( tr( "Mean" ) ) );
   table_split_half->setItem( 1, 0, new QTableWidgetItem( tr( "Std Dev" ) ) );
   table_split_half->setItem( 2, 0, new QTableWidgetItem( tr( "Variance" ) ) );
   table_split_half->setItem( 3, 0, new QTableWidgetItem( tr( "Excess Kurtosis" ) ) );

   table_split_half->setItem( 0, 1, new QTableWidgetItem( QString::number( mean1, 'f', 6 ) ) );
   table_split_half->setItem( 1, 1, new QTableWidgetItem( QString::number( stddev1, 'f', 6 ) ) );
   table_split_half->setItem( 2, 1, new QTableWidgetItem( QString::number( var1, 'f', 6 ) ) );
   table_split_half->setItem( 3, 1, new QTableWidgetItem( QString::number( kurt1, 'f', 4 ) ) );

   table_split_half->setItem( 0, 2, new QTableWidgetItem( QString::number( mean2, 'f', 6 ) ) );
   table_split_half->setItem( 1, 2, new QTableWidgetItem( QString::number( stddev2, 'f', 6 ) ) );
   table_split_half->setItem( 2, 2, new QTableWidgetItem( QString::number( var2, 'f', 6 ) ) );
   table_split_half->setItem( 3, 2, new QTableWidgetItem( QString::number( kurt2, 'f', 4 ) ) );

   // Color code cells if significantly different
   const double var_ratio = std::max( var1, var2 ) / std::min( var1, var2 );
   if ( var_ratio > 1.5 )
   {
      table_split_half->item( 2, 1 )->setBackground( QBrush( QColor( 255, 200, 200 ) ) );
      table_split_half->item( 2, 2 )->setBackground( QBrush( QColor( 255, 200, 200 ) ) );
   }
}

void US_ResidsBitmap::draw_correlation_matrix( const QVector<QVector<double>>& resids_matrix )
{
   plot_corr_matrix->detachItems();

   if ( resids_matrix.isEmpty() || resids_matrix[0].isEmpty() )
   {
      return;
   }

   const int nScans     = resids_matrix.size();
   const int nPositions = resids_matrix[0].size();

   // Limit lag range for computational efficiency
   const int max_temporal_lag = nScans / 4;
   const int max_spatial_lag  = nPositions / 4;

   if ( max_temporal_lag < 2 || max_spatial_lag < 2 )
   {
      return;
   }

   // DETREND: Remove temporal trend from each position
   // This removes the low-frequency drift that causes "solid red" correlation
   QVector<QVector<double>> detrended_matrix( nScans, QVector<double>( nPositions, 0.0 ) );

   for ( int s = 0; s < nPositions; s++ )
   {
      // Calculate temporal mean for this position
      double temporal_mean  = 0.0;
      int    temporal_count = 0;
      for ( int t = 0; t < nScans; t++ )
      {
         if ( std::isfinite( resids_matrix[t][s] ) )
         {
            temporal_mean += resids_matrix[t][s];
            temporal_count++;
         }
      }
      if ( temporal_count > 0 )
      {
         temporal_mean /= temporal_count;
      }

      // Fit linear trend: y = a + b*t
      double sum_t = 0.0, sum_t2 = 0.0, sum_y = 0.0, sum_ty = 0.0;
      for ( int t = 0; t < nScans; t++ )
      {
         if ( std::isfinite( resids_matrix[t][s] ) )
         {
            sum_t += t;
            sum_t2 += t * t;
            sum_y += resids_matrix[t][s];
            sum_ty += t * resids_matrix[t][s];
         }
      }

      double b = 0.0, a = 0.0;
      if ( temporal_count > 1 )
      {
         b = ( temporal_count * sum_ty - sum_t * sum_y ) / ( temporal_count * sum_t2 - sum_t * sum_t );
         a = ( sum_y - b * sum_t ) / temporal_count;
      }

      // Subtract trend
      for ( int t = 0; t < nScans; t++ )
      {
         if ( std::isfinite( resids_matrix[t][s] ) )
         {
            detrended_matrix[t][s] = resids_matrix[t][s] - ( a + b * t );
         }
         else
         {
            detrended_matrix[t][s] = 0.0;
         }
      }
   }

   // Allocate 2D correlation matrix
   QVector<QVector<double>> corr_matrix( 2 * max_temporal_lag + 1, QVector<double>( 2 * max_spatial_lag + 1, 0.0 ) );

   // Calculate variance of detrended data for normalization
   double global_mean = 0.0;
   int    count       = 0;
   for ( int t = 0; t < nScans; t++ )
   {
      for ( int s = 0; s < nPositions; s++ )
      {
         if ( std::isfinite( resids_matrix[t][s] ) )
         {
            global_mean += resids_matrix[t][s];
            count++;
         }
      }
   }
   if ( count == 0 )
   {
      return;
   }

   global_mean /= count;

   double global_variance = 0.0;
   for ( int t = 0; t < nScans; t++ )
   {
      for ( int s = 0; s < nPositions; s++ )
      {
         if ( std::isfinite( resids_matrix[t][s] ) )
         {
            const double diff = resids_matrix[t][s] - global_mean;
            global_variance += diff * diff;
         }
      }
   }
   global_variance /= count;

   if ( global_variance < 1e-12 )
   {
      return;
   }

   // Calculate 2D autocorrelation
   // corr_matrix[temporal_lag + max_temporal_lag][spatial_lag + max_spatial_lag]
   for ( int dt = -max_temporal_lag; dt <= max_temporal_lag; dt++ )
   {
      for ( int ds = -max_spatial_lag; ds <= max_spatial_lag; ds++ )
      {
         double sum           = 0.0;
         int    overlap_count = 0;

         for ( int t = 0; t < nScans; t++ )
         {
            const int t_lag = t + dt;
            if ( t_lag < 0 || t_lag >= nScans )
            {
               continue;
            }

            for ( int s = 0; s < nPositions; s++ )
            {
               const int s_lag = s + ds;
               if ( s_lag < 0 || s_lag >= nPositions )
               {
                  continue;
               }

               if ( std::isfinite( resids_matrix[t][s] ) && std::isfinite( resids_matrix[t_lag][s_lag] ) )
               {
                  const double r1 = resids_matrix[t][s] - global_mean;
                  const double r2 = resids_matrix[t_lag][s_lag] - global_mean;
                  sum += r1 * r2;
                  overlap_count++;
               }
            }
         }

         if ( overlap_count > 0 )
         {
            // Normalize by global variance and overlap count
            corr_matrix[dt + max_temporal_lag][ds + max_spatial_lag] = sum / ( overlap_count * global_variance );
         }
      }
   }

   // MASK CENTER: Set (0,0) lag to NaN to prevent it from dominating color scale
   corr_matrix[max_temporal_lag][max_spatial_lag] = std::numeric_limits<double>::quiet_NaN();

   // Render as heatmap using QwtPlotCurve with color-coded markers
   // Create a grid of points for visualization
   QVector<double> x_data, y_data, z_data;

   for ( int i = 0; i < corr_matrix.size(); i++ )
   {
      for ( int j = 0; j < corr_matrix[i].size(); j++ )
      {
         double corr_val = corr_matrix[i][j];
         auto spatial_lag = j - max_spatial_lag;
         auto temporal_lag = i - max_temporal_lag;

         // Skip center point (masked as NaN)
         if ( std::isnan( corr_val ) || ( spatial_lag == 0 && temporal_lag == 0 ) )
         {
            continue;
         }

         x_data.append( spatial_lag );  // Spatial lag
         y_data.append( temporal_lag ); // Temporal lag
         z_data.append( corr_val );
      }
   }

   // Find min/max correlation for color scaling (excluding center)
   const double min_corr = z_data.isEmpty() ? -1.0 : *std::min_element( z_data.begin(), z_data.end() );
   const double max_corr = z_data.isEmpty() ? 1.0 : *std::max_element( z_data.begin(), z_data.end() );

   // Create QwtPlotSpectrogram for heatmap visualization
   QwtPlotSpectrogram* spectrogram = new QwtPlotSpectrogram( tr( "Autocorrelation" ) );

   // Create a raster data object to hold the correlation matrix
   QwtMatrixRasterData* rasterData = new QwtMatrixRasterData();

   // Set the data range (spatial and temporal lag ranges)
   rasterData->setInterval( Qt::XAxis, QwtInterval( -max_spatial_lag, max_spatial_lag ) );
   rasterData->setInterval( Qt::YAxis, QwtInterval( -max_temporal_lag, max_temporal_lag ) );
   rasterData->setInterval( Qt::ZAxis, QwtInterval( min_corr, max_corr ) );

   // Convert corr_matrix to a QVector<double> in row-major order for QwtMatrixRasterData
   QVector<double> values;
   values.reserve( ( 2 * max_temporal_lag + 1 ) * ( 2 * max_spatial_lag + 1 ) );
   for ( int i = 0; i < corr_matrix.size(); i++ )
   {
      for ( int j = 0; j < corr_matrix[i].size(); j++ )
      {
         double corr_val = corr_matrix[i][j];

         // Skip center point (masked as NaN)
         if ( std::isnan( corr_val ) || ( j - max_spatial_lag == 0 && i - max_temporal_lag == 0 ) )
         {
            continue;
         }
         values.append( corr_matrix[i][j] );
      }
   }

   rasterData->setValueMatrix( values, 2 * max_spatial_lag + 1 );

   // Set the raster data to the spectrogram
   spectrogram->setData( rasterData );

   // Create a color map: blue (negative) -> white (zero) -> red (positive)
   auto colorMap = new QwtLinearColorMap();
   colorMap->addColorStop( 0.0, Qt::blue );
   colorMap->addColorStop( 0.5, Qt::white );
   colorMap->addColorStop( 1.0, Qt::red );
   spectrogram->setColorMap( colorMap );
   
   // Attach the spectrogram to the plot
   spectrogram->attach( plot_corr_matrix );

   // Add grid lines at zero lag
   QVector<double> zero_line_x( 2 );
   QVector<double> zero_line_y( 2 );

   zero_line_x[0] = -max_spatial_lag;
   zero_line_x[1] = max_spatial_lag;
   zero_line_y[0] = 0.0;
   zero_line_y[1] = 0.0;

   QwtPlotCurve* curve_horiz = us_curve( plot_corr_matrix, tr( "Zero Temporal Lag" ) );
   curve_horiz->setSamples( zero_line_x.data(), zero_line_y.data(), 2 );
   curve_horiz->setPen( QPen( Qt::black, 1.0, Qt::DashLine ) );

   QVector<double> zero_line_x2( 2 );
   QVector<double> zero_line_y2( 2 );
   zero_line_x2[0] = 0.0;
   zero_line_x2[1] = 0.0;
   zero_line_y2[0] = -max_temporal_lag;
   zero_line_y2[1] = max_temporal_lag;

   QwtPlotCurve* curve_vert = us_curve( plot_corr_matrix, tr( "Zero Spatial Lag" ) );
   curve_vert->setSamples( zero_line_x2.data(), zero_line_y2.data(), 2 );
   curve_vert->setPen( QPen( Qt::black, 1.0, Qt::DashLine ) );

   plot_corr_matrix->setAxisTitle( QwtPlot::xBottom, tr( "Spatial Lag (positions)" ) );
   plot_corr_matrix->setAxisTitle( QwtPlot::yLeft, tr( "Temporal Lag (scans)" ) );

   // Add text annotation with correlation range
   const QString info_text =
      QString( "Correlation range: [%1, %2]" ).arg( min_corr, 0, 'f', 3 ).arg( max_corr, 0, 'f', 3 );

   QwtText title( info_text );
   title.setColor( Qt::black );
   plot_corr_matrix->setTitle( title );

   plot_corr_matrix->replot();
}

void US_ResidsBitmap::draw_scree_plot( const US_StatsEngine::SVDResults& svd )
{
   plot_scree->detachItems();

   if ( !svd.valid || svd.all_singular_values.isEmpty() )
   {
      return;
   }

   const int n_values = svd.all_singular_values.size();

   // Create x-axis (mode numbers 1-10)
   QVector<double> x_data( n_values );
   for ( int i = 0; i < n_values; i++ )
   {
      x_data[i] = i + 1;
   }

   // Create bar chart using QwtPlotCurve with vertical lines
   for ( int i = 0; i < n_values; i++ )
   {
      QVector<double> bar_x( 2 );
      QVector<double> bar_y( 2 );
      bar_x[0] = x_data[i];
      bar_x[1] = x_data[i];
      bar_y[0] = 0.0;
      bar_y[1] = svd.all_singular_values[i];

      QwtPlotCurve* bar = us_curve( plot_scree, QString( "Mode %1" ).arg( i + 1 ) );
      bar->setSamples( bar_x.data(), bar_y.data(), 2 );
      bar->setPen( QPen( Qt::yellow, 8.0 ) );
   }

   // Add connecting line to show decay
   QwtPlotCurve* curve = us_curve( plot_scree, tr( "Decay" ) );
   curve->setSamples( x_data.data(), svd.all_singular_values.data(), n_values );
   curve->setPen( QPen( Qt::red, 2.0 ) );
   curve->setStyle( QwtPlotCurve::Lines );

   plot_scree->setAxisScale( QwtPlot::xBottom, 0.5, n_values + 0.5 );
   plot_scree->replot();
}

void US_ResidsBitmap::draw_svd_mode( const US_StatsEngine::SVDMode& mode, QwtPlot* spatial_plot, QwtPlot* temporal_plot,
                                     const int nScans, const int nPositions )
{
   spatial_plot->detachItems();
   temporal_plot->detachItems();

   // Draw spatial pattern
   QVector<double> spatial_x( nPositions );
   for ( int s = 0; s < nPositions; s++ )
   {
      spatial_x[s] = s;
   }

   QwtPlotCurve* curve_spatial = us_curve( spatial_plot, tr( "Spatial Pattern" ) );
   curve_spatial->setSamples( spatial_x.data(), mode.spatial_vector.data(), nPositions );
   curve_spatial->setPen( QPen( QColor( 0, 100, 200 ), 2.0 ) );

   // Add zero reference line for spatial
   QVector<double> zero_x( 2 );
   QVector<double> zero_y( 2 );
   zero_x[0] = 0;
   zero_x[1] = nPositions - 1;
   zero_y[0] = 0.0;
   zero_y[1] = 0.0;

   QwtPlotCurve* curve_zero_s = us_curve( spatial_plot, tr( "Zero" ) );
   curve_zero_s->setSamples( zero_x.data(), zero_y.data(), 2 );
   curve_zero_s->setPen( QPen( Qt::gray, 1.0, Qt::DashLine ) );

   // Draw temporal trend
   QVector<double> temporal_x( nScans );
   for ( int t = 0; t < nScans; t++ )
   {
      temporal_x[t] = t;
   }

   QwtPlotCurve* curve_temporal = us_curve( temporal_plot, tr( "Temporal Trend" ) );
   curve_temporal->setSamples( temporal_x.data(), mode.temporal_vector.data(), nScans );
   curve_temporal->setPen( QPen( QColor( 200, 100, 0 ), 2.0 ) );

   // Add zero reference line for temporal
   QVector<double> zero_x2( 2 );
   QVector<double> zero_y2( 2 );
   zero_x2[0] = 0;
   zero_x2[1] = nScans - 1;
   zero_y2[0] = 0.0;
   zero_y2[1] = 0.0;

   QwtPlotCurve* curve_zero_t = us_curve( temporal_plot, tr( "Zero" ) );
   curve_zero_t->setSamples( zero_x2.data(), zero_y2.data(), 2 );
   curve_zero_t->setPen( QPen( Qt::gray, 1.0, Qt::DashLine ) );

   // Add title with variance fraction
   const QString spatial_title = QString( "σ = %1 (%2% var)" )
                                    .arg( mode.singular_value, 0, 'f', 3 )
                                    .arg( mode.variance_fraction * 100.0, 0, 'f', 1 );
   spatial_plot->setTitle( QwtText( spatial_title ) );

   spatial_plot->replot();
   temporal_plot->replot();
}

void US_ResidsBitmap::draw_dmd_eigenvalue_plot( const US_StatsEngine::DMDResults& dmd )
{
   plot_dmd_eigenvalues->detachItems();

   if ( !dmd.valid || dmd.modes.isEmpty() )
   {
      return;
   }

   // Plot eigenvalues in complex plane
   // Continuous-time: eigenvalue μ = ln(λ)/dt
   // λ (discrete-time eigenvalue) is what we'll plot
   QVector<double> real_parts;
   QVector<double> imag_parts;
   QVector<double> amplitudes;

   for ( const auto& mode : dmd.modes )
   {
      // Convert back from continuous-time (growth_rate, frequency) to discrete eigenvalue
      // μ = growth_rate + i * 2π * frequency
      // λ = exp(μ * dt) where dt = 1
      const double mu_real = mode.growth_rate;
      const double mu_imag = 2.0 * M_PI * mode.frequency;

      const std::complex<double> mu( mu_real, mu_imag );
      const std::complex<double> lambda = std::exp( mu );

      real_parts.append( lambda.real() );
      imag_parts.append( lambda.imag() );
      amplitudes.append( mode.amplitude );
   }

   // Draw unit circle (stability boundary)
   const int    n_circle = 100;
   QVector<double> circle_x( n_circle );
   QVector<double> circle_y( n_circle );
   for ( int i = 0; i < n_circle; i++ )
   {
      const double angle = 2.0 * M_PI * static_cast<double>( i ) / ( n_circle - 1 );
      circle_x[i]        = std::cos( angle );
      circle_y[i]        = std::sin( angle );
   }

   QwtPlotCurve* circle = us_curve( plot_dmd_eigenvalues, tr( "Unit Circle (Stable)" ) );
   circle->setSamples( circle_x.data(), circle_y.data(), n_circle );
   circle->setPen( QPen( Qt::gray, 2.0, Qt::DashLine ) );

   // Add axes
   QVector<double> axis_x( 2 );
   QVector<double> axis_y( 2 );
   axis_x[0] = -1.5;
   axis_x[1] = 1.5;
   axis_y[0] = 0.0;
   axis_y[1] = 0.0;

   QwtPlotCurve* x_axis = us_curve( plot_dmd_eigenvalues, tr( "Real Axis" ) );
   x_axis->setSamples( axis_x.data(), axis_y.data(), 2 );
   x_axis->setPen( QPen( Qt::black, 1.0 ) );

   QVector<double> yaxis_x( 2 );
   QVector<double> yaxis_y( 2 );
   yaxis_x[0] = 0.0;
   yaxis_x[1] = 0.0;
   yaxis_y[0] = -1.5;
   yaxis_y[1] = 1.5;

   QwtPlotCurve* y_axis = us_curve( plot_dmd_eigenvalues, tr( "Imag Axis" ) );
   y_axis->setSamples( yaxis_x.data(), yaxis_y.data(), 2 );
   y_axis->setPen( QPen( Qt::black, 1.0 ) );

   // Plot eigenvalues as colored points (size by amplitude)
   QList<QColor> colors = { QColor( 255, 0, 0 ), QColor( 0, 150, 255 ), QColor( 0, 200, 0 ), QColor( 200, 0, 200 ),
                            QColor( 255, 150, 0 ) };

   for ( int i = 0; i < real_parts.size() && i < 5; i++ )
   {
      QVector<double> pt_x( 1 );
      QVector<double> pt_y( 1 );
      pt_x[0] = real_parts[i];
      pt_y[0] = imag_parts[i];

      const QColor color = colors[i % colors.size()];

      QwtPlotCurve* point = us_curve( plot_dmd_eigenvalues, QString( "Mode %1" ).arg( i + 1 ) );
      point->setSamples( pt_x.data(), pt_y.data(), 1 );
      point->setStyle( QwtPlotCurve::NoCurve );
      point->setPen( QPen( color, 3.0 ) ); // Set pen color to match symbol for legend
      point->setSymbol( new QwtSymbol( QwtSymbol::Ellipse, QBrush( color ), QPen( color, 1.5 ),
                                       QSize( 14, 14 ) ) );
      plot_dmd_eigenvalues->updateLegend(point);
   }

   plot_dmd_eigenvalues->setAxisScale( QwtPlot::xBottom, -1.5, 1.5 );
   plot_dmd_eigenvalues->setAxisScale( QwtPlot::yLeft, -1.5, 1.5 );
   plot_dmd_eigenvalues->updateLegend();

   plot_dmd_eigenvalues->replot();
}

void US_ResidsBitmap::draw_dmd_mode( const US_StatsEngine::DMDMode& mode, const int mode_index,
                                     QwtPlot* spatial_plot, QwtPlot* temporal_plot,
                                     const int nScans, const int nPositions )
{
   spatial_plot->detachItems();
   temporal_plot->detachItems();

   // Draw spatial pattern (real part, with imaginary as dashed if significant)
   QVector<double> spatial_x( nPositions );
   for ( int s = 0; s < nPositions; s++ )
   {
      spatial_x[s] = s;
   }

   QwtPlotCurve* curve_spatial = us_curve( spatial_plot, tr( "Real Part" ) );
   curve_spatial->setSamples( spatial_x.data(), mode.spatial_pattern.data(), nPositions );
   curve_spatial->setPen( QPen( QColor( 0, 100, 200 ), 2.0 ) );

   // Check if imaginary part is significant
   double max_real = 0.0;
   double max_imag = 0.0;
   for ( int s = 0; s < nPositions; s++ )
   {
      max_real = std::max( max_real, std::abs( mode.spatial_pattern[s] ) );
      max_imag = std::max( max_imag, std::abs( mode.spatial_pattern_imag[s] ) );
   }

   if ( max_imag > 0.1 * max_real )
   {
      QwtPlotCurve* curve_spatial_imag = us_curve( spatial_plot, tr( "Imag Part" ) );
      curve_spatial_imag->setSamples( spatial_x.data(), mode.spatial_pattern_imag.data(), nPositions );
      curve_spatial_imag->setPen( QPen( QColor( 200, 100, 0 ), 2.0, Qt::DashLine ) );
   }

   // Add zero reference line for spatial
   QVector<double> zero_x( 2 );
   QVector<double> zero_y( 2 );
   zero_x[0] = 0;
   zero_x[1] = nPositions - 1;
   zero_y[0] = 0.0;
   zero_y[1] = 0.0;

   QwtPlotCurve* curve_zero_s = us_curve( spatial_plot, tr( "Zero" ) );
   curve_zero_s->setSamples( zero_x.data(), zero_y.data(), 2 );
   curve_zero_s->setPen( QPen( Qt::gray, 1.0, Qt::DashLine ) );

   // Draw temporal evolution
   QVector<double> temporal_x( nScans );
   for ( int t = 0; t < nScans; t++ )
   {
      temporal_x[t] = t;
   }

   QwtPlotCurve* curve_temporal = us_curve( temporal_plot, tr( "Evolution" ) );
   curve_temporal->setSamples( temporal_x.data(), mode.temporal_evolution.data(), nScans );
   curve_temporal->setPen( QPen( QColor( 200, 100, 0 ), 2.0 ) );

   // Add zero reference line for temporal
   QVector<double> zero_x2( 2 );
   QVector<double> zero_y2( 2 );
   zero_x2[0] = 0;
   zero_x2[1] = nScans - 1;
   zero_y2[0] = 0.0;
   zero_y2[1] = 0.0;

   QwtPlotCurve* curve_zero_t = us_curve( temporal_plot, tr( "Zero" ) );
   curve_zero_t->setSamples( zero_x2.data(), zero_y2.data(), 2 );
   curve_zero_t->setPen( QPen( Qt::gray, 1.0, Qt::DashLine ) );

   // Update mode info label
   QLabel* info_label = nullptr;
   if ( mode_index == 1 )
      info_label = lb_dmd_mode_1_info;
   else if ( mode_index == 2 )
      info_label = lb_dmd_mode_2_info;
   else if ( mode_index == 3 )
      info_label = lb_dmd_mode_3_info;

   if ( info_label )
   {
      QString info = QString( "<b>Mode %1</b><br/>" ).arg( mode_index );
      info += QString( "Amplitude: %1<br/>" ).arg( mode.amplitude, 0, 'e', 3 );
      info += QString( "%2" ).arg( mode.description );
      info_label->setText( info );
   }

   spatial_plot->replot();
   temporal_plot->replot();
}

void US_ResidsBitmap::draw_mode_bitmap( const QVector<QVector<double>>& mode_reconstruction, QLabel* bitmap_label )
{
   if ( mode_reconstruction.isEmpty() || mode_reconstruction[0].isEmpty() )
   {
      return;
   }

   const int scanCount = mode_reconstruction.size();
   const int valCount  = mode_reconstruction[0].size();

   // Limit maximum image dimensions to prevent out-of-memory errors
   // QImage memory = width * height * 4 bytes (ARGB32)
   // Limit to max 2048 pixels in each dimension to keep memory reasonable (~16MB max)
   constexpr int MAX_IMAGE_DIM = 2048;

   // Calculate downsampling factors if dimensions are too large
   const int downsample_x = ( valCount > MAX_IMAGE_DIM ) ? ( ( valCount + MAX_IMAGE_DIM - 1 ) / MAX_IMAGE_DIM ) : 1;
   const int downsample_y = ( scanCount > MAX_IMAGE_DIM ) ? ( ( scanCount + MAX_IMAGE_DIM - 1 ) / MAX_IMAGE_DIM ) : 1;

   const int image_width  = ( valCount + downsample_x - 1 ) / downsample_x;
   const int image_height = ( scanCount + downsample_y - 1 ) / downsample_y;

   // Calculate standard deviation for color scaling (sample if data is large)
   double sum_sq = 0.0;
   int    count  = 0;
   const int sample_step = qMax( 1, qMax( scanCount, valCount ) / 1000 ); // Sample ~1000 points if data is large

   for ( int ii = 0; ii < scanCount; ii += sample_step )
   {
      for ( int jj = 0; jj < valCount; jj += sample_step )
      {
         const double val = mode_reconstruction[ii][jj];
         if ( std::isfinite( val ) )
         {
            sum_sq += val * val;
            count++;
         }
      }
   }

   if ( count == 0 )
   {
      return;
   }

   const double sigma         = std::sqrt( sum_sq / count );
   constexpr double kfactor   = 2.0;
   const double     scale     = ( sigma > 1e-15 ) ? ( sigma * kfactor ) : 1.0;

   // Build bitmap image with potentially downsampled dimensions
   QImage mode_image( image_width, image_height, QImage::Format_ARGB32 );

   // Check if image allocation succeeded
   if ( mode_image.isNull() )
   {
      qWarning() << "draw_mode_bitmap: Failed to allocate QImage of size" << image_width << "x" << image_height;
      return;
   }

   for ( int ii = 0; ii < image_height; ii++ )
   {
      const int src_y = ii * downsample_y;
      for ( int jj = 0; jj < image_width; jj++ )
      {
         const int src_x = jj * downsample_x;

         // Average values in the downsample block for better quality
         double avg_val = 0.0;
         int    avg_count = 0;
         for ( int dy = 0; dy < downsample_y && ( src_y + dy ) < scanCount; dy++ )
         {
            for ( int dx = 0; dx < downsample_x && ( src_x + dx ) < valCount; dx++ )
            {
               const double val = mode_reconstruction[src_y + dy][src_x + dx];
               if ( std::isfinite( val ) )
               {
                  avg_val += val;
                  avg_count++;
               }
            }
         }

         const double vres = ( avg_count > 0 ) ? ( avg_val / avg_count ) : 0.0;
         int          kres = qRound( 255.0 * vres / scale );

         int red   = 0;
         int green = 0;
         constexpr int blue = 0;

         if ( kres >= 0 )
         {
            // positive: scaled redish or red
            red   = kres < 255 ? kres : 255;
            green = 0;
         }
         else
         {
            // negative: scaled greenish or green
            kres  = -kres;
            red   = 0;
            green = kres < 255 ? kres : 255;
         }

         mode_image.setPixel( jj, ii, QColor( red, green, blue ).rgb() );
      }
   }

   // Scale and display - use minimum height as reference since maximumHeight may be very large
   int target_height = bitmap_label->minimumHeight();
   if ( target_height < 100 )
   {
      target_height = 150; // Default reasonable height
   }
   const double aspect_ratio  = static_cast<double>( valCount ) / scanCount;
   int          target_width  = qRound( target_height * aspect_ratio );

   // Get available width from parent or use reasonable default
   int available_width = bitmap_label->width();
   if ( available_width < 100 )
   {
      available_width = 800; // Reasonable default
   }

   // If calculated width exceeds available space, scale down
   if ( target_width > available_width )
   {
      target_width  = available_width;
      target_height = qRound( target_width / aspect_ratio );
   }

   // Ensure minimum dimensions
   target_width  = qMax( 10, target_width );
   target_height = qMax( 10, target_height );

   // Create scaled pixmap
   QImage scaled_image = mode_image.scaled( target_width, target_height, Qt::KeepAspectRatio, Qt::SmoothTransformation );
   if ( scaled_image.isNull() )
   {
      qWarning() << "draw_mode_bitmap: Failed to scale QImage to" << target_width << "x" << target_height;
      return;
   }

   const QPixmap pmap = QPixmap::fromImage( scaled_image );
   bitmap_label->setPixmap( pmap );
}

void US_ResidsBitmap::toggle_plot_expansion( QWidget* clicked_widget )
{
   if ( !clicked_widget )
   {
      return;
   }

   // If already expanded and clicking the same widget, collapse back to grid
   if ( is_expanded && expanded_widget == clicked_widget )
   {
      // Collapse: show all 4 widgets in grid
      qq_widget->setVisible( true );
      rvp_widget->setVisible( true );
      split_widget->setVisible( true );
      corr_widget->setVisible( true );

      advanced_grid_layout->addWidget( qq_widget, 0, 0 );
      advanced_grid_layout->addWidget( rvp_widget, 0, 1 );
      advanced_grid_layout->addWidget( split_widget, 1, 0 );
      advanced_grid_layout->addWidget( corr_widget, 1, 1 );

      is_expanded     = false;
      expanded_widget = nullptr;
   }
   else
   {
      // Expand: hide all except clicked widget
      qq_widget->setVisible( clicked_widget == qq_widget );
      rvp_widget->setVisible( clicked_widget == rvp_widget );
      split_widget->setVisible( clicked_widget == split_widget );
      corr_widget->setVisible( clicked_widget == corr_widget );

      // Re-add only the visible widget to fill entire grid
      if ( clicked_widget == qq_widget )
      {
         advanced_grid_layout->addWidget( qq_widget, 0, 0, 2, 2 );
      }
      else if ( clicked_widget == rvp_widget )
      {
         advanced_grid_layout->addWidget( rvp_widget, 0, 0, 2, 2 );
      }
      else if ( clicked_widget == split_widget )
      {
         advanced_grid_layout->addWidget( split_widget, 0, 0, 2, 2 );
      }
      else if ( clicked_widget == corr_widget )
      {
         advanced_grid_layout->addWidget( corr_widget, 0, 0, 2, 2 );
      }

      is_expanded     = true;
      expanded_widget = clicked_widget;
   }
}

void US_ResidsBitmap::update_bitmap_scaling() const
{
   if ( cached_bitmap_image.isNull() )
   {
      return;
   }

   // Get the available width from the label (or window if label not sized yet)
   int available_width = lb_bitmap->width();
   if ( available_width < 100 )
   {
      available_width = this->width() - 20; // Account for margins
   }
   if ( available_width < 400 )
   {
      available_width = 1380; // Initial width before window is shown
   }

   const int valCount  = cached_bitmap_image.width();
   const int scanCount = cached_bitmap_image.height();

   // Calculate scaled dimensions preserving aspect ratio
   const double aspect_ratio  = static_cast<double>( valCount ) / scanCount;
   int          target_height = lb_bitmap->maximumHeight();
   int          target_width  = qRound( target_height * aspect_ratio );

   // If width exceeds available space, scale down
   if ( target_width > available_width )
   {
      target_width  = available_width;
      target_height = qRound( target_width / aspect_ratio );
      target_height = qBound( lb_bitmap->minimumHeight(), target_height, lb_bitmap->maximumHeight() );
   }

   // Create scaled pixmap with smooth transformation
   const QPixmap pmap = QPixmap::fromImage(
      cached_bitmap_image.scaled( target_width, target_height, Qt::KeepAspectRatio, Qt::SmoothTransformation ) );

   lb_bitmap->setPixmap( pmap );
   //lb_bitmap->setFixedHeight( target_height );
}

void US_ResidsBitmap::resizeEvent( QResizeEvent* event )
{
   // call default resize event
   event->accept();

   // Update bitmap scaling when window is resized
   update_bitmap_scaling();
}

void US_ResidsBitmap::toggle_svd_bitmap( int mode_index )
{
   if ( mode_index < 0 || !cached_svd_results.valid || mode_index >= cached_svd_results.modes.size() )
   {
      return;
   }

   // Toggle visibility: if same mode clicked, hide bitmap and show scree plot
   if ( selected_svd_mode == mode_index )
   {
      // Hide the bitmap and show the scree plot
      if ( svd_stacked_layout && svd_mode_widget_all)
      {
         svd_stacked_layout->setCurrentWidget( svd_mode_widget_all );
      }
      selected_svd_mode = -1;
   }
   else
   {
      // Generate and show the bitmap for the selected mode
      if ( cached_svd_results.valid && mode_index < cached_svd_results.modes.size() )
      {
         const auto& mode = cached_svd_results.modes[mode_index];
         const int nScans = cached_resids_matrix.size();
         const int nPositions = cached_resids_matrix.isEmpty() ? 0 : cached_resids_matrix[0].size();

         // Reconstruct 2D mode pattern: outer product of spatial and temporal
         QVector<QVector<double>> mode_reconstruction( nScans );
         for ( int t = 0; t < nScans; t++ )
         {
            mode_reconstruction[t].resize( nPositions );
            for ( int s = 0; s < nPositions; s++ )
            {
               mode_reconstruction[t][s] = mode.temporal_vector[t] * mode.spatial_vector[s];
            }
         }

         // Draw the bitmap to the shared label
         draw_mode_bitmap( mode_reconstruction, lb_svd_mode_bitmap );
         // calculate remaining residuals
         QVector<QVector<double>> residuals( nScans );
         for ( int t = 0; t < nScans; t++ )
         {
            residuals[t].resize( nPositions );
            for ( int s = 0; s < nPositions; s++ )
            {
               residuals[t][s] = cached_resids_matrix[t][s] - mode_reconstruction[t][s];
            }
         }
         // draw the bitmap
         draw_mode_bitmap( residuals, lb_svd_mode_bitmap_remaining );
         // Update text
         lb_svd_mode_bitmap_label->setText( QString( "Mode %1" ).arg( mode_index + 1 ) );

         // Hide scree plot and show bitmap
         if ( svd_stacked_layout && svd_mode_widget_one )
         {
            svd_stacked_layout->setCurrentWidget( svd_mode_widget_one );
         }
         selected_svd_mode = mode_index;
      }
   }
}

void US_ResidsBitmap::toggle_dmd_bitmap( int mode_index )
{
   if ( mode_index < 0 || !cached_dmd_results.valid || mode_index >= cached_dmd_results.modes.size() )
   {
      return;
   }

   // Toggle visibility: if same mode clicked, hide bitmap and show eigenvalue plot
   if ( selected_dmd_mode == mode_index )
   {
      if ( dmd_stacked_layout && dmd_eigenvalue_widget )
      {
         dmd_stacked_layout->setCurrentWidget( dmd_eigenvalue_widget );
      }
      selected_dmd_mode = -1;
   }
   else
   {
      // Generate and show the bitmap for the selected mode
      if ( cached_dmd_results.valid && mode_index < cached_dmd_results.modes.size() )
      {
         const auto& mode = cached_dmd_results.modes[mode_index];
         const int nScans = cached_resids_matrix.size();
         const int nPositions = cached_resids_matrix.isEmpty() ? 0 : cached_resids_matrix[0].size();


         // Draw the bitmap to the shared label
         draw_mode_bitmap( mode.reconstruction, lb_dmd_mode_bitmap );

         // Calculate the remaining residuals by subtracting the mode_reconstruction
         QVector<QVector<double>> residuals( nScans );
         for ( int t = 0; t < nScans; t++ )
         {
            residuals[t].resize( nPositions );
            for ( int s = 0; s < nPositions; s++ )
            {
               residuals[t][s] = cached_resids_matrix[t][s] - mode.reconstruction[t][s];
            }
         }
         draw_mode_bitmap( residuals, lb_dmd_mode_bitmap_remaining );
         lb_dmd_mode_bitmap_label->setText( QString( "Mode %1 Residuals\n%2" ).arg( mode_index + 1 ).arg( mode.description ) );

         // Hide eigenvalue plot and show bitmap
         if ( dmd_stacked_layout && dmd_bitmap_container )
         {
            dmd_stacked_layout->setCurrentWidget( dmd_bitmap_container );
         }
         selected_dmd_mode = mode_index;
      }
   }
}

int US_ResidsBitmap::get_clicked_svd_mode( const QPoint& pos ) const
{
   // Convert pixel position to data coordinates using the plot's scale maps
   const QwtScaleMap x_map = plot_scree->canvasMap( QwtPlot::xBottom );

   // Convert pixel x to data x
   const double data_x = x_map.invTransform( pos.x() );

   // Check if click is near any mode bar (at x = 1, 2, 3, ...)
   // Use a tolerance of 0.5 around each bar position
   const int n_modes = cached_svd_results.valid ? cached_svd_results.modes.size() : 0;
   for ( int i = 0; i < n_modes; i++ )
   {
      const double bar_x = i + 1; // Bars are at x = 1, 2, 3, ...
      if ( std::abs( data_x - bar_x ) < 0.5 )
      {
         return i;
      }
   }

   return -1; // No mode clicked
}

int US_ResidsBitmap::get_clicked_dmd_mode( const QPoint& pos ) const
{
   // Convert pixel position to data coordinates using the plot's scale maps
   const QwtScaleMap x_map = plot_dmd_eigenvalues->canvasMap( QwtPlot::xBottom );
   const QwtScaleMap y_map = plot_dmd_eigenvalues->canvasMap( QwtPlot::yLeft );

   // Convert pixel coordinates to data coordinates
   const double data_x = x_map.invTransform( pos.x() );
   const double data_y = y_map.invTransform( pos.y() );

   // Use cached DMD results
   if ( !cached_dmd_results.valid || cached_dmd_results.modes.isEmpty() )
   {
      return -1;
   }

   // Check proximity to each mode
   const double tolerance = 0.15; // Tolerance in data units
   for ( int i = 0; i < cached_dmd_results.modes.size(); i++ )
   {
      const auto& mode = cached_dmd_results.modes[i];

      // Convert from continuous-time (growth_rate, frequency) to discrete eigenvalue
      const double mu_real = mode.growth_rate;
      const double mu_imag = 2.0 * M_PI * mode.frequency;

      const std::complex<double> mu( mu_real, mu_imag );
      const std::complex<double> lambda = std::exp( mu );

      const double real_part = lambda.real();
      const double imag_part = lambda.imag();

      // Calculate distance to this eigenvalue
      const double dist = std::sqrt( std::pow( data_x - real_part, 2 ) + std::pow( data_y - imag_part, 2 ) );
      if ( dist < tolerance )
      {
         return i;
      }
   }

   return -1; // No mode clicked
}
