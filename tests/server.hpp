#pragma once
// A small web server on this computer that misbehaves as told.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct Asked { std::string method, path, body; std::map<std::string, std::string> headers; };
struct Answer {
    int status = 200;
    std::string body;
    std::vector<std::string> headers;
    size_t breakAfter = SIZE_MAX;       // closes the connection after this much of the body
    int pauseMs = 0;                    // before the second half of the body
    bool noLength = false;
    bool chunked = false;               // as Lichess sends games
};

class Server {
public:
    explicit Server(std::function<Answer(const Asked &)> answer) : answer_(std::move(answer)) {
        WSADATA d;
        WSAStartup(MAKEWORD(2, 2), &d);
        listen_ = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(listen_, reinterpret_cast<sockaddr *>(&a), sizeof a);
        listen(listen_, 16);
        int size = sizeof a;
        getsockname(listen_, reinterpret_cast<sockaddr *>(&a), &size);
        port_ = ntohs(a.sin_port);
        main_ = std::jthread([this] {
            for (;;) {
                const SOCKET s = accept(listen_, nullptr, nullptr);
                if (s == INVALID_SOCKET) return;
                std::lock_guard hold(lock_);
                clients_.emplace_back([this, s] { serve(s); });
            }
        });
    }
    ~Server() {
        closesocket(listen_);
        main_.join();
        clients_.clear();
        WSACleanup();
    }
    std::string url() const { return "http://127.0.0.1:" + std::to_string(port_); }
    std::vector<Asked> asked() { std::lock_guard hold(lock_); return log_; }
    void forget() { std::lock_guard hold(lock_); log_.clear(); }
private:
    static bool put(SOCKET s, const char *data, size_t size) {
        while (size) {
            const int n = send(s, data, int(size > 65536 ? 65536 : size), 0);
            if (n <= 0) return false;
            data += n;
            size -= size_t(n);
        }
        return true;
    }
    void serve(SOCKET s) {
        std::string in;
        char block[4096];
        size_t end;
        while ((end = in.find("\r\n\r\n")) == std::string::npos) {
            const int n = recv(s, block, sizeof block, 0);
            if (n <= 0) { closesocket(s); return; }
            in.append(block, size_t(n));
        }
        Asked a;
        const size_t one = in.find(' '), two = in.find(' ', one + 1);
        a.method = in.substr(0, one);
        a.path = in.substr(one + 1, two - one - 1);
        for (size_t at = in.find("\r\n") + 2; at < end;) {
            const size_t stop = in.find("\r\n", at), colon = in.find(':', at);
            std::string name = in.substr(at, colon - at);
            for (char &c : name) c = char(tolower(static_cast<unsigned char>(c)));
            a.headers[name] = in.substr(colon + 2, stop - colon - 2);
            at = stop + 2;
        }
        a.body = in.substr(end + 4);
        const size_t length = a.headers.count("content-length") ? std::stoul(a.headers["content-length"]) : 0;
        while (a.body.size() < length) {
            const int n = recv(s, block, sizeof block, 0);
            if (n <= 0) break;
            a.body.append(block, size_t(n));
        }
        { std::lock_guard hold(lock_); log_.push_back(a); }
        const Answer r = answer_(a);
        std::string head = "HTTP/1.1 " + std::to_string(r.status) + " X\r\nConnection: close\r\n";
        if (r.chunked) head += "Transfer-Encoding: chunked\r\n";
        else if (!r.noLength) head += "Content-Length: " + std::to_string(r.body.size()) + "\r\n";
        for (const auto &h : r.headers) head += h + "\r\n";
        head += "\r\n";
        if (r.chunked) {
            bool good = put(s, head.data(), head.size());
            for (size_t at = 0; good && at < r.body.size() && at < r.breakAfter; at += 500) {
                const std::string piece = r.body.substr(at, 500);
                char size[16];
                snprintf(size, sizeof size, "%zx\r\n", piece.size());
                good = put(s, size, strlen(size)) && put(s, piece.data(), piece.size()) && put(s, "\r\n", 2);
            }
            if (good && r.breakAfter >= r.body.size()) put(s, "0\r\n\r\n", 5);
        } else if (put(s, head.data(), head.size()) && a.method != "HEAD") {
            const size_t all = r.body.size() < r.breakAfter ? r.body.size() : r.breakAfter, half = r.pauseMs ? all / 2 : all;
            if (put(s, r.body.data(), half) && half < all) {
                Sleep(DWORD(r.pauseMs));
                put(s, r.body.data() + half, all - half);
            }
        }
        shutdown(s, SD_SEND);
        while (recv(s, block, sizeof block, 0) > 0) {}
        closesocket(s);
    }
    std::function<Answer(const Asked &)> answer_;
    SOCKET listen_;
    int port_ = 0;
    std::mutex lock_;
    std::vector<Asked> log_;
    std::vector<std::jthread> clients_;
    std::jthread main_;
};
