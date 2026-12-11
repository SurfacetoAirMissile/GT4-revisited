# Unity Environment Editor & Local World Importer

This document details the authoring and import pipeline for custom free-roam environments:

- **Original worlds** built in Unity and exported directly as GT4R map bundles.
- **External game worlds** (such as a region from *ARK: Survival Evolved*) imported automatically
  from the user's own local installation using a small, shareable **recipe** authored visually
  in Unity.

No third-party game files or extracted assets are stored in the repository or distributed with
recipes. Every external build reads directly from the user's local installation.

The current authoring project is the standalone 3D Universal project at
`F:\Games\GT4R-CustomMapAuthor`. Its authoring scripts live under
`Assets/GT4RMapAuthoring/`. The selected Editor is Unity `6000.6.10f1`; see
[CONTRACTS.md](CONTRACTS.md) for the shared surface, coordinate, heading, and recipe contracts.

---

## Architecture Overview

```
                     ┌──────────────────────────────────────┐
                     │        Unity Editor Toolkit          │
                     │  - Spawn points, wall splines        │
                     │  - GT4 surface painting / overrides  │
                     │  - Skip-tagging & exclusion boxes    │
                     │  - Collision budget & surface view   │
                     └──────────┬────────────────┬──────────┘
                                │                │
               Original world   │                │  External world
               (Export Bundle)  │                │  (Export Recipe)
                                ▼                ▼
                   ┌──────────────────┐   ┌──────────────┐
                   │  GT4R Map Bundle │   │ recipe.json  │  (shareable,
                   │  - map.json      │   │ + own props  │   no game assets)
                   │  - collision.glb │   └──────┬───────┘
                   │  - visual.glb    │          │
                   └────────▲─────────┘          │  + user's local
                            │                    │    game install
                            │             ┌──────▼──────────────┐
                            └─────────────┤  Local CLI Builder  │
                                          │  (CUE4Parse / mesh  │
                                          │   decimation + glTF)│
                                          └─────────────────────┘
```

---

## 1. Output: GT4R Map Bundle

Both paths produce the same self-contained directory loaded by GT4R at runtime:

- `map.json` — the version 1 schema in [MAP_BUNDLE.md](MAP_BUNDLE.md), including spawns, walls,
  reset height, lighting/fog, and material-to-surface mappings.
- `collision.glb`
  - Single drivable triangle mesh in Y-up meters, right-handed coordinates matching GT4's road
    frame.
  - Material names on submeshes/primitives identify the numeric surface selection in `map.json`;
    wet state is stored separately. See [CONTRACTS.md](CONTRACTS.md) for verified behavior.
  - Kept within `Runway`'s current `u16` index budget (≤ 65,535 vertices and ≤ 65,535 triangles).
  - `map.json`'s `collision_hash` is the lowercase SHA-256 of this file.
- `visual.glb`
  - Chunked renderable geometry, embedded PNG textures, and emissive material factors for the
    custom scene renderer, drawn alongside the existing course scene.

GT4R discovers immediate subdirectories of `<data folder>/maps/`. It validates `map.json`, checks
the required GLB container headers and the collision hash, and calculates a bundle hash over the
exact bytes of all three files. The bundle hash will let online rooms reject clients with a
different installed map.

---

## 2. Unity Editor Toolkit

The standalone Unity project at `F:\Games\GT4R-CustomMapAuthor` provides the visual authoring
tools. Its components and editor tools live under `Assets/GT4RMapAuthoring/`.

### Scene Components

| Component | Purpose | Exported To |
|---|---|---|
| `GT4SpawnPoint` | Transform gizmo showing car footprint and heading | `map.json` → `spawns` |
| `GT4WallSpline` | Editable polyline/loop with wall height preview | `map.json` → `walls` |
| `GT4SurfaceTag` | Assigns a GT4 surface ID (`0..23`) + wet flag to a mesh or collider | `collision.glb` material + `map.json` |
| `GT4SurfaceZone` | 2D/3D volume that overrides triangle surface IDs inside its bounds | Applied during collision bake |
| `GT4ResetPlane` | Horizontal plane marking water / out-of-bounds respawn height | `map.json` → `reset_y` |
| `GT4ExclusionBox` | 3D volume marking imported actors/foliage to skip | `recipe.json` → `exclusion_boxes` |
| `GT4SourceActorTag` | Auto-attached to imported external objects (`asset_path`, `actor_name`, `source_pos`, `skipped` flag) | `recipe.json` → `skip_instances` / `skip_assets` |

### Editor Windows & Overlays

