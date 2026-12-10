#include "gt4r/freeroam/map_bundle.h"

#include "base/file.h"
#include "base/sha256.h"
#include "formats/json.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>

namespace gt4r::freeroam {

namespace {

constexpr size_t kMaxManifestBytes = 1024 * 1024;
constexpr size_t kHashChunkBytes = 64 * 1024;
constexpr u32 kJsonChunk = 0x4E4F534A; // "JSON", little endian

std::string join_path(const std::string& directory, const std::string& file) {
    if (directory.empty() || directory.back() == '/' || directory.back() == '\\') return directory + file;
    return directory + "/" + file;
}

std::string directory_name(std::string path) {
    while (path.size() > 1 && (path.back() == '/' || path.back() == '\\')) path.pop_back();
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

bool valid_id(const std::string& id) {
    if (id.empty() || id.size() > 64 || !((id[0] >= 'a' && id[0] <= 'z') || (id[0] >= '0' && id[0] <= '9'))) return false;
    for (char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    return true;
}

u32 little_u32(const u8* p) { return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24); }

std::string hex_digest(const std::array<u8, 32>& digest) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (u8 b : digest) out += kHex[b >> 4], out += kHex[b & 15];
    return out;
}

void hash_piece_header(gt3r::Sha256& hash, std::string_view name, u64 size) {
    const u8 separator = 0;
    hash.update(gt3r::ByteSpan(reinterpret_cast<const u8*>(name.data()), name.size()));
    hash.update(gt3r::ByteSpan(&separator, 1));
    u8 length[8];
    for (int i = 0; i < 8; ++i) length[i] = u8(size >> (i * 8));
    hash.update(gt3r::ByteSpan(length, sizeof length));
}

void hash_piece(gt3r::Sha256& hash, std::string_view name, gt3r::ByteSpan bytes) {
    hash_piece_header(hash, name, bytes.size());
    hash.update(bytes);
}

bool hash_glb(const std::string& path, std::string_view name, gt3r::Sha256& bundle_hash,
              gt3r::Sha256* collision_hash, std::string& error) {
    std::unique_ptr<gt3r::File> file = gt3r::File::open(path);
    if (!file) {
        error = "cannot read " + std::string(name);
        return false;
    }
    const u64 size = file->size();
    if (size < 20 || size > std::numeric_limits<u32>::max()) {
        error = std::string(name) + " is not a valid GLB 2.0 file";
        return false;
    }
    u8 header[20];
    file->read_at(0, header, sizeof header);
    if (header[0] != 'g' || header[1] != 'l' || header[2] != 'T' || header[3] != 'F' || little_u32(header + 4) != 2 ||
        little_u32(header + 8) != size || little_u32(header + 16) != kJsonChunk) {
        error = std::string(name) + " is not a valid GLB 2.0 file";
        return false;
    }
    const u32 json_size = little_u32(header + 12);
    if (json_size < 4 || (json_size & 3) != 0 || u64(json_size) > size - 20) {
        error = std::string(name) + " has an invalid GLB JSON chunk";
        return false;
    }

    hash_piece_header(bundle_hash, name, size);
    std::vector<u8> chunk(std::min<u64>(size, kHashChunkBytes));
    gt3r::Sha256 file_hash;
    for (u64 offset = 0; offset < size;) {
        const size_t count = size_t(std::min<u64>(chunk.size(), size - offset));
        file->read_at(offset, chunk.data(), count);
        const gt3r::ByteSpan bytes(chunk.data(), count);
        bundle_hash.update(bytes);
        if (collision_hash) file_hash.update(bytes);
        offset += count;
    }
    if (collision_hash) *collision_hash = std::move(file_hash);
    return true;
}

bool number(const gt3r::json::Value& value, float& out, const std::string& label, std::string& error) {
    if (!value.is_number() || !std::isfinite(value.number()) || std::abs(value.number()) > std::numeric_limits<float>::max()) {
        error = label + " must be a finite number";
        return false;
    }
    out = float(value.number());
    return true;
}

bool vec3(const gt3r::json::Value& value, Vec3& out, const std::string& label, std::string& error) {
    if (!value.is_array() || value.size() != 3) {
        error = label + " must be an array of three numbers";
        return false;
    }
    for (size_t i = 0; i < out.size(); ++i)
        if (!number(value[i], out[i], label + "[" + std::to_string(i) + "]", error)) return false;
    return true;
}

bool color(const gt3r::json::Value& value, Vec3& out, const std::string& label, std::string& error) {
    if (!vec3(value, out, label, error)) return false;
    for (float channel : out)
        if (channel < 0 || channel > 1) {
            error = label + " channels must be in the range 0..1";
            return false;
        }
    return true;
}

bool parse_sky(const gt3r::json::Value& value, SkySettings& sky, std::string& error) {
    if (!value.is_object()) {
        error = "sky must be an object";
        return false;
    }
    if (value.has("background_color") && !color(value["background_color"], sky.background_color, "sky.background_color", error)) return false;
    if (value.has("sun_direction") && !vec3(value["sun_direction"], sky.sun_direction, "sky.sun_direction", error)) return false;
    if (value.has("sun_color") && !color(value["sun_color"], sky.sun_color, "sky.sun_color", error)) return false;
    if (value.has("ambient_color") && !color(value["ambient_color"], sky.ambient_color, "sky.ambient_color", error)) return false;
    if (value.has("fog_color") && !color(value["fog_color"], sky.fog_color, "sky.fog_color", error)) return false;
    if (value.has("fog_start") && !number(value["fog_start"], sky.fog_start, "sky.fog_start", error)) return false;
    if (value.has("fog_end") && !number(value["fog_end"], sky.fog_end, "sky.fog_end", error)) return false;
    const double sun_length_squared = double(sky.sun_direction[0]) * sky.sun_direction[0] +
                                     double(sky.sun_direction[1]) * sky.sun_direction[1] +
                                     double(sky.sun_direction[2]) * sky.sun_direction[2];
    if (sun_length_squared == 0) {
        error = "sky.sun_direction must not be zero";
        return false;
    }
    if (sky.fog_start < 0 || sky.fog_end < sky.fog_start) {
        error = "sky fog distances must satisfy 0 <= fog_start <= fog_end";
        return false;
    }
    return true;
}

bool parse_manifest(const gt3r::json::Value& root, MapBundle& map) {
    if (!root.is_object()) {
        map.error = "map.json must contain an object";
        return false;
    }
    const gt3r::json::Value& id = root["id"];
    if (!id.is_string() || !valid_id(id.string())) {
        map.error = "id must be 1-64 lowercase letters, digits, _ or -, starting with a letter or digit";
        return false;
    }
    map.id = id.string();
    if (map.id != directory_name(map.directory)) {
        map.error = "map directory name must match id \"" + map.id + "\"";
        return false;
    }
    const gt3r::json::Value& name = root["name"];
    if (!name.is_string() || name.string().empty() || name.string().size() > 128) {
        map.error = "name must contain 1-128 UTF-8 bytes";
        return false;
    }
    map.name = name.string();
    const gt3r::json::Value& version = root["version"];
    if (!version.is_number() || !std::isfinite(version.number()) || version.number() != 1) {
        map.error = "version must be 1";
        return false;
    }
    map.version = 1;

    const gt3r::json::Value& collision_hash = root["collision_hash"];
    if (!collision_hash.is_string() || collision_hash.string().size() != 64 ||
        !std::all_of(collision_hash.string().begin(), collision_hash.string().end(), [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        })) {
        map.error = "collision_hash must be 64 lowercase hexadecimal characters";
        return false;
    }
    map.collision_hash = collision_hash.string();

    const gt3r::json::Value& spawns = root["spawns"];
    if (!spawns.is_array() || spawns.size() == 0) {
        map.error = "spawns must be a non-empty array";
        return false;
    }
    for (size_t i = 0; i < spawns.size(); ++i) {
        const gt3r::json::Value& item = spawns[i];
        SpawnPoint spawn;
        if (!item.is_object() || !vec3(item["pos"], spawn.pos, "spawns[" + std::to_string(i) + "].pos", map.error) ||
            !number(item["heading"], spawn.heading, "spawns[" + std::to_string(i) + "].heading", map.error)) {
            if (map.error.empty()) map.error = "each spawn must be an object with pos and heading";
            return false;
        }
        map.spawns.push_back(spawn);
    }

    if (root.has("walls")) {
        const gt3r::json::Value& walls = root["walls"];
        if (!walls.is_array()) {
            map.error = "walls must be an array";
            return false;
        }
        for (size_t i = 0; i < walls.size(); ++i) {
            const gt3r::json::Value& item = walls[i];
            if (!item.is_object() || !item["points"].is_array() || item["points"].size() < 2) {
                map.error = "walls[" + std::to_string(i) + "] must have at least two points";
                return false;
            }
            WallPolyline wall;
            const gt3r::json::Value& closed = item["closed"];
            if (!item.has("closed") || closed.type() != gt3r::json::Value::Type::Bool) {
                map.error = "walls[" + std::to_string(i) + "].closed must be a boolean";
                return false;
            }
            wall.closed = closed.boolean(false);
            for (size_t j = 0; j < item["points"].size(); ++j) {
                Vec3 point{};
                if (!vec3(item["points"][j], point, "walls[" + std::to_string(i) + "].points[" + std::to_string(j) + "]", map.error)) return false;
                wall.points.push_back(point);
            }
            if (wall.closed && wall.points.size() < 3) {
                map.error = "closed walls must have at least three points";
                return false;
            }
            map.walls.push_back(std::move(wall));
        }
    }

    if (root.has("reset_y")) {
        float reset_y = 0;
        if (!number(root["reset_y"], reset_y, "reset_y", map.error)) return false;
        map.reset_y = reset_y;
    }
    if (root.has("sky")) {
        if (!parse_sky(root["sky"], map.sky, map.error)) return false;
        map.has_sky = true;
    }

    const gt3r::json::Value& materials = root["materials"];
    if (!materials.is_object() || materials.size() == 0) {
        map.error = "materials must be a non-empty object";
        return false;
    }
    for (const auto& [material_name, value] : materials.members()) {
        if (material_name.empty() || !value.is_object()) {
            map.error = "each materials entry must have a non-empty name and an object value";
            return false;
        }
        const gt3r::json::Value& surface = value["surface"];
        if (!surface.is_number() || !std::isfinite(surface.number()) || surface.number() < 0 || surface.number() > 23 ||
            std::floor(surface.number()) != surface.number()) {
            map.error = "materials.\"" + material_name + "\".surface must be an integer in the range 0..23";
            return false;
        }
        const gt3r::json::Value& wet = value["wet"];
        if (value.has("wet") && wet.type() != gt3r::json::Value::Type::Bool) {
            map.error = "materials.\"" + material_name + "\".wet must be a boolean";
            return false;
        }
        map.materials.emplace(material_name, SurfaceMapping{surface.integer(), wet.boolean(false)});
    }
    return true;
}

} // namespace

std::string MapBundle::collision_file() const { return join_path(directory, "collision.glb"); }
std::string MapBundle::visual_file() const { return join_path(directory, "visual.glb"); }

MapBundle load_map_bundle(const std::string& directory) {
    MapBundle map;
    map.directory = directory;
    map.id = directory_name(directory); // Retain a useful label even when map.json is malformed.
    try {
        const std::optional<gt3r::Bytes> manifest = gt3r::read_host_file(join_path(directory, "map.json"));
        if (!manifest) {
            map.error = "cannot read map.json";
            return map;
        }
        if (manifest->size() > kMaxManifestBytes) {
            map.error = "map.json exceeds the 1 MiB size limit";
            return map;
        }
        const std::string text(manifest->begin(), manifest->end());
        const gt3r::json::Value root = gt3r::json::Value::parse(text);
        if (!parse_manifest(root, map)) return map;

        gt3r::Sha256 bundle_hash;
        const gt3r::ByteSpan manifest_bytes(manifest->data(), manifest->size());
        hash_piece(bundle_hash, "map.json", manifest_bytes);
        gt3r::Sha256 collision_hash;
        if (!hash_glb(map.collision_file(), "collision.glb", bundle_hash, &collision_hash, map.error) ||
            !hash_glb(map.visual_file(), "visual.glb", bundle_hash, nullptr, map.error)) return map;
        const std::string actual_collision_hash = hex_digest(collision_hash.finish());
        if (actual_collision_hash != map.collision_hash) {
            map.error = "collision_hash does not match collision.glb";
            return map;
        }
        map.bundle_hash = hex_digest(bundle_hash.finish());
    } catch (const std::exception& e) {
        map.error = e.what();
    }
    return map;
}

std::vector<MapBundle> discover_maps(const std::string& data_dir) {
    std::vector<MapBundle> maps;
    if (data_dir.empty()) return maps;
    const std::string root = join_path(data_dir, "maps");
    for (const gt3r::HostDirEntry& entry : gt3r::host_dir_entries(root))
        if (entry.dir) maps.push_back(load_map_bundle(join_path(root, entry.name)));
    return maps;
}

} // namespace gt4r::freeroam
