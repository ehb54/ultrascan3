# us_gmp_autoflow

`us_gmp_autoflow` prepares and saves the import and edit stages of a GMP run without a display, for a caller that
runs it as a separate process (the LIMS). It reads and writes the same records as the desktop (`us_comproject`
with `us_convert` and `us_edit`), using the same calculation code, so a run saved by either one can continue in
the other.

## Commands

```
us_gmp_autoflow import-prepare --host HOST[:PORT] --database DB --user LOGIN \
                               --investigator-guid SERVICE_GUID --work-dir DIR < request.json
us_gmp_autoflow import-save    (same options) < request.json
us_gmp_autoflow edit-prepare   (same options) < request.json
us_gmp_autoflow edit-save      (same options) < request.json
us_gmp_autoflow analysis-status (same options) < request.json
us_gmp_autoflow analysis-fit (same options) < request.json
us_gmp_autoflow analysis-cancel (same options) < request.json
us_gmp_autoflow analysis-complete (same options) < request.json
us_gmp_autoflow --version
us_gmp_autoflow --self-test
```

Each command reads one JSON request (at most 64 KiB) on stdin and writes one JSON result on stdout. A prepare
writes nothing to the database; it returns the proposal and a `version`, a SHA-256 over the run and the inputs it
was computed from. A save repeats the computation, refuses if its version is not the one given, and writes
everything in one transaction.

`--version` prints one JSON object with the version, the interface and schema numbers and `commands`, the commands this
build accepts, so a caller can refuse a build that is too old for it.

| Command | Run status before | After a save |
|---|---|---|
| `import-prepare`, `import-save` | `EDITING`, data an `optima-artifact://` reference | `EDIT_DATA` |
| `edit-prepare`, `edit-save` | `EDIT_DATA` | `ANALYSIS`, with one analysis request per triple |
| `analysis-status` | any | (writes nothing) |
| `analysis-fit`, `analysis-cancel` | `ANALYSIS` | `ANALYSIS` |
| `analysis-complete` | `ANALYSIS`, every request finished | `REPORT` |

## Instance and credentials

`--host`, `--database` and `--user` name the database and its login. The login's password is read from
`US_DB_PASSWORD`. `--investigator-guid` is the LIMS service person the connection signs in as; that person's
password (or session token) is read from `US_INV_PASSWORD`. Neither password is accepted on the command line. The
connection uses TLS with the CA in `etc/mysql/ca-cert.pem` under the UltraScan installation, as the desktop does.

`--work-dir` is a directory the program may write. It holds the fetched artifact and the files written before the
database copy, and a private settings root (`US3_SETTINGS_ROOT`), so no user's settings are read or changed.

## Attribution

Every request names the person deciding: `actor_person_id` and `actor_guid`. The service login only connects. A
save checks, inside its transaction, that the actor is activated and enabled, that the GUID is theirs and that
they are the run's owner or operator or an administrator (`us3_run_authority`). Records name the actor
(`autoflowStatus` import and edit entries, `@US3_ACTING_ID` for row attribution), and the save's comment is
stored as the desktop stores the comment of its GMP form.

## Requests

Fields not listed are refused.

| Field | Commands | |
|---|---|---|
| `autoflow_id` | all | the run (positive integer) |
| `actor_person_id`, `actor_guid` | all | the deciding person |
| `operation_id` | saves, `analysis-complete` | a UUID the caller keeps for the operation |
| `analysis_ids` | `analysis-complete` | the run's request IDs as `analysis-status` reported them, such as `"1,2"` |
| `version` | saves | the `version` the prepare returned (64 hex) |
| `comment` | saves | required, at most 2000 characters |
| `reference_center` | import | the reference scan radius, 5.0 to 7.5 cm; 5.87 when absent |
| `drop_channels` | import | channels to leave out, such as `"2 / B"`; in a run with both optics, `"RI:2 / B"` or `"IP:2 / B"` leaves it out of one, a bare channel out of both |
| `drop_comment` | import | why they are left out |
| `scan_view` | prepares | `{"max_scans": 200, "max_points": 500}`: how many scans and radii of each triple to return for review, 2 to 100000 each; it does not change the `version` |
| `without` | `analysis-complete` | request IDs from `analysis_ids` that failed or were canceled and are left out; needs `comment` |
| `triples` | edit | `{"2.A.280": {"meniscus": 5.9, "data_left": 5.95, "data_right": 7.05, "excluded_scans": [0, 1], "reason": "..."}}`: what a person changes, at least one field, with its reason (see below); an interference triple is named by its wavelength, such as `"2.A.660"` |

A save must repeat the decisions of the prepare whose version it gives.

## Results

Every result has `result`, `reason` and `message`. The exit code follows `result`:

