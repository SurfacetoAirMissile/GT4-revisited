// Custom collision.glb decoding into course::Runway and RoadGround queries.

#include "test_framework.h"

#include "gt4r/freeroam/runway_builder.h"
#include "gt4r/sim/ground.h"

#include "base/file.h"
#include "base/sha256.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <filesystem>

using namespace gt4r;

namespace {

Bytes collision_glb() {
    Bytes bin;
    auto append_u16 = [&](u16 value) { bin.push_back(u8(value)), bin.push_back(u8(value >> 8)); };
    auto f32 = [&](float value) {
        const u32 bits = std::bit_cast<u32>(value);
        for (int i = 0; i < 4; ++i) bin.push_back(u8(bits >> (i * 8)));
    };
    // Two upward-facing triangles in a 10 m square; a node moves the mesh 5 m along +X.
    for (const std::array<float, 3>& p : {std::array<float, 3>{0, 0, 0}, {0, 0, 10}, {10, 0, 10}, {10, 0, 0}})
        for (float v : p) f32(v);
    for (u16 i : std::array<u16, 6>{0, 1, 2, 0, 3, 2}) append_u16(i); // the second triangle is deliberately wound downward

    const std::string json =
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0,\"translation\":[5,0,0]}],\"meshes\":[{\"primitives\":["
        "{\"attributes\":{\"POSITION\":0},\"indices\":1,\"material\":0},"
        "{\"attributes\":{\"POSITION\":0},\"indices\":2,\"material\":1}]}],"
        "\"materials\":[{\"name\":\"paved\"},{\"name\":\"loose\"}],"
        "\"buffers\":[{\"byteLength\":60}],\"bufferViews\":["
        "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":48},"
        "{\"buffer\":0,\"byteOffset\":48,\"byteLength\":6},"
        "{\"buffer\":0,\"byteOffset\":54,\"byteLength\":6}],\"accessors\":["
        "{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"},"
        "{\"bufferView\":2,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]}";
    std::string padded_json = json;
    while ((padded_json.size() & 3) != 0) padded_json += ' ';
    const u32 total_size = u32(12 + 8 + padded_json.size() + 8 + bin.size());
    Bytes glb(total_size, 0);
    glb[0] = 'g', glb[1] = 'l', glb[2] = 'T', glb[3] = 'F';
    gt3r::wr32(glb, 4, 2), gt3r::wr32(glb, 8, total_size), gt3r::wr32(glb, 12, u32(padded_json.size()));
    glb[16] = 'J', glb[17] = 'S', glb[18] = 'O', glb[19] = 'N';
    std::copy(padded_json.begin(), padded_json.end(), glb.begin() + 20);
    const size_t bin_header = 20 + padded_json.size();
    gt3r::wr32(glb, bin_header, u32(bin.size()));
    glb[bin_header + 4] = 'B', glb[bin_header + 5] = 'I', glb[bin_header + 6] = 'N';
    std::copy(bin.begin(), bin.end(), glb.begin() + ptrdiff_t(bin_header + 8));
    return glb;
}

Bytes steep_triangle_glb() {
    Bytes bin;
    for (float value : {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 4.0f, 0.0f, 4.0f, 4.0f}) {
        const u32 bits = std::bit_cast<u32>(value);
        for (int i = 0; i < 4; ++i) bin.push_back(u8(bits >> (i * 8)));
    }
    for (u16 index : std::array<u16, 3>{0, 1, 2}) bin.push_back(u8(index)), bin.push_back(u8(index >> 8));
    const std::string json =
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},"
        "\"indices\":1,\"material\":0}]}],\"materials\":[{\"name\":\"paved\"}],"
        "\"buffers\":[{\"byteLength\":42}],\"bufferViews\":[{\"buffer\":0,\"byteLength\":36},"
        "{\"buffer\":0,\"byteOffset\":36,\"byteLength\":6}],\"accessors\":["
        "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]}";
    std::string padded_json = json;
    while ((padded_json.size() & 3) != 0) padded_json += ' ';
    const u32 total_size = u32(12 + 8 + padded_json.size() + 8 + ((bin.size() + 3) & ~size_t(3)));
    Bytes glb(total_size, 0);
    glb[0] = 'g', glb[1] = 'l', glb[2] = 'T', glb[3] = 'F';
    gt3r::wr32(glb, 4, 2), gt3r::wr32(glb, 8, total_size), gt3r::wr32(glb, 12, u32(padded_json.size()));
    glb[16] = 'J', glb[17] = 'S', glb[18] = 'O', glb[19] = 'N';
    std::copy(padded_json.begin(), padded_json.end(), glb.begin() + 20);
    const size_t bin_header = 20 + padded_json.size();
    gt3r::wr32(glb, bin_header, u32((bin.size() + 3) & ~size_t(3)));
    glb[bin_header + 4] = 'B', glb[bin_header + 5] = 'I', glb[bin_header + 6] = 'N';
    std::copy(bin.begin(), bin.end(), glb.begin() + ptrdiff_t(bin_header + 8));
    return glb;
}

