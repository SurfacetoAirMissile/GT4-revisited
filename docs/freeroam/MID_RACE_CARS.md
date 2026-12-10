# Cars changing in a running race

Status: design. Nothing described here is implemented yet. It is the work behind Stage 1, steps 2 and
3, of [README.md](README.md): a player joins a free roam that is already running, and a player changes
the car he drives without leaving it.

## Why the refactor is necessary

### What the step asks for

Step 2 wants a client to join a session that is already racing, with a spawn it can have and the
room's cars and specs sent over the reliable channel. Step 3 wants a player to open his garage, pick
another car, and have every other machine rebuild that player's car in place, with the session
kept alive.

Both come down to one operation: a car that did not exist when the race started has to appear in
the running race on every machine, and a car that exists has to change model while the race goes
on. Today nothing can do either. The rest of this section shows where the current code fixes the
set of cars, and why the obvious workarounds do not hold.

### A race's cars are fixed when it starts

Every layer builds its per-car state once, from the list of cars the race starts with.

**The simulation.** `sim::Session` builds every car in one pass over the entries in its constructor
(`src/gt4r/sim/session.cpp`, the loop from line 184 to about 275). Each car's parameter block, spec,
equipment, layout, speed tables, driver aids, and start counters are filled in that loop. The
collision bodies are sized after it (`bodies_.resize`, line 275), and the pair tables that decide
which bodies can touch are computed once (`collide::pair_tables`, line 281). The per-car state is
spread over more than twenty parallel vectors declared in `src/gt4r/sim/session.h` (lines 417 to
486): `cars_`, `bodies_`, `body_cars_`, `extra_`, `gx_`, `layouts_`, `speed_tables_`, `driver_aids_`,
`driver_grip_`, `mail_`, `wheel_options_`, `hold_heading_`, `line_heading_`, `start_counters_`,
`pace_kmh_`, `specs_`, `equipment_`, `blocks_`, `states_`, `back_`, `posed_`, `shown_`, and others.
Nothing in the session resizes these after construction, and nothing has a call that adds a car.

**The one-car prediction.** A remote car is predicted by `Session::solo`
(`session.cpp`, from line 1298), which builds a second session with one car and copies that car's
per-car state from the main session, one vector at a time: about twenty copies, each written by hand.
Any new per-car member has to be added to the constructor, to `solo`, and to every place that
reads it. That mirroring is already the most error-prone part of the simulation, and it is the
part a car change touches most.

**The race world.** The app builds the car visuals before the race starts. Visuals are keyed by
model, so cars that share a model share one visual (`visuals_by_model`), and the decode of each
model is handed to a worker thread through a job list (`CarVisual::make_unuploaded` in
`src/gt4r/app/race_world.cpp`, around line 162, and `jobs.take` around line 400). The loop that
assembles the cars (around lines 396 to 445) pushes one entry per car into `car_visuals_`, the
motions, and the drivers. The world's rebuild path, `restart_world`, calls `build_simulation` and
then reuses the visuals as they are, so a rebuild cannot change a car's model either.

**The race flow.** `RaceFlow::begin(setup, cars)` sizes its per-car records from the car list it is
given (`src/gt4r/race/race_flow.cpp`, from line 50). Crossings, laps, finish order, and places are
indexed by car. There is no call that adds a record.

**The net layer.** A race's seats are fixed when `NetRace` is constructed: `seat_order` maps the
lobby's car list to seats, and `NetRace::standing_` holds one entry per seat
(`src/gt4r/net/net_race.cpp`, lines 19 to 33). `NetField` builds one remote car per seat from the
car info it is given, posing it and attaching a prediction (`src/gt4r/net/net_field.cpp`, lines 19
to 31). A seat's index is also the index of that car in the simulation, in the flow, in the world,
and in every per-car array above. Adding a seat means adding one to every one of those lists in
step, on every machine.

### The engine does not admit a joiner into a running race

The shared engine's `Session` refuses a joining player while a race runs. In the host's Hello
handler (`engine/gt3r/src/net/session.cpp`, line 1281) the rejection is "a race is running", and the
check is `phase_ != Phase::Lobby`.

The engine's race phases are set by three messages, and each one reaches everybody:

- `load()` (`start_load`, around line 1856) sets the host to `Loading`, clears every remote state
  (`remotes_.clear()`), resets every player's loaded flag, and broadcasts `Load` with the course, the
  laps, and the grid to every connection. A client that receives it clears its own remote states and
  sets `Loading` (session.cpp, lines 1598 to 1611).
- `go()` moves everyone to `Racing` at the start moment.
- `lobby()` moves everyone back to `Lobby`.

A state's tick is checked against the newest one kept for that player, and the engine's own comment
says ticks "restart with each Load" (session.cpp, around line 1210). So a second `Load` is a reset of
the whole room, not a message to one player.

This means a joiner cannot be admitted by calling `load()`: that would reset every machine's race,
and the others would need a fresh start. It also means the engine must be able to admit a joiner
during `Racing` with a `Load` and a `Go` addressed to that joiner alone, while the others receive a
new kind of message that adds a seat and changes nothing else.

### Workarounds that do not hold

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

So the operation is needed in every layer: add a car to a running race, and replace a car's model in
place, each on every machine, without resetting the others.

### The clock has to match

A remote car is predicted up to the receiving machine's race clock, using the owner's newest state
(`docs/specs/net.md`, "The prediction"). A state from ahead of that clock waits, and an older car is
held. Both comparisons use the room's clock, which started with the race.

