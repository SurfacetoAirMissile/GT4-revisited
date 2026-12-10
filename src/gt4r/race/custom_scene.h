#pragma once

// Render one custom free-roam bundle's visual.glb (docs/freeroam/MAP_BUNDLE.md).

#include "gt4r/freeroam/map_bundle.h"

#include "formats/model/gltf.h"
#include "render/gpu_model.h"
#include "render/view3d.h"

#include <memory>
#include <string>
#include <vector>

namespace gt4r::race {

namespace render = gt3r::render;

// The engine's glTF reader returns the model in GT3's half-turned axes. Convert it back to the
// bundle's GT4 Y-up frame, then split triangles into spatial chunks for View3D's mesh culling.
gt3r::scene::Model custom_scene_model(ByteSpan visual_glb, const std::string& name, float chunk_size = 256.0f);

class CustomScene {
public:
    CustomScene(render::GpuContext& ctx, const freeroam::MapBundle& map);

    // Adds a camera-facing gradient sky and the visual chunks. The sky is first, before every
    // opaque draw; chunk meshes are frustum-culled by GpuModel's bounds.
    void add_items(std::vector<render::DrawItem>& items, const render::Mat4& view, float fovy, float aspect, float far_clip) const;
    void apply_draw_options(render::DrawOptions& options, float far_clip) const;
    float far_clip() const { return far_clip_; }
    size_t chunk_count() const { return scene_ ? scene_->meshes().size() : 0; }

private:
    freeroam::SkySettings sky_settings_;
    float far_clip_ = 1000;
    std::unique_ptr<render::GpuModel> scene_;
    std::unique_ptr<render::GpuModel> sky_gpu_;
};

} // namespace gt4r::race
