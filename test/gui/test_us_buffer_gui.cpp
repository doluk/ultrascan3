//! \file test_us_buffer_gui.cpp
// The New Buffer panel's database read, with a connection supplied through
// the session's provider so no server is involved.

#include "us3_gui_test_main.h"

#include <QCheckBox>
#include <QDialog>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QSet>
#include <QSharedPointer>
#include <QSlider>
#include <QStringList>
#include <memory>
#include <utility>

#include "us_buffer.h"
#include "us_buffer_gui.h"
#include "us_constants.h"
#include "us_cosed_dialog.h"
#include "us_db2.h"
#include "us_math_bf.h"
#include "us_notify.h"
#include "us_session.h"

namespace
{
class MemoryStore : public US_Session::Store
{
   public:
      QString load() const override
      {
         return value;
      }
      void save( const QString& password ) override
      {
         value = password;
      }

      QString value;
};

#ifndef NO_DB
// A connection whose server accepted the account but whose login refused the
// saved person, as US_DB2::connect() leaves it: open, with the refusal as its
// last error. A query replaces that error, as on a real connection.
class RefusedLogin : public US_DB2
{
   public:
      using US_DB2::query;

      void query( const QStringList& ) override
      {
         error = "the component query was refused";
      }
      bool next() override
      {
         return false;
      }
      bool isConnected() override
      {
         return true;
      }
      int lastErrno() override
      {
         return US_DB2::NOTPERMITTED;
      }
      QString lastError() override
      {
         return error;
      }

      QString error = "the saved person's login was refused";
};

class HandingProvider : public IUS_DBProvider
{
   public:
      explicit HandingProvider( IUS_DB2* db ) : db( db )
      {
      }

      std::unique_ptr<IUS_DB2> open() override
      {
         return std::unique_ptr<IUS_DB2>( std::exchange( db, nullptr ) );
      }

      IUS_DB2* db;
};
#endif

US_CosedComponent component( const QString& name, double conc, bool overlaying )
{
   US_CosedComponent cc;
   cc.name       = name;
   cc.conc       = conc;
   cc.overlaying = overlaying;
   return cc;
}

// The line edit in the same grid row as the label containing the given text,
// or nullptr if the dialog has no such label or the row has no line edit
QLineEdit* lineEditForLabel( QDialog& dlg, const QString& requiredSubstr )
{
   auto* grid = qobject_cast<QGridLayout*>( dlg.layout() );
   if ( grid == nullptr )
   {
      return nullptr;
   }

   int targetRow = -1;
   int row       = 0;
   int col       = 0;
   int rowSpan   = 0;
   int colSpan   = 0;
   for ( int ii = 0; ii < grid->count(); ++ii )
   {
      const auto* label = qobject_cast<QLabel*>( grid->itemAt( ii )->widget() );
      if ( label != nullptr && label->text().contains( requiredSubstr ) )
      {
         grid->getItemPosition( ii, &targetRow, &col, &rowSpan, &colSpan );
         break;
      }
   }

   for ( int ii = 0; ii < grid->count(); ++ii )
   {
      auto* edit = qobject_cast<QLineEdit*>( grid->itemAt( ii )->widget() );
      grid->getItemPosition( ii, &row, &col, &rowSpan, &colSpan );
      if ( edit != nullptr && row == targetRow )
      {
         return edit;
      }
   }
   return nullptr;
}

QList<QWidget*> tabOrderWidgets( QWidget& root )
{
   QList<QWidget*> widgets;
   QSet<QWidget*>  seen;
   QWidget*        cur = &root;
   while ( cur != nullptr )
   {
      if ( seen.contains( cur ) )
      {
         break;
      }
      seen.insert( cur );
      if ( cur != &root && cur->isVisibleTo( &root ) && ( cur->focusPolicy() & Qt::TabFocus ) != 0 )
      {
         widgets << cur;
      }
      cur = cur->nextInFocusChain();
   }
   return widgets;
}

QString describeWidget( const QWidget* widget )
{
   if ( widget == nullptr )
   {
      return "<null>";
   }
   if ( !widget->accessibleName().isEmpty() )
   {
      return widget->accessibleName();
   }
   if ( const auto* button = qobject_cast<const QAbstractButton*>( widget ) )
   {
      if ( !button->text().isEmpty() )
      {
         return button->text();
      }
   }
   return QString::fromLatin1( widget->metaObject()->className() );
}

QStringList describeWidgets( const QList<QWidget*>& widgets )
{
   QStringList names;
   names.reserve( widgets.size() );
   for ( const QWidget* widget : widgets )
   {
      names << describeWidget( widget );
   }
   return names;
}

template <typename ButtonT> ButtonT* visibleButtonWithText( QWidget& root, const QString& text )
{
   for ( ButtonT* button : root.findChildren<ButtonT*>() )
   {
      if ( button->isVisibleTo( &root ) && button->text() == text )
      {
         return button;
      }
   }
   return nullptr;
}

template <typename WidgetT> WidgetT* visibleChild( QWidget& root )
{
   for ( WidgetT* child : root.findChildren<WidgetT*>() )
   {
      if ( child->isVisibleTo( &root ) )
      {
         return child;
      }
   }
   return nullptr;
}

template <typename WidgetT> WidgetT* visibleChildByAccessibleName( QWidget& root, const QString& name )
{
   for ( WidgetT* child : root.findChildren<WidgetT*>() )
   {
      if ( child->isVisibleTo( &root ) && child->accessibleName() == name )
      {
         return child;
      }
   }
   return nullptr;
}

template <typename WidgetT> WidgetT* visibleGridWidgetAt( QWidget& root, int row, int col )
{
   auto* grid = qobject_cast<QGridLayout*>( root.layout() );
   if ( grid == nullptr )
   {
      return nullptr;
   }
   QLayoutItem* item = grid->itemAtPosition( row, col );
   return item != nullptr ? qobject_cast<WidgetT*>( item->widget() ) : nullptr;
}

class RecordingNotifier : public US_Notifier
{
   public:
      void notify( Kind, QWidget*, const QString& title, const QString& text ) override
      {
         messages << title + ": " + text;
      }