bool write_text(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    return gt3r::write_host_file(path.string(), ByteSpan(reinterpret_cast<const u8*>(text.data()), text.size()));
}

} // namespace

TEST(freeroam_runway_builder_queries) {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "gt4r-test-runway-builder";
    std::filesystem::remove_all(root);
    const std::filesystem::path dir = root / "maps" / "test_pad";
    const Bytes glb = collision_glb();
    const std::string hash = gt3r::sha256_hex(glb);
    const std::string manifest =
        "{\"id\":\"test_pad\",\"name\":\"Test Pad\",\"version\":1,\"collision_hash\":\"" + hash +
        "\",\"spawns\":[{\"pos\":[5,0,5],\"heading\":1.25}],"
        "\"walls\":[{\"closed\":false,\"points\":[[5,0,-2],[5,0,2]]}],"
        "\"materials\":{\"paved\":{\"surface\":0},\"loose\":{\"surface\":1,\"wet\":true}}}";
    CHECK(write_text(dir / "map.json", manifest));
    CHECK(gt3r::write_host_file((dir / "collision.glb").string(), ByteSpan(glb)));
    CHECK(gt3r::write_host_file((dir / "visual.glb").string(), ByteSpan(glb)));

    const freeroam::MapBundle map = freeroam::load_map_bundle(dir.string());
    CHECK(map.valid());
    const course::Runway road = freeroam::load_runway(map);
    CHECK(road.vertices.size() == 8 && road.triangles.size() == 2);
    CHECK(road.grid.size() == 1 && road.grid[0].pos.x == 5 && road.grid[0].heading == 1.25f);
    CHECK(road.min.x == 5 && road.max.x == 15 && road.min.y < 0 && road.max.y > 0);
    CHECK(road.tree_depth == 4 && road.tree.size() == 15 && road.clusters.size() == 16);
    CHECK(road.cells.triangles == 2 && road.wall_segments().size() == 1);

    const sim::RoadGround ground(road);
    sim::GroundHit hit;
    CHECK(ground.under({7, 0, 8}, hit) && hit.material == 0 && !(hit.flags & 2) && std::abs(hit.point.y) < 1e-5f);
    CHECK(ground.under({13, 0, 2}, hit) && hit.material == 1 && (hit.flags & 2) && std::abs(hit.point.y) < 1e-5f);
    float height = 0;
    CHECK(road.height_at(7, 8, 5, height) && std::abs(height) < 1e-5f);
    sim::RoadGround::WallHit wall;
    CHECK(ground.nearest_wall({6, 0, 0}, 2, wall) && std::abs(wall.distance - 1) < 1e-5f);
    bool found_distance = true;
    CHECK(ground.course_distance(std::array<gt3r::ee::F, 3>{gt3r::ee::F(7), gt3r::ee::F(5), gt3r::ee::F(8)}.data(), -1,
                                 &found_distance).host() == 0 && !found_distance);

    freeroam::MapBundle missing_surface = map;
    missing_surface.materials.erase("loose");
    bool rejected = false;
    try {
        (void)freeroam::build_runway(missing_surface, ByteSpan(glb));
    } catch (const FormatError& e) {
        rejected = std::string(e.what()).find("surface mapping") != std::string::npos;
    }
    CHECK(rejected);

    freeroam::MapBundle steep_map = map;
    steep_map.walls.clear();
    const Bytes steep_bytes = steep_triangle_glb();
    const course::Runway steep = freeroam::build_runway(steep_map, ByteSpan(steep_bytes));
    CHECK(steep.wall_segments().size() == 3); // the perimeter edges of the steep triangle

    const Bytes changed{'n', 'o', 'p', 'e'};
    CHECK(gt3r::write_host_file((dir / "collision.glb").string(), ByteSpan(changed)));
    rejected = false;
    try {
        (void)freeroam::load_runway(map);
    } catch (const FormatError& e) {
        rejected = std::string(e.what()).find("changed") != std::string::npos;
    }
    CHECK(rejected);
    std::filesystem::remove_all(root);
}
