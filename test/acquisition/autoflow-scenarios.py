#!/usr/bin/env python3
"""Runs us_gmp_autoflow through its decision and failure cases on fresh copies of a seeded fixture database and
checks what it stored. Each case reloads the database from TEMPLATE_SQL and SEED_SQL first.

  autoflow-scenarios.py --sql "mariadb -uroot -pPW" --load "CMD DB" --helper "CMD OPERATION DB" [--combined] DB > results.json
  autoflow-scenarios.py ... --mwl --load-imported "CMD DB" DB > results.json

--sql runs a statement against DB (DB is appended); --load reloads DB (DB is appended); --helper runs one operation
with the request on stdin (operation and DB are appended) and prints the result. --combined runs the cases of the
combined fixture (make-optics-fixture.py ri_ip) instead of the intensity one. --mwl runs the refusals of a run with
several wavelengths per channel (make-mwl-fixture.py): --load seeds it at EDITING, --load-imported after the
desktop's import. Exit 0 when every check passes.
"""
import argparse
import json
import shlex
import subprocess
import sys

ACTOR = {"autoflow_id": 501, "actor_person_id": 107, "actor_guid": "00000000-0000-4000-8000-000000000107"}
OP = "5a1e0000-0000-4000-8000-0000000000%02d"


class Case:
    def __init__(self, args, name, load=None):
        self.a, self.name, self.checks, self.calls = args, name, [], []
        subprocess.run(shlex.split(load or args.load) + [args.db], check=True, capture_output=True)

    def sql(self, statement):
        out = subprocess.run(shlex.split(self.a.sql) + [self.a.db, "-N", "-B", "-e", statement], capture_output=True,
                             text=True, check=True).stdout
        return [line.split("\t") for line in out.splitlines()]

    def one(self, statement):
        rows = self.sql(statement)
        return rows[0][0] if rows else None

    def run(self, operation, request):
        p = subprocess.run(shlex.split(self.a.helper) + [operation, self.a.db], input=json.dumps(request),
                           capture_output=True, text=True)
        try:
            result = json.loads(p.stdout)
        except ValueError:
            result = {"unparsed": p.stdout[-500:]}
        self.calls.append({"operation": operation, "request": request, "exit": p.returncode, "result": result})
        return p.returncode, result

    def check(self, what, ok, detail=None):
        self.checks.append({"check": what, "ok": bool(ok), "detail": detail})

    def save(self, operation, prepared, n, extra=None, comment="Scenario"):
        req = dict(ACTOR, operation_id=OP % n, version=prepared.get("version", ""), comment=comment, **(extra or {}))
        return self.run(operation, req)

    def report(self):
        return {"case": self.name, "ok": all(c["ok"] for c in self.checks), "checks": self.checks, "calls": self.calls}


def nothing_saved(c, status):
    c.check("run still at " + status, c.one("SELECT status FROM autoflow WHERE ID = 501") == status)
    c.check("no runnable request", c.one("SELECT COUNT(*) FROM autoflowAnalysis") == "0")
    c.check("no operation record", c.one("SELECT COUNT(*) FROM operationRecord") in ("0", "1") if status == "EDIT_DATA"
            else c.one("SELECT COUNT(*) FROM operationRecord") == "0")


def import_default(c, n=1):
    rc, prep = c.run("import-prepare", ACTOR)
    rc2, saved = c.save("import-save", prep, n)
    return rc == 0 and rc2 == 0


