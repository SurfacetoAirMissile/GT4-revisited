#include "gt4r/app/save_snapshot.h"

#include "gt4r/menu/game_progress.h"

#include <algorithm>
#include <chrono>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string_view>

namespace gt4r {
namespace {

std::string quote(std::string_view value) {
    static constexpr char hex[] = "0123456789abcdef";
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
                out.push_back(hex[c >> 4]);
                out.push_back(hex[c & 0x0F]);
            } else {
                out.push_back(char(c));
            }
        }
    }
    out.push_back('"');
    return out;
}

std::string real(double value) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(9) << value;
    return out.str();
}

std::string nullable_place(int place) {
    return place >= 0 && place < 6 ? std::to_string(place + 1) : "null";
}

const char* medal_name(menu::SaveEditor::Medal medal) {
    using Editor = menu::SaveEditor;
    switch (medal) {
    case Editor::kBronze: return "bronze";
    case Editor::kSilver: return "silver";
    case Editor::kGold: return "gold";
    default: return "none";
    }
}

const char* engine_name(menu::SaveEditor::Engine engine) {
    using Editor = menu::SaveEditor;
    switch (engine) {
    case Editor::kNewEngine: return "new";
    case Editor::kRunIn: return "run_in";
    default: return "worn";
    }
}

std::string date_for_day(gt3r::u32 day) {
    using namespace std::chrono;
    const sys_days first = year{2005} / April / 2;
    const year_month_day date{first + days{std::int64_t(day) - menu::GameState::kFirstDay}};
    std::ostringstream out;
    out << std::setfill('0') << std::setw(4) << int(date.year()) << '-'
        << std::setw(2) << unsigned(date.month()) << '-' << std::setw(2) << unsigned(date.day());
    return out.str();
}

} // namespace

SaveSnapshotBuilder::SaveSnapshotBuilder(menu::Runtime& runtime) : runtime_(runtime), editor_(runtime) {}

