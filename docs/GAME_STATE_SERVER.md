# GT4R game-state upload: server contract

This document defines the three current-save endpoints used by GT4R's optional home-server
uploader. Race history remains on `POST /api/races`; its receiver contract is in
[RACE_HISTORY_SERVER.md](RACE_HISTORY_SERVER.md).

## Transport and delivery

GT4R sends UTF-8 JSON with `Content-Type: application/json` over plain HTTP to the numeric address
and port entered in **Settings > Disc & saves > This app > Home server uploads**. The default port
is 47650. IPv4, IPv6, and an address with a custom port are supported. The client does not follow
redirects, and accepts any HTTP 2xx response as an acknowledgment.

The three requests are independent:

| Request | Schema | Top-level data field |
| --- | --- | --- |
| `POST /api/status` | `gt4r.status-snapshot.v1` | `status` |
| `POST /api/garage` | `gt4r.garage-snapshot.v1` | `garage` |
| `POST /api/events` | `gt4r.events-snapshot.v1` | `events` |

The current state is sampled from the live GT4 menus about every 30 seconds. Only a section whose
content changed is sent. The latest body is retained in memory while the game runs; unsuccessful
requests retry in the background with exponential backoff up to 15 minutes. A snapshot's SHA-256
content hash is saved in `config.ini` after a 2xx response, so unchanged sections are not resent
after a restart. A failed section does not block the other two. The server can receive a duplicate
if it accepted a request but its response did not reach GT4R. Treat each request as an upsert, not
an append-only event.

All three documents have this common envelope; each contains only its own section:

```json
{
  "schema": "gt4r.garage-snapshot.v1",
  "client": {
    "id": "91b127cd-4707-4e31-b979-ae499e039527",
    "player_name": "Player1",
    "game_version": "0.2.0"
  },
  "save": {
    "username": "GT4R",
    "garage_key": 123456789,
    "garage_serial": 42,
    "day_number": 2453462
  },
  "garage": []
}
```

Use `(client.id, save.garage_key)` as the save identity and the server's receipt time to order
updates. `garage_serial` is useful to inspect alongside the snapshot but is not the primary key.
`client.id` is a persistent per-data-folder identifier, not a credential. `player_name` is the
configured online name and is neither unique nor authenticated. `save.username` is the name on the
GT4 save. Do not treat either name as trusted identity.

## Status

`status` is an object containing:

| Field | Meaning |
| --- | --- |
| `username`, `credits` | Name and current credits in the save. |
| `completion_permille`, `completion_percent` | GT mode's completion figure. The percentage is permille divided by ten. |
| `aspec_points` | A-spec points from the game's status calculation. |
| `win_ratio_percent` | First-place finishes divided by all finished races, as a percentage; zero before any finish. |
| `race_wins`, `races_finished`, `races_not_finished` | Finish counts. |
| `finishes_by_place` | Six counts, ordered first through sixth. |
| `aspec_distance_m`, `bspec_distance_m` | Saved A-spec and B-spec mileage in meters. |
| `total_prize_money`, `total_prize_cars` | Lifetime prize totals. |
| `day_number`, `days_elapsed`, `date` | Game calendar day, days since the new game's first day, and `YYYY-MM-DD`. |
| `bspec` | The game's `skill`, `machine`, `course`, and `battle` figures. |
| `licenses` | Each license category's code, display name, held state, medal counts, and its tests. A test has its code/name, medal (`none`, `bronze`, `silver`, or `gold`), and `best_time_ms` (`null` when unset). |

## Garage

`garage` is an array containing every occupied garage slot. Cars have stable `label` and readable
`name`, zero-based `slot`, `driven`, `paint_index`, `power_ps`, display power and unit,
`weight_kg`, `acquired_day`, `odometer_m`, an odometer in the game's selected unit and its
`odometer_unit`, plus `no_wear`, engine state (`new`, `run_in`, or `worn`), oil/dirt/body condition
percentages, and active settings `sheet`.

## Events

`events` is an array of event lists, each with a readable `name` and an `events` array. Every event
has a stable `code`, display `name`, difficulty `level` (empty if unavailable), `championship`,
`entered`, `completed`, and `won` flags, `series_place`, prize-car label and name where present,
`prize_waiting`, and its `races` array. `completed` means a non-championship event has a result
record for every race, or a championship has a series result. `won` follows the game's event record
rule (first place for a single event; championship record for a series). Each race contains its
stable race `label`, readable course `name`, `best_place`, and `aspec_points`. Places are one-based;
no classified result is `null`.

## Network scope

Requests are outbound only. GT4R opens no listener and uses no login or token. Because the data
includes a save name, credits, garage, licenses, and event results, expose the receiver only on a
trusted private network if it should not be public.
