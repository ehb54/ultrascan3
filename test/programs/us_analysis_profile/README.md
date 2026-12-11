# Analysis profile loading tests

`test_us_analysis_profile_inherit_gui` loads a profile with
`US_AnalysisProfileGui::inherit_protocol()` for each case in
`profile_fixture.h` and compares every initialized field of the profile, the
messages shown and the progress calls with `fixtures/<case>.json`.
`check_snapshots.py` runs each case in its own process. The comparison does not
use the XML or `US_AnaProfile::operator==`, which leave fields out.

The `edit-` cases also edit the General tab, save it, return to it, and load the
saved profile in a new window. They record the profile and the value, limit and
state of each box.

`US_AnaProfileLoader` must match the other cases too
(`test/utils/test_us_ana_profile_loader.cpp`).

Both tests link `us_analysis_profile_lib`, the library of the program.

`aprofID`, `protoID` and `nchan` are not initialized by the profile's
constructor, so the cases set them to -101, -102 and -103 to show which ones a
load changes. Four report fields nothing initializes (`scan_number`,
`load_volume`, `av_rotor_speed`, `av_temperature`) are recorded as a label.

## Running

Build the TEST profile and run `ctest -R test_us_analysis_profile`. The five
database snapshots run when `US3_PROFILE_DB_HOST` is set. They use the
`fixture` account and require `US3_PROFILE_DB_PASSWORD` for both seeding
the table and loading the profile through the GUI.

For a fresh disposable MariaDB server with TLS, run the following from this
directory. The `mariadb` commands use your local administrative connection.
The example assumes MariaDB sees the test client at `127.0.0.1`. For a
container or remote server, substitute the exact client address in both grants
and the account declaration, and set the host and port for the test client.

```sh
mariadb -e 'CREATE DATABASE profile1329'
mariadb profile1329 < fixture_database.sql
export US3_PROFILE_DB_HOST=127.0.0.1:3306
US3_PROFILE_DB_PASSWORD=$(openssl rand -hex 24) || exit 1
export US3_PROFILE_DB_PASSWORD
mariadb <<SQL
CREATE USER 'fixture'@'127.0.0.1' IDENTIFIED BY '${US3_PROFILE_DB_PASSWORD}' REQUIRE SSL;
GRANT INSERT, DELETE ON profile1329.fixture_profile TO 'fixture'@'127.0.0.1';
GRANT EXECUTE ON profile1329.* TO 'fixture'@'127.0.0.1';
SQL
```

Keep the disposable server and its credentials for the duration of the test run.
On Linux the client needs `etc/mysql/ca-cert.pem` in the build directory.

With qmake, build `utils`, `qwtplot3d`, `gui` and `programlibs/analysis`, then
run qmake and make in this directory and `check_snapshots.py` on the program.

To record again: `python3 check_snapshots.py <program> --record`. Review each
difference.

## Results that are recorded as they are

- A wavelength to edit that is not one of the channel's becomes the middle one.
  Wavelengths with a fraction become 0.
- Replicate group numbers are limited to the number of channels, and
  use-references to half of it or, with a report off, to the highest reference
  of such a channel. ABDE with a report off limits them to the highest reference.
- When a new channel copies a reference channel, Run and Report turn on and
  the copy ceases to be a reference. With exactly one reference left, the copy
  uses it, as when Report is turned on by hand. With several, it keeps the
  source channel's use-reference setting (normally zero).
- ABDE with every report on clears Run and Report of the first B channel.
- The reports of an "(unspecified)" channel replace the reports after it and keep
  their durations.
- Values go through text with six digits: 1.23456789 becomes 1.23457.
- Left-out optics and B:Interf channels leave lists of different lengths.
- A profile read from disk still reads its reports from the database, and shows a
  message when it cannot.
