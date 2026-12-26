#!/usr/bin/env python3
"""Fixtures of US_GmpAnalysisProgress: a run's analysis rows and the expected progress.

  capture NAME AUTOFLOW_ID -- MYSQL_COMMAND...
      Reads run AUTOFLOW_ID and its requests with MYSQL_COMMAND (a mysql client already
      pointed at the database, such as "docker exec -i DB mysql -uroot -pPW uslims") and
      writes fixtures/analysis/NAME.json with its snapshot.  Add "expect" by hand.

  derive SOURCE
      Writes the edge cases derived from the captured fixture SOURCE (a run whose
      requests are still live), each with its "expect".
"""
import copy
import json
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent / "fixtures" / "analysis"
REQUEST = ("requestID", "autoflowID", "tripleName", "status", "statusMsg", "nextWaitStatus",
           "statusJson", "currentGfacID", "updateTime")
KEYS = ("request_id", "autoflow_id", "triple", "status", "status_msg", "next_wait_status",
        "status_json", "gfac_id", "update_time")


def query(mysql, sql):
    out = subprocess.run(mysql + ["-N", "-B", "-r", "-e", sql], check=True, capture_output=True, text=True).stdout
    return [json.loads(line) for line in out.splitlines() if line.strip()]


def as_json(columns):
    return "JSON_OBJECT(" + ", ".join(f"'{c}', {c}" for c in columns) + ")"


def capture(name, autoflow_id, mysql):
    run_cols = ("ID", "status", "failedID", "analysisIDs", "gmpRun", "devRecord", "expType",
                "dataSource", "opticsFailedType")
    run = query(mysql, f"SELECT {as_json(run_cols)} FROM autoflow WHERE ID = {int(autoflow_id)}")[0]
    ids = ",".join(str(int(i)) for i in (run["analysisIDs"] or "").split(",") if i.strip())

    def requests(table):
        if not ids:
            return []
        rows = query(mysql, f"SELECT {as_json(REQUEST)} FROM {table} WHERE requestID IN ({ids})")
        return [{k: ("" if r[c] is None else r[c]) for k, c in zip(KEYS, REQUEST)} for r in rows]

    fitmen = {}
    if ids:
        for r in query(mysql, "SELECT " + as_json(("requestID", "analysisFitmen")) +
                       f" FROM autoflowAnalysisStages WHERE requestID IN ({ids})"):
            fitmen[str(r["requestID"])] = r["analysisFitmen"] or ""
    text = lambda v: "" if v is None else str(v)
    snapshot = {
        "autoflow_id": run["ID"], "status": text(run["status"]), "failed_id": text(run["failedID"]),
        "analysis_ids": text(run["analysisIDs"]), "gmp_run": text(run["gmpRun"]),
        "dev_record": text(run["devRecord"]), "exp_type": text(run["expType"]),
        "data_source": text(run["dataSource"]), "optics_failed_type": text(run["opticsFailedType"]),
        "live": requests("autoflowAnalysis"), "history": requests("autoflowAnalysisHistory"),
        "fitmen": fitmen,
    }
    write(name, {"source": f"captured from run {autoflow_id}", "snapshot": snapshot})


def write(name, fixture):
    HERE.mkdir(parents=True, exist_ok=True)
    (HERE / f"{name}.json").write_text(json.dumps(fixture, indent=1, sort_keys=True) + "\n")


def finished(row):
    """The row as gridctl moves it to history after its last stage."""
    row = copy.deepcopy(row)
    status = json.loads(row["status_json"])
    status["processed"] = status.get("processed", []) + [
        {stage: {"status": "complete"}} for stage in [status.get("submitted")] + status.get("to_process", []) if stage]
    status["to_process"] = []
    status.pop("submitted", None)
    row.update(status="FINISHED", status_msg="Final stage completed", gfac_id="",
               status_json=json.dumps(status, separators=(",", ":")))
    return row


