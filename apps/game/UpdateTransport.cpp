#include "UpdateTransport.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string_view>

#if defined(_WIN32)
#include <windows.h>
#include <winhttp.h>
#elif defined(__ANDROID__)
#include "platform/android/jni/JniHelper.h"
#else
#include <curl/curl.h>
#endif

namespace milk::game
{
namespace
{
constexpr int kLimit = 8192;
#if !defined(_WIN32)
constexpr std::string_view kUrl = "https://nilesthump.github.io/MilkTower/update.json";
#endif

#if defined(_WIN32)
using Handle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;

std::string readManifest(HINTERNET request)
{
    DWORD status{};
    DWORD length = sizeof(status);
    if (!WinHttpQueryHeaders(request,
                             WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX,
                             &status,
                             &length,
                             WINHTTP_NO_HEADER_INDEX) ||
        status != HTTP_STATUS_OK)
    {
        return {};
    }

    std::array<char, kLimit + 1> bytes{};
    DWORD used = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (used <= kLimit && std::chrono::steady_clock::now() < deadline)
    {
        DWORD count = 0;
        if (!WinHttpReadData(request, bytes.data() + used, kLimit + 1 - used, &count))
        {
            return {};
        }
        if (count == 0)
        {
            return {bytes.data(), used};
        }
        used += count;
    }
    return {};
}
#elif !defined(__ANDROID__)
struct Buffer
{
    std::array<char, kLimit> bytes{};
    std::size_t used{};
};

std::size_t receive(char* data, std::size_t size, std::size_t count, void* context)
{
    auto& buffer = *static_cast<Buffer*>(context);
    if (!size || count > (buffer.bytes.size() - buffer.used) / size)
    {
        return 0;
    }
    const auto length = size * count;
    std::memcpy(buffer.bytes.data() + buffer.used, data, length);
    buffer.used += length;
    return length;
}
#endif
} // namespace

std::string fetchUpdate()
{
#if defined(_WIN32)
    Handle session{WinHttpOpen(L"MilkTower",
                               WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                               WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS,
                               0),
                   WinHttpCloseHandle};
    if (!session || !WinHttpSetTimeouts(session.get(), 2000, 3000, 2000, 3000))
    {
        return {};
    }
    Handle connection{
        WinHttpConnect(session.get(), L"nilesthump.github.io", INTERNET_DEFAULT_HTTPS_PORT, 0),
        WinHttpCloseHandle};
    if (!connection)
    {
        return {};
    }
    Handle request{WinHttpOpenRequest(connection.get(),
                                      L"GET",
                                      L"/MilkTower/update.json",
                                      nullptr,
                                      WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES,
                                      WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH),
                   WinHttpCloseHandle};
    DWORD disabled =
        WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION | WINHTTP_DISABLE_COOKIES;
    if (!request ||
        !WinHttpSetOption(request.get(),
                          WINHTTP_OPTION_DISABLE_FEATURE,
                          &disabled,
                          sizeof(disabled)) ||
        !WinHttpSendRequest(request.get(),
                            WINHTTP_NO_ADDITIONAL_HEADERS,
                            0,
                            WINHTTP_NO_REQUEST_DATA,
                            0,
                            0,
                            0) ||
        !WinHttpReceiveResponse(request.get(), nullptr))
    {
        return {};
    }
    return readManifest(request.get());
#elif defined(__ANDROID__)
    return ax::JniHelper::callStaticStringMethod("io.github.nilesthump.milktower.TowerActivity",
                                                 "fetchUpdate",
                                                 kUrl,
                                                 kLimit);
#else
    // Axmol 自带的 Linux 静态 libcurl 未必设置了系统根证书路径。
    const char* ca = std::getenv("SSL_CERT_FILE");
    Buffer buffer;
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl{curl_easy_init(), curl_easy_cleanup};
    auto* handle = curl.get();
    long status = 0;
    if (!handle || curl_easy_setopt(handle, CURLOPT_URL, kUrl.data()) != CURLE_OK ||
        curl_easy_setopt(handle,
                         CURLOPT_CAINFO,
                         ca && *ca ? ca : "/etc/ssl/certs/ca-certificates.crt") != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT_MS, 3000L) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_TIMEOUT_MS, 6000L) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, receive) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_WRITEDATA, &buffer) != CURLE_OK ||
        curl_easy_perform(handle) != CURLE_OK ||
        curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status) != CURLE_OK || status != 200)
    {
        return {};
    }
    return {buffer.bytes.data(), buffer.used};
#endif
}
} // namespace milk::game
