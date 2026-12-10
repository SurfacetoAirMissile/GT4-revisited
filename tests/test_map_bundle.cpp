// Custom free-roam bundle metadata, validation, hashes, and local discovery.

#include "test_framework.h"

#include "gt4r/freeroam/map_bundle.h"

#include "base/file.h"
#include "base/sha256.h"

#include <algorithm>
#include <filesystem>

using namespace gt4r;

namespace {

std::filesystem::path test_root() { return std::filesystem::temp_directory_path() / "gt4r-test-map-bundle"; }

Bytes glb(std::string json = R"({"asset":{"version":"2.0"}})") {
    while ((json.size() & 3) != 0) json += ' ';
    Bytes bytes(20 + json.size(), 0);
    bytes[0] = 'g', bytes[1] = 'l', bytes[2] = 'T', bytes[3] = 'F';
    gt3r::wr32(bytes, 4, 2);
    gt3r::wr32(bytes, 8, u32(bytes.size()));
    gt3r::wr32(bytes, 12, u32(json.size()));
    bytes[16] = 'J', bytes[17] = 'S', bytes[18] = 'O', bytes[19] = 'N';
    std::copy(json.begin(), json.end(), bytes.begin() + 20);
    return bytes;
}

bool write(const std::filesystem::path& path, const Bytes& bytes) {
    std::filesystem::create_directories(path.parent_path());
    return gt3r::write_host_file(path.string(), gt3r::ByteSpan(bytes));
}

bool write_text(const std::filesystem::path& path, const std::string& text) {
    return write(path, Bytes(text.begin(), text.end()));
}

std::string manifest(const std::string& collision_hash, const std::string& id = "test_pad") {
    return "{"
           "\"id\":\"" + id + "\","
           "\"name\":\"Test Pad\","
           "\"version\":1,"
           "\"collision_hash\":\"" + collision_hash + "\","
           "\"spawns\":[{\"pos\":[0,0,0],\"heading\":0}],"
           "\"walls\":[{\"closed\":true,\"points\":[[-2,0,-2],[2,0,-2],[2,0,2]]}],"
           "\"reset_y\":-10,"
           "\"sky\":{\"fog_start\":100,\"fog_end\":500},"
           "\"materials\":{\"asphalt\":{\"surface\":0},\"wet\":{\"surface\":1,\"wet\":true}}"
           "}";
}

void install_map(const std::filesystem::path& root, const Bytes& collision, const Bytes& visual) {
    const std::filesystem::path map = root / "maps" / "test_pad";
    write_text(map / "map.json", manifest(gt3r::sha256_hex(collision)));
    write(map / "collision.glb", collision);
    write(map / "visual.glb", visual);
}

} // namespace

TEST(freeroam_map_bundle_load_and_hash) {
    const std::filesystem::path root = test_root();
    std::filesystem::remove_all(root);
    const Bytes collision = glb();
    const Bytes visual = glb(R"({"asset":{"version":"2.0"},"extras":{"scene":"test"}})");
    install_map(root, collision, visual);

    const std::filesystem::path directory = root / "maps" / "test_pad";
    const freeroam::MapBundle map = freeroam::load_map_bundle(directory.string());
    CHECK(map.valid());
    CHECK(map.id == "test_pad" && map.name == "Test Pad" && map.version == 1);
    CHECK(map.spawns.size() == 1 && map.spawns[0].pos == (freeroam::Vec3{0, 0, 0}) && map.spawns[0].heading == 0);
    CHECK(map.walls.size() == 1 && map.walls[0].closed && map.walls[0].points.size() == 3);
    CHECK(map.reset_y && *map.reset_y == -10 && map.has_sky && map.sky.fog_start == 100 && map.sky.fog_end == 500);
    CHECK(map.materials.size() == 2 && map.materials.at("wet").surface == 1 && map.materials.at("wet").wet);
    CHECK(map.collision_hash == gt3r::sha256_hex(collision));
    CHECK(map.bundle_hash.size() == 64);
    CHECK(std::filesystem::path(map.collision_file()) == directory / "collision.glb");

    const std::string original_bundle_hash = map.bundle_hash;
    const freeroam::MapBundle same_map = freeroam::load_map_bundle(directory.string());
    CHECK(same_map.bundle_hash == original_bundle_hash);

    const Bytes changed_visual = glb(R"({"asset":{"version":"2.0"},"extras":{"scene":"changed"}})");
    CHECK(write(directory / "visual.glb", changed_visual));
    const freeroam::MapBundle changed_map = freeroam::load_map_bundle(directory.string());
    CHECK(changed_map.valid() && changed_map.collision_hash == map.collision_hash && changed_map.bundle_hash != original_bundle_hash);

    const Bytes changed_collision = glb(R"({"asset":{"version":"2.0"},"extras":{"ground":"changed"}})");
    CHECK(write(directory / "collision.glb", changed_collision));
    const freeroam::MapBundle mismatched_hash = freeroam::load_map_bundle(directory.string());
    CHECK(!mismatched_hash.valid() && mismatched_hash.error.find("collision_hash") != std::string::npos);
    std::filesystem::remove_all(root);
}

