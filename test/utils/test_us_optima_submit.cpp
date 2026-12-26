// The Optima submission: its statements against the rows a desktop submission wrote, the scan plans
// of the Ranges panel, and the protocol development details.

#include "us_optima_submit.h"
#include "us_run_protocol.h"

#include <gtest/gtest.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QXmlStreamReader>

namespace
{
// Rows of the desktop submission of RunId 10 (protocol T01-proto-12121432), read back from the Optima DB.
const char* const kRows = R"JSON({
 "AbsorbanceScanParameters": [
  {
   "ContinuousMode": "{t}",
   "ModulePosition": 1,
   "RadialPath": " ",
   "ReplicateCounts": "{1}",
   "ScanCounts": "{1175}",
   "ScanId": 1005,
   "ScanInnerLimits": "{5.75}",
   "ScanIntervals": "{16}",
   "ScanOuterLimits": "{7.25}",
   "ScanStageDelay": 0,
   "ScanStarts": "{0}",
   "ScanSteps": "{10}",
   "ScanTypeFlag": "I",
   "ScanTypeName": "Absorbance",
   "Used": false,
   "WavelengthCount": 1,
   "Wavelengths": "{280}"
  }
 ],
 "CellParameters": [
  {
   "AbsorbanceScan": false,
   "AbsorbanceScanId": 0,
   "AbsorbanceScanId2": 0,
   "AbsorbanceScanId3": 0,
   "CellParamId": 1033,
   "CellPosition": 1,
   "CellSectors": 2,
   "CenterpieceTypeId": 0,
   "Comments": null,
   "FluorescenceScan": false,
   "FluorescenceScanId": 0,
   "FluorescenceScanId2": 0,
   "FluorescenceScanId3": 0,
   "InterferenceScan": false,
   "InterferenceScanId": 0,
   "InterferenceScanId2": 0,
   "InterferenceScanId3": 0,
   "SampleName": "Cell 1",
   "Used": false,
   "WavelengthScan": false,
   "WavelengthScanId": 0,
   "WavelengthScanId2": 0,
   "WavelengthScanId3": 0
  },
  {
   "AbsorbanceScan": false,
   "AbsorbanceScanId": 0,
   "AbsorbanceScanId2": 0,
   "AbsorbanceScanId3": 0,
   "CellParamId": 1034,
   "CellPosition": 2,
   "CellSectors": 2,
   "CenterpieceTypeId": 0,
   "Comments": null,
   "FluorescenceScan": false,
   "FluorescenceScanId": 0,
   "FluorescenceScanId2": 0,
   "FluorescenceScanId3": 0,
   "InterferenceScan": false,
   "InterferenceScanId": 0,
   "InterferenceScanId2": 0,
   "InterferenceScanId3": 0,
   "SampleName": "Cell 2: A: DNA fragment, 196 bp MS | 20mM CaCl2 50mM Tris 150mM NaCl  (1 ); B: DNA fragment, 196 bp MS | 20mM CaCl2 50mM Tris 150mM NaCl  (1 )",
   "Used": false,
   "WavelengthScan": false,
   "WavelengthScanId": 0,
   "WavelengthScanId2": 0,
   "WavelengthScanId3": 0
  },
  {
   "AbsorbanceScan": false,
   "AbsorbanceScanId": 0,
   "AbsorbanceScanId2": 0,
   "AbsorbanceScanId3": 0,
   "CellParamId": 1035,
   "CellPosition": 3,
   "CellSectors": 2,
   "CenterpieceTypeId": 0,
   "Comments": null,
   "FluorescenceScan": false,
   "FluorescenceScanId": 0,
   "FluorescenceScanId2": 0,
   "FluorescenceScanId3": 0,
   "InterferenceScan": false,
   "InterferenceScanId": 0,
   "InterferenceScanId2": 0,
   "InterferenceScanId3": 0,
   "SampleName": "Cell 3",
   "Used": false,
   "WavelengthScan": false,
   "WavelengthScanId": 0,
   "WavelengthScanId2": 0,
   "WavelengthScanId3": 0
  },
  {
   "AbsorbanceScan": false,
   "AbsorbanceScanId": 0,
   "AbsorbanceScanId2": 0,
   "AbsorbanceScanId3": 0,
   "CellParamId": 1036,
   "CellPosition": 4,
   "CellSectors": 99,
   "CenterpieceTypeId": 0,
   "Comments": null,
   "FluorescenceScan": false,
   "FluorescenceScanId": 0,
   "FluorescenceScanId2": 0,
   "FluorescenceScanId3": 0,
   "InterferenceScan": false,
   "InterferenceScanId": 0,
   "InterferenceScanId2": 0,
   "InterferenceScanId3": 0,
   "SampleName": "Cell 4",
   "Used": false,
   "WavelengthScan": false,
   "WavelengthScanId": 0,
   "WavelengthScanId2": 0,
   "WavelengthScanId3": 0
  },
  {
   "AbsorbanceScan": false,
   "AbsorbanceScanId": 0,
   "AbsorbanceScanId2": 0,
   "AbsorbanceScanId3": 0,
   "CellParamId": 1037,
   "CellPosition": 1,
   "CellSectors": 2,
   "CenterpieceTypeId": 0,
   "Comments": null,
   "FluorescenceScan": false,
   "FluorescenceScanId": 0,
   "FluorescenceScanId2": 0,
   "FluorescenceScanId3": 0,
   "InterferenceScan": false,
   "InterferenceScanId": 0,
   "InterferenceScanId2": 0,
   "InterferenceScanId3": 0,
   "SampleName": "Cell 1",
   "Used": false,
   "WavelengthScan": false,
   "WavelengthScanId": 0,
   "WavelengthScanId2": 0,
   "WavelengthScanId3": 0
  },
  {
   "AbsorbanceScan": true,
   "AbsorbanceScanId": 1005,
   "AbsorbanceScanId2": 0,
   "AbsorbanceScanId3": 0,
   "CellParamId": 1038,
   "CellPosition": 2,
   "CellSectors": 2,
   "CenterpieceTypeId": 0,
   "Comments": null,
   "FluorescenceScan": false,
   "FluorescenceScanId": 0,
   "FluorescenceScanId2": 0,
   "FluorescenceScanId3": 0,
   "InterferenceScan": false,
   "InterferenceScanId": 0,
   "InterferenceScanId2": 0,
   "InterferenceScanId3": 0,
   "SampleName": "Cell 2: A: DNA fragment, 196 bp MS | 20mM CaCl2 50mM Tris 150mM NaCl  (1 ); B: DNA fragment, 196 bp MS | 20mM CaCl2 50mM Tris 150mM NaCl  (1 )",
   "Used": false,
   "WavelengthScan": false,
   "WavelengthScanId": 0,
   "WavelengthScanId2": 0,
   "WavelengthScanId3": 0
  },
  {
   "AbsorbanceScan": false,
   "AbsorbanceScanId": 0,
   "AbsorbanceScanId2": 0,
   "AbsorbanceScanId3": 0,
   "CellParamId": 1039,
   "CellPosition": 3,
   "CellSectors": 2,
   "CenterpieceTypeId": 0,
   "Comments": null,
   "FluorescenceScan": false,
   "FluorescenceScanId": 0,
   "FluorescenceScanId2": 0,
   "FluorescenceScanId3": 0,
   "InterferenceScan": false,
   "InterferenceScanId": 0,
   "InterferenceScanId2": 0,
   "InterferenceScanId3": 0,
   "SampleName": "Cell 3",
   "Used": false,
   "WavelengthScan": false,
   "WavelengthScanId": 0,
   "WavelengthScanId2": 0,
   "WavelengthScanId3": 0
  },
  {
   "AbsorbanceScan": false,
   "AbsorbanceScanId": 0,
   "AbsorbanceScanId2": 0,
   "AbsorbanceScanId3": 0,
   "CellParamId": 1040,
   "CellPosition": 4,
   "CellSectors": 99,
   "CenterpieceTypeId": 0,
   "Comments": null,
   "FluorescenceScan": false,
   "FluorescenceScanId": 0,
   "FluorescenceScanId2": 0,
   "FluorescenceScanId3": 0,
   "InterferenceScan": false,
   "InterferenceScanId": 0,
   "InterferenceScanId2": 0,
   "InterferenceScanId3": 0,
   "SampleName": "Cell 4",
   "Used": false,
   "WavelengthScan": false,
   "WavelengthScanId": 0,
   "WavelengthScanId2": 0,
   "WavelengthScanId3": 0
  }
 ],
 "CentrifugeRunProfile": [
  {
   "BrakingRate": 0,
   "FugeRunProfileId": 105,
   "HoldSpeedAfterFinal": true,
   "HoldTempAfterFinal": true,
   "SetTempBeforeStart": true,
   "StageAccelRate": "{0,0}",
   "StageCellParameterIds": "{{1033,1034,1035,1036},{1037,1038,1039,1040}}",
   "StageDuration": "{0,0}",
   "StageRPM": "{0,45000}",
   "StageStart": "{600,0}",
   "Stages": 2,
   "StepBraking": false,
   "SystemStatusInterval": 1,
   "Temperature": 20,
   "Used": false
  }
 ],
 "ExperimentDefinition": [
  {
   "CellCount": 4,
   "Comments": "Run by Operator_UL2, GMP: T01-LNP-UV1-12121432 based on project WF-OQ-01_validation_project__owner__analyst1_",
   "ExperimentId": 105,
   "FugeRunProfileId": 105,
   "Name": "T01-LNP-UV1-12121432",
   "Project": null,
   "Researcher": "Operator_UL2, GMP",
   "UseCount": 0,
   "Used": false
  }
 ],
 "InterferenceScanParameters": []
})JSON";

