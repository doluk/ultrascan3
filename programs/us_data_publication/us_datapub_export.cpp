//! \file us_datapub_export.cpp
#include "us_datapub_export.h"
#include "us_datapub_hash.h"
#include "us_datapub_records.h"
#include <QTimeZone>

#include "us_settings.h"
#include "us_defines.h"
#include "us_util.h"
#include "us_project.h"
#include "us_solution.h"
#include "us_buffer.h"
#include "us_analyte.h"
#include "us_model.h"
#include "us_noise.h"
#include "us_experiment.h"
#include "us_simparms.h"
#include "us_hardware.h"
#include "us_rotor.h"
#include "us_time_state.h"
#include "us_convertio.h"
#include "us_dataIO.h"

namespace
{
   /* When the source made a model or noise record, and where it stands in
      the source's own order: the database ID, or the number of the local
      file (M0000012.xml: 12).  The analysis programs take the latest
      model with noise of an edit as the one whose noise is loaded
      (US_LoadableNoise::count_noise: the highest model ID, the last
      M*.xml file), and a model with none of its own borrows by time
      stamps (US_DataPubCatalog::noiseBefore()); an import writes the
      models and noise of an edit in this order so that a target keeps
      both.  Neither is set where the source does not say. */
   void source_order( US_DataPubEntity& entity, bool fromDb,
                      const QString& lastUpdated, const QString& id,
                      const QString& file )
   {
      QString stamp = US_DataPub::isoUtcStamp( lastUpdated );

      if ( ! stamp.isEmpty() )
         entity.attrs.insert( "sourceLastUpdated", stamp );

      QString index;

      if ( fromDb )
      {
         if ( id.toInt() > 0 )  index = QString::number( id.toInt() );
      }

      else
      {
         static const QRegularExpression numbered(
               "^[MN]([0-9]{7})\\.xml$" );
         QRegularExpressionMatch match =
               numbered.match( QFileInfo( file ).fileName() );

         if ( match.hasMatch() )
            index = QString::number( match.captured( 1 ).toInt() );
      }

      if ( ! index.isEmpty() )
         entity.attrs.insert( "sourceIndex", index );
   }

   // "cell/channel" of a raw-data triple, the key the experiment XML of a
   // run assigns solutions and centerpieces by
   QString channel_key( const US_DataPubCatalog::Raw& raw )
   {
      return raw.triple.section( ".", 0, 0 ) + "/"
           + raw.triple.section( ".", 1, 1 );
   }

   // A list without repeats, in the order first seen
   QStringList unique( const QStringList& items )
   {
      QStringList out;

      for ( int ii = 0; ii < items.size(); ii++ )
         if ( ! items[ ii ].isEmpty()  &&  ! out.contains( items[ ii ] ) )
            out << items[ ii ];

      return out;
   }

   /* A connection that gives, of the rows get_experiment_info_by_runID
      returns, only the row of one experiment ID.

      An investigator can have more than one experiment of a run ID, and
      the procedure returns every one; US_Experiment::readFromDB() takes
      the first.  Through this it reads the experiment it is meant to.
      Everything else goes to the connection as it is.
   */
   class ExperimentRowDb : public IUS_DB2
   {
      public:
         ExperimentRowDb( IUS_DB2* db, int expID )
            : real( db ), exp_id( expID ), filtering( false ) {}

         bool connect( const QString& pw, QString& err ) override
         { return real->connect( pw, err ); }
         bool connect( const QString& host, const QString& dbname,
                       const QString& user, const QString& password,
                       QString& err ) override
         { return real->connect( host, dbname, user, password, err ); }
         bool transactionActive() const override
         { return real->transactionActive(); }
         bool beginTransaction( QString& err ) override
         { return real->beginTransaction( err ); }
         bool commitTransaction( QString& err ) override
         { return real->commitTransaction( err ); }
         bool rollbackTransaction( QString& err ) override
         { return real->rollbackTransaction( err ); }

         void query( const QString& sql ) override
         {
            filtering = false;
            real->query( sql );
         }

         void query( const QStringList& arguments ) override
         {
            filtering = ( exp_id > 0  &&
                          arguments.value( 0 ) ==
                          QString( "get_experiment_info_by_runID" ) );
            real->query( arguments );
         }

         int statusQuery( const QString& sql ) override
         {
            filtering = false;
            return real->statusQuery( sql );
         }

         int statusQuery( const QStringList& arguments ) override
         {
            filtering = false;
            return real->statusQuery( arguments );
         }

         // Column 1 of the procedure's rows is the experiment ID
         bool next() override
         {
            while ( real->next() )
               if ( ! filtering  ||  real->value( 1 ).toInt() == exp_id )
                  return true;

            return false;
         }

         QVariant value( unsigned index ) override
         { return real->value( index ); }
         bool isConnected() override { return real->isConnected(); }
         QString lastError() override { return real->lastError(); }
         int lastErrno() override { return real->lastErrno(); }
         int lastServerErrno() override { return real->lastServerErrno(); }
         QString serverVersion() override { return real->serverVersion(); }
         int lastInsertID() override { return real->lastInsertID(); }
         bool test_db_connection( const QString& host, const QString& dbname,
                                  const QString& user, const QString& pw,
                                  QString& err ) override
         { return real->test_db_connection( host, dbname, user, pw, err ); }
         bool test_secure_connection( const QString& host,
                                      const QString& dbname,
                                      const QString& user, const QString& pw,
                                      const QString& email,
                                      const QString& upw,
                                      QString& err ) override
         {
            return real->test_secure_connection( host, dbname, user, pw,
                                                 email, upw, err );
         }
         int writeBlobToDB( const QString& file, const QString& procedure,
                            const int id ) override
         { return real->writeBlobToDB( file, procedure, id ); }
         int readBlobFromDB( const QString& file, const QString& procedure,
                             const int id ) override
         { return real->readBlobFromDB( file, procedure, id ); }
         int writeAucToDB( const QString& file, int id ) override
         { return real->writeAucToDB( file, id ); }
         int readAucFromDB( const QString& file, int id ) override
         { return real->readAucFromDB( file, id ); }
         void rawQuery( const QString& sql ) override
         {
            filtering = false;
            real->rawQuery( sql );
         }
         int functionQuery( const QStringList& arguments ) override
         {
            filtering = false;
            return real->functionQuery( arguments );
         }
         int numRows() override { return real->numRows(); }
         QString lastDebug() override { return real->lastDebug(); }
         unsigned long mysqlEscapeString( QByteArray& to, QByteArray& from,
                                          unsigned long length ) override
         { return real->mysqlEscapeString( to, from, length ); }

      private:
         IUS_DB2* real;
         int      exp_id;
         bool     filtering;
   };
}

US_DataPubExporter::Selection::Selection()
{
   fromDb           = false;
   scope            = US_DataPub::ScopeNoise;
   rawsExplicit     = false;
   editsExplicit    = false;
   modelsExplicit   = false;
   noisesExplicit   = false;
   includeTimeState = true;
   includeProject   = true;
}

void US_DataPubExporter::Selection::setRaws( const QStringList& guids )
{
   rawGUIDs     = guids;
   rawsExplicit = true;
}

void US_DataPubExporter::Selection::setEdits( const QStringList& guids )
{
   editGUIDs     = guids;
   editsExplicit = true;
}

void US_DataPubExporter::Selection::setModels( const QStringList& guids )
{
   modelGUIDs     = guids;
   modelsExplicit = true;
}

void US_DataPubExporter::Selection::setNoises( const QStringList& guids )
{
   noiseGUIDs     = guids;
   noisesExplicit = true;
}

void US_DataPubExporter::Selection::setChecked( bool runsListed,
                                                const QStringList& raws,
                                                const QStringList& edits,
                                                const QStringList& models,
                                                const QStringList& noises )
{
   if ( ! runsListed )
   {  // Nothing checked is not "nothing wanted" when nothing was shown
      rawGUIDs  .clear();   rawsExplicit   = false;
      editGUIDs .clear();   editsExplicit  = false;
      modelGUIDs.clear();   modelsExplicit = false;
      noiseGUIDs.clear();   noisesExplicit = false;
      return;
   }

   setRaws  ( raws   );
   setEdits ( edits  );
   setModels( models );
   setNoises( noises );
}

US_DataPub::Scope US_DataPubExporter::Selection::effectiveScope( void ) const
{
   if ( scope >= US_DataPub::ScopeRawData  &&
        scope <  US_DataPub::ScopeSolutions )
      return US_DataPub::ScopeSolutions;

   return scope;
}

US_DataPubExporter::US_DataPubExporter( QObject* parent ) : QObject( parent )
{
   step_count     = 0;
   exp_scope      = US_DataPub::ScopeNoise;
   cp_loaded      = false;
   hd_comp_loaded = false;
   from_project   = false;
   run_fault      = false;
   cancelled_run  = false;
   left_out_records = 0;
   // A staging directory is never without its lock, so a sweep can tell
   // the directory of an export that was killed from one still running
   bundle.setStagingLock( stagingLockName() );

   cancel_flag.storeRelease( 0 );
   catalog.setCancelFlag( &cancel_flag );

   // What the shared catalog says while it lists and reads the source --
   // indexing a local store can take a while -- is part of the progress.
   // Its warnings are about copies of run directories anywhere in the
   // store; those of the runs exported are warned about by gatherRuns().
   // Those are known by the start of the shared catalog's own text, as
   // it translates it.
   const QString copyWarning = US_DataCatalog::tr(
         "Warning: %1 holds a copy of run %2 and is"
         " ignored; the run is %3" ).section( "%1", 0, 0 );

   catalog.setMessageHandler( [ this, copyWarning ]( const QString& text )
                              {
                                 if ( copyWarning.isEmpty()  ||
                                      ! text.startsWith( copyWarning ) )
                                    note( text );
                              } );
}

void US_DataPubExporter::cancel( void )
{
   cancel_flag.storeRelease( 1 );
}

bool US_DataPubExporter::wasCancelled( void ) const
{
   return cancel_flag.loadAcquire() != 0  ||  cancelled_run;
}

bool US_DataPubExporter::endRun( bool ok, QString& error )
{
   // A run that failed after a cancel was cancelled when it stopped for
   // the cancel -- with the message of the exporter, the catalog or the
   // shared catalog, or none -- and failed when it stopped for a reason
   // of its own, whose message is kept
   cancelled_run = false;

   if ( ! ok  &&  cancel_flag.loadAcquire() != 0 )
   {
      QString own;
      cancelledError( own );

      cancelled_run = error.isEmpty()  ||  error == own  ||
                      error == catalog.cancelledText()  ||
                      error == US_DataCatalog::tr(
                         "Reading the local data directory was cancelled" );
   }

   if ( cancelled_run )  cancelledError( error );

   cancel_flag.storeRelease( 0 );

   return ok;
}

bool US_DataPubExporter::cancelledError( QString& error ) const
{
   if ( ! wasCancelled() )  return false;

   error = tr( "The export was cancelled; no bundle was written" );
   return true;
}

QString US_DataPubExporter::stagingLockName( void )
{
   return QString( "export.lock" );
}

US_DataPubExporter::~US_DataPubExporter()
{
   bundle.cleanup();
}

const US_DataPubManifest& US_DataPubExporter::manifest( void ) const
{
   return mani;
}

QStringList US_DataPubExporter::log( void ) const
{
   return logtext;
}

QStringList US_DataPubExporter::warnings( void ) const
{
   return warntext;
}

QStringList US_DataPubExporter::leftOutRuns( void ) const
{
   return left_out_runs;
}

int US_DataPubExporter::leftOutRecords( void ) const
{
   return left_out_records;
}

QString US_DataPubExporter::warningReport( int maxWarnings ) const
{
   if ( warntext.isEmpty() )  return QString();

   QString text;

   if ( ! left_out_runs.isEmpty() )
      text += tr( "Runs left out of the bundle: %1\n" )
              .arg( left_out_runs.join( ", " ) );

   if ( left_out_records > 0 )
      text += tr( "Other records left out: %1\n" ).arg( left_out_records );

   if ( ! text.isEmpty() )  text += "\n";

   text += tr( "Warnings:\n" );

   int shown = qMin( warntext.size(), qMax( maxWarnings, 0 ) );

   for ( int ii = 0; ii < shown; ii++ )
      text += "- " + warntext[ ii ] + "\n";

   if ( shown < warntext.size() )
      text += tr( "... and %1 more; see the status log\n" )
              .arg( warntext.size() - shown );

   return text.trimmed();
}

void US_DataPubExporter::cleanup( void )
{
   bundle.cleanup();
}

QString US_DataPubExporter::manifestDigestName( void )
{
   return QString( "manifest.sha256" );
}

QString US_DataPubExporter::runTypeOf( const US_DataPubCatalog::Run& run )
{
   if ( ! run.runType.isEmpty() )  return run.runType;

   for ( int ii = 0; ii < run.raws.size(); ii++ )
      if ( ! run.raws[ ii ].dataType.isEmpty() )
         return run.raws[ ii ].dataType;

   return QString( "RA" );
}

bool US_DataPubExporter::runIsAcceptable( const US_DataPubCatalog::Run& run,
                                          US_DataPub::Scope scope,
                                          QString& why )
{
   QString runType = runTypeOf( run );

   if ( ! US_DataPub::runIdIsUsable( run.runID ) )
      why = tr( "the run ID \"%1\" may hold only letters, digits, '_' and"
                " '-', at most 80 of them" ).arg( run.runID );

   else if ( ! US_DataPub::runTypeIsUsable( runType ) )
      why = tr( "its run type \"%1\" is not one to eight letters or digits" )
            .arg( runType );

   // (an empty one may still be filled in from the experiment record)
   else if ( scope >= US_DataPub::ScopeExperiment  &&  ! run.guid.isEmpty()  &&
             ! US_DataPub::guidIsUsable( run.guid ) )
      why = tr( "its experiment GUID \"%1\" is not a GUID" ).arg( run.guid );

   for ( int ii = 0; ii < run.raws.size()  &&  why.isEmpty()  &&
                     scope >= US_DataPub::ScopeRawData; ii++ )
   {
      const US_DataPubCatalog::Raw& raw = run.raws[ ii ];

      if ( ! US_DataPub::guidIsUsable( raw.guid ) )
         why = tr( "the raw data %1 has the GUID \"%2\", which is not one" )
               .arg( raw.filename ).arg( raw.guid );

      else if ( ! US_DataPub::runFileNameIsUsable( raw.filename, run.runID ) )
         why = tr( "the raw data file name \"%1\" does not start with the"
                   " run ID" ).arg( raw.filename );

      for ( int jj = 0; jj < raw.edits.size()  &&  why.isEmpty()  &&
                        scope >= US_DataPub::ScopeEdits; jj++ )
      {
         const US_DataPubCatalog::Edit& edit = raw.edits[ jj ];

         if ( ! US_DataPub::guidIsUsable( edit.guid ) )
            why = tr( "the edit %1 has the GUID \"%2\", which is not one" )
                  .arg( edit.filename ).arg( edit.guid );

         else if ( ! US_DataPub::runFileNameIsUsable( edit.filename,
                                                      run.runID ) )
            why = tr( "the edit file name \"%1\" does not start with the run"
                      " ID" ).arg( edit.filename );
      }
   }

   return why.isEmpty();
}

void US_DataPubExporter::note( const QString& text )
{
   logtext << text;
   emit message( text );
}

void US_DataPubExporter::warn( const QString& text )
{
   warntext << text;
   note( tr( "Warning: %1" ).arg( text ) );
}

void US_DataPubExporter::leaveOutRun( const QString& runID,
                                      const QString& why )
{
   left_out_runs << runID;
   warn( tr( "run %1 of the project is left out: %2" ).arg( runID )
         .arg( why ) );
}

bool US_DataPubExporter::runFault( QString& error, const QString& text )
{
   error     = text;
   run_fault = true;

   return false;
}

bool US_DataPubExporter::spectraAreFinite(
      const QMap< QString, QMap< double, double > >& spectra, QString& why )
{
   for ( auto it = spectra.constBegin(); it != spectra.constEnd(); ++it )
   {
      const QMap< double, double >& spectrum = it.value();

      for ( auto jt = spectrum.constBegin(); jt != spectrum.constEnd(); ++jt )
      {
         if ( qIsFinite( jt.key() )  &&  qIsFinite( jt.value() ) )  continue;

         why = tr( "its %1 spectrum holds %2 at %3, which is not a number" )
               .arg( it.key() ).arg( jt.value() ).arg( jt.key() );
         return false;
      }
   }

   why.clear();

   return true;
}

bool US_DataPubExporter::numbersAreFinite( const QString& path, QString& what )
{
   QFile file( path );

   what.clear();

   if ( ! file.open( QIODevice::ReadOnly ) )  return false;

   what = US_DataPub::nonFiniteNumberInXml( file.readAll() );
   file.close();

   return what.isEmpty();
}

