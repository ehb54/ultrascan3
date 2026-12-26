#!/usr/bin/env python3
"""Compares what two clients stored for the same GMP run, import through analysis request: the desktop on one
database copy and us_gmp_autoflow on another, both seeded by seed-autoflow-fixture.py.

  compare-autoflow-runs.py --client "mariadb -uroot -pPW" DESKTOP_DB NATIVE_DB AUTOFLOW_ID > comparison.json

Normalization: row IDs, GUIDs, timestamps, row-version columns and the edit label's save time differ by
construction and are replaced by the rows they refer to; the .auc GUID and its CRC are masked; the run status
JSON's comment fields are compared as given; each edit's data set report is compared with its data directory and
edit label masked. Everything else must be equal. Exit 0 when nothing differs.
"""
import argparse
import hashlib
import json
import re
import shlex
import subprocess
import sys
import xml.etree.ElementTree as ET

ROW_COLUMNS = {"rowVersion", "rowUpdatedAt", "rowUpdatedBy", "rowUpdatedVia"}
GUID = re.compile(r"[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}")


class Db:
    def __init__(self, client, name):
        self.client, self.name = client, name

    def rows(self, sql):
        out = subprocess.run(shlex.split(self.client) + [self.name, "-B", "-e", sql], capture_output=True, text=True,
                             check=True).stdout.splitlines()
        if not out:
            return []
        head = out[0].split("\t")
        dec = lambda v: None if v == "NULL" else v.replace("\\n", "\n").replace("\\t", "\t").replace("\\\\", "\\")
        return [dict(zip(head, map(dec, line.split("\t")))) for line in out[1:]]

    def one(self, sql):
        r = self.rows(sql)
        return r[0] if r else {}


def strip(row, drop=()):
    return {k: v for k, v in row.items() if k not in ROW_COLUMNS and k not in drop}


def auc_digest(hexdata):
    data = bytearray.fromhex(hexdata)
    data[10:26] = b"\0" * 16  # after magic, version, type, cell and channel: the raw data GUID
    data[-4:] = b"\0" * 4     # the CRC, which covers the GUID
    return hashlib.sha256(bytes(data)).hexdigest()


def edit_values(xml):
    root = ET.fromstring(xml.split("?>", 1)[1].split("]>", 1)[-1] if "<!DOCTYPE" in xml else xml)
    out = {"type": root.get("type"), "runid": root.find("identification/runid").get("value")}
    run = root.find("run")
    out["run"] = dict(run.attrib)
    out["excludes"] = [e.get("scan") for e in run.findall("excludes/exclude")]
    for p in run.find("parameters"):
        out[p.tag] = dict(p.attrib)
    return out


