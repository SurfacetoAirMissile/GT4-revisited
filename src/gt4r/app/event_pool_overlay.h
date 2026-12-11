#pragma once

#include "gt4r/base/types.h"

#include <memory>
#include <string>
#include <vector>

namespace gt3r {
class Ui;
}

namespace gt4r::menu {
class Runtime;
}

namespace gt4r {

struct EventPoolEntrant {
    std::string name;
    float power_ps = 0;
    int weight_kg = 0;
    int front_tire = -1, rear_tire = -1;
    bool has_power = false;
    bool power_upgraded = false;
    bool other_upgrades = false;
};

struct EventPoolPlayer {
    bool selected = false;
    bool has_power = false;
    float power_ps = 0;
    int weight_kg = 0;
    int front_tire = -1, rear_tire = -1;
};

struct EventPoolSummary {
    std::vector<std::string> races;
    std::vector<EventPoolEntrant> entrants;
    std::vector<int> tire_kinds;
    size_t candidate_count = 0;
    int grid_size = 0;
    int tire_rule = 0;
    int tire_rule_mixed = 0;
    double average_power_ps = 0;
    double average_kg_per_ps = 0;
    float highest_power_ps = 0;
    bool has_power = false;
    bool has_specific_power = false;
    bool ready = false;
    std::string error;
};

// Shows the possible entrants for the GT Mode event under the cursor. The display cycles from a
// controls-only hint to a compact summary and the full entrant list.
class EventPoolOverlay {
public:
    enum class Mode { Hidden, Compact, Expanded };

    EventPoolOverlay();
    ~EventPoolOverlay();

    EventPoolOverlay(const EventPoolOverlay&) = delete;
    EventPoolOverlay& operator=(const EventPoolOverlay&) = delete;

    static bool supports(menu::Runtime& runtime);
    void update(menu::Runtime& runtime, u64 mods_generation);
    void reset();

    // True when an event pool is available, independent of the selected display mode.
    bool visible() const;
    Mode mode() const;
    bool expanded() const;
    bool building() const;
    void toggle();
    void scroll(int rows);
    const EventPoolSummary* summary() const;
    const EventPoolPlayer& player() const;

    void draw(gt3r::Ui& ui, float picture_x, float picture_scale, float power_factor, const std::string& power_unit) const;

private:
    struct State;
    void update_player(menu::Runtime& runtime, u64 mods_generation);
    std::unique_ptr<State> state_;
};

} // namespace gt4r
