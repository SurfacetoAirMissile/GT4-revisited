#include "gt4r/net/race_upload.h"

#include "net/socket.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <climits>
#include <cstring>
#include <string>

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
bool set_nonblocking(Socket socket) {
    u_long enabled = 1;
    return ioctlsocket(socket, FIONBIO, &enabled) == 0;
}
bool would_block() {
    const int error = WSAGetLastError();
    return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS || error == WSAEALREADY;
}
bool interrupted() { return WSAGetLastError() == WSAEINTR; }
int socket_error() { return WSAGetLastError(); }
} // namespace
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
namespace {
using Socket = int;
constexpr Socket kInvalidSocket = -1;
void close_socket(Socket socket) { ::close(socket); }
bool set_nonblocking(Socket socket) {
    const int flags = fcntl(socket, F_GETFL, 0);
    return flags >= 0 && fcntl(socket, F_SETFL, flags | O_NONBLOCK) == 0;
}
bool would_block() { return errno == EINPROGRESS || errno == EWOULDBLOCK || errno == EAGAIN || errno == EALREADY; }
bool interrupted() { return errno == EINTR; }
int socket_error() { return errno; }
} // namespace
#endif

namespace gt4r::net {
namespace {

using Clock = std::chrono::steady_clock;

bool wait_socket(Socket socket, bool writing, Clock::time_point deadline, const std::atomic<bool>* cancel) {
    while (Clock::now() < deadline) {
        if (cancel && cancel->load(std::memory_order_acquire)) return false;
        const auto remaining = std::chrono::duration_cast<std::chrono::microseconds>(deadline - Clock::now());
        const auto slice = (std::min)(remaining, std::chrono::microseconds(100000));
        timeval timeout{};
        timeout.tv_sec = long(slice.count() / 1000000);
        timeout.tv_usec = long(slice.count() % 1000000);
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(socket, &ready);
        const int result = select(
#if defined(_WIN32)
            0,
#else
            socket + 1,
#endif
            writing ? nullptr : &ready, writing ? &ready : nullptr, nullptr, &timeout);
        if (result > 0) return true;
        if (result < 0 && !interrupted()) return false;
    }
    return false;
}

bool parse_port(std::string_view text, std::uint16_t& port) {
    if (text.empty()) return false;
    unsigned value = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || value == 0 || value > 65535) return false;
    port = std::uint16_t(value);
    return true;
}

bool valid_ipv4_text(std::string_view host) {
    size_t start = 0;
    int parts = 0;
    while (start <= host.size()) {
        const size_t end = host.find('.', start);
        const std::string_view part = host.substr(start, end == std::string_view::npos ? host.size() - start : end - start);
        if (part.empty() || part.size() > 3) return false;
        unsigned value = 0;
        const auto parsed = std::from_chars(part.data(), part.data() + part.size(), value);
        if (parsed.ec != std::errc{} || parsed.ptr != part.data() + part.size() || value > 255) return false;
        ++parts;
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return parts == 4;
}

bool send_all(Socket socket, std::string_view bytes, Clock::time_point deadline, const std::atomic<bool>* cancel, std::string& error) {
    size_t sent = 0;
    while (sent < bytes.size()) {
        if (!wait_socket(socket, true, deadline, cancel)) {
            error = "timed out sending request";
            return false;
        }
#if defined(_WIN32)
        const int n = ::send(socket, bytes.data() + sent, int((std::min<size_t>)(bytes.size() - sent, INT_MAX)), 0);
#else
        const ssize_t n = ::send(socket, bytes.data() + sent, bytes.size() - sent,
#ifdef MSG_NOSIGNAL
                                 MSG_NOSIGNAL
#else
                                 0
#endif
        );
#endif
        if (n > 0) {
            sent += size_t(n);
            continue;
        }
        if (n < 0 && (would_block() || interrupted())) continue;
        error = "could not send request (socket error " + std::to_string(socket_error()) + ")";
        return false;
    }
    return true;
}

bool parse_status(std::string_view header, int& status) {
    const size_t line_end = header.find("\r\n");
    if (line_end == std::string_view::npos || header.substr(0, 5) != "HTTP/") return false;
    const size_t space = header.find(' ');
    if (space == std::string_view::npos || space + 4 > line_end) return false;
    const std::string_view code = header.substr(space + 1, 3);
    const auto parsed = std::from_chars(code.data(), code.data() + code.size(), status);
    return parsed.ec == std::errc{} && parsed.ptr == code.data() + code.size();
}

} // namespace

bool parse_race_upload_target(std::string_view text, RaceUploadTarget& target, std::string* error) {
    const auto fail = [&] {
        if (error) *error = "enter an IPv4 or IPv6 address, optionally followed by :port";
        return false;
    };
    if (text.empty() || text.size() > 63) return fail();

    std::string_view host = text, port_text;
    bool has_port = false;
    if (text.front() == '[') {
        const size_t close = text.find(']');
        if (close == std::string_view::npos || close == 1) return fail();
        host = text.substr(1, close - 1);
        if (close + 1 < text.size()) {
            if (text[close + 1] != ':') return fail();
            port_text = text.substr(close + 2);
            has_port = true;
        }
    } else {
        const size_t first_colon = text.find(':');
        if (first_colon != std::string_view::npos && text.find(':', first_colon + 1) == std::string_view::npos) {
            host = text.substr(0, first_colon);
            port_text = text.substr(first_colon + 1);
            has_port = true;
        }
        // More than one colon is an unbracketed IPv6 address with the default port.
    }
    if (host.empty()) return fail();
    for (const char c : host)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == '.' || c == ':')) return fail();
    if (host.find(':') == std::string_view::npos && !valid_ipv4_text(host)) return fail();

    target.host.assign(host);
    target.port = kRaceUploadPort;
    if (has_port && !parse_port(port_text, target.port)) return fail();

    // Let the same resolver used by online play validate numeric address syntax. The host has
    // already been restricted to digits, hex letters, dots and colons, so this cannot do DNS.
    const std::string resolve_text = (host.find(':') != std::string_view::npos ? "[" + std::string(host) + "]:" : std::string(host) + ":") + std::to_string(target.port);
    gt3r::net::Address address;
    std::string resolve_error;
    if (!gt3r::net::resolve(resolve_text, kRaceUploadPort, address, &resolve_error)) return fail();
    return true;
}