def snapshot(db, af):
    s = {}
    run = db.one("SELECT * FROM autoflow WHERE ID = %d" % af)
    s["autoflow"] = strip(run, {"intensityID", "analysisIDs", "rowVersion"})
    s["autoflow"]["intensity"] = db.one("SELECT intensityRI FROM autoflowIntensity WHERE ID = %s" % run["intensityID"])
    st = db.one("SELECT importRI, importIP, editRI, editIP FROM autoflowStatus WHERE ID = %s" % run["statusID"])
    s["status"] = {k: (json.loads(v) if v else v) for k, v in st.items()}
    s["stages"] = strip(db.one("SELECT * FROM autoflowStages WHERE autoflowID = %d" % af))
    # One experiment per run ID: a combined run's filename names its interference and intensity run IDs
    s["experiments"], by_raw = {}, {}
    for run_id in (run["filename"] or "").split(","):
        exp = db.one("SELECT * FROM experiment WHERE runID = '%s'" % run_id)
        if not exp:
            raise SystemExit("no experiment %s in %s" % (run_id, db.name))
        eid = exp["experimentID"]
        x = {"experiment": strip(exp, {"experimentID", "experimentGUID", "dateUpdated"})}
        x["experiment"]["persons"] = [r["personID"] for r in db.rows("SELECT personID FROM experimentPerson WHERE experimentID = %s" % eid)]
        x["speedsteps"] = [strip(r, {"speedstepID", "experimentID"}) for r in db.rows("SELECT * FROM speedstep WHERE experimentID = %s ORDER BY speedstepID" % eid)]
        x["timestate"] = db.rows("SELECT filename, definitions, SHA2(data, 256) AS data_sha256 FROM timestate WHERE experimentID = %s" % eid)
        raws = db.rows("SELECT rawDataID, rawDataGUID, label, filename, comment, experimentID, solutionID, channelID, "
                       "HEX(data) AS hex FROM rawData WHERE experimentID = %s ORDER BY filename" % eid)
        x["rawData"] = {}
        for r in raws:
            by_raw[r["rawDataID"]] = r
            x["rawData"][r["filename"]] = {"label": r["label"], "comment": r["comment"], "channelID": r["channelID"],
                                           "solution": db.one("SELECT description FROM solution WHERE solutionID = %s" % r["solutionID"]).get("description"),
                                           "data_sha256_guid_masked": auc_digest(r["hex"]), "bytes": len(r["hex"]) // 2}
        if not raws:
            raise SystemExit("no raw data for %s in %s" % (run_id, db.name))
        x["cells"] = [strip(r, {"cellID", "cellGUID", "experimentID", "dateUpdated"}) for r in db.rows("SELECT * FROM cell WHERE experimentID = %s ORDER BY cellID" % eid)]
        x["solutionChannel"] = [strip(r, {"experimentSolutionChannelID", "experimentID"}) for r in db.rows("SELECT * FROM experimentSolutionChannel WHERE experimentID = %s" % eid)]
        s["experiments"][run_id] = x

    edits = db.rows("SELECT editedDataID, rawDataID, editGUID, label, filename, comment, CONVERT(data USING utf8) AS xml "
                    "FROM editedData WHERE rawDataID IN (%s) ORDER BY filename" % (",".join(by_raw) or "0"))
    s["edits"], links, counts = {}, {}, {}
    for e in edits:
        raw = by_raw[e["rawDataID"]]
        v = edit_values(e["xml"])
        triple = "%s.%s.%s" % (v["run"]["cell"], v["run"]["channel"], v["run"]["wavelength"])
        ids = dict(re.findall(r'<(editGUID|rawDataGUID) value="([^"]+)"', e["xml"]))
        s["edits"][triple] = {
            "values": v, "label": e["label"], "comment": e["comment"], "raw_file": raw["filename"],
            "filename_pattern": re.sub(r"\.\d{11,}\.", ".<yyMMddhhmm+index>.", e["filename"]),
            "xml_editGUID_is_row_GUID": ids.get("editGUID") == e["editGUID"],
            "xml_rawDataGUID_is_raw_GUID": ids.get("rawDataGUID") == raw["rawDataGUID"],
        }
        links[triple if ".IP." not in raw["filename"] else triple.rsplit(".", 1)[0] + ".Interference"] = e["editedDataID"]
        counts[triple] = counts.get(triple, 0) + 1
        docs = db.rows("SELECT r.runID, r.title, t.triple, t.dataDescription, d.label, d.filename, d.analysis, "
                       "d.subAnalysis, d.documentType, CONVERT(d.contents USING latin1) AS html FROM reportDocument d "
                       "JOIN documentLink l USING(reportDocumentID) JOIN reportTriple t USING(reportTripleID) "
                       "JOIN report r USING(reportID) WHERE d.editedDataID = %s AND d.filename LIKE 'dsinfo.%%'"
                       % e["editedDataID"])
        for d in docs:
            html = re.sub(r"(Data Directory:</td><td>)[^<]*", r"\1<dir>", d.pop("html") or "")
            d["contents_sha256_dir_and_label_masked"] = hashlib.sha256(
                re.sub(r"(Edited Dataset )\d+", r"\1<label>", html).encode("latin1")).hexdigest()
        s["edits"][triple]["dataset_reports"] = docs

    reqs = db.rows("SELECT * FROM autoflowAnalysis WHERE autoflowID = %d ORDER BY tripleName" % af)
    ids = sorted(int(x) for x in (run["analysisIDs"] or "").split(",") if x)
    s["requests"] = {}
    for r in reqs:
        stages = db.rows("SELECT analysisFitmen FROM autoflowAnalysisStages WHERE requestID = %s" % r["requestID"])
        s["requests"][r["tripleName"]] = {
            "row": strip(r, {"requestID", "createTime", "updateTime", "stageSubmitTime", "autoflowID"}),
            "statusJson": json.loads(r["statusJson"]) if r["statusJson"] else None,
            "stages": [x["analysisFitmen"] for x in stages],
            "one_edit_for_triple": r["tripleName"] in links,
        }
    s["request_ids_are_analysisIDs"] = sorted(int(r["requestID"]) for r in reqs) == ids
    s["requests_per_triple"] = {t: sum(1 for r in reqs if r["tripleName"] == t) for t in {r["tripleName"] for r in reqs}}
    s["edits_per_triple"] = counts
    return s


def diff(a, b, path=""):
    if isinstance(a, dict) and isinstance(b, dict):
        out = []
        for k in sorted(set(a) | set(b)):
            out += diff(a.get(k, "<missing>"), b.get(k, "<missing>"), path + "/" + str(k))
        return out
    if isinstance(a, list) and isinstance(b, list) and len(a) == len(b):
        out = []
        for i, (x, y) in enumerate(zip(a, b)):
            out += diff(x, y, "%s[%d]" % (path, i))
        return out
    return [] if a == b else [{"path": path, "desktop": a, "native": b}]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--client", required=True)
    ap.add_argument("desktop")
    ap.add_argument("native")
    ap.add_argument("autoflow", type=int)
    a = ap.parse_args()
    d = snapshot(Db(a.client, a.desktop), a.autoflow)
    n = snapshot(Db(a.client, a.native), a.autoflow)
    differences = diff(d, n)
    json.dump({"differences": differences, "desktop": d, "native": n}, sys.stdout, indent=1, sort_keys=True)
    sys.stdout.write("\n")
    return 1 if differences else 0


if __name__ == "__main__":
    sys.exit(main())
