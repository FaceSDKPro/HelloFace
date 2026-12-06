#include "image_download.h"
#include "win_util.h"
#include <winhttp.h>
#include <array>
#include <chrono>

namespace hiface_demo {
namespace {
struct InternetHandle {
    HINTERNET value;
    explicit InternetHandle(HINTERNET handle) : value(handle) {
        if (!value) throw std::runtime_error("Cannot open image download");
    }
    ~InternetHandle() { WinHttpCloseHandle(value); }
    InternetHandle(const InternetHandle&) = delete;
};
void requireHttp(BOOL success) { if (!success) throw std::runtime_error("HTTPS image download failed (" + std::to_string(GetLastError()) + ")"); }
}
std::vector<uint8_t> downloadImage(const std::string& value, const std::function<bool()>& current) {
    const auto url = widen(value);
    URL_COMPONENTS parts{}; parts.dwStructSize = sizeof(parts);
    parts.dwSchemeLength = parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength =
        parts.dwUserNameLength = parts.dwPasswordLength = static_cast<DWORD>(-1);
    if (url.size() > 8192 || !WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts) ||
        parts.nScheme != INTERNET_SCHEME_HTTPS || !parts.dwHostNameLength || parts.dwUserNameLength || parts.dwPasswordLength)
        throw std::runtime_error("Expected an HTTPS image URL without credentials");
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
    if (path.empty()) path = L"/";
    path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    if (path.find(L'#') != std::wstring::npos) throw std::runtime_error("Image URL fragments are unsupported");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    const auto check = [&] {
        if ((current && !current()) || std::chrono::steady_clock::now() >= deadline)
            throw std::runtime_error("Image download cancelled or timed out");
    };
    check();
    InternetHandle session(WinHttpOpen(L"HelloFaceDemo/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    // Bounded synchronous operations stay on App's worker. Cancellation is checked between calls;
    // DNS/connect/send timeouts are configured to 5s and receive timeout to 2s.
    requireHttp(WinHttpSetTimeouts(session.value, 5000, 5000, 5000, 2000));
    InternetHandle connection(WinHttpConnect(session.value, host.c_str(), parts.nPort, 0));
    InternetHandle request(WinHttpOpenRequest(connection.value, L"GET", path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    requireHttp(WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)));
    DWORD disabled = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    requireHttp(WinHttpSetOption(request.value, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled)));
    check();
    requireHttp(WinHttpSendRequest(request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0));
    check(); requireHttp(WinHttpReceiveResponse(request.value, nullptr));
    DWORD status = 0, bytes = sizeof(status);
    requireHttp(WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &status, &bytes, WINHTTP_NO_HEADER_INDEX));
    if (status < 200 || status >= 300) throw std::runtime_error("Image HTTP status " + std::to_string(status));
    constexpr size_t maximum = 20u * 1024 * 1024;
    DWORD length = 0; bytes = sizeof(length);
    if (WinHttpQueryHeaders(request.value, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &length, &bytes, WINHTTP_NO_HEADER_INDEX) && length > maximum)
        throw std::runtime_error("Image exceeds 20 MiB");
    std::vector<uint8_t> result;
    std::array<uint8_t, 16384> buffer{};
    for (;;) {
        check(); DWORD read = 0;
        requireHttp(WinHttpReadData(request.value, buffer.data(), static_cast<DWORD>(buffer.size()), &read));
        check(); if (!read) break;
        if (read > maximum - result.size()) throw std::runtime_error("Image exceeds 20 MiB");
        result.insert(result.end(), buffer.begin(), buffer.begin() + read);
    }
    return result;
}
}
