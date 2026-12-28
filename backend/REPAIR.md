# May 13, 2026 duplicate daily import

Two successful runs on May 14 added the same results for the May 13 UTC daily:
- before: `eefadd6193ff30d87d5a5327ff89804ba564b5f1`
- first: `4f888ac043769f01490989c0ead69cc3dac86b2c`
- second: `b10db78860b380122896d0009aae19a3173adc2f`

The second delta contains 564 IDs, 296,182 rating points, 241,809 kills,
and 565 entries. The repeated ID accounts for the extra entry. The CSV
contains exactly that delta; the first import and all subsequent totals
are preserved. The audit checked 226 subsequent snapshots through
`3ff665e67b3d44c255b2aba0b734c5fc2c84e21c` (December 28): no player
deletions or decreases in score, kills or entries were found.

## Review and rollout

This change deliberately does **not** commit a replacement players.db,
so it can merge over daily updates. The next main-only backend workflow
performs the history audit again, checks the immutable delta CSV,
and applies the migration to its checked-out DB. The repair and its
marker are committed in the same SQLite transaction; the old importer
can no longer reimport the legacy cutoff or a date recorded in
`imported_days`. The workflow pushes only after the new importer succeeds.
Don't run the old backend workflow again to republish the site.

Before first deployment, verify the last legacy daily represented in
players.db. The workflow derives it as the previous UTC day from the
last 'Update database' commit. This is correct for normal same-day runs;
if an old run crossed midnight, provide the verified `legacy_through`
date via workflow dispatch. Historical dates at or below this cutoff
are not backfilled automatically. A later audit reduction or unexpected
DB commit aborts rollout for review rather than silently subtracting.
The existing site publisher is unchanged.

To reproduce without touching production (complete Git history required):

```sh
python backend/audit_duplicate.py --csv /tmp/nt-delta.csv
cmp backend/may13_duplicate.csv /tmp/nt-delta.csv
cp backend/players.db /tmp/nt-copy.db
python backend/repair_duplicate.py --db /tmp/nt-copy.db --legacy-through 2026-12-27
python backend/repair_duplicate.py --db /tmp/nt-copy.db --legacy-through 2026-12-27 --apply
python backend/repair_duplicate.py --db /tmp/nt-copy.db --legacy-through 2026-12-27 --apply
cmake -S backend -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The example cutoff is for the December 28 snapshot. Adjust it for any
different snapshot. Dry-run rolls back; apply twice subtracts only once.
The importer downloads and validates the whole daily before touching totals,
then uses one SQLite transaction for totals and the date key. HTTP errors,
invalid JSON, repeated pages, a broken pagination sequence and an empty
daily fail closed. As the API does not expose a global expected row count,
a premature empty response at an otherwise valid page boundary cannot be
distinguished with certainty from a genuine terminal page.

Local integration: compiled both C++ targets with g++/C++17; migration
tests and importer fixtures passed. Started from December 27's historical
snapshot, repaired a copy and actually fetched the December 27 daily:
668 valid results, rerun no changes. Compared with December 28's committed
database: all 57,834 player IDs and names equal, differences exactly the
564 expected numeric corrections. SQLite integrity_check returned ok.
