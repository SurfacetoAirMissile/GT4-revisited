#pragma once

#include "formats/json.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gt4r {

struct PublishedField {
    std::string name;
    std::string value;
};

struct PublishedCar {
    std::string vendor;
    std::string sale_type;
    std::string label;
    std::string name;
    std::string model;
    std::string maker;
    std::string country;
    std::string category;
    std::string drivetrain;
    std::string paint_name;
    std::string price_display;
    int year = 0;
    int paint_index = -1;
    std::optional<std::int64_t> price_credits;
    std::optional<std::uint32_t> odometer_m;
    std::optional<float> engine_condition;
    std::optional<float> oil_condition;
    std::optional<float> dirt;
    std::optional<float> body_condition;
    bool no_wear = false;
    std::vector<PublishedField> specifications;
    std::vector<PublishedField> displayed_details;
};

struct PublishedWheel {
    std::array<float, 3> center_m{};
    float steer_rad = 0;
    float spin_rad = 0;
    float spin_rate_rad_s = 0;
    float travel_m = 0;
    float slip = 0;
    float slip_angle_rad = 0;
    float slip_ratio = 0;
    float brake_heat = 0;
    float tire_wear = 0;
    bool on_ground = false;
    bool tire_wear_available = false;
};

struct PublishedRacePerformance {
    float power_ps = 0;
    float torque_kgfm = 0;
    int power_rpm = 0;
    int torque_rpm = 0;
    int weight_kg = 0;
    float mass_kg = 0;
};

struct PublishedLobbyCarChoice {
    std::string label;
    std::string name;
    std::uint32_t paint_index = 0;
    bool garage = false;
    int tire_kind = -1;
    bool automatic = true;
    bool asm_on = true;
    bool tcs_on = true;
    bool wheel_aid = false;
    int driver = 0;
    std::string equipment_hex;
    std::string condition_hex;
    std::string build_digest;
    std::string package_sha256;
    std::string donor;
    std::uint32_t package_size = 0;
    std::optional<PublishedRacePerformance> performance;
};

struct PublishedLobbyPlayer {
    int index = 0;
    std::uint32_t player_id = 0;
    std::string player_name;
    bool local = false;
    bool host = false;
    bool connected = false;
    bool ready = false;
    int sequence = 0;
    bool blocked = false;
    std::string problem;
    std::optional<PublishedLobbyCarChoice> car;
};

struct PublishedOnlineLobby {
    int local_index = -1;
    bool local_host = false;
    std::uint16_t round = 0;
    std::string course_label;
    int laps = 0;
    bool tire_wear = false;
    int handicap = 0;
    int boost = 0;
    int heavy = 0;
    int penalty = 0;
    int ghost_ping_ms = 0;
    std::uint16_t max_power_ps = 0;
    bool garage_cars = true;
    bool any_car = true;
    std::uint16_t allowed_tires_mask = 0;
    std::vector<PublishedLobbyPlayer> grid;
};

struct PublishedRaceCar {
    std::string label;
    std::string name;
    std::optional<PublishedRacePerformance> performance;
    int index = 0;
    int grid_place = -1;
    int place = 0;
    int lap = 0;
    int laps_completed = 0;
    int crossing_count = 0;
    int gear = 0;
    int pit_stage = 0;
    int pit_stops = 0;
    int penalty_seconds = 0;
    std::uint32_t paint = 0;
    bool finished = false;
    bool rolling_start_held = false;
    bool clutch_closed = false;
    bool brake_lamps = false;
    bool reverse_lamps = false;
    bool pit_requested = false;
    std::int64_t current_lap_ms = -1;
    std::int64_t last_lap_ms = -1;
    std::int64_t best_lap_ms = -1;
    std::int64_t finish_time_ms = -1;
    float course_distance_m = 0;
    float total_distance_m = 0;
    float speed_m_s = 0;
    float engine_rpm = 0;
    float throttle = 0;
    float brake = 0;
    float steer = 0;
    float contact = 0;
    int contact_kind = 0;
    int contact_car = -1;
    std::array<float, 3> position_m{};
    std::array<float, 3> velocity_m_s{};
    std::array<float, 3> forward{};
    std::array<float, 3> right{};
    std::array<float, 3> up{};
    std::optional<float> fuel_l;
    std::optional<float> tank_l;
    std::array<PublishedWheel, 4> wheels{};
};

struct PublishedRace {
    std::string mode;
    std::string sequence;
    std::string course_label;
    std::string course_name;
    std::string event_label;
    bool paused = false;
    bool started = false;
    bool finished = false;
    int player_index = 0;
    int player_place = 0;
    int player_lap = 0;
    int laps = 0;
    std::int64_t elapsed_ms = 0;
    std::int64_t time_limit_ms = 0;
    std::optional<PublishedOnlineLobby> lobby;
    std::vector<PublishedRaceCar> cars;
};

// Current-state JSON files for companion apps. Disabled by default; writes are
// atomic snapshots rather than an append-only log.
class LivePublishers {
public:
    void configure(std::string data_dir, bool enabled, bool recent_history_enabled = false);
    void set_enabled(bool enabled);
    void set_recent_history_enabled(bool enabled);
    bool enabled() const { return enabled_; }
    bool recent_history_enabled() const { return recent_history_enabled_; }
    const std::string& directory() const { return directory_; }

    void publish_sale_car(const std::optional<PublishedCar>& car);
    bool race_update_due(std::string_view mode, std::string_view course, std::string_view sequence, bool paused, bool started, bool finished) const;
    void publish_race(const PublishedRace& race, bool force = false);
    std::optional<std::uint64_t> publish_recent_race(gt3r::json::Value race, bool finalized = true);
    bool update_recent_race(std::uint64_t race_number, gt3r::json::Value race, bool finalized = true);
    std::uint64_t recent_race_count() const { return recent_total_; }
    std::vector<gt3r::json::Value> recent_races_after(std::uint64_t race_number, std::uint64_t& highest_number) const;
    size_t recent_race_count_after(std::uint64_t race_number) const;
    void clear_sale_car();
    void clear_race();
    void shutdown();

    static std::string serialize_sale_car(const std::optional<PublishedCar>& car, std::int64_t updated_at_unix_ms = 0);
    static std::string serialize_race(const std::optional<PublishedRace>& race, std::int64_t updated_at_unix_ms = 0);
    static std::string serialize_recent_races(const std::array<std::optional<gt3r::json::Value>, 50>& races,
                                              std::uint64_t total_races, std::int64_t updated_at_unix_ms = 0);

private:
    bool write_snapshot(const std::string& filename, const std::string& contents);
    void load_recent_races();
    bool write_recent_races();
    void write_inactive_snapshots();

    std::string directory_;
    bool enabled_ = false;
    bool upload_history_enabled_ = false, recent_history_enabled_ = false;
    bool sale_active_ = false;
    bool race_active_ = false;
    std::string last_sale_key_;
    std::string last_race_mode_;
    std::string last_race_course_;
    std::string last_race_sequence_;
    bool last_race_paused_ = false;
    bool last_race_started_ = false;
    bool last_race_finished_ = false;
    bool have_race_identity_ = false;
    std::array<std::optional<gt3r::json::Value>, 50> recent_races_{};
    std::uint64_t recent_total_ = 0;
    bool recent_loaded_ = false, recent_load_failed_ = false;
    std::chrono::steady_clock::time_point sale_written_{};
    std::chrono::steady_clock::time_point race_written_{};
    std::string last_write_error_;
};

} // namespace gt4r
