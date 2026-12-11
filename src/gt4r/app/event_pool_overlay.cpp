#include "gt4r/app/event_pool_overlay.h"

#include "gt4r/menu/game_internal.h"
#include "gt4r/menu/runtime.h"
#include "gt4r/menu/text_table.h"
#include "gt4r/sim/ai/entrant.h"
#include "gt4r/sim/pit_tires.h"
#include "gt4r/formats/db/race_events.h"
#include "app/ui.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <set>
#include <span>
#include <stdexcept>
#include <unordered_set>

namespace gt4r {

namespace {

constexpr int kVisibleRows = 10;
constexpr float kPanelWidth = 278;
constexpr float kCompactPanelWidth = 250;
constexpr float kHiddenHintWidth = 216;
constexpr float kHiddenHintHeight = 24;
constexpr float kRowHeight = 23;
constexpr float kExpandedHeight = 348;
constexpr float kCompactHeight = 90;
constexpr float kPanelBottom = 434;

std::string string_value(const script::Value& v) {
    return v.kind == script::Kind::String ? v.as_string() : std::string();
}

std::string widget_race_code(menu::Runtime& runtime, const menu::LiveWidget* widget) {
    script::Vm& vm = runtime.vm();
    for (const menu::LiveWidget* w = widget; w; w = w->parent_widget()) {
        if (w->data.has("race_code"))
            if (const std::string code = w->data.text("race_code"); !code.empty()) return code;
        const script::Value value = menu::widget_value(const_cast<menu::LiveWidget*>(w)->self());
        for (const char* field : {"race_code", "event_code"})
            if (const std::string code = string_value(vm.attribute(value, field)); !code.empty()) return code;
        const script::Value event_info = vm.attribute(value, "event_info");
        if (event_info.p)
            for (const char* field : {"race_code", "event_code"})
                if (const std::string code = string_value(vm.attribute(event_info, field)); !code.empty()) return code;
    }
    return {};
}

std::vector<std::string> expand_event_code(menu::Runtime& runtime, std::string code) {
    std::vector<std::string> out;
    if (code.empty()) return out;
    const script::Value fn = runtime.vm().lookup("GTmodeProject::extractSubRaceCode");
    if (fn.p && fn.p->callable()) try {
            const script::Value arg = script::Value::string(code);
            const script::Value races = runtime.vm().call(fn, std::span(&arg, 1));
            if (const std::vector<script::Value>* items = races.items())
                for (const script::Value& item : *items)
                    if (const std::string race = string_value(item); !race.empty() && std::find(out.begin(), out.end(), race) == out.end()) out.push_back(race);
        } catch (const std::exception&) {
            // Fall back to the event's own code below.
        }
    if (out.empty()) out.push_back(std::move(code));
    return out;
}

std::vector<std::string> event_races(menu::Runtime& runtime) {
    std::vector<std::string> out;
    const menu::LiveWidget* page = runtime.current_page();
    if (!page || !runtime.project() || runtime.project()->name() != "gtmode") return out;

    std::string code;
    if (page->name == "EventCourseRoot") {
        code = string_value(runtime.vm().lookup("GTmodeProject::EventCourseRoot::last_select_race"));
        if (!code.empty()) out.push_back(std::move(code));
        return out;
    }
    if (page->name == "EventHallRoot") {
        code = widget_race_code(runtime, runtime.cursor_widget());
        if (code.empty()) code = widget_race_code(runtime, runtime.focused());
        return expand_event_code(runtime, std::move(code));
    }
    if (page->name == "EventInfoDialog")
        for (auto it = runtime.open_pages().rbegin(); it != runtime.open_pages().rend(); ++it)
            if ((*it)->name == "EventHallRoot") {
                code = widget_race_code(runtime, (*it)->focus.lock().get());
                return expand_event_code(runtime, std::move(code));
            }
    return out;
}

std::string cache_key(const std::vector<std::string>& races, u64 mods_generation) {
    std::string key = std::to_string(mods_generation);
    for (const std::string& race : races) key += '\n' + race;
    return key;
}

bool differs(const sim::Equipment& a, const sim::Equipment& b, u32 slot) { return a.part(slot) != b.part(slot); }

void upgrade_flags(db::SpecDb& db, const sim::Equipment& eq, const std::string& car, bool& power, bool& other) {
    sim::Equipment stock;
    if (!sim::stock_equipment(db, car, stock)) return;

    static constexpr u32 kPowerParts[] = {sim::Equipment::Engine,       sim::Equipment::RacingModify, sim::Equipment::PortPolish,
                                           sim::Equipment::EngineBalance, sim::Equipment::Displacement, sim::Equipment::Computer,
                                           sim::Equipment::NaTune,       sim::Equipment::TurbineKit,   sim::Equipment::Muffler,
                                           sim::Equipment::Intercooler,  sim::Equipment::Nos,         sim::Equipment::Supercharger};
    static constexpr u32 kOtherParts[] = {sim::Equipment::Brake,      sim::Equipment::BrakeController, sim::Equipment::Chassis,
                                          sim::Equipment::Drivetrain, sim::Equipment::Gear,            sim::Equipment::Suspension,
                                          sim::Equipment::Lsd,        sim::Equipment::Steer,           sim::Equipment::Lightweight,
                                          sim::Equipment::Flywheel,   sim::Equipment::Clutch,          sim::Equipment::PropellerShaft,
                                          sim::Equipment::Ascc,       sim::Equipment::Tcsc,            sim::Equipment::Wheel,
                                          sim::Equipment::Wing};
    for (u32 slot : kPowerParts) power = power || differs(eq, stock, slot);
    for (u32 slot : kOtherParts) other = other || differs(eq, stock, slot);
    power = power || (eq.h(sim::Equipment::OutputFactor) != 0 && eq.h(sim::Equipment::OutputFactor) != 1000);
}

std::string tire_name(const std::optional<menu::TextTable>& words, int kind) {
    if (kind < 0 || kind > 12) return "--";
    char key[16];
    std::snprintf(key, sizeof key, "Tire_%02d", kind);
    if (words) {
        if (const std::string* text = words->find("RaceDisplay", key)) return *text;
        for (const std::string& page : words->pages())
            if (const std::string* text = words->find(page, key)) return *text;
    }
    char fallback[16];
    std::snprintf(fallback, sizeof fallback, "T%02d", kind);
    return fallback;
}

std::string tire_pair(const std::optional<menu::TextTable>& words, int front_kind, int rear_kind) {
    const std::string front = tire_name(words, front_kind);
    const std::string rear = tire_name(words, rear_kind);
    return front == rear ? front : front + "/" + rear;
}

std::string tire_pair(const std::optional<menu::TextTable>& words, const EventPoolEntrant& e) { return tire_pair(words, e.front_tire, e.rear_tire); }

std::string power_weight_ratio(double kg_per_power, const std::string& power_unit) {
    if (kg_per_power <= 0) return "-- kg/" + power_unit;
    char text[48];
    std::snprintf(text, sizeof text, "%.2f kg/%s", kg_per_power, power_unit.c_str());
    return text;
}

std::string power_weight_text(int weight_kg, double power_display, const std::string& power_unit) {
    return weight_kg > 0 && power_display > 0 ? power_weight_ratio(double(weight_kg) / power_display, power_unit) : "-- kg/" + power_unit;
}

std::string tire_rule_text(int rule) {
    switch (rule) {
    case 1: return "Standard";
    case 2: return "Std/sports";
    case 3: return "Dirt";
    case 4: return "Snow";
    default: return rule > 0 ? "Rule " + std::to_string(rule) : std::string();
    }
}

std::string tire_summary(const std::optional<menu::TextTable>& words, const EventPoolSummary& summary) {
    if (summary.tire_kinds.empty()) return "Tires: --";
    std::string out = "Tires: ";
    const size_t count = std::min<size_t>(summary.tire_kinds.size(), 3);
    for (size_t i = 0; i < count; ++i) out += (i ? ", " : "") + tire_name(words, summary.tire_kinds[i]);
    if (summary.tire_kinds.size() > count) out += " +" + std::to_string(summary.tire_kinds.size() - count);
    return out;
}

std::optional<menu::TextTable> race_words(menu::Runtime& runtime) {
    std::vector<std::string> regions{runtime.language(), "US", "GB", "JP"};
    std::set<std::string> tried;
    for (const std::string& region : regions) {
        if (region.empty() || !tried.insert(region).second) continue;
        try {
            if (const std::optional<Bytes> file = runtime.reader()("rtext/race" + region + ".rt2"); file && menu::TextTable::is_table(*file))
                return menu::TextTable::parse(*file);
        } catch (const std::exception&) {
            // Try the next language the race display supports.
        }
    }
    return std::nullopt;
}

} // namespace

struct EventPoolOverlay::State {
    struct CacheEntry {
        std::string key;
        EventPoolSummary summary;
    };