A joiner's race starts at its own zero when it loads. Its states must therefore carry the room's
clock, not its own, or every other machine would hold or wait on them. The joiner's clock needs a
base: the room's clock at the moment it joins. Its start ghost (`kStartGhost`, three seconds in
`net_field.cpp`) and any other timing based on the race's start must also count from the joiner's own
join, or a joiner would skip them.

### Constraints the design has to respect

- **Mod car packages move only in the lobby.** The engine's package transfer is paced to run only
  when the session is in its lobby (`pump_transfers`, session.cpp, around line 2100). A joiner whose
  car is a mod car this room lacks cannot have the package during a race, so such a car cannot be
  admitted or swapped to mid-race. The rule has to say so, rather than fail silently.
- **Car records travel during a race.** `set_car_info` has no phase check, so a car change can be
  published to the room while racing. The lobby's `poll` returns early during a race, but publishing
  does not go through `poll`, so the record still goes out.
- **Online races are not recordable.** A race with a remote car cannot be saved as a replay
  (`RaceWorld::recordable`), so a room that admits joiners does not change the replay format.

## What changes

The work follows the layers above, from the bottom up.

### 1. Simulation: build one car, add it, replace it

- Move the constructor's per-car body into a function that builds the car for an entry at index
  `i`, and a function that appends a car: it grows every per-car member by one and builds the new car
  with that function. The constructor becomes a loop over the append function. The loop and the
  append then share one code path, which removes the case where a new member is sized in only one
  of them.
- Replace a car: rebuild index `i` from a new entry, and keep the car's physical state (position,
  heading, velocity, angular velocity, wheel state). Fuel, tire wear, and the odometer come from the
  new car's condition block (`Entry::condition`), not from the old car. The collision bodies and pair
  tables are rebuilt after either operation.
- `solo` copies the per-car state from the main session. Either it keeps the hand-written copies and
  gains the new members, or the per-car members are grouped in one struct so that one copy covers
  them all. The grouping is the more robust choice, but it touches most of `session.cpp`, so it is a
  separate step with its own review.
- An invariant test: after any append or replace, every per-car member has the same size.

### 2. Race flow: add a record

`RaceFlow` gains an operation that appends a car record, placed by the car's current position on the
course, and a replace that keeps the record. Free roam has no laps, times, or results, so the new
record only needs to be sized and ordered. Races with laps do not admit joiners (a room rule), so
the lap logic for an added car is not needed in this step.

### 3. Race world: visuals, motions, drivers, the map

- Adding or replacing a car gets its visual from the model's decode, which runs on a worker, and the
  upload runs on the main thread. The swap happens at a step boundary, so no frame draws a half-built
  car.
- A car's motion, its driver figures (`moving_driver`), and its entries in the map and the place
  list are created with it, and removed with it when a car is replaced.
- The race sound follows the car list. Which per-car sound inputs need a new voice when a car
  arrives is to be confirmed in `audio::RaceSound` before this step begins.

### 4. Net: seats

- `NetRace` gains an operation to append a seat (its index is the next free one) and to replace a
  seat's car. A seat keeps its index on replacement, so the other seats, the flow, and the world do not
  move.
- `NetField` gains an operation to add a remote car (`set_posed`, then a prediction attached from the
  new car's solo session) and to replace one (a new solo session, a fresh `RemoteCar`, and a ghost
  until its first state arrives, which is the existing "no state yet" rule).
- The clock base (above) is applied to every state a joiner sends and to every timing the joiner
  makes from its own start.

### 5. Engine: admit a joiner to a running race

All of this is generic and belongs in the shared engine's documentation as well.

- `Settings` gains an `open_race` flag. The host sets it, and the settings message carries it at the
  end, so an older reader ignores it. Off by default: nothing changes for races that do not set it.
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
  session's car info, and appends the seat.
- A car change is published as a changed record. A receiver that sees the owner's car change replaces
  that seat's car, after the car passes the room's limits (`car_problem`). The owner rebuilds its own
  car the same way, keeping its pose.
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

## Order of work

1. Engine admission, `Seat`, and the joiner's `Load` and `Go`, with loopback tests. The change is
   inert until a room sets `open_race`.
2. Simulation: the append and replace functions, with the invariant test and the `solo` mirroring
   question settled.
3. Race flow: append and replace.
4. Race world: visuals, motions, drivers, map entries, and the sound check.
5. Net: seats, `NetField` add and replace, and the clock base.
6. Lobby: the joiner's path, car changes in a running room, and the limits check.
7. Step 4's teleport and reset, which need their own pose event on the pit-stop service channel
   (`docs/specs/net.md`, "Service") and can follow once seats work.
8. The full test suite, with two copies of the app.

Each step ends with the full suite passing, so a partial state never reaches a merge.

## Open questions

- **Grouping the per-car state.** Grouping `session.cpp`'s per-car members into one struct removes the
  mirroring in `solo`, but it changes most of the file. Do it as part of step 2, or keep the hand-written
  copies and add a test that fails when a member is missed?
- **What a swapped car keeps.** The proposal: position, heading, and velocity carry over; fuel follows
  the room's fuel option; tire wear and the other condition values come from the new car's garage
  record. The alternative is to keep the old car's wear. The first is simpler and matches what a
  garage car brings to a race.
- **The seat cap.** The lobby caps a room at six players (`kMaxLobbyPlayers`). A running room then has
  at most six seats, and a seat that a player leaves stays in the race as a retired car until the room
  ends. Is that acceptable for free roam, or should a leaver's seat be reused by the next joiner?
- **The joiner's decode.** Decoding a joiner's car on the existing machines can cost a frame or more.
  Prefetching on the lobby, when the car record arrives, avoids it. Is prefetching worth the extra
  state, or is a short wait for the joiner acceptable?
