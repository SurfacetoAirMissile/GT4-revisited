# GT4R race-history upload: server contract

This document is the complete receiver-side contract for GT4R's optional race-history uploader.
The separate current-save endpoints are documented in [GAME_STATE_SERVER.md](GAME_STATE_SERVER.md).
The server stores completed race records in a shared pool. GT4R only makes outbound requests; it
does not run a listener or host the pool.

## HTTP endpoint

Listen for TCP connections on the address the players enter. The default port is **47650**; a
player can enter a different port after the IP. IPv6 custom-port addresses use `[address]:port`.
The client accepts numeric IPv4 and IPv6 addresses only, not hostnames or URLs.

| Property | Value |
| --- | --- |
| Method and path | `POST /api/races` |
| Protocol | HTTP/1.1 over TCP; plain HTTP, no TLS |
| `Content-Type` | `application/json` |
| `Accept` | `application/json` |
| `Connection` | `close` |
| Request body limit | 16 MiB |
| Authentication | None; no authorization header or token is sent |

The request uses `Content-Length` and does not use chunked transfer encoding. A representative
request begins:

```http
POST /api/races HTTP/1.1
Host: 100.64.0.10:47650
Content-Type: application/json
Accept: application/json
Connection: close
Content-Length: 1234

{"schema":"gt4r.race-upload.v1", ...}
```

The client accepts **any HTTP 2xx status** as acceptance of the entire batch. A `204 No Content` is
recommended; the client ignores the response body and does not read an `accepted_through` value.
Return 2xx only after every race in the request is durably accepted. If only some entries were
stored, return a non-2xx status: otherwise the client will acknowledge the whole batch and will not
retry those races.

Example success response:

```http
HTTP/1.1 204 No Content
Connection: close
Content-Length: 0
```

The client waits up to about three seconds for connection and up to about three seconds for request
I/O and response headers. Network failures, invalid responses, and non-2xx statuses leave the
history pending. It retries with backoff beginning at one minute, doubling up to fifteen minutes;
after a game restart it tries again immediately. A permanent 4xx response is also retried, so fix
the endpoint or request handling rather than relying on 4xx as an opt-out mechanism.

A run is recorded when the local player finishes. The client waits to upload until the entry is
finalized—normally when all entrants finish or the player leaves the race screen. If the game
restarts first, it finalizes the saved entry as-is, so some `cars[]` rows can still be unfinished.

The client does not follow redirects. It reads at most 16 KiB of response headers and does not
require a response body. Keep response headers below that limit.

Because requests are plain HTTP and unauthenticated, expose this endpoint only on a trusted network
such as the players' Tailscale network. The game sends no request until the player enters a server
address in **Settings > Disc & saves > This app > Home server uploads**.

## Request JSON

The body is UTF-8 JSON with one envelope:

```json
{
  "schema": "gt4r.race-upload.v1",
  "client": {
    "id": "91b127cd-4707-4e31-b979-ae499e039527",
    "player_name": "Player1",
    "game_version": "0.2.0"
  },
  "races": [
    {
      "race_number": 12,
      "slot": 11,
      "finished_at_unix_ms": 1796922000000,
      "finalized": true,
      "event_kind": "single_race",
      "mode": "singleplayer",
      "event_label": "Example Event",
      "course": {"label": "tsukuba", "name": "Tsukuba Circuit"},
      "result": {"finished": true, "place": 1, "total_time_ms": 123456}
    }
  ]
}
```

The sample race is abbreviated. Store the complete objects received; the client may add fields in a
future schema version. Reject or route an unsupported `schema` deliberately rather than silently
interpreting it as this version.

### `client`

| Field | Type | Meaning |
| --- | --- | --- |
| `id` | string | Persistent random UUIDv4 for this GT4R data folder/install. It is not a credential. |
| `player_name` | string | Configured online name, trimmed and limited to 16 bytes; defaults to `Player1`. |
| `game_version` | string | Version string of the sending build. |

Use `client.id` to associate records from one install. Do not treat `player_name` as unique or
authenticated. Players can change it, and multiple players can share the default name.

### Race identity and delivery fields

Each object in `races` is one player's finished run. It has:

| Field | Type | Meaning |
| --- | --- | --- |
| `race_number` | integer | Increasing entry number in this local history file. |
| `slot` | integer | Zero-based ring slot, from 0 to 49. Informational; not a global ID. |
| `finished_at_unix_ms` | integer | Unix timestamp in milliseconds, assigned when the entry is first recorded. |
| `finalized` | boolean, usually `true` | The sender only uploads finalized entries. Older saved entries can omit this field and are still uploadable. |

