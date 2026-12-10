#include "gt4r/app/live_publishers.h"

#include "base/file.h"
#include "base/log.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace gt4r {
namespace {

constexpr auto kHeartbeat = std::chrono::seconds(1);

std::int64_t unix_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string json_string(const std::string& value) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(value.size() + 2);
    out.push_back('"');
    for (const unsigned char c : value) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                out += "\\u00";
                out.push_back(kHex[c >> 4]);
                out.push_back(kHex[c & 0x0F]);
            } else {
                out.push_back(char(c));
            }
        }
    }
    out.push_back('"');
    return out;
}

std::string json_number(double value) {
    if (!std::isfinite(value)) return "null";
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(9) << value;
    return out.str();
}

template <class T>
std::string json_optional(const std::optional<T>& value) {
    return value ? json_number(double(*value)) : "null";
}

std::string json_vec3(const std::array<float, 3>& value) {
    return "[" + json_number(value[0]) + "," + json_number(value[1]) + "," + json_number(value[2]) + "]";
}

void append_fields(std::string& out, const std::vector<PublishedField>& fields) {
    out += '[';
    bool first = true;
    for (const PublishedField& field : fields) {
        if (!first) out += ',';
        first = false;
        out += "{\"name\":" + json_string(field.name) + ",\"value\":" + json_string(field.value) + '}';
    }
    out += ']';
}

void append_performance(std::string& out, const std::optional<PublishedRacePerformance>& performance) {
    if (!performance) {
        out += "null";
        return;
    }
    out += "{\"power_ps\":" + json_number(performance->power_ps);
    out += ",\"torque_kgfm\":" + json_number(performance->torque_kgfm);
    out += ",\"power_rpm\":" + std::to_string(performance->power_rpm) + ",\"torque_rpm\":" + std::to_string(performance->torque_rpm);
    out += ",\"weight_kg\":" + std::to_string(performance->weight_kg) + ",\"mass_kg\":" + json_number(performance->mass_kg) + '}';
}

} // namespace

std::string LivePublishers::serialize_sale_car(const std::optional<PublishedCar>& car, std::int64_t updated_at_unix_ms) {
    if (updated_at_unix_ms == 0) updated_at_unix_ms = unix_ms();
    std::string out = "{\"schema\":\"gt4r.sale-car.v1\",\"updated_at_unix_ms\":" + std::to_string(updated_at_unix_ms);
    out += car ? ",\"active\":true,\"vendor\":" : ",\"active\":false";
    if (!car) return out + '}';

    out += json_string(car->vendor);
    out += ",\"sale_type\":" + json_string(car->sale_type);
    out += ",\"car\":{\"label\":" + json_string(car->label);
    out += ",\"name\":" + json_string(car->name);
    out += ",\"model\":" + json_string(car->model);
    out += ",\"maker\":" + json_string(car->maker);
    out += ",\"country\":" + json_string(car->country);
    out += ",\"category\":" + json_string(car->category);
    out += ",\"drivetrain\":" + json_string(car->drivetrain);
    out += ",\"year\":" + std::to_string(car->year);
    out += ",\"paint\":{\"index\":" + std::to_string(car->paint_index) + ",\"name\":" + json_string(car->paint_name) + '}';
    out += ",\"price_credits\":" + json_optional(car->price_credits);
    out += ",\"price_display\":" + json_string(car->price_display);
    out += ",\"odometer_m\":" + json_optional(car->odometer_m);
    out += ",\"condition\":{\"engine\":" + json_optional(car->engine_condition);
    out += ",\"oil\":" + json_optional(car->oil_condition);
    out += ",\"dirt\":" + json_optional(car->dirt);
    out += ",\"body\":" + json_optional(car->body_condition);
    out += ",\"no_wear\":" + std::string(car->no_wear ? "true" : "false") + '}';
    out += ",\"specifications\":";
    append_fields(out, car->specifications);
    out += ",\"displayed_details\":";
    append_fields(out, car->displayed_details);
    return out + "}}";
}