bool US_DataPubExporter::copyPayload( const QString& source,
                                      const QString& staged, QString& error )
{
   if ( staged.isEmpty() )
   {
      error = tr( "The payload of %1 has no place in the bundle" )
              .arg( source );
      return false;
   }

   if ( ! QFile::exists( source ) )
   {
      error = tr( "The payload file %1 does not exist" ).arg( source );
      return false;
   }

   if ( QFile::exists( staged )  &&  ! QFile::remove( staged ) )
   {
      error = tr( "Cannot replace the staged file %1" ).arg( staged );
      return false;
   }

   if ( ! QFile::copy( source, staged ) )
   {
      error = tr( "Cannot copy %1 to %2" ).arg( source ).arg( staged );
      return false;
   }

   error.clear();

   return true;
}

/* Count the record and digest its payloads.

   Every payload an entity names -- the main one and every "...Payload"
   attribute -- gets its digest here, so that no extra file can travel
   without one.
*/
bool US_DataPubExporter::finishEntity( US_DataPubEntity& entity,
                                       const QString& stagedPath,
                                       QString& error )
{
   step_count++;
   emit stepDone( step_count );

   if ( cancelledError( error ) )  return false;

   error.clear();

   QString why;

   // A payload that cannot be read to its end has no digest; one of a
   // part of it would be refused on import as not matching
   if ( ! US_DataPub::fileSha256( stagedPath, entity.sha256, &why ) )
   {
      error = tr( "The staged payload of %1 could not be digested: %2" )
              .arg( entity.label() ).arg( why );
      return false;
   }

   QStringList keys = entity.payloadKeys();

   // A value that is not a finite number cannot be imported: a database
   // refuses it, a disk import would write "nan".  It is the record's own
   // fault, so a project export leaves its run out
   for ( int ii = 0; ii < keys.size(); ii++ )
   {
      QString rel  = ( keys[ ii ] == "payload" ) ? entity.payload
                     : entity.attrs.value( keys[ ii ] );
      QString path = ( keys[ ii ] == "payload" ) ? stagedPath
                     : bundle.stagingPath() + "/" + rel;

      if ( ! rel.endsWith( ".xml", Qt::CaseInsensitive ) )
         continue;

      if ( ! numbersAreFinite( path, why ) )
      {
         if ( ! why.isEmpty() )
            return runFault( error, tr( "%1 cannot be exported: its %2 holds"
                                        " %3, which is not a finite number" )
                                    .arg( entity.label() )
                                    .arg( keys[ ii ] ).arg( why ) );

         error = tr( "The staged %1 of %2 cannot be read" )
                 .arg( keys[ ii ] ).arg( entity.label() );
         return false;
      }
   }

   for ( int ii = 0; ii < keys.size(); ii++ )
   {
      if ( keys[ ii ] == "payload" )  continue;

      QString path = bundle.stagingPath() + "/" + entity.attrs.value( keys[ ii ] );
      QString hash;

      if ( ! US_DataPub::fileSha256( path, hash, &why ) )
      {
         error = tr( "The staged %1 of %2 could not be digested: %3" )
                 .arg( keys[ ii ] ).arg( entity.label() ).arg( why );
         return false;
      }

      entity.attrs.insert( US_DataPub::digestKeyOf( keys[ ii ] ), hash );
   }

   return true;
}

bool US_DataPubExporter::stageSpectra(
      US_DataPubEntity& entity,
      const QMap< QString, QMap< double, double > >& spectra, QString& error,
      bool always )
{
   error.clear();

   bool    any = always;
   QString why;

   for ( auto it = spectra.constBegin(); it != spectra.constEnd(); ++it )
      if ( ! it.value().isEmpty() )  any = true;

   // An import refuses a spectrum that is not all numbers, so the record
   // stops here rather than in a bundle that cannot be imported
   if ( ! spectraAreFinite( spectra, why ) )
      return runFault( error, tr( "%1 cannot be exported: %2" )
                              .arg( entity.label() ).arg( why ) );

   if ( ! any )  return true;

   QString rel = US_DataPub::payloadDir( entity.type ) + "/" + entity.guid
                 + ".spectra.xml";
   entity.attrs.insert( "spectraPayload", rel );

   QString staged = bundle.stagedPath( rel );

   if ( staged.isEmpty()  ||
        ! US_DataPubRecords::writeSpectra( spectra, staged ) )
   {
      error = tr( "The spectra of %1 could not be staged" )
              .arg( entity.label() );
      return false;
   }

   return true;
}

// --------------------------------------------------------------- entry points

/* A preview is an export that is not packed: every record is read and
   staged, and every check an export makes is made, so what it lists -- and
   what it leaves out, a run whose payload turns out not to hold together
   included -- is what the export would write.
*/
bool US_DataPubExporter::previewManifest( const Selection& selection,
                                          QString& error )
{
   // A cancel made before this started is kept: it stops the preview
   // before anything is read
   cancelled_run = false;

   return endRun( previewRun( selection, error ), error );
}

bool US_DataPubExporter::previewRun( const Selection& selection,
                                     QString& error )
{
   bool staged = stageBundle( selection, error );

   bundle.cleanup();

   return staged;
}

bool US_DataPubExporter::exportBundle( const Selection& selection,
                                       const QString& bundlePath,
                                       QString& error )
{
   cancelled_run = false;

   return endRun( exportRun( selection, bundlePath, error ), error );
}

bool US_DataPubExporter::exportRun( const Selection& selection,
                                    const QString& bundlePath,
                                    QString& error )
{
   if ( bundlePath.trimmed().isEmpty() )
   {
      error = tr( "No bundle file name was given" );
      return false;
   }

   if ( ! stageBundle( selection, error ) )
   {
      bundle.cleanup();
      return false;
   }

   if ( cancelledError( error ) )
   {
      bundle.cleanup();
      return false;
   }

   note( tr( "Packing the bundle into %1" ).arg( bundlePath ) );

   // The packing is a phase of its own, two steps per file (packed, then
   // compared); a cancel stops it before the bundle is put in place
   bool counted  = false;
   auto progress = [ this, &counted ]( int done, int total )
   {
      if ( ! counted )
      {
         emit steps( total );
         counted = true;
      }

      emit stepDone( done );

      return cancel_flag.loadAcquire() == 0;
   };

   if ( ! bundle.pack( bundlePath, error, progress ) )
   {
      if ( error == US_DataPubBundle::packingStopped() )
         cancelledError( error );

      bundle.cleanup();
      return false;
   }

   note( tr( "Wrote %1 records to %2" ).arg( mani.total() ).arg( bundlePath ) );

   bundle.cleanup();

   return true;
}

/* Everything but the packing: the records, the manifest and its digest,
   and the check that the staged tree is exactly what the manifest names.
   The staging directory is left for the caller to pack and remove.
*/
bool US_DataPubExporter::stageBundle( const Selection& selection,
                                      QString& error )
{
   if ( ! build( selection, error ) )  return false;

   QString manifestPath = bundle.stagedPath( US_DataPubBundle::manifestName() );

   if ( ! mani.write( manifestPath, error ) )  return false;

   // The manifest as an import will read it: every value has to come back
   // as it was written, or the bundle would say something else than meant
   {
      US_DataPubManifest written;
      QString            rerror;

      if ( ! written.read( manifestPath, rerror ) )
      {
         error = tr( "The manifest just written cannot be read back: %1" )
                 .arg( rerror );
         return false;
      }

      if ( written.toYaml() != mani.toYaml() )
      {
         error = tr( "The manifest just written does not read back as the"
                     " same manifest" );
         return false;
      }
   }

   // The digest of the manifest itself, in the format sha256sum reads, so
   // that a bundle can be checked with ordinary tools as well
   QString   digest;
   bool      digested   = US_DataPub::fileSha256( manifestPath, digest );
   QString   digestPath = bundle.stagedPath( manifestDigestName() );
   QSaveFile dfile( digestPath );
   QByteArray line = ( digest + "  " + US_DataPubBundle::manifestName()
                       + "\n" ).toUtf8();

   if ( ! digested  ||  ! dfile.open( QIODevice::WriteOnly )  ||
        dfile.write( line ) != line.size()  ||  ! dfile.commit() )
   {
      error = tr( "The manifest digest could not be written" );
      return false;
   }

   return checkStagedTree( error );
}

// --------------------------------------------------------------------- build

bool US_DataPubExporter::build( const Selection& selection, QString& error )
{
   mani.clear();
   logtext.clear();
   warntext     .clear();
   left_out_runs.clear();
   left_out_records = 0;
   cal_guids    .clear();
   raw_solutions.clear();
   dropped_raws .clear();
   cp_table     .clear();
   hd_components.clear();
   cp_loaded      = false;
   hd_comp_loaded = false;
   step_count     = 0;
   from_project   = false;
   run_fault      = false;
   listed_models.clear();
   noise_borrowers.clear();

   // Not reset here: a cancel made just before the export started counts
   // (endRun() clears it once the export is over)
   if ( cancelledError( error ) )  return false;

   US_DataPub::Scope scope = selection.effectiveScope();
   exp_scope       = scope;
   explicit_noises = selection.noisesExplicit ? selection.noiseGUIDs
                                              : QStringList();
   explicit_models = selection.modelsExplicit ? selection.modelGUIDs
                                              : QStringList();

   if ( scope == US_DataPub::ScopeNone )
   {
      error = tr( "No export scope was selected" );
      return false;
   }

   if ( scope == US_DataPub::ScopeProject  &&  ! selection.includeProject )
   {
      error = tr( "The scope is the project alone, but the project is not"
                  " being exported: there would be nothing in the bundle" );
      return false;
   }

   if ( scope != selection.scope )
      note( tr( "Scope raised from \"%1\" to \"%2\":"
                " raw data cannot be imported without its solutions" )
            .arg( US_DataPub::scopeKey( selection.scope ) )
            .arg( US_DataPub::scopeKey( scope ) ) );

   if ( ! catalog.open( selection.fromDb, selection.dbPassword, error ) )
      return false;

   // What exporters that were killed left behind, then a staging directory
   // of this one's own, locked before anything is put into it
   int swept = US_DataPubBundle::sweepStaleStaging();

   if ( swept > 0 )
      note( tr( "%1 staging directories left behind by exports or imports"
                " that are no longer running were removed" ).arg( swept ) );

   if ( ! bundle.createStaging( error ) )  return false;

   mani.version    = US_DataPubManifest::currentVersion;
   mani.created    = QDateTime::currentDateTimeUtc().toString( Qt::ISODate );
   mani.generator  = QString( "us_data_publication " ) + US_Version;
   mani.source     = selection.fromDb ? QString( "db" ) : QString( "disk" );
   mani.scope      = US_DataPub::scopeKey( scope );
   mani.bundleGUID = US_Util::new_guid();
   mani.comment    = selection.comment;

   // The sections this export fills in, so that the manifest can tell an
   // exported but empty section from one that was not exported at all
   QList< US_DataPub::EntityType > types = US_DataPubManifest::orderedTypes();

   for ( int ii = 0; ii < types.size(); ii++ )
   {
      US_DataPub::EntityType type = types[ ii ];

      if ( type == US_DataPub::Project  &&  ! selection.includeProject )
         continue;

      if ( type == US_DataPub::TimeState  &&  ! selection.includeTimeState )
         continue;

      if ( US_DataPub::typeScope( type ) <= scope )
         mani.declareSection( type );
   }

   QList< US_DataPubCatalog::Run > runs;

   if ( ! gatherRuns( selection, runs, error ) )  return false;

   QList< US_DataPubCatalog::ExpInfo > infos;

   for ( int ii = 0; ii < runs.size(); ii++ )
   {
      US_DataPubCatalog::ExpInfo info;
      bool                       fault = false;

      // A database run's information is a few queries of its own
      if ( cancelledError( error ) )  return false;
      if ( catalog.expInfo( runs[ ii ], info, error, &fault ) )
      {
         infos << info;
         continue;
      }

      // An experiment XML that is missing or is not XML is the run's
      // fault: a project export goes on without the run
      if ( ! from_project  ||  ! fault )  return false;

      leaveOutRun( runs[ ii ].runID, error );
      error.clear();
      runs.removeAt( ii-- );
   }

   if ( runs.isEmpty()  &&  ! left_out_runs.isEmpty() )
   {
      error = tr( "None of the %1 runs of the project can be exported; see"
                  " the warnings" ).arg( left_out_runs.size() );
      return false;
   }

   // The models are known before anything is staged, so the number of
   // steps can be announced up front
   QList< US_DataPubCatalog::Model > models;

   if ( scope >= US_DataPub::ScopeModels )
   {
      if ( ! collectModels( selection, runs, models, error ) )  return false;
   }

   else if ( selection.modelsExplicit  &&  ! selection.modelGUIDs.isEmpty() )
      note( tr( "%1 selected model(s) are left out: the scope ends at \"%2\"" )
            .arg( selection.modelGUIDs.size() )
            .arg( US_DataPub::scopeKey( scope ) ) );

   int estimate = runs.size() + models.size()
                  + ( selection.includeProject ? 1 : 0 );

   for ( int ii = 0; ii < runs.size(); ii++ )
   {
      if ( scope >= US_DataPub::ScopeRawData )
         estimate += runs[ ii ].raws.size() * 2      // raw data, solution
                     + ( selection.includeTimeState ? 1 : 0 ) + 2;

      for ( int jj = 0; jj < runs[ ii ].raws.size(); jj++ )
         if ( scope >= US_DataPub::ScopeEdits )
            estimate += runs[ ii ].raws[ jj ].edits.size();
   }

   emit steps( estimate );

   // The records are collected in dependency order so that every entity
   // can name the GUIDs it depends on.

   // ---- project -----------------------------------------------------------
   if ( selection.includeProject )
   {
      if ( ! addProjects( selection, infos, error ) )  return false;
   }

   else
      note( tr( "The project is left out of the bundle; the runs still name"
                " it, so an import can attach them to a project the target"
                " already has" ) );

   // ---- the records of each run -------------------------------------------
   // A run of a project export whose own records do not hold together --
   // no solution in a channel, a payload that is not what the catalog says
   // -- is left out with a warning, and everything staged for it is taken
   // back; a run the user named fails the export
   QList< US_DataPubCatalog::Model > leftOutModels;
   QMap< QString, QString >          leftOutEdits;   // edit GUID -> run
   int                               leftOut = 0;

   for ( int ii = 0; ii < runs.size(); ii++ )
   {
      US_DataPubManifest       saveMani  = mani;
      QMap< QString, QString > saveCals  = cal_guids;
      QMap< QString, QString > saveSols  = raw_solutions;
      int                      saveSteps = step_count;
      int                      saveWarns = warntext.size();
      int                      saveMark  = bundle.stagedMark();

      run_fault = false;

      if ( cancelledError( error ) )  return false;

      if ( stageRun( selection, runs[ ii ], infos[ ii ], error ) )  continue;

      // A cancelled export is not a run that failed
      if ( ! from_project  ||  ! run_fault  ||  wasCancelled() )
      {
         cancelledError( error );
         return false;
      }

      QString why = error;

      mani          = saveMani;
      cal_guids     = saveCals;
      raw_solutions = saveSols;
      step_count    = saveSteps;

      // What its records had to say goes with them: the run's own warning
      // says why none of them is in the bundle
      while ( warntext.size() > saveWarns )
         warntext.removeLast();

      // The files staged for it, and only those: a record another run
      // staged first stays, one this run staged first goes, even when a
      // run after it is going to stage it again
      if ( ! bundle.unstageSince( saveMark, error ) )
      {
         error = tr( "Run %1 cannot be taken back out of the bundle: %2" )
                 .arg( runs[ ii ].runID ).arg( error );
         return false;
      }

      QDir( bundle.workPath() + "/timestate/" + runs[ ii ].runID )
         .removeRecursively();

      leaveOutRun( runs[ ii ].runID, why );
      leftOut++;

      for ( int jj = 0; jj < runs[ ii ].raws.size(); jj++ )
         for ( int kk = 0; kk < runs[ ii ].raws[ jj ].edits.size(); kk++ )
            leftOutEdits.insert( runs[ ii ].raws[ jj ].edits[ kk ].guid,
                                 runs[ ii ].runID );
   }

   if ( leftOut > 0  &&  leftOut == runs.size() )
   {
      error = tr( "None of the %1 runs of the project can be exported; see"
                  " the warnings" ).arg( left_out_runs.size() );
      return false;
   }

   // One count of every run left out, whichever check left it out
   if ( ! left_out_runs.isEmpty() )
      warn( tr( "%1 run(s) of the project are left out of the bundle: %2" )
            .arg( left_out_runs.size() ).arg( left_out_runs.join( ", " ) ) );

   // The models of a left-out run, and their noise, go with it -- those
   // whose edit is not in the bundle after all.  An edit of a left-out run
   // that another run brought in (a run directory copied, GUIDs and all)
   // keeps its models.  One asked for by GUID is not quietly dropped.
   for ( int jj = models.size() - 1; jj >= 0; jj-- )
   {
      const US_DataPubCatalog::Model& model = models[ jj ];

      if ( ! leftOutEdits.contains( model.editGUID )  ||
           mani.contains( US_DataPub::EditedData, model.editGUID ) )
         continue;

      QString runID = leftOutEdits.value( model.editGUID );

      if ( explicit_models.contains( model.guid ) )
      {
         error = tr( "The model \"%1\" (%2) was asked for, but run %3, which"
                     " holds its edit, is left out of the bundle; see the"
                     " warnings" ).arg( model.description ).arg( model.guid )
                 .arg( runID );
         return false;
      }

      warn( tr( "model \"%1\" is left out with run %2" )
            .arg( model.description ).arg( runID ) );
      left_out_records++;
      leftOutModels << models.takeAt( jj );
   }

   run_fault = false;

   // ---- noise, and the models it was fitted to ----------------------------
   QList< US_DataPubCatalog::Noise > noises;

   if ( scope >= US_DataPub::ScopeNoise )
   {
      if ( ! collectNoises( selection, models, noises, error, leftOutModels ) )
         return false;

      // The noise of the models left out with their runs goes with them
      if ( ! leftOutModels.isEmpty() )
      {
         QList< US_DataPubCatalog::Noise > gone =
               catalog.noises( leftOutModels, error );
         QStringList                       kept;
         int                               knt = 0;

         if ( ! error.isEmpty() )  return false;

         for ( int jj = 0; jj < noises.size(); jj++ )
            kept << noises[ jj ].guid;

         for ( int jj = 0; jj < gone.size(); jj++ )
            if ( ! kept.contains( gone[ jj ].guid ) )  knt++;

         if ( knt > 0 )
            warn( tr( "%1 noise record(s) of those models are left out with"
                      " them" ).arg( knt ) );

         left_out_records += knt;
      }

      if ( ! addFittedModels( models, noises, error ) )  return false;
   }

   else if ( selection.noisesExplicit  &&  ! selection.noiseGUIDs.isEmpty() )
      note( tr( "%1 selected noise record(s) are left out: the scope ends at"
                " \"%2\"" ).arg( selection.noiseGUIDs.size() )
            .arg( US_DataPub::scopeKey( scope ) ) );

   // ---- models ------------------------------------------------------------
   if ( scope >= US_DataPub::ScopeModels )
      if ( ! addModels( models, error ) )  return false;

   // ---- noise -------------------------------------------------------------
   if ( scope >= US_DataPub::ScopeNoise )
      if ( ! addNoises( noises, error ) )  return false;

   emit steps( step_count );

   if ( mani.total() < 1 )
   {
      error = tr( "There is nothing to export: the selection holds no record"
                  " within the scope \"%1\"" )
              .arg( US_DataPub::scopeKey( scope ) );
      return false;
   }

   // Raw data cannot be re-created without the solution in its channel
   QList< US_DataPubEntity > raws = mani.section( US_DataPub::RawData );

   for ( int ii = 0; ii < raws.size(); ii++ )
   {
      if ( ! raws[ ii ].depend( US_DataPub::Solution ).isEmpty() )  continue;

      error = tr( "The raw data %1 has no solution in the bundle" )
              .arg( raws[ ii ].filename );
      return false;
   }

   if ( ! mani.validate( error ) )  return false;

   // What an import would refuse is refused here, before a bundle exists
   if ( ! mani.checkAcceptance( error ) )
   {
      error = tr( "The bundle would not be importable: %1" ).arg( error );
      return false;
   }

   note( tr( "Collected %1 records" ).arg( mani.total() ) );

   return true;
}

