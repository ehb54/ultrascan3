# Optima export and dated calibration

Deploy the exporter with its matching utilities library after installing the
instance schema and procedures from ultrascan-tickets #1472 and #1473.

In `--handoff --config INSTANCE.json` mode the exporter reads the selected
instrument's Optima connection from the connector configuration and the
Optima password from the existing stdin request. The legacy
`chromatic_aberration` fields in that request and configuration are ignored.
The exporter reads the native experiment start from PostgreSQL in UTC and
requests one calibration for that instrument and instant from LIMS. An
instrument without any dated entry, or on a LIMS older than 4.3, uses the
undated profile in its LIMS record, as the desktop does.

The worker needs the connector's existing `lims` configuration, including
`host`, `user`, `secret_file` and the top-level `service_guid`. The port
defaults to 3306 and the database defaults to the instance name. The service
login must be able to call `get_lims_version`, `get_instrument_info_new`,
`get_instrument_chromatic_profile` and `list_instrument_chromatic_profiles`. Check that the
worker can read the two-line connector credential file under its existing
service account before deployment.

- A match returns `calibration_effective_utc`. The profile is already
  referenced. Only the matching wavelength offset is applied.
- An undated profile is applied and returns a `calibration_notice` that says so.
- An instrument with dated entries but a missing start, a run before the first
  entry or an optical service gap returns `calibration_notice` and `correct_radii` set to `NO` for optical
  scans. Measured radii are preserved. An all-zero profile is a valid match.
- An invalid stored profile or failed lookup returns an error before writing.
  Interference-only runs do not require a profile.

Standalone conversion without LIMS keeps its explicit `--chromoab` option.
Supply a profile appropriate for the run when using this mode.

## Verification

Run the utility tests with
`--gtest_filter='ChromaticAberration.*:ChromaticHistory.*:US_OptimaExport.*'`.
For an integration check, use a synthetic 249 nm run starting at
`2026-03-15 05:00:00.123456-04` with a measured radius of 6.000 cm.
Use separate empty staging directories. Record the following UTC times on
one test instrument, keeping 250 nm at zero.

| UTC on March 15 | Entry | Expected radius at the boundary |
| --- | --- | --- |
| 09:00:00.123456 | 249 nm offset 0.002 cm | 5.998 cm |
| 10:00:00 | Optical service | 6.000 cm |
| 11:00:00 | 249 nm offset 0.003 cm | 5.997 cm |

Export the first run again after the later entries. Its radius must still
be 5.998 cm. Repeat one microsecond before the first entry and with a missing
start. Both should retain 6.000 cm even with a nonzero legacy table.