def adjusted(args):
    c = Case(args, "adjusted decisions: reference centre, dropped channel, changed meniscus")
    dec = {"reference_center": 5.875, "drop_channels": ["2 / B"], "drop_comment": "Channel B leaked"}
    rc, prep = c.run("import-prepare", dict(ACTOR, **dec))
    c.check("prepare completes", rc == 0, prep.get("message"))
    c.check("preview shows the decided reference", prep.get("reference", {}).get("center") == 5.875 and
            not prep.get("reference", {}).get("automatic", True), prep.get("reference"))
    c.check("preview drops 2 / B", prep.get("dropped_channels") == ["2 / B"], prep.get("dropped_channels"))
    rc, saved = c.save("import-save", prep, 1, dec)
    c.check("import save completes", rc == 0, saved.get("message"))
    c.check("only channel A stored", c.sql("SELECT filename FROM rawData") ==
            [["Mock-Respond-T01-LNP-UV1-12121432-run10.RI.2.A.280.auc"]])
    st = json.loads(c.one("SELECT importRI FROM autoflowStatus WHERE autoflowID = 501") or "{}")
    c.check("import status records the manual reference, the drop comment and the dropped channel",
            st.get("RefScan") == "manual" and st.get("Dropped") == [{"Selected Channel": "Channel B leaked"}] and
            st.get("DroppedItems") == [{"Selected Channel": "2 / B"}], st)
    edec = {"triples": {"2.A.280": {"meniscus": 5.9, "reason": "Meniscus picked from the plot"}}}
    rc, eprep = c.run("edit-prepare", dict(ACTOR, **edec))
    c.check("edit prepare completes", rc == 0, eprep.get("message"))
    t = (eprep.get("triples") or [{}])[0]
    c.check("preview uses the decided meniscus", t.get("meniscus") == 5.9 and abs(t.get("data_left", 0) - 5.93) < 1e-9, t)
    c.check("one request for the remaining triple", len(eprep.get("requests", [])) == 1, eprep.get("requests"))
    rc, esaved = c.save("edit-save", eprep, 2, edec)
    c.check("edit save completes", rc == 0, esaved.get("message"))
    xml = c.one("SELECT CONVERT(data USING utf8) FROM editedData WHERE rawDataID IS NOT NULL") or ""
    c.check("edit file holds the decided meniscus", 'meniscus radius="5.90000000"' in xml and
            'data_range left="5.93000000"' in xml, xml[-400:])
    est = json.loads(c.one("SELECT editRI FROM autoflowStatus WHERE autoflowID = 501") or "{}")
    c.check("edit status records the manual meniscus and its reason", "Meniscus picked from the plot" in json.dumps(est)
            and "manual" in json.dumps(est).lower(), est)
    c.check("one request, linked from the run", c.sql("SELECT requestID, tripleName FROM autoflowAnalysis") == [["1", "2.A.280"]]
            and c.one("SELECT analysisIDs FROM autoflow WHERE ID = 501") == "1")
    return c.report()


def corrupt(args):
    c = Case(args, "corrupt artifact")
    # Storage damage: the rows are immutable to every client, so the trigger goes first
    c.sql("DROP TRIGGER optimaArtifactChunk_bu_immutable")
    c.sql("UPDATE optimaArtifactChunk SET chunk = CONCAT(LEFT(chunk, 100), 'x', SUBSTRING(chunk, 102)) "
          "WHERE ord = 0 AND seq = 0")
    rc, prep = c.run("import-prepare", ACTOR)
    c.check("prepare refuses it as not eligible (exit 4, artifact)", rc == 4 and prep.get("reason") == "artifact", prep)
    rc, saved = c.run("import-save", dict(ACTOR, operation_id=OP % 1, version="0" * 64, comment="x"))
    c.check("save refuses it without writing", rc == 4 and saved.get("reason") == "artifact", saved)
    c.check("no experiment or raw data", c.one("SELECT COUNT(*) FROM rawData") == "0" and
            c.one("SELECT COUNT(*) FROM experiment") == "0")
    nothing_saved(c, "EDITING")
    return c.report()


def stale(args):
    c = Case(args, "stale reviews")
    rc, prep = c.run("import-prepare", ACTOR)
    c.sql("UPDATE autoflow SET label = 'Relabelled after review' WHERE ID = 501")
    rc, saved = c.save("import-save", prep, 1)
    c.check("import save of a changed run is a conflict (exit 3)", rc == 3 and saved.get("reason") in ("changed", "version"),
            saved)
    nothing_saved(c, "EDITING")
    c.check("no raw data", c.one("SELECT COUNT(*) FROM rawData") == "0")
    rc, prep = c.run("import-prepare", ACTOR)
    rc, other = c.save("import-save", prep, 5, {"reference_center": 5.88})
    c.check("import save with decisions the review did not show is a conflict (exit 3)", rc == 3 and
            other.get("reason") == "changed", other)
    rc, saved = c.save("import-save", prep, 2)
    c.check("a fresh review saves", rc == 0, saved.get("message"))
    rc, eprep = c.run("edit-prepare", ACTOR)
    rc, other = c.save("edit-save", eprep, 6, {"triples": {"2.A.280": {"meniscus": 5.88, "reason": "Not reviewed"}}})
    c.check("edit save with a meniscus the review did not show is a conflict (exit 3)", rc == 3 and
            other.get("reason") == "changed", other)
    c.sql("UPDATE analysisprofile SET xml = REPLACE(xml, 'data_end=\"7\"', 'data_end=\"6.9\"')")
    rc, esaved = c.save("edit-save", eprep, 3)
    c.check("edit save after the profile changed is a conflict (exit 3)", rc == 3, esaved)
    nothing_saved(c, "EDIT_DATA")
    c.check("no edits", c.one("SELECT COUNT(*) FROM editedData WHERE rawDataID IS NOT NULL") == "0")
    return c.report()