bool US_DataPubExporter::stageRun( const Selection& selection,
                                   const US_DataPubCatalog::Run& run,
                                   const US_DataPubCatalog::ExpInfo& info,
                                   QString& error )
{
   US_DataPub::Scope scope = exp_scope;

   // A run whose experiment, raw data or edits are already in the bundle,
   // brought in by another run, is a copy of that run -- a run directory
   // copied, GUIDs and all.  The copy is left out (or fails the export,
   // when it was named), and the run that came first keeps its records.
   QString expGUID = info.expGUID.isEmpty() ? run.guid : info.expGUID;
   QString other;
   QString what;

   if ( scope >= US_DataPub::ScopeExperiment  &&  ! expGUID.isEmpty()  &&
        mani.contains( US_DataPub::Experiment, expGUID ) )
   {
      QList< US_DataPubEntity > exps = mani.section( US_DataPub::Experiment );

      for ( int ii = 0; ii < exps.size()  &&  other.isEmpty(); ii++ )
         if ( exps[ ii ].guid == expGUID )  other = exps[ ii ].name;

      what = tr( "its experiment %1" ).arg( expGUID );
   }

   for ( int ii = 0; ii < run.raws.size()  &&  what.isEmpty(); ii++ )
   {
      const US_DataPubCatalog::Raw& raw = run.raws[ ii ];
      US_DataPub::EntityType        type;
      QString                       guid;

      if ( scope >= US_DataPub::ScopeRawData  &&
           mani.contains( US_DataPub::RawData, raw.guid ) )
      {
         type = US_DataPub::RawData;
         guid = raw.guid;
         what = tr( "its raw data %1" ).arg( raw.guid );
      }

      for ( int jj = 0; jj < raw.edits.size()  &&  what.isEmpty(); jj++ )
      {
         if ( scope < US_DataPub::ScopeEdits  ||
              ! mani.contains( US_DataPub::EditedData,
                               raw.edits[ jj ].guid ) )
            continue;

         type = US_DataPub::EditedData;
         guid = raw.edits[ jj ].guid;
         what = tr( "its edit %1" ).arg( guid );
      }

      if ( what.isEmpty() )  continue;

      QList< US_DataPubEntity > ents = mani.section( type );

      for ( int jj = 0; jj < ents.size()  &&  other.isEmpty(); jj++ )
         if ( ents[ jj ].guid == guid )
            other = ents[ jj ].attrs.value( "runID" );
   }

   if ( ! what.isEmpty() )
      return runFault( error, tr( "Run %1 cannot be exported: %2 is already"
                                  " in the bundle with run %3 -- is one a"
                                  " copy of the other?" ).arg( run.runID )
                              .arg( what ).arg( other ) );

   if ( scope >= US_DataPub::ScopeRotorCalibration  &&
        ! addCalibration( info, error ) )
      return false;

   if ( scope >= US_DataPub::ScopeCenterpiece  &&
        ! addCenterpieces( run, info, error ) )
      return false;

   if ( scope >= US_DataPub::ScopeExperiment  &&
        ! addExperiment( run, info, error ) )
      return false;

   if ( scope >= US_DataPub::ScopeSolutions  &&
        ! addSolutions( run, info, error ) )
      return false;

   if ( scope >= US_DataPub::ScopeRawData )
   {
      if ( ! addRawData( run, info, error ) )  return false;

      if ( selection.includeTimeState  &&  ! addTimeState( run, error ) )
         return false;
   }

   if ( scope >= US_DataPub::ScopeEdits  &&  ! addEdits( run, error ) )
      return false;

   error.clear();

   return true;
}

/* Noise is fitted to an edit, for one model.  A model with none of its own
   is carried with the noise of its edit that was there when it was made
   (see US_DataPubCatalog::noises()), and that noise still names the model
   it was fitted to: its payload says so, and so does the manifest, which
   is what an import checks the payload against.  That model therefore
   travels too.  When it cannot -- it is not to be found, or its edit is
   not in the bundle -- the noise stays out, with a warning, or fails the
   export when it was asked for by GUID.
*/
bool US_DataPubExporter::addFittedModels(
      QList< US_DataPubCatalog::Model >& models,
      QList< US_DataPubCatalog::Noise >& noises, QString& error )
{
   QStringList have;

   for ( int ii = 0; ii < models.size(); ii++ )
      have << models[ ii ].guid;

   for ( int ii = noises.size() - 1; ii >= 0; ii-- )
   {
      const US_DataPubCatalog::Noise& noise  = noises[ ii ];
      QString                         fitted = noise.borrowedFrom;

      if ( fitted.isEmpty()  ||  have.contains( fitted ) )  continue;

      US_DataPubCatalog::Model model;
      bool                     found = false;

      for ( int jj = 0; jj < listed_models.size()  &&  ! found; jj++ )
      {
         if ( listed_models[ jj ].guid != fitted )  continue;

         model = listed_models[ jj ];
         found = true;
      }

      if ( ! found )
      {
         US_Model record;
         int      status = record.load( catalog.isDb(), fitted, catalog.db() );

         if ( status == IUS_DB2::OK  &&  record.modelGUID == fitted )
         {
            model.guid        = record.modelGUID;
            model.description = record.description;
            model.editGUID    = record.editGUID;
            found             = true;

            if ( ! catalog.completeModel( model, error ) )  return false;
         }

         else if ( status != IUS_DB2::OK  &&  status != IUS_DB2::NO_MODEL  &&
                   catalog.isDb() )
         {
            error = tr( "The model %1, which the noise %2 was fitted to,"
                        " could not be read (status %3): %4" ).arg( fitted )
                    .arg( noise.guid ).arg( status )
                    .arg( catalog.db()->lastError() );
            return false;
         }
      }

      QString why;

      if ( ! found )
         why = tr( "the model %1 it was fitted to is not to be found" )
               .arg( fitted );

      else if ( ! mani.contains( US_DataPub::EditedData, model.editGUID ) )
         why = tr( "the edit of the model %1 it was fitted to is not in this"
                   " bundle" ).arg( fitted );

      if ( why.isEmpty() )
      {
         models << model;
         have   << model.guid;
         note( tr( "Model \"%1\" travels too: the %2 noise carried for model"
                   " %3 was fitted to it" ).arg( model.description )
               .arg( noise.noiseType ).arg( noise.modelGUID ) );
         continue;
      }

      if ( explicit_noises.contains( noise.guid ) )
      {
         error = tr( "The noise record %1 was asked for, but %2" )
                 .arg( noise.guid ).arg( why );
         return false;
      }

      warn( tr( "the noise %1 carried for model %2 is left out: %3" )
            .arg( noise.guid ).arg( noise.modelGUID ).arg( why ) );
      left_out_records++;
      noises.removeAt( ii );
   }

   error.clear();

   return true;
}

bool US_DataPubExporter::gatherRuns( const Selection& selection,
                                     QList< US_DataPubCatalog::Run >& runs,
                                     QString& error )
{
   runs.clear();

   QStringList runIDs = unique( selection.runIDs );
   US_DataPub::Scope scope = selection.effectiveScope();

   // Runs the user named are exported or refused; runs that only come with
   // the project are left out, with a warning, when they cannot be exported
   bool fromProject = false;

   if ( runIDs.isEmpty()  &&  ! selection.projectGUID.isEmpty()  &&
        scope > US_DataPub::ScopeProject )
   {
      // A run of a local store is listed under a project by its experiment
      // XML; one whose XML is missing or broken is under none, and would
      // be missing from the bundle without a word.  So on disk every run
      // is listed, once, and those of the project are taken from that.
      QList< US_DataPubCatalog::Run > found =
            catalog.runs( selection.fromDb ? selection.projectGUID
                                           : QString(), error );

      if ( ! error.isEmpty() )  return false;

      for ( int ii = 0; ii < found.size(); ii++ )
         if ( found[ ii ].projectGUID == selection.projectGUID )
            runIDs << found[ ii ].runID;

      if ( ! selection.fromDb )  warnRunsWithoutProject( selection, found );

      runIDs      = unique( runIDs );
      fromProject = true;
   }

   // Runs named in a project: a run ID is looked up among the project's
   // experiments first (see runByID()), so that another experiment of the
   // run ID, in another project, does not make it ambiguous
   else if ( selection.fromDb  &&  ! runIDs.isEmpty()  &&
             ! selection.projectGUID.isEmpty() )
   {
      catalog.runs( selection.projectGUID, error );

      if ( ! error.isEmpty() )  return false;
   }

   from_project = fromProject;

   int skipped = 0;

   if ( runIDs.isEmpty()  &&  scope > US_DataPub::ScopeProject )
   {
      error = tr( "No runs were selected for export" );
      return false;
   }

   QStringList seenRaws;
   QStringList seenEdits;
   int         nraws = 0;

   // Reading the runs is a phase of its own, which can take a while for a
   // project: one step per run, and a chance to cancel before each
   emit steps( runIDs.size() );

   for ( int ii = 0; ii < runIDs.size(); ii++ )
   {
      if ( cancelledError( error ) )  return false;

      if ( ii > 0 )  emit stepDone( ii );

      note( tr( "Reading run %1 (%2 of %3)" ).arg( runIDs[ ii ] )
            .arg( ii + 1 ).arg( runIDs.size() ) );

      // The run ID names directories and files in the bundle
      if ( ! US_DataPub::runIdIsUsable( runIDs[ ii ] ) )
      {
         QString why = tr( "a run ID may hold only letters, digits, '_' and"
                           " '-', at most 80 of them" );

         if ( fromProject )
         {
            left_out_runs << runIDs[ ii ];
            warn( tr( "run \"%1\" of the project is left out: %2" )
                  .arg( runIDs[ ii ] ).arg( why ) );
            skipped++;
            continue;
         }

         error = tr( "\"%1\" cannot be exported: %2" ).arg( runIDs[ ii ] )
                 .arg( why );
         return false;
      }

      US_DataPubCatalog::Run run;
      bool                   unusable = false;
      QStringList            copies;

      // A run the catalog says not to act on is never exported, and a run
      // directory copied by hand is never read in place of the run: the
      // directory named after the run is the run, and a copy beside it is
      // ignored with a warning
      if ( ! catalog.runByID( runIDs[ ii ], run, error, &unusable, &copies,
                              selection.fromDb
                              ? selection.experimentIDs.value( runIDs[ ii ] )
                              : QString() ) )
      {
         if ( ! unusable  ||  ! fromProject )  return false;

         left_out_runs << runIDs[ ii ];
         warn( tr( "run \"%1\" of the project is left out: %2" )
               .arg( runIDs[ ii ] ).arg( error ) );
         error.clear();
         skipped++;
         continue;
      }

      for ( int jj = 0; jj < copies.size(); jj++ )
         warn( tr( "run \"%1\" is read from %2; %3 holds a copy of it and"
                   " is ignored" )
               .arg( run.runID )
               .arg( QDir::toNativeSeparators( run.dirPath ) )
               .arg( copies[ jj ] ) );

      if ( ! catalog.loadRunDetails( run, error ) )         return false;

      if ( ! selection.projectGUID.isEmpty()  &&
           run.projectGUID != selection.projectGUID )
      {
         error = tr( "Run %1 belongs to project %2, not to the project %3"
                     " the export was asked for" )
                 .arg( run.runID )
                 .arg( run.projectGUID.isEmpty() ? tr( "(none)" )
                                                 : run.projectGUID )
                 .arg( selection.projectGUID );
         return false;
      }

      // Keep only the selected raw triples and edits
      QList< US_DataPubCatalog::Raw > raws;
      QStringList                     dropped;

      for ( int jj = 0; jj < run.raws.size(); jj++ )
      {
         US_DataPubCatalog::Raw raw = run.raws[ jj ];

         for ( int kk = 0; kk < raw.edits.size(); kk++ )
            seenEdits << raw.edits[ kk ].guid;

         seenRaws << raw.guid;

         if ( selection.rawsExplicit  &&
              ! selection.rawGUIDs.contains( raw.guid ) )
         {
            dropped << raw.guid;
            continue;
         }

         if ( selection.editsExplicit )
         {
            QList< US_DataPubCatalog::Edit > edits;

            for ( int kk = 0; kk < raw.edits.size(); kk++ )
               if ( selection.editGUIDs.contains( raw.edits[ kk ].guid ) )
                  edits << raw.edits[ kk ];

            raw.edits = edits;
         }

         raws << raw;
      }

      run.raws = raws;

      // What an import would refuse the run for is found now, before
      // anything is staged
      QString why;

      if ( ! runIsAcceptable( run, scope, why ) )
      {
         if ( fromProject )
         {
            leaveOutRun( run.runID, why );
            skipped++;
            continue;
         }

         error = tr( "Run %1 cannot be exported: %2" ).arg( run.runID )
                 .arg( why );
         return false;
      }

      nraws   += raws.size();
      dropped_raws.insert( run.runID, dropped );

      if ( run.raws.isEmpty() )
         warn( tr( "run %1 contributes no raw data to this bundle" )
               .arg( run.runID ) );

      runs << run;
   }

   if ( ! runIDs.isEmpty() )  emit stepDone( runIDs.size() );

   // The count of the runs left out is given once, by build(), when the
   // staging may have left out more
   if ( skipped > 0  &&  runs.isEmpty() )
   {
      error = tr( "None of the %1 runs of the project can be exported; see"
                  " the warnings" ).arg( skipped );
      return false;
   }

   // A GUID that was asked for by name and matches nothing is a mistake
   // in the request, not something to pass over
   QStringList unknown;

   if ( selection.rawsExplicit )
      for ( int ii = 0; ii < selection.rawGUIDs.size(); ii++ )
         if ( ! seenRaws.contains( selection.rawGUIDs[ ii ] ) )
            unknown << selection.rawGUIDs[ ii ];

   if ( ! unknown.isEmpty() )
   {
      error = tr( "No raw data of the selected runs has the GUID %1" )
              .arg( unknown.join( ", " ) );
      return false;
   }

   if ( selection.editsExplicit  &&  scope >= US_DataPub::ScopeEdits )
      for ( int ii = 0; ii < selection.editGUIDs.size(); ii++ )
         if ( ! seenEdits.contains( selection.editGUIDs[ ii ] ) )
            unknown << selection.editGUIDs[ ii ];

   if ( ! unknown.isEmpty() )
   {
      error = tr( "No edit of the selected runs has the GUID %1" )
              .arg( unknown.join( ", " ) );
      return false;
   }

   if ( scope >= US_DataPub::ScopeRawData  &&  ! runs.isEmpty()  &&
        nraws == 0 )
   {
      error = tr( "None of the selected runs has raw data to export" );
      return false;
   }

   error.clear();

   return true;
}

