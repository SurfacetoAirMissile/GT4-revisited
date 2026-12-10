#pragma once

#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace gt4r {

// One snapshot request at a time; the caller owns per-endpoint retry and acknowledgment state.
class SnapshotUpload {
public:
    struct Result {
        int channel = -1;
        std::string server;
        std::string hash;
        bool accepted = false;
        int status_code = 0;
        std::string error;
    };

    SnapshotUpload() = default;
    ~SnapshotUpload();
    SnapshotUpload(const SnapshotUpload&) = delete;
    SnapshotUpload& operator=(const SnapshotUpload&) = delete;

    bool start(int channel, std::string server, std::string path, std::string hash, std::string json);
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