      QStringList messages;
};
} // namespace

class US_BufferGuiTest : public QObject
{
      Q_OBJECT

   private slots:
#ifndef NO_DB
      void aRefusedLoginIsReportedWithoutQueryingComponents()
      {
         US_SessionOverride session( QSharedPointer<MemoryStore>( new MemoryStore ) );
         US_Session::instance().setProvider( QSharedPointer<HandingProvider>( new HandingProvider( new RefusedLogin ) ) );
         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );

         int             investigator = 1;
         int             from_db      = 1;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         panel.init_buffer();

         US_Notify::setNotifierForTests( {} );
         US_Session::instance().setProvider( {} );

         QCOMPARE( notifier->messages.size(), 1 );
         QVERIFY2( notifier->messages.first().contains( "the saved person's login was refused" ),
                   qPrintable( notifier->messages.first() ) );
      }

      // Synchronizing components reports the refused login, not the
      // component query's error
      void aRefusedLoginStopsComponentSynchronization()
      {
         US_SessionOverride session( QSharedPointer<MemoryStore>( new MemoryStore ) );
         US_Session::instance().setProvider( QSharedPointer<HandingProvider>( new HandingProvider( new RefusedLogin ) ) );

         int                  investigator = 1;
         int                  from_db      = 1;
         US_BufferGuiSettings panel( &investigator, &from_db );
         QVERIFY( QMetaObject::invokeMethod( &panel, "synch_components" ) );

         US_Session::instance().setProvider( {} );

         QStringList statuses;
         for ( const QLineEdit* line : panel.findChildren<QLineEdit*>() )
         {
            if ( line->text().startsWith( "Not synchronized" ) )
            {
               statuses << line->text();
            }
         }
         QCOMPARE( statuses.size(), 1 );
         QVERIFY2( statuses.first().contains( "the saved person's login was refused" ), qPrintable( statuses.first() ) );
      }
