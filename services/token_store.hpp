#pragma once
#include <functional>
#include <string>

// Where the access token is kept between two runs, if the user wants that.
struct TokenStore {
    std::function<std::string()> load = [] { return std::string(); };
    std::function<bool(const std::string &)> save = [](const std::string &) { return true; };      // an empty one removes it
};
// The Credential Manager of Windows, which encrypts it for this user.
TokenStore windowsTokenStore();