`race_number` is local to the history file. It can restart if the player clears or recovers that
file. Use the complete de-duplication key below, not `race_number` alone. `finalized` means the
client will no longer update this entry; it does not mean every AI or online opponent finished. An
entrant in `cars[]` can therefore have `finished: false` in an uploaded, finalized record. Older
local records may omit `finalized` and are still sent.

## Idempotency and acknowledgments

Delivery is **at least once**. If the server commits a batch but its response is lost, GT4R retries
the same records. The server should enforce a unique key equivalent to:

```text
(client.id, race.race_number, race.finished_at_unix_ms)
```

Treat an existing key as an already accepted record, so a repeated batch can still receive 2xx. A
transaction covering the whole batch is the simplest way to ensure that a 2xx means every entry was
accepted. The client does not send a batch ID and does not parse a per-race response.

After any 2xx response, GT4R saves the greatest `race_number` included as its local acknowledgment
for that configured server. Later requests include finalized ring entries whose number is greater
than that marker. The sender orders a batch by race number, but the server must not require numbers
to be contiguous: history can already have wrapped before the player first enters a server address.
Changing the configured address resets that address's local marker and can resend races already
seen by another server. De-duplication makes such repeats harmless.

On first opt-in, the client uploads the history already present in its ring as well as future races.
The ring holds the latest 50 entries; if more than 50 new races finish while uploads remain
unacknowledged, older local entries are overwritten and cannot later be uploaded.

## Race entry schema

All field names below are as sent by the client. A field may be `null`, an empty array, or omitted
when its value is not available in that run. Preserve these distinctions or store the original JSON
alongside any normalized columns.

### Event and rules

| Field | Type / values |
| --- | --- |
| `event_kind` | string sequence label, for example `arcade`, `single_race`, `license`, `mission`, `time_trial`, `freerun`, `split_battle`, `online_battle`, or another event label |
| `mode` | `singleplayer`, `online`, or `split_screen_multiplayer` |
| `event_label` | string label from the selected event/race |
| `course` | object with `label` (stable course identifier) and `name` (display name) |
| `field_size` | number of entrants |
| `scheduled_laps` | scheduled lap count |
| `time_limit_ms` | time limit in milliseconds, or `null` when not time-limited |
| `start_hold_seconds` | held-start duration in seconds |
| `start_type` | `none`, `moving`, `rolling`, `given`, `eight_second`, or `ten_second` |
| `b_spec` | boolean |
| `rules` | object; fields depend on race kind and mode |

Common `rules` fields are `fuel_counted` (boolean), `tire_wear` (boolean),
`tire_damage_option` (number), and `penalty_option` (number). Online races can also include
`online_handicap`, `online_boost`, `online_heavy`, `online_penalty`, and `online_tire_wear`.
Split-screen races can include `split_handicap_m` and `split_boost`.

### Player result

`result` describes the recorded player (Player 1 in split-screen):

| Field | Type / units |
| --- | --- |
| `finished` | boolean |
| `place` | numeric placing |
| `total_time_ms` | total race time in milliseconds, or `null` if unavailable |
| `laps_completed` | integer |
| `best_lap_ms` | best lap in milliseconds, or `null` |
| `average_lap_ms` | total finish time divided by completed laps, or `null` |
| `lap_times_ms` | array of lap times in milliseconds |
| `penalty_seconds_remaining` | remaining penalty time in seconds |
| `license_passed` | boolean for license events; otherwise `null` |

### Entrants

`cars` is an array in race-car index order. Each object has `index`, `label`, `name`, `place`,
`finished`, `laps_completed`, `total_time_ms`, `best_lap_ms`, `laps_behind`, and `performance`.
Unavailable times or `laps_behind` can be `null`. `performance` is `null` or an object containing
`power_ps`, `power_bhp`, `torque_kgfm`, `power_rpm`, `torque_rpm`, `weight_kg`, and `mass_kg`.
`power_bhp` is `power_ps * 0.98632`.
Online entries can have `player_name`; local split-screen entries use `Player 1` and `Player 2`.

### `player_car`

`player_car` describes the recorded player's car as entered:

- Identity and setup: `label`, `name`, `paint_index`, `automatic_transmission`, `asm`, `tcs`,
  `wheel_aid`, `steering_device`, `wheel_lock`, `wheel_strength`, and `wheel_assist`.