TEST(freeroam_map_bundle_discovery_and_invalid_entries) {
    const std::filesystem::path root = test_root();
    std::filesystem::remove_all(root);
    const Bytes collision = glb();
    install_map(root, collision, glb());
    const std::filesystem::path broken = root / "maps" / "broken";
    CHECK(write_text(broken / "map.json", "{"));

    const std::vector<freeroam::MapBundle> maps = freeroam::discover_maps(root.string());
    CHECK(maps.size() == 2);
    const auto good = std::find_if(maps.begin(), maps.end(), [](const freeroam::MapBundle& map) { return map.id == "test_pad"; });
    const auto bad = std::find_if(maps.begin(), maps.end(), [](const freeroam::MapBundle& map) { return map.directory.find("broken") != std::string::npos; });
    CHECK(good != maps.end() && good->valid());
    CHECK(bad != maps.end() && !bad->valid() && !bad->error.empty());
    CHECK(freeroam::discover_maps("").empty());
    std::filesystem::remove_all(root);
}

TEST(freeroam_map_bundle_rejects_bad_schema_and_glb) {
    const std::filesystem::path root = test_root();
    std::filesystem::remove_all(root);
    const std::filesystem::path directory = root / "maps" / "test_pad";
    const Bytes collision = glb();
    CHECK(write_text(directory / "map.json", manifest(gt3r::sha256_hex(collision), "../escape")));
    CHECK(write(directory / "collision.glb", collision));
    CHECK(write(directory / "visual.glb", glb()));
    freeroam::MapBundle map = freeroam::load_map_bundle(directory.string());
    CHECK(!map.valid() && map.error.find("id") != std::string::npos);

    CHECK(write_text(directory / "map.json", manifest(gt3r::sha256_hex(collision))));
    const std::string bad_surface =
        "{\"id\":\"test_pad\",\"name\":\"Test Pad\",\"version\":1,\"collision_hash\":\"" +
        gt3r::sha256_hex(collision) +
        "\",\"spawns\":[{\"pos\":[0,0,0],\"heading\":0}],\"materials\":{\"road\":{\"surface\":24}}}";
    CHECK(write_text(directory / "map.json", bad_surface));
    map = freeroam::load_map_bundle(directory.string());
    CHECK(!map.valid() && map.error.find("surface") != std::string::npos);

    CHECK(write_text(directory / "map.json", manifest(gt3r::sha256_hex(collision))));
    CHECK(write(directory / "visual.glb", Bytes{'n', 'o', 'p', 'e'}));
    map = freeroam::load_map_bundle(directory.string());
    CHECK(!map.valid() && map.error.find("visual.glb") != std::string::npos);

    std::filesystem::remove_all(root);
}
