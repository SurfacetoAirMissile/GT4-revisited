#include "gt4r/app/snapshot_upload.h"

#include "gt4r/net/race_upload.h"

#include <utility>

namespace gt4r {

SnapshotUpload::~SnapshotUpload() { shutdown(); }

bool SnapshotUpload::start(int channel, std::string server, std::string path, std::string hash, std::string json) {
    if (busy_.exchange(true, std::memory_order_acq_rel)) return false;
    if (thread_.joinable()) thread_.join();
    done_.store(false, std::memory_order_release), cancel_.store(false, std::memory_order_release);
    thread_ = std::thread([this, channel, server = std::move(server), path = std::move(path), hash = std::move(hash), json = std::move(json)]() mutable {
        const net::RaceUploadResponse response = net::post_json(server, path, json, 3000, &cancel_);
        Result result;
        result.channel = channel;
        result.server = std::move(server);
        result.hash = std::move(hash);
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

std::optional<SnapshotUpload::Result> SnapshotUpload::take() {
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

void SnapshotUpload::shutdown() {
    cancel_.store(true, std::memory_order_release);
    if (thread_.joinable()) thread_.join();
    busy_.store(false, std::memory_order_release);
    done_.store(false, std::memory_order_release);
}

} // namespace gt4r