def repeated(args):
    c = Case(args, "repeated saves")
    rc, prep = c.run("import-prepare", ACTOR)
    rc1, first = c.save("import-save", prep, 1)
    rc2, again = c.save("import-save", prep, 1)
    c.check("the same import operation returns its receipt", rc1 == 0 and rc2 == 0 and first == again, again)
    rc3, other = c.save("import-save", prep, 2)
    c.check("another import operation is a conflict (exit 3, already_saved)", rc3 == 3 and
            other.get("reason") == "already_saved", other)
    c.check("one experiment, two raw data", c.one("SELECT COUNT(*) FROM experiment") == "1" and
            c.one("SELECT COUNT(*) FROM rawData") == "2")
    rc, eprep = c.run("edit-prepare", ACTOR)
    rc1, first = c.save("edit-save", eprep, 3)
    rc2, again = c.save("edit-save", eprep, 3)
    c.check("the same edit operation returns its receipt", rc1 == 0 and rc2 == 0 and first == again, again)
    rc3, other = c.save("edit-save", eprep, 4)
    c.check("another edit operation is a conflict (exit 3)", rc3 == 3, other)
    per = c.sql("SELECT r.tripleName, COUNT(DISTINCT r.requestID), COUNT(DISTINCT e.editedDataID) FROM autoflowAnalysis r "
                "JOIN rawData d ON d.filename LIKE CONCAT('%.', REPLACE(r.tripleName, '.', '.'), '.auc') "
                "JOIN editedData e ON e.rawDataID = d.rawDataID GROUP BY r.tripleName")
    c.check("one edit and one request per triple", per == [["2.A.280", "1", "1"], ["2.B.280", "1", "1"]], per)
    return c.report()


def recovery(args):
    c = Case(args, "recovery after a failed save")
    rc, prep = c.run("import-prepare", ACTOR)
    c.sql("DELETE FROM channel")
    rc, failed = c.save("import-save", prep, 1)
    c.check("import save that fails while writing raw data reports failed (exit 6)", rc == 6, failed)
    c.check("nothing of it remains", c.one("SELECT COUNT(*) FROM experiment") == "0" and
            c.one("SELECT COUNT(*) FROM rawData") == "0" and c.one("SELECT import FROM autoflowStages") == "unknown")
    nothing_saved(c, "EDITING")
    c.sql("INSERT INTO channel (channelID, channelGUID) VALUES (1, '00000000-0000-4000-e000-000000000001'), "
          "(2, '00000000-0000-4000-e000-000000000002')")
    rc, saved = c.save("import-save", prep, 1)
    c.check("the same operation saves once the cause is fixed", rc == 0, saved.get("message"))
    rc, eprep = c.run("edit-prepare", ACTOR)
    c.sql("CREATE TRIGGER scenario_fail BEFORE INSERT ON autoflowAnalysis FOR EACH ROW "
          "SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = 'scenario failure'")
    rc, failed = c.save("edit-save", eprep, 2)
    c.check("edit save that fails creating the request reports failed (exit 6)", rc == 6, failed)
    c.check("no edits remain, nor their data set reports", c.one(
        "SELECT COUNT(*) FROM editedData WHERE rawDataID IS NOT NULL") == "0" and
        c.one("SELECT COUNT(*) FROM reportDocument") == "0")
    nothing_saved(c, "EDIT_DATA")
    c.sql("DROP TRIGGER scenario_fail")
    rc, saved = c.save("edit-save", eprep, 2)
    c.check("the same edit operation saves once the cause is fixed", rc == 0, saved.get("message"))
    c.check("run at ANALYSIS with both requests", c.one("SELECT CONCAT(status, ' ', analysisIDs) FROM autoflow") ==
            "ANALYSIS 1,2")
    return c.report()


def invalid(args):
    c = Case(args, "invalid requests")
    for req, what in ((dict(ACTOR, extra=1), "unknown field"),
                      (dict(ACTOR, reference_center=9.0), "reference outside 5.0 to 7.5"),
                      (dict(ACTOR, drop_channels=["2/B"]), "malformed channel")):
        rc, r = c.run("import-prepare", req)
        c.check("%s is invalid (exit 5)" % what, rc == 5 and r.get("result") == "invalid", r)
    rc, r = c.run("edit-prepare", dict(ACTOR, triples={"2.A.280": {"meniscus": 5.9}}))
    c.check("edit-prepare before the import is not eligible (exit 4)", rc == 4, r)
    import_default(c)
    rc, r = c.run("edit-prepare", dict(ACTOR, triples={"2.A.280": {"meniscus": 5.9, "reason": ""}}))
    c.check("a changed meniscus without a reason is invalid (exit 5)", rc == 5, r)
    rc, r = c.run("edit-prepare", dict(ACTOR, actor_person_id=108, actor_guid="00000000-0000-4000-8000-000000000108"))
    c.check("a person without authority over the run is refused", rc in (3, 4, 5) and r.get("result") != "completed", r)
    return c.report()


