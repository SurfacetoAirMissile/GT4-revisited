#include "gt4r/race/custom_scene.h"

#include "base/file.h"
#include "base/log.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>
#include <unordered_map>

namespace gt4r::race {

namespace {

constexpr float kChunkMetres = 256.0f;

u32 rgba(const std::array<float, 3>& rgb) {
    const auto channel = [](float c) { return u32(std::lround(std::clamp(c, 0.0f, 1.0f) * 255.0f)); };
    return channel(rgb[0]) | (channel(rgb[1]) << 8) | (channel(rgb[2]) << 16) | 0xFF000000u;
}

gt3r::scene::Model sky_model(const freeroam::SkySettings& sky) {
    gt3r::scene::Model model;
    model.name = "custom-sky";
    gt3r::scene::Mesh mesh;
    mesh.name = "gradient";
    const u32 top = rgba(sky.background_color), horizon = rgba(sky.fog_color);
    gt3r::scene::Vertex bottom_left, bottom_right, top_right, top_left;
    bottom_left.pos[0] = -1, bottom_left.pos[1] = -1, bottom_left.color = horizon;
    bottom_right.pos[0] = 1, bottom_right.pos[1] = -1, bottom_right.color = horizon;
    top_right.pos[0] = 1, top_right.pos[1] = 1, top_right.color = top;
    top_left.pos[0] = -1, top_left.pos[1] = 1, top_left.color = top;
    for (gt3r::scene::Vertex* v : {&bottom_left, &bottom_right, &top_right, &top_left}) v->normal[2] = 1;
    mesh.vertices = {bottom_left, bottom_right, top_right, top_left};
    mesh.indices = {0, 1, 2, 0, 2, 3};
    gt3r::scene::Primitive p;
    p.index_count = u32(mesh.indices.size()), p.flags = gt3r::scene::kUnlit | gt3r::scene::kDoubleSided;
    mesh.primitives.push_back(p);
    model.meshes.push_back(std::move(mesh));
    model.compute_bounds();
    return model;
}

std::pair<s32, s32> chunk_of(const gt3r::scene::Vertex& v, float size) {
    const double x = std::floor(double(v.pos[0]) / size), z = std::floor(double(v.pos[2]) / size);
    if (x < std::numeric_limits<s32>::min() || x > std::numeric_limits<s32>::max() || z < std::numeric_limits<s32>::min() ||
        z > std::numeric_limits<s32>::max())
        throw FormatError("visual.glb: a vertex is outside the supported chunk grid");
    return {s32(x), s32(z)};
}

} // namespace

gt3r::scene::Model custom_scene_model(ByteSpan visual_glb, const std::string& name, float chunk_size) {
    if (!std::isfinite(chunk_size) || chunk_size <= 0) throw FormatError("custom scene: chunk size must be positive");
    gt3r::GlbOptions options;
    options.reflections = false; // custom world visuals are lit directly, without car environment-map passes
    gt3r::scene::Model source = gt3r::load_glb(visual_glb, options, name);
    if (source.meshes.empty()) throw FormatError("visual.glb: no triangle meshes");

    for (gt3r::scene::Mesh& mesh : source.meshes)
        for (gt3r::scene::Vertex& vertex : mesh.vertices) {
            vertex.pos[0] = -vertex.pos[0], vertex.pos[2] = -vertex.pos[2];
            vertex.normal[0] = -vertex.normal[0], vertex.normal[2] = -vertex.normal[2];
        }

    using Key = std::tuple<size_t, size_t, s32, s32>; // source mesh, primitive, spatial cell
    struct Chunk {
        gt3r::scene::Mesh mesh;
        gt3r::scene::Primitive primitive;
        std::unordered_map<u32, u32> vertex_of;
    };
    std::map<Key, Chunk> chunks;
    for (size_t mi = 0; mi < source.meshes.size(); ++mi) {
        const gt3r::scene::Mesh& mesh = source.meshes[mi];
        for (size_t pi = 0; pi < mesh.primitives.size(); ++pi) {
            const gt3r::scene::Primitive& primitive = mesh.primitives[pi];
            const u64 end = u64(primitive.first_index) + primitive.index_count;
            if (end > mesh.indices.size() || primitive.index_count % 3 != 0) throw FormatError("visual.glb: malformed primitive index range");
            for (u32 at = primitive.first_index; at < end; at += 3) {
                const u32 ids[3] = {mesh.indices[at], mesh.indices[at + 1], mesh.indices[at + 2]};
                for (u32 id : ids)
                    if (id >= mesh.vertices.size()) throw FormatError("visual.glb: triangle index is outside its mesh");
                const gt3r::scene::Vertex& a = mesh.vertices[ids[0]], &b = mesh.vertices[ids[1]], &c = mesh.vertices[ids[2]];
                gt3r::scene::Vertex centre;
                for (int k = 0; k < 3; ++k) centre.pos[k] = (a.pos[k] + b.pos[k] + c.pos[k]) / 3.0f;
                const auto [cx, cz] = chunk_of(centre, chunk_size);
                Chunk& chunk = chunks[{mi, pi, cx, cz}];
                if (chunk.mesh.name.empty()) {
                    chunk.mesh.name = name + "/chunk_" + std::to_string(cx) + "_" + std::to_string(cz) + "/" + std::to_string(mi) +
                                      "/" + std::to_string(pi);
                    chunk.mesh.transform = mesh.transform;
                    chunk.primitive = primitive;
                    chunk.primitive.first_index = 0;
                    chunk.primitive.index_count = 0;
                }
                for (u32 id : ids) {
                    auto [it, inserted] = chunk.vertex_of.emplace(id, u32(chunk.mesh.vertices.size()));
                    if (inserted) chunk.mesh.vertices.push_back(mesh.vertices[id]);
                    chunk.mesh.indices.push_back(it->second);
                    ++chunk.primitive.index_count;
                }
            }
        }
    }

    gt3r::scene::Model out;
    out.name = name;
    out.textures = std::move(source.textures);
    for (auto& [key, chunk] : chunks) {
        (void)key;
        chunk.mesh.primitives.push_back(chunk.primitive);
        out.meshes.push_back(std::move(chunk.mesh));
    }
    if (out.meshes.empty()) throw FormatError("visual.glb: no triangles to draw");
    out.compute_bounds();
    return out;
}

CustomScene::CustomScene(render::GpuContext& ctx, const freeroam::MapBundle& map) : sky_settings_(map.sky) {
    if (!map.valid()) throw FormatError("custom scene: map bundle is invalid: " + map.error);
    const freeroam::MapBundle current = freeroam::load_map_bundle(map.directory);
    if (!current.valid() || current.bundle_hash != map.bundle_hash) throw FormatError("custom scene: map bundle changed after discovery");
    const std::optional<Bytes> visual = gt3r::read_host_file(map.visual_file());
    if (!visual) throw FormatError("custom scene: cannot read visual.glb");
    for (const std::string& warning : gt3r::glb_image_warnings(ByteSpan(*visual))) LOG_WARN("Custom map %s: %s", map.id.c_str(), warning.c_str());
    gt3r::scene::Model model = custom_scene_model(ByteSpan(*visual), map.id);
    if (model.meshes.empty()) throw FormatError("visual.glb: no chunks to upload");
    scene_ = std::make_unique<render::GpuModel>(ctx, model);
    const gt3r::scene::Model background = sky_model(sky_settings_);
    sky_gpu_ = std::make_unique<render::GpuModel>(ctx, background);
    far_clip_ = std::max(sky_settings_.fog_end, 750.0f);
}

void CustomScene::add_items(std::vector<render::DrawItem>& items, const render::Mat4& view, float fovy, float aspect, float far_clip) const {
    if (sky_gpu_) {
        render::DrawItem background;
        background.model = sky_gpu_.get();
        background.background = true;
        const float depth = far_clip * 0.75f;
        const float half_height = depth * std::tan(std::clamp(fovy, 0.01f, 3.13f) * 0.5f) * 1.15f;
        const float half_width = half_height * std::max(aspect, 0.01f) * 1.15f;
        background.transform = render::inverse(view) * render::translate({0, 0, -depth}) * render::scale({half_width, half_height, 1});
        items.push_back(background);
    }
    if (scene_) {
        render::DrawItem world;
        world.model = scene_.get();
        world.transform = render::Mat4::identity();
        items.push_back(world);
    }
}

void CustomScene::apply_draw_options(render::DrawOptions& options, float far_clip) const {
    options.clear[0] = sky_settings_.background_color[0], options.clear[1] = sky_settings_.background_color[1],
    options.clear[2] = sky_settings_.background_color[2];
    options.clear[3] = 1.0f;
    options.frustum_cull = true, options.sort_blended = true;
    options.far_clip = far_clip, options.draw_distance = far_clip;
    // The bundle stores the direction sunlight travels (down from the sun); the renderer's
    // directional light points back toward its source.
    options.light_dir = render::normalize({-sky_settings_.sun_direction[0], -sky_settings_.sun_direction[1], -sky_settings_.sun_direction[2]});
    options.gt3_lighting = true;
    for (int i = 0; i < 3; ++i) {
        options.light_ambient[i] = sky_settings_.ambient_color[size_t(i)];
        options.light_diffuse[i] = sky_settings_.sun_color[size_t(i)];
        options.light_specular[i] = sky_settings_.sun_color[size_t(i)];
        options.fog_color[i] = sky_settings_.fog_color[size_t(i)];
        options.env_sky[i] = sky_settings_.background_color[size_t(i)];
        options.env_horizon[i] = sky_settings_.fog_color[size_t(i)];
        options.env_ground[i] = sky_settings_.fog_color[size_t(i)];
    }
    options.fog = sky_settings_.fog_end > sky_settings_.fog_start;
    options.fog_gt3 = false;
    options.fog_start = sky_settings_.fog_start, options.fog_end = sky_settings_.fog_end, options.fog_max = 1.0f;
}

} // namespace gt4r::race