    bool visible = false;
    Mode mode = Mode::Hidden;
    int scroll = 0;
    menu::Runtime* runtime = nullptr;
    std::string word_language;
    std::string key;
    std::vector<std::string> last_races;
    EventPoolSummary summary;
    EventPoolPlayer player;
    std::string player_key;
    std::optional<menu::TextTable> race_words;
    std::vector<db::Opponent> candidates;
    size_t next_candidate = 0;
    double power_sum = 0;
    int powered = 0;
    std::deque<CacheEntry> cache;
};

EventPoolOverlay::EventPoolOverlay() : state_(std::make_unique<State>()) {}
EventPoolOverlay::~EventPoolOverlay() = default;

bool EventPoolOverlay::supports(menu::Runtime& runtime) {
    const menu::LiveWidget* page = runtime.current_page();
    return runtime.project() && runtime.project()->name() == "gtmode" && page &&
           (page->name == "EventHallRoot" || page->name == "EventInfoDialog" || page->name == "EventCourseRoot");
}

void EventPoolOverlay::update_player(menu::Runtime& runtime, u64 mods_generation) {
    State& s = *state_;
    const menu::GameState& game = runtime.game();
    const int slot = game.riding_car;
    const menu::GarageEntry* entry = slot >= 0 && size_t(slot) < game.garage.size() && game.garage[size_t(slot)].used ? &game.garage[size_t(slot)] : nullptr;
    std::string key = std::to_string(mods_generation) + "/" + std::to_string(slot);
    if (entry) {
        key += "/" + entry->car;
        if (entry->record) key.append(reinterpret_cast<const char*>(entry->record->bytes.data()), entry->record->bytes.size());
        else key += "/" + std::to_string(entry->power) + "/" + std::to_string(entry->weight);
    }
    if (key == s.player_key) return;
    s.player_key = std::move(key), s.player = {};
    if (!entry) return;

    s.player.selected = true;
    try {
        const std::shared_ptr<menu::GameNatives> natives = menu::natives_of(runtime);
        if (!natives) return;
        menu::Database& database = natives->db();

        std::optional<sim::Equipment> equipment;
        if (entry->record) {
            s32 power100 = 0, torque100 = 0, weight = 0;
            menu::car_figures(database, *entry->record, power100, torque100, weight);
            if (power100 > 0) s.player.power_ps = float(power100) / 100.0f, s.player.has_power = true;
            s.player.weight_kg = weight > 0 ? weight : int(entry->weight);
            equipment = menu::race_equipment(game, slot);
        } else {
            if (entry->power > 0) s.player.power_ps = float(entry->power) / 100.0f, s.player.has_power = true;
            s.player.weight_kg = int(entry->weight);
        }
        if (!equipment && database.db) {
            sim::Equipment stock;
            if (sim::stock_equipment(*database.db, entry->car, stock)) equipment = stock;
        }
        if (equipment && database.db) {
            s.player.front_tire = int(sim::tire_kind(*database.db, *equipment, 0));
            s.player.rear_tire = int(sim::tire_kind(*database.db, *equipment, 1));
        }
    } catch (const std::exception&) {
        // Keep the garage's saved figures if the database cannot rebuild the current record.
        if (entry->power > 0) s.player.power_ps = float(entry->power) / 100.0f, s.player.has_power = true;
        if (entry->weight) s.player.weight_kg = int(entry->weight);
    }
}

void EventPoolOverlay::update(menu::Runtime& runtime, u64 mods_generation) {
    State& s = *state_;
    s.visible = supports(runtime);
    if (!s.visible) return;
    if (s.runtime != &runtime) {
        s.runtime = &runtime;
        s.key.clear(), s.cache.clear(), s.last_races.clear();
        s.summary = {}, s.candidates.clear(), s.next_candidate = 0;
        s.word_language = runtime.language(), s.race_words = race_words(runtime);
    }
    if (s.word_language != runtime.language()) s.word_language = runtime.language(), s.race_words = race_words(runtime);
    update_player(runtime, mods_generation);

    std::vector<std::string> races = event_races(runtime);
    const menu::LiveWidget* page = runtime.current_page();
    if (page && page->name == "EventHallRoot" && !races.empty()) s.last_races = races;
    if (races.empty() && page && page->name == "EventInfoDialog") races = s.last_races;
    if (races.empty()) {
        s.visible = false;
        s.key.clear(), s.summary = {}, s.summary.ready = true, s.candidates.clear(), s.next_candidate = 0;
        return;
    }
    const std::string wanted = cache_key(races, mods_generation);
    if (wanted != s.key) {
        s.key = wanted;
        s.scroll = 0;
        s.summary = {}, s.summary.races = races;
        s.candidates.clear(), s.next_candidate = 0, s.power_sum = 0, s.powered = 0;
        for (const State::CacheEntry& cached : s.cache)
            if (cached.key == wanted) {
                s.summary = cached.summary;
                return;
            }

        try {
            const std::shared_ptr<menu::GameNatives> natives = menu::natives_of(runtime);
            if (!natives) throw std::runtime_error("GT Mode database is unavailable");
            menu::Database& database = natives->db();
            if (!database.db || !database.program.known()) throw std::runtime_error("car performance data is unavailable");
            db::RaceEvents events(*database.db, runtime.reader());
            std::unordered_set<u32> seen;
            int tire_rule = -1;
            for (const std::string& race : races) {
                const std::optional<db::RaceEvent> event = db::find_event(events, race, runtime.region());
                if (!event) continue;
                s.summary.grid_size = std::max(s.summary.grid_size, event->grid);
                if (tire_rule < 0) tire_rule = event->need_tire;
                else if (tire_rule != event->need_tire) s.summary.tire_rule_mixed = 1;
                for (const db::Opponent& opponent : events.pool(*event))
                    if (seen.insert(opponent.enemy_id).second) s.candidates.push_back(opponent);
            }
            s.summary.tire_rule = s.summary.tire_rule_mixed ? -1 : std::max(tire_rule, 0);
            s.summary.candidate_count = s.candidates.size();
            if (s.candidates.empty()) s.summary.ready = true;
        } catch (const std::exception& e) {
            s.summary.error = e.what();
            s.summary.ready = true;
        }
    }

    if (s.summary.ready) return;
    const std::shared_ptr<menu::GameNatives> natives = menu::natives_of(runtime);
    if (!natives) {
        s.summary.error = "GT Mode database is unavailable";
        s.summary.ready = true;
        return;
    }
    menu::Database& database = natives->db();
    const sim::Showroom* showroom = database.showroom();
    if (!database.db || !showroom) {
        s.summary.error = "car performance data is unavailable";
        s.summary.ready = true;
        return;
    }

    const auto start = std::chrono::steady_clock::now();
    do {
        const db::Opponent& opponent = s.candidates[s.next_candidate++];
        try {
            sim::Equipment equipment;
            if (sim::ai::opponent_equipment(*database.db, database.program, opponent, equipment)) {
                EventPoolEntrant entrant;
                const db::CarEntry* car = database.car(opponent.car);
                entrant.name = car ? car->name : opponent.car;
                entrant.front_tire = int(sim::tire_kind(*database.db, equipment, 0));
                entrant.rear_tire = int(sim::tire_kind(*database.db, equipment, 1));
                if (const std::optional<sim::ShowroomFigures> figures = showroom->figures(equipment)) {
                    entrant.power_ps = figures->power.host();
                    entrant.weight_kg = figures->weight;
                    entrant.has_power = true;
                    s.power_sum += entrant.power_ps, ++s.powered;
                    if (!s.summary.has_power || entrant.power_ps > s.summary.highest_power_ps) s.summary.highest_power_ps = entrant.power_ps;
                    s.summary.has_power = true;
                }
                upgrade_flags(*database.db, equipment, opponent.car, entrant.power_upgraded, entrant.other_upgrades);
                for (int kind : {entrant.front_tire, entrant.rear_tire})
                    if (kind >= 0 && kind <= 12 && std::find(s.summary.tire_kinds.begin(), s.summary.tire_kinds.end(), kind) == s.summary.tire_kinds.end())
                        s.summary.tire_kinds.push_back(kind);
                s.summary.entrants.push_back(std::move(entrant));
            }
        } catch (const std::exception&) {
            // A missing part or malformed row excludes this entrant but does not hide the rest of the pool.
        }
        if (s.next_candidate >= s.candidates.size()) break;
    } while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(2));