/* A run of a local store belongs to the project its experiment XML names.
   The catalog lists a project's runs by that, so a run whose experiment
   XML is missing, or is not XML, belongs to none and is not listed: it
   would be missing from the export of its project without a word.  It is
   not known to be the project's, so it is not exported either; each one
   is named in a warning instead.  A copy of a run's directory is not a
   run, and a run whose XML reads but names no project belongs to none.
*/
void US_DataPubExporter::warnRunsWithoutProject(
      const Selection& selection, const QList< US_DataPubCatalog::Run >& all )
{
   for ( int ii = 0; ii < all.size(); ii++ )
   {
      const US_DataPubCatalog::Run& run = all[ ii ];

      if ( ! run.projectGUID.isEmpty()  ||  ! run.copyOf.isEmpty() )  continue;

      QString path = US_DataPubCatalog::expFilePath( run );
      QString why;

      if ( path.isEmpty()  ||  ! QFileInfo( path ).isFile() )
         why = tr( "its experiment XML %1 is missing" )
               .arg( QDir::toNativeSeparators( path.isEmpty() ? run.dirPath
                                                              : path ) );

      else if ( US_DataPubCatalog::peekAttributes( path, "experiment" )
                .isEmpty() )
         why = tr( "its experiment XML %1 cannot be read" )
               .arg( QDir::toNativeSeparators( path ) );

      else
         continue;

      warn( tr( "run %1 is not in the bundle: %2, so whether it belongs to"
                " the project %3 cannot be told" )
            .arg( run.runID ).arg( why ).arg( selection.projectGUID ) );
   }
}

// ------------------------------------------------------------------- project

/* Every project the runs belong to travels with them.  A selection names
   at most one -- and gatherRuns() has made sure the runs belong to it --
   but runs picked one by one may come from several.
*/
bool US_DataPubExporter::addProjects(
      const Selection& selection,
      const QList< US_DataPubCatalog::ExpInfo >& infos, QString& error )
{
   QStringList guids;
   QStringList ids;

   if ( ! selection.projectGUID.isEmpty() )
   {
      guids << selection.projectGUID;
      ids   << QString( "-1" );
   }

   for ( int ii = 0; ii < infos.size(); ii++ )
   {
      QString guid = infos[ ii ].projectGUID;
      int     at   = guids.indexOf( guid );

      if ( guid.isEmpty() )  continue;

      if ( at < 0 )
      {
         guids << guid;
         ids   << infos[ ii ].projectID;
      }

      else if ( ids[ at ].toInt() < 1 )
         ids[ at ] = infos[ ii ].projectID;
   }

   if ( guids.isEmpty() )
   {
      note( tr( "No project is associated with the selected runs" ) );
      return true;
   }

   if ( guids.size() > 1 )
      note( tr( "The selected runs belong to %1 projects; all of them are"
                " exported" ).arg( guids.size() ) );

   for ( int ii = 0; ii < guids.size(); ii++ )
      if ( ! addProject( guids[ ii ], ids[ ii ], error ) )  return false;

   return true;
}

bool US_DataPubExporter::addProject( const QString& guid, const QString& id,
                                     QString& error )
{
   if ( mani.contains( US_DataPub::Project, guid ) )  return true;

   US_Project project;
   QString    lookup = guid;
   int        status;

   if ( catalog.isDb() )
   {
      IUS_DB2* dbase     = catalog.db();
      int      projectID = id.toInt();

      if ( projectID < 1 )
      {
         QStringList query;
         query << "get_projectID_from_GUID" << guid;
         dbase->query( query );

         if ( dbase->lastErrno() != IUS_DB2::OK  &&
              dbase->lastErrno() != IUS_DB2::NOROWS )
         {
            error = tr( "The project %1 could not be looked up: %2" )
                    .arg( guid ).arg( dbase->lastError() );
            return false;
         }

         if ( dbase->next() )
            projectID = dbase->value( 0 ).toString().toInt();
      }

      if ( projectID < 1 )
      {
         error = tr( "The project %1 is not in the database" ).arg( guid );
         return false;
      }

      status = project.readFromDB( projectID, dbase );
   }

   else
      status = project.readFromDisk( lookup );

   if ( status != IUS_DB2::OK  ||  project.projectGUID != guid )
   {
      error = tr( "The project %1 could not be read (status %2)" )
              .arg( guid ).arg( status );

      if ( ! catalog.isDb() )
         error += tr( "; no project file in %1 has that GUID.  To export"
                      " the runs without their project, leave the project"
                      " out (--no-project on the command line)" )
                  .arg( US_Settings::dataDir() + "/projects" );

      return false;
   }

   US_DataPubEntity entity( US_DataPub::Project );
   entity.id      = QString::number( project.projectID );
   entity.guid    = project.projectGUID;
   entity.name    = project.projectDesc;
   entity.payload = US_DataPub::payloadDir( US_DataPub::Project ) + "/"
                    + project.projectGUID + ".xml";

   QString staged = bundle.stagedPath( entity.payload );

   if ( staged.isEmpty()  ||  ! project.saveToFile( staged ) )
   {
      error = tr( "The project %1 could not be staged" ).arg( guid );
      return false;
   }

   if ( ! finishEntity( entity, staged, error ) )  return false;

   mani.add( entity );
   note( tr( "Project: %1" ).arg( entity.name ) );

   return true;
}

// ---------------------------------------------------------------- experiment

/* The triples the experiment XML of a database run describes.

   This is what US_ConvertIO's raw-data reader builds before it writes the
   XML, without downloading any data into the results directory: the
   catalog already knows each triple's GUID, file name and solution.
*/
bool US_DataPubExporter::buildTriplesFromDb(
      const US_DataPubCatalog::Run& run,
      QList< US_Convert::TripleInfo >& triples, QString& error )
{
   triples.clear();

   IUS_DB2*      dbase   = catalog.db();
   const QString letters = US_Util::channel_letters();
   QStringList   query;

   // Cell/channel/centerpiece assignments of the experiment
   QStringList cellNames;
   QStringList chanNames;
   QStringList cpIDs;

   query << "all_cell_experiments" << run.id;
   dbase->query( query );

   if ( dbase->lastErrno() != IUS_DB2::OK  &&
        dbase->lastErrno() != IUS_DB2::NOROWS )
   {
      error = tr( "The cell assignments of run %1 could not be read: %2" )
              .arg( run.runID ).arg( dbase->lastError() );
      return false;
   }

   while ( dbase->next() )
   {
      int chanx = qBound( 0, dbase->value( 3 ).toInt(), letters.size() - 1 );

      cellNames << dbase->value( 2 ).toString();
      chanNames << QString( letters[ chanx ] );
      cpIDs     << dbase->value( 4 ).toString();
   }

   QMap< int, US_Solution > solutions;

   for ( int ii = 0; ii < run.raws.size(); ii++ )
   {
      const US_DataPubCatalog::Raw& raw = run.raws[ ii ];

      US_Convert::TripleInfo triple;
      US_Util::uuid_parse( raw.guid, (unsigned char*)triple.tripleGUID );

      triple.tripleFilename = raw.filename;
      triple.tripleID       = raw.id.toInt();
      triple.excluded       = false;

      QStringList parts = triple.tripleFilename.split( "." );

      if ( parts.size() < 6 )
      {
         error = tr( "The raw data file name \"%1\" is not understood" )
                 .arg( triple.tripleFilename );
         return false;
      }

      QString runType   = parts[ 1 ];
      QString cell      = parts[ 2 ];
      QString channel   = parts[ 3 ];
      QString wl        = ( runType == "WA" )
                          ? QString::number( parts[ 4 ].toDouble() / 1000.0 )
                          : parts[ 4 ];
      triple.tripleDesc = cell + " / " + channel + " / " + wl;

      int cellx = -1;

      for ( int jj = 0; jj < cellNames.size(); jj++ )
      {
         if ( cellNames[ jj ] != cell  ||  chanNames[ jj ] != channel )
            continue;

         cellx = jj;
         break;
      }

      // A channel the cell table does not describe has no centerpiece; it
      // is not given some other channel's
      if ( cellx < 0 )
         note( tr( "Run %1 records no centerpiece for cell %2, channel %3" )
               .arg( run.runID ).arg( cell ).arg( channel ) );

      triple.centerpiece = ( cellx < 0 ) ? 0 : cpIDs[ cellx ].toInt();

      // The solutions are only needed when they travel too; an export of
      // the experiment alone names what it can and goes on without them
      bool needed = ( exp_scope >= US_DataPub::ScopeSolutions );
      int  solID  = raw.solutionID.toInt();

      if ( solID < 1 )
      {
         if ( needed )
            return runFault( error, tr( "The raw data %1 names no solution" )
                                    .arg( raw.filename ) );

         warn( tr( "the raw data %1 names no solution; the"
                   " experiment XML names none for it" ).arg( raw.filename ) );
      }

      else if ( ! solutions.contains( solID ) )
      {
         US_Solution solution;
         int status = solution.readFromDB( solID, dbase );

         if ( status != IUS_DB2::OK )
         {
            QString why = tr( "The solution %1 of %2 could not be read: %3" )
                          .arg( solID ).arg( raw.filename )
                          .arg( US_Solution::readErrorText( status,
                                dbase->lastError() ) );

            if ( needed )
            {
               error     = why;
               run_fault = ( status == IUS_DB2::NO_SOLUTION  ||
                             status == IUS_DB2::NO_BUFFER    ||
                             status == IUS_DB2::NO_ANALYTE );
               return false;
            }

            warn( tr( "%1; the experiment XML names no solution"
                      " for it" ).arg( why ) );
            solution = US_Solution();
         }

         solutions.insert( solID, solution );
      }

      if ( solID > 0 )
         triple.solution = solutions.value( solID );

      triples << triple;
   }

   error.clear();

   return true;
}

/* Read the experiment record of a database run.

   Only read: the RI intensity profile is not cached in the user's results
   directory, as an interactive read would; the export stages it from the
   record itself.
*/
bool US_DataPubExporter::readExperimentDb(
      const US_DataPubCatalog::Run& run, US_Experiment& exper,
      QVector< US_SimulationParameters::SpeedProfile >& speedsteps,
      QString& error )
{
   if ( catalog.db() == nullptr )
   {
      error = tr( "No database connection" );
      return false;
   }

   // The run's own experiment, should the investigator have another one of
   // the run ID
   ExperimentRowDb dbase( catalog.db(), run.id.toInt() );

   int status = exper.readFromDB( run.runID, &dbase, speedsteps,
                                  QString(), false, false );

   if ( status != IUS_DB2::OK )
   {
      error = tr( "The experiment of run %1 could not be read (status %2): %3" )
              .arg( run.runID ).arg( status )
              .arg( catalog.db()->lastError() );
      return false;
   }

   return true;
}

QByteArray US_DataPubExporter::storedRiProfile(
      const US_DataPubCatalog::Run& run )
{
   IUS_DB2*    dbase = catalog.db();
   QStringList query;

   if ( dbase == nullptr )  return QByteArray();

   query << "get_experiment_info_by_runID" << run.runID
         << QString::number( US_Settings::us_inv_ID() );

   // Every experiment of the run ID comes back; column 1 is its ID
   ExperimentRowDb rows( dbase, run.id.toInt() );
   rows.query( query );

   if ( rows.lastErrno() != IUS_DB2::OK  ||  ! rows.next() )
      return QByteArray();

   // Column 16 is the RIProfile of the experiment row
   QVariant value = dbase->value( 16 );

   return ( value.userType() == QMetaType::QByteArray )
          ? value.toByteArray() : value.toString().toUtf8();
}

/* Stage an RI intensity profile, when it is one an import can read.

   An import refuses a bundle whose profile does not parse, so a profile
   that is empty or broken is left out with a warning rather than carried.
*/
bool US_DataPubExporter::stageRiProfile( const US_DataPubCatalog::Run& run,
                                         const QByteArray& xml,
                                         const QString& rel, QString& error )
{
   QString why;

   if ( ! US_DataPubRecords::riProfileIsUsable( xml, &why ) )
   {
      warn( tr( "the RI intensity profile of run %1 is left out:"
                " %2" ).arg( run.runID ).arg( why ) );
      error.clear();
      return false;
   }

   QString   staged = bundle.stagedPath( rel );
   QSaveFile file( staged );

   if ( staged.isEmpty()  ||  ! file.open( QIODevice::WriteOnly )  ||
        file.write( xml ) != xml.size()  ||  ! file.commit() )
   {
      error = tr( "The RI intensity profile of run %1 could not be staged" )
              .arg( run.runID );
      return false;
   }

   error.clear();

   return true;
}

/* Stage the experiment XML of a disk run.

   The XML names a dataset for every triple the run was converted with,
   but what the bundle carries is the triples that are on disk now and
   were selected: run.raws.  A dataset naming any other triple -- one that
   was deselected, or whose .auc file is gone -- is left out, so that the
   bundle does not name triples, and their solutions, it does not carry.
   When nothing has to go, the file is copied as it is.
*/
bool US_DataPubExporter::stageExperimentXml(
      const US_DataPubCatalog::Run& run, const QString& source,
      const QString& staged, QString& error )
{
   QSet< QString > kept;

   // GUIDs are compared without regard to case: the XML and the raw data
   // files are written by different programs
   for ( int ii = 0; ii < run.raws.size(); ii++ )
      kept.insert( run.raws[ ii ].guid.toLower() );

   QStringList dropped = dropped_raws.value( run.runID );

   QFile input( source );

   if ( ! input.open( QIODevice::ReadOnly ) )
   {
      error = tr( "The experiment XML file %1 cannot be read" ).arg( source );
      return false;
   }

   // ---- which datasets go ---------------------------------------------
   QSet< QString > leave;       // GUIDs of the datasets left out
   int             noGuid = 0;  // Datasets that name no GUID

   {
      QXmlStreamReader xml( &input );

      while ( ! xml.atEnd() )
      {
         xml.readNext();

         if ( ! xml.isStartElement()  ||  xml.name().toString() != "dataset" )
            continue;

         QString guid = xml.attributes().value( "guid" ).toString();

         if ( guid.isEmpty() )
            noGuid++;
         else if ( ! kept.contains( guid.toLower() ) )
            leave.insert( guid );
      }

      if ( xml.hasError() )
      {
         error = tr( "The experiment XML file %1 is not well-formed: %2" )
                 .arg( source ).arg( xml.errorString() );
         return false;
      }
   }

   // A dataset without a GUID cannot be told apart from the others, so
   // the deselected triples cannot be taken out of such a file
   if ( noGuid > 0  &&  ! dropped.isEmpty() )
      return runFault( error, tr( "The experiment XML of run %1 does not"
                                  " describe every triple by its GUID, so the"
                                  " deselected ones cannot be left out of it;"
                                  " export all triples of the run instead" )
                              .arg( run.runID ) );

   if ( leave.isEmpty() )
   {
      input.close();
      return copyPayload( source, staged, error );
   }

   // ---- copy everything else --------------------------------------------
   input.seek( 0 );

   QSaveFile output( staged );

   if ( ! output.open( QIODevice::WriteOnly ) )
   {
      error = tr( "Cannot stage the experiment XML of run %1" )
              .arg( run.runID );
      return false;
   }

   QXmlStreamReader xml( &input );
   QXmlStreamWriter out( &output );
   out.setAutoFormatting( true );

   int skipDepth = 0;

   while ( ! xml.atEnd() )
   {
      xml.readNext();

      if ( skipDepth > 0 )
      {
         if ( xml.isStartElement() )  skipDepth++;
         if ( xml.isEndElement() )    skipDepth--;
         continue;
      }

      if ( xml.isStartElement()  &&  xml.name().toString() == "dataset"  &&
           leave.contains( xml.attributes().value( "guid" ).toString() ) )
      {
         skipDepth = 1;
         continue;
      }

      // Whitespace is re-made by the writer's own formatting
      if ( xml.isWhitespace() )  continue;

      out.writeCurrentToken( xml );
   }

   input.close();

   if ( xml.hasError()  ||  out.hasError() )
   {
      output.cancelWriting();
      error = tr( "The experiment XML of run %1 could not be staged" )
              .arg( run.runID );
      return false;
   }

   if ( ! output.commit() )
   {
      error = tr( "Cannot stage the experiment XML of run %1" )
              .arg( run.runID );
      return false;
   }

   int missing = 0;

   for ( auto it = leave.constBegin(); it != leave.constEnd(); ++it )
      if ( ! dropped.contains( *it, Qt::CaseInsensitive ) )  missing++;

   if ( leave.size() > missing )
      note( tr( "Run %1: %2 deselected triple(s) left out of the experiment"
                " XML" ).arg( run.runID ).arg( leave.size() - missing ) );

   if ( missing > 0 )
      warn( tr( "run %1: %2 triple(s) the experiment XML names have"
                " no raw data file and are left out of it" )
            .arg( run.runID ).arg( missing ) );

   return true;
}