RaceUploadResponse post_json(std::string_view server, std::string_view path, std::string_view json, int timeout_ms, const std::atomic<bool>* cancel) {
    RaceUploadResponse result;
    RaceUploadTarget target;
    if (!parse_race_upload_target(server, target, &result.error)) return result;
    if (path.empty() || path.front() != '/' || path.find_first_of(" \r\n") != std::string_view::npos) {
        result.error = "request path must be an absolute HTTP path";
        return result;
    }
    if (json.size() > 16 * 1024 * 1024) {
        result.error = "JSON document is too large";
        return result;
    }

    const std::string resolve_text = (target.host.find(':') != std::string::npos ? "[" + target.host + "]:" : target.host + ":") + std::to_string(target.port);
    gt3r::net::Address address;
    if (!gt3r::net::resolve(resolve_text, kRaceUploadPort, address, &result.error)) return result;

    Socket socket = ::socket(address.family(), SOCK_STREAM, IPPROTO_TCP);
    if (socket == kInvalidSocket) {
        result.error = "could not open a TCP socket (socket error " + std::to_string(socket_error()) + ")";
        return result;
    }
    struct Close {
        Socket socket;
        ~Close() { close_socket(socket); }
    } close{socket};
#if defined(SO_NOSIGPIPE)
    int no_sigpipe = 1;
    setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, reinterpret_cast<const char*>(&no_sigpipe), sizeof no_sigpipe);
#endif
    if (!set_nonblocking(socket)) {
        result.error = "could not set the TCP socket nonblocking";
        return result;
    }

    const sockaddr* peer = reinterpret_cast<const sockaddr*>(address.storage);
    if (::connect(socket, peer, int(address.length)) != 0) {
        if (!would_block()) {
            result.error = "could not connect to server (socket error " + std::to_string(socket_error()) + ")";
            return result;
        }
        const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds((std::max)(timeout_ms, 1));
        if (!wait_socket(socket, true, deadline, cancel)) {
            result.error = "timed out connecting to server";
            return result;
        }
        int error = 0;
#if defined(_WIN32)
        int size = sizeof error;
#else
        socklen_t size = sizeof error;
#endif
        if (getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size) != 0 || error != 0) {
            result.error = "could not connect to server (socket error " + std::to_string(error ? error : socket_error()) + ")";
            return result;
        }
    }

    const std::string host_header = (target.host.find(':') != std::string::npos ? "[" + target.host + "]:" : target.host + ":") + std::to_string(target.port);
    std::string request = "POST " + std::string(path) + " HTTP/1.1\r\nHost: " + host_header +
                          "\r\nContent-Type: application/json\r\nAccept: application/json\r\nConnection: close\r\nContent-Length: " +
                          std::to_string(json.size()) + "\r\n\r\n";
    request.append(json);
    const Clock::time_point io_deadline = Clock::now() + std::chrono::milliseconds((std::max)(timeout_ms, 1));
    if (!send_all(socket, request, io_deadline, cancel, result.error)) return result;

    std::string response;
    response.reserve(1024);
    while (response.size() < 16 * 1024) {
        if (!wait_socket(socket, false, io_deadline, cancel)) {
            result.error = "timed out waiting for server";
            return result;
        }
        char buffer[2048];
#if defined(_WIN32)
        const int n = ::recv(socket, buffer, sizeof buffer, 0);
#else
        const ssize_t n = ::recv(socket, buffer, sizeof buffer, 0);
#endif
        if (n > 0) {
            response.append(buffer, size_t(n));
            const size_t end = response.find("\r\n\r\n");
            if (end != std::string::npos) {
                result.status_code = 0;
                if (!parse_status(std::string_view(response).substr(0, end), result.status_code)) {
                    result.error = "server returned an invalid HTTP response";
                    return result;
                }
                result.accepted = result.status_code >= 200 && result.status_code < 300;
                if (!result.accepted) result.error = "server returned HTTP " + std::to_string(result.status_code);
                return result;
            }
            continue;
        }
        if (n == 0) {
            result.error = "server closed the connection without an HTTP response";
            return result;
        }
        if (would_block() || interrupted()) continue;
        result.error = "could not read server response (socket error " + std::to_string(socket_error()) + ")";
        return result;
    }
    result.error = "server response headers are too large";
    return result;
}

RaceUploadResponse post_race_history(std::string_view server, std::string_view json, int timeout_ms, const std::atomic<bool>* cancel) {
    return post_json(server, kRaceUploadPath, json, timeout_ms, cancel);
}

} // namespace gt4r::net