    if (s.next_candidate >= s.candidates.size()) {
        std::sort(s.summary.tire_kinds.begin(), s.summary.tire_kinds.end());
        s.summary.average_power_ps = s.powered ? s.power_sum / s.powered : 0;
        double pwr_sum = 0;
        int pwr_count = 0;
        for (const EventPoolEntrant& entrant : s.summary.entrants)
            if (entrant.has_power && entrant.weight_kg > 0 && entrant.power_ps > 0) pwr_sum += double(entrant.weight_kg) / entrant.power_ps, ++pwr_count;
        if (pwr_count) s.summary.average_kg_per_ps = pwr_sum / pwr_count, s.summary.has_specific_power = true;
        std::stable_sort(s.summary.entrants.begin(), s.summary.entrants.end(), [](const EventPoolEntrant& a, const EventPoolEntrant& b) {
            if (a.has_power != b.has_power) return a.has_power;
            if (a.power_ps != b.power_ps) return a.power_ps > b.power_ps;
            return a.name < b.name;
        });
        s.summary.ready = true;
        s.cache.push_front({s.key, s.summary});
        while (s.cache.size() > 8) s.cache.pop_back();
    }
}

void EventPoolOverlay::reset() {
    State& s = *state_;
    s.visible = false, s.mode = Mode::Hidden, s.scroll = 0, s.runtime = nullptr;
    s.word_language.clear(), s.race_words.reset(), s.key.clear(), s.last_races.clear();
    s.summary = {}, s.player = {}, s.player_key.clear(), s.candidates.clear(), s.next_candidate = 0, s.power_sum = 0, s.powered = 0, s.cache.clear();
}

