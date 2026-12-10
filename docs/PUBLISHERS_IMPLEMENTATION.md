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
- A persistent recent-races history. Each player finish appends one run to `recent-races.json`, a
  50-slot ring that reloads at startup, preserves history when both publishers and uploads are off, and
  replaces the oldest slot when full. It records race results, lap times, as-raced performance,
  installed parts, tuning settings, and run statistics without track-position telemetry. It records
  online races and local split-screen battles as multiplayer runs.
- Optional uploads to one configured home server. Race history continues to post to `/api/races`;
  live GT4 save state is sent to `/api/status`, `/api/garage`, and `/api/events` as independently
  acknowledged snapshots. Each endpoint retries with its own backoff and unchanged snapshots are
  suppressed by a persisted content hash.
- A live save-state snapshot builder. It reads the active Runtime's save, obtains names and event
  definitions through the existing SaveEditor read path, and serializes status, garage, licenses,
  and every event without starting a second game runtime.
- A Settings toggle at **Settings > Disc & saves > This app > Live data publishers**.
- Schema documentation and tests for serialization, atomic snapshot writing/clearing, opt-in
  behavior, race update cadence, address parsing, and HTTP success/error responses.

GT4R does not serve a webpage or open a network listener. The companion app can read local files;
the optional uploader makes outbound HTTP requests only after the player enters an address. The
requests include a stored client ID, the configured online name, game version, and the relevant save data.
No disc image or player-specific data is included in a package.

## Main code locations

| File | Responsibility |
| --- | --- |
| `src/gt4r/app/live_publishers.h` / `.cpp` | Snapshot and recent-history data, JSON serialization, opt-in lifecycle, atomic writes and cadence. |
| `src/gt4r/app/app.h` / `app.cpp` | App ownership, configuration, and orderly shutdown. |
| `src/gt4r/app/race_history_upload.h` / `.cpp` | One background upload request at a time; the main thread applies completed acknowledgments and retry timing. |
| `src/gt4r/app/save_snapshot.h` / `.cpp` | Read-only extraction and JSON serialization of the live save's status, garage, and event records. |
| `src/gt4r/app/snapshot_upload.h` / `.cpp` | Snapshot request worker; per-endpoint hashes and retry timing stay in `App`. |
| `src/gt4r/net/race_upload.h` / `.cpp` | Numeric address parsing and bounded generic HTTP POST transport for JSON. |
| `src/gt4r/app/sale_car_publisher.h` / `.cpp` | Focused dealer-car extraction. A used lot's focused `Item` row (including numbered rows) provides the selected car through `gcar`; new-car pages use their `CarFace`. |
| `src/gt4r/app/screen_menu_viewer.cpp` | Sale and save snapshot update cadence and screen lifecycle. |
| `src/gt4r/app/screen_race.cpp` | Race and replay snapshots; one-time finish capture and lap/performance-stat collection for recent races. |
| `src/gt4r/app/screen_split.cpp` | Local split-screen battle finish capture and both players' results. |
| `src/gt4r/app/recent_race_data.h` | Shared raw equipment, installed-part, and tuning-setting serialization for recent entries. |
| `src/gt4r/app/screen_online_lobby.cpp` | Lobby grid snapshots, refreshed on local or remote member-record changes. |
| `src/gt4r/net/lobby.cpp` / `src/gt4r/net/car_choice.cpp` | Member change tracking and the as-raced lobby car figures. |
| `src/gt4r/app/race_world.h` / `.cpp`, `src/gt4r/sim/showroom.h` / `.cpp` | Current race performance from the session's built equipment and condition. |
| `src/gt4r/app/screen_settings.cpp` | Publisher toggle, upload address, status, and output path. |
| `tests/test_live_publishers.cpp` | Serialization, file lifecycle, 50-entry ring wrap/reload/update, online-lobby snapshot, used-lot extraction, and tuned-session performance tests. |
| `tests/test_race_upload.cpp` | Numeric address parsing and loopback HTTP request/response tests. |
| `tests/test_save_edit_disc.cpp` | Disc-backed save snapshot fields, labels, and event completion. |
| `docs/PUBLISHERS.md` | Companion-facing filenames, schemas, fields, units and update behavior. |
| `docs/GAME_STATE_SERVER.md` | Receiver contract for the three save-state endpoints. |

## Testing performed

- Configured and built the RelWithDebInfo `gt4r` and `gt4r_tests` targets with MSVC 2022.
- The full no-disc suite ran **386 tests, skipped 496, and had 0 failed checks**. This includes
  loopback HTTP tests for both the race and game-state paths.
- The GT4 and Prologue disc images were not present at the configured paths, so the disc-backed
  save-snapshot and race-capture checks could not run.

No disc-backed save-snapshot or recent-race capture, live Tailscale server, or interactive
two-client lobby was run in this environment.

## Package build

No distribution package was built for this change, and `dist/gt4r-windows-x64.zip` was not
refreshed. The current development executable is `build/RelWithDebInfo/gt4r.exe`. To try uploads,
enter the server IP under **Settings > Disc & saves > This app > Home server uploads**. By default
snapshots are under
`%APPDATA%/GT4Revisited/GT4Revisited/publishers/`; the app's **Data folder** setting shows the
exact active location. `GT4R_DATA_DIR`, `RECOMPLAUNCHER_DATA`, or `portable.ini` can choose another
data folder.