std::string LivePublishers::serialize_race(const std::optional<PublishedRace>& race, std::int64_t updated_at_unix_ms) {
    if (updated_at_unix_ms == 0) updated_at_unix_ms = unix_ms();
    std::string out = "{\"schema\":\"gt4r.race.v1\",\"updated_at_unix_ms\":" + std::to_string(updated_at_unix_ms);
    if (!race) return out + ",\"active\":false}";

    out += ",\"active\":true,\"mode\":" + json_string(race->mode);
    out += ",\"sequence\":" + json_string(race->sequence);
    out += ",\"course\":{\"label\":" + json_string(race->course_label) + ",\"name\":" + json_string(race->course_name) + '}';
    out += ",\"event_label\":" + json_string(race->event_label);
    out += ",\"paused\":" + std::string(race->paused ? "true" : "false");
    out += ",\"started\":" + std::string(race->started ? "true" : "false");
    out += ",\"finished\":" + std::string(race->finished ? "true" : "false");
    out += ",\"player\":{\"index\":" + std::to_string(race->player_index);
    out += ",\"place\":" + std::to_string(race->player_place) + ",\"lap\":" + std::to_string(race->player_lap) + '}';
    out += ",\"laps\":" + std::to_string(race->laps);
    out += ",\"elapsed_ms\":" + std::to_string(race->elapsed_ms);
    out += ",\"time_limit_ms\":" + std::to_string(race->time_limit_ms);
    out += ",\"lobby\":";
    if (race->lobby) {
        const PublishedOnlineLobby& lobby = *race->lobby;
        out += "{\"local_index\":" + std::to_string(lobby.local_index) + ",\"local_host\":" + std::string(lobby.local_host ? "true" : "false");
        out += ",\"round\":" + std::to_string(lobby.round) + ",\"course_label\":" + json_string(lobby.course_label);
        out += ",\"rules\":{\"laps\":" + std::to_string(lobby.laps) + ",\"tire_wear\":" + std::string(lobby.tire_wear ? "true" : "false");
        out += ",\"handicap\":" + std::to_string(lobby.handicap) + ",\"boost\":" + std::to_string(lobby.boost) + ",\"heavy\":" + std::to_string(lobby.heavy);
        out += ",\"penalty\":" + std::to_string(lobby.penalty) + ",\"ghost_ping_ms\":" + std::to_string(lobby.ghost_ping_ms) + '}';
        out += ",\"limits\":{\"max_power_ps\":" + std::to_string(lobby.max_power_ps);
        out += ",\"garage_cars\":" + std::string(lobby.garage_cars ? "true" : "false") + ",\"any_car\":" + std::string(lobby.any_car ? "true" : "false");
        out += ",\"allowed_tires_mask\":" + std::to_string(lobby.allowed_tires_mask) + '}';
        out += ",\"grid\":[";
        bool first_player = true;
        for (const PublishedLobbyPlayer& player : lobby.grid) {
            if (!first_player) out += ',';
            first_player = false;
            out += "{\"index\":" + std::to_string(player.index) + ",\"player_id\":" + std::to_string(player.player_id);
            out += ",\"player_name\":" + json_string(player.player_name);
            out += ",\"local\":" + std::string(player.local ? "true" : "false") + ",\"host\":" + std::string(player.host ? "true" : "false");
            out += ",\"connected\":" + std::string(player.connected ? "true" : "false");
            out += ",\"ready\":" + std::string(player.ready ? "true" : "false") + ",\"sequence\":" + std::to_string(player.sequence);
            out += ",\"blocked\":" + std::string(player.blocked ? "true" : "false") + ",\"problem\":" + json_string(player.problem);
            out += ",\"car\":";
            if (!player.car) {
                out += "null}";
                continue;
            }
            const PublishedLobbyCarChoice& car = *player.car;
            out += "{\"label\":" + json_string(car.label) + ",\"name\":" + json_string(car.name);
            out += ",\"paint_index\":" + std::to_string(car.paint_index) + ",\"garage\":" + std::string(car.garage ? "true" : "false");
            out += ",\"tire_kind\":" + std::to_string(car.tire_kind) + ",\"automatic\":" + std::string(car.automatic ? "true" : "false");
            out += ",\"asm_on\":" + std::string(car.asm_on ? "true" : "false") + ",\"tcs_on\":" + std::string(car.tcs_on ? "true" : "false");
            out += ",\"wheel_aid\":" + std::string(car.wheel_aid ? "true" : "false") + ",\"driver\":" + std::to_string(car.driver);
            out += ",\"equipment_hex\":" + (car.equipment_hex.empty() ? "null" : json_string(car.equipment_hex));
            out += ",\"condition_hex\":" + (car.condition_hex.empty() ? "null" : json_string(car.condition_hex));
            out += ",\"build_digest\":" + (car.build_digest.empty() ? "null" : json_string(car.build_digest));
            out += ",\"package_sha256\":" + (car.package_sha256.empty() ? "null" : json_string(car.package_sha256));
            out += ",\"donor\":" + (car.donor.empty() ? "null" : json_string(car.donor));
            out += ",\"package_size\":" + std::to_string(car.package_size) + ",\"performance\":";
            append_performance(out, car.performance);
            out += "}}";
        }
        out += "]}";
    } else {
        out += "null";
    }
    out += ",\"cars\":[";
    bool first_car = true;
    for (const PublishedRaceCar& car : race->cars) {
        if (!first_car) out += ',';
        first_car = false;
        out += "{\"index\":" + std::to_string(car.index);
        out += ",\"label\":" + json_string(car.label) + ",\"name\":" + json_string(car.name);
        out += ",\"performance\":";
        append_performance(out, car.performance);
        out += ",\"paint\":" + std::to_string(car.paint);
        out += ",\"grid_place\":" + std::to_string(car.grid_place) + ",\"place\":" + std::to_string(car.place);
        out += ",\"lap\":" + std::to_string(car.lap) + ",\"laps_completed\":" + std::to_string(car.laps_completed);
        out += ",\"crossing_count\":" + std::to_string(car.crossing_count);
        out += ",\"finished\":" + std::string(car.finished ? "true" : "false");
        out += ",\"rolling_start_held\":" + std::string(car.rolling_start_held ? "true" : "false");
        out += ",\"current_lap_ms\":" + std::to_string(car.current_lap_ms);
        out += ",\"last_lap_ms\":" + std::to_string(car.last_lap_ms);
        out += ",\"best_lap_ms\":" + std::to_string(car.best_lap_ms);
        out += ",\"finish_time_ms\":" + std::to_string(car.finish_time_ms);
        out += ",\"course_distance_m\":" + json_number(car.course_distance_m);
        out += ",\"total_distance_m\":" + json_number(car.total_distance_m);
        out += ",\"position_m\":" + json_vec3(car.position_m);
        out += ",\"velocity_m_s\":" + json_vec3(car.velocity_m_s);
        out += ",\"forward\":" + json_vec3(car.forward) + ",\"right\":" + json_vec3(car.right) + ",\"up\":" + json_vec3(car.up);
        out += ",\"speed_m_s\":" + json_number(car.speed_m_s) + ",\"engine_rpm\":" + json_number(car.engine_rpm);
        out += ",\"gear\":" + std::to_string(car.gear);
        out += ",\"clutch_closed\":" + std::string(car.clutch_closed ? "true" : "false");
        out += ",\"throttle\":" + json_number(car.throttle) + ",\"brake\":" + json_number(car.brake) + ",\"steer\":" + json_number(car.steer);
        out += ",\"brake_lamps\":" + std::string(car.brake_lamps ? "true" : "false");
        out += ",\"reverse_lamps\":" + std::string(car.reverse_lamps ? "true" : "false");
        out += ",\"contact\":{\"strength\":" + json_number(car.contact) + ",\"kind\":" + std::to_string(car.contact_kind) +
               ",\"car_index\":" + std::to_string(car.contact_car) + '}';
        out += ",\"fuel_l\":" + json_optional(car.fuel_l) + ",\"tank_l\":" + json_optional(car.tank_l);
        out += ",\"pit\":{\"stage\":" + std::to_string(car.pit_stage) + ",\"stops\":" + std::to_string(car.pit_stops) +
               ",\"requested\":" + std::string(car.pit_requested ? "true" : "false") + ",\"penalty_seconds\":" + std::to_string(car.penalty_seconds) + '}';
        out += ",\"wheels\":[";
        for (size_t i = 0; i < car.wheels.size(); ++i) {
            if (i) out += ',';
            const PublishedWheel& wheel = car.wheels[i];
            out += "{\"index\":" + std::to_string(i) + ",\"center_m\":" + json_vec3(wheel.center_m);
            out += ",\"steer_rad\":" + json_number(wheel.steer_rad) + ",\"spin_rad\":" + json_number(wheel.spin_rad);
            out += ",\"spin_rate_rad_s\":" + json_number(wheel.spin_rate_rad_s) + ",\"travel_m\":" + json_number(wheel.travel_m);
            out += ",\"slip\":" + json_number(wheel.slip) + ",\"slip_angle_rad\":" + json_number(wheel.slip_angle_rad);
            out += ",\"slip_ratio\":" + json_number(wheel.slip_ratio) + ",\"brake_heat\":" + json_number(wheel.brake_heat);
            out += ",\"tire_wear\":" + (wheel.tire_wear_available ? json_number(wheel.tire_wear) : "null");
            out += ",\"on_ground\":" + std::string(wheel.on_ground ? "true" : "false") + '}';
        }
        out += "]}";
    }
    return out + "]}";
}

