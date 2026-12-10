#include "test_framework.h"

#include "gt4r/net/race_upload.h"

#include <chrono>
#include <cstring>
#include <string>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
namespace {
using Socket = SOCKET;
constexpr Socket kInvalidSocket = INVALID_SOCKET;
void close_socket(Socket socket) { closesocket(socket); }
bool wait_readable(Socket socket, int ms) {
    fd_set ready;
    FD_ZERO(&ready);
    FD_SET(socket, &ready);
    timeval timeout{ms / 1000, (ms % 1000) * 1000};
    return select(0, &ready, nullptr, nullptr, &timeout) > 0;
}
} // namespace
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
namespace {
using Socket = int;
constexpr Socket kInvalidSocket = -1;
void close_socket(Socket socket) { ::close(socket); }
bool wait_readable(Socket socket, int ms) {
    fd_set ready;
    FD_ZERO(&ready);
    FD_SET(socket, &ready);
    timeval timeout{ms / 1000, (ms % 1000) * 1000};
    return select(socket + 1, &ready, nullptr, nullptr, &timeout) > 0;
}
} // namespace
#endif

namespace {

class FakeHttpServer {
public:
    explicit FakeHttpServer(int status) : status_(status) {
#if defined(_WIN32)
        WSADATA data{};
        initialized_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
        if (!initialized_) return;
#endif
        listener_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener_ == kInvalidSocket) return;
        sockaddr_in local{};
        local.sin_family = AF_INET;
        local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        local.sin_port = 0;
        if (::bind(listener_, reinterpret_cast<sockaddr*>(&local), sizeof local) != 0 || ::listen(listener_, 1) != 0) {
            close_socket(listener_);
            listener_ = kInvalidSocket;
            return;
        }
#if defined(_WIN32)
        int length = sizeof local;
#else
        socklen_t length = sizeof local;
#endif
        if (getsockname(listener_, reinterpret_cast<sockaddr*>(&local), &length) != 0) {
            close_socket(listener_);
            listener_ = kInvalidSocket;
            return;
        }
        port_ = ntohs(local.sin_port);
        thread_ = std::thread([this] { serve(); });
    }

    ~FakeHttpServer() {
        finish();
        if (listener_ != kInvalidSocket) close_socket(listener_);
#if defined(_WIN32)
        if (initialized_) WSACleanup();
#endif
    }

    bool ready() const { return listener_ != kInvalidSocket && port_ != 0; }
    std::uint16_t port() const { return port_; }
    const std::string& request() const { return request_; }
    void finish() {
        if (thread_.joinable()) thread_.join();
    }

private:
    void serve() {
        if (!wait_readable(listener_, 5000)) return;
        Socket client = ::accept(listener_, nullptr, nullptr);
        if (client == kInvalidSocket) return;
        std::string incoming;
        size_t body_size = 0;
        bool have_size = false;
        while (incoming.size() < 4 * 1024 * 1024) {
            char buffer[2048];
#if defined(_WIN32)
            const int n = ::recv(client, buffer, sizeof buffer, 0);
#else
            const ssize_t n = ::recv(client, buffer, sizeof buffer, 0);
#endif
            if (n <= 0) break;
            incoming.append(buffer, size_t(n));
            const size_t end = incoming.find("\r\n\r\n");
            if (end != std::string::npos && !have_size) {
                const size_t start = incoming.find("Content-Length: ", end > 0 ? 0 : end);
                if (start != std::string::npos && start < end) {
                    const size_t value_start = start + std::strlen("Content-Length: ");
                    const size_t value_end = incoming.find("\r\n", value_start);
                    body_size = size_t(std::stoull(incoming.substr(value_start, value_end - value_start)));
                    have_size = true;
                } else {
                    have_size = true;
                }
            }
            if (have_size) {
                const size_t body_start = incoming.find("\r\n\r\n");
                if (body_start != std::string::npos && incoming.size() >= body_start + 4 + body_size) break;
            }
        }
        request_ = std::move(incoming);
        const char* reason = status_ == 204 ? "No Content" : status_ == 200 ? "OK" : "Service Unavailable";
        const std::string response = "HTTP/1.1 " + std::to_string(status_) + " " + reason + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        size_t sent = 0;
        while (sent < response.size()) {
#if defined(_WIN32)
            const int n = ::send(client, response.data() + sent, int(response.size() - sent), 0);
#else
            const ssize_t n = ::send(client, response.data() + sent, response.size() - sent, 0);
#endif
            if (n <= 0) break;
            sent += size_t(n);
        }
        close_socket(client);
    }

    int status_ = 0;
    Socket listener_ = kInvalidSocket;
    std::uint16_t port_ = 0;
    std::string request_;
    std::thread thread_;
#if defined(_WIN32)
    bool initialized_ = false;
#endif
};

} // namespace

TEST(race_upload_address_parsing) {
    gt4r::net::RaceUploadTarget target;
    CHECK(gt4r::net::parse_race_upload_target("100.64.0.10", target));
    CHECK(target.host == "100.64.0.10");
    CHECK(target.port == gt4r::net::kRaceUploadPort);
    CHECK(gt4r::net::parse_race_upload_target("100.64.0.10:8080", target));
    CHECK(target.port == 8080);
    CHECK(gt4r::net::parse_race_upload_target("[fd7a:115c:a1e0::10]:47650", target));
    CHECK(target.host == "fd7a:115c:a1e0::10");
    CHECK(target.port == 47650);
    CHECK(gt4r::net::parse_race_upload_target("2001:db8::", target));
    CHECK(!gt4r::net::parse_race_upload_target("my-server", target));
    CHECK(!gt4r::net::parse_race_upload_target("100.64.0.10:0", target));
    CHECK(!gt4r::net::parse_race_upload_target("100.64.0.10:99999", target));
    CHECK(!gt4r::net::parse_race_upload_target("100.64.0.10/path", target));
}

TEST(race_upload_posts_json_and_requires_2xx) {
    const std::string payload = R"({"schema":"gt4r.race-upload.v1","races":[]})";
    {
        FakeHttpServer server(204);
        CHECK(server.ready());
        const auto response = gt4r::net::post_race_history("127.0.0.1:" + std::to_string(server.port()), payload, 3000);
        server.finish();
        CHECK(response.accepted);
        CHECK(response.status_code == 204);
        CHECK(server.request().find("POST /api/races HTTP/1.1\r\n") == 0);
        CHECK(server.request().find("Content-Type: application/json\r\n") != std::string::npos);
        CHECK(server.request().substr(server.request().find("\r\n\r\n") + 4) == payload);
    }
    {
        FakeHttpServer server(503);
        CHECK(server.ready());
        const auto response = gt4r::net::post_race_history("127.0.0.1:" + std::to_string(server.port()), payload, 3000);
        server.finish();
        CHECK(!response.accepted);
        CHECK(response.status_code == 503);
    }
    {
        FakeHttpServer server(204);
        CHECK(server.ready());
        const auto response = gt4r::net::post_json("127.0.0.1:" + std::to_string(server.port()), gt4r::net::kGarageSnapshotPath, payload, 3000);
        server.finish();
        CHECK(response.accepted);
        CHECK(server.request().find("POST /api/garage HTTP/1.1\r\n") == 0);
        CHECK(server.request().substr(server.request().find("\r\n\r\n") + 4) == payload);
    }
    CHECK(!gt4r::net::post_json("127.0.0.1", "/api/garage\r\nInjected: yes", payload, 100).accepted);
}