// The designed protocol as saved; the export repeated its XML declaration.
const char* const kProtocolXml = R"XML(<?xml version="1.0"?><?xml version="1.0"?>
<!DOCTYPE US_RunProtocol>
<ProtocolData version="1.0">
    <protocol description="T01-proto-12121432" guid="103bb8de-f764-4455-a14a-14796366081e" project="WF-OQ-01 validation project (owner: analyst1)" projectid="101" optima_host="192.168.1.1" investigator="107: Operator_UL2, GMP" temperature="20" temeq_delay="10" framework="">
        <rotor laboratory="UTHSCSA Lab #1" rotor="Default 1002 (AN60)" calibration="12 December 2026" labid="1" rotid="2" calid="2" absid="2" instid="1" instname="Optima 1" operid="107" opername="GMP Operator_UL2" exptype="Velocity" labguid="c61cedd3-dd0f-3db4-1118-ee4db019bcfd" rotguid="bb014301-6b8b-f0f4-81b5-8ae36dac9ed5" calguid="ca6d718b-db7a-4744-894d-ad73f8ee3569" absguid="fda22413-8d1a-4ef4-a9fc-620d0c00d434"/>
        <speed spin_down="0" radial_calibration="0">
            <speedstep rotorspeed="45000" acceleration="400" duration="0d 05:30:00" delay="0d 00:02:00" scan_interval="0d 00:00:16" scancount="1175" delay_int="0d 00:05:00" scan_interval_int="0d 00:00:05" scancount_int="0" stage_delay="0d 00:00:00"/>
        </speed>
        <cells total_holes="4" used_holes="2">
            <cell id="2" centerpiece="Epon 2-channel standard" windows="quartz"/>
            <cell id="4" counterbalance="Beckman counterbalance"/>
        </cells>
        <solutions>
            <solution channel="2 / A, sample [right]" name="DNA fragment, 196 bp MS | 20mM CaCl2 50mM Tris 150mM NaCl  (1 )" id="2008" chan_comment="DNA fragment, 196 bp MS | 20mM CaCl2 50mM Tris 150mM NaCl  (1 )"/>
            <solution channel="2 / B, reference [left]" name="DNA fragment, 196 bp MS | 20mM CaCl2 50mM Tris 150mM NaCl  (1 )" id="2008" chan_comment="DNA fragment, 196 bp MS | 20mM CaCl2 50mM Tris 150mM NaCl  (1 )"/>
        </solutions>
        <optics>
            <optical_system channel="2 / A, sample [right]" scan1="UV/visible"/>
            <optical_system channel="2 / B, reference [left]" scan1="UV/visible"/>
        </optics>
        <ranges>
            <range channel="2 / A, sample [right]" start_radius="5.75" end_radius="7.25" abde_buffer="0" abde_mwl_deconv="0">
                <wavelength lambda="280"/>
            </range>
            <range channel="2 / B, reference [left]" start_radius="5.75" end_radius="7.25" abde_buffer="0" abde_mwl_deconv="0">
                <wavelength lambda="280"/>
            </range>
        </ranges>
        <aprofile name="T01-proto-12121432" guid="103bb8de-f764-4455-a14a-14796366081e"/>
    </protocol>