#endif

      // Components at equal concentration in both layers are part of the base
      //  solution the dialog describes
      void baseBufferRequesterIncludesEqualConcentrationComponents()
      {
         const QList<US_CosedComponent>   comps{ component( "D2O buffer", 1.0, false ),
                                               component( "NaCl", 0.15, false ),
                                               component( "NaCl", 0.15, true ) };

         QMap<QString, US_CosedComponent> upper_cosed;
         QMap<QString, US_CosedComponent> lower_cosed;
         QMap<QString, US_CosedComponent> equal_cosed;
         US_Math_BF::split_cosed_layers( comps, upper_cosed, lower_cosed, equal_cosed );

         QMap<QString, US_CosedComponent> base = equal_cosed;
         for ( const US_CosedComponent& cc : lower_cosed )
         {
            if ( cc.concentration_offset == 0.0 && cc.s_coeff == 0.0 && cc.d_coeff == 0.0 )
            {
               base[cc.name] = cc;
            }
         }

         double                 density   = 0.0;
         double                 viscosity = 0.0;
         US_BaseBufferRequester dialog( base, &density, &viscosity );

         bool                   described = false;
         for ( const QLabel* label : dialog.findChildren<QLabel*>() )
         {
            described = described || ( label->text().contains( "D2O buffer" ) && label->text().contains( "NaCl (150.000 mM)" ) );
         }
         QVERIFY( described );
      }

      void finalizeCosedComponentsPreservesLowerDiffusingAndZeroesBase()
      {
         QList<US_CosedComponent> comps{ component( "D2O", 1.0, false ),
                                         component( "NaCl", 0.15, false ),
                                         component( "NaCl", 0.15, true ),
                                         component( "H2O", 1.0, true ),
                                         component( "Sucrose", 0.5, false ) };
         // Stale values that base components must lose
         for ( int ii = 0; ii < 3; ii++ )
         {
            comps[ii].d_coeff       = 1.0e-5;
            comps[ii].dens_coeff[2] = 0.07;
         }

         QMap<QString, US_CosedComponent> upper_cosed;
         upper_cosed["H2O"] = component( "H2O", 1.0, true );

         US_CosedComponent sucrose = component( "Sucrose", 0.5, false );
         sucrose.d_coeff           = 4.5e-6;
         sucrose.dens_coeff[2]     = 0.13;
         sucrose.visc_coeff[2]     = 0.25;

         QMap<QString, US_CosedComponent> lower_cosed;
         lower_cosed["D2O"]     = comps.at( 0 );
         lower_cosed["Sucrose"] = sucrose;

         QMap<QString, US_CosedComponent> base;
         base["D2O"]  = component( "D2O", 1.0, false );
         base["NaCl"] = component( "NaCl", 0.15, false );

         US_BufferGuiNew::finalize_cosed_components( comps, upper_cosed, lower_cosed, base, 1.11, 1.25 );

         QSet<QString> guids;
         for ( const US_CosedComponent& cc : comps )
         {
            QVERIFY( !cc.GUID.isEmpty() );
            guids << cc.GUID;
            QCOMPARE( cc.dens_coeff[0], 1.11 );
            QCOMPARE( cc.visc_coeff[0], 1.25 );
         }
         QCOMPARE( guids.size(), comps.size() );

         QCOMPARE( comps.at( 4 ).d_coeff, 4.5e-6 );
         QCOMPARE( comps.at( 4 ).dens_coeff[2], 0.13 );
         QCOMPARE( comps.at( 4 ).visc_coeff[2], 0.25 );

         for ( int ii = 0; ii < 3; ii++ ) // D2O and both NaCl entries
         {
            QCOMPARE( comps.at( ii ).d_coeff, 0.0 );
            QCOMPARE( comps.at( ii ).dens_coeff[2], 0.0 );
         }
      }

      // Every value the cosedimenting dialogs ask for is labeled with its unit,
      //  and accepting stores it in the units the component holds
      void cosedDialogsLabelAllFieldUnitsAndRoundTripValues()
      {
         const auto hasLabel = []( const QDialog& dlg, const QString& substr )
         {
            for ( const QLabel* label : dlg.findChildren<QLabel*>() )
            {
               if ( label->text().contains( substr ) )
               {
                  return true;
               }
            }
            return false;
         };

         // Base buffer: density and viscosity of the solution as a whole
         QMap<QString, US_CosedComponent> base;
         base["D2O"] = component( "D2O", 1.0, false );

         double                 density   = 0.0;
         double                 viscosity = 0.0;
         US_BaseBufferRequester baseDialog( base, &density, &viscosity );
         QVERIFY( hasLabel( baseDialog, "D2O (1000.000 mM)" ) );

         QLineEdit* leDens = lineEditForLabel( baseDialog, "Density (20" + DEGC + ", g/cm<sup>3</sup>):" );
         QLineEdit* leVisc = lineEditForLabel( baseDialog, "Viscosity (20" + DEGC + ", cP):" );
         QVERIFY( leDens != nullptr );
         QVERIFY( leVisc != nullptr );
         leDens->setText( "1.105" );
         leVisc->setText( "1.245" );

         QVERIFY( QMetaObject::invokeMethod( &baseDialog, "accept", Qt::DirectConnection ) );
         QCOMPARE( density, 1.105 );
         QCOMPARE( viscosity, 1.245 );

         // Cosedimenting component: transport values and concentration series
         QList<US_CosedComponent> excess{ component( "H2O", 1.0, false ) };
         US_CosedComponent        comp = component( "H2O", 1.0, true );
         comp.s_coeff                  = 2.5e-13;
         comp.d_coeff                  = 1.8e-5;
         comp.vbar                     = 0.73;
         US_CosedComponentRequester cosedDialog( base, excess, &comp );

         QVERIFY( hasLabel( cosedDialog, "Density Coefficients (20" + DEGC + ", c in M, unscaled)" ) );
         QVERIFY( hasLabel( cosedDialog, "Viscosity Coefficients (20" + DEGC + ", c in M, unscaled)" ) );

         QLineEdit* leS    = lineEditForLabel( cosedDialog, "Sedimentation coefficient (20" + DEGC + ", S):" );
         QLineEdit* leD    = lineEditForLabel( cosedDialog, "Diffusion Coefficient (20" + DEGC + ", cm<sup>2</sup>/s):" );
         QLineEdit* leVbar = lineEditForLabel( cosedDialog, "Vbar (20" + DEGC + ", cm<sup>3</sup>/g):" );
         QLineEdit* leD1   = lineEditForLabel( cosedDialog, "Density coeff. 1 for sqrt(c) (g/(cm<sup>3</sup>*M<sup>1/2</sup>)):" );
         QLineEdit* leD2   = lineEditForLabel( cosedDialog, "Density coeff. 2 for c (g/(cm<sup>3</sup>*M)):" );
         QLineEdit* leD3 =
            lineEditForLabel( cosedDialog, "Density coeff. 3 for c<sup>2</sup> (g/(cm<sup>3</sup>*M<sup>2</sup>)):" );
         QLineEdit* leD4 =
            lineEditForLabel( cosedDialog, "Density coeff. 4 for c<sup>3</sup> (g/(cm<sup>3</sup>*M<sup>3</sup>)):" );
         QLineEdit* leD5 =
            lineEditForLabel( cosedDialog, "Density coeff. 5 for c<sup>4</sup> (g/(cm<sup>3</sup>*M<sup>4</sup>)):" );
         QLineEdit* leV1 = lineEditForLabel( cosedDialog, "Viscosity coeff. 1 for sqrt(c) (cP/M<sup>1/2</sup>):" );
         QLineEdit* leV2 = lineEditForLabel( cosedDialog, "Viscosity coeff. 2 for c (cP/M):" );
         QLineEdit* leV3 = lineEditForLabel( cosedDialog, "Viscosity coeff. 3 for c<sup>2</sup> (cP/M<sup>2</sup>):" );
         QLineEdit* leV4 = lineEditForLabel( cosedDialog, "Viscosity coeff. 4 for c<sup>3</sup> (cP/M<sup>3</sup>):" );
         QLineEdit* leV5 = lineEditForLabel( cosedDialog, "Viscosity coeff. 5 for c<sup>4</sup> (cP/M<sup>4</sup>):" );
         QVERIFY( leS != nullptr );
         QVERIFY( leD != nullptr );
         QVERIFY( leVbar != nullptr );
         QVERIFY( leD1 != nullptr );
         QVERIFY( leD2 != nullptr );
         QVERIFY( leD3 != nullptr );
         QVERIFY( leD4 != nullptr );
         QVERIFY( leD5 != nullptr );
         QVERIFY( leV1 != nullptr );
         QVERIFY( leV2 != nullptr );
         QVERIFY( leV3 != nullptr );
         QVERIFY( leV4 != nullptr );
         QVERIFY( leV5 != nullptr );

         // The known values are shown in the labeled units
         QCOMPARE( leS->text().toDouble(), 2.5 );
         QCOMPARE( leD->text().toDouble(), 1.8e-5 );
         QCOMPARE( leVbar->text().toDouble(), 0.73 );

         leS->setText( "3.2" );
         leD->setText( "4.5e-6" );
         leVbar->setText( "0.61" );
         leD1->setText( "0.011" );
         leD2->setText( "0.012" );
         leD3->setText( "0.013" );
         leD4->setText( "0.014" );
         leD5->setText( "0.015" );
         leV1->setText( "0.021" );
         leV2->setText( "0.022" );
         leV3->setText( "0.023" );
         leV4->setText( "0.024" );
         leV5->setText( "0.025" );

         QVERIFY( QMetaObject::invokeMethod( &cosedDialog, "accept", Qt::DirectConnection ) );
         // Compared in S: QCOMPARE takes any two values below 1e-12 as equal
         QCOMPARE( comp.s_coeff * 1.0e13, 3.2 );
         QCOMPARE( comp.d_coeff, 4.5e-6 );
         QCOMPARE( comp.vbar, 0.61 );
         QCOMPARE( comp.dens_coeff[1], 0.011 );
         QCOMPARE( comp.dens_coeff[2], 0.012 );
         QCOMPARE( comp.dens_coeff[3], 0.013 );
         QCOMPARE( comp.dens_coeff[4], 0.014 );
         QCOMPARE( comp.dens_coeff[5], 0.015 );
         QCOMPARE( comp.visc_coeff[1], 0.021 );
         QCOMPARE( comp.visc_coeff[2], 0.022 );
         QCOMPARE( comp.visc_coeff[3], 0.023 );
         QCOMPARE( comp.visc_coeff[4], 0.024 );
         QCOMPARE( comp.visc_coeff[5], 0.025 );

         // Lower-layer component: transport values only
         QList<US_CosedComponent>        lowerExcess{ component( "D2O", 1.0, false ) };
         US_CosedComponent               lowerComp = component( "Sucrose", 0.5, false );
         US_LowerCosedComponentRequester lowerDialog( lowerExcess, &lowerComp );
         QVERIFY( hasLabel( lowerDialog, "D2O (1000.000 mM)" ) );

         QLineEdit* leLowerS    = lineEditForLabel( lowerDialog, "Sedimentation coefficient (20" + DEGC + ", S):" );
         QLineEdit* leLowerD    = lineEditForLabel( lowerDialog, "Diffusion Coefficient (20" + DEGC + ", cm<sup>2</sup>/s):" );
         QLineEdit* leLowerVbar = lineEditForLabel( lowerDialog, "Vbar (20" + DEGC + ", cm<sup>3</sup>/g):" );
         QVERIFY( leLowerS != nullptr );
         QVERIFY( leLowerD != nullptr );
         QVERIFY( leLowerVbar != nullptr );
         leLowerS->setText( "1.5" );
         leLowerD->setText( "5.2e-6" );
         leLowerVbar->setText( "0.615" );

         QVERIFY( QMetaObject::invokeMethod( &lowerDialog, "accept", Qt::DirectConnection ) );
         QCOMPARE( lowerComp.s_coeff * 1.0e13, 1.5 );
         QCOMPARE( lowerComp.d_coeff, 5.2e-6 );
         QCOMPARE( lowerComp.vbar, 0.615 );
      }

      void cosedDialogsFollowVisualTabOrder()
      {
         const auto assertTabOrder = []( QWidget& dlg, const QList<QWidget*>& expected )
         {
            const QList<QWidget*> actual = tabOrderWidgets( dlg );
            for ( QWidget* w : expected )
            {
               QVERIFY( w != nullptr );
            }
            const QString msg = QString( "actual=[%1] expected=[%2]" )
                                   .arg( describeWidgets( actual ).join( ", " ), describeWidgets( expected ).join( ", " ) );
            QVERIFY2( actual == expected, qPrintable( msg ) );
         };

         QMap<QString, US_CosedComponent> base;
         base["D2O"]                 = component( "D2O", 1.0, false );
         double                 dens = 0.0;
         double                 visc = 0.0;
         US_BaseBufferRequester baseDialog( base, &dens, &visc );
         assertTabOrder( baseDialog,
                         { lineEditForLabel( baseDialog, "Density (20" + DEGC + ", g/cm<sup>3</sup>):" ),
                           lineEditForLabel( baseDialog, "Viscosity (20" + DEGC + ", cP):" ),
                           visibleButtonWithText<QPushButton>( baseDialog, "Cancel" ),
                           visibleButtonWithText<QPushButton>( baseDialog, "Accept" ) } );

         QList<US_CosedComponent>   excess{ component( "H2O", 1.0, false ) };
         US_CosedComponent          comp = component( "H2O", 1.0, true );
         US_CosedComponentRequester cosedDialog( base, excess, &comp );
         assertTabOrder(
            cosedDialog,
            { lineEditForLabel( cosedDialog, "Sedimentation coefficient (20" + DEGC + ", S):" ),
              lineEditForLabel( cosedDialog, "Diffusion Coefficient (20" + DEGC + ", cm<sup>2</sup>/s):" ),
              lineEditForLabel( cosedDialog, "Vbar (20" + DEGC + ", cm<sup>3</sup>/g):" ),
              lineEditForLabel( cosedDialog, "Density coeff. 1 for sqrt(c) (g/(cm<sup>3</sup>*M<sup>1/2</sup>)):" ),
              lineEditForLabel( cosedDialog, "Density coeff. 2 for c (g/(cm<sup>3</sup>*M)):" ),
              lineEditForLabel( cosedDialog, "Density coeff. 3 for c<sup>2</sup> (g/(cm<sup>3</sup>*M<sup>2</sup>)):" ),
              lineEditForLabel( cosedDialog, "Density coeff. 4 for c<sup>3</sup> (g/(cm<sup>3</sup>*M<sup>3</sup>)):" ),
              lineEditForLabel( cosedDialog, "Density coeff. 5 for c<sup>4</sup> (g/(cm<sup>3</sup>*M<sup>4</sup>)):" ),
              lineEditForLabel( cosedDialog, "Viscosity coeff. 1 for sqrt(c) (cP/M<sup>1/2</sup>):" ),
              lineEditForLabel( cosedDialog, "Viscosity coeff. 2 for c (cP/M):" ),
              lineEditForLabel( cosedDialog, "Viscosity coeff. 3 for c<sup>2</sup> (cP/M<sup>2</sup>):" ),
              lineEditForLabel( cosedDialog, "Viscosity coeff. 4 for c<sup>3</sup> (cP/M<sup>3</sup>):" ),
              lineEditForLabel( cosedDialog, "Viscosity coeff. 5 for c<sup>4</sup> (cP/M<sup>4</sup>):" ),
              visibleButtonWithText<QPushButton>( cosedDialog, "Cancel" ),
              visibleButtonWithText<QPushButton>( cosedDialog, "Accept" ) } );

         US_CosedComponent               lowerComp = component( "Sucrose", 0.5, false );
         US_LowerCosedComponentRequester lowerDialog( excess, &lowerComp );
         assertTabOrder( lowerDialog,
                         { lineEditForLabel( lowerDialog, "Sedimentation coefficient (20" + DEGC + ", S):" ),
                           lineEditForLabel( lowerDialog, "Diffusion Coefficient (20" + DEGC + ", cm<sup>2</sup>/s):" ),
                           lineEditForLabel( lowerDialog, "Vbar (20" + DEGC + ", cm<sup>3</sup>/g):" ),
                           visibleButtonWithText<QPushButton>( lowerDialog, "Cancel" ),
                           visibleButtonWithText<QPushButton>( lowerDialog, "Finish" ) } );
      }

      void bufferGuiPanelsFollowVisualTabOrder()
      {
         const auto assertTabOrder = []( QWidget& panel, const QList<QWidget*>& expected )
         {
            const QList<QWidget*> actual = tabOrderWidgets( panel );
            for ( QWidget* w : expected )
            {
               QVERIFY( w != nullptr );
            }
            const QString msg = QString( "actual=[%1] expected=[%2]" )
                                   .arg( describeWidgets( actual ).join( ", " ), describeWidgets( expected ).join( ", " ) );
            QVERIFY2( actual == expected, qPrintable( msg ) );
         };

         int                inv     = 1;
         int                from_db = 0;
         US_Buffer          buffer;
         US_BufferGuiSelect selectPanel( &inv, &from_db, &buffer );
         assertTabOrder( selectPanel,
                         { visibleChildByAccessibleName<QLineEdit>( selectPanel, "Search" ),
                           visibleChildByAccessibleName<QListWidget>( selectPanel, "Buffers" ),
                           visibleButtonWithText<QPushButton>( selectPanel, "Cancel" ),
                           visibleButtonWithText<QPushButton>( selectPanel, "Accept" ),
                           visibleButtonWithText<QPushButton>( selectPanel, "View Spectrum" ),
                           visibleButtonWithText<QPushButton>( selectPanel, "Delete Buffer" ),
                           visibleButtonWithText<QPushButton>( selectPanel, "Buffer Details" ),
                           visibleButtonWithText<QPushButton>( selectPanel, "Help" ),
                           visibleChildByAccessibleName<QListWidget>( selectPanel, "Buffer Components" ),
                           visibleChildByAccessibleName<QListWidget>( selectPanel, "Cosedimenting Components" ),
                           visibleChild<QSlider>( selectPanel ),
                           visibleButtonWithText<QPushButton>( selectPanel, "Reset Temperature" ),
                           visibleChildByAccessibleName<QLineEdit>( selectPanel, "Density" ),
                           visibleChildByAccessibleName<QLineEdit>( selectPanel, "pH" ),
                           visibleChildByAccessibleName<QLineEdit>( selectPanel, "Viscosity" ),
                           visibleChildByAccessibleName<QLineEdit>( selectPanel, "Compressibility" ) } );

         const auto normalNewOrder = []( US_BufferGuiNew& panel ) -> QList<QWidget*>
         {
            return { visibleGridWidgetAt<QLineEdit>( panel, 1, 1 ),
                     visibleButtonWithText<QCheckBox>( panel, "Switch to cosedimenting buffer dialog" ),
                     visibleButtonWithText<QPushButton>( panel, "Cancel" ),
                     visibleButtonWithText<QPushButton>( panel, "Accept" ),
                     visibleButtonWithText<QCheckBox>( panel, "Manual unadjusted Density and Viscosity" ),
                     visibleButtonWithText<QPushButton>( panel, "Enter Spectrum" ),
                     visibleButtonWithText<QPushButton>( panel, "Help" ),
                     visibleChild<QSlider>( panel ),
                     visibleButtonWithText<QPushButton>( panel, "Reset Temperature" ),
                     visibleGridWidgetAt<QLineEdit>( panel, 6, 2 ),
                     visibleGridWidgetAt<QLineEdit>( panel, 6, 6 ),
                     visibleGridWidgetAt<QLineEdit>( panel, 7, 2 ),
                     visibleGridWidgetAt<QLineEdit>( panel, 7, 6 ),
                     visibleGridWidgetAt<QLineEdit>( panel, 8, 4 ),
                     visibleGridWidgetAt<QListWidget>( panel, 11, 0 ),
                     visibleGridWidgetAt<QListWidget>( panel, 11, 4 ) };
         };

         US_BufferGuiNew newPanel( &inv, &from_db, &buffer );
         assertTabOrder( newPanel, normalNewOrder( newPanel ) );

         QCheckBox* ckToCosed = visibleButtonWithText<QCheckBox>( newPanel, "Switch to cosedimenting buffer dialog" );
         QVERIFY( ckToCosed != nullptr );
         ckToCosed->setChecked( true );
         assertTabOrder( newPanel,
                         { visibleGridWidgetAt<QLineEdit>( newPanel, 1, 1 ),
                           visibleButtonWithText<QPushButton>( newPanel, "Cancel" ),
                           visibleButtonWithText<QPushButton>( newPanel, "Accept" ),
                           visibleButtonWithText<QPushButton>( newPanel, "Help" ),
                           visibleButtonWithText<QPushButton>( newPanel, "Enter Spectrum" ),
                           visibleButtonWithText<QCheckBox>( newPanel, "Switch to normal buffer dialog" ),
                           visibleGridWidgetAt<QLineEdit>( newPanel, 6, 4 ),
                           visibleGridWidgetAt<QLineEdit>( newPanel, 8, 4 ),
                           visibleGridWidgetAt<QPushButton>( newPanel, 10, 6 ),
                           visibleGridWidgetAt<QListWidget>( newPanel, 11, 0 ),
                           visibleGridWidgetAt<QPushButton>( newPanel, 15, 6 ),
                           visibleGridWidgetAt<QListWidget>( newPanel, 16, 0 ) } );

         QCheckBox* ckToNormal = visibleButtonWithText<QCheckBox>( newPanel, "Switch to normal buffer dialog" );
         QVERIFY( ckToNormal != nullptr );
         ckToNormal->setChecked( false );
         assertTabOrder( newPanel, normalNewOrder( newPanel ) );

         US_BufferGuiEdit editPanel( &inv, &from_db, &buffer );
         assertTabOrder( editPanel,
                         { visibleGridWidgetAt<QLineEdit>( editPanel, 1, 1 ),
                           visibleButtonWithText<QPushButton>( editPanel, "Cancel" ),
                           visibleButtonWithText<QPushButton>( editPanel, "Accept" ),
                           visibleGridWidgetAt<QLineEdit>( editPanel, 3, 1 ),
                           visibleButtonWithText<QPushButton>( editPanel, "Manage Spectrum" ),
                           visibleButtonWithText<QPushButton>( editPanel, "Help" ) } );

         US_BufferGuiSettings settingsPanel( &inv, &from_db );
         assertTabOrder( settingsPanel,
                         { visibleButtonWithText<QPushButton>( settingsPanel, "Select Investigator" ),
                           visibleChildByAccessibleName<QLineEdit>( settingsPanel, "Investigator" ),
                           visibleButtonWithText<QRadioButton>( settingsPanel, "Database" ),
                           visibleButtonWithText<QRadioButton>( settingsPanel, "Local Disk" ),
                           visibleButtonWithText<QPushButton>( settingsPanel, "Help" ),
                           visibleButtonWithText<QPushButton>( settingsPanel, "Synchronize buffer components with DB" ),
                           visibleChildByAccessibleName<QLineEdit>( settingsPanel, "Synchronization Status" ) } );

         US_BufferComponent                bcomp;
         QMap<QString, US_BufferComponent> compMap;
         US_BufferComponentRequerster      compRequester( &bcomp, compMap );
         assertTabOrder( compRequester,
                         { visibleChildByAccessibleName<QLineEdit>( compRequester, "Component Name" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Range Low" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Range High" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Unit" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Density Coefficient Independent of c" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Density Coefficient for sqrt(c) x1E3" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Density Coefficient for c x1E2" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Density Coefficient for c^2 x1E3" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Density Coefficient for c^3 x1E4" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Density Coefficient for c^4 x1E6" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Viscosity Coefficient Independent of c" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Viscosity Coefficient for sqrt(c) x1E3" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Viscosity Coefficient for c x1E2" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Viscosity Coefficient for c^2 x1E3" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Viscosity Coefficient for c^3 x1E4" ),
                           visibleChildByAccessibleName<QLineEdit>( compRequester, "Viscosity Coefficient for c^4 x1E6" ),
                           visibleButtonWithText<QCheckBox>( compRequester, "Gradient-Forming" ),
                           visibleButtonWithText<QPushButton>( compRequester, "Cancel" ),
                           visibleButtonWithText<QPushButton>( compRequester, "Accept" ) } );
      }
};

US3_GUI_TEST_MAIN( US_BufferGuiTest )
#include "test_us_buffer_gui.moc"