1. **GT4 Map Inspector**:
   - Live collision triangle and vertex counter with warning/error if over the 65,535 `u16`
     limit.
   - Surface visualization mode: renders the collision mesh flat-shaded by numeric GT4 surface ID
     (`0`–`23`), with wet and steep/wall overlays. Do not assign game-authored names to IDs unless
     the name is verified; see [CONTRACTS.md](CONTRACTS.md).
   - Coordinate & scale check (shows a reference 4.5 m × 1.8 m car box at each spawn point).
2. **Export Bundle** (original worlds):
   - Bakes tagged colliders into `collision.glb`, merges/chunks visual meshes into
     `visual.glb`, writes `map.json`, and computes `collision_hash`.
3. **Export Recipe / Build Local Map** (external worlds):
   - Writes `recipe.json` + any original overlay meshes.
   - Optionally invokes the Local CLI Builder immediately and drops the finished bundle into
     GT4R's custom maps folder for instant testing.

---

## 3. Local CLI Builder (Automated External Importer)

A standalone .NET CLI tool (`gt4r-mapbuild`) reads directly from the user's local game
installation using an open-source Unreal package reader (such as CUE4Parse). Keeping it in C#
lets the same parsing code run headless on any user's machine and be invoked from Unity.

### Usage

```
gt4r-mapbuild --game-dir "C:\...\steamapps\common\ARK" \
              --recipe herbivore_island/recipe.json \
              --out "%LOCALAPPDATA%\gt4r\maps\herbivore_island"
```

### Processing Pipeline

1. **Locate & mount packages**: Open the user's local `.pak` / `.uasset` / `.umap` files
   specified by `recipe.json` (`source.engine`, `source.map_path`).
2. **Region filter**: Load only the landscape tiles, sublevels, and static/instanced actors
   intersecting `source.bounds_min` / `source.bounds_max` (min/max in source-native coordinates).
3. **Apply skips**:
   - Drop actor classes listed in `skip_classes` (e.g. creature spawners, triggers, audio
     volumes, small foliage).
   - Drop asset paths matching `skip_assets` (wildcards supported, e.g. `*/Foliage/Bushes/*`).
    - Drop individual instances matching `skip_instances` by `(asset_path, pos, radius)`
      — matching by asset path + position is resilient to minor actor ID shifts across patches.
   - Drop any object whose bounds fall inside `exclusion_boxes`.
4. **Build visual chunks (`visual.glb`)**:
   - Convert UE coordinates (X-forward, Y-right, Z-up, centimeters) to GT4 map coordinates using
     `(-source_y, source_z, source_x) / 100`; reverse triangle winding. See [CONTRACTS.md](CONTRACTS.md).
   - Group terrain tiles and remaining static props into spatial chunks (e.g. 256 m × 256 m),
     embed PNG textures, and bake simple vertex lighting if desired.
5. **Build collision mesh (`collision.glb`)**:
   - Extract the landscape heightmap + drivable static meshes (bridges, ruins, flat rocks).
   - Decimate flat areas aggressively while preserving hills, beaches, and trails so the total
     stays under the `Runway` triangle cap.
   - Assign GT4 surface materials from UE landscape weight layers (`surface_rules`), then apply
     any `surface_overrides` volumes from the recipe.
   - Convert steep cliffs (slope > threshold), large boulders, and remaining tree trunks into
     wall segments merged with the recipe's manual `walls`.
6. **Merge original overlays**:
   - Append any original ramps, barriers, or props shipped alongside `recipe.json` into both
     `visual.glb` and `collision.glb`.
 7. **Write bundle**: Emit `map.json`, `collision.glb`, and `visual.glb`; write `collision_hash`
    as the SHA-256 of `collision.glb`. GT4R calculates `bundle_hash` when it discovers the bundle.

---

## 4. Recipe Format (`recipe.json`)

Example structure for an external map recipe:

```json
{
  "id": "ark_herbivore_island",
  "name": "Herbivore Island",
  "version": 1,
  "source": {
    "engine": "ue4",
    "game": "ark_se",
    "map_path": "/Game/Maps/TheIslandSubMaps/TheIsland",
    "bounds_min": [220000, 180000, -15000],
    "bounds_max": [320000, 280000, 25000]
  },
  "skip_classes": [
    "NPCZoneManager",
    "AudioVolume",
    "PostProcessVolume"
  ],
  "skip_assets": [
    "*/Foliage/Grass/*",
    "*/Foliage/Bush*"
  ],
  "skip_instances": [
    { "asset_path": "/Game/PrimalEarth/Environment/Rocks/SM_Rock_04", "pos": [2512.4, 18.2, 2190.1], "radius": 3.0 }
  ],
  "exclusion_boxes": [
    { "min": [2480.0, 0.0, 2150.0], "max": [2540.0, 40.0, 2220.0] }
  ],
  "surface_rules": {
    "LayerA": { "surface": 0, "wet": false },
    "LayerB": { "surface": 0, "wet": true }
  },
  "surface_overrides": [
    { "min": [2500.0, 0.0, 2170.0], "max": [2530.0, 30.0, 2200.0], "surface": 0, "wet": false }
  ],
  "collision": {
    "max_triangles": 60000,
    "wall_slope_deg": 60.0
  },
  "spawns": [
    { "pos": [2510.0, 14.5, 2180.0], "heading": 1.57 }
  ],
  "walls": [],
  "reset_y": -2.0,
  "overlay_glb": "overlays.glb"
}
```

The recipe field names and coordinate frames are defined in [CONTRACTS.md](CONTRACTS.md). In
particular, source bounds use native source units, while actor skip positions, exclusion boxes,
surface overrides, spawns, walls, and reset height use GT4 map coordinates in meters. The
`surface_rules` numbers above are explicit author choices, not inferred semantic names for GT4
surface IDs.

---

## 5. Visual Authoring Loop in Unity

1. **Initial pull (Editor Preview mode)**:
   Run `gt4r-mapbuild --editor-preview` for the target region. Instead of merging props into
    chunks, it writes a preview scene manifest where each actor keeps its `GT4SourceActorTag`
    (`asset_path`, source-native position, and separately converted map-space position/bounds).
    Lock exact preview field names before Phase 3. Recipe `skip_instances.pos` is written in
    map-space meters, as defined in [CONTRACTS.md](CONTRACTS.md).
2. **Open in Unity**:
   The Unity toolkit loads the preview terrain and tagged actors into a local scratch scene
   (gitignored).
3. **Curate visually**:
   - Select any obstructing rock, tree, or prop and press a hotkey to mark it **Skip** (hides
     it immediately and records a `skip_instances` entry).
   - Right-click an object → **Skip All of This Asset** (hides all instances and adds to
     `skip_assets`).
   - Place `GT4ExclusionBox` volumes to clear areas for drift pads or clean lines.
   - Place `GT4SpawnPoint`, `GT4WallSpline`, `GT4SurfaceZone`, `GT4ResetPlane`, and any
     original ramps/barriers.
4. **Export & test**:
   - **Export Recipe** writes `recipe.json` (and `overlays.glb` if original props were added).
   - **Build Local Map** runs `gt4r-mapbuild` end-to-end against the recipe and outputs the
     final GT4R bundle so you can drive it immediately.

---

## 6. Multiplayer Compatibility — implemented

When hosting a free-roam session on a custom map:

- The online lobby advertises the custom map ID and discovered `bundle_hash` in the host's member
  record, and uses a namespaced `gt4r-map:<id>` session course identity.
- Guests report their installed bundle hash. A missing or mismatched bundle blocks readiness and
  the host's start; each copy verifies the full bundle again when the race loads. `collision_hash`
  remains a separate check for the collision file itself.
- Because `bundle_hash` includes `visual.glb`, visual quality settings and texture compression must
  also match for this strict bundle check. A future protocol can separate physics compatibility
  from visual compatibility if different visual builds need to share a room.
- Custom maps use the existing free-roam room flow, including join-in-progress and live garage car
  swaps. Map files are not transferred through the session.

---

## 7. Build Order

1. **Bundle spec & Unity exporter for original worlds**: Implement `GT4SpawnPoint`,
   `GT4WallSpline`, `GT4SurfaceTag`, and the `map.json` + `collision.glb` + `visual.glb`
   exporter. Validate with a small test playground in GT4R (Stage 2).
2. **Minimal `gt4r-mapbuild` CLI**: Read one UE4 sublevel/landscape heightmap + static meshes
   from a local install, convert to Y-up meters, decimate collision, and emit a working bundle
   (start with UE4 *ARK: Survival Evolved* on a single small island before attempting larger
   maps or UE5 World Partition).
3. **Editor preview & skip-tagging in Unity**: Add `GT4SourceActorTag`, `GT4ExclusionBox`,
   and `recipe.json` export/re-import to close the visual curation loop.
4. **Surface rules, wall generation & overlays**: Add landscape-layer-to-GT4-surface mapping,
   steep-slope/prop wall extraction, and original overlay merging.