</ProtocolData>

)XML";

struct Statement
{
   QString     table;
   QStringList columns;
   QStringList values;
   int         id{ 0 };
};

// Splits a VALUES list at commas outside quotes
QStringList splitValues( const QString& text )
{
   QStringList out;
   QString     cur;
   bool        quoted = false;
   for ( const QChar c : text )
   {
      if ( c == '\'' )
         quoted = !quoted;
      if ( c == ',' && !quoted )
      {
         out << cur.trimmed();
         cur.clear();
         continue;
      }
      cur += c;
   }
   out << cur.trimmed();
   return out;
}

Statement parse( const QString& sql, int id )
{
   static const QRegularExpression rx( "^INSERT INTO \"AUC_schema\"\\.\"(\\w+)\" \\((.*)\\) VALUES \\((.*)\\) RETURNING \"\\w+\"$" );
   const QRegularExpressionMatch   m = rx.match( sql );
   Statement                       s;
   EXPECT_TRUE( m.hasMatch() ) << sql.toStdString();
   s.table   = m.captured( 1 );
   s.columns = m.captured( 2 ).remove( '"' ).split( "," );
   s.values  = splitValues( m.captured( 3 ) );
   s.id      = id;
   return s;
}

QString unquote( QString v )
{
   if ( v.startsWith( '\'' ) && v.endsWith( '\'' ) )
      v = v.mid( 1, v.size() - 2 );
   if ( v == "TRUE" )
      v = "true";
   return v;
}