bool US_DataPubExporter::addExperiment( const US_DataPubCatalog::Run& run,
                                        const US_DataPubCatalog::ExpInfo& info,
                                        QString& error )
{
   US_DataPubEntity entity( US_DataPub::Experiment );
   entity.id   = info.expID.isEmpty() ? run.id : info.expID;
   entity.guid = info.expGUID.isEmpty() ? run.guid : info.expGUID;
   entity.name = run.runID;
   entity.attrs.insert( "label",   info.label.isEmpty() ? run.label
                                                        : info.label );
   entity.attrs.insert( "expType", info.expType.isEmpty() ? run.expType
                                                          : info.expType );

   // The columns NULL in the source's row, which new_experiment would store
   // as '' (a disk store cannot tell NULL from empty, and names none)
   if ( ! info.nullFields.isEmpty() )
      entity.attrs.insert( "nullFields", info.nullFields.join( " " ) );
   if ( mani.contains( US_DataPub::Project, info.projectGUID ) )
      entity.setDepend( US_DataPub::Project, info.projectGUID );

   else if ( ! info.projectGUID.isEmpty() )
   {  // The project is not in the bundle, so it is not a dependency the
      // import can resolve; it is recorded for information instead.
      entity.attrs.insert( "projectGUID", info.projectGUID );
      entity.attrs.insert( "projectDescription", info.projectDesc );
   }

   entity.setDepend( US_DataPub::RotorCalibration,
                     cal_guids.value( info.runID, QString() ) );

   if ( entity.guid.isEmpty() )
      return runFault( error, tr( "Run %1 has no experiment GUID and cannot"
                                  " be exported" ).arg( run.runID ) );

   QString runType = runTypeOf( run );
   QString expDir  = US_DataPub::payloadDir( US_DataPub::Experiment );
   QString ripName = run.runID + ".RIProfile.xml";

   entity.filename = run.runID + "." + runType + ".xml";
   entity.payload  = expDir + "/" + entity.filename;
   entity.attrs.insert( "runType", runType );

   QString staged = bundle.stagedPath( entity.payload );

   if ( staged.isEmpty() )
   {
      error = tr( "Run %1 cannot be staged" ).arg( run.runID );
      return false;
   }

   if ( ! catalog.isDb() )
   {
      QString source = US_DataPubCatalog::expFilePath( run );

      if ( QFileInfo( source ).fileName() != entity.filename )
         source = run.dirPath + "/" + entity.filename;

      if ( ! stageExperimentXml( run, source, staged, error ) )
         return false;

      // The RI intensity profile an RI run is reduced with
      QString ripSource = run.dirPath + "/" + ripName;
      QFile   ripFile( ripSource );

      if ( ripFile.exists() )
      {
         QString    ripRel = expDir + "/" + ripName;
         QByteArray xml;

         if ( ripFile.size() > US_DataPubManifest::maxManifestBytes  ||
              ! ripFile.open( QIODevice::ReadOnly ) )
            warn( tr( "the RI intensity profile %1 cannot be read"
                      " and is left out" ).arg( ripSource ) );

         else
         {
            xml = ripFile.readAll();
            ripFile.close();

            if ( stageRiProfile( run, xml, ripRel, error ) )
               entity.attrs.insert( "riProfilePayload", ripRel );

            else if ( ! error.isEmpty() )
               return false;
         }
      }

      else if ( runType == "RI" )
         note( tr( "Run %1 is RI data without an intensity profile" )
               .arg( run.runID ) );
   }

   else
   {
      US_Experiment              exper;
      QVector< US_SimulationParameters::SpeedProfile > speedsteps;

      if ( ! readExperimentDb( run, exper, speedsteps, error ) )  return false;

      if ( ! exper.expGUID.isEmpty()  &&  exper.expGUID != entity.guid )
         return runFault( error, tr( "The experiment record of run %1 has the"
                                     " GUID %2, the catalog %3" )
                                 .arg( run.runID ).arg( exper.expGUID )
                                 .arg( entity.guid ) );

      if ( QString( exper.opticalSystem ) != runType  &&
           ! QString( exper.opticalSystem ).isEmpty() )
         note( tr( "Run %1: the experiment record says optical system %2,"
                   " the data files %3; the files are followed" )
               .arg( run.runID ).arg( QString( exper.opticalSystem ) )
               .arg( runType ) );

      QList< US_Convert::TripleInfo > triples;

      if ( ! buildTriplesFromDb( run, triples, error ) )  return false;

      QString dirPath = QFileInfo( staged ).absolutePath();

      if ( exper.saveToDisk( triples, runType, run.runID, dirPath + "/",
                             speedsteps ) != US_Convert::OK  ||
           ! QFile::exists( staged ) )
      {
         error = tr( "The experiment XML of run %1 could not be staged" )
                 .arg( run.runID );
         return false;
      }

      if ( exper.expGUID != entity.guid )
         return runFault( error, tr( "The experiment GUID of run %1 is not a"
                                     " valid GUID" ).arg( run.runID ) );

      // The RI intensity profile is part of the experiment record in the
      // database; it travels as a file of its own, as on disk
      if ( QString( exper.opticalSystem ) == "RI"  &&
           ! exper.RIProfile.isEmpty() )
      {
         QString ripRel = expDir + "/" + ripName;

         // The profile as the record stores it, byte for byte; the reader
         // keeps only the values, which writing them again rounds to six
         // digits.  Only a stored profile that cannot be used is remade.
         QByteArray ripXml = storedRiProfile( run );

         if ( ! US_DataPubRecords::riProfileIsUsable( ripXml ) )
            ripXml = exper.riProfileXml();

         if ( stageRiProfile( run, ripXml, ripRel, error ) )
            entity.attrs.insert( "riProfilePayload", ripRel );

         else if ( ! error.isEmpty() )
            return false;
      }

      else if ( QString( exper.opticalSystem ) == "RI" )
         note( tr( "Run %1 is RI data without an intensity profile" )
               .arg( run.runID ) );
   }

   if ( ! tagCalibration( staged, cal_guids.value( info.runID ), error ) )
      return false;

   // An import refuses an experiment XML that names another run or GUID
   // than its manifest entry -- a run directory renamed by hand, say
   if ( ! checkExperimentXml( staged, run.runID, entity.guid, error ) )
      return runFault( error, tr( "Run %1 cannot be exported: %2" )
                              .arg( run.runID ).arg( error ) );

   if ( ! finishEntity( entity, staged, error ) )  return false;

   mani.add( entity );
   note( tr( "Experiment: %1" ).arg( run.runID ) );

   return true;
}

// ------------------------------------------------------------------ raw data

bool US_DataPubExporter::addRawData( const US_DataPubCatalog::Run& run,
                                     const US_DataPubCatalog::ExpInfo& info,
                                     QString& error )
{
   for ( int ii = 0; ii < run.raws.size(); ii++ )
   {
      const US_DataPubCatalog::Raw& raw = run.raws[ ii ];
      QString channelKey = channel_key( raw );
      QString solGUID    = raw_solutions.value( raw.guid );

      if ( raw.guid.isEmpty() )
         return runFault( error, tr( "The raw data file %1 has no GUID and"
                                     " cannot be exported" )
                                 .arg( raw.filename ) );

      if ( solGUID.isEmpty() )
         return runFault( error, tr( "The raw data %1 has no solution in the"
                                     " bundle" ).arg( raw.filename ) );

      US_DataPubEntity entity( US_DataPub::RawData );
      entity.id       = raw.id;
      entity.guid     = raw.guid;
      entity.filename = raw.filename;
      entity.name     = raw.filename;
      entity.payload  = US_DataPub::payloadDir( US_DataPub::RawData ) + "/"
                        + run.runID + "/" + raw.filename;
      entity.attrs.insert( "runID",    run.runID );
      entity.attrs.insert( "triple",   raw.triple );
      entity.attrs.insert( "dataType", raw.dataType );
      entity.attrs.insert( "centerpieceID",
                           info.tripleCenterpieceIDs.value( channelKey ) );
      entity.setDepend( US_DataPub::Experiment, run.guid );
      entity.setDepend( US_DataPub::Solution, solGUID );

      // The row's label and comment, which the .auc file does not hold
      if ( catalog.isDb()  &&  raw.id.toInt() > 0 )
      {
         QList< QVariant > row;

         if ( ! rowColumns( QStringList() << "get_rawData" << raw.id,
                            QList< int >() << 1 << 3, row, error ) )
            return false;

         if ( ! row.isEmpty() )
         {
            entity.attrs.insert( "label",   row[ 0 ].toString() );
            entity.attrs.insert( "comment", row[ 1 ].toString() );
         }
      }

      QString staged = bundle.stagedPath( entity.payload );

      if ( staged.isEmpty() )
      {
         error = tr( "The raw data %1 cannot be staged" ).arg( raw.filename );
         return false;
      }

      if ( catalog.isDb() )
      {
         QString why;
         int     status = US_ConvertIO::downloadRawDataBlob(
                          catalog.db(), raw.id.toInt(), staged, why );

         if ( status != IUS_DB2::OK )
         {
            error = tr( "The raw data record %1 could not be downloaded"
                        " (status %2): %3" ).arg( raw.filename )
                    .arg( status ).arg( why );
            return false;
         }
      }

      else if ( ! copyPayload( raw.path, staged, error ) )
         return false;

      // An import refuses a payload whose GUID is not its entry's, so
      // a record that does not hold what the catalog says stops here
      if ( ! checkRawGuid( staged, raw.guid, error ) )
         return runFault( error, tr( "The raw data %1: %2" )
                                 .arg( raw.filename ).arg( error ) );

      if ( ! finishEntity( entity, staged, error ) )  return false;

      mani.add( entity );
   }

   if ( ! run.raws.isEmpty() )
      note( tr( "Raw data: %1 triples of run %2" )
            .arg( run.raws.size() ).arg( run.runID ) );

   return true;
}

// ---------------------------------------------------------------- time state

/* The time state of a run is a record of its own, with an identity of its
   own: a GUID derived from the experiment's, so that exporting the run
   twice gives it the same one.
*/
bool US_DataPubExporter::addTimeState( const US_DataPubCatalog::Run& run,
                                      QString& error )
{
   QString workDir = bundle.workPath() + "/timestate/" + run.runID;
   QString tmstPath;
   QString xdefPath;
   QString tmstID;

   US_DataPubCatalog::TimeStateStatus status =
      catalog.timeState( run, workDir, true, tmstPath, xdefPath, tmstID,
                         error );

   if ( status == US_DataPubCatalog::TimeStateNone )
   {
      error.clear();
      return true;                 // A run without a time state is normal
   }

   // One that is there but incomplete is the run's own fault, as a channel
   // without its solution is; one that cannot be read is the source's
   if ( status == US_DataPubCatalog::TimeStateBroken )
   {
      run_fault = true;
      return false;
   }

   if ( status == US_DataPubCatalog::TimeStateFailed )  return false;

   QString dir = US_DataPub::payloadDir( US_DataPub::TimeState ) + "/"
                 + run.runID + "/";

   US_DataPubEntity entity( US_DataPub::TimeState );
   entity.id       = tmstID;
   entity.guid     = US_DataPub::derivedGuid( "timeState:" + run.guid );
   entity.filename = QFileInfo( tmstPath ).fileName();
   entity.name     = entity.filename;
   entity.payload  = dir + entity.filename;
   entity.attrs.insert( "runID", run.runID );
   entity.attrs.insert( "definitionsPayload",
                        dir + QFileInfo( xdefPath ).fileName() );
   entity.setDepend( US_DataPub::Experiment, run.guid );

   QString staged = bundle.stagedPath( entity.payload );

   if ( ! copyPayload( tmstPath, staged, error ) )  return false;

   if ( ! copyPayload( xdefPath, bundle.stagedPath(
                       entity.attrs.value( "definitionsPayload" ) ), error ) )
      return false;

   if ( ! finishEntity( entity, staged, error ) )  return false;

   QDir( workDir ).removeRecursively();

   mani.add( entity );
   note( tr( "Time state: %1" ).arg( run.runID ) );

   return true;
}

// --------------------------------------------------------- rotor calibration

bool US_DataPubExporter::addCalibration(
      const US_DataPubCatalog::ExpInfo& info, QString& error )
{
   int     calID   = info.calibrationID.toInt();
   QString calGUID = info.calibrationGUID;

   US_Rotor::RotorCalibration calibration;
   US_Rotor::Status           status = US_Rotor::NOT_FOUND;

   if ( catalog.isDb() )
   {
      if ( calID > 0 )
         status = calibration.readDB( calID, catalog.db() );
   }

   else
   {
      if ( calID > 0 )
         status = calibration.readDisk( calID );

      // A disk store the calibration was imported into gives it no ID of
      // its own (-1), and another calibration may have taken the ID: the
      // GUID the experiment XML names is what says which one it is
      US_Rotor::RotorCalibration byGuid;

      bool otherByID = status == US_Rotor::ROTOR_OK  &&
                       US_DataPub::guidIsUsable( calGUID )  &&
                       US_DataPubRecords::calibrationGuid( calibration )
                          != calGUID;

      if ( US_DataPub::guidIsUsable( calGUID )  &&
           ( status != US_Rotor::ROTOR_OK  ||  otherByID )  &&
           findDiskCalibration( calGUID, byGuid ) )
      {
         calibration = byGuid;
         status      = US_Rotor::ROTOR_OK;
      }

      // The calibration of the ID is another one than the run was made
      // with, and the one it was made with is not there: its coefficients
      // would be passed off as the run's
      else if ( otherByID )
         return runFault( error, tr( "Run %1 cannot be exported: it was"
                                     " made with the rotor calibration %2,"
                                     " which is not in the local rotor"
                                     " directory; the calibration %3 there"
                                     " has the GUID %4" )
                                 .arg( info.runID ).arg( calGUID )
                                 .arg( calID )
                                 .arg( US_DataPubRecords::calibrationGuid(
                                          calibration ) ) );
   }

   if ( calID < 1  &&  status == US_Rotor::NOT_FOUND )
   {
      warn( tr( "run %1 names no rotor calibration, so none is"
                " exported with it" ).arg( info.runID ) );
      return true;
   }

   // A calibration the run names that is not there is the run's fault, as
   // a solution that is not there is; one that cannot be read is not
   if ( status == US_Rotor::NOT_FOUND )
      return runFault( error, tr( "Run %1 cannot be exported: its rotor"
                                  " calibration %2 is not in the %3" )
                              .arg( info.runID )
                              .arg( calID > 0 ? QString::number( calID )
                                              : calGUID )
                              .arg( catalog.isDb() ? tr( "database" )
                                    : tr( "local rotor directory" ) ) );

   if ( status != US_Rotor::ROTOR_OK )
   {
      error = tr( "The rotor calibration %1 of run %2 could not be read"
                  " (status %3)" ).arg( calID ).arg( info.runID )
              .arg( int( status ) );
      return false;
   }

   // An old calibration without a GUID gets one derived from what it is,
   // the same every time it is exported
   if ( calibration.rotorGUID.isEmpty() )
      calibration.rotorGUID = info.rotorGUID;

   calibration.GUID = US_DataPubRecords::calibrationGuid( calibration );

   cal_guids.insert( info.runID, calibration.GUID );

   if ( mani.contains( US_DataPub::RotorCalibration, calibration.GUID ) )
      return true;

   US_DataPubEntity entity( US_DataPub::RotorCalibration );
   entity.id      = QString::number( calibration.ID );
   entity.guid    = calibration.GUID;
   entity.name    = calibration.label;
   entity.payload = US_DataPub::payloadDir( US_DataPub::RotorCalibration )
                    + "/" + calibration.GUID + ".xml";
   entity.attrs.insert( "rotorGUID",   calibration.rotorGUID );
   entity.attrs.insert( "rotorSerial", info.rotorSerial );
   entity.attrs.insert( "rotorName",   info.rotorName );
   entity.attrs.insert( "coeff1",
                        QString::number( calibration.coeff1, 'g', 17 ) );
   entity.attrs.insert( "coeff2",
                        QString::number( calibration.coeff2, 'g', 17 ) );

   // The payload dates the calibration by the day; the database row has
   // the instant, which an import into a database keeps
   QString dated;

   if ( catalog.isDb()  &&  ! calibrationInstant( calID, dated, error ) )
      return false;

   if ( ! dated.isEmpty() )
      entity.attrs.insert( "dateUpdated", dated );

   QString staged = bundle.stagedPath( entity.payload );

   if ( staged.isEmpty()  ||
        ! US_DataPubRecords::writeCalibration( calibration, staged ) )
   {
      error = tr( "The rotor calibration %1 could not be staged" )
              .arg( calibration.GUID );
      return false;
   }

   if ( ! finishEntity( entity, staged, error ) )  return false;

   mani.add( entity );
   note( tr( "Rotor calibration: %1" )
         .arg( entity.name.isEmpty() ? entity.guid : entity.name ) );

   return true;
}

