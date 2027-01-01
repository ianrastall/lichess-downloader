#include "http.hpp"
#include "lichess.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <string_view>

static std::wstring wide(std::string_view text) {
    std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), out.data(), int(out.size()));
    return out;
}
static std::string says(DWORD code) {
    switch (code) {
    case ERROR_WINHTTP_NAME_NOT_RESOLVED: return "the server was not found. Is this computer online?";
    case ERROR_WINHTTP_CANNOT_CONNECT: return "the server could not be reached";
    case ERROR_WINHTTP_TIMEOUT: return "the server does not answer";
    case ERROR_WINHTTP_CONNECTION_ERROR: return "the connection was lost";
    case ERROR_WINHTTP_SECURE_FAILURE: return "the connection is not safe: the server's certificate was not accepted";
    default: return "network error " + std::to_string(code);
    }
}

// What Windows reports from threads of its own, and what waits for it here.
struct Response::State {
    enum class Event { None, Sent, Headers, Available, Data, Error };
    std::stop_token stop;
    std::chrono::seconds silence{60};
    HINTERNET connection = nullptr, request = nullptr;
    std::mutex lock;
    std::condition_variable_any changed;
    Event event = Event::None;
    DWORD result = 0;
    bool closed = false;
    int status = 0;
    uint64_t length = 0, received = 0;
    std::vector<char> piece = std::vector<char>(256 << 10);
    std::string body;           // has to stay while it is being sent

    ~State() {
        if (request) {
            // Windows may still be writing into the piece until it says that the request is closed.
            WinHttpCloseHandle(request);
            std::unique_lock hold(lock);
            changed.wait(hold, [&] { return closed; });
        }
        if (connection) WinHttpCloseHandle(connection);
    }
    void expect() {
        std::lock_guard hold(lock);
        event = Event::None;
    }
    DWORD wait(Event wanted) {
        std::unique_lock hold(lock);
        const bool came = changed.wait_for(hold, stop, silence, [&] { return event != Event::None; });
        if (stop.stop_requested()) throw Cancelled();
        if (!came) throw Broken("nothing has arrived for " + std::to_string(silence.count()) + " seconds");
        if (event == Event::Error) throw Broken(says(result));
        if (event != wanted) throw Broken("the connection is confused");
        return result;
    }
    static void CALLBACK called(HINTERNET, DWORD_PTR context, DWORD status, void *info, DWORD size) {
        auto *s = reinterpret_cast<State *>(context);
        if (!s) return;
        Event e = Event::None;
        DWORD r = 0;
        switch (status) {
        case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE: e = Event::Sent; break;
        case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: e = Event::Headers; break;
        case WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE: e = Event::Available; r = *static_cast<DWORD *>(info); break;
        case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: e = Event::Data; r = size; break;
        case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: e = Event::Error; r = static_cast<WINHTTP_ASYNC_RESULT *>(info)->dwError; break;
        case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: {
            std::lock_guard hold(s->lock);
            s->closed = true;
            s->changed.notify_all();        // under the lock: after it the state may be gone
            return;
        }
        default: return;
        }
        std::lock_guard hold(s->lock);
        s->event = e;
        s->result = r;
        s->changed.notify_all();
    }
};

Response::Response(std::unique_ptr<State> state) : state_(std::move(state)) {}
Response::Response(Response &&) noexcept = default;
Response::~Response() = default;
int Response::status() const { return state_->status; }

