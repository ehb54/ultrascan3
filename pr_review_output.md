# Review of PR #733: Remove US_Global's shared memory

Head `20f3397c1`, base `ius-session-tokens-on-711` at `fec94af92`. Reviewed with `ultrascan3-pr-review` and `qt-cpp-review` (linter plus six Sonnet 5.6 reviewers). Nothing was posted to GitHub.

## 1. Verdict: Request changes

Removing the shared memory is right and the removal itself is clean. Two things the shared memory did are not fully replaced by the token file, and a conversion change that came in from #758 can write unreadable files. All three were reproduced with unit tests, each with a passing control.

| Checked | Result |
|---|---|
| Windows x64, MSVC, Qt 6 Debug, all programs and tests, database on | 1,159 of 1,159 steps, no errors |
| Windows x64, HPC profile, `US3_NO_DB=ON` | 220 of 220 steps, no warnings |
| Full test suite | 1,848 tests: 7 failed, none traced to this PR (section 2); live database tests skipped |

**Not checked:** a live 4.2 or 4.3 database server, Linux and macOS builds, Qt 5 program builds, sanitizers, and the programs run by hand.

**Scope:** the branch contains all of #758 and #759, both still open. The description covers #759 but not #758's conversion, saving and Cppcheck changes.

## 2. Build, static analysis and tests

- **CI on this commit:** no pull request checks ran. The author ran the Qt 5 and Qt 6 unit tests by hand on it, and both passed. Static analysis, code style, CodeQL and SOMO passed on the previous commit, `837bbf021`; the later merge changed only two test files. The unit-test failure on `837bbf021` (packaging inventory counts) is gone.
- **CI gaps:** no pull request check builds the desktop programs, and no workflow sets `US3_TEST_DB_*`, so every live database test is skipped there.
- **Layer and library checks:** `check-dependency-layers.py` and `check-program-libraries.py` passed.
- **Compiler warnings:** 273 in the database build (nearly all C4834 from `programs/main1.inc`), none on a line this PR changed.
- **Local test failures:**

