# Free Roam & Custom Environments

A three-stage plan for open-ended multiplayer driving using Gran Turismo 4's physics, cars, and
garage saves:

1. **Multiplayer free roam on GT4 tracks**
2. **Custom environments** (external 3D scenes driven with GT4 physics)
3. **External world conversion pipeline** (bringing large third-party environments, such as a
   region from *ARK: Survival Evolved*, into the custom environment format)

All custom maps and converted third-party assets live outside the repository, loaded from disk
at runtime like mods or disc images.

---

## Stage 1: Multiplayer Free Roam on a GT4 Track

The online race stack (`src/gt4r/net/`, `docs/specs/net.md`) already simulates each player's car
locally at 60 Hz, streams `net::CarSnapshot` states, predicts remote cars with `Session::solo`,
and resolves car-to-car collisions in phase 13. Free roam builds directly on this.

### Steps

1. **Free-roam rule mode**
   - Add a free-roam mode in `src/gt4r/net/lan_rules.*` and `src/gt4r/race/race_flow.*`.
   - Skip the 10-second standing-start hold and spawn directly into driving.
   - Disable lap counts, finish triggers, and wrong-way penalties.
   - Make tire wear, fuel consumption, and car-to-car collisions (ghosting) room options.

2. **Join-in-progress**
   - Allow clients to join a session that is already running instead of requiring a synchronized
     lobby start.
   - Pick an unoccupied spawn from `Runway::grid` or `Runway::pit_stops` (or a clear offset on
     the road) and send the current room roster and car specs over the reliable channel.

3. **Live garage car swapping**
   - Let a player open their GT4 garage/save picker without disconnecting.
   - Broadcast the new `WorldEntry` (car ID, parts, setup, color) to peers so they rebuild that
     remote player's `CarVisual` and `Session::solo` in place while keeping the session alive.

4. **Free-roam controls & HUD**
   - Rebindable reset and teleport controls, active only in a free-roam room. Reset places the car
     upright and stopped at the nearest road point (`RoadGround::at_place` / `road_middle`).
   - Choose a player, then teleport to a clear road point safely behind or beside that car. The
     player who teleports stops; the target's car is not moved.
   - Settings > Online races > **Free-roam minimal HUD** is local to this copy and off by default.
     When on, it shows the speed, gear, tachometer, player names and minimap without lap, position,
     time or car-name counters.

---

## Stage 2: Custom Environments

GT4's physics step (`src/gt4r/sim/session.*`) only reads world geometry through
`sim::RoadGround` (`src/gt4r/sim/ground.h`), which wraps `course::Runway`
(`src/gt4r/formats/course/runway.h`). It queries:

- **Ground**: `RoadGround::under` casts straight down from `y + 5 m` to get the hit point,
  surface normal, material (`0..23`), and wet flag.
- **Walls**: `RoadGround::nearest_wall` queries horizontal wall segments within reach.
- **Distance**: `course_distance` is optional and already returns `found = false` off-course.

### Custom Map Bundle Format

Store each custom environment in a self-contained directory (or archive) outside the repo:

- `map.json` — metadata: name, spawn points (`pos`, `heading`), sky/lighting parameters, ocean
  or out-of-bounds reset height, and material-name-to-GT4-surface mappings.
- `collision.glb` (or `.obj`) — drivable ground mesh and optional wall polylines.
- `visual.glb` — renderable scene geometry and textures.

### Steps

1. **In-memory `Runway` builder**
   - Load `collision.glb`, convert coordinates to GT4's Y-up meter scale, and populate
     `course::Runway`:
     - `vertices` and `triangles` with GT4 surface material indices (`bits` 0..4) and wet flags
       (`kind` bit 1): asphalt, dirt, gravel, grass, snow, cobble, wet variants.
     - Spatial lookup tree (`tree`, `tree_depth`, `clusters`) plus `index_triangles()` so
       `RoadGround::query` works without changing the physics step.
     - `wall_vertices` and wall chains generated either from explicit boundary polylines or from
       steep collision triangles (e.g., slope > 60 degrees).
     - `grid` populated from `map.json` spawn points.
   - *Constraint to watch*: `Runway::Triangle` and `Runway::Cluster` currently use `u16` indices
     (max 65,535 vertices and 65,535 triangles). Keep collision meshes under that cap initially,
     or widen indices / add a second `RoadGround` backend if larger worlds need more triangles.

2. **Custom scene renderer**
   - Add a `CustomScene` draw path alongside `race::CourseScene` in `src/gt4r/app/screen_race.cpp`
     that renders standard indexed triangle meshes + textures (glTF/PNG) directly on the GPU,
     avoiding PS2 `mdls` vertex/texture limits and supporting longer draw distances.
   - Provide basic directional sun lighting, skybox/fog, and frustum culling by chunk.

3. **Test playground**
   - Build a small glTF test map (flat skidpad, ramp, dirt loop, grass infield, perimeter walls)
     to verify scale, surface grip differences, jump/landing behavior, wall sliding, and
     multiplayer sync before tackling large maps.

4. **Multiplayer map sync**
   - Include the custom map ID and a content hash in the room header so clients verify they have
     the same map bundle installed before joining.

---

## Stage 3: External World Conversion Pipeline (e.g. *ARK: Survival Evolved*)

Once Stage 2 loads custom map bundles, bringing in a region from an external 3D game is an
offline conversion workflow run locally against the user's own installed game files.

### Steps

1. **Region extraction**
   - Export a bounded, drivable area (for example, Herbivore Island or South Beach from *The
     Island* in ARK) to glTF/OBJ + textures using standard Unreal asset export tools.
   - Start with a modest footprint (~1–2 km across) before scaling up.

2. **Mesh splitting & cleanup (offline script / Blender pipeline)**
   - **Visual chunks**: Split terrain and static props (rocks, trees, ruins) into spatial chunks,
     decimate distant geometry, and bake simple vertex/ambient lighting so the scene renders
     cleanly and fast.
   - **Collision mesh**:
     - Simplify terrain into a smooth, hole-free drivable mesh under the `Runway` triangle
       budget (decimate flat areas aggressively; keep resolution on hills and trails).
     - Map terrain layers or vertex colors to GT4 surfaces: sand → dirt/gravel, grass → grass,
       rock/stone → asphalt/cobble, shallow water → wet surface.
     - Convert steep cliffs, large boulders, and tree trunks into wall segments so cars slide
       and bounce instead of snagging on raw prop meshes.

3. **Spawns & boundaries**
   - Author spawn points on flat beaches or clearings in `map.json`.
   - Set a water/out-of-bounds height threshold that respawns the car back on the nearest dry
     spawn point.

4. **Drive together**
   - Drop the finished bundle into the custom maps folder, host a Stage 1 free-roam room on it,
     and bring tuned GT4 garage cars into the world.
