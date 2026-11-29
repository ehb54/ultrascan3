# GMP signing test fixtures

`archives/` holds copies of the LIMS GMP Reports plugin's archive fixtures
(uslims_stack `plugins/gmp-reports/tests/fixtures/archives`, 4.3.0-dev at
e2a18ff), made there by `make-archives.sh` with GNU tar as the desktop
reporter's `tar -cvf` makes them.  `archives/expected/` holds the primary PDF
the plugin's viewer serves from each.  The signing library is tested against
the same files, so the viewer and the signer select the same PDF.  Update the
copies together with the plugin's.

`aggregate_version_vectors.json` is a copy of us3_sql
`tests/aggregate_version_vectors.json` (branch issue-1352-row-versions at
578d471), the agg-v1 encoding's test vectors.  Update it with us3_sql's.

`desktop/sign_in_order.json` is the desktop e-signer's record of three
signatures in order, from the LIMS desktop suite `esigner-gmp`
(phpprojects/lims `tests/desktop/esigner/expected`, 3614c48).  The database
test signs the same fixture through the library and compares the same fields.
