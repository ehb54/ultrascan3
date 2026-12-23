# us_optima_connector

The headless service between the LIMS Optima plugin and the Optima instruments of one LIMS instance. It holds the
instrument PostgreSQL and TLS sessions, claims Optima operations (submit, stop, skip) from the instance database,
records observations, and writes the live feed. It does not publish handoffs: the plugin's handoff worker does that
and runs `us_optima_export --handoff` for the conversion.

Build with `-DUS3_BUILD_OPTIMA_CONNECTOR=ON`. Submission needs `utils/us_optima_submit.h`; without it submissions are
refused and the build says so.

```
us_optima_connector --config /etc/us-optima-connector/uslims3_NAME.json [--check-config] [--once]
```

Exit status 78 means the configuration or a secret file was refused; the unit does not restart into it.

## Configuration

The format of the plugin's `deploy/connector/instance.json.example` (copied here as `instance.json.example`).

| Key | Meaning |
|---|---|
| `instance` | Instance database name |
| `lims.host`, `port`, `database`, `user` | MariaDB login of the connector (`database` defaults to `instance`) |
| `lims.secret_file` | Two lines: the login password, then the service person's password |
| `service_guid` | The service person registered in `optimaServiceAccount` |
| `plugin_state_root` | The plugin host's state root; the gate reads `<root>/<instance>/` |
| `instruments[].instrument_id` | `instrument.instrumentID` |
| `instruments[].tls.client_cert`, `client_key`, `server_ca` | Client identity and the trust anchor of the instrument's TLS service |

The Optima PostgreSQL password is held in the LIMS instrument record (`instrument.optimaDBpassw`), as for the desktop.
The connector reads it with the record through `optima_instrument_record` at start and again before each new Optima
connection, so a password changed in the instrument configuration is used without editing files. A
`postgres_secret_file` key is refused.

Optional keys:

| Key | Default |
|---|---|
| `instruments[].name` | `instrument.name` |
| `instruments[].optima_db.host`, `port`, `database`, `user` | `optimaHost`, `optimaPort`, `optimaDBname`, `optimaDBusername` of the instrument record |
| `instruments[].tls.host`, `port` | `optimaHost`, `optimaPortMsg` |
| `instruments[].tls.peer_name` | The TLS host; the name the instrument's certificate must carry |
| `license_public_keys` | Extra Ed25519 keys (base64url) besides `LIMS_PLUGIN_TEST_PUBLIC_KEY` |
| `state_dir` | `$STATE_DIRECTORY`, else `/var/lib/us-optima-connector/<instance>` |
| `feed_dir` | `<state_dir>/feed` |
| `status_file` | `<state_dir>/status.json` |
| `timing` | `tick_ms` 1000, `lease_seconds` 30, `fresh_seconds` 10, `max_queue_seconds` 15, `observe_seconds` 60, `heartbeat_stale_seconds` 15, `observation_record_seconds` 5, `scan_read_seconds` 10, `recover_seconds` 30, `queue_seconds` 1, `write_timeout_ms` 5000, `connect_timeout_ms` 3000, `reconnect_seconds` 10 |

A configuration that holds `password`, `service_password`, `service_credential` or `secret` values is refused. A
secret file (the LIMS secret, the client key) must be a regular file that other users cannot
read or write and the group cannot write. The configuration itself must not be writable by other users.

The LIMS connection uses US_DB2, whose TLS trust anchor is `<UltraScan>/etc/mysql/ca-cert.pem`.

## Operation

- Before claiming or dispatching, the plugin gate checks that `optima` is installed (`deployment.json`), enabled
  (`enabled.json`) and covered by a valid license key for the instance ID (`instance-id`, `license.key`, Ed25519).
  When it is not, the operation is ended FAILED with the reason in its evidence.
- Each claim carries a lease that is renewed while the work runs. On start and every `recover_seconds` the connector
  calls `optima_operation_recover`: an expired PENDING lease is freed, an expired DISPATCHED one becomes UNCERTAIN.
  A dispatched operation is never sent again.
- Submit (SUBMISSION.md): the reviewed input's SHA-256 is checked and its `marker` (`lims:` and 32 hex digits) read;
  the operation is marked DISPATCHED; then, in one PostgreSQL transaction under `pg_advisory_xact_lock` on the
  marker, experiments whose `Comments` end with ` [<marker>]` are searched. None: the rows are inserted, the marker
  is appended to `Comments` and the transaction commits (CREATED). One: that experiment is used, nothing is written
  (FOUND). Several: UNCERTAIN for a person to decide (AMBIGUOUS). A refused insert rolls back (REJECTED, FAILED).
  A lost answer (UNKNOWN) is followed by a search under the lock: FOUND is adopted, NOT_FOUND allows one more
  attempt, anything else ends UNCERTAIN. The experiment is never chosen by Name or by the highest ExperimentId.
  If `Comments` has a length limit, the desktop text is shortened so the marker stays whole and last; the desktop
  viewer shows the comment followed by the bracketed marker. The Optima login needs UPDATE on
  `ExperimentDefinition` (the `AUC_Users` grant) for the marker.