RUN = "Mock-Respond-T01-LNP-UV1-12121432-run10"


def mwl_import(args):
    c = Case(args, "several wavelengths per channel: the import is left to the desktop")
    rc, r = c.run("import-prepare", ACTOR)
    c.check("import-prepare is not eligible (exit 4, unsupported)", rc == 4 and r.get("reason") == "unsupported", r)
    rc, r = c.run("import-save", dict(ACTOR, operation_id=OP % 1, version="0" * 64, comment="Scenario"))
    c.check("import-save is not eligible (exit 4)", rc == 4, r)
    nothing_saved(c, "EDITING")
    c.check("no raw data", c.one("SELECT COUNT(*) FROM rawData") == "0")
    return c.report()


def mwl_edit(args):
    c = Case(args, "several wavelengths per channel: the edit of the desktop's import is left to the desktop",
             args.load_imported)
    edits = c.one("SELECT COUNT(*) FROM editedData")
    rc, r = c.run("edit-prepare", ACTOR)
    c.check("edit-prepare is not eligible (exit 4, unsupported)", rc == 4 and r.get("reason") == "unsupported", r)
    rc, r = c.run("edit-save", dict(ACTOR, operation_id=OP % 2, version="0" * 64, comment="Scenario"))
    c.check("edit-save is not eligible (exit 4)", rc == 4, r)
    nothing_saved(c, "EDIT_DATA")
    c.check("no edit added", c.one("SELECT COUNT(*) FROM editedData") == edits)
    return c.report()


def combined_adjusted(args):
    c = Case(args, "combined run: channel dropped from one optics type, interference meniscus changed")
    dec = {"reference_center": 5.875, "drop_channels": ["RI:2 / B"], "drop_comment": "Channel B leaked"}
    rc, prep = c.run("import-prepare", dict(ACTOR, **dec))
    passes = {p["data_type"]: p for p in prep.get("passes", [])}
    c.check("prepare shows the interference pass, then the intensity pass", list(passes) == ["IP", "RI"], list(passes))
    c.check("2 / B dropped from the intensity pass only", passes.get("RI", {}).get("dropped_channels") == ["2 / B"] and
            passes.get("IP", {}).get("dropped_channels") == [], prep.get("passes"))
    c.check("the reference is the intensity pass's", passes.get("RI", {}).get("reference", {}).get("center") == 5.875 and
            "reference" not in passes.get("IP", {}), prep.get("passes"))
    rc, saved = c.save("import-save", prep, 1, dec)
    c.check("import save completes", rc == 0, saved.get("message"))
    c.check("filename names both run IDs", c.one("SELECT filename FROM autoflow") == RUN + "-IP," + RUN + "-RI")
    c.check("interference keeps 2 / A, intensity keeps only 2 / A", c.sql(
        "SELECT e.runID, d.filename FROM rawData d JOIN experiment e USING(experimentID) ORDER BY d.filename") ==
        [[RUN + "-IP", RUN + "-IP.IP.2.A.660.auc"], [RUN + "-RI", RUN + "-RI.RI.2.A.280.auc"]])
    ip = json.loads(c.one("SELECT importIP FROM autoflowStatus WHERE autoflowID = 501") or "{}")
    ri = json.loads(c.one("SELECT importRI FROM autoflowStatus WHERE autoflowID = 501") or "{}")
    c.check("interference status: manual reference, nothing dropped", ip.get("RefScan") == "manual" and "Dropped" not in ip, ip)
    c.check("intensity status: decided reference, 2 / B dropped with the reason", ri.get("RefScan") == "manual" and
            ri.get("Dropped", [{}])[0].get("Selected Channel") == "Channel B leaked", ri)
    c.check("the dropped triple's intensity report is marked, not its interference one", c.sql(
        "SELECT reportID, tripleDropped FROM autoflowReport WHERE reportID IN (18, 20) ORDER BY reportID") ==
        [["18", "YES"], ["20", "none"]])
    edec = {"triples": {"2.A.660": {"meniscus": 5.9, "reason": "Fringes start at the meniscus"}}}
    rc, eprep = c.run("edit-prepare", dict(ACTOR, **edec))
    ep = {p["data_type"]: p for p in eprep.get("passes", [])}
    t = (ep.get("IP", {}).get("triples") or [{}])[0]
    c.check("the interference meniscus is the person's, with its range and air gap", t.get("meniscus") == 5.9 and
            not t.get("automatic_meniscus", True) and abs(t.get("data_left", 0) - 5.93) < 1e-9 and
            t.get("air_gap", {}).get("left") == 5.85, t)
    rc, esaved = c.save("edit-save", eprep, 2, edec)
    c.check("edit save completes", rc == 0, esaved.get("message"))
    eip = json.loads(c.one("SELECT editIP FROM autoflowStatus WHERE autoflowID = 501") or "{}")
    eri = json.loads(c.one("SELECT editRI FROM autoflowStatus WHERE autoflowID = 501") or "{}")
    c.check("interference edit status records the manual meniscus and reason",
            "Fringes start at the meniscus" in json.dumps(eip) and "manual" in json.dumps(eip).lower(), eip)
    c.check("intensity edit status is automatic", "manual" not in json.dumps(eri).lower(), eri)
    c.check("requests name each optics type's run ID", c.sql(
        "SELECT tripleName, filename FROM autoflowAnalysis ORDER BY tripleName") ==
        [["2.A.280", RUN + "-RI"], ["2.A.Interference", RUN + "-IP"]])
    xml = c.one("SELECT CONVERT(data USING utf8) FROM editedData WHERE filename LIKE '%.IP.2.A.660.xml'") or ""
    c.check("the interference edit stores the person's meniscus and the air gap",
            '<meniscus radius="5.90000000"/>' in xml and '<air_gap left="5.85000000" right="5.90000000"' in xml, xml[-600:])
    return c.report()


