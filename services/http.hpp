#pragma once
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

// Why something did not work, in words for the user.
struct Failure : std::runtime_error { using std::runtime_error::runtime_error; };
// The connection let us down; trying again may help.
struct Broken : Failure { using Failure::Failure; };
struct Cancelled : std::exception {};

struct Request {
    std::string url;
    std::string method = "GET";
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    std::string token;      // only ever sent to lichess.org
};

// One answer, whose body arrives piece by piece. Everything can be cancelled at any moment.
class Response {
public:
    struct State;
    explicit Response(std::unique_ptr<State> state);
    Response(Response &&) noexcept;
    ~Response();
    int status() const;
    std::string header(const wchar_t *name) const;      // empty when there is none
    uint64_t length() const;                            // 0 when the server did not say
    // The next piece; empty at the end. It stays until the next call.
    std::span<const char> next();
    std::string text(size_t limit);
private:
    std::unique_ptr<State> state_;
    friend class Http;
};

// Connections by Windows itself: its certificates, its proxy settings. Only https, except to this computer in tests.
class Http {
public:
    explicit Http(std::chrono::seconds silence = std::chrono::seconds(60));
    ~Http();
    Http(const Http &) = delete;
    Http &operator=(const Http &) = delete;
    Response open(const Request &request, std::stop_token stop, std::chrono::seconds silence = {}) const;
private:
    void *session_;
    std::chrono::seconds silence_;
};