- Stop (`9\n`) and skip (`6\n`): refused unless the intent is fresh, the TLS session is verified and the run is
  observed; marked DISPATCHED with the observed run and stage before the single write; the delivery is recorded as
  DELIVERED, NOT_DELIVERED or UNCERTAIN; the effect is observed for `observe_seconds` and recorded as APPLIED,
  NOT_APPLIED or INDETERMINATE (COMMANDS.md).
- Run binding: the only native run of a submitted experiment is bound selected. Every other run (several at once,
  or later runs after the selected one) is bound with select 0 and not followed. The connector never chooses
  between runs and never deletes records.
- SIGTERM finishes the current step, leaves observed commands UNCERTAIN for the next start, and exits. Leases are
  released only where the procedures allow it (PENDING); a dispatched operation keeps its lease until recovery.

## Health

| Where | What |
|---|---|
| `optimaObservation`, instrument row (`nativeRunID` 0), channels `db` and `tls` | Independent health of the PostgreSQL session and the verified TLS status stream, every `observation_record_seconds` or on a change |
| `optimaObservation`, run rows (`nativeRunID` = run) | The bound run's status, scan rows and completion |
| `status_file` | Per instrument: `lims`, `plugin`, `db`, `tls` channels, last operation and result, open commands |
| Journal | Start, refusals, recoveries and each submitted experiment ID |

## Observation snapshot

Instrument rows (`nativeRunID` 0):

```
db:  {"run_id": 77 | null, "run_status": 2 | null, "experiment_id": 41, "experiment_name": "...", "observed_at": "..."}
tls: {"stage": 2, "stages": 3, "elapsed": 120, "instrument_s": 120, "omega2t": 1.2e10, "rpm": 45000,
      "temperature_c": 20.0, "vacuum_um": 0, "running_scan": 4, "total_scans": 9, "received_at": "..."}
```

`run_id` is the instrument's newest run whatever its status, so a stopped run shows `run_status` 0. `stage` and
`stages` are integers (the `{stage, stages}` form MysqliObserver accepts). On failure the row keeps its last
snapshot and carries `degradedReason`.

Run rows (`nativeRunID` = the bound run) add to the `db` snapshot `scan_rows`, `autoflow_id` and
`completion: {"ended": true, "state": "complete" | "aborted", "final_read": true}`. A run `tls` row is written while
the run is the instrument's current run.

## Live feed files

Under `feed_dir`, as LIVE-CONTRACT.md "Feed files":

```
<autoflowID>/head.json                                  the head; contract "optima-live-feed", version, epoch, generated_at
<autoflowID>/<epoch>/system.jsonl                       status points, one per line
<autoflowID>/<epoch>/scans/<RI|IP|FI|WI>/<c.ch.w>.jsonl scan records, seq = line number
<autoflowID>/<epoch>/radius/<RI|IP|FI|WI>/<c.ch.w>.json {"triple", "radius"}
```

The head carries `run.instrument_id`, `heartbeat.received_at`, a per-triple `extent` and
`completion {ended, run_status, state, final_read}`. Counts and heartbeat readings (`expected_cellchannels`,
`expected_triples`, `running_scan`, `total_scans`, `omega2t`, `rpm`, ...) are JSON numbers; a reading the instrument
did not send, `stage`/`stages` before the first status message, and `elapsed_s` before the run started are null.
The head is replaced atomically after each new status point, scan read or record interval. A new epoch starts on a
new run, a connector restart or a changed grid; writing the head removes earlier epochs. Directories are 0750 and
files 0640; the group must be the web server's for the plugin's `FeedReader`, and the plugin's `<stateDir>/live.json`
names `feed_dir`.

## Procedures

The connector calls, as the plugin's service account: `optima_operation_queue`, `optima_operation_claim`,
`optima_operation_lease`, `optima_operation_recover`, `optima_operation_get`, `optima_reviewed_input_get`,
`optima_operation_dispatch`, `optima_command_current`, `optima_command_outcome`, `optima_command_audit`,
`optima_operation_finish`, `optima_run_create`, `optima_run_bind`, `optima_run_bindings` and
`optima_observation_record` (us3_optima_procs.sql). A submission whose lease lapsed after dispatch is taken back
(DISPATCHED under a new generation) and resumes at the marker search. `optima_run_create` receives the protocol
details with `marker` and `instrument_id` added, so every detail is checked against the reviewed input.

The reviewed input is contract 1 of SUBMISSION.md. The connector reads `marker`, `protocol_xml`, `rotor_holes`,
`optical_profiles` (taken from the protocol when empty), `us_mode`, `abde` and `velocity_mwl`; `optima_run_create`
uses `gmp_run`.
