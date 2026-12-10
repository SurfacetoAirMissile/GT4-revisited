#include "gt4r/freeroam/runway_builder.h"

#include "base/file.h"
#include "base/sha256.h"
#include "formats/json.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <set>

namespace gt4r::freeroam {

namespace {

using Json = gt3r::json::Value;
using Mat4 = std::array<float, 16>; // column-major

constexpr u32 kJsonChunk = 0x4E4F534A;
constexpr u32 kBinChunk = 0x004E4942;
constexpr size_t kRunwayIndexLimit = 65535;
constexpr int kTreeDepth = 4;

u32 u32_at(ByteSpan bytes, size_t at) {
    if (at > bytes.size() || bytes.size() - at < 4) throw FormatError("GLB: truncated 32-bit value");
    return gt3r::rd32(bytes, at);
}

size_t integer(const Json& value, size_t fallback, const std::string& label) {
    if (value.is_null()) return fallback;
    const double n = value.number(std::numeric_limits<double>::quiet_NaN());
    if (!std::isfinite(n) || n < 0 || std::floor(n) != n || n > double(std::numeric_limits<u32>::max()))
        throw FormatError("glTF: invalid " + label);
    return size_t(n);
}

float finite_float(const Json& value, float fallback, const std::string& label) {
    if (value.is_null()) return fallback;
    const double n = value.number(std::numeric_limits<double>::quiet_NaN());
    if (!std::isfinite(n) || std::abs(n) > std::numeric_limits<float>::max()) throw FormatError("glTF: invalid " + label);
    return float(n);
}

struct ParsedGlb {
    Json doc;
    ByteSpan bin;
    size_t buffer_length = 0;
};

ParsedGlb parse_glb(ByteSpan bytes) {
    if (bytes.size() < 20 || !gt3r::has_magic(bytes, "glTF") || u32_at(bytes, 4) != 2 || u32_at(bytes, 8) != bytes.size())
        throw FormatError("collision.glb: invalid GLB 2.0 header");
    ParsedGlb out;
    size_t at = 12;
    bool first = true, seen_json = false, seen_bin = false;
    while (at < bytes.size()) {
        if (bytes.size() - at < 8) throw FormatError("collision.glb: truncated chunk header");
        const u32 length = u32_at(bytes, at), type = u32_at(bytes, at + 4);
        at += 8;
        if (length > bytes.size() - at) throw FormatError("collision.glb: truncated chunk");
        const ByteSpan chunk = bytes.subspan(at, length);
        if (first && type != kJsonChunk) throw FormatError("collision.glb: JSON must be the first chunk");
        if (type == kJsonChunk) {
            if (seen_json) throw FormatError("collision.glb: repeated JSON chunk");
            out.doc = Json::parse(std::string_view(reinterpret_cast<const char*>(chunk.data()), chunk.size()));
            seen_json = true;
        } else if (type == kBinChunk) {
            if (seen_bin) throw FormatError("collision.glb: repeated BIN chunk");
            out.bin = chunk;
            seen_bin = true;
        }
        const size_t padded = (size_t(length) + 3) & ~size_t(3);
        if (padded > bytes.size() - at) throw FormatError("collision.glb: invalid chunk padding");
        at += padded;
        first = false;
    }
    if (!seen_json || !out.doc.is_object() || out.doc["asset"]["version"].string() != "2.0")
        throw FormatError("collision.glb: missing glTF 2.0 JSON document");
    const Json& buffers = out.doc["buffers"];
    if (!buffers.is_array() || buffers.size() != 1 || buffers[0].has("uri"))
        throw FormatError("collision.glb: use one embedded buffer");
    out.buffer_length = integer(buffers[0]["byteLength"], 0, "buffer length");
    if (!seen_bin || out.buffer_length > out.bin.size() || out.bin.size() - out.buffer_length > 3)
        throw FormatError("collision.glb: BIN chunk does not match the embedded buffer");
    if (out.doc["images"].is_array())
        for (const Json& image : out.doc["images"].items())
            if (image.has("uri")) throw FormatError("collision.glb: external images are not supported");
    return out;
}

struct Accessor {
    const u8* data = nullptr;
    size_t count = 0, stride = 0, component_size = 0;
    int component_type = 0, components = 0;
};

class CollisionReader {
public:
    explicit CollisionReader(ByteSpan bytes) : glb_(parse_glb(bytes)) {}

