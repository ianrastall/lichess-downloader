#include "token_store.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wincred.h>

static wchar_t Target[] = L"Oberon.LichessDownloader/token", User[] = L"lichess.org";

TokenStore windowsTokenStore() {
    return {
        [] {
            CREDENTIALW *c = nullptr;
            std::string token;
            if (CredReadW(Target, CRED_TYPE_GENERIC, 0, &c)) {
                token.assign(reinterpret_cast<const char *>(c->CredentialBlob), c->CredentialBlobSize);
                SecureZeroMemory(c->CredentialBlob, c->CredentialBlobSize);
                CredFree(c);
            }
            return token;
        },
        [](const std::string &token) {
            if (token.empty()) return CredDeleteW(Target, CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
            std::string copy = token;
            CREDENTIALW c{};
            c.Type = CRED_TYPE_GENERIC;
            c.TargetName = Target;
            c.UserName = User;
            c.CredentialBlob = reinterpret_cast<BYTE *>(copy.data());
            c.CredentialBlobSize = DWORD(copy.size());
            c.Persist = CRED_PERSIST_LOCAL_MACHINE;
            const bool good = CredWriteW(&c, 0);
            SecureZeroMemory(copy.data(), copy.size());
            return good;
        }};
}
