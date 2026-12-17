//! \file test_us_buffer_gui.cpp
// The New Buffer panel's database read, with a connection supplied through
// the session's provider so no server is involved.

#include "us3_gui_test_main.h"

#include <QLabel>
#include <QSet>
#include <QSharedPointer>
#include <QStringList>
#include <memory>
#include <utility>

#include "us_buffer.h"
#include "us_buffer_gui.h"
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
};

US3_GUI_TEST_MAIN( US_BufferGuiTest )
#include "test_us_buffer_gui.moc"