- Condition and tires: `garage_car`, `condition_start_hex`, `condition_end_hex`,
  `tire_kind_start_front`, `tire_kind_start_rear`, `tire_kind_end_front`, `tire_kind_end_rear`, and
  `odometer_m`. Some start-condition and start-tire fields are omitted or `null` when unavailable.
- `performance`: the same power/torque/RPM/weight/mass object described for entrant cars, or `null`.
- `equipment`: the raw garage equipment and decoded parts/settings; see below.

### `player_car.equipment`

The equipment object contains `equipment_hex` (lowercase hex of the raw equipment record),
`grip_front`, `grip_rear`, `parts`, and `settings`. A part value is either `null` or an object with
`table_id`, `row_id`, and `label`; `label` may be `null` if no database label is available.

Each `parts` item has `slot`, `installed`, `part`, and `changed_from_stock`. Slot names are
`brake`, `brake_controller`, `chassis`, `engine`, `drivetrain`, `gearbox`, `suspension`, `lsd`,
`front_tire`, `rear_tire`, `steering`, `lightweight`, `racing_modify`, `port_polish`,
`engine_balance`, `displacement`, `computer`, `na_tune`, `turbine_kit`, `flywheel`, `clutch`,
`propeller_shaft`, `muffler`, `intercooler`, `asm`, `tcs`, `wheel`, `nitrous`, `wing`, and
`supercharger`. `changed_from_stock` is boolean or `null` if no stock default could be checked.

`settings` contains the following raw or scaled values, with units/scales expressed in each key:

```text
gear_ratios_x1000_reverse_then_forward   12-number array
final_drive_x1000                        number
gear_slider_10_km_h                      number
final_drive_2_x1000                      number
torque_split_raw                         number
brake_controller_front_raw               number
brake_controller_rear_raw                number
downforce_front_raw                      number
downforce_rear_raw                       number
turbo_raw                                6-number array
camber_front_raw                         number
camber_rear_raw                          number
ride_height_front_mm                     number
ride_height_rear_mm                      number
toe_front_raw                            number
toe_rear_raw                             number
spring_front_raw                         number
spring_rear_raw                          number
motion_front_raw                         number
motion_rear_raw                          number
dampers_raw                              8-number array
anti_roll_front_raw                      number
anti_roll_rear_raw                       number
lsd_settings_raw                         6-number array
tcs_index_raw                            number
asm_indices_raw                          4-number array
ballast_raw                              number
ballast_place_raw                        number
output_factor_per_mille                  number
weight_percent                           number
power_percent                            number
nitrous_setting_raw                      number
grip_add_raw                             number
```

The `_raw` values are the serialized settings, not display-ready values. The named scales and units
are part of the field names.

### Run performance and pit stops

The top-level `performance` object contains:

| Field | Units / meaning |
| --- | --- |
| `distance_m` | meters |
| `top_speed_m_s` | meters per second |
| `top_speed_km_h`, `average_speed_km_h` | kilometers per hour |
| `peak_engine_rpm` | revolutions per minute |
| `peak_lateral_g` | peak lateral acceleration in g |
| `throttle_share`, `brake_share` | shares of the run |
| `contact_events`, `gadget_contact_count` | event counts |
| `strongest_contact` | largest contact measurement reported by the simulation |
| `strongest_gadget_impulse` | largest gadget-contact impulse reported by the simulation |
| `fuel_start_l`, `fuel_end_l`, `fuel_used_l` | liters, or `null` when unavailable |
| `nitrous_start_share`, `nitrous_end_share`, `nitrous_used_share` | nitrous shares |
| `tire_wear_start`, `tire_wear_end` | arrays of four wheel values; empty when unavailable |

`pit_stops` is an array of `{ "lap", "front_tire_kind", "rear_tire_kind" }` records.
`pit_stop_count` is the total number of recorded pit stops. The history does not contain car
coordinates, orientation, current lap position, or distance along the course.

## Minimal receiver checklist

1. Accept only `POST /api/races` with JSON and the supported envelope schema.
2. Support request bodies up to at least 16 MiB, parse the `client` object and `races` array, and retain unknown
   race fields so compatible future fields are not discarded.
3. In one transaction, insert or idempotently upsert every race using the de-duplication key above.
4. Return a 2xx only after the whole batch is committed (204 is recommended). Return non-2xx if any
   item was not accepted.
5. Restrict reachability to the intended private network; the client supplies no authentication.
   Treat all request values and names as untrusted. Any machine that can reach the endpoint can
   submit records; the UUID identifies an install for de-duplication but does not prove who sent it.
