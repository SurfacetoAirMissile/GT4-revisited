#pragma once

#include "gt4r/app/live_publishers.h"

#include <optional>

namespace gt4r::menu {
class Runtime;
}

namespace gt4r {

// Read the car currently selected on a Gran Turismo mode dealer page.
std::optional<PublishedCar> focused_sale_car(menu::Runtime& runtime);

} // namespace gt4r
