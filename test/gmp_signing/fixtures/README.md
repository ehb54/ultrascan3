# GMP signing test fixtures

`archives/` holds report archives made with GNU tar as the desktop
reporter's `tar -cvf` makes them.  `archives/expected/` holds the primary PDF
a report viewer serves from each.  A viewer tested against the same files
selects the same PDF as the signer.

`aggregate_version_vectors.json` is a copy of us3_sql
`tests/aggregate_version_vectors.json` (branch issue-1352-row-versions at
578d471), the agg-v1 encoding's test vectors.  Update it with us3_sql's.
