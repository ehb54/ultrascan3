# us_rotor_calc

`us_rotor_calc` calculates a rotor calibration (rotor stretch) without a display, for a caller that runs it as a
separate process (the LIMS). It uses the calculation of the desktop's Rotor Calibration (`US_RotorCalibrationCalc`),
so both give the same coefficients and report for the same regions. It reads one experiment's data and writes
nothing to the database; the caller saves the calibration.

## Commands

```
us_rotor_calc scans     --host HOST[:PORT] --database DB --user LOGIN \
                        --investigator-guid GUID --work-dir DIR < request.json
us_rotor_calc calculate (same options) < request.json
us_rotor_calc --version
us_rotor_calc --self-test
```

The login's password is read from `US_DB_PASSWORD`. `--investigator-guid` is the person the data is read as, whose
password or session token is read from `US_INV_PASSWORD`; that person needs the right to read the experiment. Neither
password is accepted on the command line. `--work-dir` is a directory the program may write; its files there are
removed before it ends.

Each command reads one JSON request of at most 64 KiB on stdin and writes one JSON result on stdout. Fields not listed
are refused.

## scans

| Field | |
|---|---|
| `experiment_id` | the experiment |
| `scans_per_speed` | scans of each speed to return, 1 to 20; 1 when absent (the last) |
| `max_points` | radius points of each scan to return, 2 to 5000; 800 when absent |

The result has `run_id`, `speeds`, `data_sha256` and `triples`, each with `triple` (such as `1.A.260`), `cell`, `channel`,
`wavelength`, the counts `scans` and `points`, and `scan_view`: `radius` and `scans` with `index`, `rpm` and `values`.

## calculate

| Field | |
|---|---|
| `experiment_id` | the experiment |
| `rotor` | the rotor's name, for the report |
| `regions` | `{"1.A.260": {"top": REGION, "bottom": REGION}}`: the counterbalance's edges in each triple. Either edge may be left out |
| `mask` | instead of `regions`, for a calibration mask in one channel: `region` (REGION), `dividers` (1 to 12 rising radii, each between two edges of the mask) and `min_rpm` |

REGION is `[lowest radius, highest radius, lowest intensity, highest intensity]`. An edge's position in a scan is the mean
radius of the points inside its region, so the intensity limits select the points on the edge.

| Result | |
|---|---|
| `coefficients` | three values; the stretch in cm is the second times rpm plus the third times rpm squared |
| `stretches` | `rpm`, `stretch` and `std_dev` measured at each speed above the lowest, and `fitted`, the stretch the coefficients give there |
| `largest_misfit` | the largest difference between `stretch` and `fitted`, in cm |
| `channels` | of `regions`: `cell`, `channel`, `top`, `bottom`, `length` and `center` at rest |
| `edges` | of `mask`: `position`, `std_dev` and `predicted` |
| `report` | the report text |
| `version` | a SHA-256 of the data, the request and the coefficients. A caller that repeats the request before saving compares it |

## Limits of the calculation

The results are those the desktop gives, including these:

- With `regions` the fit pairs each stretch with the next lower speed. The coefficients then give too much stretch, and
  `largest_misfit` shows by how much. With `mask` each stretch is paired with its own speed.
- With `mask` the mean stretch of each speed after the first includes a small part carried over from the speed before,
  and the report lists half the standard deviation.
- "Avgs. for CPs" in the report is not a number unless the run has 4 or 8 cells.

A run that the desktop's calculation would silently get wrong is refused instead: more than 64 triples or 256 MB, data
other than RI or FI, fewer than 4 speeds with `regions` or 3 with `mask`, speeds less than 100 rpm apart or above
46340 rpm (their square does not fit the integer the positions at rest are calculated with), cells that are not
numbered from 1 without a gap, and a region with no data point at some speed.

## Results

| Exit code | `result` | |
|---|---|---|
| 0 | `completed` | |
| 4 | `not_eligible` | the experiment's data cannot be calibrated; `reason` is `no_data`, `not_permitted`, `data_type`, `data` or `too_large` |
| 5 | `invalid` | the request or its regions cannot be used; `message` says why |
| 6 | `failed` | the database or the work directory failed |

Diagnostics go to stderr.