def combined_repeated(args):
    c = Case(args, "combined run: repeated saves")
    rc, prep = c.run("import-prepare", ACTOR)
    rc1, first = c.save("import-save", prep, 1)
    rc2, again = c.save("import-save", prep, 1)
    c.check("the same import operation returns its receipt", rc1 == 0 and rc2 == 0 and first == again, again)
    rc3, other = c.save("import-save", prep, 2)
    c.check("another import operation is a conflict (exit 3)", rc3 == 3 and other.get("reason") == "already_saved", other)
    c.check("two experiments, three raw data", c.one("SELECT COUNT(*) FROM experiment") == "2" and
            c.one("SELECT COUNT(*) FROM rawData") == "3")
    rc, eprep = c.run("edit-prepare", ACTOR)
    rc1, first = c.save("edit-save", eprep, 3)
    rc2, again = c.save("edit-save", eprep, 3)
    c.check("the same edit operation returns its receipt", rc1 == 0 and rc2 == 0 and first == again, again)
    rc3, other = c.save("edit-save", eprep, 4)
    c.check("another edit operation is a conflict (exit 3)", rc3 == 3, other)
    per = c.sql("SELECT d.filename, COUNT(DISTINCT e.editedDataID) FROM rawData d JOIN editedData e USING(rawDataID) "
                "GROUP BY d.filename ORDER BY d.filename")
    c.check("one edit per triple", [p[1] for p in per] == ["1", "1", "1"], per)
    c.check("one data set report per edit, in each optics type's report", c.sql(
        "SELECT r.runID, COUNT(*) FROM reportDocument d JOIN documentLink l USING(reportDocumentID) JOIN reportTriple t "
        "USING(reportTripleID) JOIN report r USING(reportID) GROUP BY r.runID ORDER BY r.runID") ==
        [[RUN + "-IP", "1"], [RUN + "-RI", "2"]])
    c.check("one request per triple", c.sql("SELECT tripleName, COUNT(*) FROM autoflowAnalysis GROUP BY tripleName "
                                            "ORDER BY tripleName") ==
            [["2.A.280", "1"], ["2.A.Interference", "1"], ["2.B.280", "1"]])
    return c.report()


def combined_recovery(args):
    c = Case(args, "combined run: a failure in the second optics type leaves nothing of the first")
    rc, prep = c.run("import-prepare", ACTOR)
    # Intensity raw data, written after the interference pass, loses its required experiment
    c.sql("CREATE TRIGGER scenario_fail BEFORE INSERT ON rawData FOR EACH ROW SET NEW.experimentID = "
          "IF(NEW.filename LIKE '%-RI.RI.%', NULL, NEW.experimentID)")
    rc, failed = c.save("import-save", prep, 1)
    c.check("the save fails in the intensity pass (exit 6)", rc == 6, failed)
    c.check("nothing of the interference pass remains", c.one("SELECT COUNT(*) FROM experiment") == "0" and
            c.one("SELECT COUNT(*) FROM rawData") == "0" and c.one("SELECT COUNT(*) FROM timestate") == "0" and
            c.one("SELECT import FROM autoflowStages") == "unknown" and
            c.one("SELECT CONCAT(IFNULL(importIP, ''), IFNULL(importRI, '')) FROM autoflowStatus") == "")
    nothing_saved(c, "EDITING")
    c.sql("DROP TRIGGER scenario_fail")
    rc, saved = c.save("import-save", prep, 1)
    c.check("the same operation saves once the cause is fixed", rc == 0, saved.get("message"))
    rc, eprep = c.run("edit-prepare", ACTOR)
    c.sql("CREATE TRIGGER scenario_fail BEFORE INSERT ON autoflowAnalysis FOR EACH ROW "
          "SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = 'scenario failure'")
    rc, failed = c.save("edit-save", eprep, 2)
    c.check("an edit save failing at the requests reports failed (exit 6)", rc == 6, failed)
    c.check("no edit of either optics type remains, nor their status", c.one(
        "SELECT COUNT(*) FROM editedData WHERE rawDataID IS NOT NULL") == "0" and
        c.one("SELECT COUNT(*) FROM reportDocument") == "0" and
        c.one("SELECT CONCAT(IFNULL(editIP, ''), IFNULL(editRI, '')) FROM autoflowStatus") == "")
    nothing_saved(c, "EDIT_DATA")
    c.sql("DROP TRIGGER scenario_fail")
    rc, saved = c.save("edit-save", eprep, 2)
    c.check("the same edit operation saves once the cause is fixed", rc == 0, saved.get("message"))
    c.check("run at ANALYSIS with three requests", c.one("SELECT CONCAT(status, ' ', analysisIDs) FROM autoflow") ==
            "ANALYSIS 1,2,3")
    return c.report()