std::optional<SaveSnapshotSet> SaveSnapshotBuilder::build() {
    menu::GameState& game = runtime_.game();
    if (!game.valid_game_data) return std::nullopt;
    if (!prepared_) {
        if (!editor_.prepare_read_only()) return std::nullopt;
        prepared_ = true;
    }

    const menu::CompletionStatistics stats = menu::completion_statistics(runtime_);
    const menu::SaveEditor::BSpec bspec = editor_.bspec();
    SaveSnapshotSet out;

    out.save_json = "{\"username\":" + quote(game.username) +
                    ",\"garage_key\":" + std::to_string(game.garage_key) +
                    ",\"garage_serial\":" + std::to_string(game.garage_serial) +
                    ",\"day_number\":" + std::to_string(game.today) + '}';

    std::uint64_t finished = 0;
    for (size_t place = 1; place < game.rank_counts.size(); ++place) finished += game.rank_counts[place];
    const double win_ratio = finished ? 100.0 * double(game.rank_counts[1]) / double(finished) : 0.0;
    const std::int64_t elapsed_days = std::int64_t(game.today) - menu::GameState::kFirstDay;
    out.status_json = "{\"username\":" + quote(game.username) +
                      ",\"credits\":" + std::to_string(game.money) +
                      ",\"completion_permille\":" + std::to_string(stats.completion_permille) +
                      ",\"completion_percent\":" + real(double(stats.completion_permille) / 10.0) +
                      ",\"aspec_points\":" + std::to_string(stats.aspec_points) +
                      ",\"win_ratio_percent\":" + real(win_ratio) +
                      ",\"race_wins\":" + std::to_string(game.rank_counts[1]) +
                      ",\"races_finished\":" + std::to_string(finished) +
                      ",\"races_not_finished\":" + std::to_string(game.rank_counts[0]) +
                      ",\"finishes_by_place\":[";
    for (size_t place = 1; place < game.rank_counts.size(); ++place) {
        if (place != 1) out.status_json += ',';
        out.status_json += std::to_string(game.rank_counts[place]);
    }
    out.status_json += "]";
    out.status_json += ",\"aspec_distance_m\":" + std::to_string(game.aspec_distance);
    out.status_json += ",\"bspec_distance_m\":" + std::to_string(game.bspec_distance);
    out.status_json += ",\"total_prize_money\":" + std::to_string(game.total_prize_money);
    out.status_json += ",\"total_prize_cars\":" + std::to_string(game.total_prize_cars);
    out.status_json += ",\"day_number\":" + std::to_string(game.today);
    out.status_json += ",\"days_elapsed\":" + std::to_string(elapsed_days);
    out.status_json += ",\"date\":" + quote(date_for_day(game.today));
    out.status_json += ",\"bspec\":{\"skill\":" + std::to_string(bspec.skill) +
                       ",\"machine\":" + std::to_string(bspec.machine) +
                       ",\"course\":" + std::to_string(bspec.course) +
                       ",\"battle\":" + std::to_string(bspec.battle) + "}";
    out.status_json += ",\"licenses\":[";
    bool first_license = true;
    for (const menu::SaveEditor::License& license : editor_.licenses()) {
        if (!first_license) out.status_json += ',';
        first_license = false;
        int bronze = 0, silver = 0, gold = 0;
        for (const menu::SaveEditor::LicenseTest& test : license.tests) {
            switch (editor_.medal(test)) {
            case menu::SaveEditor::kBronze: ++bronze; break;
            case menu::SaveEditor::kSilver: ++silver; break;
            case menu::SaveEditor::kGold: ++gold; break;
            default: break;
            }
        }
        out.status_json += "{\"category\":" + quote(license.category) +
                           ",\"name\":" + quote(license.name) +
                           ",\"held\":" + (editor_.license_held(license) ? "true" : "false") +
                           ",\"medals\":{\"bronze\":" + std::to_string(bronze) +
                           ",\"silver\":" + std::to_string(silver) +
                           ",\"gold\":" + std::to_string(gold) + "},\"tests\":[";
        bool first_test = true;
        for (const menu::SaveEditor::LicenseTest& test : license.tests) {
            if (!first_test) out.status_json += ',';
            first_test = false;
            const gt3r::u32 best = editor_.best_time(test);
            out.status_json += "{\"label\":" + quote(test.label) +
                               ",\"name\":" + quote(test.name) +
                               ",\"medal\":" + quote(medal_name(editor_.medal(test))) +
                               ",\"best_time_ms\":" + (best == menu::kNoTime ? "null" : std::to_string(best)) + '}';
        }
        out.status_json += "]}";
    }
    out.status_json += "]}";

    out.garage_json = "[";
    bool first_car = true;
    for (size_t slot = 0; slot < game.garage.size(); ++slot) {
        const menu::GarageEntry& car = game.garage[slot];
        if (!car.used) continue;
        if (!first_car) out.garage_json += ',';
        first_car = false;
        const menu::SaveEditor::Figures figures = editor_.figures(int(slot));
        const gt3r::u32 odometer_m = car.record ? car.record->odometer() : car.odometer;
        const gt3r::u32 odometer = editor_.odometer(int(slot));
        out.garage_json += "{\"slot\":" + std::to_string(slot) +
                           ",\"label\":" + quote(car.car) +
                           ",\"name\":" + quote(editor_.car_name(car.car)) +
                           ",\"driven\":" + (int(slot) == game.riding_car ? "true" : "false") +
                           ",\"paint_index\":" + std::to_string(editor_.car_paint(int(slot))) +
                           ",\"power_ps\":" + real(double(car.power) / 100.0) +
                           ",\"power_display\":" + std::to_string(figures.hp) +
                           ",\"power_unit\":" + quote(figures.power_unit) +
                           ",\"weight_kg\":" + std::to_string(figures.kg) +
                           ",\"acquired_day\":" + std::to_string(editor_.got_on_day(int(slot))) +
                           ",\"odometer_m\":" + std::to_string(odometer_m) +
                           ",\"odometer\":" + std::to_string(odometer) +
                           ",\"odometer_unit\":" + quote(editor_.distance_unit()) +
                           ",\"no_wear\":" + (editor_.no_wear(int(slot)) ? "true" : "false") +
                           ",\"engine\":" + quote(engine_name(editor_.engine(int(slot)))) +
                           ",\"oil_used_percent\":" + std::to_string(editor_.oil_used(int(slot))) +
                           ",\"dirt_percent\":" + std::to_string(editor_.dirt(int(slot))) +
                           ",\"body_worn_percent\":" + std::to_string(editor_.body_worn(int(slot))) +
                           ",\"active_sheet\":" + std::to_string(editor_.sheet(int(slot))) + '}';
    }
    out.garage_json += ']';

    out.events_json = "[";
    bool first_list = true;
    for (const menu::SaveEditor::EventList& list : editor_.events()) {
        if (!first_list) out.events_json += ',';
        first_list = false;
        out.events_json += "{\"name\":" + quote(list.title) + ",\"events\":[";
        bool first_event = true;
        for (const menu::SaveEditor::Event& event : list.events) {
            if (!first_event) out.events_json += ',';
            first_event = false;
            bool completed = false;
            if (event.championship) {
                completed = editor_.place(event.unit) != menu::SaveEditor::kNotRun;
            } else {
                completed = std::all_of(event.races.begin(), event.races.end(), [&](const menu::SaveEditor::EventRace& race) {
                    return editor_.place(race.unit) != menu::SaveEditor::kNotRun;
                });
            }
            const int series_place = event.championship ? editor_.place(event.unit) : menu::SaveEditor::kNotRun;
            out.events_json += "{\"code\":" + quote(event.code) +
                               ",\"name\":" + quote(event.name) +
                               ",\"level\":" + quote(event.level) +
                               ",\"championship\":" + (event.championship ? "true" : "false") +
                               ",\"entered\":" + (editor_.entered(event) ? "true" : "false") +
                               ",\"completed\":" + (completed ? "true" : "false") +
                               ",\"won\":" + (editor_.won(event) ? "true" : "false") +
                               ",\"series_place\":" + (event.championship ? nullable_place(series_place) : "null") +
                               ",\"prize_car_label\":" + (event.prize.empty() ? "null" : quote(event.prize)) +
                               ",\"prize_car_name\":" + (event.prize.empty() ? "null" : quote(editor_.car_name(event.prize))) +
                               ",\"prize_waiting\":" + (editor_.prize_waiting(event) ? "true" : "false") +
                               ",\"races\":[";
            bool first_race = true;
            for (const menu::SaveEditor::EventRace& race : event.races) {
                if (!first_race) out.events_json += ',';
                first_race = false;
                out.events_json += "{\"label\":" + quote(race.label) +
                                   ",\"name\":" + quote(race.name) +
                                   ",\"best_place\":" + nullable_place(editor_.place(race.unit)) +
                                   ",\"aspec_points\":" + std::to_string(editor_.score(race.unit)) + '}';
            }
            out.events_json += "]}";
        }
        out.events_json += "]}";
    }
    out.events_json += ']';
    return out;
}

} // namespace gt4r
