# Free-Roam Authoring Contracts

This document is the shared contract for the Unity map authoring tools, the future local map
builder, and GT4 Revisited. The installed map format remains
[version 1](MAP_BUNDLE.md); this document defines how authoring and import tools produce it.

## GT4 surface IDs

GT4R exposes 24 surface indices, numbered `0` through `23`. `sim::kSurfaces` is 24;
`freeroam::runway_builder` accepts this range and writes the selected value unchanged as the
collision triangle's surface byte. The `wet` flag is separate: GT4R stores it on the triangle and
the simulation applies the following wet variants:

| Surface byte | With `wet: true` | Verified behavior |
|---:|---:|---|
| 0 | 20 | Wet variant |
| 1 | 21 | Wet variant |
| 2 | 2 | No remap |
| 3 | 3 | No remap |
| 4 | 4 | No remap |
| 5 | 5 | No remap |
| 6 | 6 | No remap |
| 7 | 20 | Wet variant |
| 8 | 8 | No remap |
| 9 | 22 | Wet variant |
| 10 | 21 | Wet variant |
| 11 | 21 | Wet variant |
| 12 | 21 | Wet variant |
| 13 | 13 | No remap |
| 14 | 14 | No remap |
| 15 | 15 | No remap |
| 16 | 16 | No remap |
| 17 | 17 | No remap |
| 18 | 18 | No remap |
| 19 | 19 | No remap |
| 20 | 20 | No remap |
| 21 | 21 | No remap |
| 22 | 22 | No remap |
| 23 | 23 | No remap |

The physics code groups some IDs for tire and effects behavior (for example, IDs `2–5` and
`13–15` use the loose tire-block class; IDs `6` and `20–23` use the wet tire-block class). These
groups are not a complete set of game-authored surface names. In particular, names such as
`paved`, `dirt`, `gravel`, and `grass` in `make_test_playground.py` are labels chosen for that
synthetic fixture, not an authoritative name table for the disc's 24 IDs.

The toolkit therefore presents IDs numerically (`0`–`23`) and may show verified behavior notes;
it must not imply unverified material names. A map author chooses the IDs that suit their map.
The recipe examples use explicit numeric choices and are not mappings inferred from an external
game's layer names.

Relevant implementation facts: `src/gt4r/sim/ground.h`, `src/gt4r/sim/ground.cpp`,
`src/gt4r/freeroam/runway_builder.cpp`, and `tools/freeroam/make_test_playground.py`.

## Coordinate and heading frames

### Map bundle frame

- Right-handed, Y-up, meters; this is the frame used by custom-map collision and spawn data.
- A spawn heading is radians about `+Y`, with `0` along `+Z` and positive angles turning toward
  `+X`. GT4R applies its existing car-frame placement offset when it places the car; exporters
  write the map heading and must not add that offset themselves.
- Collision and visual geometry use the same positions and world transforms. GLB node transforms
  are supported by the loader, but exporters bake transforms for deterministic output.

The heading convention follows the road-direction calculation (`atan2(direction.x, direction.z)`)
and the map `Runway::Place` path. The synthetic playground's origin spawn uses heading `0`.

### Unity scene to map frame

Unity scenes use meters and Y-up. The authoring exporter converts a world-space Unity position
`(x, y, z)` to map space as:

```text
map = (-x, y, z)
```

This is a reflection across the YZ plane, so triangle winding is reversed (swap the second and
third index of every triangle). Transform normals with the inverse-transpose of the position
matrix, then normalize them. For a yaw-only spawn with Unity's local `+Z` as forward, convert the
world yaw `θ` to the map heading `-θ`, normalized to the chosen radians interval. This maps
Unity's `+Z` forward to map `+Z` at yaw zero and preserves the reflected direction at nonzero yaw.
Unity-authored directional settings such as the sunlight direction use the same X sign change,
without a unit conversion; colors are unchanged.

`race::CustomScene` changes loaded visual vertices and normals by negating both X and Z. That is a
180-degree rotation about Y for the renderer's internal frame, not the authoring handedness
conversion. Do not apply that renderer adjustment in the exporter or to collision coordinates;
the custom scene performs it when loading `visual.glb`.

### UE4 source to map frame

For UE4's X-forward, Y-right, Z-up, centimeter source frame, the selected conversion is:

```text
map = (-source_y, source_z, source_x) / 100
```

This maps source forward to map `+Z`, source up to map `+Y`, and source right to map `-X`; its
determinant is negative, so triangle winding is reversed. A source yaw `θ` whose forward vector is
`(cos θ, sin θ, 0)` converts to map heading `-θ`. Recipe source bounds remain in source coordinates
and centimeters; preview placements, exclusions, overrides, spawns, walls, and reset height use
map coordinates in meters.

This basis conversion is algebraically checked against the map frame and the existing synthetic
playground. It still needs an end-to-end check against the first local UE4 region during the CLI
phase; that check must not change the bundle coordinate contract.

## Recipe v1

Recipes are shareable authoring data, not extracted game assets. The v1 schema uses the following
names consistently in this document and `UNITY-PIPELINE.md`:

- `source.engine`, `source.game`, and `source.map_path` identify the source; `bounds_min` and
  `bounds_max` are in that source's native coordinates and units.
- `skip_classes` and `skip_assets` filter source actors.
- `skip_instances` contains `{ "asset_path", "pos", "radius" }`; `pos` and `radius` are map-space
  meters so Unity and the builder compare the same positions.
- `exclusion_boxes`, `surface_overrides`, `spawns`, and `walls` use map-space meters.
- `surface_rules` maps source landscape-layer names to an explicit `{ "surface", "wet" }` choice.
- `collision`, `reset_y`, and `sky` configure bundle construction. `reset_y` is a map-space meter
  height.
- `overlay_glb` is an optional path relative to the recipe and contains only original user-authored
  overlay geometry.

The builder writes the installed map bundle's `map.json`, `collision.glb`, and `visual.glb`; the
recipe is not itself a bundle manifest. `collision_hash` is generated from the exact output
`collision.glb` bytes.