    const Json& doc() const { return glb_.doc; }

    Accessor accessor(size_t index, const std::string& label) const {
        const Json& accessors = glb_.doc["accessors"];
        if (!accessors.is_array() || index >= accessors.size()) throw FormatError("glTF: " + label + " accessor is out of range");
        const Json& value = accessors[index];
        if (!value.is_object() || value.has("sparse")) throw FormatError("glTF: " + label + " accessor is unsupported");
        const size_t view_index = integer(value["bufferView"], std::numeric_limits<size_t>::max(), label + " bufferView");
        const Json& views = glb_.doc["bufferViews"];
        if (!views.is_array() || view_index >= views.size()) throw FormatError("glTF: " + label + " bufferView is out of range");
        const Json& view = views[view_index];
        if (integer(view["buffer"], 0, label + " buffer") != 0) throw FormatError("glTF: " + label + " uses a missing buffer");

        Accessor out;
        out.component_type = int(integer(value["componentType"], 0, label + " componentType"));
        out.component_size = out.component_type == 5120 || out.component_type == 5121 ? 1
                             : out.component_type == 5122 || out.component_type == 5123 ? 2
                             : out.component_type == 5125 || out.component_type == 5126 ? 4
                                                                                       : 0;
        if (!out.component_size) throw FormatError("glTF: " + label + " has an unsupported component type");
        const std::string type = value["type"].string();
        out.components = type == "SCALAR" ? 1 : type == "VEC2" ? 2 : type == "VEC3" ? 3 : type == "VEC4" ? 4 : 0;
        if (!out.components) throw FormatError("glTF: " + label + " has an unsupported accessor type");
        out.count = integer(value["count"], 0, label + " count");
        const size_t view_offset = integer(view["byteOffset"], 0, label + " view offset");
        const size_t view_length = integer(view["byteLength"], 0, label + " view length");
        const size_t offset = integer(value["byteOffset"], 0, label + " accessor offset");
        const size_t element_size = out.component_size * size_t(out.components);
        out.stride = integer(view["byteStride"], element_size, label + " stride");
        if (out.stride < element_size || (view.has("byteStride") && (out.stride > 252 || (out.stride & 3) != 0)))
            throw FormatError("glTF: invalid " + label + " stride");
        if (offset > view_length || (out.count && (u64(out.count - 1) * out.stride + element_size > u64(view_length - offset))))
            throw FormatError("glTF: " + label + " is outside its bufferView");
        if (view_offset > glb_.buffer_length || view_length > glb_.buffer_length - view_offset)
            throw FormatError("glTF: " + label + " bufferView is outside the embedded buffer");
        const size_t absolute = view_offset + offset;
        if (absolute > glb_.bin.size() || (out.count && (u64(out.count - 1) * out.stride + element_size > glb_.bin.size() - absolute)))
            throw FormatError("glTF: " + label + " is outside the BIN chunk");
        out.data = glb_.bin.data() + absolute;
        return out;
    }

    float position(const Accessor& accessor, size_t index, int component) const {
        if (accessor.component_type != 5126 || accessor.components != 3 || index >= accessor.count)
            throw FormatError("glTF: POSITION must be a FLOAT VEC3 accessor");
        u32 bits = 0;
        std::memcpy(&bits, accessor.data + index * accessor.stride + size_t(component) * 4, sizeof bits);
        float result;
        std::memcpy(&result, &bits, sizeof result);
        if (!std::isfinite(result)) throw FormatError("glTF: POSITION contains a non-finite value");
        return result;
    }