| Exit | `result` | Meaning |
|---|---|---|
| 0 | `completed` | done; a repeated save with the same `operation_id` returns the stored receipt |
| 2 | `busy` | the run is locked or being saved by another session; retry later |
| 3 | `conflict` | `changed`: the run or its inputs changed since the prepare; `already_saved`: another operation saved the stage |
| 4 | `not_eligible` | `status`, `unsupported`, `needs_desktop`, `artifact`, `no_analysis`, `unauthorized`, `no_run` |
| 5 | `invalid` | the request is malformed or a decision cannot be saved (`field` and `triple` say which) |
| 6 | `failed` | an error; nothing was saved |
| 7 | `outcome_unknown` | the connection was lost during the commit; repeat the same request to learn the outcome |

`import-prepare` returns `run_id`, `filename`, `data_type` (`RI` or `IP`), `artifact`, `triples` (file, scans, points, radius
range, solution, centerpiece, kept, scan view), `dropped_channels`, `scan_differences`, `reference` (centre, window, scans,
mean intensity, automatic), `run_temperature`, `rpms`, `speed_steps`, `time_state`, `units` and `version`.

`import-save` returns `experiment_id`, `experiment_guid`, `triples` (with raw data GUIDs), `reference`,
`intensity_id`, `timestate_id`, `status_id` and `status`.

`edit-prepare` returns `triples` (scans, excluded and included scans, meniscus, data range, plateau, baseline,
bottom, OD limit, whether the meniscus is automatic, scan view), `requests` (triple, `to_process` in method order, whether a
stages record is made) and `version`. Radii are in cm.

Each triple's `scan_view` holds the scans a review screen draws: `radius`, and per scan shown its `index`, `seconds`,
whether the edit `included` it, and its `values` at those radii. Scans and radii are evenly spaced within the
`scan_view` limits, first and last always included, and are given to 6 significant digits. Import shows the readings
as they will be stored (intensity as pseudo-absorbance, after the reference scan, so `units.reading` is `OD`), edit
as they were stored (the `.auc` file keeps them to about 1e-5 of their range);
interference readings are the raw fringes, before the air gap and fringe shifts are removed. Draw the proposed
reference range, meniscus, data range and plateau over them from the fields above.

A changed triple follows `us_edit`'s rules. A changed `meniscus` (5.0 to 7.5 cm) moves the start of the range to 0.03 cm
past it unless `data_left` is given. `data_left` and `data_right` take the nearest data point and must lie within the
data; the start must be past the meniscus, the end at least 0.4 cm past the meniscus, and the range at least 20 points
long. A changed end puts the plateau 0.1 cm inside it. `excluded_scans` lists every scan to leave out, counted from 0,
in place of the profile's exclusions (an empty list keeps all). The triple's `changed` names the fields a person gave.
The edit status marks such a triple `manual`, as the desktop's manual edit does, and its comment starts with the new
range and the number of scans excluded.

`edit-save` returns `edits` (triple, run ID, edit ID and GUID, file name, SHA-256 of the edit file), `requests`
(with request IDs and run IDs), `analysis_ids`, `status_id` and `status`. Each edit's data set report is stored as
the run's report document, as the desktop stores it.