QString jsonText( const QJsonValue& v )
{
   if ( v.isBool() )
      return v.toBool() ? "true" : "false";
   if ( v.isDouble() )
      return QString::number( v.toDouble() );
   return v.toString();
}

// Replaces the IDs in a value by their ordinal among the referenced table's rows
QString ordinals( const QString& value, const QMap<int, int>& order )
{
   QString                         out = value;
   static const QRegularExpression num( "\\d+" );
   QRegularExpressionMatchIterator it  = num.globalMatch( value );
   QList<QRegularExpressionMatch>  ms;
   while ( it.hasNext() )
      ms.prepend( it.next() );
   for ( const auto& m : ms )
      out.replace( m.capturedStart(), m.capturedLength(), "#" + QString::number( order.value( m.captured().toInt(), -1 ) ) );
   return out;
}

US_RunProtocol designedProtocol()
{
   QString xml = kProtocolXml;
   xml.replace( "<?xml version=\"1.0\"?><?xml version=\"1.0\"?>", "<?xml version=\"1.0\"?>" );
   US_RunProtocol   proto;
   QXmlStreamReader xmli( xml );
   while ( !xmli.atEnd() )
   {
      xmli.readNext();
      if ( xmli.isStartElement() && xmli.name().toString() == "ProtocolData" )
      {
         proto.fromXml( xmli );
         break;
      }
   }
   proto.runname   = "T01-LNP-UV1-12121432";
   proto.exp_label = "T01-LNP-UV1-12121432";
   return proto;
}

QStringList dryRun( const US_RunProtocol& proto, US_OptimaSubmit::Result& result )
{
   US_OptimaSubmitDryRun   submitter;
   US_OptimaSubmit::Input  input;
   input.protocol        = &proto;
   input.nholes          = 4;
   input.opticalProfiles = US_OptimaSubmit::opticalProfiles( proto.rpOptic );
   result                = submitter.submit( input );
   return submitter.statements;
}
} // namespace

TEST( US_OptimaSubmit, ProtocolXmlKeepsStoredScanCountAfterRestore )
{
   US_RunProtocol proto = designedProtocol();
   ASSERT_EQ( proto.rpSpeed.nstep, 1 );
   EXPECT_EQ( proto.rpSpeed.ssteps[0].scancount, 1175 );

   // Read back, the second-truncated interval gives another plan
   EXPECT_EQ( US_OptimaSubmit::absorbancePlan( proto.rpSpeed.ssteps[0].duration, proto.rpSpeed.ssteps[0].scanintv,
                                               proto.rpSpeed.ssteps[0].scanintv_min, 1 ).count, 1237 );

   US_OptimaSubmit::restoreScanIntervals( proto );
   const auto plan = US_OptimaSubmit::absorbancePlan( proto.rpSpeed.ssteps[0].duration, proto.rpSpeed.ssteps[0].scanintv,
                                                      proto.rpSpeed.ssteps[0].scanintv_min, 1 );
   EXPECT_EQ( plan.count, 1175 );
   EXPECT_EQ( int( plan.interval ), 16 );
}

