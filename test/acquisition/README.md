# GMP acquisition baseline harness

`us_gmp_baseline` runs the real `us_comproject` GMP workflow without a display: it designs a protocol in the experiment panels, submits it to an Optima, follows the run in Live Update and saves it through the LIMS import. It records what the desktop did so another client can be compared with it.

It links the same libraries as `us_comproject` and drives them with Qt Test. Widgets are reached directly (the harness file is compiled with `private` access opened); combo boxes are chosen as a user chooses them (`activated` is emitted). Every modal dialog is answered from a rule table and recorded. A dialog that no rule expects fails the run and is recorded in full.

Use it only against disposable fixtures: a LIMS database and an Optima (or the mock Optima) that nothing else uses. It writes protocols, autoflow records and experiments.

## Build

Linux only (the GMP programs are not built on macOS).

```sh
cmake -S . -B build -DUS3_BUILD_GMP_BASELINE=ON
ninja -C build us_gmp_baseline
ln -sfn ../etc build/etc     # the desktop's MySQL client certificates
```

## Run

```sh
test/acquisition/run-baseline.sh ENV_FILE [OUT_DIR]
```

`ENV_FILE` sets:

| Variable | Meaning |
|---|---|
| `US3_BL_LIMS_HOST`, `_DB`, `_DBUSER`, `_DBPASS` | LIMS database (`host:port`) and its account |
| `US3_BL_USER_EMAIL`, `_PASS`, `_GUID` | The signed-in person (must be an operator of the instrument) |
| `US3_BL_OPTIMA_HOST`, `_PORT`, `_DB`, `_USER`, `_PASS` | Optima PostgreSQL, read for the record only |
| `US3_BL_CERT_DIR`, `US3_BL_CERT_NAME` | Instrument client certificate and key (`<name>.pem`, `<name>.key`) |
| `US3_BL_MASTER_PW` | Master password set in the sandbox and typed into GMP forms |

Optional: `US3_BL_RUN_NAME`, `US3_BL_LABEL`, `US3_BL_PROTOCOL`, `US3_BL_PROJECT`, `US3_BL_ROTOR` (AN60), `US3_BL_CELL` (2), `US3_BL_CENTERPIECE`, `US3_BL_SOLUTION`, `US3_BL_OPTICS` (UV/visible), `US3_BL_OPERATOR_ID`, `US3_BL_REVIEWER_ID`, `US3_BL_APPROVER_ID`, `US3_BL_SNAPSHOT_S` (5), `US3_BL_LIVE_TIMEOUT_MIN` (120), `US3_BL_IMPORT_TIMEOUT_S` (900), `US3_BL_RESPONDER_INTERVAL` (recorded only).

Settings live in `OUT_DIR/sandbox`; the user's UltraScan settings are not read or changed.

## Record

| File | Contents |
|---|---|
| `00-config.json` | Inputs, Qt version, highest IDs before the run |
| `10-protocol-designed.json` | Protocol XML as designed, before submission |
| `20-optima-submission-rows.json` | Every Optima row the submission wrote |
| `21-lims-submission-rows.json` | autoflow, stages, status, e-sign, protocol, profile and report rows |
| `30-live-snapshots.json` | Every few seconds: status fields, selection, control visibility, axes, curves (full points for first, middle and last curve every 24th snapshot and at the end), and the Optima scan count |
| `31-live-complete-details.json` | What Live Update passed to import |
| `32-optima-run-digest.json` | Per data table: count and MD5 of the run's rows, and each scan's metadata |
| `33-export-manifest.json`, `export/` | Files the desktop exported for import, with SHA-256 |
| `34-lims-after-live.json`, `41-lims-after-import.json` | autoflow state after each stage, experiment and raw data rows |
| `40-import-loaded.json` | Run ID and triples the importer loaded |
| `99-transcript.json` | Every step and dialog, with times and the action taken |
| `console.log`, `qtest.txt` | Desktop debug output and Qt Test results |

## Desktop and us_gmp_autoflow on one run

These compare the desktop's import, edit and analysis request with `us_gmp_autoflow` on the same published run.

1. Load a disposable database with us3_sql (`us3.sql`, `us3_procedures.sql`, `us3_row_version_triggers.sql`), then seed it from a baseline record: `seed-autoflow-fixture.py BASELINE_DIR AUTOFLOW_ID > seed.sql`. This writes the people, hardware, solution, protocol and analysis profile the record names, one GMP run at `EDITING`, and the record's `export/` files as its published Optima artifact. Load the seed into two copies.
2. Desktop, on the first copy: run `us_gmp_import_web` with `US3_IW_AUTOFLOW_ID` set to the run and `US3_IW_THROUGH=edit`. It opens the run in `us_comproject`, imports it from the artifact, saves, lets the automatic edit finish and saves the edits, which creates the analysis requests (`50-edit-loaded.json`, `51-lims-after-edit.json`). `US3_IW_IMPORT_COMMENT` and `US3_IW_EDIT_COMMENT` set the form comments.
3. `us_gmp_autoflow`, on the second copy: `import-prepare`, `import-save`, `edit-prepare`, `edit-save` with the same comments (doc/gmp_autoflow.md).
4. `compare-autoflow-runs.py --client "mariadb ..." DESKTOP_DB NATIVE_DB AUTOFLOW_ID > comparison.json` compares the run, status, intensity and stage records, the experiment (with its reference profile), speed steps, time state, cells, raw data, every edit file's values, each edit's data set report and the requests with their link to the edits. Row IDs, GUIDs, timestamps, row-version columns, the edit label's save time and the `.auc` GUID with its CRC are left out; it exits 0 when nothing else differs.

`autoflow-scenarios.py` runs `us_gmp_autoflow` through changed decisions, a corrupt artifact, stale reviews, repeated saves, recovery after a failed save and invalid requests, reloading the database before each case. With `--combined` it runs the cases of a run with both optics instead: a channel left out of one optics type with a changed interference meniscus, repeated saves, and a failure in the second optics type. With `--mwl` it checks that a run with several wavelengths per channel is refused at import and, with `--load-imported` loading the desktop's import of it, at edit.

### Interference fixtures

`make-optics-fixture.py BASELINE_DIR IP_AUC OUT_DIR ip|ri_ip [IP_TIME_STATE]` turns an intensity baseline record into an interference-only (`ip`) or combined (`ri_ip`) record: it adds interference to the protocol and analysis profile, sets the run's optics and puts the given interference `.auc` (renumbered to the record's cell and channel) in `export/`. Seed and compare it as above.

`make-mwl-fixture.py BASELINE_DIR SOURCE_DIR OUT_DIR [EDIT_WAVELENGTH]` does the same with an intensity run of several wavelengths per channel (such as the mock Optima's `ri_mwl` data set): its files take the record's channels and run name, the protocol's ranges list its wavelengths and the profile's edit wavelength is set.
