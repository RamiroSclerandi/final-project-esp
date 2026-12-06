# Feature: sd-storage (Plan step 3a)

## Objective
Keep a complete, append-only history of every encoded measurement on a micro-SD card
(esp32dev only). The LittleFS buffer stays unchanged as the pending-send queue.

## Why
Flash = sending queue; SD = backup. Lets the server recover gaps by reading the card.
Append-only is the safest write pattern against power cuts.

## Scope / constraints
- Only env:esp32dev (espressif32 @ 6.13.0, unchanged). No XIAO, W5500, EMpro or LoRaWAN changes.
- Wiring (proven in experiments/sd_test): VSPI SCK 18, MISO 19, MOSI 23, CS 5, module at 5 V.
- RS-485 DE default moves 5 -> 25 (GPIO 5 toggles at boot; frees CS 5 for the SD).
- One JSONL file per day; same line the codec emits. Without a synced clock, write to a
  per-boot file. When the card is nearly full, delete the oldest day.
- SD writes (avg 5 ms, peaks 26-37 ms) run in their own task fed by a queue; the
  acquisition task never blocks on the SD.
- A missing or failed card must not stop acquisition or sending.
- Payload contract (JsonCodec) unchanged.

## Tasks
- [x] T1 Pins: RS485_DE_PIN default 25, SD pin defines enabled (main.cpp, config.example.h).
- [x] T2 Pure history logic with native tests (TDD): date from epoch, file name
      (dated / per-boot), oldest-file selection for retention.
- [x] T3 SD adapter + history task and queue wired into main.cpp; esp32dev builds.
- [x] T4 Docs (README storage section if present) and evidence.

## Checks (before every commit)
- `pio test -e native`
- `pio run -e esp32dev`
- Format check as CI runs it.

## Route
- T1-T4: delegated writer (2+ non-trivial files, preparation reading).

## Delivery
- Strategy: ask-on-risk. Forecast ~400-500 authored lines. Push/PR: user's decision.

## Progress / evidence
- T1 `b7ae7f8` feat(pins): RS485_DE_PIN 5 -> 25, SD pins (CS 5, MOSI 23, MISO 19, SCK 18)
  with `#ifndef` defaults. Local untracked `include/config.h` does not define
  RS485_DE_PIN (default applies); its SD lines are still commented, which is fine.
  Checks: native 99/99 passed; esp32dev SUCCESS (RAM 15.2%, Flash 77.5%); format clean.
- T2 `7b11c2f` feat(storage): `HistoryNaming` (civil date, path, retention pick) +
  `test/test_history` (13 cases). RED with a stub: 12/13 failed, e.g.
  `test_civil_date_at_epoch_zero: Expected 1970 Was 0`. GREEN: 13/13; native 112/112;
  esp32dev SUCCESS (RAM 15.2%, Flash 77.5%); format clean.
- T3 `6fe19a8` feat(storage): `SdHistoryLog` adapter + `historyTask` (core 1, prio 1,
  6 KB stack, queue depth 4 x ~1 KB). Checks: native 112/112; esp32dev SUCCESS
  (RAM 15.9%, Flash 80.4%); format clean; `pio check` PASSED (0 high/medium; one
  cppcheck uninitvar false positive on `reading` suppressed inline with a reason).
- T4: no README.md in the repo, so no README change; this document updated.

## Design choices
- Retention: free-space margin 16 MB, checked every 32 appends (f_getfree may be slow),
  at most 4 deletions per check; never deletes the file being written; a failed
  space query deletes nothing.
- Boot files (`boot-<10 digits>.jsonl`) are deleted before dated ones, lowest boot first;
  dated files oldest day first; unrelated names ignored.
- Lines are enqueued for every successful encode (including oversize-for-transport ones).
  File date comes from epochNow() read right after encode; a record encoded across a
  UTC midnight second may land in the neighbouring day's file.
- historyTask is not subscribed to the task watchdog: a hung card costs the backup only.

## Not verified
- On-hardware behaviour (mount, retry after card removal, retention) is untested here;
  needs a device run.

## Review
- Native review (medium risk, granted): approved, acknowledged (lineage review-c78e97c0368e8549).
- Non-blocking follow-ups: R3-partial-line-corrupts-next (SdHistoryLog.cpp:150, a write
  that fails mid-line leaves no newline, so the next line is glued to it);
  R3-pin-collision-unguarded (main.cpp:47, no compile-time check that RS485_DE_PIN != SD_CS_PIN);
  R3-adapter-untested (SdHistoryLog has no on-target test).

## Next step
- Device run: mount, card pull/reinsert, power cut, daily file rotation.

## Follow-up fixes (user-authorized)
- [x] F1 `c09cedc` fix(pins): `#error` when RS485_DE_PIN equals any SD pin. Evidence: build with
  `PLATFORMIO_BUILD_FLAGS=-DRS485_DE_PIN=5` FAILED with the `#error`; default build SUCCESS.
- [x] F2 `b773502` fix(storage): a file whose last byte is not '\n' (failed write, power cut) gets
  a separator before the next line; tail checked once per path per mount. No host RED possible
  (SD.h is hardware-only); verify on device. Checks: esp32dev SUCCESS (RAM 15.9%, Flash 80.4%),
  native 112/112, format clean, pio check PASSED.
- Second native review (whole branch incl. F1/F2, granted): approved, acknowledged
  (lineage review-cfa223e1c3ed8557). Non-blocking: R3-sync-flag-read-after-epoch
  (main.cpp:168, sync flag read after the epoch: if the clock syncs between both reads, an
  unsynced epoch could be filed as 1970-01-01; fix = read the flag first);
  R3-adapter-behavior-unproved (SdHistoryLog needs device verification).
- [x] F3 `fix(storage): read the clock sync flag before the epoch` closes
  R3-sync-flag-read-after-epoch. Checks: esp32dev SUCCESS, native 112/112, format clean,
  pio check PASSED.

## Status
Software complete; pushed for PR. Pending: device test (mount, card pull/reinsert, power cut,
midnight rotation, partial-line separator).
