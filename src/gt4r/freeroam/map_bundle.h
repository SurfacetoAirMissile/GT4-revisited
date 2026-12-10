#pragma once

// Custom free-roam map metadata and installed bundle discovery (docs/freeroam/MAP_BUNDLE.md).

#include "gt4r/base/types.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace gt4r::freeroam {

using Vec3 = std::array<float, 3>;

struct SpawnPoint {
    Vec3 pos{};
    float heading = 0; // radians about +Y
};

struct WallPolyline {
    std::vector<Vec3> points;
    bool closed = false;
};

struct SurfaceMapping {
    int surface = 0; // GT4 surface index, 0..23
    bool wet = false;
};

struct SkySettings {
    Vec3 background_color{0.25f, 0.45f, 0.7f};
    Vec3 sun_direction{0.3f, -1.0f, 0.2f};
    Vec3 sun_color{1.0f, 1.0f, 1.0f};
    Vec3 ambient_color{0.35f, 0.35f, 0.4f};
    Vec3 fog_color{0.65f, 0.72f, 0.8f};
    float fog_start = 500;
    float fog_end = 1000;
};

struct MapBundle {
    std::string id;
    std::string name;
    std::string directory;
    u32 version = 0;
    std::vector<SpawnPoint> spawns;
    std::vector<WallPolyline> walls;
    std::optional<float> reset_y;
    SkySettings sky;
    bool has_sky = false;
    std::map<std::string, SurfaceMapping> materials;
    std::string collision_hash; // SHA-256 of collision.glb
    std::string bundle_hash;    // SHA-256 of map.json, collision.glb and visual.glb, in that order
    std::string error;          // empty when the bundle is valid

    bool valid() const { return error.empty() && !bundle_hash.empty(); }
    std::string collision_file() const;
    std::string visual_file() const;
};

// Reads and validates one directory. The directory's final component must equal map.json's id.
MapBundle load_map_bundle(const std::string& directory);

// Discovers each immediate subdirectory of <data_dir>/maps. Invalid directories are returned
// too, with their error set, so a later map picker can explain why a map was skipped.
std::vector<MapBundle> discover_maps(const std::string& data_dir);

} // namespace gt4r::freeroam
