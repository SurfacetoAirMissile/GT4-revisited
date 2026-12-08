# Live publishers: implementation and test record

This document records the implementation delivered for the live publishers. The companion-facing
JSON contract is in [PUBLISHERS.md](PUBLISHERS.md).

## What was added

- An app-owned `LivePublishers` writer. It is disabled by default, writes versioned JSON snapshots
  into the GT4R data folder's `publishers/` directory, replaces snapshots atomically, and marks
  them inactive when publishing is disabled, the relevant screen is left, or the app shuts down.
- A sale-car publisher for the focused car in Gran Turismo mode's used-car lots and new-car
  dealers. It reads the focused menu car and its data, and includes the listing details, car
  specifications, condition where available, and details displayed by the focused menu item.
- A race publisher for live, online, paused, and replay screens. It exports the course, event and
  race status, player place/lap, and state for every car, including position, orientation, velocity,
  speed, engine RPM, controls, lap timing, pit/fuel data where available, and four-wheel telemetry.
  A replay publishes the frame currently shown, including while paused.
- A Settings toggle at **Settings > Disc & saves > This app > Live data publishers**.
- Schema documentation and tests for serialization, atomic snapshot writing/clearing, opt-in
  behavior, and race update cadence.

GT4R does not serve the webpage or open an HTTP listener. The companion app reads these files and
serves its own localhost page. No disc image or player-specific data is included in a package.

## Main code locations

| File | Responsibility |
| --- | --- |
| `src/gt4r/app/live_publishers.h` / `.cpp` | Snapshot data types, JSON serialization, opt-in lifecycle, atomic writes and cadence. |
| `src/gt4r/app/app.h` / `app.cpp` | App ownership, configuration, and orderly shutdown. |
| `src/gt4r/app/sale_car_publisher.h` / `.cpp` | Focused dealer-car extraction. A used lot's focused `Item` row (including numbered rows) provides the selected car through `gcar`; new-car pages use their `CarFace`. |
| `src/gt4r/app/screen_menu_viewer.cpp` | Sale snapshot update cadence and screen lifecycle. |
| `src/gt4r/app/screen_race.cpp` | Race and replay state collection, including paused states and each car's built performance. |
| `src/gt4r/app/screen_online_lobby.cpp` | Lobby grid snapshots, refreshed on local or remote member-record changes. |
| `src/gt4r/net/lobby.cpp` / `src/gt4r/net/car_choice.cpp` | Member change tracking and the as-raced lobby car figures. |
| `src/gt4r/app/race_world.h` / `.cpp`, `src/gt4r/sim/showroom.h` / `.cpp` | Current race performance from the session's built equipment and condition. |
| `src/gt4r/app/screen_settings.cpp` | Publisher toggle and output path display. |
| `tests/test_live_publishers.cpp` | Serialization, file lifecycle, online-lobby snapshot, used-lot extraction, and tuned-session performance tests. |
| `docs/PUBLISHERS.md` | Companion-facing filenames, schemas, fields, units and update behavior. |

## Testing performed

- RelWithDebInfo targets `gt4r` and `gt4r_tests` built with MSVC 2022; all eight publisher-specific
  tests passed against the provided SCUS-97328 v1.01 disc. `gt4r.exe --version` reports GT4 Revisited
  0.2.0 / engine 0.9.4.
- All ten `net_lobby` tests passed, including changes to members' car records.
- The latest full-suite run preceded the lobby-publisher update: **799 run, 70 skipped, 13 failed
  checks**. All 13 failures were in `input_two_simulated_devices` and `input_simulated_devices`,
  where SDL reported a connected PS4 Controller. The full suite was not rerun for this addition.
- Prologue and other-release disc-dependent tests were skipped because those disc images were
  unavailable.

The focused used-lot extraction, tuned-session performance calculation, and lobby JSON format were
tested against the provided SCUS-97328 v1.01 disc. No interactive two-client lobby was run.

## Windows package produced

The Windows Release package is at `dist/gt4r-windows-x64.zip`. It contains the app and `gt4tool`,
SDL and ANGLE runtime DLLs, required third-party notices and font licenses, the player guides, and
this publisher schema documentation. The zip is in the ignored `dist/` folder and is not included
in source control.

SHA-256:

```text
1322E5B50CE3135CB0DAA1D46075F451A0795D7ED1023C371970CAEA72F10442  gt4r-windows-x64.zip
```

To try the publisher output, extract the package, run `gt4r.exe`, choose a disc, and enable the
publisher setting. By default the snapshots are under
`%APPDATA%/GT4Revisited/GT4Revisited/publishers/`; the app's **Data folder** setting shows the
exact active location. `GT4R_DATA_DIR`, `RECOMPLAUNCHER_DATA`, or `portable.ini` can choose another
data folder.
