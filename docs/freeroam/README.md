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

5. **Local built-in-course test route — implemented**
   - Start with `--screen race` and set `GT4R_RACE="course=tsukuba,car=<car-label>,cars=1,freeroam=1"`
     to run a local scripted free-roam test without opening an online room. It starts immediately
     and has no laps, time limit, or finish; omit `cars=1` to keep the scripted race's other cars.
     Online reset, teleport, join-in-progress, and garage-swap controls remain online-only.

---

## Stage 2: Custom Environments

Custom-map files and discovery follow [the version 1 map bundle format](MAP_BUNDLE.md). Custom maps
are available locally through Arcade and Free Run and online through the free-roam lobby; built-in
GT4-track free roam remains an option for testing and regression checks.

GT4's physics step (`src/gt4r/sim/session.*`) only reads world geometry through
`sim::RoadGround` (`src/gt4r/sim/ground.h`), which wraps `course::Runway`
(`src/gt4r/formats/course/runway.h`). It queries:

- **Ground**: `RoadGround::under` casts straight down from `y + 5 m` to get the hit point,
  surface normal, material (`0..23`), and wet flag.
- **Walls**: `RoadGround::nearest_wall` queries horizontal wall segments within reach.
- **Distance**: `course_distance` is optional and already returns `found = false` off-course.

### Custom Map Bundle Format

See [MAP_BUNDLE.md](MAP_BUNDLE.md) for the version 1 schema and discovery rules. A bundle is a
self-contained directory outside the repo containing `map.json`, `collision.glb`, and `visual.glb`.

### Steps

1. **Map bundle spec & discovery — implemented**
   - Installed bundles live at `<data folder>/maps/<id>/` and contain `map.json`, `collision.glb`,
     and `visual.glb`. Discovery validates metadata and required GLB files, checks the declared
     collision-file SHA-256, and calculates a bundle hash for later multiplayer verification.
   - Invalid bundles remain discoverable with a validation message, so a map picker can explain
     why one is unavailable.

2. **In-memory `Runway` builder — implemented**
   - Decode embedded glTF positions, indices, material names, and node transforms directly in the
     map's Y-up, meter coordinate frame. Populate `course::Runway` vertices and triangles with the
     mapped surface (`bits` 0..4) and wet flag (`kind` bit 1).
   - Build a spatial lookup tree and call `index_triangles()` so `RoadGround` answers ground and
     surface queries without changes to the physics step. Copy map spawns into `Runway::grid` and
     use explicit wall polylines, or perimeter edges of steep collision triangles when none are
     supplied.
   - Reject meshes above the selected `u16` budget: at most 65,535 vertices and 65,535 triangles.

3. **Custom scene renderer — implemented**
   - `race::CustomScene` uses the engine's glTF loader, `GpuModel`, and `View3D`; it restores the
     bundle's GT4 axes, chunks geometry into 256 m cells, and uses per-mesh frustum culling.
   - Map sky settings supply a gradient background, directional lighting, fog, and draw distance.
     With `--screen race`, `GT4R_RACE="course=tsukuba,cars=1,freeroam=1,visual=<map-id>"` previews an installed
     visual in place of the built-in course scenery; the built-in course still supplies physics in
     this test path.

4. **Test playground — implemented**
   - Generate an external, dependency-free bundle with `tools/freeroam/make_test_playground.py`
     (flat skidpad, ramp and landing, dirt/gravel/grass/wet patches, perimeter walls, reset height,
     and sky settings). For a picker entry, write it to `<data folder>/maps/test_playground/`;
     generated map files stay outside the repository.
   - Windows builds generate the same fixture beside `gt4r.exe` and Windows installs include it
     under `maps/test_playground/`. The app discovers these packaged maps alongside maps in the
     user's data folder, so the test playground is available without a separate install step.
    - Launch it locally with `gt4r <GT4 disc> --custom-map test_playground` (or pass the bundle
      directory directly). This starts a one-car, no-lap free roam using both the bundle's collision
      road and visual scene. The map's `reset_y` respawns a car that falls below its out-of-bounds
      height; the rebindable free-roam reset control returns it to the nearest valid spawn.
    - Keep `--screen race` with `GT4R_RACE="course=tsukuba,cars=1,freeroam=1"` for built-in-course
      regression checks. Online custom-map rooms are covered by Step 6.

5. **Arcade and Free Run entry points — implemented**
   - The app's Quick Race screen lists discovered bundles under **Arcade & Free Run > Custom maps**.
     Choose a car and transmission, then start a local one-car free run on the custom road and scene.
     Invalid bundles stay listed with their validation error.
   - Built-in GT4 courses remain available in the Single Race and license-test free-run lists; the
     Stage 1 `GT4R_RACE="course=tsukuba,cars=1,freeroam=1"` route remains available for regression
     testing. The original disc-menu scripts are unchanged.

6. **Multiplayer map sync — implemented**
   - The online course picker lists valid installed bundles. Selecting one forces free roam and
     carries its custom ID and `bundle_hash` in the host's lobby record and the session course ID.
   - Each guest acknowledges its installed bundle hash. Readiness and the host's start are blocked
     while any copy is missing the map or has a different hash; each machine validates again when
     the race loads and refuses the race with a clear message if its copy is missing or changed.
   - Custom maps use the Stage 1 free-roam room flow, including join-in-progress and live garage car
     swaps. Every racing copy runs its local map files; bundles are not transferred through the
     session. Built-in course rooms continue to use their existing labels and behavior.

---

## Stage 3: External World Conversion Pipeline (e.g. *ARK: Survival Evolved*)

Once Stage 2 loads custom map bundles, bringing in a region from an external 3D game is an
offline conversion workflow run locally against the user's own installed game files.
The implementation order is in [INTEGRATED_PLAN.md](INTEGRATED_PLAN.md); the Unity authoring
workflow is in [UNITY-PIPELINE.md](UNITY-PIPELINE.md), and shared coordinate and surface rules are
in [CONTRACTS.md](CONTRACTS.md).

### Steps

1. **Region extraction**
   - The planned local importer reads a bounded, drivable area (for example, Herbivore Island or
     South Beach from *The Island* in ARK) from the user's own installation and writes a local map
     bundle. Game files and extracted assets stay outside the repository.
   - Start with a modest footprint (~1–2 km across) before scaling up.

2. **Mesh splitting & cleanup (offline script / Blender pipeline)**
   - **Visual chunks**: Split terrain and static props (rocks, trees, ruins) into spatial chunks,
     decimate distant geometry, and bake simple vertex/ambient lighting so the scene renders
     cleanly and fast.
   - **Collision mesh**:
      - Simplify terrain into a smooth, hole-free drivable mesh under the `Runway` triangle
        budget (decimate flat areas aggressively; keep resolution on hills and trails).
      - Map source layers to explicit numeric GT4 surface IDs and wet states in the recipe; do not
        infer unverified GT4 surface names. See [CONTRACTS.md](CONTRACTS.md).
     - Convert steep cliffs, large boulders, and tree trunks into wall segments so cars slide
       and bounce instead of snagging on raw prop meshes.

3. **Spawns & boundaries**
   - Author spawn points on flat beaches or clearings in `map.json`.
   - Set a water/out-of-bounds height threshold that respawns the car back on the nearest dry
     spawn point.

4. **Drive together**
   - Drop the finished bundle into the custom maps folder, host a Stage 1 free-roam room on it,
     and bring tuned GT4 garage cars into the world.
