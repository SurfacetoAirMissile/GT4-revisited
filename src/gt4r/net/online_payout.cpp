#include "gt4r/net/online_payout.h"

#include <algorithm>
#include <cmath>

namespace gt4r::net {

std::optional<OnlinePayout> online_payout(std::span<const VehiclePerformance> field, size_t player, int place) {
    if (field.size() < 2 || player >= field.size() || place < 1 || size_t(place) > field.size()) return std::nullopt;

    double total = 0;
    double player_power_to_weight = 0;
    for (size_t i = 0; i < field.size(); ++i) {
        const VehiclePerformance& car = field[i];
        if (!std::isfinite(car.power_ps) || !std::isfinite(car.mass_kg) || car.power_ps <= 0 || car.mass_kg <= 0) return std::nullopt;
        const double ratio = car.power_ps / car.mass_kg;
        if (!std::isfinite(ratio) || ratio <= 0) return std::nullopt;
        total += ratio;
        if (i == player) player_power_to_weight = ratio;
    }

    const double mean = total / double(field.size());
    if (!std::isfinite(mean) || mean <= 0) return std::nullopt;
    const double field_factor = std::clamp(mean / player_power_to_weight, 0.8, 1.4);
    const double placing_factor = std::clamp(double(field.size() - size_t(place) + 1) / double(field.size()), 0.5, 1.0);
    const s64 credits = s64(std::llround(double(OnlinePayout::kBaseCredits) * field_factor * placing_factor));

    return OnlinePayout{credits, player_power_to_weight, mean, field_factor, place, int(field.size())};
}

} // namespace gt4r::net
