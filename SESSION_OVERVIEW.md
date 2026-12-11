# GT Mode Opponent Pool Overlay

## Worktree

- Branch: `gtmode-opponent-overlay`
- Base: `6902e5d5` (`Create README.md`)
- The `engine/gt3r` submodule is checked out at the commit pinned by this base.

## Feature

On GT Mode's event hall, event information dialog, and selected-race pages, the overlay reports the event's possible AI entrants from the complete race pool. For a championship, it combines the sub-race pools and presents unique `ENEMY_CARS` entries.

- Hidden by default, with only the show-opponents controls visible. The first press opens the compact card: candidate count, race/grid context, average and peak power in the game's selected unit, average PWR in `kg/<power unit>`, tire types, and the event's tire rule.
- Separate two-line `Your vehicle` bar: current power, tire types, and PWR; it updates when the driven car or its record changes.
- Expanded entrant list: sorted by power, with power and weight, individual PWR, tires, and stock/tuning indicators.
- Data comes from the user's disc and active mods. Entrant figures use the pool entry's parts/settings and the existing showroom calculation. Pool reads are cached and entrant calculations are spread across menu frames.

Controls: **R3** or **F2** cycles hidden → compact → full → hidden; **L2/R2** or **PageUp/PageDown** scroll while full. The selected display mode carries between events and is not drawn outside an event.

## Implementation

- `src/gt4r/app/event_pool_overlay.h/.cpp`: event selection, pool aggregation, entrant/player figures, cache, and overlay drawing.
- `src/gt4r/app/screen_menu_viewer.cpp`: overlay lifetime, display, and input handling.
- `tests/test_event_pool_overlay.cpp`: disc-backed championship-pool, vehicle, and event-info checks.
- `CMakeLists.txt`: compiles the overlay and its UI dependencies into the focused test target.

## Verification

- Windows RelWithDebInfo build: `gt4r` and `gt4r_tests` succeeded.
- Focused test: `GT4R_DISC=<US GT4 ISO> build/RelWithDebInfo/gt4r_tests.exe event_pool_overlay` — 1 run, 0 skipped, 0 failed.
- Windows Release build: `gt4r` and `gt4tool` succeeded with shared SDL3 and tests disabled.
- The packaged game was smoke-tested from the extracted archive without a disc; it produced the disc-choice screen.

## Windows package

- Archive: `dist/gt4r-windows-x64.zip`
- Includes `gt4r.exe`, `gt4tool.exe`, `SDL3.dll`, `recomplauncher.json`, documentation, and licenses.
- ANGLE is not included. Vulkan is the primary Windows renderer; without ANGLE, OpenGL ES fallback depends on the system graphics driver.
- Size: 11,189,780 bytes
- SHA-256: `37e9449917d77aa001cff598dd23317669f68036b243b66b9c6f5df8b14678d0`
