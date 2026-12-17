//! \file test_us_buffer_gui.cpp
// The New Buffer panel's database read, with a connection supplied through
// the session's provider so no server is involved.

#include "us3_gui_test_main.h"

#include <QDialog>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSet>
#include <QSharedPointer>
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
};

US3_GUI_TEST_MAIN( US_BufferGuiTest )
#include "test_us_buffer_gui.moc"