std::string Response::header(const wchar_t *name) const {
    wchar_t value[1024];
    DWORD size = sizeof value;
    if (!WinHttpQueryHeaders(state_->request, WINHTTP_QUERY_CUSTOM, name, value, &size, WINHTTP_NO_HEADER_INDEX)) return {};
    std::string out;
    for (DWORD i = 0; i < size / sizeof(wchar_t); ++i) out += value[i] < 128 ? char(value[i]) : '?';
    return out;
}
uint64_t Response::length() const {
    const std::string text = header(L"Content-Length");
    uint64_t n = 0;
    for (char c : text) {
        if (c < '0' || c > '9' || n > UINT64_MAX / 100) return 0;
        n = n * 10 + uint64_t(c - '0');
    }
    return n;
}
std::span<const char> Response::next() {
    DWORD room = DWORD(state_->piece.size());
    if (!state_->length) {
        // Games come slowly and with no length given. Reading alone would wait for a full piece, and lose what had come when the connection breaks.
        state_->expect();
        if (!WinHttpQueryDataAvailable(state_->request, nullptr)) throw Broken(says(GetLastError()));
        room = std::min(room, state_->wait(State::Event::Available));
        if (!room) return {};
    }
    state_->expect();
    if (!WinHttpReadData(state_->request, state_->piece.data(), room, nullptr)) throw Broken(says(GetLastError()));
    const DWORD size = state_->wait(State::Event::Data);
    state_->received += size;
    // Windows takes a connection that closes early for the end of the answer.
    if (!size && state_->received < state_->length) throw Broken("the connection closed early");
    return {state_->piece.data(), size};
}
std::string Response::text(size_t limit) {
    std::string out;
    for (auto piece = next(); !piece.empty(); piece = next()) {
        out.append(piece.data(), piece.size());
        if (out.size() > limit) throw Failure("The answer of the server is longer than it should be.");
    }
    return out;
}

Http::Http(std::chrono::seconds silence) : silence_(silence) {
    const std::wstring name = L"LichessDownloader/" + wide(ld_version());
    session_ = WinHttpOpen(name.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (!session_) throw Failure("Windows does not offer a way to the network.");
    WinHttpSetStatusCallback(session_, Response::State::called, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0);
}
Http::~Http() { WinHttpCloseHandle(session_); }

Response Http::open(const Request &r, std::stop_token stop, std::chrono::seconds silence) const {
    if (stop.stop_requested()) throw Cancelled();
    const std::wstring url = wide(r.url);
    URL_COMPONENTS parts{.dwStructSize = sizeof parts, .dwSchemeLength = DWORD(-1), .dwHostNameLength = DWORD(-1), .dwUrlPathLength = DWORD(-1), .dwExtraInfoLength = DWORD(-1)};
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) throw Failure("That is not an address: " + r.url);
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength), path = std::wstring(parts.lpszUrlPath, parts.dwUrlPathLength) + std::wstring(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    const bool safe = parts.nScheme == INTERNET_SCHEME_HTTPS, here = host == L"127.0.0.1";
    if (!safe && !here) throw Failure("Only safe addresses are opened, not " + r.url);

    auto s = std::make_unique<Response::State>();
    s->stop = stop;
    s->silence = silence.count() ? silence : silence_;
    s->body = r.body;
    s->connection = WinHttpConnect(session_, host.c_str(), parts.nPort, 0);
    HINTERNET request = s->connection ? WinHttpOpenRequest(s->connection, wide(r.method).c_str(), path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, safe ? WINHTTP_FLAG_SECURE : 0) : nullptr;
    if (!request) throw Broken(says(GetLastError()));
    DWORD_PTR context = reinterpret_cast<DWORD_PTR>(s.get());
    if (!WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context)) { WinHttpCloseHandle(request); throw Failure("The request could not be made."); }
    s->request = request;
    const int wait = int(std::chrono::milliseconds(s->silence).count());
    WinHttpSetTimeouts(request, 30000, 30000, wait, wait);
    DWORD features = WINHTTP_DISABLE_COOKIES;
    WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &features, sizeof features);

    std::string headers;
    for (const auto &[name, value] : r.headers) headers += name + ": " + value + "\r\n";
    if (!r.token.empty() && (host == L"lichess.org" || here)) {
        headers += "Authorization: Bearer " + r.token + "\r\n";
        // Never along to another server, should there be a redirection
        DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
    }
    const std::wstring lines = wide(headers);
    if (!lines.empty() && !WinHttpAddRequestHeaders(request, lines.c_str(), DWORD(lines.size()), WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE)) throw Failure("The request could not be made.");
    s->expect();
    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, s->body.empty() ? nullptr : s->body.data(), DWORD(s->body.size()), DWORD(s->body.size()), context)) throw Broken(says(GetLastError()));
    s->wait(Response::State::Event::Sent);
    s->expect();
    if (!WinHttpReceiveResponse(request, nullptr)) throw Broken(says(GetLastError()));
    s->wait(Response::State::Event::Headers);
    DWORD status = 0, size = sizeof status;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    s->status = int(status);
    Response out(std::move(s));
    out.state_->length = r.method == "HEAD" ? 0 : out.length();
    return out;
}