std::string LivePublishers::serialize_recent_races(const std::array<std::optional<gt3r::json::Value>, 50>& races,
                                                   std::uint64_t total_races, std::int64_t updated_at_unix_ms) {
    if (updated_at_unix_ms == 0) updated_at_unix_ms = unix_ms();
    gt3r::json::Value out = gt3r::json::Value::empty_object();
    out.set("schema", gt3r::json::Value::of_string("gt4r.recent-races.v1"));
    out.set("updated_at_unix_ms", gt3r::json::Value::of_number(double(updated_at_unix_ms)));
    out.set("capacity", gt3r::json::Value::of_number(50));
    out.set("total_races", gt3r::json::Value::of_number(double(total_races)));
    out.set("next_slot", gt3r::json::Value::of_number(double(total_races % races.size())));
    gt3r::json::Value entries;
    for (const std::optional<gt3r::json::Value>& race : races) entries.push(race ? *race : gt3r::json::Value{});
    out.set("races", std::move(entries));
    return out.dump();
}

void LivePublishers::configure(std::string data_dir, bool enabled, bool recent_history_enabled) {
    if (!data_dir.empty() && data_dir.back() != '/' && data_dir.back() != '\\') data_dir.push_back('/');
    directory_ = data_dir + "publishers/";
    enabled_ = false;
    upload_history_enabled_ = recent_history_enabled;
    recent_history_enabled_ = false;
    sale_active_ = false;
    race_active_ = false;
    last_sale_key_.clear();
    have_race_identity_ = false;
    recent_races_ = {};
    recent_total_ = 0;
    recent_loaded_ = false;
    recent_load_failed_ = false;
    if (enabled) set_enabled(true);
    else set_recent_history_enabled(recent_history_enabled);
}