    u32 index(const Accessor& accessor, size_t index) const {
        if (accessor.components != 1 || index >= accessor.count) throw FormatError("glTF: indices must be an unsigned SCALAR accessor");
        const u8* p = accessor.data + index * accessor.stride;
        switch (accessor.component_type) {
        case 5121: return p[0];
        case 5123: return u32(p[0]) | (u32(p[1]) << 8);
        case 5125: return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
        default: throw FormatError("glTF: indices must use UNSIGNED_BYTE, UNSIGNED_SHORT or UNSIGNED_INT");
        }
    }

private:
    ParsedGlb glb_;
};

Mat4 identity() { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; }

std::vector<float> number_array(const Json& value, size_t count, const std::string& label, float fallback) {
    std::vector<float> out(count, fallback);
    if (value.is_null()) return out;
    if (!value.is_array() || value.size() != count) throw FormatError("glTF: invalid " + label);
    for (size_t i = 0; i < count; ++i) out[i] = finite_float(value[i], fallback, label);
    return out;
}

Mat4 local_transform(const Json& node) {
    Mat4 out = identity();
    const bool trs = node.has("translation") || node.has("rotation") || node.has("scale");
    if (node.has("matrix")) {
        if (trs) throw FormatError("glTF: a node cannot have both matrix and TRS transforms");
        const std::vector<float> m = number_array(node["matrix"], 16, "node matrix", 0);
        std::copy(m.begin(), m.end(), out.begin());
        return out;
    }
    const std::vector<float> t = number_array(node["translation"], 3, "node translation", 0);
    const std::vector<float> q = number_array(node["rotation"], 4, "node rotation", 0);
    const std::vector<float> s = number_array(node["scale"], 3, "node scale", 1);
    double x = q[0], y = q[1], z = q[2], w = node.has("rotation") ? q[3] : 1.0;
    const double qlen = std::sqrt(x * x + y * y + z * z + w * w);
    if (qlen == 0) throw FormatError("glTF: node rotation quaternion is zero");
    x /= qlen, y /= qlen, z /= qlen, w /= qlen;
    out[0] = float((1 - 2 * (y * y + z * z)) * s[0]);
    out[1] = float((2 * (x * y + z * w)) * s[0]);
    out[2] = float((2 * (x * z - y * w)) * s[0]);
    out[4] = float((2 * (x * y - z * w)) * s[1]);
    out[5] = float((1 - 2 * (x * x + z * z)) * s[1]);
    out[6] = float((2 * (y * z + x * w)) * s[1]);
    out[8] = float((2 * (x * z + y * w)) * s[2]);
    out[9] = float((2 * (y * z - x * w)) * s[2]);
    out[10] = float((1 - 2 * (x * x + y * y)) * s[2]);
    out[12] = t[0], out[13] = t[1], out[14] = t[2];
    return out;
}

Mat4 multiply(const Mat4& a, const Mat4& b) {
    Mat4 out{};
    for (size_t col = 0; col < 4; ++col)
        for (size_t row = 0; row < 4; ++row)
            for (size_t k = 0; k < 4; ++k) out[col * 4 + row] += a[k * 4 + row] * b[col * 4 + k];
    return out;
}

Vec3 transform_point(const Mat4& m, const Vec3& p) {
    const double x = double(m[0]) * p[0] + double(m[4]) * p[1] + double(m[8]) * p[2] + m[12];
    const double y = double(m[1]) * p[0] + double(m[5]) * p[1] + double(m[9]) * p[2] + m[13];
    const double z = double(m[2]) * p[0] + double(m[6]) * p[1] + double(m[10]) * p[2] + m[14];
    const double w = double(m[3]) * p[0] + double(m[7]) * p[1] + double(m[11]) * p[2] + m[15];
    if (!std::isfinite(w) || std::abs(w) < 1e-12) throw FormatError("glTF: node transform maps a vertex to infinity");
    const Vec3 out{float(x / w), float(y / w), float(z / w)};
    if (!std::isfinite(out[0]) || !std::isfinite(out[1]) || !std::isfinite(out[2])) throw FormatError("glTF: transformed POSITION is not finite");
    return out;
}

course::Vec3 course_vec(const Vec3& v) { return {v[0], v[1], v[2]}; }

struct Bounds2 {
    float min_x = 0, max_x = 0, min_z = 0, max_z = 0;
};

Bounds2 bounds_of(const course::Runway& road, const course::Runway::Triangle& tri) {
    const course::Vec3& a = road.vertices[tri.v[0]].pos;
    const course::Vec3& b = road.vertices[tri.v[1]].pos;
    const course::Vec3& c = road.vertices[tri.v[2]].pos;
    return {std::min({a.x, b.x, c.x}), std::max({a.x, b.x, c.x}), std::min({a.z, b.z, c.z}), std::max({a.z, b.z, c.z})};
}

void build_lookup_tree(course::Runway& road) {
    if (road.triangles.empty()) throw FormatError("collision.glb: no usable triangles");
    road.tree_depth = kTreeDepth;
    road.tree.assign((size_t(1) << kTreeDepth) - 1, 0);
    road.clusters.assign(size_t(1) << kTreeDepth, {});
    std::vector<Bounds2> bounds;
    bounds.reserve(road.triangles.size());
    for (const course::Runway::Triangle& triangle : road.triangles) bounds.push_back(bounds_of(road, triangle));
    std::vector<u16> all;
    all.reserve(road.triangles.size());
    for (u32 i = 0; i < road.triangles.size(); ++i) all.push_back(u16(i));

    std::function<void(size_t, size_t, int, float, float, float, float, const std::vector<u16>&)> split;
    split = [&](size_t node, size_t leaf, int levels, float min_x, float max_x, float min_z, float max_z, const std::vector<u16>& candidates) {
        if (levels == 0) {
            road.clusters[leaf].triangles = candidates;
            return;
        }
        const float width_x = max_x - min_x, width_z = max_z - min_z;
        const u8 axis = width_x >= width_z ? 0 : 2;
        const float lo = axis == 0 ? min_x : min_z, hi = axis == 0 ? max_x : max_z;
        constexpr u8 place = 31; // closest representable split to the middle of the cell
        const float cut = lo + (hi - lo) * (float(place) + 0.5f) / 64.0f;
        road.tree[node] = u8((axis << 6) | place);
        std::vector<u16> left, right;
        left.reserve(candidates.size()), right.reserve(candidates.size());
        for (u16 i : candidates) {
            const Bounds2& b = bounds[i];
            const float a = axis == 0 ? b.min_x : b.min_z, z = axis == 0 ? b.max_x : b.max_z;
            if (a <= cut) left.push_back(i);
            if (z >= cut) right.push_back(i);
        }
        const size_t right_node = node + (size_t(1) << (levels - 1));
        const float left_max_x = axis == 0 ? cut : max_x, left_max_z = axis == 2 ? cut : max_z;
        const float right_min_x = axis == 0 ? cut : min_x, right_min_z = axis == 2 ? cut : min_z;
        split(node + 1, leaf * 2, levels - 1, min_x, left_max_x, min_z, left_max_z, left);
        split(right_node, leaf * 2 + 1, levels - 1, right_min_x, max_x, right_min_z, max_z, right);
    };
    split(0, 0, kTreeDepth, road.min.x, road.max.x, road.min.z, road.max.z, all);
}

using PositionKey = std::array<u32, 3>;
using EdgeKey = std::pair<PositionKey, PositionKey>;

PositionKey key_of(const course::Vec3& p) {
    const float x = p.x == 0 ? 0 : p.x, y = p.y == 0 ? 0 : p.y, z = p.z == 0 ? 0 : p.z;
    return {std::bit_cast<u32>(x), std::bit_cast<u32>(y), std::bit_cast<u32>(z)};
}

void add_walls(course::Runway& road, const MapBundle& map) {
    if (!map.walls.empty()) {
        for (const WallPolyline& line : map.walls) {
            if (line.points.size() < 2 || (line.closed && line.points.size() < 3)) throw FormatError("map.json: invalid wall polyline");
            if (road.wall_vertices.size() + line.points.size() > std::numeric_limits<u32>::max()) throw FormatError("map.json: too many wall points");
            const u32 first = u32(road.wall_vertices.size());
            for (const Vec3& point : line.points) {
                if (!std::isfinite(point[0]) || !std::isfinite(point[1]) || !std::isfinite(point[2])) throw FormatError("map.json: wall points must be finite");
                road.wall_vertices.push_back({course_vec(point), 0});
            }
            for (u32 i = 0; i + 1 < line.points.size(); ++i) road.wall_edges.emplace_back(first + i, first + i + 1);
            if (line.closed) road.wall_edges.emplace_back(first + u32(line.points.size()) - 1, first);
        }
        return;
    }

    struct EdgeInfo {
        course::Vec3 a, b;
        size_t count = 0;
    };
    std::map<EdgeKey, EdgeInfo> edges;
    for (const course::Runway::Triangle& tri : road.triangles) {
        const course::Vec3* p[3] = {&road.vertices[tri.v[0]].pos, &road.vertices[tri.v[1]].pos, &road.vertices[tri.v[2]].pos};
        const double ax = double(p[1]->x) - p[0]->x, ay = double(p[1]->y) - p[0]->y, az = double(p[1]->z) - p[0]->z;
        const double bx = double(p[2]->x) - p[0]->x, by = double(p[2]->y) - p[0]->y, bz = double(p[2]->z) - p[0]->z;
        const double nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
        const double length = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (length == 0 || std::abs(ny) / length >= 0.5) continue; // steeper than 60 degrees
        for (int i = 0; i < 3; ++i) {
            const course::Vec3& a = *p[i], &b = *p[(i + 1) % 3];
            PositionKey ka = key_of(a), kb = key_of(b);
            const bool ordered = ka < kb;
            EdgeInfo& edge = edges[ordered ? EdgeKey{ka, kb} : EdgeKey{kb, ka}];
            if (edge.count == 0) edge.a = ordered ? a : b, edge.b = ordered ? b : a;
            ++edge.count;
        }
    }
    for (const auto& [key, edge] : edges) {
        (void)key;
        if (edge.count != 1) continue;
        const u32 first = u32(road.wall_vertices.size());
        road.wall_vertices.push_back({edge.a, 0}), road.wall_vertices.push_back({edge.b, 0});
        road.wall_edges.emplace_back(first, first + 1);
    }
}

} // namespace

course::Runway build_runway(const MapBundle& map, ByteSpan collision_glb) {
    if (map.spawns.empty()) throw FormatError("map.json: no spawn points");
    if (map.materials.empty()) throw FormatError("map.json: no collision material mappings");

    const CollisionReader reader(collision_glb);
    const Json& doc = reader.doc();
    const Json& nodes = doc["nodes"];
    const Json& meshes = doc["meshes"];
    const Json& materials = doc["materials"];
    if (!nodes.is_array() || !meshes.is_array() || meshes.size() == 0) throw FormatError("collision.glb: no mesh nodes");

    course::Runway road;
    bool have_bounds = false;
    auto add_primitive = [&](const Json& primitive, const Mat4& world) {
        if (integer(primitive["mode"], 4, "primitive mode") != 4) throw FormatError("collision.glb: only triangle-list primitives are supported");
        const Json& attributes = primitive["attributes"];
        if (!attributes.is_object() || !attributes.has("POSITION")) throw FormatError("glTF: triangle primitive has no POSITION accessor");
        if (!primitive.has("material")) throw FormatError("glTF: collision primitives must name a material");
        const size_t material_index = integer(primitive["material"], 0, "material index");
        if (!materials.is_array() || material_index >= materials.size()) throw FormatError("glTF: material index is out of range");
        const std::string material_name = materials[material_index]["name"].string();
        const auto mapping = map.materials.find(material_name);
        if (material_name.empty() || mapping == map.materials.end()) throw FormatError("map.json: no surface mapping for material \"" + material_name + "\"");
        if (mapping->second.surface < 0 || mapping->second.surface > 23) throw FormatError("map.json: surface IDs must be in the range 0..23");

        const Accessor positions = reader.accessor(integer(attributes["POSITION"], 0, "POSITION accessor"), "POSITION");
        if (positions.component_type != 5126 || positions.components != 3 || positions.count == 0)
            throw FormatError("glTF: POSITION must be a non-empty FLOAT VEC3 accessor");
        if (road.vertices.size() + positions.count > kRunwayIndexLimit) throw FormatError("collision.glb: more than 65,535 vertices (Runway uses u16 indices)");
        const u16 base = u16(road.vertices.size());
        for (size_t i = 0; i < positions.count; ++i) {
            const Vec3 p{reader.position(positions, i, 0), reader.position(positions, i, 1), reader.position(positions, i, 2)};
            const course::Vec3 transformed = course_vec(transform_point(world, p));
            if (!have_bounds) road.min = road.max = transformed, have_bounds = true;
            else {
                road.min.x = std::min(road.min.x, transformed.x), road.min.y = std::min(road.min.y, transformed.y), road.min.z = std::min(road.min.z, transformed.z);
                road.max.x = std::max(road.max.x, transformed.x), road.max.y = std::max(road.max.y, transformed.y), road.max.z = std::max(road.max.z, transformed.z);
            }
            road.vertices.push_back({transformed, 0, 255, 127}); // neutral vertex lighting
        }

        std::vector<u32> indices;
        if (primitive.has("indices")) {
            const Accessor source = reader.accessor(integer(primitive["indices"], 0, "index accessor"), "indices");
            if (source.component_type != 5121 && source.component_type != 5123 && source.component_type != 5125)
                throw FormatError("glTF: indices must use an unsigned integer component type");
            if (source.count % 3 != 0 || road.triangles.size() + source.count / 3 > kRunwayIndexLimit)
                throw FormatError("collision.glb: triangle count exceeds the u16 index budget");
            indices.reserve(source.count);
            for (size_t i = 0; i < source.count; ++i) indices.push_back(reader.index(source, i));
        } else {
            indices.reserve(positions.count);
            for (u32 i = 0; i < positions.count; ++i) indices.push_back(i);
        }
        if (indices.empty() || indices.size() % 3 != 0) throw FormatError("glTF: triangle index count is empty or not divisible by three");
        for (size_t i = 0; i < indices.size(); i += 3) {
            u32 a = indices[i], b = indices[i + 1], c = indices[i + 2];
            if (a >= positions.count || b >= positions.count || c >= positions.count) throw FormatError("glTF: triangle index is outside POSITION");
            const course::Vec3& p0 = road.vertices[size_t(base) + a].pos;
            const course::Vec3& p1 = road.vertices[size_t(base) + b].pos;
            const course::Vec3& p2 = road.vertices[size_t(base) + c].pos;
            const double e1x = double(p1.x) - p0.x, e1y = double(p1.y) - p0.y, e1z = double(p1.z) - p0.z;
            const double e2x = double(p2.x) - p0.x, e2y = double(p2.y) - p0.y, e2z = double(p2.z) - p0.z;
            const double ny = e1z * e2x - e1x * e2z;
            const double nx = e1y * e2z - e1z * e2y, nz = e1x * e2y - e1y * e2x;
            if (nx * nx + ny * ny + nz * nz == 0) continue;
            if (ny < 0) std::swap(b, c); // RoadGround casts down onto the upper side of each surface.
            if (road.triangles.size() >= kRunwayIndexLimit) throw FormatError("collision.glb: more than 65,535 triangles (Runway uses u16 indices)");
            course::Runway::Triangle triangle;
            triangle.v = {u16(size_t(base) + a), u16(size_t(base) + b), u16(size_t(base) + c)};
            triangle.bits = u8(mapping->second.surface);
            triangle.kind = mapping->second.wet ? 2 : 0;
            road.triangles.push_back(triangle);
        }
    };

    std::vector<bool> visiting(nodes.size()), visited(nodes.size());
    std::function<void(size_t, const Mat4&, int)> visit = [&](size_t index, const Mat4& parent, int depth) {
        if (index >= nodes.size()) throw FormatError("glTF: child node index is out of range");
        if (depth > 64) throw FormatError("glTF: node hierarchy is too deep");
        if (visiting[index] || visited[index]) throw FormatError("glTF: node appears more than once in the active scene");
        visiting[index] = true;
        const Json& node = nodes[index];
        const Mat4 world = multiply(parent, local_transform(node));
        if (node.has("mesh")) {
            const size_t mesh_index = integer(node["mesh"], 0, "node mesh index");
            if (mesh_index >= meshes.size() || !meshes[mesh_index].is_object() || !meshes[mesh_index]["primitives"].is_array())
                throw FormatError("glTF: node mesh is out of range");
            for (const Json& primitive : meshes[mesh_index]["primitives"].items()) add_primitive(primitive, world);
        }
        const Json& children = node["children"];
        if (!children.is_null() && !children.is_array()) throw FormatError("glTF: node children must be an array");
        for (const Json& child : children.items()) visit(integer(child, nodes.size(), "child node index"), world, depth + 1);
        visiting[index] = false, visited[index] = true;
    };

    std::vector<size_t> roots;
    const Json& scenes = doc["scenes"];
    if (scenes.is_array() && scenes.size()) {
        const size_t scene_index = integer(doc["scene"], 0, "scene index");
        if (scene_index >= scenes.size() || !scenes[scene_index]["nodes"].is_array()) throw FormatError("glTF: active scene is out of range");
        for (const Json& root : scenes[scene_index]["nodes"].items()) roots.push_back(integer(root, nodes.size(), "scene root"));
    } else {
        std::vector<bool> child(nodes.size());
        for (const Json& node : nodes.items())
            for (const Json& value : node["children"].items()) {
                const size_t index = integer(value, nodes.size(), "child node index");
                if (index >= nodes.size()) throw FormatError("glTF: child node index is out of range");
                child[index] = true;
            }
        for (size_t i = 0; i < child.size(); ++i)
            if (!child[i]) roots.push_back(i);
    }
    for (size_t root : roots) visit(root, identity(), 0);
    if (road.triangles.empty()) throw FormatError("collision.glb: no usable ground triangles");
    if (road.min.y == road.max.y) road.min.y -= 0.01f, road.max.y += 0.01f; // keep the downward query non-zero on a flat map

    for (const SpawnPoint& spawn : map.spawns) {
        if (!std::isfinite(spawn.pos[0]) || !std::isfinite(spawn.pos[1]) || !std::isfinite(spawn.pos[2]) || !std::isfinite(spawn.heading))
            throw FormatError("map.json: spawn positions and headings must be finite");
        road.grid.push_back({course_vec(spawn.pos), spawn.heading});
    }
    add_walls(road, map);
    build_lookup_tree(road);
    road.index_triangles();
    return road;
}

course::Runway load_runway(const MapBundle& map) {
    if (!map.valid()) throw FormatError("custom map is not valid: " + map.error);
    const std::optional<Bytes> data = gt3r::read_host_file(map.collision_file());
    if (!data) throw FormatError("cannot read collision.glb");
    if (gt3r::sha256_hex(*data) != map.collision_hash) throw FormatError("collision.glb changed after bundle discovery");
    return build_runway(map, ByteSpan(*data));
}

} // namespace gt4r::freeroam