TEST( US_OptimaSubmit, DryRunMatchesDesktopRows )
{
   US_RunProtocol proto = designedProtocol();
   US_OptimaSubmit::restoreScanIntervals( proto );

   US_OptimaSubmit::Result result;
   const QStringList       statements = dryRun( proto, result );
   ASSERT_TRUE( result.ok() ) << result.message.toStdString();
   EXPECT_EQ( result.scanCount, 1175 );

   QMap<QString, QList<Statement>> actual;
   QMap<int, int>                  dryOrder; // dry-run ID -> ordinal in its table
   for ( int i = 0; i < statements.size(); ++i )
   {
      const Statement s = parse( statements[i], i + 1 );
      dryOrder[s.id]    = actual[s.table].size();
      actual[s.table] << s;
   }
   EXPECT_EQ( actual.keys(), QStringList( { "AbsorbanceScanParameters", "CellParameters", "CentrifugeRunProfile",
                                            "ExperimentDefinition" } ) );

   const QJsonObject rows = QJsonDocument::fromJson( kRows ).object();
   const QMap<QString, QString> key = { { "AbsorbanceScanParameters", "ScanId" },
                                        { "InterferenceScanParameters", "ScanId" },
                                        { "CellParameters", "CellParamId" },
                                        { "CentrifugeRunProfile", "FugeRunProfileId" },
                                        { "ExperimentDefinition", "ExperimentId" } };
   QMap<QString, QMap<int, int>> rowOrder; // table -> row ID -> ordinal
   for ( auto t = key.cbegin(); t != key.cend(); ++t )
   {
      const QJsonArray list = rows.value( t.key() ).toArray();
      for ( int i = 0; i < list.size(); ++i )
         rowOrder[t.key()][list[i].toObject().value( t.value() ).toInt()] = i;
      EXPECT_EQ( list.size(), actual.value( t.key() ).size() ) << t.key().toStdString();
   }

   const QMap<QString, QString> refers = { { "AbsorbanceScanId", "AbsorbanceScanParameters" },
                                           { "InterferenceScanId", "InterferenceScanParameters" },
                                           { "StageCellParameterIds", "CellParameters" },
                                           { "FugeRunProfileId", "CentrifugeRunProfile" } };
   int compared = 0;
   for ( auto t = actual.cbegin(); t != actual.cend(); ++t )
   {
      const QJsonArray list = rows.value( t.key() ).toArray();
      for ( int i = 0; i < t.value().size() && i < list.size(); ++i )
      {
         const Statement&  s   = t.value()[i];
         const QJsonObject row = list[i].toObject();
         for ( int c = 0; c < s.columns.size(); ++c )
         {
            const QString column = s.columns[c];
            QString       sent   = unquote( s.values.value( c ) );
            QString       stored = jsonText( row.value( column ) );
            if ( sent == "DEFAULT" )
            { // The column default, a blank radial path
               EXPECT_EQ( stored, " " ) << column.toStdString();
               continue;
            }
            if ( refers.contains( column ) )
            {
               sent   = ordinals( sent, dryOrder );
               stored = ordinals( stored, rowOrder.value( refers[column] ) );
            }
            EXPECT_EQ( sent.toStdString(), stored.toStdString() ) << t.key().toStdString() << "[" << i << "]." << column.toStdString();
            ++compared;
         }
      }
   }
   EXPECT_GT( compared, 40 );

   // The details the run continues with
   EXPECT_EQ( result.details.value( "CellChNumber" ), "2" );
   EXPECT_EQ( result.details.value( "TripleNumber" ), "2" );  // As the desktop run recorded
   EXPECT_EQ( result.details.value( "invID_passed" ), "107" );
   EXPECT_EQ( result.details.value( "OptimaName" ), "Optima 1" );
   EXPECT_EQ( result.details.value( "operatorID" ), "107" );
   EXPECT_EQ( result.details.value( "expType" ), "VELOCITY" );
   EXPECT_EQ( result.details.value( "gmpRun" ), "YES" );
}