void LivePublishers::set_enabled(bool enabled) {
    if (enabled_ == enabled) return;
    if (!enabled) {
        write_inactive_snapshots();
        enabled_ = false;
        recent_history_enabled_ = upload_history_enabled_;
        return;
    }
    load_recent_races();
    enabled_ = true;
    recent_history_enabled_ = true;
    sale_active_ = false;
    race_active_ = false;
    last_sale_key_.clear();
    have_race_identity_ = false;
    write_inactive_snapshots();
}

void LivePublishers::set_recent_history_enabled(bool enabled) {
    upload_history_enabled_ = enabled;
    const bool should_enable = enabled_ || upload_history_enabled_;
    if (should_enable && !recent_history_enabled_) load_recent_races();
    recent_history_enabled_ = should_enable;
}

void LivePublishers::publish_sale_car(const std::optional<PublishedCar>& car) {
    if (!enabled_) return;
    if (!car) return clear_sale_car();
    const std::string key = serialize_sale_car(car, 1);
    const auto now = std::chrono::steady_clock::now();
    if (sale_active_ && key == last_sale_key_ && now - sale_written_ < kHeartbeat) return;
    if (write_snapshot("used-car.json", serialize_sale_car(car))) {
        sale_active_ = true;
        last_sale_key_ = key;
        sale_written_ = now;
    }
}

bool LivePublishers::race_update_due(std::string_view mode, std::string_view course, std::string_view sequence, bool paused, bool started, bool finished) const {
    if (!enabled_) return false;
    const bool identity_changed = !have_race_identity_ || mode != last_race_mode_ || course != last_race_course_ || sequence != last_race_sequence_ || paused != last_race_paused_ ||
                                  started != last_race_started_ || finished != last_race_finished_;
    return !race_active_ || identity_changed || std::chrono::steady_clock::now() - race_written_ >= kHeartbeat;
}

void LivePublishers::publish_race(const PublishedRace& race, bool force) {
    if (!enabled_) return;
    const auto now = std::chrono::steady_clock::now();
    const bool identity_changed = !have_race_identity_ || race.mode != last_race_mode_ || race.course_label != last_race_course_ || race.sequence != last_race_sequence_ ||
                                  race.paused != last_race_paused_ || race.started != last_race_started_ || race.finished != last_race_finished_;
    if (!force && race_active_ && !identity_changed && now - race_written_ < kHeartbeat) return;
    if (!write_snapshot("race.json", serialize_race(race))) return;
    race_active_ = true;
    last_race_mode_ = race.mode;
    last_race_course_ = race.course_label;
    last_race_sequence_ = race.sequence;
    last_race_paused_ = race.paused;
    last_race_started_ = race.started;
    last_race_finished_ = race.finished;
    have_race_identity_ = true;
    race_written_ = now;
}