def scan_view(args):
    c = Case(args, "scans returned for review")
    rc, prep = c.run("import-prepare", dict(ACTOR, scan_view={"max_scans": 5, "max_points": 100000}))
    t = (prep.get("triples") or [{}])[0]
    v = t.get("scan_view", {})
    idx = [s["index"] for s in v.get("scans", [])]
    c.check("import: five evenly spaced scans, first and last included", rc == 0 and len(idx) == 5 and idx[0] == 0 and
            idx[-1] == t.get("scans", 0) - 1, idx)
    c.check("import: every radius at full resolution", len(v.get("radius", [])) == t.get("points") and
            all(len(s["values"]) == t.get("points") for s in v.get("scans", [])), len(v.get("radius", [])))
    rc2, small = c.run("import-prepare", ACTOR)
    st = (small.get("triples") or [{}])[0].get("scan_view", {})
    c.check("import: by default at most 200 scans and 500 radii", rc2 == 0 and len(st.get("scans", [])) <= 200 and
            len(st.get("radius", [])) <= 500 and st.get("radius", [None])[-1] == v.get("radius", [None])[-1])
    c.check("what is shown does not change the version", prep.get("version") == small.get("version"))
    c.check("import readings are pseudo-absorbance after the reference scan", prep.get("units", {}).get("reading") == "OD",
            prep.get("units"))
    rc3, bad = c.run("import-prepare", dict(ACTOR, scan_view={"max_scans": 1}))
    c.check("a scan view of one scan is invalid (exit 5)", rc3 == 5, bad)
    c.save("import-save", small, 1)
    rc, eprep = c.run("edit-prepare", dict(ACTOR, scan_view={"max_scans": 100000, "max_points": 100000}))
    et = (eprep.get("triples") or [{}])[0]
    ev = et.get("scan_view", {})
    c.check("edit: every scan, marked as the edit includes it", rc == 0 and len(ev.get("scans", [])) == et.get("scans") and
            [s["index"] for s in ev.get("scans", []) if not s["included"]] == et.get("excluded_scans"),
            et.get("excluded_scans"))
    stored = {s["index"]: s["values"] for s in v.get("scans", [])}
    # The .auc file keeps readings to about 1e-5 of their range
    c.check("edit: the readings are the ones the import stored", len(stored) == 5 and all(
        abs(a - b) < 1e-3 for s in ev.get("scans", []) if s["index"] in stored
        for a, b in zip(stored[s["index"]], s["values"])))
    return c.report()