/* The instant a database calibration was last updated, in UTC as a bundle
   carries it ("2024-03-01T13:45:10Z"), or nothing where the row has none.
   get_rotor_calibration_info gives dateUpdated (a TIMESTAMP column) as
   the wall time of the session's time zone.  The session is put on UTC
   for the call, so that the wall time is the instant itself: in a zone
   with daylight saving time the hour of a fall-back is read twice, and
   its wall time names two instants.  The session's zone is put back
   afterwards.  Only a zone that cannot be read or named, or a server that
   refuses the change, leaves the session as it is; the wall time is then
   turned back into the instant by the server (UNIX_TIMESTAMP()), which
   takes the later of two in a fall-back hour.
   Fails only when the session's zone cannot be put back, which would
   change how the rest of the export reads the database.
*/
bool US_DataPubExporter::calibrationInstant( int calID, QString& instant,
                                             QString& error )
{
   instant.clear();

   IUS_DB2* dbase = catalog.db();

   if ( dbase == nullptr  ||  calID < 1 )  return true;

   static const QRegularExpression safe( "^[A-Za-z0-9_/+:.-]{1,64}$" );

   auto zoneNow = [ dbase ]( void ) -> QString
   {
      dbase->rawQuery( "SELECT @@session.time_zone" );

      return ( dbase->lastErrno() == IUS_DB2::OK  &&  dbase->next() )
             ? dbase->value( 0 ).toString().trimmed() : QString();
   };

   QString zone  = zoneNow();
   bool    onUtc = ( zone == "+00:00" );
   bool    moved = false;

   if ( ! onUtc  &&  safe.match( zone ).hasMatch() )
   {
      dbase->rawQuery( "SET time_zone = '+00:00'" );
      moved = ( dbase->lastErrno() == IUS_DB2::OK );
      onUtc = moved  &&  zoneNow() == "+00:00";
   }

   QStringList query;
   query << "get_rotor_calibration_info" << QString::number( calID );
   dbase->query( query );

   // "yyyy-MM-dd hh:mm:ss", or nothing for NULL
   QString text;

   if ( dbase->lastErrno() == IUS_DB2::OK  &&  dbase->next() )
   {
      text = dbase->value( 7 ).toString().trimmed().left( 19 );
      text.replace( 'T', ' ' );
   }

   // The session's own zone again, before anything else is read
   if ( moved )
   {
      dbase->rawQuery( "SET time_zone = '" + zone + "'" );

      QString failure = ( dbase->lastErrno() != IUS_DB2::OK )
                        ? dbase->lastError() : QString();

      QString back = failure.isEmpty() ? zoneNow() : QString();

      if ( failure.isEmpty()  &&  back != zone )
         failure = ! back.isEmpty()
                   ? tr( "the session has the zone %1" ).arg( back )
                   : ( dbase->lastErrno() != IUS_DB2::OK )
                     ? dbase->lastError()
                     : tr( "its zone could not be read" );

      if ( ! failure.isEmpty() )
      {
         error = tr( "The session time zone of the database could not be"
                     " set back to %1 after the rotor calibration %2 was"
                     " read: %3" ).arg( zone ).arg( calID ).arg( failure );
         return false;
      }
   }

   // Only digits, dashes, colons and a space go into a statement
   static const QRegularExpression shape(
         "^[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2}:[0-9]{2}$" );

   if ( ! shape.match( text ).hasMatch() )  return true;

   qint64 seconds = 0;

   if ( onUtc )
   {
      QDateTime when = QDateTime::fromString( text, "yyyy-MM-dd hh:mm:ss" );
      when.setTimeZone( QTimeZone::utc() );

      if ( when.isValid() )  seconds = when.toSecsSinceEpoch();
   }

   else
   {
      dbase->rawQuery( "SELECT UNIX_TIMESTAMP( '" + text + "' )" );

      bool ok = false;
      seconds = dbase->next() ? dbase->value( 0 ).toLongLong( &ok ) : 0;

      if ( ! ok )  seconds = 0;
   }

   if ( seconds < 1 )  return true;

   instant = QLocale::c().toString(
                QDateTime::fromSecsSinceEpoch( seconds, QTimeZone::utc() ),
                "yyyy-MM-dd'T'hh:mm:ss'Z'" );
   return true;
}

bool US_DataPubExporter::findDiskCalibration( const QString& guid,
      US_Rotor::RotorCalibration& calibration )
{
   QString     dir   = US_Settings::dataDir() + "/rotors";
   QStringList names = QDir( dir ).entryList( QStringList( "C*.xml" ),
                                              QDir::Files, QDir::Name );

   for ( int ii = 0; ii < names.size(); ii++ )
   {
      US_Rotor::RotorCalibration found;

      if ( US_DataPubRecords::readCalibration( dir + "/" + names[ ii ], found )
           &&  US_DataPubRecords::calibrationGuid( found ) == guid )
      {
         calibration = found;
         return true;
      }
   }

   return false;
}

/* The experiment XML names the rotor calibration by its ID, which only
   means something in the store the run comes from: a disk store the bundle
   is imported into gives the calibration none.  So the staged XML names
   its GUID as well, in the same element, which US_Experiment ignores and
   an export from that store reads (ExpInfo::calibrationGUID).
*/
bool US_DataPubExporter::tagCalibration( const QString& path,
                                         const QString& calGUID,
                                         QString& error )
{
   if ( calGUID.isEmpty() )  return true;

   QFile file( path );

   if ( ! file.open( QIODevice::ReadOnly ) )
   {
      error = tr( "The staged experiment XML %1 cannot be read" ).arg( path );
      return false;
   }

   QString text = QString::fromUtf8( file.readAll() );
   file.close();

   // The element is written by US_Experiment, once, with attributes only
   QRegularExpression      rx( "<calibration\\b([^>]*?)(/?)>" );
   QRegularExpressionMatch match = rx.match( text );

   if ( ! match.hasMatch()  ||
        rx.match( text, match.capturedEnd( 0 ) ).hasMatch() )
      return true;                 // None, or not one: nothing to name

   QString attrs = match.captured( 1 );
   attrs.remove( QRegularExpression( "\\s+guid\\s*=\\s*(\"[^\"]*\"|'[^']*')" ) );

   QString tag = "<calibration" + attrs + " guid=\"" + calGUID + "\""
                 + match.captured( 2 ) + ">";

   text.replace( match.capturedStart( 0 ), match.capturedLength( 0 ), tag );

   QSaveFile  out( path );
   QByteArray bytes = text.toUtf8();

   if ( ! out.open( QIODevice::WriteOnly )  ||
        out.write( bytes ) != bytes.size()  ||  ! out.commit() )
   {
      error = tr( "The staged experiment XML %1 cannot be written" )
              .arg( path );
      return false;
   }

   return true;
}

// -------------------------------------------------------------- centerpieces

/* The centerpieces of the triples that are exported, and of no others.
   The centerpiece table is read once per export.
*/
bool US_DataPubExporter::addCenterpieces( const US_DataPubCatalog::Run& run,
                                          const US_DataPubCatalog::ExpInfo& info,
                                          QString& error )
{
   QStringList serials;

   for ( int ii = 0; ii < run.raws.size(); ii++ )
   {
      QString serial = info.tripleCenterpieceIDs.value(
                       channel_key( run.raws[ ii ] ) );

      if ( serial.isEmpty()  ||  serial.toInt() < 1 )
         continue;

      if ( ! serials.contains( serial ) )  serials << serial;
   }

   if ( serials.isEmpty() )  return true;

   if ( ! cp_loaded )
   {
      if ( ! US_AbstractCenterpiece::read_centerpieces( catalog.db(),
                                                        cp_table ) )
      {
         error = tr( "The centerpiece table could not be read, so the"
                     " centerpieces of run %1 cannot be exported" )
                 .arg( run.runID );
         return false;
      }

      cp_loaded = true;
   }

   for ( int ii = 0; ii < serials.size(); ii++ )
   {
      int serial = serials[ ii ].toInt();
      int found  = -1;

      for ( int jj = 0; jj < cp_table.size(); jj++ )
         if ( cp_table[ jj ].serial_number == serial )  found = jj;

      // A table that cannot be read is the source's failure; a run naming
      // a centerpiece the table does not have is the run's own
      if ( found < 0 )
         return runFault( error, tr( "Centerpiece %1 of run %2 is not in the"
                                     " centerpiece table" ).arg( serial )
                                 .arg( run.runID ) );

      const US_AbstractCenterpiece& centerpiece = cp_table[ found ];
      QString guid = US_DataPubRecords::centerpieceGuid( centerpiece );

      if ( mani.contains( US_DataPub::Centerpiece, guid ) )  continue;

      US_DataPubEntity entity( US_DataPub::Centerpiece );
      entity.id      = QString::number( centerpiece.serial_number );
      entity.guid    = guid;
      entity.name    = centerpiece.name;
      entity.payload = US_DataPub::payloadDir( US_DataPub::Centerpiece )
                       + "/centerpiece_" + entity.id + ".xml";
      entity.attrs.insert( "material", centerpiece.material );
      entity.attrs.insert( "channels",
                           QString::number( centerpiece.channels ) );

      QString staged = bundle.stagedPath( entity.payload );
      US_AbstractCenterpiece written = centerpiece;
      written.guid = guid;

      if ( staged.isEmpty()  ||
           ! US_DataPubRecords::writeCenterpiece( written, staged ) )
      {
         error = tr( "The centerpiece %1 could not be staged" ).arg( serial );
         return false;
      }

      if ( ! finishEntity( entity, staged, error ) )  return false;

      mani.add( entity );
   }

   return true;
}

// ---------------------------------------------- solutions, buffers, analytes

bool US_DataPubExporter::addBuffer( US_Buffer& buffer, QString& error )
{
   if ( buffer.GUID.isEmpty() )
      return runFault( error, tr( "The buffer \"%1\" has no GUID and cannot"
                                  " be exported" ).arg( buffer.description ) );

   if ( mani.contains( US_DataPub::Buffer, buffer.GUID ) )  return true;

   if ( buffer.componentIDs.size() != buffer.concentration.size() )
      return runFault( error, tr( "The components of buffer \"%1\" are not"
                                  " readable" ).arg( buffer.description ) );

   for ( int ii = 0; ii < buffer.concentration.size(); ii++ )
      if ( ! qIsFinite( buffer.concentration[ ii ] ) )
         return runFault( error, tr( "The concentration of component %1 in"
                                     " buffer \"%2\" is %3, which is not a"
                                     " number" ).arg( buffer.componentIDs[ ii ] )
                                 .arg( buffer.description )
                                 .arg( buffer.concentration[ ii ] ) );

   // The buffer file names its components by ID; what the IDs stand for
   // is read here, from the database or from the local component table
   QList< US_BufferComponent > comps;

   for ( int ii = 0; ii < buffer.componentIDs.size(); ii++ )
   {
      QString compID = buffer.componentIDs[ ii ];
      bool    found  = false;

      for ( int jj = 0; jj < buffer.component.size()  &&  ! found; jj++ )
      {
         if ( buffer.component[ jj ].componentID != compID )  continue;

         comps << buffer.component[ jj ];
         found  = true;
      }

      if ( found )  continue;

      if ( catalog.isDb() )
      {
         US_BufferComponent comp;
         comp.componentID = compID;
         found            = comp.getInfoFromDB( catalog.db() );

         if ( found )  comps << comp;
      }

      else
      {
         if ( ! hd_comp_loaded )
         {
            US_BufferComponent::getAllFromHD( hd_components );
            hd_comp_loaded = true;
         }

         found = hd_components.contains( compID );

         if ( found )  comps << hd_components.value( compID );
      }

      if ( ! found )
         return runFault( error, tr( "Component %1 of buffer \"%2\" is not"
                                     " defined in the %3" )
                                 .arg( compID ).arg( buffer.description )
                                 .arg( catalog.isDb()
                                       ? tr( "database" )
                                       : tr( "local component table" ) ) );
   }

   // writeToDisk() writes one entry per component definition
   buffer.component = comps;

   US_DataPubEntity entity( US_DataPub::Buffer );
   entity.id      = buffer.bufferID;
   entity.guid    = buffer.GUID;
   entity.name    = buffer.description;
   entity.payload = US_DataPub::payloadDir( US_DataPub::Buffer ) + "/"
                    + buffer.GUID + ".xml";

   if ( ! comps.isEmpty() )
   {
      entity.attrs.insert( "componentsPayload",
                           US_DataPub::payloadDir( US_DataPub::Buffer ) + "/"
                           + buffer.GUID + ".components.xml" );
      entity.attrs.insert( "components", QString::number( comps.size() ) );
   }

   // Whether the buffer is private to its owner (bufferPerson.private): a
   // public buffer stays public in the target.  A disk store has no flag.
   if ( catalog.isDb()  &&  buffer.bufferID.toInt() > 0 )
   {
      QList< QVariant > row;

      if ( ! rowColumns( QStringList() << "get_buffer_info" << buffer.bufferID,
                         QList< int >() << 8, row, error ) )
         return false;

      if ( ! row.isEmpty()  &&  ! row[ 0 ].isNull() )
         entity.attrs.insert( "private",
                              row[ 0 ].toInt() != 0 ? QString( "1" )
                                                    : QString( "0" ) );
   }

   // The bundle carries the spectra whole in a payload of their own: buffer
   // files written before the library kept full precision rounded them
   US_DataPubRecords::Spectra spectra;
   spectra.insert( "extinction",   buffer.extinction   );
   spectra.insert( "refraction",   buffer.refraction   );
   spectra.insert( "fluorescence", buffer.fluorescence );

   if ( ! stageSpectra( entity, spectra, error ) )  return false;

   QString staged = bundle.stagedPath( entity.payload );

   if ( staged.isEmpty()  ||  ! buffer.writeToDisk( staged ) )
   {
      error = tr( "The buffer %1 could not be staged" ).arg( buffer.GUID );
      return false;
   }

   // ... and its concentrations go with the component definitions at
   // full precision (older buffer files kept five decimals)
   if ( ! comps.isEmpty()  &&
        ! US_DataPubRecords::writeBufferComponents( comps,
             buffer.concentration,
             bundle.stagedPath( entity.attrs.value( "componentsPayload" ) ) ) )
   {
      error = tr( "The components of buffer %1 could not be staged" )
              .arg( buffer.GUID );
      return false;
   }

   if ( ! finishEntity( entity, staged, error ) )  return false;

   mani.add( entity );

   return true;
}

/* The solutions in the channels of the triples that are exported, and of
   no others: from the triple itself in a database, from the run's
   experiment XML on disk.  A triple whose solution cannot be found or read
   stops the export -- raw data cannot be imported without it.
*/
bool US_DataPubExporter::addSolutions( const US_DataPubCatalog::Run& run,
                                       const US_DataPubCatalog::ExpInfo& info,
                                       QString& error )
{
   QStringList              refs;      // solutionIDs, or GUIDs on disk
   QMap< QString, QString > rawRefs;   // rawDataGUID -> ref

   for ( int ii = 0; ii < run.raws.size(); ii++ )
   {
      const US_DataPubCatalog::Raw& raw = run.raws[ ii ];
      QString ref = catalog.isDb()
                    ? raw.solutionID
                    : info.tripleSolutionGUIDs.value( channel_key( raw ) );

      if ( ref.isEmpty()  ||  ( catalog.isDb()  &&  ref.toInt() < 1 ) )
         return runFault( error, tr( "The raw data %1 of run %2 names no"
                                     " solution" )
                                 .arg( raw.filename ).arg( run.runID ) );

      rawRefs.insert( raw.guid, ref );

      if ( ! refs.contains( ref ) )  refs << ref;
   }

   QMap< QString, QString > refGUIDs;    // ref -> solutionGUID

   for ( int ii = 0; ii < refs.size(); ii++ )
   {
      US_Solution solution;
      int         status;

      if ( catalog.isDb() )
         status = solution.readFromDB( refs[ ii ].toInt(), catalog.db() );

      else
      {
         QString guid = refs[ ii ];
         status       = solution.readFromDisk( guid );
      }

      if ( status != IUS_DB2::OK )
      {
         error = tr( "The solution %1 of run %2 could not be read: %3" )
                 .arg( refs[ ii ] ).arg( run.runID )
                 .arg( US_Solution::readErrorText( status, catalog.isDb()
                       ? catalog.db()->lastError() : QString() ) );

         // A record that is not there is the run's problem; a database
         // that fails to answer is not
         run_fault = ! catalog.isDb()  ||  status == IUS_DB2::NO_SOLUTION  ||
                     status == IUS_DB2::NO_BUFFER  ||
                     status == IUS_DB2::NO_ANALYTE;
         return false;
      }

      if ( solution.solutionGUID.isEmpty() )
         return runFault( error, tr( "The solution %1 of run %2 has no GUID"
                                     " and cannot be exported" )
                                 .arg( refs[ ii ] ).arg( run.runID ) );

      refGUIDs.insert( refs[ ii ], solution.solutionGUID );

      if ( ! addSolution( solution, run.guid, error ) )  return false;
   }

   QList< QString > rawGUIDs = rawRefs.keys();

   for ( int ii = 0; ii < rawGUIDs.size(); ii++ )
      raw_solutions.insert( rawGUIDs[ ii ],
                            refGUIDs.value( rawRefs.value( rawGUIDs[ ii ] ) ) );

   return true;
}

