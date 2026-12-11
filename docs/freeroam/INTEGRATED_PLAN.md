Here is a unified, step-by-step plan that merges **Stage 3 (External World Conversion)** and the **Unity Pipeline (`UNITY-PIPELINE.md`)** into a single build order. Each phase ends with a runnable bundle you can test directly in GT4R via `gt4r <disc> --custom-map <id>`.

---

## Architecture & Repo Layout

Two tools work together to produce version 1 map bundles (`docs/freeroam/MAP_BUNDLE.md`):

1. **Unity Editor Toolkit** — implemented in the existing standalone 3D Universal project at `F:\Games\GT4R-CustomMapAuthor` (not as a UPM package in this repository). It authors original worlds (**Export Bundle**) and, later, external worlds (**Editor Preview → Curate → Export Recipe / Build Local Map**).
2. **Local CLI Builder (`gt4r-mapbuild`)** (e.g., `tools/gt4r-mapbuild/`, C# / .NET) — reads directly from a user's local game install (starting with UE4 / *ARK: Survival Evolved* via CUE4Parse), supports `--editor-preview` for Unity, and compiles `recipe.json` + local game files into a deterministic GT4R bundle.

**Repo rule:** Only tool code and shareable `recipe.json` (+ original overlay geometry) belong in git. Preview caches, extracted textures/meshes, and built bundles stay outside the repo (or gitignored). The Unity authoring project is a separate Git repository and already contains local edits; preserve them and add only the requested files.

---

## Step-by-Step Integrated Plan

### Phase 0: Shared Contracts & Coordinate Verification
Before writing either tool, lock down the shared specs so Unity, `gt4r-mapbuild`, and GT4R agree on every convention:
1. **Authoritative GT4 surface contract**: GT4R has 24 numeric IDs (`0..23`), but no complete authoritative name enum. Record the verified wet-variant mapping and physics behavior groups; treat `paved 0`, `dirt 2`, `gravel 3`, and `grass 4` as labels in the synthetic test fixture only. The Unity UI presents numeric IDs and explicit wet state. See [CONTRACTS.md](CONTRACTS.md).
2. **Coordinate & heading transforms**:
   - Lock the bundle frame and exact Unity and UE4 basis transforms, heading conversion, and winding rules in [CONTRACTS.md](CONTRACTS.md).
   - Confirm that `race::CustomScene`'s X/Z sign changes are renderer-internal and are not an exporter transform.
   - Keep the existing playground as the positive-Y normal / zero-heading fixture; verify the first UE4 region in Phase 2.
3. **Recipe schema (`recipe.json` v1)**: Lock field names and which fields use source-native versus map coordinates in [CONTRACTS.md](CONTRACTS.md). The editor-preview manifest remains a Phase 3 sub-contract, before it is implemented.

---

### Phase 1: Unity Editor Toolkit — Original World Authoring & Bundle Export
Build the authoring foundation in `F:\Games\GT4R-CustomMapAuthor\Assets\GT4RMapAuthoring\` first so you have a working visual editor and verified GLB/manifest exporter before adding external-world complexity. Target Unity `6000.6.10f1` (6.6.10f1). The project was upgraded from `6000.3.5f2` with the user's approval and is now open in that Editor.

1. **Core Scene Components**:
   - `GT4SpawnPoint` — gizmo showing a 4.5 m × 1.8 m car footprint and forward heading arrow (`map.json` → `spawns`).
   - `GT4WallSpline` — editable open/closed polyline with wall-height gizmo (`map.json` → `walls`).
   - `GT4SurfaceTag` — assigns GT4 surface ID (`0..23`) + `wet` flag to a mesh/collider.
   - `GT4SurfaceZone` — 2D/3D volume overriding triangle surface IDs inside its bounds during bake.
   - `GT4ResetPlane` — horizontal plane gizmo for out-of-bounds/water respawn height (`map.json` → `reset_y`).
   - `GT4MapSettings` — map `id`, display `name`, and `sky` (colors, sun direction, fog start/end).
2. **GT4 Map Inspector & Scene Overlays**:
   - Live collision vertex/triangle counter with warning/error if over `Runway`'s `u16` cap (65,535 vertices / 65,535 triangles).
   - Surface visualization mode: flat-shaded collision preview color-coded by numeric GT4 surface ID (`0..23`), with wet and steep/wall overlays; use only verified labels.
3. **Direct Bundle Exporter (`Export Bundle`)**:
   - Bakes tagged colliders into `collision.glb` (single embedded buffer, named materials, Y-up right-handed meters, ≤ 65,535 verts/tris).
    - Chunks visual meshes into 256 m × 256 m cells with embedded PNG textures and emissive factors into `visual.glb`.
   - Emits `map.json` with `collision_hash` (lowercase SHA-256 of `collision.glb`).
4. **Milestone 1 Check**: Build the roughly 1 km Neon City Test loop in Unity, export it with **Export Bundle**, and drive it in `gt4r <disc> --custom-map <id|bundle-directory>`. This is the pre-ARK exporter regression fixture.

---

### Phase 2: Minimal `gt4r-mapbuild` CLI — External Region Extraction (Stage 3.1 + core 3.2)
Get an end-to-end automated conversion working on a small, bounded UE4 region (~1–2 km, e.g., Herbivore Island or South Beach in *ARK: Survival Evolved*) before wiring up Unity curation.

1. **CLI scaffold & UE4 package mounting**:
    - Create .NET CLI (`gt4r-mapbuild --game-dir <path> --recipe <file> --out <dir>`).
    - Integrate CUE4Parse to mount local `.pak` / `.uasset` / `.umap` files from `source.map_path`.
2. **Region filtering**:
   - Load only landscape components, sublevels, and static/instanced mesh actors intersecting `source.bounds_min` / `source.bounds_max`.
3. **Visual mesh & texture export (`visual.glb`)**:
   - Convert UE4 Z-up cm → GT4R Y-up m.
   - Group terrain tiles and static props into 256 m × 256 m spatial chunks, decode & embed PNG textures (downscaled to a configurable max resolution for fast loads), and optionally bake simple vertex/ambient lighting.
4. **Collision extraction & decimation (`collision.glb`)**:
   - Extract landscape heightmap (+ drivable static meshes like bridges/ruins/flat rocks) into a hole-free mesh.
   - Apply error-metric mesh decimation (preserve hills, beaches, trails; aggressively simplify flat areas) targeting `collision.max_triangles` (≤ 65,535 verts & tris).
   - Emit a baseline `map.json` with a test spawn, `reset_y`, default surface mapping, and `collision_hash`.
5. **Milestone 2 Check**: Run `gt4r-mapbuild` on Herbivore Island / South Beach with a minimal hand-written `recipe.json` and drive the raw extracted island in GT4R.

---

### Phase 3: Visual Curation Loop in Unity (Preview, Skip-Tagging, Recipe Round-Trip)
Connect `gt4r-mapbuild` and Unity so you can clean up obstructions and author spawns/walls visually instead of guessing coordinates in JSON.

1. **`gt4r-mapbuild --editor-preview`**:
   - Instead of merging props into chunks, export the bounded terrain + individual static/instanced props and a lightweight preview manifest with `asset_path`, `actor_name`, source-native position, and separately converted map-space position/bounds into a local scratch directory. Lock exact manifest field names before Phase 3.
2. **Unity Preview Loader & Curation Components**:
   - Load the preview terrain and tagged actors into a gitignored scratch scene, auto-attaching `GT4SourceActorTag` to each imported object.
   - Add `GT4ExclusionBox` volume component to clear whole areas (beaches, drift pads, trails).
   - Add hotkeys & context menus:
     - **Skip Instance** (hides object, records `skip_instances` entry with `(asset_path, pos, radius)`).
     - **Skip All of This Asset** (hides all matching instances, adds wildcard/path to `skip_assets`).
     - **Unhide / Manage Skips** inspector list so mistakes are easy to undo.
3. **Recipe Export & One-Click Build**:
   - **Export Recipe** writes `recipe.json` (bounds, skips, exclusions, surface overrides, spawns, walls, `reset_y`, `sky`) and exports any original Unity props (ramps, barriers, signs) to `overlays.glb`.
   - **Build Local Map** invokes `gt4r-mapbuild` directly from Unity and outputs the final bundle into `<data folder>/maps/<id>/`.
   - Support **Re-import Recipe** so opening an existing `recipe.json` restores all skips, exclusion boxes, spawns, walls, and surface zones in Unity.
4. **Milestone 3 Check**: Open the preview of your test island in Unity, clear obstructing trees/rocks, place spawns and a reset plane, click **Build Local Map**, and drive it in GT4R.

---

### Phase 4: Surfaces, Automatic Walls, Overlays & Determinism (Stage 3.2 polish + 3.3 + 3.4)
Make the converted world feel great to drive and guarantee multiplayer compatibility.

1. **Landscape Surface Mapping & Overrides**:
    - Read UE4 landscape weight layers per vertex/triangle and map them to the explicit numeric IDs and wet states chosen in `recipe.surface_rules`; do not infer unverified GT4 material names from source layer names.
    - Apply `recipe.surface_overrides` volumes (from Unity `GT4SurfaceZone`) on top of automatic layer assignments.
2. **Automatic Wall Generation**:
   - Convert steep terrain slopes (`> collision.wall_slope_deg`), large remaining boulders, and tree trunks into clean horizontal wall polylines merged with manual `GT4WallSpline` walls so cars slide/bounce instead of snagging.
3. **Original Overlay Merging**:
   - Merge `overlays.glb` (authored in Unity) into both `visual.glb` and `collision.glb` with their assigned GT4 surface tags.
4. **Deterministic Builds for Multiplayer (`bundle_hash`)**:
   - Ensure `gt4r-mapbuild` produces byte-identical `map.json`, `collision.glb`, and `visual.glb` across machines (deterministic actor/chunk/material sorting, fixed float serialization, deterministic decimation, no timestamps).
   - Because Stage 2's online lobby checks `bundle_hash` across all three files, deterministic builds mean players only need to share the tiny `recipe.json` (+ optional `overlays.glb`), run `gt4r-mapbuild` against their own game install, and immediately join the same Stage 1/2 online free-roam room.
5. **Milestone 4 Check (Stage 3.4 — Drive Together)**:
   - Rebuild the finished island bundle on two machines (or two scratch data dirs) from the same `recipe.json`, verify identical `bundle_hash`, host an online free-roam room, and drive together with GT4 garage cars.

---

### Decisions Captured and Remaining Checks
1. **Unity setup — answered and applied**: Use the existing 3D Universal project at `F:\Games\GT4R-CustomMapAuthor`; target Unity 6.6.10f1 (`6000.6.10f1`), which is installed. The answer's version string `600.6.10f1` was missing a zero. The project has been upgraded and opened in Unity 6.6; its pre-existing local changes were retained and must continue to be preserved.
2. **Starting point — answered**: Follow the integrated build order: shared contracts, Unity authoring/export, then the local CLI.
3. **Local game install — pending verification**: ARK: Survival Evolved was being installed when the answer was recorded on 2026-12-11. Verify that it is installed before Phase 2; no ARK files are needed for Steps 0 or 1.

The Unity 6.6 Editor is connected. The city test is a separate new scene; `SampleScene` remains untouched.

### Work Started on Steps 0 and 1
- **Step 0 — complete for the current tool boundary**: [CONTRACTS.md](CONTRACTS.md) records the verified surface IDs and wet remaps, the Unity/UE4-to-map transforms and heading rules, and the recipe v1 coordinate split. `MAP_BUNDLE.md` now specifies spawn heading zero and positive direction. The first UE4-region check remains scheduled for Phase 2.
- **Step 1 — city test complete**: `Assets/Scenes/GT4NeonCityTest.unity` is a procedural 8 × 8 neon-dusk city grid, about 0.9 km across. It uses the project-local palette, URP light/Volume setup, tagged driveable roads and sidewalks, a wet-surface test zone, 257 wall splines, one spawn, and a reset plane. Generated meshes and materials are in `Assets/GT4RMapAuthoring/CityTest/Generated/`.
- **Bundle pipeline check — passed**: exported `neon_city_test` to the approved scratch directory `C:\Users\Sam\AppData\Local\Temp\opencode\gt4r-neon-city-test\neon_city_test`. `collision_hash` matches the collision GLB; the bundle has one spawn, dry and wet surface-0 mappings, 257 walls, and chunked visual geometry with emissive material factors. The city uses flat palette materials rather than texture assets; the GLB writer's separate smoke check covers embedded PNGs. GT4 Revisited loaded the bundle and the car reached 48 mph under scripted input.
- **Local test folder created**: `F:\Games\GT4R\NeonCityTest` contains a freshly built/installed RelWithDebInfo GT4R app, `maps/neon_city_test/`, the standard test playground, docs/licenses, `run_neon_city.cmd`, and `README-NEON-CITY.md`. The launcher uses the user's disc path (or `GT4R_DISC`) and a folder-local data directory; the disc image is not copied. The launcher itself was smoke-tested with scripted driving.
- **Still outstanding in Phase 1**: numeric surface visualization overlay and broader exporter edge-case coverage. The city loop is a static test scene; the runtime drive was verified in GT4R, not Play Mode in Unity.
- **Checks run**: Unity `6000.6.10f1` compilation completed with zero errors/warnings; coordinate and GLB writer checks passed; palette audit found zero `Default-Material` renderers and confirmed the palette skybox, four Volume overrides, and camera post-processing. Unity and GT4R captures were inspected. `SampleScene` was left untouched.
- **City look chosen**: Neon dusk with ink asphalt, brighter blue-slate concrete, blue glass, cyan/magenta emissive accents, cool ambient light, and restrained Bloom. The city palette is defined in `GT4CityTestPalette.cs`.
