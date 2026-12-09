#pragma once

// Credits awarded for a completed online battle. The payout uses the race-built cars' power and
// mass, so fitted equipment and restrictions are reflected without adding data to the wire format.

#include "gt4r/base/types.h"

#include <optional>
#include <span>

namespace gt4r::net {

struct VehiclePerformance {
    double power_ps = 0;
    double mass_kg = 0;
};

struct OnlinePayout {
    static constexpr s64 kBaseCredits = 5'000;

    s64 credits = 0;
    double player_power_to_weight = 0; // PS/kg
    double field_power_to_weight = 0;  // the mean of every car, including the player's
    double field_factor = 1;
    int place = 0; // 1 is first
    int field_size = 0;
};

// One result per completed race. Invalid performance data, an invalid placing, or a race with
// fewer than two cars has no payout.
std::optional<OnlinePayout> online_payout(std::span<const VehiclePerformance> field, size_t player, int place);

} // namespace gt4r::net