TEST( US_OptimaSubmit, ScanCountIsCappedAt1500 )
{
   US_RunProtocol proto = designedProtocol();
   proto.rpSpeed.ssteps[0].duration     = 40000.0;
   proto.rpSpeed.ssteps[0].scanintv     = 5.0;
   proto.rpSpeed.ssteps[0].scanintv_min = 1.0;

   // A plan reaching 1500 scans is capped at 1500, which the submission accepts
   const auto capped = US_OptimaSubmit::absorbancePlan( 40000.0, 5.0, 1.0, 1 );
   EXPECT_EQ( capped.count, 1500 );
   EXPECT_TRUE( capped.adjusted );

   US_OptimaSubmit::Result result;
   const QStringList       statements = dryRun( proto, result );
   EXPECT_TRUE( result.ok() );
   EXPECT_EQ( result.scanCount, 1500 );
   EXPECT_FALSE( statements.isEmpty() );
}

TEST( US_OptimaSubmit, PlansFollowTheRangesPanel )
{
   // Interval above the minimum for all wavelengths
   auto p = US_OptimaSubmit::absorbancePlan( 19800.0, 16.85, 16.85, 1 );
   EXPECT_EQ( p.count, 1175 );
   EXPECT_EQ( int( p.interval ), 16 );
   EXPECT_FALSE( p.adjusted );

   // Not above it: the whole-second minimum times the wavelengths
   p = US_OptimaSubmit::absorbancePlan( 19800.0, 16.0, 16.85, 3 );
   EXPECT_EQ( p.count, int( 19800.0 / 48.0 ) );
   EXPECT_EQ( int( p.interval ), 48 );
   EXPECT_TRUE( p.adjusted );

   // Interference: five seconds per cell, then the 1500 scan cap
   p = US_OptimaSubmit::interferencePlan( 9000.0, 5.0, 4 );
   EXPECT_EQ( int( p.interval ), 10 );
   EXPECT_EQ( p.count, 900 );
   EXPECT_TRUE( p.adjusted );
   p = US_OptimaSubmit::interferencePlan( 19800.0, 5.0, 4 );
   EXPECT_EQ( int( p.interval ), 13 );
   EXPECT_EQ( p.count, 1500 );
}

TEST( US_OptimaSubmit, OpticalProfilesSkipUninstalledSystems )
{
   US_RunProtocol::RunProtoOptics optics;
   optics.nochan = 2;
   optics.chopts.resize( 2 );
   optics.chopts[0].channel = "1 / A";
   optics.chopts[0].scan1   = "UV/visible";
   optics.chopts[0].scan2   = "Rayleigh Interference";
   optics.chopts[1].channel = "1 / B";
   optics.chopts[1].scan1   = "(not installed)";
   EXPECT_EQ( US_OptimaSubmit::opticalProfiles( optics ), QStringList( "1 / A:UV/visible:Rayleigh Interference" ) );
}

TEST( US_OptimaSubmit, ProtDevDetailsFollowTheDataSource )
{
   US_RunProtocol proto = designedProtocol();
   proto.protoname      = "P";
   proto.protoGUID      = "G";

   QMap<QString, QString> passed = { { "dataSource", "dataDiskAUC:Absorbance" }, { "experimentId", "9" } };
   auto                   d      = US_OptimaSubmit::protDevDetails( passed, proto, "/data/run" );
   EXPECT_EQ( d.value( "status" ), "EDITING" );
   EXPECT_EQ( d.value( "experimentId" ), "0" );
   EXPECT_EQ( d.value( "dataPath" ), "/data/run" );
   EXPECT_EQ( d.value( "devRecord" ), "YES" );
   EXPECT_EQ( d.value( "gmpRun" ), "YES" );
   EXPECT_EQ( d.value( "protocolName" ), "P" );
   EXPECT_EQ( d.value( "aprofileguid" ), "G" );

   passed[ "dataSource" ] = "INSTRUMENT";
   d                      = US_OptimaSubmit::protDevDetails( passed, proto, "" );
   EXPECT_EQ( d.value( "status" ), "LIVE_UPDATE" );
   EXPECT_EQ( d.value( "experimentId" ), "9" );
}