/* One solution, with its buffer and analytes, as filling a channel of the
   run of the given experiment.
*/
bool US_DataPubExporter::addSolution( US_Solution& solution,
                                      const QString& expGUID, QString& error )
{
   error.clear();

   // A solution in the channels of several runs belongs to each of them
   if ( mani.contains( US_DataPub::Solution, solution.solutionGUID ) )
   {
      mani.addDependency( US_DataPub::Solution, solution.solutionGUID,
                          US_DataPub::Experiment, expGUID );
      return true;
   }

   // ---- the buffer of the solution ---------------------------------------
   if ( ! addBuffer( solution.buffer, error ) )  return false;

   // ---- the analytes of the solution -------------------------------------
   QStringList anaGUIDs;

   for ( int jj = 0; jj < solution.analyteInfo.size(); jj++ )
   {
      US_Analyte& analyte = solution.analyteInfo[ jj ].analyte;

      if ( analyte.analyteGUID.isEmpty() )
         return runFault( error, tr( "An analyte of solution \"%1\" has no"
                                     " GUID and cannot be exported" )
                                 .arg( solution.solutionDesc ) );

      if ( ! qIsFinite( solution.analyteInfo[ jj ].amount ) )
         return runFault( error, tr( "The amount of analyte \"%1\" in"
                                     " solution \"%2\" is %3, which is not a"
                                     " number" ).arg( analyte.description )
                                 .arg( solution.solutionDesc )
                                 .arg( solution.analyteInfo[ jj ].amount ) );

      anaGUIDs << analyte.analyteGUID;

      if ( ! addAnalyte( analyte, error ) )  return false;
   }

   // ---- the solution itself ----------------------------------------------
   US_DataPubEntity entity( US_DataPub::Solution );
   entity.id      = QString::number( solution.solutionID );
   entity.guid    = solution.solutionGUID;
   entity.name    = solution.solutionDesc;
   entity.payload = US_DataPub::payloadDir( US_DataPub::Solution ) + "/"
                    + solution.solutionGUID + ".xml";
   entity.setDepend( US_DataPub::Buffer, solution.buffer.GUID );
   entity.setDepend( US_DataPub::Experiment, expGUID );

   for ( int jj = 0; jj < anaGUIDs.size(); jj++ )
      entity.addDepend( US_DataPub::Analyte, anaGUIDs[ jj ] );

   // The solution's own extinction profile: the solution file has no place
   // for it at all
   US_DataPubRecords::Spectra spectra;
   spectra.insert( "extinction", solution.extinction );

   if ( ! stageSpectra( entity, spectra, error ) )  return false;

   QString staged = bundle.stagedPath( entity.payload );

   if ( staged.isEmpty()  ||  ! solution.saveToFile( staged ) )
   {
      error = tr( "The solution %1 could not be staged" )
              .arg( solution.solutionGUID );
      return false;
   }

   if ( ! finishEntity( entity, staged, error ) )  return false;

   mani.add( entity );
   note( tr( "Solution: %1" ).arg( entity.name ) );

   return true;
}

bool US_DataPubExporter::addAnalyte( US_Analyte& analyte, QString& error )
{
   error.clear();

   if ( mani.contains( US_DataPub::Analyte, analyte.analyteGUID ) )
      return true;

   US_DataPubEntity entity( US_DataPub::Analyte );
   entity.id      = analyte.analyteID;
   entity.guid    = analyte.analyteGUID;
   entity.name    = analyte.description;
   entity.payload = US_DataPub::payloadDir( US_DataPub::Analyte ) + "/"
                    + analyte.analyteGUID + ".xml";

   // Only measured spectra travel.  From the database the analyte holds the
   // profile stored for it and nothing else; from disk US_Analyte's reader
   // adds the extinction at 280 nm it computes from a protein's sequence,
   // which a bundle would then carry as if it had been measured, so the
   // spectra are taken from the file itself.  They go into both payloads:
   // the main one is then the same whichever source it was exported from,
   // and the spectra payload is what an import stores -- an analyte always
   // has one, empty when nothing was measured.
   US_DataPubRecords::Spectra spectra;

   if ( catalog.isDb() )
   {
      spectra.insert( "extinction",   analyte.extinction   );
      spectra.insert( "refraction",   analyte.refraction   );
      spectra.insert( "fluorescence", analyte.fluorescence );

      // The row's spectrum column as stored, also when it is empty: an
      // import keeps it rather than making one up from the profile
      if ( analyte.analyteID.toInt() > 0 )
      {
         QList< QVariant > row;

         if ( ! rowColumns( QStringList() << "get_analyte_info"
                                          << analyte.analyteID,
                            QList< int >() << 5, row, error ) )
            return false;

         if ( ! row.isEmpty() )
            entity.attrs.insert( "spectrum", row[ 0 ].toString() );
      }
   }

   else if ( ! US_DataPubRecords::readAnalyteSpectra(
                  US_Settings::dataDir() + "/analytes", analyte.analyteGUID,
                  spectra ) )
   {
      error = tr( "The file of analyte %1 cannot be read for its spectra" )
              .arg( analyte.analyteGUID );
      return false;
   }

   if ( ! stageSpectra( entity, spectra, error, true ) )  return false;

   QString    staged   = bundle.stagedPath( entity.payload );
   US_Analyte measured = analyte;
   measured.extinction   = spectra.value( "extinction"   );
   measured.refraction   = spectra.value( "refraction"   );
   measured.fluorescence = spectra.value( "fluorescence" );

   if ( staged.isEmpty()  ||
        measured.write( false, staged ) != IUS_DB2::OK )
   {
      error = tr( "The analyte %1 could not be staged" )
              .arg( analyte.analyteGUID );
      return false;
   }

   if ( ! finishEntity( entity, staged, error ) )  return false;

   mani.add( entity );

   return true;
}

// --------------------------------------------------------------------- edits

bool US_DataPubExporter::addEdits( const US_DataPubCatalog::Run& run,
                                   QString& error )
{
   int knt = 0;

   for ( int ii = 0; ii < run.raws.size(); ii++ )
   {
      const US_DataPubCatalog::Raw& raw = run.raws[ ii ];

      for ( int jj = 0; jj < raw.edits.size(); jj++ )
      {
         const US_DataPubCatalog::Edit& edit = raw.edits[ jj ];

         if ( edit.guid.isEmpty() )
            return runFault( error, tr( "The edit %1 has no GUID and cannot"
                                        " be exported" )
                                    .arg( edit.filename ) );

         US_DataPubEntity entity( US_DataPub::EditedData );
         entity.id       = edit.id;
         entity.guid     = edit.guid;
         entity.filename = edit.filename;
         entity.name     = edit.filename;
         entity.payload  = US_DataPub::payloadDir( US_DataPub::EditedData )
                           + "/" + run.runID + "/" + edit.filename;
         entity.attrs.insert( "runID",  run.runID );
         entity.attrs.insert( "editID", edit.editID );
         entity.attrs.insert( "triple", edit.triple );
         entity.setDepend( US_DataPub::RawData, raw.guid );

         // The row's comment, which the edit file does not hold
         if ( catalog.isDb()  &&  edit.id.toInt() > 0 )
         {
            QList< QVariant > row;

            if ( ! rowColumns( QStringList() << "get_editedData" << edit.id,
                               QList< int >() << 4, row, error ) )
               return false;

            if ( ! row.isEmpty() )
               entity.attrs.insert( "comment", row[ 0 ].toString() );
         }

         QString staged = bundle.stagedPath( entity.payload );

         if ( staged.isEmpty() )
         {
            error = tr( "The edit %1 cannot be staged" ).arg( edit.filename );
            return false;
         }

         if ( catalog.isDb() )
         {
            QString why;
            int     status = US_ConvertIO::downloadEditedDataBlob(
                             catalog.db(), edit.id.toInt(), staged, why );

            if ( status != IUS_DB2::OK )
            {
               error = tr( "The edit record %1 could not be downloaded"
                           " (status %2): %3" ).arg( edit.filename )
                       .arg( status ).arg( why );
               return false;
            }
         }

         else if ( ! copyPayload( edit.path, staged, error ) )
            return false;

         if ( ! checkEditGuids( staged, edit.guid, raw.guid, error ) )
            return runFault( error, tr( "The edit %1: %2" )
                                    .arg( edit.filename ).arg( error ) );

         if ( ! finishEntity( entity, staged, error ) )  return false;

         mani.add( entity );
         knt++;
      }
   }

   if ( knt > 0 )
      note( tr( "Edits: %1 of run %2" ).arg( knt ).arg( run.runID ) );

   return true;
}

// -------------------------------------------------------------------- models

/* The models of the selected runs, narrowed to those asked for by GUID.

   A model the catalog's walk of the runs did not list -- one picked by hand
   in the model loader, say -- is looked up by its GUID and carried just the
   same; a GUID that matches no model at all fails the export.
*/
bool US_DataPubExporter::collectModels(
      const Selection& selection,
      const QList< US_DataPubCatalog::Run >& runs,
      QList< US_DataPubCatalog::Model >& models, QString& error )
{
   models.clear();

   QList< US_DataPubCatalog::Model > found = catalog.models( runs, error );

   if ( ! error.isEmpty() )  return false;

   listed_models = found;

   if ( ! selection.modelsExplicit )
   {
      models = found;
      return true;
   }

   QStringList wanted = unique( selection.modelGUIDs );

   for ( int ii = 0; ii < wanted.size(); ii++ )
   {
      bool listed = false;

      for ( int jj = 0; jj < found.size()  &&  ! listed; jj++ )
      {
         if ( found[ jj ].guid != wanted[ ii ] )  continue;

         models << found[ jj ];
         listed  = true;
      }

      if ( listed )  continue;

      US_Model record;
      int      status = record.load( catalog.isDb(), wanted[ ii ],
                                     catalog.db() );

      if ( status != IUS_DB2::OK  ||  record.modelGUID != wanted[ ii ] )
      {
         error = tr( "No model with the GUID %1 was found in the %2" )
                 .arg( wanted[ ii ] )
                 .arg( catalog.isDb() ? tr( "database" )
                                      : tr( "local data directory" ) );
         return false;
      }

      US_DataPubCatalog::Model model;
      model.guid        = record.modelGUID;
      model.description = record.description;
      model.editGUID    = record.editGUID;

      // Where it stands in the source -- ID or file, and time -- which the
      // import writes the models of an edit by
      if ( ! catalog.completeModel( model, error ) )  return false;

      models << model;
      note( tr( "Model \"%1\" is not one the selected runs list; it is"
                " exported as asked" ).arg( model.description ) );
   }

   error.clear();

   return true;
}

bool US_DataPubExporter::addModels(
      const QList< US_DataPubCatalog::Model >& models, QString& error )
{
   for ( int ii = 0; ii < models.size(); ii++ )
   {
      const US_DataPubCatalog::Model& model = models[ ii ];

      if ( model.guid.isEmpty() )
      {
         warn( tr( "model \"%1\" has no GUID and is left out" )
               .arg( model.description ) );
         left_out_records++;
         continue;
      }

      if ( mani.contains( US_DataPub::Model, model.guid ) )  continue;

      if ( model.editGUID.isEmpty()  ||
           ! mani.contains( US_DataPub::EditedData, model.editGUID ) )
      {
         error = tr( "Model \"%1\" needs edit %2, which is not part of"
                     " this bundle" ).arg( model.description )
                 .arg( model.editGUID.isEmpty() ? tr( "(none named)" )
                                                : model.editGUID );
         return false;
      }

      US_DataPubEntity entity( US_DataPub::Model );
      entity.id      = model.id;
      entity.guid    = model.guid;
      entity.name    = model.description;
      entity.payload = US_DataPub::payloadDir( US_DataPub::Model ) + "/"
                       + model.guid + ".xml";
      entity.setDepend( US_DataPub::EditedData, model.editGUID );
      source_order( entity, catalog.isDb(), model.lastUpdated, model.id,
                    model.filename.isEmpty() ? model.path : model.filename );

      if ( ! model.filename.isEmpty() )
         entity.filename = model.filename;

      QString  staged = bundle.stagedPath( entity.payload );
      US_Model record;
      int      status;

      if ( catalog.isDb()  &&  model.id.toInt() > 0 )
         status = record.load( model.id, catalog.db() );
      else if ( ! catalog.isDb()  &&  ! model.path.isEmpty() )
         status = record.load( model.path );
      else if ( ! catalog.isDb()  &&  ! model.filename.isEmpty() )
         status = record.load( US_Settings::dataDir() + "/models/"
                               + model.filename );
      else
         status = record.load( catalog.isDb(), model.guid, catalog.db() );

      if ( status != IUS_DB2::OK  ||  record.modelGUID != model.guid )
      {
         error = tr( "The model \"%1\" could not be read (status %2)" )
                 .arg( model.description ).arg( status );
         return false;
      }

      // The variance and meniscus are columns of the database row as
      // well as attributes of the XML, which a model the database stored
      // need not have: the manifest carries them, so an import into a
      // database can give the row what it had
      double variance = record.variance;
      double meniscus = record.meniscus;

      if ( catalog.isDb()  &&
           ! modelRowValues( model, variance, meniscus, error ) )
         return false;

      if ( qIsFinite( variance ) )
         entity.attrs.insert( "variance",
                              QString::number( variance, 'g', 17 ) );

      if ( qIsFinite( meniscus ) )
         entity.attrs.insert( "meniscus",
                              QString::number( meniscus, 'g', 17 ) );

      if ( staged.isEmpty()  ||  record.write( staged ) != IUS_DB2::OK )
      {
         error = tr( "The model \"%1\" could not be staged" )
                 .arg( model.description );
         return false;
      }

      // ... and so does the payload, at full precision: US_Model writes
      // six digits, and a disk import, which has no row, keeps only what
      // the payload says
      if ( ! record.monteCarlo  &&
           ! stageModelValues( staged, variance, meniscus, error ) )
         return false;

      run_fault = false;

      if ( ! finishEntity( entity, staged, error ) )
      {
         // A model that cannot be imported stays out, and its noise
         // with it, unless it was asked for by GUID
         if ( ! run_fault  ||  explicit_models.contains( model.guid )  ||
              ! QFile::remove( staged ) )
            return false;

         run_fault = false;
         warn( tr( "model \"%1\" is left out: %2" )
               .arg( model.description ).arg( error ) );
         left_out_records++;
         error.clear();
         continue;
      }

      mani.add( entity );
   }

   if ( ! models.isEmpty() )
      note( tr( "Models: %1" ).arg( models.size() ) );

   return true;
}

/* Columns of the one row a database "get_..._info" procedure returns for a
   record: what the library's readers leave out, and an import can keep
   when the manifest carries it.  A record the procedure does not find
   gives no values (and no attribute); a query that fails fails the export.
*/
bool US_DataPubExporter::rowColumns( const QStringList& query,
                                     const QList< int >& columns,
                                     QList< QVariant >& values,
                                     QString& error )
{
   IUS_DB2* dbase = catalog.db();

   values.clear();

   if ( dbase == nullptr )  return true;

   dbase->query( query );

   int status = dbase->lastErrno();

   if ( status == IUS_DB2::NOROWS )  return true;

   if ( status != IUS_DB2::OK )
   {
      error = tr( "%1 %2 could not be read (status %3): %4" )
              .arg( query.value( 0 ) ).arg( query.value( 1 ) ).arg( status )
              .arg( dbase->lastError() );
      return false;
   }

   if ( ! dbase->next() )  return true;

   for ( int ii = 0; ii < columns.size(); ii++ )
      values << dbase->value( columns[ ii ] );

   return true;
}

