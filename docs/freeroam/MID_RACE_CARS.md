# Cars changing in a running race

Status: implemented. Join-in-progress and changing a player's car in a running free-roam room are
Stage 1, steps 2 and 3, of [README.md](README.md). The shared engine's open-race admission is generic;
GT4 enables it only for free-roam rooms. Local reset, teleport, and the minimal HUD remain as described
in [README.md](README.md).

## The seat and per-car state

A seat's index is also the car's index in the local simulation, race flow, world and per-car arrays.
`NetRace::seats()` maps that world order to the room's grid order. The existing seats stay in place;
`NetRace::append_seat` adds a new final room seat and `replace_seat` keeps the same index.

`sim::Session` keeps its contiguous engine records, collision buffers and published states beside
the per-car `CarData`. `append_car` builds one new GT4 entry through a single-entry session, appends
each store and rebuilds collision bodies and pair tables. `replace_car` rebuilds from the selected
entry and restores only the old record position and heading. `Session::solo` copies the selected
`CarData` into a one-car prediction session.

`RaceFlow` keeps each car's crossings and running order. `RaceWorld` owns visuals, moving parts,
drivers, map entries and sound; it prepares a changed visual asynchronously, uploads it on the main
thread and applies changes between steps. `NetField` creates a new prediction from the car's solo
session and ignores snapshots already in flight from its previous model.

### Engine admission

`Settings::open_race` is off by default. GT4 sets it only for free-roam rooms. Protocol 7 accepts a
Hello during `Racing` only when that setting is on; `Loading` and a full session still reject joins.

The engine's race phases are set by three messages, and each one reaches everybody:

- `load()` (`start_load`, around line 1856) sets the host to `Loading`, clears every remote state
  (`remotes_.clear()`), resets every player's loaded flag, and broadcasts `Load` with the course, the
  laps, and the grid to every connection. A client that receives it clears its own remote states and
  sets `Loading` (session.cpp, lines 1598 to 1611).
- `go()` moves everyone to `Racing` at the start moment.
- `lobby()` moves everyone back to `Lobby`.

`load()` resets the room's remote states and ticks, so it remains refused during `Racing`. Instead,
`Session::admit` sends a `Roster` before a private `Load` and `Go` to the joiner. Existing players
receive the reliable `Seat` event after the roster; their simulation and race clock are not reset.

### Alternatives that do not provide in-place changes

**Restart the race for everyone when someone joins or changes car.** The world is rebuilt from the
roster, which the code can already do (`restart_world` plus a new `Load`). But every machine then
loses its position, speed, tire wear, and fuel unless each car is re-seeded at its last state, and
the whole room pauses while the race loads. Re-seeding is also not free: it needs the pose
placement that exists only for the pit box (`Session::place_standing`) and a velocity to be set
with it. The result is a visible restart on every join, which the step's wording rules out ("keep
the session alive" and "in place").

**Reserve placeholder seats when the race starts.** The room could start with six seats, empty
ones carrying a stand-in car. The problem is the model. A remote car's prediction runs on the
receiver's own build of the owner's car (the digest check in `docs/specs/net.md`), so a seat holding
the wrong model predicts the wrong car, and the owner's car model must still be built into that seat
when the owner arrives. Placeholders therefore need the same operation as a car change, and they
add the cost of building cars that may never race, plus visible stand-ins in the places and on the
map.

**Rebuild only the simulation, keeping the visuals.** `restart_world` already does that. It still
starts the cars from their starting places, so it has the same loss of state as a full restart and
gives a joiner no seat.

Neither alternative provides a car in a new seat and a same-seat model replacement without resetting
the other cars.

### The room clock

Remote prediction compares each state with the receiving machine's race clock (`docs/specs/net.md`,
"The prediction"). On a late `Go`, `NetRace` records the elapsed room steps as `clock_base` and adds
that offset to local flow time for sent snapshots, prediction and service events. The joiner's
three-second ghost begins at its join time rather than the room's original start.

### Constraints the design has to respect

- **Mod car packages move only in the lobby.** The engine's package transfer is paced to run only
  when the session is in its lobby (`pump_transfers`, session.cpp, around line 2100). A joiner whose
  car is a mod car this room lacks cannot have the package during a race. The host rejects a join or
  swap whose car cannot be built and validated on the room's machines.
- **Car records travel during a race.** `set_car_info` has no phase check, so a car change can be
  published to the room while racing. The lobby's `poll` returns early during a race, but publishing
  does not go through `poll`, so the record still goes out.
- **Online races are not recordable.** A race with a remote car cannot be saved as a replay
  (`RaceWorld::recordable`), so a room that admits joiners does not change the replay format.

## Implementation

The running-race operations update every layer at a frame boundary.

### 1. Simulation: build one car, add it, replace it

- `Session::append_car` builds the new entry through the same single-entry constructor path used for
  a race start, appends the grouped and contiguous per-car data, and rebuilds collision bodies and
  pair tables. `car_storage_consistent()` checks the vectors stay aligned.