def derive(source):
    base = json.loads((HERE / f"{source}.json").read_text())["snapshot"]
    live = base["live"]
    assert len(live) >= 2 and not base["history"], "derive needs a run with at least two live requests"
    first, second = live[0]["request_id"], live[1]["request_id"]
    note = f"derived from {source}"

    def case(name, change, expect):
        s = copy.deepcopy(base)
        change(s)
        write(name, {"source": note, "snapshot": s, "expect": expect})

    def all_history(s):
        s["history"], s["live"] = [finished(r) for r in s["live"]], []

    states = lambda v: {str(r["request_id"]): v for r in live}
    complete = {"complete": True, "desktop_complete": True, "blockers": [], "states": states("complete")}
    case("all-finished", all_history, complete)
    case("already-failed", lambda s: (all_history(s), s.update(failed_id="17")),
         {**complete, "complete": False, "blockers": ["failed"]})
    case("failed-id-zero", lambda s: (all_history(s), s.update(failed_id="0")), complete)
    case("not-at-analysis", lambda s: (all_history(s), s.update(status="LIVE_UPDATE")),
         {**complete, "complete": False, "blockers": ["not_at_analysis"]})
    case("unsupported-mwl", lambda s: (all_history(s), s.update(exp_type="VELOCITY-MWL")),
         {**complete, "complete": False, "blockers": ["unsupported"]})
    case("empty-requests", lambda s: (all_history(s), s.update(analysis_ids="")),
         {"complete": False, "desktop_complete": False, "blockers": ["no_requests"], "states": {}})
    case("malformed-requests", lambda s: (all_history(s), s.update(analysis_ids=f"{first},,{second}")),
         {"complete": False, "desktop_complete": False, "blockers": ["invalid_requests"], "states": {}})
    case("duplicate-requests", lambda s: (all_history(s), s.update(analysis_ids=f"{first},{first}")),
         {"complete": False, "desktop_complete": False, "blockers": ["invalid_requests"], "states": {}})

    def other_run(s):
        all_history(s)
        s["history"][0]["autoflow_id"] = s["autoflow_id"] + 1000
    case("history-of-other-run", other_run,
         {"complete": False, "desktop_complete": True, "blockers": ["other_run"],
          "states": {**states("complete"), str(first): "other_run"}})

    def missing(s):
        all_history(s)
        s["history"] = s["history"][1:]
    case("request-missing", missing,
         {"complete": False, "desktop_complete": False, "blockers": ["missing"],
          "states": {**states("complete"), str(first): "missing"}})

    def mid_move(s):
        s["history"] = [finished(r) for r in s["live"]]
        s["live"] = [finished(r) for r in s["live"]][:1]
    case("history-move-in-progress", mid_move,
         {"complete": False, "desktop_complete": False, "blockers": ["in_progress"],
          "states": {**states("complete"), str(first): "running"}})

    def ended_live(stage, status_text):
        def change(s):
            s["history"] = [finished(r) for r in s["live"][1:]]
            row = s["live"][0]
            status = json.loads(row["status_json"])
            status["processed"].append({stage: {"status": status_text, "statusMsg": "stage ended"}})
            status.pop("submitted", None)
            row["status_json"] = json.dumps(status, separators=(",", ":"))
            s["live"] = [row]
        return change

    def first_live(state, desktop):
        return {"complete": False, "desktop_complete": desktop, "blockers": ["in_progress"],
                "states": {**states("complete"), str(first): state}}
    case("stage-failed-still-live", ended_live("2DSA_FM", "failed"), first_live("failed", True))
    case("stage-failed-upper-case", ended_live("2DSA_FM", "FAILED"), first_live("failed", True))
    case("stage-failed-mixed-case-ignored", ended_live("2DSA_FM", "Failed"), first_live("running", False))
    case("fitmen-failed-ignored", ended_live("FITMEN", "failed"), first_live("running", False))
    case("fitmen-canceled-with-refinement", ended_live("FITMEN", "canceled"), first_live("canceled", True))

    def history_outcomes(s):
        all_history(s)
        s["history"][0]["status"] = "error"
        s["history"][1]["status"] = "CANCELED"
    case("history-error-and-canceled", history_outcomes,
         {**complete, "complete": False, "blockers": ["request_failed"],
          "states": {**states("complete"), str(first): "error", str(second): "canceled"}})

    def waiting_fit(s, stage, claim):
        for r in s["live"]:
            status = json.loads(r["status_json"])
            if status.get("submitted"):
                status["processed"].append({status["submitted"]: {"status": "complete"}})
            status["to_process"] = [x for x in status["to_process"] if x not in ("FITMEN", "FITMEN_AUTO")]
            status["submitted"] = stage
            r.update(status="WAIT", status_json=json.dumps(status, separators=(",", ":")), next_wait_status="")
        s["fitmen"] = {str(r["request_id"]): claim for r in s["live"]}
    case("waiting-manual-fit", lambda s: waiting_fit(s, "FITMEN", "unknown"),
         {"complete": False, "desktop_complete": False, "blockers": ["in_progress"], "states": states("waiting_fit"),
          "fit": {str(r["request_id"]): {"kind": "manual", "claim": "unknown"} for r in live}})
    case("waiting-automatic-fit-claimed", lambda s: waiting_fit(s, "FITMEN_AUTO", "STARTED"),
         {"complete": False, "desktop_complete": False, "blockers": ["in_progress"], "states": states("waiting_fit"),
          "fit": {str(r["request_id"]): {"kind": "automatic", "claim": "STARTED"} for r in live}})

    def fit_decided(stage):
        def change(s):
            waiting_fit(s, stage, "DONE")
            for r in s["live"]:
                r["next_wait_status"] = "COMPLETE"
        return change
    case("automatic-fit-decided-awaiting-daemon", fit_decided("FITMEN_AUTO"),
         {"complete": False, "desktop_complete": False, "blockers": ["in_progress"], "states": states("running")})
    case("manual-fit-ignores-next-wait", fit_decided("FITMEN"),
         {"complete": False, "desktop_complete": False, "blockers": ["in_progress"], "states": states("waiting_fit"),
          "fit": {str(r["request_id"]): {"kind": "manual", "claim": "DONE"} for r in live}})

    def unreadable(s):
        all_history(s)
        s["history"][0]["status_json"] = "{not json"
    case("unreadable-status", unreadable,
         {"complete": False, "desktop_complete": False, "blockers": ["invalid_status"],
          "states": {**states("complete"), str(first): "invalid"}})


if __name__ == "__main__":
    if len(sys.argv) > 4 and sys.argv[1] == "capture" and sys.argv[4] == "--":
        capture(sys.argv[2], sys.argv[3], sys.argv[5:])
    elif len(sys.argv) == 3 and sys.argv[1] == "derive":
        derive(sys.argv[2])
    else:
        sys.exit(__doc__)
