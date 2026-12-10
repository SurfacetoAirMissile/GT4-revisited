// Custom visual.glb import, GT4-axis restoration, and spatial mesh chunking.

#include "test_framework.h"

#include "gt4r/race/custom_scene.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

using namespace gt4r;

namespace {

Bytes visual_glb() {
    Bytes bin;
    auto f32 = [&](float value) {
        const u32 bits = std::bit_cast<u32>(value);
        for (int i = 0; i < 4; ++i) bin.push_back(u8(bits >> (i * 8)));
    };
    auto u16le = [&](u16 value) { bin.push_back(u8(value)), bin.push_back(u8(value >> 8)); };
    for (const std::array<float, 3>& p : {std::array<float, 3>{0, 0, 0}, {0, 0, 10}, {10, 0, 10},
                                         {300, 0, 0}, {300, 0, 10}, {310, 0, 10}})
        for (float v : p) f32(v);
    for (u16 i : std::array<u16, 6>{0, 1, 2, 3, 4, 5}) u16le(i);
    const std::string json =
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0,\"translation\":[5,0,0]}],\"meshes\":[{\"primitives\":["
        "{\"attributes\":{\"POSITION\":0},\"indices\":1,\"material\":0}]}],"
        "\"materials\":[{\"name\":\"terrain\"}],\"buffers\":[{\"byteLength\":84}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":72},{\"buffer\":0,\"byteOffset\":72,\"byteLength\":12}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":6,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"}]}";
    std::string padded_json = json;
    while ((padded_json.size() & 3) != 0) padded_json += ' ';
    const u32 total = u32(12 + 8 + padded_json.size() + 8 + bin.size());
    Bytes glb(total, 0);
    glb[0] = 'g', glb[1] = 'l', glb[2] = 'T', glb[3] = 'F';
    gt3r::wr32(glb, 4, 2), gt3r::wr32(glb, 8, total), gt3r::wr32(glb, 12, u32(padded_json.size()));
    glb[16] = 'J', glb[17] = 'S', glb[18] = 'O', glb[19] = 'N';
    std::copy(padded_json.begin(), padded_json.end(), glb.begin() + 20);
    const size_t bin_header = 20 + padded_json.size();
    gt3r::wr32(glb, bin_header, u32(bin.size()));
    glb[bin_header + 4] = 'B', glb[bin_header + 5] = 'I', glb[bin_header + 6] = 'N';
    std::copy(bin.begin(), bin.end(), glb.begin() + ptrdiff_t(bin_header + 8));
    return glb;
}

} // namespace

TEST(freeroam_custom_scene_chunks_and_coordinates) {
    const Bytes source = visual_glb();
    const gt3r::scene::Model model = race::custom_scene_model(ByteSpan(source), "test-map");
    CHECK(model.meshes.size() == 2);
    CHECK(model.meshes[0].indices.size() == 3 && model.meshes[1].indices.size() == 3);
    CHECK(model.meshes[0].name.find("chunk_0_") != std::string::npos);
    CHECK(model.meshes[1].name.find("chunk_1_") != std::string::npos);
    CHECK(std::abs(model.meshes[0].vertices[0].pos[0] - 5.0f) < 1e-5f);
    CHECK(std::abs(model.meshes[1].vertices[0].pos[0] - 305.0f) < 1e-5f);
    CHECK(std::abs(model.meshes[0].vertices[0].pos[2]) < 1e-5f);
    CHECK(model.textures.size() == 1); // the glTF importer's shared white texture
}