| Test | Cause |
|---|---|
| `dependency_layers_rejects_violations` | Test expects `/` in paths, Windows prints `\` |
| `AssistantQtDirectoriesComeFromLinkedQt`, `WritesOnlyTheDataRange`, `test_us_gui_test_isolation` | Already known to fail on this Windows machine before this PR |
| `TokenSaveConfig.ReadsProfileAndPasswordFile` | Not investigated; the test and its code are unchanged by this PR |
| `PrepareMatchesTheThreeOldCopies` | Timed out at 120 s under load, passed on a second run |
| `test_us_analysis_profile_run_report_gui` | Timed out at 120 s under load, passed alone in 169 s |

- **Proposed fixes:** with the changes from section 4 applied in a scratch checkout, all three reproductions pass. The utils tests then show only the same three failures as before, and the four sign-in GUI tests pass.

## 3. What is good

- No program outside US-SOMO uses `US_Global` or `QSharedMemory` any more, and the removed `US_DB2` master-password connect has no callers left.
- `useUtf8mb4()` and `resetConnection()` leave a usable, closed connection and keep the error status, so a refused login is still reported as refused.
- `readBlobFromDB()` no longer dereferences a missing row.
- `newScanSubset()` fixes the interpolation flags, and `us_dcdt` no longer reads `avgS[-1]`.
- The new conversion tests check real saved and re-read files.

## 4. Blocking issues

### B1. On a 4.2 server, every newly started program asks for the master password again

- **Where:** `utils/us_session.cpp:103`, showing up at `utils/us_session_token_provider.cpp:117`
- **Category:** security and credentials; confidence 95
- **Mechanism:** GUI programs call `signInTo()` before `connect()`. It adopts the shared secret only if the entry has a token. A server without sessions gives a secret and no token, so the secret is ignored and the dialog opens. The base hid this because `getPasswd()` read shared memory.
- **Impact:** contradicts the description's "so the person still signs in once".
- **Evidence:** `SecondProgramOnAServerWithoutSessionsDoesNotAsk` fails (asked once, expected none). The same case with a token passes. The existing live test opens without a prompt and misses this path.
- **Fix (verified):**
  ```cpp
  if ( ( !entry.isEmpty() || !entry.secret.isEmpty() ) && credentials->adoptSessionSecret( profile, entry.secret ) )
  ```

### B2. Running programs keep the old master password after it is changed

- **Where:** `utils/us_session.cpp:103`, `US_Session::load()`, `programs/us_config/us_admin.cpp:239`
- **Category:** security and credentials; confidence 95 (found independently by three reviewers as well)
- **Mechanism:** Preferences re-encrypts the saved credentials in its own process. A running program still counts as unlocked with the old password, so it never takes the new one. Decryption gives an empty string, `read()` still returns true, and the login goes out with an empty password. With a session, `connect()` then reports "The session could not be renewed. Check the connection and try again."
- **Impact:** the program cannot reach the database and never asks for the new password, until it is restarted or signed out.
- **Evidence:** `ChangeReachesARunningProgramWithItsOwnStore` fails; with one shared store, as on the base, it passes. The base test for this was renamed and now writes to the store directly, so it no longer covers it.
- **Fix (verified), in `US_Session::load()` before `return true`:**
  ```cpp
  if ( !cached.isEmpty() && isPasswordSet() && isHashFormatKnown() && !matches( cached ) )
  {
     cached.clear();
  }
  ```

### B3. A split region can be saved as an `.auc` file that cannot be read back

- **Where:** `utils/us_convert.cpp:915`, with `utils/us_dataIO.cpp:521`
- **Category:** scientific data integrity; confidence 95
- **Mechanism:** `newScanSubset()` now drops the standard deviations of a scan whose values are all zero in the region. If another scan keeps them, the file says all scans have them, but that one is written without.
- **Impact:** the save reports success and the file cannot be loaded.
- **Evidence:** `SplitWithOneScanWithoutDeviationsInTheRegionReadsBack` fails with "The file was not valid scan data". With deviations in every scan it passes. New on the split path; `convert()` can already produce the same mix on the base.
- **Fix (verified), in `writeRawData()` and `writeScan()`:** when the file has deviations, write 0 for a scan that has none, and include 0 in the minimum and maximum.
- **Related:** the same change is in open PR #758, so it needs the fix there too.

## 5. Other findings

**Medium**

- **M1. Unreachable storage errors** (`utils/us_session.cpp:164`, `gui/us_passwd.cpp`, `programs/us_config/us_admin.cpp:239`): no production store can fail, so `StorageFailed` and its messages are reached only by test fakes.
- **M2. Legacy files left out without telling the user** (`utils/us_convert.cpp:175`, `:199`): only `qDebug()` reports them. The base passed such files on as empty scans, also without a message.
- **M3. Missing tests** (`utils/us_db2.cpp`): the utf8mb4 failure, `readBlobFromDB()` without rows, and reconnecting after a refused login.
- **M4. Scope:** #758 and #759 should merge first, or be listed in the description.

**Minor**

- Comments still describe shared memory: `utils/us_session.h:79`, `utils/us_crypto.h:11`, `gui/us_passwd.cpp:69`.
- `programs/us/us.h`: five open clang-tidy threads suggest `()` instead of `( void )`.

**Needs a person to confirm**

- **I1. Sign out and unlocked programs** (`utils/us_session.cpp:492`, confidence 65): a program that has connected ends its sign-in at its next database access. One that unlocked but never connected keeps the password and could start a new session. I did not find out whether normal use reaches that state.

**Qt linter:** 7 hits on changed lines, none a defect that needs action here. Three suggest `std::shared_ptr` over `QSharedPointer`, two are `QFile::open()` calls in tests that are in fact checked, and one each is about `QMap` and `.count()`. The change touches no item models.

| Category | Lint | Deep | To confirm |
|---|---|---|---|
| Model and data contracts | 0 | 1 (B3) | 0 |
| Ownership and lifecycle | 0 | 1 (B2) | 0 |
| Thread and process safety | 0 | 1 (B1) | 1 (I1) |
| API and C++ correctness | 5 | 2 (M1, comments) | 0 |
| Error handling | 2 | 1 (M2) | 0 |
| Performance, quality, tests | 0 | 1 (M3) | 0 |

## 6. Inline comments

### `utils/us_session.cpp:103`

**Blocking: this per-process store breaks two things the shared store provided.**

1. **4.2 servers: every newly started program asks for the master password again.** GUI programs open the database through `US_DBProvider::open()`, which calls `US_SessionTokenProvider::signInTo()` before `connect()`. `signInTo()` (`utils/us_session_token_provider.cpp:117`) adopts the shared secret only if `!entry.isEmpty()`, and `isEmpty()` means "no token". On a server without sessions the entry has a secret but no token, so it is skipped and the dialog opens. On the base, `getPasswd()` then found the password in shared memory. The two-program live test calls `openDatabase()` without a prompt, so it only covers `connect()`.

   Fix: `if ( ( !entry.isEmpty() || !entry.secret.isEmpty() ) && credentials->adoptSessionSecret( profile, entry.secret ) )`

2. **A changed master password no longer reaches running programs.** After Preferences re-encrypts the saved credentials, a running program still holds the old password. `adoptSessionSecret()` returns true because the session is unlocked, `US_Crypto::decrypt()` returns an empty string, `read()` still returns true, and the login goes out with an empty password. The program never asks for the new password; it stays broken until it is restarted or signed out.

   Fix, in `US_Session::load()`: treat a cached password that no longer matches the stored hash as locked:
   ```cpp
   if ( !cached.isEmpty() && isPasswordSet() && isHashFormatKnown() && !matches( cached ) )
   {
      cached.clear();
   }
   ```

I reproduced both with unit tests. Both pass with these changes, and the utils unit tests show no new failures.

### `utils/us_convert.cpp:915`

**Blocking: a split region can be saved as an `.auc` file that cannot be read back.**

This clears the standard deviations of one scan while other scans of the region keep theirs. `writeRawData()` turns deviations on for the whole file if any scan has them, but `writeScan()` leaves them out for a scan without them (`utils/us_dataIO.cpp:521`). `readRawData()` then expects them for every scan. The save returns OK and the read fails with "The file was not valid scan data".

Reproduced with two scans, one of which has all-zero deviations in the region. On the base, split regions never carried deviations, so this path was safe. `convert()` (line 744) can already produce the same mix.

Fix it in the writer, which covers both: when the file has deviations, write 0 for a scan that has none, and include 0 in the min/max. Please add a two-scan save and read-back test. This change also comes from #758, so it needs the fix there too.

### `programs/us_config/us_admin.cpp:239`

This warning can no longer appear: `MemoryStore::save()` always returns true. What it describes is now true after every successful change, because the new password is never shared with running programs. If running programs re-check the stored hash (see `utils/us_session.cpp:103`), this branch can go; otherwise the advice has to be shown every time.

### `utils/us_session.cpp:164`

There is no shared password cache any more. The production stores (`MemoryStore`, `InProcessStore`) never fail, so `StorageFailed`, `storageError()`, `explain()` in `us_passwd.cpp` and the related branches are reached only by test fakes. Please remove them, or say which store that can fail is planned. The comment at `us_session.h:79` still says "cached in the user's shared memory".

### `utils/us_convert.cpp:175`

Files left out here are reported only through `qDebug()`. If some files of a run are truncated, the import continues with fewer scans and can be saved that way; the GUI warns only when nothing at all is left (`gui/us_convert_gui.cpp`, after `readLegacyData()`). Please return the skipped file names so the importer and the legacy converter can show them.

The same applies at line 199: if only some RI files have a second reading, channel B gets fewer scans than channel A without a message.

### `test/utils/test_us_session.cpp:782`

On the base this test was `APasswordChangedByAnotherProcessReachesThisOne`. It now sets `store->value` directly, which no other process can do with a `MemoryStore`, so it passes although the behaviour is gone. Please test it with two sessions that each have their own store.

## 7. Pending review command (not run)

```bash
gh api --method POST repos/ehb54/ultrascan3/pulls/733/reviews --input - <<'EOF'
{
  "commit_id": "20f3397c1218df77e28410ae6f3c60d8648712b0",
  "body": "Requesting changes for three regressions, each reproduced with a unit test on 20f3397c1:\n\n1. On a 4.2 server, every newly started program asks for the master password again. The description says the person signs in once.\n2. After the master password is changed, running programs keep the old one and cannot log in until they are restarted or signed out.\n3. Splitting an RA run into regions can save an `.auc` file that cannot be read back.\n\n**Scope:** this branch also contains all of #758 (conversion and saving) and #759 (utf8mb4 login), both still open. The description does not mention the #758 changes. Please merge those first or list them here.\n\n**Missing tests:** the `useUtf8mb4()` failure path, the missing-row paths in `readBlobFromDB()`, and reconnecting the same object after a refused login. No CI workflow sets `US3_TEST_DB_*`, so the live tests are skipped in CI.\n\n**Please confirm:** after Sign out in the launcher, a program that unlocked but never connected keeps its password in memory and could start a new session. On the base, sign-out locked every program.\n\n**Checked:** Windows MSVC Qt 6 Debug build of all programs and tests, a build without database support, and the full test suite. Not checked: a live database, Linux, macOS, Qt 5 programs.",
  "comments": [
    {
      "path": "utils/us_session.cpp",
      "line": 103,
      "side": "RIGHT",
      "body": "**Blocking: this per-process store breaks two things the shared store provided.**\n\n1. **4.2 servers: every newly started program asks for the master password again.** GUI programs open the database through `US_DBProvider::open()`, which calls `US_SessionTokenProvider::signInTo()` before `connect()`. `signInTo()` (`utils/us_session_token_provider.cpp:117`) adopts the shared secret only if `!entry.isEmpty()`, and `isEmpty()` means \"no token\". On a server without sessions the entry has a secret but no token, so it is skipped and the dialog opens. On the base, `getPasswd()` then found the password in shared memory. The two-program live test calls `openDatabase()` without a prompt, so it only covers `connect()`.\n\n   Fix: `if ( ( !entry.isEmpty() || !entry.secret.isEmpty() ) && credentials->adoptSessionSecret( profile, entry.secret ) )`\n\n2. **A changed master password no longer reaches running programs.** After Preferences re-encrypts the saved credentials, a running program still holds the old password. `adoptSessionSecret()` returns true because the session is unlocked, `US_Crypto::decrypt()` returns an empty string, `read()` still returns true, and the login goes out with an empty password. The program never asks for the new password; it stays broken until it is restarted or signed out.\n\n   Fix, in `US_Session::load()`: treat a cached password that no longer matches the stored hash as locked:\n   ```cpp\n   if ( !cached.isEmpty() && isPasswordSet() && isHashFormatKnown() && !matches( cached ) )\n   {\n      cached.clear();\n   }\n   ```\n\nI reproduced both with unit tests. Both pass with these changes, and the utils unit tests show no new failures."
    },
    {
      "path": "utils/us_convert.cpp",
      "line": 915,
      "side": "RIGHT",
      "body": "**Blocking: a split region can be saved as an `.auc` file that cannot be read back.**\n\nThis clears the standard deviations of one scan while other scans of the region keep theirs. `writeRawData()` turns deviations on for the whole file if any scan has them, but `writeScan()` leaves them out for a scan without them (`utils/us_dataIO.cpp:521`). `readRawData()` then expects them for every scan. The save returns OK and the read fails with \"The file was not valid scan data\".\n\nReproduced with two scans, one of which has all-zero deviations in the region. On the base, split regions never carried deviations, so this path was safe. `convert()` (line 744) can already produce the same mix.\n\nFix it in the writer, which covers both: when the file has deviations, write 0 for a scan that has none, and include 0 in the min/max. Please add a two-scan save and read-back test. This change also comes from #758, so it needs the fix there too."
    },
    {
      "path": "programs/us_config/us_admin.cpp",
      "line": 239,
      "side": "RIGHT",
      "body": "This warning can no longer appear: `MemoryStore::save()` always returns true. What it describes is now true after every successful change, because the new password is never shared with running programs. If running programs re-check the stored hash (see `utils/us_session.cpp:103`), this branch can go; otherwise the advice has to be shown every time."
    },
    {
      "path": "utils/us_session.cpp",
      "line": 164,
      "side": "RIGHT",
      "body": "There is no shared password cache any more. The production stores (`MemoryStore`, `InProcessStore`) never fail, so `StorageFailed`, `storageError()`, `explain()` in `us_passwd.cpp` and the related branches are reached only by test fakes. Please remove them, or say which store that can fail is planned. The comment at `us_session.h:79` still says \"cached in the user's shared memory\"."
    },
    {
      "path": "utils/us_convert.cpp",
      "line": 175,
      "side": "RIGHT",
      "body": "Files left out here are reported only through `qDebug()`. If some files of a run are truncated, the import continues with fewer scans and can be saved that way; the GUI warns only when nothing at all is left (`gui/us_convert_gui.cpp`, after `readLegacyData()`). Please return the skipped file names so the importer and the legacy converter can show them.\n\nThe same applies at line 199: if only some RI files have a second reading, channel B gets fewer scans than channel A without a message."
    },
    {
      "path": "test/utils/test_us_session.cpp",
      "line": 782,
      "side": "RIGHT",
      "body": "On the base this test was `APasswordChangedByAnotherProcessReachesThisOne`. It now sets `store->value` directly, which no other process can do with a `MemoryStore`, so it passes although the behaviour is gone. Please test it with two sessions that each have their own store."
    }
  ]
}
EOF
```

(a) GitHub allows one pending review per person per PR; submit or delete an existing one first. (b) New commits on the PR invalidate `commit_id` and the line anchors.
