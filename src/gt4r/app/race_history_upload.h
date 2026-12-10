#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace gt4r {

// One bounded HTTP request at a time. Network work stays off the app thread; completed results
// are consumed by App::iterate, where config and the local history file are updated.
class RaceHistoryUpload {
public:
    struct Result {
        std::string server;
        std::uint64_t highest_race = 0;
        size_t race_count = 0;
        bool accepted = false;
        int status_code = 0;
        std::string error;
    };

    ~RaceHistoryUpload();
    RaceHistoryUpload(const RaceHistoryUpload&) = delete;
    RaceHistoryUpload& operator=(const RaceHistoryUpload&) = delete;
    RaceHistoryUpload() = default;

    bool start(std::string server, std::string json, std::uint64_t highest_race, size_t race_count);
    std::optional<Result> take();
    bool busy() const { return busy_.load(std::memory_order_acquire); }
    void shutdown();

private:
    std::atomic<bool> busy_{false}, done_{false}, cancel_{false};
    std::mutex result_mutex_;
    std::optional<Result> result_;
    std::thread thread_;
};

} // namespace gt4r