def limits_and_scans(args):
    c = Case(args, "a person's data range and excluded scans")
    c.check("import completes", import_default(c))
    rc, plain = c.run("edit-prepare", ACTOR)
    p = (plain.get("triples") or [{}])[0]
    c.check("the proposal has no changed field", p.get("changed") == [] and p.get("automatic_meniscus"), p.get("changed"))
    name, reason = p.get("triple"), 'Bubble near the "base"'
    chosen = {"data_left": round(p["data_left"] + 0.05, 4), "data_right": round(p["data_right"] - 0.1, 4),
              "excluded_scans": [0, 3], "reason": reason}
    dec = {"triples": {name: chosen}}
    rc, prep = c.run("edit-prepare", dict(ACTOR, **dec))
    c.check("prepare completes", rc == 0, prep.get("message"))
    t = (prep.get("triples") or [{}])[0]
    c.check("the range is the person's, at data points", abs(t.get("data_left", 0) - chosen["data_left"]) < 0.002 and
            abs(t.get("data_right", 0) - chosen["data_right"]) < 0.002, [t.get("data_left"), t.get("data_right")])
    c.check("the plateau is 0.1 cm inside the end", abs(t.get("data_right", 0) - t.get("plateau", 0) - 0.1) < 1e-5, t.get("plateau"))
    c.check("the meniscus is still the automatic one", t.get("automatic_meniscus") and t.get("meniscus") == p["meniscus"])
    c.check("the listed scans replace the profile's", t.get("excluded_scans") == [0, 3], t.get("excluded_scans"))
    c.check("the changed fields are named", t.get("changed") == ["data_left", "data_right", "excluded_scans"], t.get("changed"))
    c.check("the version differs from the plain proposal's", prep.get("version") != plain.get("version"))
    rc, other = c.save("edit-save", prep, 7, {"triples": {name: dict(chosen, excluded_scans=[0, 4])}})
    c.check("a save with other scans than reviewed is a conflict (exit 3)", rc == 3, other.get("message"))
    rc, saved = c.save("edit-save", prep, 8, dec)
    c.check("save completes", rc == 0, saved.get("message"))
    edit = [e["edit_id"] for e in saved.get("edits", []) if e["triple"] == name] or [0]
    xml = c.one("SELECT CONVERT(data USING utf8) FROM editedData WHERE editedDataID = %d" % edit[0]) or ""
    c.check("the edit file holds the range and the excluded scans", 'data_range left="%.8f" right="%.8f"' %
            (t.get("data_left", 0), t.get("data_right", 0)) in xml and '<exclude scan="0"/>' in xml and
            '<exclude scan="3"/>' in xml and xml.count("<exclude ") == 2, xml[-900:])
    raw = c.sql("SELECT editRI FROM autoflowStatus WHERE autoflowID = 501")
    st = c.one("SELECT JSON_VALID(editRI) FROM autoflowStatus WHERE autoflowID = 501")
    c.check("the edit status is valid JSON", st == "1", raw)
    note = c.one("SELECT editRI LIKE '%manual, Comment: data range %; 2 scans excluded; Bubble near the %' "
                 "FROM autoflowStatus WHERE autoflowID = 501")
    c.check("the edit status names the change and the reason", note == "1", raw)
    return c.report()


def limits_refused(args):
    c = Case(args, "a data range or scan list that cannot be used")
    c.check("import completes", import_default(c))
    rc, plain = c.run("edit-prepare", ACTOR)
    p = (plain.get("triples") or [{}])[0]
    for field, value in (("data_left", p["meniscus"]), ("data_right", round(p["meniscus"] + 0.2, 4)), ("data_right", 7.9),
                         ("excluded_scans", [p["scans"]]), ("excluded_scans", list(range(p["scans"])))):
        rc, r = c.run("edit-prepare", dict(ACTOR, triples={p["triple"]: {field: value, "reason": "Trial"}}))
        c.check("%s %s is invalid (exit 5) and names the field" % (field, str(value)[:20]),
                rc == 5 and r.get("data", r).get("field") == field, r)
    nothing_saved(c, "EDIT_DATA")
    return c.report()


def at_analysis(c):
    """Imports and edits the run, then puts its two requests where the daemon has a 2DSA job of each running."""
    c.check("import completes", import_default(c))
    rc, prep = c.run("edit-prepare", ACTOR)
    rc, saved = c.save("edit-save", prep, 2)
    c.check("edit completes", rc == 0, saved.get("message"))
    c.sql("UPDATE autoflowAnalysis SET status = 'RUNNING', currentGfacID = CONCAT('10', requestID), "
          "statusJson = JSON_SET(JSON_REMOVE(statusJson, '$.to_process[0]'), '$.submitted', '2DSA')")


def to_history(c, request, status):
    """What the submission daemon does with a request that ended."""
    c.sql("UPDATE autoflowAnalysis SET status = '%s', statusJson = JSON_REMOVE(statusJson, '$.submitted') WHERE requestID = %d; "
          "INSERT INTO autoflowAnalysisHistory (requestID, tripleName, clusterDefault, filename, aprofileGUID, invID, statusJson, "
          "status, statusMsg, autoflowID) SELECT requestID, tripleName, clusterDefault, filename, aprofileGUID, invID, statusJson, "
          "status, statusMsg, autoflowID FROM autoflowAnalysis WHERE requestID = %d; "
          "DELETE FROM autoflowAnalysis WHERE requestID = %d" % (status, request, request, request))


