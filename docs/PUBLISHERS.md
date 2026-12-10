# Live publishers

Live publishers export the current sale-car selection and race state as JSON snapshots for a
companion app. They are off by default. Turn **Settings > Disc & saves > This app > Live data
publishers** on to enable them.

For code locations and the implementation/test record, see
[PUBLISHERS_IMPLEMENTATION.md](PUBLISHERS_IMPLEMENTATION.md).

The files are in the GT4R data folder's `publishers/` directory:

| File | Active while |
| --- | --- |
| `used-car.json` | A car is focused in a Gran Turismo mode used-car lot or new-car dealer. |
| `race.json` | A race state or an active online battle lobby is available. |
| `recent-races.json` | Contains the persistent history of the player's last 50 finished runs. |

The files are complete current-state snapshots, not event logs. GT4R writes a temporary sibling
file and renames it over the snapshot, so readers do not observe a partially written document.
Active race snapshots are refreshed at least once per second; race-state transitions write sooner.
Online lobby snapshots are refreshed once per second and rewritten immediately when a local or
remote member record changes. Leaving the relevant screen writes `active: false`. Enabling
publishers and orderly shutdown also write inactive snapshots. `updated_at_unix_ms` is the Unix
time in milliseconds of the last write; a companion should use it to recognize a file left behind
by a crash.

`recent-races.json` is a persistent ring of completed runs, not a current-state snapshot. It is
written while **Live data publishers** is on or a **Home server uploads** address is set. Turning
both off stops new entries and leaves the existing history intact. The file always has 50 `races`
slots; empty slots are `null`.
Slot 0 receives race 1, slot 1 race 2, and so on; race 51 replaces slot 0. `total_races` is the
monotonic entry number, and `next_slot` is the next slot to be replaced. `race_number` and `slot`
on each entry let a reader order the wrapped history. `finalized` is false while additional race
results may still be added; true entries are ready to upload. If the game restarts with a false entry,
it marks that saved result finalized because it can no longer be updated. Entries from before this
field existed are treated as finalized. The file is loaded when either setting enables history.

## Sale-car snapshot (`gt4r.sale-car.v1`)

The top level has `schema`, `updated_at_unix_ms`, `active`, and—when active—`vendor`, `sale_type`,
and `car`. `vendor` is `used_car_lot` or `new_car_dealer`; `sale_type` is `used` or `new`.

`car` contains the stable `label`, display `name`, model, maker, country, category, drivetrain,
year, selected paint, credit price, exact odometer in meters (used listings), and available
condition values. `specifications` contains named technical details from the car data. The
`displayed_details` list contains the named values shown by the focused menu item, in the menu's
language. Price display and specification strings follow the game region and selected units;
machine-facing fields such as `price_credits` and `odometer_m` remain numeric.

Values come from the open disc, active mods, menu selection, and current game state. Fields that
are not available are `null`, empty, or omitted as appropriate; they are not guessed from a
different release.

## Race snapshot (`gt4r.race.v1`)

The top level includes `schema`, `updated_at_unix_ms`, `active`, `mode`, `sequence`, `course`,
`event_label`, `paused`, `started`, `finished`, `player`, lap/time values, `lobby`, and `cars`.
`mode` is `live`, `online`, `online_lobby`, `replay`, or `demonstration`. A replay reports the frame
currently shown, also when playback is paused. The player is car index 0 in a race; `player.place`
and `player.lap` are the current race-flow values.

For `mode: "online_lobby"`, `cars` is empty and `lobby.grid` contains the current players in host
grid order; `lobby` also contains the round, course, host rules and limits. Grid entries include
player identity, connection/readiness state, blocked status, and each player's selected car and
settings (transmission, aids, tire choice, and steering-device kind). `build_digest` identifies the
built car; mod-car package metadata is included when present. Garage cars include their equipment
and condition records as lowercase hex (`0x178` and `0x20` bytes respectively); `performance`
contains the built power, torque, and weight figures when available. The grid snapshot is written
when a lobby member record changes, including when the local player chooses a car or a remote
player's updated car record arrives.

Each car entry includes its label, name, grid and current place, lap/crossing progress, finish and
lap times, position/orientation/velocity, speed, engine RPM, gear, applied throttle/brake/steer,
contact state, fuel when available, pit state, and four wheel records. Position and wheel centers
are in course-space meters; velocity and speed are meters per second; orientation vectors are
unitless; steering and wheel angles are radians; fuel and tank capacity are liters. Wheel wear is
the simulation's signed wear level when available. Replay-only states omit live-only fuel, pit and
wear values where they cannot be reconstructed for the shown frame.

`performance` reports the race-built car's peak `power_ps` and `torque_kgfm`, their `power_rpm` and
`torque_rpm`, setup `weight_kg`, and current simulation `mass_kg`. These values use the car's
installed equipment and engine condition, not just its catalog row. They are available for GT4
simulation cars, including AI entrants and other GT4R online players' cars; otherwise `performance`
is `null`.

## Recent-races history (`gt4r.recent-races.v1`)

The root has `schema`, `updated_at_unix_ms`, `capacity` (50), `total_races`, `next_slot`, and a
fixed 50-element `races` array. Every entry records one player finish in singleplayer, online play,
or a local split-screen battle. In split-screen battles, Player 1 is the recorded player and both
players' results are included. Replays, demonstrations, attract runs, and the camera editor are not
races in this history. `event_kind` contains the run's sequence label (for example `single_race`,
`license`, `mission`, `time_trial`, `freerun`, or `split_battle`) so a reader can filter it; `mode`
is `singleplayer`, `online`, or `split_screen_multiplayer`.

