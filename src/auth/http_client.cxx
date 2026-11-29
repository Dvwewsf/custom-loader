#include "auth/http_client.hxx"

#include <vector>

namespace loader::auth
{

HttpClient::HttpClient(std::wstring host, INTERNET_PORT port)
    : host_(std::move(host)), port_(port)
{
    session_ = WinHttpOpen(
        L"UnoBeta-Loader/1.0.0",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);

    if (session_)
    {
        WinHttpSetTimeouts(session_, 10000, 10000, 10000, 10000);

        DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
        WinHttpSetOption(session_, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
    }
}

HttpClient::~HttpClient()
{
    if (session_)
    {
        WinHttpCloseHandle(session_);
        session_ = nullptr;
    }
}

std::pair<DWORD, std::string> HttpClient::get(const std::wstring& path)
{
    if (!session_)
        return {0, ""};

    HINTERNET connect = WinHttpConnect(session_, host_.c_str(), port_, 0);
    if (!connect)
        return {0, ""};

    HINTERNET request = WinHttpOpenRequest(
        connect,
        L"GET",
        path.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE);

    if (!request)
    {
        WinHttpCloseHandle(connect);
        return {0, ""};
    }

    std::wstring headers = L"Accept: application/json\r\n";
    BOOL sent = WinHttpSendRequest(
        request,
        headers.c_str(),
        static_cast<DWORD>(headers.length()),
        WINHTTP_NO_REQUEST_DATA,
        0,
        0,
        0);

    if (sent)
        sent = WinHttpReceiveResponse(request, nullptr);

    DWORD statusCode = 0;
    std::string responseBody;

    if (sent)
    {
        DWORD statusSize = sizeof(statusCode);
        WinHttpQueryHeaders(
            request,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &statusCode,
            &statusSize,
            WINHTTP_NO_HEADER_INDEX);

        DWORD availableSize = 0;
        DWORD downloaded = 0;

        while (WinHttpQueryDataAvailable(request, &availableSize) && availableSize > 0)
        {
            std::vector<char> buffer(availableSize);
            if (WinHttpReadData(request, buffer.data(), availableSize, &downloaded) && downloaded > 0)
            {
                responseBody.append(buffer.data(), downloaded);
            }
            else
            {
                break;
            }
        }
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);

    return {statusCode, responseBody};
}

std::pair<DWORD, std::string> HttpClient::post(const std::wstring& path, const std::string& jsonBody)
{
    if (!session_)
        return {0, ""};

    HINTERNET connect = WinHttpConnect(session_, host_.c_str(), port_, 0);
    if (!connect)
        return {0, ""};

    HINTERNET request = WinHttpOpenRequest(
        connect,
        L"POST",
        path.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE);

    if (!request)
    {
        WinHttpCloseHandle(connect);
        return {0, ""};
    }

    std::wstring headers = L"Content-Type: application/json; charset=utf-8\r\nAccept: application/json\r\n";
    LPVOID optionalData = jsonBody.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(jsonBody.data());
    DWORD optionalLength = static_cast<DWORD>(jsonBody.size());
    BOOL sent = WinHttpSendRequest(
        request,
        headers.c_str(),
        static_cast<DWORD>(headers.length()),
        optionalData,
        optionalLength,
        optionalLength,
        0);

    if (sent)
        sent = WinHttpReceiveResponse(request, nullptr);

    DWORD statusCode = 0;
    std::string responseBody;

    if (sent)
    {
        DWORD statusSize = sizeof(statusCode);
        WinHttpQueryHeaders(
            request,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &statusCode,
            &statusSize,
            WINHTTP_NO_HEADER_INDEX);

        DWORD availableSize = 0;
        DWORD downloaded = 0;

        while (WinHttpQueryDataAvailable(request, &availableSize) && availableSize > 0)
        {
            std::vector<char> buffer(availableSize);
            if (WinHttpReadData(request, buffer.data(), availableSize, &downloaded) && downloaded > 0)
            {
                responseBody.append(buffer.data(), downloaded);
            }
            else
            {
                break;
            }
        }
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);

    return {statusCode, responseBody};
}

} // namespace loader::auth
