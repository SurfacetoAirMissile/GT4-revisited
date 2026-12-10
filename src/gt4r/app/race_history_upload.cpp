#include "gt4r/app/race_history_upload.h"

#include "gt4r/net/race_upload.h"

#include <utility>

namespace gt4r {

RaceHistoryUpload::~RaceHistoryUpload() { shutdown(); }

bool RaceHistoryUpload::start(std::string server, std::string json, std::uint64_t highest_race, size_t race_count) {
    if (busy_.exchange(true, std::memory_order_acq_rel)) return false;
    if (thread_.joinable()) thread_.join();
    done_.store(false, std::memory_order_release), cancel_.store(false, std::memory_order_release);
    thread_ = std::thread([this, server = std::move(server), json = std::move(json), highest_race, race_count]() mutable {
        const net::RaceUploadResponse response = net::post_race_history(server, json, 3000, &cancel_);
        Result result;
        result.server = std::move(server);
        result.highest_race = highest_race;
        result.race_count = race_count;
        result.accepted = response.accepted;
        result.status_code = response.status_code;
        result.error = response.error;
        {
            std::lock_guard lock(result_mutex_);
            result_ = std::move(result);
        }
        done_.store(true, std::memory_order_release);
    });
    return true;
}

std::optional<RaceHistoryUpload::Result> RaceHistoryUpload::take() {
    if (!done_.load(std::memory_order_acquire)) return std::nullopt;
    if (thread_.joinable()) thread_.join();
    std::optional<Result> result;
    {
        std::lock_guard lock(result_mutex_);
        result = std::move(result_);
        result_.reset();
    }
    done_.store(false, std::memory_order_release);
    busy_.store(false, std::memory_order_release);
    return result;
}

void RaceHistoryUpload::shutdown() {
    cancel_.store(true, std::memory_order_release);
    if (thread_.joinable()) thread_.join();
    busy_.store(false, std::memory_order_release);
    done_.store(false, std::memory_order_release);
}

} // namespace gt4r