Each entry includes its event and course labels, field size, scheduled laps, start type and hold,
B-spec flag, time limit and available race rules. `result` contains the player's finish status and place,
total time, laps completed, best lap, and `lap_times_ms`. `average_lap_ms` is the total finish time
divided by laps completed; it is `null` when the run has no completed lap. `cars` contains the
result and as-raced performance figures for each entrant, including online player names when
available.

`player_car` records the player's car as entered: label, name, paint, transmission, aids, steering
device and wheel settings, starting and ending tire kinds, equipment, condition and as-raced
performance. The equipment has the full
`equipment_hex` record, a list of installed parts, and the settings decoded from that record. For
parts with a disc default available, `changed_from_stock` says whether the installed part differs
from that default; it is `null` if it cannot be checked. The part list identifies installed part
labels from the active database when available. It does not duplicate the car's stock specifications.
Performance contains the race-built power in PS and BHP (`power_bhp` = `power_ps` × 0.98632), torque,
peak rpm, weight and mass. Garage condition is preserved as hex at the start and end of the run.

`performance` contains run totals and measurements available from the simulation: distance, top and
average speed, peak engine rpm and lateral g, throttle and brake shares, contact counts and impulses,
fuel and nitrous use, and tire wear at the start and end when the race uses tire wear. `pit_stops`
records the most recent pit-stop lap and tire choices, with `pit_stop_count` giving the total. The
history deliberately contains no car coordinates, orientation, current lap position, or distance
along the course. Times are milliseconds, distances meters, speeds meters per second or kilometers
per hour as named, fuel liters, and lateral acceleration g. Unavailable values are `null` or empty
arrays.

## Server uploads

Entering an address in **Settings > Disc & saves > This app > Home server uploads** opts in to
outbound HTTP uploads. The address and port setting are shared by all uploads. Race history uses
`POST /api/races`; current save state is sent as three independent snapshots:

| Endpoint | Schema | Contents |
| --- | --- | --- |
| `POST /api/status` | `gt4r.status-snapshot.v1` | Career status, completion, points, licenses, mileage and day. |
| `POST /api/garage` | `gt4r.garage-snapshot.v1` | Every occupied garage slot, including readable car names and condition. |
| `POST /api/events` | `gt4r.events-snapshot.v1` | Every event and race, with readable names and recorded completion/results. |

Each snapshot has a `client` object (`id`, `player_name`, `game_version`) and a common `save`
object (`username`, `garage_key`, `garage_serial`, and `day_number`). The endpoint's own section is
named `status`, `garage`, or `events`. Requests are sent only while a Gran Turismo 4 save is active.
The snapshots are refreshed from the live game about every 30 seconds; each endpoint is uploaded
only when its content changes. Failed endpoints retry independently with backoff. They are current
state, not an event log: the server should upsert by `(client.id, save.garage_key)` and use the
server's receipt time to order updates. A lost response can cause the same body to be sent again.

Status reports completion in permille and percent; the win ratio is first-place finishes divided
by all finished races. The six-element `finishes_by_place` array is ordered first through sixth.
`licenses` contains each category's held state, medal counts, and each test's label, name, medal and
best time. Garage entries include the car's stable label and display name, paint, power, weight,
acquisition day, odometer in meters and the selected display unit, condition, and whether it is the
driven car. Event entries include stable codes and display names, `entered`, `completed`, and `won`
flags; championship series place; and each race's label, course name, best place and A-spec points.
`best_place` and `series_place` are one-based; `null` means no classified place.

The receiver contract and example bodies are in [GAME_STATE_SERVER.md](GAME_STATE_SERVER.md).

### Race history (`gt4r.race-upload.v1`)

In **Settings > Disc & saves > This app > Home server uploads**, entering a numeric IP address opts
in to sending race history to that server. Enter an IPv4 address, an IPv6 address, or an address
with a port; the default port is 47650. For an IPv6 address with a custom port, use `[address]:port`.
The game sends `POST /api/races` over HTTP with `Content-Type: application/json`. The request body
has `schema: "gt4r.race-upload.v1"`, a `client` object (`id`, `player_name`, and `game_version`), and
a `races` array using the entries in `recent-races.json`.

The server accepts the complete batch by returning any HTTP 2xx response. A non-2xx response or a
connection failure leaves the batch pending; the game retries later with increasing delays, up to
15 minutes. A successful response advances the local acknowledgment through the greatest included
`race_number`. Requests can be repeated if the response is lost, so the server should de-duplicate
by `(client.id, race_number, finished_at_unix_ms)`. Entering a server uploads the history already
in the local 50-slot ring as well as future races. The ring replaces older entries after 50 runs.

The client ID is a random per-install identifier stored in `config.ini`; `player_name` is the
configured online name. Race entries can include labels and names of other online players. The
upload uses plain HTTP and has no login or token. Use it with a private network such as Tailscale
when the server should not be reachable by other machines. Removing the server address stops future
uploads; local history is kept. This upload is outbound only: GT4R does not open a network listener.
A companion app can still watch the local publisher files and serve its own page on localhost.