/* The variance and meniscus of a staged model, at full precision: the
   shortest text that reads back as the same number, in the model element
   US_Model wrote with six digits (or without the value, when the stored
   XML did not have it but the database row does).  A zero or a value
   that is not finite is left as it was written.
*/
bool US_DataPubExporter::stageModelValues( const QString& path,
                                           double variance, double meniscus,
                                           QString& error )
{
   QFile file( path );

   if ( ! file.open( QIODevice::ReadOnly ) )
   {
      error = tr( "The staged model %1 cannot be read" ).arg( path );
      return false;
   }

   QString text = QString::fromUtf8( file.readAll() );
   file.close();

   QRegularExpression      rx( "<model\\b([^>]*?)(/?)>" );
   QRegularExpressionMatch match = rx.match( text );

   if ( ! match.hasMatch() )  return true;

   QString attrs = match.captured( 1 );
   bool    changed = false;

   auto set = [ & ]( const QString& name, double value )
   {
      if ( value == 0.0  ||  ! qIsFinite( value ) )  return;

      QString full = QString::number( value, 'g',
                                      QLocale::FloatingPointShortest );
      QRegularExpression have( "(\\s" + name + "\\s*=\\s*\")[^\"]*(\")" );
      QRegularExpressionMatch found = have.match( attrs );

      if ( found.hasMatch() )
         attrs.replace( found.capturedStart( 0 ), found.capturedLength( 0 ),
                        found.captured( 1 ) + full + found.captured( 2 ) );
      else
         attrs += " " + name + "=\"" + full + "\"";

      changed = true;
   };

   set( "variance", variance );
   set( "meniscus", meniscus );

   if ( ! changed )  return true;

   text.replace( match.capturedStart( 0 ), match.capturedLength( 0 ),
                 "<model" + attrs + match.captured( 2 ) + ">" );

   QSaveFile  out( path );
   QByteArray bytes = text.toUtf8();

   if ( ! out.open( QIODevice::WriteOnly )  ||
        out.write( bytes ) != bytes.size()  ||  ! out.commit() )
   {
      error = tr( "The staged model %1 cannot be written" ).arg( path );
      return false;
   }

   return true;
}

/* The variance and meniscus of a model's database row.  US_Model's
   reader takes them from the stored XML (the variance from the row only
   for a Monte Carlo model), which need not hold them.
*/
bool US_DataPubExporter::modelRowValues(
      const US_DataPubCatalog::Model& model, double& variance,
      double& meniscus, QString& error )
{
   IUS_DB2*    dbase = catalog.db();
   QString     id    = model.id;
   QStringList query;

   if ( id.toInt() < 1 )
   {
      query << "get_modelID" << model.guid;
      dbase->query( query );

      if ( dbase->lastErrno() != IUS_DB2::OK  ||  ! dbase->next() )
      {
         error = tr( "The model \"%1\" could not be looked up: %2" )
                 .arg( model.description ).arg( dbase->lastError() );
         return false;
      }

      id = dbase->value( 0 ).toString();
   }

   query.clear();
   query << "get_model_info" << id;
   dbase->query( query );

   if ( dbase->lastErrno() != IUS_DB2::OK  ||  ! dbase->next() )
   {
      error = tr( "The model \"%1\" could not be read: %2" )
              .arg( model.description ).arg( dbase->lastError() );
      return false;
   }

   // modelGUID, description, xml, variance, meniscus, ...
   QVariant var = dbase->value( 3 );
   QVariant men = dbase->value( 4 );

   if ( ! var.isNull()  &&  ! var.toString().isEmpty() )
      variance = var.toString().toDouble();

   if ( ! men.isNull()  &&  ! men.toString().isEmpty() )
      meniscus = men.toString().toDouble();

   error.clear();

   return true;
}

// --------------------------------------------------------------------- noise

bool US_DataPubExporter::collectNoises(
      const Selection& selection,
      const QList< US_DataPubCatalog::Model >& models,
      QList< US_DataPubCatalog::Noise >& noises, QString& error,
      const QList< US_DataPubCatalog::Model >& leftOut )
{
   noises.clear();

   QList< US_DataPubCatalog::Noise > found;

   if ( ! models.isEmpty() )
   {
      found = catalog.noises( models, error, &noise_borrowers );

      if ( ! error.isEmpty() )  return false;
   }

   if ( ! selection.noisesExplicit )
   {
      noises = found;
      return true;
   }

   QStringList wanted = unique( selection.noiseGUIDs );
   QStringList unknown;

   for ( int ii = 0; ii < wanted.size(); ii++ )
   {
      bool listed = false;

      for ( int jj = 0; jj < found.size()  &&  ! listed; jj++ )
      {
         if ( found[ jj ].guid != wanted[ ii ] )  continue;

         noises << found[ jj ];
         listed  = true;
      }

      if ( ! listed )  unknown << wanted[ ii ];
   }

   // Noise of a run a project export left out went with the run; one
   // that was asked for by GUID is not quietly dropped
   if ( ! unknown.isEmpty()  &&  ! leftOut.isEmpty() )
   {
      QList< US_DataPubCatalog::Noise > gone = catalog.noises( leftOut, error );

      if ( ! error.isEmpty() )  return false;

      for ( int ii = 0; ii < gone.size(); ii++ )
      {
         if ( ! unknown.contains( gone[ ii ].guid ) )  continue;

         error = tr( "The noise record %1 was asked for, but its model %2 is"
                     " left out of the bundle with its run; see the warnings" )
                 .arg( gone[ ii ].guid ).arg( gone[ ii ].modelGUID );
         return false;
      }
   }

   if ( ! unknown.isEmpty() )
   {
      error = tr( "No noise record of the exported models has the GUID %1" )
              .arg( unknown.join( ", " ) );
      return false;
   }

   error.clear();

   return true;
}

bool US_DataPubExporter::addNoises(
      const QList< US_DataPubCatalog::Noise >& noises, QString& error )
{
   for ( int ii = 0; ii < noises.size(); ii++ )
   {
      const US_DataPubCatalog::Noise& noise = noises[ ii ];

      if ( noise.guid.isEmpty() )
      {
         warn( tr( "noise record \"%1\" has no GUID and is left"
                   " out" ).arg( noise.description ) );
         left_out_records++;
         continue;
      }

      if ( mani.contains( US_DataPub::Noise, noise.guid ) )  continue;

      // The model the noise was fitted to, which its payload names: the
      // model it is listed under, unless it is carried for another one
      QString fitted = noise.borrowedFrom.isEmpty() ? noise.modelGUID
                                                    : noise.borrowedFrom;

      if ( ! mani.contains( US_DataPub::Model, fitted ) )
      {
         // One that was asked for by GUID is not quietly dropped
         if ( explicit_noises.contains( noise.guid ) )
         {
            error = tr( "The noise record %1 was asked for, but its model %2"
                        " is not in this bundle" ).arg( noise.guid )
                    .arg( fitted.isEmpty() ? tr( "(none named)" ) : fitted );
            return false;
         }

         warn( tr( "noise %1 belongs to a model that is not in this"
                   " bundle and is left out" ).arg( noise.guid ) );
         left_out_records++;
         continue;
      }

      US_DataPubEntity entity( US_DataPub::Noise );
      entity.id      = noise.id;
      entity.guid    = noise.guid;
      entity.name    = noise.description;
      entity.payload = US_DataPub::payloadDir( US_DataPub::Noise ) + "/"
                       + noise.guid + ".xml";
      entity.attrs.insert( "noiseType", noise.noiseType );
      entity.setDepend( US_DataPub::Model, fitted );
      source_order( entity, catalog.isDb(), noise.lastUpdated, noise.id,
                    noise.filename.isEmpty() ? noise.path : noise.filename );

      // Noise of the edit, carried for the models of the bundle that have
      // none of their own -- every one of them, also those listed after
      // the model it was fitted to.  Which noise a model was run with is
      // otherwise known only from time stamps, which a target that writes
      // the records anew does not keep.
      QStringList borrowers = noise_borrowers.values( noise.guid );
      std::sort( borrowers.begin(), borrowers.end() );

      for ( int jj = borrowers.size() - 1; jj >= 0; jj-- )
         if ( borrowers[ jj ] == fitted  ||
              ! mani.contains( US_DataPub::Model, borrowers[ jj ] ) )
            borrowers.removeAt( jj );

      if ( ! borrowers.isEmpty() )
      {
         entity.attrs.insert( "borrowedByModelGUIDs", borrowers.join( " " ) );

         note( tr( "Model(s) %1 have no noise of their own; the %2 noise %3"
                   " of their edit travels with them" )
               .arg( borrowers.join( ", " ) )
               .arg( noise.noiseType.isEmpty() ? tr( "latest" )
                                               : noise.noiseType )
               .arg( noise.guid ) );
      }

      if ( ! noise.filename.isEmpty() )
         entity.filename = noise.filename;

      QString  staged = bundle.stagedPath( entity.payload );
      US_Noise record;
      int      status;

      if ( catalog.isDb()  &&  noise.id.toInt() > 0 )
         status = record.load( noise.id, catalog.db() );
      else if ( ! catalog.isDb()  &&  ! noise.path.isEmpty() )
         status = record.load( noise.path );
      else if ( ! catalog.isDb()  &&  ! noise.filename.isEmpty() )
         status = record.load( US_Settings::dataDir() + "/noises/"
                               + noise.filename );
      else
         status = record.load( catalog.isDb(), noise.guid, catalog.db() );

      if ( status != IUS_DB2::OK  ||  record.noiseGUID != noise.guid )
      {
         error = tr( "The noise record %1 could not be read (status %2)" )
                 .arg( noise.guid ).arg( status );
         return false;
      }

      // An import checks the payload's model against its manifest entry
      if ( record.modelGUID != fitted )
      {
         error = tr( "The noise record %1 names the model %2, not %3, the"
                     " one it is exported for" ).arg( noise.guid )
                 .arg( record.modelGUID ).arg( fitted );
         return false;
      }

      if ( staged.isEmpty()  ||  record.write( staged ) != IUS_DB2::OK )
      {
         error = tr( "The noise record %1 could not be staged" )
                 .arg( noise.guid );
         return false;
      }

      run_fault = false;

      if ( ! finishEntity( entity, staged, error ) )
      {
         // Noise that cannot be imported stays out, unless it was asked
         // for by GUID
         if ( ! run_fault  ||  explicit_noises.contains( noise.guid )  ||
              ! QFile::remove( staged ) )
            return false;

         run_fault = false;
         warn( tr( "noise %1 is left out: %2" ).arg( noise.guid )
               .arg( error ) );
         left_out_records++;
         error.clear();
         continue;
      }

      mani.add( entity );
   }

   if ( ! noises.isEmpty() )
      note( tr( "Noise records: %1" ).arg( noises.size() ) );

   return true;
}

// ------------------------------------------------------------ payload checks

bool US_DataPubExporter::checkStagedTree( QString& error )
{
   QMap< QString, qint64 > files;
   QString                 why;

   if ( ! US_DataPubBundle::listTree( bundle.stagingPath(), files, why ) )
   {
      error = tr( "The staged bundle cannot be listed: %1" ).arg( why );
      return false;
   }

   // Bundle-relative path -> the digest the manifest gives it
   QMap< QString, QString >  expected;
   QList< US_DataPubEntity > entities = mani.all();

   expected.insert( US_DataPubBundle::manifestName(), QString() );
   expected.insert( manifestDigestName(),             QString() );

   for ( int ii = 0; ii < entities.size(); ii++ )
   {
      const US_DataPubEntity& entity = entities[ ii ];
      QStringList             keys   = entity.payloadKeys();

      for ( int jj = 0; jj < keys.size(); jj++ )
      {
         bool    main   = ( keys[ jj ] == "payload" );
         QString rel    = main ? entity.payload
                               : entity.attrs.value( keys[ jj ] );
         QString digest = main ? entity.sha256 : entity.attrs.value(
                                 US_DataPub::digestKeyOf( keys[ jj ] ) );

         if ( digest.isEmpty() )
         {
            error = tr( "%1: the %2 %3 has no digest" ).arg( entity.label() )
                    .arg( keys[ jj ] ).arg( rel );
            return false;
         }

         expected.insert( rel, digest );
      }
   }

   for ( auto it = files.constBegin(); it != files.constEnd(); ++it )
   {
      if ( expected.contains( it.key() ) )  continue;

      error = tr( "%1 is staged, but the manifest does not name it" )
              .arg( it.key() );
      return false;
   }

   for ( auto it = expected.constBegin(); it != expected.constEnd(); ++it )
   {
      QString rel  = it.key();
      QString path = bundle.stagingPath() + "/" + rel;

      if ( ! files.contains( rel ) )
      {
         error = tr( "The manifest names %1, which is not staged" ).arg( rel );
         return false;
      }

      if ( it.value().isEmpty() )  continue;        // The manifest files

      QString digest;

      if ( ! US_DataPub::fileSha256( path, digest, &why ) )
      {
         error = tr( "The staged payload %1 cannot be read: %2" )
                 .arg( rel ).arg( why );
         return false;
      }

      if ( digest != it.value().toLower() )
      {
         error = tr( "The staged payload %1 no longer matches its digest" )
                 .arg( rel );
         return false;
      }

      if ( ! rel.endsWith( ".xml", Qt::CaseInsensitive ) )  continue;

      // An import refuses a payload naming something other than a GUID
      // where a GUID belongs; legacy records can
      QFile file( path );

      if ( ! file.open( QIODevice::ReadOnly ) )
      {
         error = tr( "The staged payload %1 cannot be read" ).arg( rel );
         return false;
      }

      QString bad = US_DataPub::unusableGuidInXml( file.readAll() );
      file.close();

      if ( ! bad.isEmpty() )
      {
         error = tr( "The payload %1 names \"%2\" where a GUID belongs, so an"
                     " import would refuse the bundle" ).arg( rel ).arg( bad );
         return false;
      }
   }

   error.clear();

   return true;
}

bool US_DataPubExporter::checkExperimentXml( const QString& path,
                                             const QString& runID,
                                             const QString& guid,
                                             QString& error )
{
   QFile file( path );

   if ( ! file.open( QIODevice::ReadOnly ) )
   {
      error = tr( "its experiment XML cannot be read" );
      return false;
   }

   // The first <experiment> element, as an import reads it
   QXmlStreamReader xml( &file );
   QString          foundRun;
   QString          foundGuid;
   bool             found = false;

   while ( ! xml.atEnd() )
   {
      xml.readNext();

      if ( found  ||  ! xml.isStartElement()  ||
           xml.name().toString() != "experiment" )
         continue;

      foundRun  = xml.attributes().value( "runID" ).toString();
      foundGuid = xml.attributes().value( "guid"  ).toString();
      found     = true;
   }

   if ( xml.hasError()  ||  ! found )
   {
      error = tr( "its experiment XML does not describe an experiment" );
      return false;
   }

   if ( foundRun != runID )
   {
      error = tr( "its experiment XML names the run \"%1\", not %2 (was the"
                  " run directory renamed?)" ).arg( foundRun ).arg( runID );
      return false;
   }

   if ( foundGuid != guid )
   {
      error = tr( "its experiment XML has the GUID \"%1\", not %2" )
              .arg( foundGuid ).arg( guid );
      return false;
   }

   error.clear();

   return true;
}

bool US_DataPubExporter::checkRawGuid( const QString& path,
                                       const QString& wanted, QString& error )
{
   US_DataIO::RawData data;

   if ( US_DataIO::readRawHeader( path, data ) != US_DataIO::OK )
   {
      error = tr( "the payload is not readable raw data" );
      return false;
   }

   QString found = US_Util::uuid_unparse( (unsigned char*)data.rawGUID );

   if ( found != wanted )
   {
      error = tr( "the payload carries the GUID %1, not %2" )
              .arg( found ).arg( wanted );
      return false;
   }

   error.clear();

   return true;
}

bool US_DataPubExporter::checkEditGuids( const QString& path,
                                         const QString& editGUID,
                                         const QString& rawGUID,
                                         QString& error )
{
   QFile file( path );

   if ( ! file.open( QIODevice::ReadOnly ) )
   {
      error = tr( "the payload cannot be read" );
      return false;
   }

   QXmlStreamReader xml( &file );
   QString          foundEdit;
   QString          foundRaw;
   bool             haveEdit = false;
   bool             haveRaw  = false;

   while ( ! xml.atEnd() )
   {
      xml.readNext();

      if ( ! xml.isStartElement() )  continue;

      QString name = xml.name().toString();

      if ( name == "editGUID"  &&  ! haveEdit )
      {
         foundEdit = xml.attributes().value( "value" ).toString();
         haveEdit  = true;
      }

      else if ( name == "rawDataGUID"  &&  ! haveRaw )
      {
         foundRaw = xml.attributes().value( "value" ).toString();
         haveRaw  = true;
      }
   }

   if ( xml.hasError() )
   {
      error = tr( "the payload is not well-formed XML: %1" )
              .arg( xml.errorString() );
      return false;
   }

   if ( foundEdit != editGUID )
   {
      error = tr( "the payload carries the edit GUID \"%1\", not %2" )
              .arg( foundEdit ).arg( editGUID );
      return false;
   }

   if ( foundRaw != rawGUID )
   {
      error = tr( "the payload belongs to raw data \"%1\", not to %2" )
              .arg( foundRaw ).arg( rawGUID );
      return false;
   }

   error.clear();

   return true;
}
