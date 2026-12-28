//! \file test_oc_submit_adapter.cpp
// The submission adapter's reading of the reviewed input, through its dry run (no instrument database).
#include <gtest/gtest.h>

#include "oc_submit_adapter.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>

using namespace US_OptimaConnector;

namespace
{
// A stored GMP protocol (one cell, UV/visible); the run name and label are not part of it
const char* const kProtocolXml = R"XML(<?xml version="1.0"?>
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

ReviewedInput input( const QJsonObject& run )
{
   QJsonObject o{ { "contract", 1 }, { "protocol_xml", QString( kProtocolXml ) }, { "rotor_holes", 4 }, { "run", run } };
   ReviewedInput r;
   r.input = QJsonDocument( o ).toJson( QJsonDocument::Compact );
   return r;
}
}

TEST( OcSubmitAdapter, TheRunNameAndLabelComeFromTheReviewedInput )
{
   OptimaSubmitter submitter( nullptr );
   SubmitOutcome   out;
   QString         error;
   ASSERT_TRUE( submitter.describe( input( { { "name", "T10-LNP-UV1-1" }, { "label", "Lot 7" } } ), 101, out, error ) )
      << error.toStdString();
   EXPECT_EQ( out.details.value( "experimentName" ), "T10-LNP-UV1-1" );
   EXPECT_EQ( out.details.value( "experimentId" ), "101" );

   EXPECT_FALSE( submitter.describe( input( {} ), 101, out, error ) );
   EXPECT_TRUE( error.contains( "names no run" ) ) << error.toStdString();
}

int main( int argc, char** argv )
{
   QCoreApplication app( argc, argv );
   ::testing::InitGoogleTest( &argc, argv );
   return RUN_ALL_TESTS();
}