bool EventPoolOverlay::visible() const { return state_->visible; }
EventPoolOverlay::Mode EventPoolOverlay::mode() const { return state_->mode; }
bool EventPoolOverlay::expanded() const { return state_->mode == Mode::Expanded; }
bool EventPoolOverlay::building() const { return state_->visible && !state_->summary.ready; }
const EventPoolSummary* EventPoolOverlay::summary() const { return state_->visible ? &state_->summary : nullptr; }
const EventPoolPlayer& EventPoolOverlay::player() const { return state_->player; }

void EventPoolOverlay::toggle() {
    if (!state_->visible) return;
    switch (state_->mode) {
    case Mode::Hidden: state_->mode = Mode::Compact; break;
    case Mode::Compact: state_->mode = Mode::Expanded; break;
    case Mode::Expanded: state_->mode = Mode::Hidden; break;
    }
    state_->scroll = 0;
}

void EventPoolOverlay::scroll(int rows) {
    if (!expanded() || !state_->summary.ready) return;
    const int max_scroll = std::max(0, int(state_->summary.entrants.size()) - kVisibleRows);
    state_->scroll = std::clamp(state_->scroll + rows, 0, max_scroll);
}

void EventPoolOverlay::draw(gt3r::Ui& ui, float picture_x, float picture_scale, float power_factor, const std::string& power_unit) const {
    if (!state_->visible) return;
    const float scale = picture_scale;
    if (state_->mode == Mode::Hidden) {
        const float w = kHiddenHintWidth * scale, h = kHiddenHintHeight * scale;
        const float x = picture_x + (640.0f - kHiddenHintWidth - 8.0f) * scale;
        const float y = (kPanelBottom - kHiddenHintHeight) * scale;
        ui.fill_round(x, y, w, h, 4 * scale, {16, 19, 27, 255});
        ui.frame_round(x, y, w, h, 4 * scale, scale, gt3r::colors::kOutline);
        ui.text(x + 8 * scale, y + 6 * scale, "{R3} / F2: show opponents", gt3r::colors::kDim);
        return;
    }

    const EventPoolSummary& summary = state_->summary;
    const bool expanded = state_->mode == Mode::Expanded;
    const float panel_width = expanded ? kPanelWidth : kCompactPanelWidth;
    const float h = expanded ? kExpandedHeight : kCompactHeight;
    const float x = picture_x + (640.0f - panel_width - 8.0f) * scale;
    const float y = (kPanelBottom - h) * scale;
    const float w = panel_width * scale, panel_h = h * scale;
    constexpr float kPlayerBarHeight = 36, kPlayerBarGap = 4;
    const float player_y = y - (kPlayerBarHeight + kPlayerBarGap) * scale;
    ui.fill_round(x, y, w, panel_h, 4 * scale, {16, 19, 27, 255});
    ui.frame_round(x, y, w, panel_h, 4 * scale, scale, gt3r::colors::kOutline);

    const float left = x + 8 * scale, right = x + w - 8 * scale;
    ui.fill_round(x, player_y, w, kPlayerBarHeight * scale, 4 * scale, {16, 19, 27, 255});
    ui.frame_round(x, player_y, w, kPlayerBarHeight * scale, 4 * scale, scale, gt3r::colors::kOutline);
    std::string player_line = "Your vehicle: none";
    const EventPoolPlayer& player = state_->player;
    if (player.selected) {
        player_line = "Your vehicle: ";
        if (player.has_power)
            player_line += std::to_string(int(std::lround(double(player.power_ps) * power_factor))) + " " + power_unit;
        else player_line += "-- " + power_unit;
        player_line += " · Tires: " + tire_pair(state_->race_words, player.front_tire, player.rear_tire);
        player_line += " · SP: " + power_weight_text(player.weight_kg, double(player.power_ps) * power_factor, power_unit);
    }
    const std::vector<std::string> player_lines = gt3r::Ui::wrap(player_line, right - left);
    for (size_t i = 0; i < player_lines.size() && i < 2; ++i)
        ui.text(left, player_y + float(4 + 13 * i) * scale, gt3r::Ui::clip(player_lines[i], right - left),
                player.selected ? gt3r::colors::kAccent : gt3r::colors::kDim);
    auto label = [&](float line_y, const std::string& text, gt3r::Color color = gt3r::colors::kText) {
        ui.text(left, line_y, gt3r::Ui::clip(text, right - left), color);
    };
    auto controls = [&] {
        if (expanded) label(y + panel_h - 15 * scale, "{L2}/{R2}: scroll  {R3}/F2: hide panel", gt3r::colors::kDim);
        else label(y + 76 * scale, "{R3}/F2: full panel", gt3r::colors::kDim);
    };
    std::string heading = "OPPONENT POOL";
    if (summary.races.size() > 1) heading += "  " + std::to_string(summary.races.size()) + " races";
    label(y + 6 * scale, heading, gt3r::colors::kAccent);

    if (!summary.error.empty()) {
        label(y + 22 * scale, summary.error, gt3r::colors::kDim);
        controls();
        return;
    }
    if (building()) {
        label(y + 22 * scale, "Reading possible entrants...", gt3r::colors::kDim);
        controls();
        return;
    }
    if (summary.entrants.empty()) {
        label(y + 22 * scale, "No opponent pool found", gt3r::colors::kDim);
        controls();
        return;
    }

    auto power = [&](double ps) { return std::to_string(int(std::lround(ps * power_factor))) + " " + power_unit; };
    std::string candidates = std::to_string(summary.entrants.size()) + " candidates";
    if (summary.grid_size > 0) candidates += " · " + std::to_string(summary.grid_size) + "-grid";
    const std::string rule = summary.tire_rule_mixed ? "varies" : tire_rule_text(summary.tire_rule);
    if (!rule.empty()) candidates += " · " + rule;
    label(y + 20 * scale, candidates, gt3r::colors::kText);
    if (summary.has_power)
        label(y + 34 * scale, "Power avg " + power(summary.average_power_ps) + "  max " + power(summary.highest_power_ps), gt3r::colors::kText);
    else label(y + 34 * scale, "Power --", gt3r::colors::kDim);
    if (summary.has_specific_power)
        label(y + 48 * scale, "SP: " + power_weight_ratio(summary.average_kg_per_ps / power_factor, power_unit), gt3r::colors::kText);
    else label(y + 48 * scale, "SP: --", gt3r::colors::kDim);
    label(y + 62 * scale, tire_summary(state_->race_words, summary), gt3r::colors::kText);

    if (!expanded) return controls();

    label(y + 78 * scale, "Possible entrants", gt3r::colors::kAccent);
    const int first = std::min(state_->scroll, std::max(0, int(summary.entrants.size()) - 1));
    const int shown = std::min(kVisibleRows, int(summary.entrants.size()) - first);
    const float list_y = y + 93 * scale;
    const float content_h = float(summary.entrants.size()) * kRowHeight * scale;
    const gt3r::UiRect view{left, list_y, right - left - 6 * scale, float(kVisibleRows) * kRowHeight * scale};
    for (int i = 0; i < shown; ++i) {
        const EventPoolEntrant& entrant = summary.entrants[size_t(first + i)];
        const float row_y = list_y + float(i) * kRowHeight * scale;
        std::string figures = entrant.has_power ? power(entrant.power_ps) : "-- " + power_unit;
        figures += entrant.weight_kg > 0 ? " / " + std::to_string(entrant.weight_kg) + " kg" : " / -- kg";
        figures = gt3r::Ui::clip(figures, right - left);
        const float power_w = gt3r::Ui::text_width(figures);
        ui.text(left, row_y, gt3r::Ui::clip(entrant.name, right - left - power_w - 12 * scale), gt3r::colors::kText);
        ui.text_right(right, row_y, figures, entrant.has_power ? gt3r::colors::kAccent : gt3r::colors::kDim);
        std::string detail = tire_pair(state_->race_words, entrant);
        if (entrant.has_power) detail += " · " + power_weight_text(entrant.weight_kg, double(entrant.power_ps) * power_factor, power_unit);
        if (entrant.power_upgraded) detail += "  power tune";
        if (entrant.other_upgrades) detail += "  other parts";
        if (!entrant.power_upgraded && !entrant.other_upgrades) detail += "  stock parts";
        ui.text(left + 4 * scale, row_y + 10 * scale, gt3r::Ui::clip(detail, right - left - 10 * scale), gt3r::colors::kDim);
    }
    if (summary.entrants.size() > size_t(kVisibleRows)) ui.scrollbar(view, content_h, float(state_->scroll) * kRowHeight * scale);
    controls();
}

} // namespace gt4r