`analysis-status` reads the run and its analysis requests in one consistent snapshot and returns `run_status`,
`analysis_ids`, `failed_id`, `supported` and `unsupported_reason`, `triples`, `complete`, `blockers` and `desktop_complete`. Each
triple has `request_id`, `triple`, `location` (`live`, `history` or `missing`), `state`, the request's `status`,
`status_msg`, `next_wait_status` and `update_time`, and its `stages` (`valid`, `to_process`, `processed` with
each stage's status, and `submitted`). `state` is one of:

| `state` | |
|---|---|
| `running` | the request is still in the analysis table, including one the daemon is moving to history |
| `waiting_fit` | it waits for a fit meniscus decision; `fit` gives `kind` (`manual` or `automatic`) and the stage `claim` |
| `failed`, `canceled` | a stage failed or was canceled; the request may still be in the analysis table (`location` says) |
| `complete`, `failed`, `canceled`, `error` | the request is in history with that outcome (`complete` for any other status) |
| `missing` | the request is in neither table |
| `other_run` | the request's row belongs to another run |
| `invalid` | its stage status cannot be read |

`complete` is true only when the run is a supported GMP run at `ANALYSIS`, is not marked failed, has a non-empty,
well-formed list of requests, and every request is only in history, for this run, with a readable stage status and no
failed, canceled or error outcome. Otherwise `blockers` lists why, each with
a `reason` (`unsupported`, `not_at_analysis`, `failed`, `no_requests`, `invalid_requests`, `missing`, `other_run`,
`invalid_status`, `in_progress`, `request_failed`), a `message` and, for one request, its `request_id`. `desktop_complete` is the
desktop's own rule: every request is in history, or still in the analysis table with a stage the desktop shows as
failed or canceled (`2DSA`, `2DSA_FM`, `2DSA_IT`, `2DSA_MC` or `PCSA` written as `FAILED`, `failed`, `CANCELED` or
`canceled`, or a canceled `FITMEN` when the triple has a `2DSA_IT` or `2DSA_MC` stage). It does not check the run a
request names.

`analysis-fit` applies the automatic fit meniscus of one triple, as the desktop's Analysis tab does for a profile
with automatic FITMEN. It takes `operation_id` and the `request_id` of a triple that `analysis-status` reports as
`waiting_fit` with `fit.kind` `automatic`. In one transaction it fits the models, writes the best meniscus (and bottom)
into every edit profile of the channel, removes the other fit models, records an audit line and releases the channel's
requests to the daemon. It returns the committed values as `us_gmp_fitmen` does.

The desktop cancels the channel's remaining jobs when there is no usable fit. This command instead writes nothing and
answers `not_eligible`, so a person decides: `no_fm_models`, `no_fit` (too few points or an irregular grid) or
`fit_refused` (the curve has no minimum, the minimum is outside the positions tested, or the value is past the data
range or its limits). Other reasons are `manual`, `claimed`, `failed`, `other_run`, `run_locked` and `unauthorized`.

`analysis-cancel` cancels the analysis of one triple, as the desktop's Analysis tab does. It takes `operation_id`,
`request_id` and `comment`, the reason. It marks the request `CANCELED`, which makes the submission daemon stop its job
and move the request to history, and records the triple, the person and the reason in the run's status record, where the
desktop's report and audit trail read them (a `;` in the reason becomes `,`, since they split at it). A request that has
already ended is a `conflict` (`ended`); `busy` means it has not started yet (`not_started`), a stage has just finished
(`stage_ending`) or its fit meniscus is being processed (`claimed`).

A run with a failed or canceled triple stays at `ANALYSIS` until a person goes on without it. `analysis-complete` then
takes `without`, the request IDs to leave out, and `comment`, the reason, which is recorded with the cancellations. Only
requests in history that failed or were canceled can be left out (`not_ended` otherwise), and at least one triple must
be complete (`no_results`).

`analysis-complete` moves the run from `ANALYSIS` to `REPORT` as the desktop does when its analysis ends, but only when
`analysis-status` would report `complete` and the run's requests are still the `analysis_ids` given. It checks this
again in its transaction, with the run and its reporting stage locked, and refuses with `conflict` (`not_at_analysis`,
`changed`), `not_eligible` (the first blocker's `reason`) or `busy` (`in_use`, the reporting stage is taken). It returns
`autoflow_id`, `analysis_ids`, `status` (`REPORT`) and `triples`; repeating the request with the same `operation_id`
returns the same result.

## Interference and runs with both optics

Interference data is edited as the desktop edits it: the meniscus starts from the load volume and the protocol's
centerpiece and is placed where the fringes leave their line, the air gap is 5.85 to 5.90 cm, and fringe shifts
are removed with a tolerance of 0.4 before the baseline and plateau are set. Its analysis requests are named
`c.ch.Interference`.

A run with both intensity and interference data is saved as the desktop saves it: two run IDs, `RUN-IP` and
`RUN-RI`, each with its own experiment, raw data and time state, interference first. The run's filename names
both. The reference scan is the intensity data's; interference has none. The results of such a run carry
`passes`, one per optics type with the fields above, in place of the single-run fields at the top level.

## Runs it leaves to the desktop

Runs with more than one wavelength in a channel (the desktop then takes a reference per wavelength and edits per
channel), VELOCITY-MWL, ABDE, disk-data, development, aborted and non-GMP runs, runs without radius correction and
an acceleration profile that needs a decision are refused as `not_eligible` and open as before at the desktop. The
desktop also saves a plot of each triple's raw scans at import as report documents; this program does not.

## Retries and failures

The `operation_id` makes a save safe to repeat: the first commit stores a receipt, and the same request again
returns it. Another operation for a stage already saved is a conflict. A failed save rolls back completely: no raw
data, edits or analysis requests remain, the stage flag is unchanged and the run keeps its status, so the same
request can be repeated once the cause is fixed.

## Example

```
export US_DB_PASSWORD='<database password>'
export US_INV_PASSWORD='<service person password>'
OPTS="--host db.example.org:3306 --database uslims3_example --user us3php \
      --investigator-guid 00000000-0000-0000-0000-000000000000 --work-dir /var/tmp/us_gmp_autoflow"

echo '{"autoflow_id":501,"actor_person_id":107,"actor_guid":"<actor GUID>"}' |
   us_gmp_autoflow import-prepare $OPTS > prepare.json

echo '{"autoflow_id":501,"actor_person_id":107,"actor_guid":"<actor GUID>",
       "operation_id":"<new UUID>","version":"<version from prepare.json>","comment":"Reviewed"}' |
   us_gmp_autoflow import-save $OPTS
```

`edit-prepare` and `edit-save` take the same request shape once the run is at `EDIT_DATA`.
