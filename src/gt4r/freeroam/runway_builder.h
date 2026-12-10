#pragma once

// Build a course::Runway from a custom map's binary glTF collision mesh (docs/freeroam/MAP_BUNDLE.md).

#include "gt4r/formats/course/runway.h"
#include "gt4r/freeroam/map_bundle.h"

namespace gt4r::freeroam {

// Decodes the collision mesh and metadata into the structures RoadGround already queries. Throws
// FormatError for malformed glTF, missing surface mappings, or geometry outside the u16 budget.
course::Runway build_runway(const MapBundle& map, ByteSpan collision_glb);

// Reads collision.glb from a validated installed bundle and checks its hash again before building.
course::Runway load_runway(const MapBundle& map);

} // namespace gt4r::freeroam
