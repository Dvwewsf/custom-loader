#pragma once

#include <windows.h>
#include <winhttp.h>

#include <string>
#include <utility>

namespace loader::auth
{

class HttpClient
{
public:
    explicit HttpClient(std::wstring host = L"unoauth.su", INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT);
    ~HttpClient();

    HttpClient(const HttpClient&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;

    std::pair<DWORD, std::string> get(const std::wstring& path);
    std::pair<DWORD, std::string> post(const std::wstring& path, const std::string& jsonBody);

private:
    std::wstring host_;
    INTERNET_PORT port_;
    HINTERNET session_ = nullptr;
};

} // namespace loader::auth
