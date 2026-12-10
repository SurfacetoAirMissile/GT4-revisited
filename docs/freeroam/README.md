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
and resolves car-to-car collisions in phase 13. GT4-track free roam adds its room rules, local reset
and teleport controls, an optional minimal HUD, join-in-progress, and live garage car swapping.

### Steps

1. **Free-roam rule mode — implemented**
   - The room option removes lap and time limits and the finish; the grid start skips the 10-second
     hold but keeps the shared 1.5-second online countdown.
   - The race HUD has no lap or position counters or wrong-way indicator. Line crossings still feed
     the running order shown in the online standings; the minimal HUD hides rank numbers.
   - Tire wear, fuel use, and car-to-car collisions (ghosting) remain room options.

2. **Join-in-progress — implemented**
   - Free-roam rooms accept a validated client while racing. The joiner gets a private full-roster
     load and the original room start moment; current players receive an appended seat event, so
     their race does not reload.
   - The joiner's clock is based on the room clock. It spawns at an unoccupied grid or pit-stop
     point, then tries clear positions along the road. New seats are appended and retained as
     retired seats when a player leaves; active rooms remain limited to six players and their
     player IDs are not reused until the room returns to the lobby.
   - Mid-race mod packages are unavailable. The host validates a new player's car before admitting
     it; every copy also validates an incoming car record before applying it. A copy that cannot
     build the car reports the problem and leaves that seat or swap unapplied.

3. **Live garage car swapping — implemented**
   - The online pause overlay opens the active GT4 save's garage picker without disconnecting; the
     race and network clock continue while the picker is open.
   - The selected car record is validated and broadcast. Every machine decodes its visual on a
     worker, then replaces its simulation and visual at a step boundary.
   - A replacement keeps only the old position and heading. Velocity, wheel and other running
     state reset for the selected entry; odometer and other condition values come from that
     garage record. The player's seat and room stay in place.

4. **Free-roam controls & HUD — implemented**
   - Rebindable reset and teleport-target controls are active only in an online free-roam race.
     Reset tries the nearest road point and relocates the car only if the point is clear; the car is
     stood upright and stopped. If no clear point is available, the race reports that instead.
   - The teleport picker lists available players. Up/Down selects; Cross confirms; Triangle, Circle,
     or Start cancels. Teleport puts the local car at a clear road point behind or beside the target;
     the target stays put and the local car stops.
   - Settings > Online races > **Free-roam minimal HUD** is local to this copy and off by default.
     When on, it shows speed, gear, tachometer, player names, and the map without the time, car-name,
     lap, or position counters; its online standings list omits rank numbers.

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
