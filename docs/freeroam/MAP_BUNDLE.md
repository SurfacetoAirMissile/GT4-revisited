# Custom Map Bundle Format

This document defines version 1 of a custom map bundle and how GT4R discovers installed maps.
Bundles are local user content; they are not stored in the repository.

## Location and files

Install each map as an immediate child of the GT4R data folder's `maps/` directory:

```text
<data folder>/maps/<id>/
  map.json
  collision.glb
  visual.glb
```

The directory name must match `map.json`'s `id`. The two geometry files are binary glTF 2.0
(`.glb`) files. They must be self-contained: their buffers and images are embedded, not external
paths. Coordinates use Y-up, right-handed GT4 coordinates and meters. `collision.glb` contains
only drivable ground geometry; `visual.glb` contains the rendered scene, including any visual
terrain also represented by the collision mesh. The visual loader supports embedded PNG textures
and glTF `emissiveFactor` material values; unsupported image formats are reported and appear white.

For `collision.glb`, version 1 accepts one embedded buffer, triangle-list primitives, FLOAT VEC3
positions, optional UNSIGNED_BYTE/SHORT/INT scalar indices, and named glTF materials. Sparse
accessors and external buffers are not supported. Node matrix or TRS transforms are applied before
the geometry is added to the road.

Version 1 keeps collision data within `course::Runway`'s current `u16` index budget: at most
65,535 vertices and 65,535 triangles. GT4R rejects collision meshes that exceed either limit.

## `map.json`

The top-level value is an object. Unknown fields are ignored so that metadata can grow additively.
The file is limited to 1 MiB. The supported fields are:

| Field | Required | Meaning |
|---|---:|---|
| `id` | yes | 1–64 lowercase ASCII letters, digits, `_` or `-`; starts with a letter or digit; matches the directory name. |
| `name` | yes | Display name, 1–128 UTF-8 bytes. |
| `version` | yes | Integer `1`, the bundle schema version. |
| `collision_hash` | yes | Lowercase SHA-256 hex of the exact `collision.glb` bytes. Checked during discovery. |
| `spawns` | yes | Non-empty array of spawn objects with `pos: [x,y,z]` in meters and `heading` in radians about +Y (zero along +Z, positive toward +X). |
| `materials` | yes | Object from collision glTF material names to `{ "surface": 0..23, "wet": boolean }`. `wet` defaults to false. |
| `walls` | no | Array of `{ "points": [[x,y,z], ...], "closed": boolean }`; at least two points for open chains and three for closed chains. |
| `reset_y` | no | Finite Y-height in meters below which a car is considered out of bounds. |
| `sky` | no | Lighting/fog settings described below. `sun_direction` points along the sunlight toward the ground. Defaults apply to omitted properties. |

`sky` may contain `background_color`, `sun_direction`, `sun_color`, `ambient_color`, and
`fog_color` as three-number arrays; colors are RGB values in `0..1` and `sun_direction` must not
be zero. It may also contain `fog_start` and `fog_end`, finite distances in meters satisfying
`0 <= fog_start <= fog_end`. If the entire `sky` object is omitted, the renderer's defaults apply.
When `sky` is present, omitted values use the version 1 defaults: background `[0.25, 0.45, 0.7]`,
sun direction `[0.3, -1, 0.2]`, sun color `[1, 1, 1]`, ambient color `[0.35, 0.35, 0.4]`, fog
color `[0.65, 0.72, 0.8]`, fog start `500 m`, and fog end `1000 m`.

Positions, headings, reset height, and fog distances must be finite numbers. Material surface IDs
are the engine's GT4 surface indices (`0..23`); the `wet` flag selects the corresponding wet
surface variant. See [CONTRACTS.md](CONTRACTS.md) for verified wet mappings and behavior groups.
Every collision primitive's material name must have a mapping when collision geometry is built.

Example (the hash must be generated from the actual collision file):

```json
{
  "id": "test_pad",
  "name": "Test Pad",
  "version": 1,
  "collision_hash": "<64 lowercase hex characters>",
  "spawns": [
    { "pos": [0, 0, 0], "heading": 0 }
  ],
  "walls": [
    { "closed": true, "points": [[-20, 0, -20], [20, 0, -20], [20, 0, 20], [-20, 0, 20]] }
  ],
  "materials": {
    "example_surface_a": { "surface": 0 },
    "example_surface_b": { "surface": 1, "wet": true }
  },
  "reset_y": -10,
  "sky": {
    "background_color": [0.35, 0.55, 0.8],
    "sun_direction": [0.3, -1, 0.2],
    "sun_color": [1, 0.95, 0.85],
    "ambient_color": [0.35, 0.38, 0.45],
    "fog_color": [0.6, 0.7, 0.8],
    "fog_start": 500,
    "fog_end": 1200
  }
}
```

The example surface IDs only demonstrate the schema; choose IDs appropriate to the desired GT4
surface behavior.

## Discovery and hashes

GT4R scans immediate subdirectories of `<data folder>/maps/` in name order. Each directory is
returned as either a valid map or a map entry with an explanatory validation error, so the picker
can show why a bundle is unavailable. Discovery checks required files, supported manifest
fields, the collision hash, and the GLB 2.0 container header/JSON chunk bounds; full glTF mesh
decoding happens when the map is loaded for play.
Windows builds that include the generated test playground also discover maps in `maps/` beside
the executable. A map in the user's data folder takes precedence when its ID matches a packaged map.

`collision_hash` covers the raw collision file only. GT4R also calculates a `bundle_hash` used for
online custom-map matching. It is SHA-256 over these records in order: `map.json`,
`collision.glb`, `visual.glb`. Each record hashes its UTF-8 filename, a zero byte, its byte length
as an unsigned 64-bit little-endian integer, then the exact file bytes. `bundle_hash` is runtime
metadata and is not written into `map.json`.

In an online free-roam lobby, the host selects an installed map from the course list. The session
course identity is `gt4r-map:<id>`; the host's lobby record carries the map ID and `bundle_hash`.
Guests report the hash of their installed copy. A missing or mismatched bundle blocks readiness and
the race start, and each copy verifies the bundle again when the race loads. Custom map files are
not transferred by the session; install the same bundle on every machine before joining the race.

For local testing, launch an installed map by ID or a bundle directory with
`gt4r <GT4 disc> --custom-map <id|bundle-directory>`. This starts a one-car, no-lap free roam using
the bundle's collision road and visual scene. From the app's Quick Race screen, installed maps are
listed under **Arcade & Free Run > Custom maps**; the original disc-menu scripts are unchanged.
Built-in GT4-course free roam remains available for regression checks.