std::optional<std::uint64_t> LivePublishers::publish_recent_race(gt3r::json::Value race, bool finalized) {
    if (!recent_history_enabled_ || recent_load_failed_ || !race.is_object()) return std::nullopt;
    const std::uint64_t number = ++recent_total_;
    const size_t slot = size_t((number - 1) % recent_races_.size());
    race.set("race_number", gt3r::json::Value::of_number(double(number)));
    race.set("slot", gt3r::json::Value::of_number(double(slot)));
    race.set("finished_at_unix_ms", gt3r::json::Value::of_number(double(unix_ms())));
    race.set("finalized", gt3r::json::Value::parse(finalized ? "true" : "false"));
    recent_races_[slot] = std::move(race);
    write_recent_races();
    return number;
}

bool LivePublishers::update_recent_race(std::uint64_t race_number, gt3r::json::Value race, bool finalized) {
    if (!recent_history_enabled_ || recent_load_failed_ || race_number == 0 || !race.is_object()) return false;
    const size_t slot = size_t((race_number - 1) % recent_races_.size());
    if (!recent_races_[slot] || (*recent_races_[slot])["race_number"].number() != double(race_number)) return false;
    race.set("race_number", gt3r::json::Value::of_number(double(race_number)));
    race.set("slot", gt3r::json::Value::of_number(double(slot)));
    race.set("finished_at_unix_ms", (*recent_races_[slot])["finished_at_unix_ms"]);
    race.set("finalized", gt3r::json::Value::parse(finalized ? "true" : "false"));
    recent_races_[slot] = std::move(race);
    return write_recent_races();
}

std::vector<gt3r::json::Value> LivePublishers::recent_races_after(std::uint64_t race_number, std::uint64_t& highest_number) const {
    std::vector<std::pair<std::uint64_t, gt3r::json::Value>> ordered;
    highest_number = race_number;
    for (const std::optional<gt3r::json::Value>& race : recent_races_) {
        if (!race) continue;
        const double raw_number = (*race)["race_number"].number();
        if (!std::isfinite(raw_number) || raw_number < 1 || raw_number > 9007199254740991.0) continue;
        const std::uint64_t number = std::uint64_t(raw_number);
        if (number <= race_number) continue;
        // Entries written before the finalized flag was added are completed history and remain
        // eligible for upload when a player first enters a server address.
        if (!(*race)["finalized"].is_null() && !(*race)["finalized"].boolean()) continue;
        ordered.emplace_back(number, *race);
    }
    std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<gt3r::json::Value> out;
    out.reserve(ordered.size());
    for (auto& [number, race] : ordered) {
        highest_number = std::max(highest_number, number);
        out.push_back(std::move(race));
    }
    return out;
}

size_t LivePublishers::recent_race_count_after(std::uint64_t race_number) const {
    size_t count = 0;
    for (const std::optional<gt3r::json::Value>& race : recent_races_) {
        if (!race) continue;
        const double raw_number = (*race)["race_number"].number();
        if (!std::isfinite(raw_number) || raw_number < 1 || raw_number > 9007199254740991.0 || std::uint64_t(raw_number) <= race_number) continue;
        if ((*race)["finalized"].is_null() || (*race)["finalized"].boolean()) ++count;
    }
    return count;
}

void LivePublishers::clear_sale_car() {
    if (!enabled_ || !sale_active_) return;
    if (write_snapshot("used-car.json", serialize_sale_car(std::nullopt))) {
        sale_active_ = false;
        last_sale_key_.clear();
    }
}

void LivePublishers::clear_race() {
    if (!enabled_ || !race_active_) return;
    if (write_snapshot("race.json", serialize_race(std::nullopt))) {
        race_active_ = false;
        have_race_identity_ = false;
    }
}

void LivePublishers::shutdown() {
    if (!enabled_) return;
    write_inactive_snapshots();
    enabled_ = false;
}