def cancel_and_continue(args):
    c = Case(args, "one triple canceled with a reason, then the run continued without it")
    at_analysis(c)

    def cancel(request, n, comment="Leaking; see \"notes\"", **extra):
        return c.run("analysis-cancel", dict(ACTOR, operation_id=OP % n, request_id=request, comment=comment, **extra))

    def complete(n, **extra):
        return c.run("analysis-complete", dict(ACTOR, operation_id=OP % n, analysis_ids="1,2", **extra))

    rc, r = cancel(99, 11)
    c.check("a request of another run is refused (exit 4)", rc == 4, r)
    c.sql("UPDATE autoflowAnalysis SET status = 'COMPLETE' WHERE requestID = 2")
    rc, r = cancel(2, 12)
    c.check("a stage that just finished is busy (exit 2)", rc == 2 and r.get("reason") == "stage_ending", r)
    c.sql("UPDATE autoflowAnalysis SET status = 'RUNNING' WHERE requestID = 2")
    rc, r = cancel(2, 13)
    c.check("the running triple is canceled", rc == 0 and r.get("stage") == "2DSA", r)
    c.check("only its request is marked, keeping the job for the daemon to stop",
            c.sql("SELECT requestID, status, currentGfacID FROM autoflowAnalysis ORDER BY requestID") ==
            [["1", "RUNNING", "101"], ["2", "CANCELED", "102"]])
    record = c.one("SELECT JSON_UNQUOTE(JSON_EXTRACT(analysisCancel, '$.\"2.B.280\"')) FROM autoflowStatus WHERE autoflowID = 501") or ""
    c.check("the status record names the person and the reason as the desktop does",
            record.startswith("CANCELED, by ") and '; COMMENT, Leaking, see "notes"; 20' in record and record.count(";") == 2, record)
    rc, again = cancel(2, 13)
    c.check("the same operation returns its receipt", rc == 0 and again == r, again)
    rc, r = cancel(2, 14)
    c.check("canceling it again is a conflict (exit 3)", rc == 3 and r.get("reason") == "ended", r)
    rc, r = complete(15, without=[2], comment="Reported without B")
    c.check("the run waits while the other triple runs (exit 4)", rc == 4 and r.get("reason") == "in_progress", r)
    to_history(c, 1, "FINISHED")
    to_history(c, 2, "CANCELED")
    rc, r = complete(16)
    c.check("the run does not go on by itself (exit 4)", rc == 4 and r.get("reason") == "request_failed", r)
    rc, r = complete(17, without=[1, 2], comment="x")
    c.check("a finished triple cannot be left out (exit 4)", rc == 4 and r.get("reason") == "not_ended", r)
    c.check("the run is still at ANALYSIS", c.one("SELECT status FROM autoflow WHERE ID = 501") == "ANALYSIS")
    rc, r = complete(18, without=[2], comment="Reported without B")
    c.check("a person continues without it", rc == 0 and r.get("without") == ["2.B.280"], r)
    c.check("the run is at REPORT", c.one("SELECT status FROM autoflow WHERE ID = 501") == "REPORT")
    keys = c.sql("SELECT JSON_KEYS(analysisCancel, '$[0]'), JSON_KEYS(analysisCancel, '$[1]'), JSON_LENGTH(analysisCancel) "
                 "FROM autoflowStatus WHERE autoflowID = 501")
    c.check("both decisions are on record", keys == [['["2.B.280"]', '["2.B.280 (run continued without)"]', "2"]], keys)
    rc, again = complete(18, without=[2], comment="Reported without B")
    c.check("the same operation returns its receipt", rc == 0 and again == r, again)
    rc, r = cancel(1, 19)
    c.check("nothing is canceled after ANALYSIS (exit 3)", rc == 3 and r.get("reason") == "not_at_analysis", r)
    return c.report()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sql", required=True)
    ap.add_argument("--load", required=True)
    ap.add_argument("--helper", required=True)
    ap.add_argument("--only")
    ap.add_argument("--combined", action="store_true")
    ap.add_argument("--mwl", action="store_true")
    ap.add_argument("--load-imported")
    ap.add_argument("db")
    a = ap.parse_args()
    cases = [combined_adjusted, combined_repeated, combined_recovery] if a.combined else \
        [mwl_import, mwl_edit] if a.mwl else [adjusted, limits_and_scans, limits_refused, cancel_and_continue, corrupt, stale, repeated, recovery, invalid, scan_view]
    out = [f(a) for f in cases if not a.only or f.__name__ == a.only]
    json.dump(out, sys.stdout, indent=1)
    sys.stdout.write("\n")
    for r in out:
        sys.stderr.write("%s %s\n" % ("PASS" if r["ok"] else "FAIL", r["case"]))
        for ch in r["checks"]:
            if not ch["ok"]:
                sys.stderr.write("   failed: %s: %s\n" % (ch["check"], json.dumps(ch["detail"])[:400]))
    return 0 if all(r["ok"] for r in out) else 1


if __name__ == "__main__":
    sys.exit(main())