- `Session::replace_car` rebuilds from the new entry and keeps only the old record position and
  heading. It resets velocity, angular motion, wheel state, fuel and other running state; the new
  condition block supplies the odometer and garage condition. The collision bodies and pair tables
  are rebuilt.
- These running operations are supported on GT4 sessions. `Session::CarData` groups the context
  copied by `solo`, while engine records, collision buffers, and published `CarState`s remain
  contiguous for their existing APIs.

### 2. Race flow: add a record

`RaceFlow::append_car` adds a record at the car's current course position and orders it with the
running cars. `replace_car` retains crossings and timing while rebasing the replaced car's current
course position. The room only enables admission in free roam, which has no finish condition.

### 3. Race world: visuals, motions, drivers, the map

- Adding or replacing a car gets its visual from the model's decode, which runs on a worker, and the
  upload runs on the main thread. The swap happens at a step boundary, so no frame draws a half-built
  car.
- A car's motion, its driver figures (`moving_driver`), and its entries in the map and the place
  list are created with it, and removed with it when a car is replaced.
- The race sound follows the car list; `RaceSound` can append or replace one car's sound.

### 4. Net: seats

- `NetRace` appends a seat at the next free index and replaces a
  seat's car. A seat keeps its index on replacement, so the other seats, the flow, and the world do not
  move.
- `NetField` adds a remote car (`set_posed`, then a prediction attached from the
  new car's solo session) and to replace one (a new solo session, a fresh `RemoteCar`, and a ghost
  until its first state arrives, which is the existing "no state yet" rule).
- A joiner's elapsed room steps form its `clock_base`; snapshots, predictions and service timings
  use the room clock. Its initial three-second ghost is measured from its own join time.

### 5. Engine: admit a joiner to a running race

All of this is generic and belongs in the shared engine's documentation as well.

- `Settings::open_race` is carried at the end of the settings message and is off by default. Protocol
  7 adds the reliable `Seat` message.
- The Hello check accepts a joiner while the session is `Racing` and `open_race` is set. It still
  refuses while `Loading` (a joiner would miss the start), and it still refuses when the session is
  full.
- On admission during `Racing`, the host sends the joiner its `Load` (course, laps, and the grid,
  with the joiner's seat in it) and then its `Go` (the room's start moment), both addressed to that
  connection. Nobody else receives a `Load`, so nobody's race resets.
- The host broadcasts a new reliable message, `Seat`, that names the joiner and its seat index. The
  existing players use it to append a seat. Each client handles it as an event, like `Roster`.
- The room's `load()` is refused while a race runs, so a room runs one race at a time, as today.

Each piece is checked by a loopback test in `tests/test_net_session.cpp`: an admitted joiner gets
`Load` and `Go` and no other player does, a joiner is still refused without `open_race` and while
`Loading`, and states flow both ways after the join.

### 6. Lobby and room

- A joiner builds its race from the `Load` it receives, using the room's records (`Lobby::on_event`,
  the `Load` case, `src/gt4r/net/lobby.cpp`). A seat without a car record is an error, not a skipped
  car, once joins exist.
- A player already in a race learns of a joiner from `Seat`, reads the joiner's record from the
  session's car info, validates it, prepares the visual, and appends the seat.
- A car change is published as a changed record. Each receiver validates it against the room's
  limits; the owner and peers replace the same seat while keeping its index.
- A joiner's car model is decoded before its seat is shown, so the first frame of a joiner does not
  wait on a decode. Where that cannot be arranged, the joiner appears after its model is ready.

### 7. Tests

- Simulation: an appended car's parameter block equals the block a session built with that car from
  the start produces; the existing cars' states do not change when a car is appended; a replaced car
  keeps its pose.
- Race flow: an appended record is ordered by its place; a replaced record keeps its crossings.
- Net: a joined seat's ghost reasons follow the existing rules; a replaced seat's prediction uses
  the new car's solo session.
- Engine: the loopback tests above.
- Two copies of the app, one joining a running free roam, directly and through a relay server
  (in the style of the existing `net_race_six_cars` test).

## Verification and remaining check

Focused engine, race-flow and simulation tests cover admission, room-clock alignment, appended and
replaced state, and the vector-size invariant. The remaining end-to-end check is two app copies joining
and swapping cars directly and through a relay; see `CLAUDE.md` for the full-suite policy.

## Settled behavior

- A replacement keeps only position and heading. Velocity, angular velocity, wheel state and all
  other running values reset; the selected car's condition block supplies its garage condition.
- At most six players may be active. A departed player's seat and player ID remain reserved until
  the room returns to the lobby; seat indices are append-only up to the race field limit.
- Each copy decodes a join or replacement visual on a worker and adds it only when ready, at a step
  boundary. A joiner waits for a clear spawn among the grid, pit stops and road positions.