void LivePublishers::write_inactive_snapshots() {
    if (directory_.empty()) return;
    write_snapshot("used-car.json", serialize_sale_car(std::nullopt));
    write_snapshot("race.json", serialize_race(std::nullopt));
    sale_active_ = false;
    race_active_ = false;
    last_sale_key_.clear();
    have_race_identity_ = false;
}

void LivePublishers::load_recent_races() {
    if (recent_loaded_) return;
    recent_loaded_ = true;
    const std::string path = directory_ + "recent-races.json";
    if (!gt3r::host_path_exists(path)) return;
    const std::optional<gt3r::Bytes> bytes = gt3r::read_host_file(path);
    if (!bytes) {
        recent_load_failed_ = true;
        LOG_WARN("Publishers: could not read %s; preserving it without writing recent races", path.c_str());
        return;
    }
    try {
        const std::string text = bytes->empty() ? std::string() : std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
        const gt3r::json::Value root = gt3r::json::Value::parse(text);
        const gt3r::json::Value& entries = root["races"];
        const double total = root["total_races"].number(-1);
        if (root["schema"].string() != "gt4r.recent-races.v1" || root["capacity"].integer() != int(recent_races_.size()) ||
            !entries.is_array() || entries.size() != recent_races_.size() || total < 0 || total > 9007199254740991.0 || std::floor(total) != total || !std::isfinite(total))
            throw std::runtime_error("invalid recent-races schema");

        std::array<std::optional<gt3r::json::Value>, 50> loaded{};
        std::uint64_t largest_number = 0;
        for (const gt3r::json::Value& entry : entries.items()) {
            if (entry.is_null()) continue;
            const double number = entry["race_number"].number(-1);
            const int slot = entry["slot"].integer(-1);
            if (!entry.is_object() || number < 1 || number > total || std::floor(number) != number || !std::isfinite(number) || slot < 0 ||
                size_t(slot) >= loaded.size() || size_t((std::uint64_t(number) - 1) % loaded.size()) != size_t(slot) ||
                loaded[size_t(slot)])
                throw std::runtime_error("invalid recent-races entry");
            loaded[size_t(slot)] = entry;
            largest_number = std::max(largest_number, std::uint64_t(number));
        }
        if (largest_number > std::uint64_t(total)) throw std::runtime_error("invalid recent-races count");
        bool recovered_open_race = false;
        for (std::optional<gt3r::json::Value>& entry : loaded)
            if (entry && !(*entry)["finalized"].is_null() && !(*entry)["finalized"].boolean()) {
                // A race that was still receiving other entrants' results when the app stopped
                // cannot be updated now; keep the player's saved finish eligible for upload.
                entry->set("finalized", gt3r::json::Value::parse("true"));
                recovered_open_race = true;
            }
        recent_races_ = std::move(loaded);
        recent_total_ = std::uint64_t(total);
        if (recovered_open_race) write_recent_races();
    } catch (const std::exception& e) {
        const std::string backup = path + ".bad." + std::to_string(unix_ms());
        if (!gt3r::host_rename(path, backup)) {
            recent_load_failed_ = true;
            LOG_WARN("Publishers: invalid %s (%s); could not preserve it, recent races disabled", path.c_str(), e.what());
            return;
        }
        LOG_WARN("Publishers: invalid %s (%s); preserved as %s", path.c_str(), e.what(), backup.c_str());
    }
}

bool LivePublishers::write_recent_races() {
    if (recent_load_failed_) return false;
    return write_snapshot("recent-races.json", serialize_recent_races(recent_races_, recent_total_));
}

bool LivePublishers::write_snapshot(const std::string& filename, const std::string& contents) {
    if (directory_.empty()) return false;
    if (!gt3r::host_is_directory(directory_) && !gt3r::host_make_dir(directory_)) {
        const std::string error = "could not create " + directory_;
        if (error != last_write_error_) LOG_WARN("Publishers: %s", error.c_str());
        last_write_error_ = error;
        return false;
    }
    const std::string path = directory_ + filename;
    const std::string temporary = path + ".tmp";
    const gt3r::ByteSpan bytes(reinterpret_cast<const gt3r::u8*>(contents.data()), contents.size());
    if (!gt3r::write_host_file(temporary, bytes) || !gt3r::host_rename(temporary, path)) {
        gt3r::host_remove(temporary);
        const std::string error = "could not replace " + path;
        if (error != last_write_error_) LOG_WARN("Publishers: %s", error.c_str());
        last_write_error_ = error;
        return false;
    }
    last_write_error_.clear();
    return true;
}

} // namespace gt4r
