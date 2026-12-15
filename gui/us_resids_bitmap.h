//! \file us_resids_bitmap.h
#ifndef US_RESIDS_BITMAP_H
#define US_RESIDS_BITMAP_H

#include <QCheckBox>
#include <QTabWidget>
#include <QTableWidget>
#include "us_dataIO.h"
#include "us_extern.h"
#include "us_help.h"
#include "us_plot.h"
#include "us_stats_engine.h"
#include "us_widgets_dialog.h"

//! \brief A class to provide a window with a residuals bitmap

class US_GUI_EXTERN US_ResidsBitmap : public US_WidgetsDialog
{
   Q_OBJECT

   public:
      //! Constructor
      //! \param resids  A reference to a vector of scans,points residual values
      //! \param wparent Pointer to parent widget
      US_ResidsBitmap( QVector< QVector< double > >&, QWidget* = 0 );

      //! Re-plot new residuals matrix to existing bitmap
      //! \param resids  A reference to a vector of scans,points residual values
      void replot( QVector< QVector< double > >& );
      void save_all( const QString& filename, bool surpress_dialog = false );

   protected:
      bool eventFilter( QObject* obj, QEvent* event ) override;
      QString build_diagnostic_text( bool full_text = true ) const;
      void resizeEvent( QResizeEvent* event ) override;

   private slots:
      void          copy_metrics_to_clipboard() const;

   private:
      // General tab plots
      void          draw_histogram( QVector< QVector< double > >& );
      void          draw_spatial_profile( const US_StatsEngine::SpatialMetrics& spatial );
      void          draw_temporal_trend( const US_StatsEngine::TemporalMetrics& temporal );
      void          draw_fft_spectrum( const US_StatsEngine::TemporalMetrics& temporal );
      void          update_status_bar( const US_StatsEngine::GlobalMetrics& global, const US_StatsEngine::TemporalMetrics& temporal ) const;
      void          update_bitmap_scaling() const;

      // Advanced diagnostic plots
      void          draw_qq_plot( const QVector< double >& residuals_flat );
      void          draw_resid_vs_predicted( const QVector< double >& residuals_flat, const QVector< double >& predicted );
      void          draw_split_half_table( const QVector< QVector< double > >& resids_matrix ) const;
      void          draw_correlation_matrix( const QVector< QVector< double > >& resids_matrix );

      // SVD tab plots
      void          draw_scree_plot( const US_StatsEngine::SVDResults& svd );
      void          draw_svd_mode( const US_StatsEngine::SVDMode& mode, QwtPlot* spatial_plot, QwtPlot* temporal_plot,
                                    int nScans, int nPositions );

      // DMD tab plots
      void          draw_dmd_mode( const US_StatsEngine::DMDMode& mode, int mode_index,
                                   QwtPlot* spatial_plot, QwtPlot* temporal_plot,
                                   int nScans, int nPositions );
      void          draw_dmd_eigenvalue_plot( const US_StatsEngine::DMDResults& dmd );

      // Helper for drawing 2D residual bitmaps
      void          draw_mode_bitmap( const QVector< QVector< double > >& mode_reconstruction, QLabel* bitmap_label );

      // Helper functions
      void          calculate_predicted_values( const QVector< QVector< double > >& resids );

      // General tab widgets
      QLabel*       lb_bitmap;
      QLabel*       lb_status;
      QwtPlot*      plot_histogram;
      QwtPlot*      plot_spatial;
      QwtPlot*      plot_temporal;
      QwtPlot*      plot_fft;

      // Advanced diagnostic tabs
      QTabWidget*   tab_widget;
      QwtPlot*      plot_qq;
      QwtPlot*      plot_resid_vs_pred;
      QTableWidget* table_split_half;
      QwtPlot*      plot_corr_matrix;

      // Advanced tab layout management
      QWidget*      advanced_tab;
      QGridLayout*  advanced_grid_layout;
      QWidget*      qq_widget;
      QWidget*      rvp_widget;
      QWidget*      split_widget;
      QWidget*      corr_widget;
      QWidget*      expanded_widget;
      bool          is_expanded;

      // SVD tab widgets
      QWidget*      svd_tab;
      QGridLayout* svd_grid;
      QwtPlot*      plot_scree;
      US_Plot*      uplot_scree;
      QLabel*       lb_svd_mode_bitmap;  // Shared bitmap shown in place of scree plot
      QwtPlot*      plot_svd_spatial_1;
      QwtPlot*      plot_svd_temporal_1;
      QwtPlot*      plot_svd_spatial_2;
      QwtPlot*      plot_svd_temporal_2;
      QwtPlot*      plot_svd_spatial_3;
      QwtPlot*      plot_svd_temporal_3;
      QStackedLayout* svd_stacked_layout;
      QWidget*      svd_mode_widget_all;
      QWidget*      svd_mode_widget_one;
      QVBoxLayout*  svd_mode_widget_one_layout;
      QVBoxLayout*  svd_mode_widget_all_layout;
      QLabel*       lb_svd_mode_bitmap_label;
      QLabel*       lb_svd_mode_bitmap_remaining;

      // DMD tab widgets
      QWidget*      dmd_tab;
      US_Plot*      uplot_dmd_eigenvalues;
      QwtPlot*      plot_dmd_eigenvalues;
      QLabel*       lb_dmd_mode_bitmap;  // Shared bitmap shown in place of eigenvalue plot
      QLabel*       lb_dmd_mode_bitmap_label;
      QLabel*       lb_dmd_mode_bitmap_remaining;
      QwtPlot*      plot_dmd_spatial_1;
      QwtPlot*      plot_dmd_temporal_1;
      QwtPlot*      plot_dmd_spatial_2;
      QwtPlot*      plot_dmd_temporal_2;
      QwtPlot*      plot_dmd_spatial_3;
      QwtPlot*      plot_dmd_temporal_3;
      QLabel*       lb_dmd_mode_1_info;
      QLabel*       lb_dmd_mode_2_info;
      QLabel*       lb_dmd_mode_3_info;
      QVBoxLayout*  dmd_layout;
      QStackedLayout* dmd_stacked_layout;
      QWidget*      dmd_eigenvalue_widget;
      QWidget* dmd_bitmap_container;

      // Cached data for responsive bitmap
      QImage        cached_bitmap_image;

      // Cached data for advanced diagnostics
      QVector< QVector< double > > cached_resids_matrix;
      QVector< double > cached_predicted_values;

      // Cached metrics for toggling FFT display
      US_StatsEngine::TemporalMetrics cached_temporal_metrics;
      US_StatsEngine::GlobalMetrics   cached_global_metrics;

      // Cached SVD/DMD results for mode bitmap display
      US_StatsEngine::SVDResults cached_svd_results;
      US_StatsEngine::DMDResults cached_dmd_results;

      // Methods for plot expansion
      void toggle_plot_expansion( QWidget* clicked_widget );

      // SVD/DMD mode selection tracking (-1 = none selected)
      int           selected_svd_mode;
      int           selected_dmd_mode;

      // Methods for toggling SVD/DMD bitmap visibility
      void          toggle_svd_bitmap( int mode_index );
      void          toggle_dmd_bitmap( int mode_index );
      int           get_clicked_svd_mode( const QPoint& pos ) const;
      int           get_clicked_dmd_mode( const QPoint& pos ) const;
};
#endif
