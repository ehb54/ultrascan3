#!/usr/bin/env python3
"""Writes SQL that seeds a disposable database, loaded with us3_sql, with one GMP run at EDITING whose data is a
published Optima artifact: the people, hardware, solution, protocol and analysis profile a baseline record names,
and the record's exported files as the artifact.

  seed-autoflow-fixture.py BASELINE_DIR AUTOFLOW_ID > seed.sql

BASELINE_DIR is a us_gmp_baseline record (21-lims-submission-rows.json, export/). The protocol's own IDs are kept
(lab, instrument, rotor, calibration, project, solution, operator), so its XML is stored unchanged. Passwords:
every person's is "fixture-pw"; person 900 is the LIMS service login (level 3). Rows the schema already
holds under these IDs (us3_hardware_data) are replaced.
"""
import hashlib
import json
import os
import re
import sys

CHUNK = 4 * 1024 * 1024


def q(v):
    if v is None:
        return "NULL"
    if isinstance(v, int):
        return str(v)
    return "'" + str(v).replace("\\", "\\\\").replace("'", "''") + "'"


def main():
    base, autoflow = sys.argv[1], int(sys.argv[2])
    rows = json.load(open(os.path.join(base, "21-lims-submission-rows.json")))
    proto = rows["protocol"][0]
    prof = rows["analysisprofile"][0]
    af = rows["autoflow"][0]
    xml = proto["xml"]

    def attr(name):
        return re.search(r'\b%s="([^"]*)"' % name, xml).group(1)

    lab, inst, rotor, cal, absrot = (int(attr(n)) for n in ("labid", "instid", "rotid", "calid", "absid"))
    oper, project = int(attr("operid")), int(attr("projectid"))
    solution = int(re.search(r'<solution [^>]*\bid="(\d+)"', xml).group(1))
    exp_dir = os.path.join(base, "export")
    files = sorted(os.listdir(exp_dir))
    run_name = files[0].split(".RI.")[0].split(".IP.")[0].split(".time_state")[0]
    entries = []
    for f in files:
        data = open(os.path.join(exp_dir, f), "rb").read()
        entries.append({"name": f, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()})
    manifest = json.dumps({"format": "uslims-optima-artifact", "version": 1, "run_name": run_name, "files": entries},
                          separators=(",", ":"))
    msha = hashlib.sha256(manifest.encode()).hexdigest()
    native_exp, native_run = int(af["expID"]), int(af["runID"])
    ref = "optima-artifact://%d/%d/%d/%s/%s" % (inst, native_exp, native_run, msha, run_name)
    pw = hashlib.md5(b"fixture-pw").hexdigest()

    out = ["SET FOREIGN_KEY_CHECKS = 0;"]
    people = [(oper, "Operator_UL2", 2), (oper + 1, "Reviewer_UL2", 2), (oper + 2, "Approver_UL2", 2),
              (900, "Service", 3)]
    for pid, lname, level in people:
        out.append("INSERT INTO people (personID, personGUID, fname, lname, email, password, activated, "
                   "account_enabled, userlevel, gmpReviewerRole, userNamePAM) VALUES (%d, %s, 'GMP', %s, %s, %s, 1, 1, "
                   "%d, 'NONE', %s);" % (pid, q("00000000-0000-4000-8000-%012d" % pid), q(lname),
                                         q("p%d@fixture.test" % pid), q(pw), level, q("fixture%d" % pid)))
    for channel in range(1, 9):
        out.append("INSERT INTO channel (channelID, channelGUID) VALUES (%d, %s);"
                   % (channel, q("00000000-0000-4000-e000-%012d" % channel)))
    out.append("INSERT INTO lab (labID, labGUID, name) VALUES (%d, %s, 'UTHSCSA Lab #1');" % (lab, q(attr("labguid"))))
    out.append("INSERT INTO instrument (instrumentID, labID, name, serialNumber, optimaHost, selected) VALUES "
               "(%d, %d, 'Optima 1', 'OPT-1', '192.168.1.1', 1);" % (inst, lab))
    out.append("INSERT INTO permits (personID, instrumentID) VALUES (%d, %d);" % (oper, inst))
    out.append("INSERT INTO rotor (rotorID, abstractRotorID, labID, rotorGUID, name, serialNumber) VALUES "
               "(%d, %d, %d, %s, 'Default 1002', '1002');" % (rotor, absrot, lab, q(attr("rotguid"))))
    out.append("INSERT INTO rotorCalibration (rotorCalibrationID, rotorID, rotorCalibrationGUID, label, coeff1, coeff2, "
               "dateUpdated) VALUES (%d, %d, %s, '12 December 2026', 0, 0, '2026-12-12 00:00:00');"
               % (cal, rotor, q(attr("calguid"))))
    out.append("INSERT INTO project (projectID, projectGUID, description, status) VALUES (%d, %s, %s, 'submitted');"
               % (project, q("00000000-0000-4000-9000-%012d" % project), q(attr("project"))))
    out.append("INSERT INTO projectPerson (projectID, personID) VALUES (%d, %d);" % (project, oper))
    out.append("INSERT INTO buffer (bufferID, bufferGUID, description, compressibility, pH, viscosity, density, manual) "
               "VALUES (2008, %s, '20mM CaCl2 50mM Tris 150mM NaCl', 0, 7, 1.0, 1.0, 1);"
               % q("00000000-0000-4000-a000-000000002008"))
    out.append("INSERT INTO bufferPerson (bufferID, personID, private) VALUES (2008, %d, 0);" % oper)
    out.append("INSERT INTO analyte (analyteID, analyteGUID, type, vbar, description, molecularWeight, doubleStranded) "
               "VALUES (2008, %s, 'DNA', 0.55, 'DNA fragment, 196 bp MS', 120000, 1);"
               % q("00000000-0000-4000-b000-000000002008"))
    out.append("INSERT INTO analytePerson (analyteID, personID) VALUES (2008, %d);" % oper)
    out.append("INSERT INTO solution (solutionID, solutionGUID, description, commonVbar20, storageTemp) VALUES "
               "(%d, %s, %s, 0.55, 20);" % (solution, q("00000000-0000-4000-c000-%012d" % solution),
                                           q(re.search(r'<solution [^>]*\bname="([^"]*)"', xml).group(1))))
    out.append("INSERT INTO solutionBuffer (solutionID, bufferID) VALUES (%d, 2008);" % solution)
    out.append("INSERT INTO solutionAnalyte (solutionID, analyteID, amount) VALUES (%d, 2008, 1);" % solution)
    out.append("INSERT INTO solutionPerson (solutionID, personID) VALUES (%d, %d);" % (solution, oper))
    out.append("INSERT INTO protocol (protocolID, protocolGUID, description, xml, optimaHost, rotorID, aprofileGUID) "
               "VALUES (%s, %s, %s, %s, %s, %d, %s);" % (proto["protocolID"], q(proto["protocolGUID"]),
                                                         q(proto["description"]), q(xml), q(proto["optimaHost"]),
                                                         rotor, q(proto["aprofileGUID"])))
    out.append("INSERT INTO protocolPerson (protocolID, personID) VALUES (%s, %d);" % (proto["protocolID"], oper))
    out.append("INSERT INTO analysisprofile (aprofileID, aprofileGUID, name, xml, reportMask, combinedPlots) VALUES "
               "(%s, %s, %s, %s, %s, %s);" % (prof["aprofileID"], q(prof["aprofileGUID"]), q(prof["name"]), q(prof["xml"]),
                                             q(prof.get("reportMask")), q(prof.get("combinedPlots"))))
    for r in rows["autoflowReport"]:
        out.append("INSERT INTO autoflowReport (reportID, reportGUID, channelName, totalConc, totalConcTol, rmsdLimit, "
                   "avIntensity, expDuration, expDurationTol, wavelength, tripleDropped, reportMaskJson, aprofileID) "
                   "VALUES (%s);" % ", ".join(q(r[k]) for k in (
                       "reportID", "reportGUID", "channelName", "totalConc", "totalConcTol", "rmsdLimit", "avIntensity",
                       "expDuration", "expDurationTol", "wavelength", "tripleDropped", "reportMaskJson")) +
                   "")
        out[-1] = out[-1][:-2] + ", %s);" % prof["aprofileID"]
    e = rows["autoflowGMPReportEsign"][0]
    names = lambda pid, lname: '["%d. %s, GMP"]' % (pid, lname)
    out.append("INSERT INTO autoflowGMPReportEsign (ID, autoflowID, autoflowName, operatorListJson, reviewersListJson, "
               "approversListJson, smeListJson, eSignStatusAll, createUpdateLogJson) VALUES (%d, %d, %s, %s, %s, %s, "
               "'[\"\"]', 'NO', %s);" % (autoflow, autoflow, q(e["autoflowName"]), q(names(oper, "Operator_UL2")),
                                        q(names(oper + 1, "Reviewer_UL2")), q(names(oper + 2, "Approver_UL2")),
                                        q(e["createUpdateLogJson"])))
    st = rows["autoflowStatus"][0]
    out.append("INSERT INTO autoflowStatus (ID, autoflowID, createdGMPrun, createdGMPrunts) VALUES (%d, %d, %s, %s);"
               % (autoflow, autoflow, q(st["createdGMPrun"]), q(st["createdGMPrunts"])))
    out.append("INSERT INTO autoflowStages (autoflowID) VALUES (%d);" % autoflow)
    out.append("INSERT INTO autoflow (ID, protName, cellChNum, tripleNum, duration, runName, expID, runID, status, "
               "dataPath, optimaName, runStarted, invID, created, corrRadii, expAborted, label, gmpRun, aprofileGUID, "
               "operatorID, statusID, devRecord, gmpReviewID, expType, dataSource) VALUES (%d, %s, %s, %s, %s, %s, %d, "
               "%d, 'EDITING', %s, %s, %s, %d, %s, 'YES', 'NO', %s, 'YES', %s, %d, %d, 'NO', %d, 'VELOCITY', "
               "'INSTRUMENT');" % (autoflow, q(af["protName"]), q(af["cellChNum"]), q(af["tripleNum"]), af["duration"],
                                   q(af["runName"]), native_exp, native_run, q(ref), q(af["optimaName"]),
                                   q(af["runStarted"]), oper, q(af["created"]), q(af["label"]), q(af["aprofileGUID"]),
                                   oper, autoflow, autoflow))
    out.append("INSERT INTO optimaArtifact (artifactID, importIdentity, operationID, bindingID, instrumentID, "
               "autoflowID, nativeExperimentID, nativeRunID, protocolRevision, inputSHA256, converterVersion, manifest, "
               "manifestSHA256, dataPath, publishedBy, publishedAt) VALUES (%d, %s, %s, 1, %d, %d, %d, %d, 1, %s, "
               "'fixture', %s, %s, %s, 900, '2026-12-13 00:00:00');"
               % (autoflow, q("optima:%d:%d:%d" % (inst, native_exp, native_run)),
                  q("00000000-0000-4000-d000-%012d" % autoflow), inst, autoflow, native_exp, native_run, q(msha),
                  q(manifest), q(msha), q(ref)))
    for ordinal, entry in enumerate(entries):
        data = open(os.path.join(exp_dir, entry["name"]), "rb").read()
        chunks = [data[i:i + CHUNK] for i in range(0, len(data), CHUNK)] or [b""]
        out.append("INSERT INTO optimaArtifactFile (artifactID, ord, fileName, bytes, sha256, chunks) VALUES "
                   "(%d, %d, %s, %d, %s, %d);" % (autoflow, ordinal, q(entry["name"]), entry["bytes"],
                                                 q(entry["sha256"]), len(chunks)))
        for seq, c in enumerate(chunks):
            out.append("INSERT INTO optimaArtifactChunk (artifactID, ord, seq, chunk) VALUES (%d, %d, %d, X'%s');"
                       % (autoflow, ordinal, seq, c.hex()))
    out.append("SET FOREIGN_KEY_CHECKS = 1;")
    sys.stdout.write("\n".join(o.replace("INSERT INTO", "REPLACE INTO", 1) for o in out) + "\n")


if __name__ == "__main__":
    main()
