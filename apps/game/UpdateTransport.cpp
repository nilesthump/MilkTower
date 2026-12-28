#include "UpdateTransport.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <iterator>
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
using presentation::UpdateResponse;
constexpr int kLimit = 4096;
#if !defined(_WIN32)
constexpr std::string_view kUrl = "https://nilesthump.github.io/MilkTower/version.json";
#endif

#if defined(_WIN32)
using Handle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
using Clock = std::chrono::steady_clock;

UpdateResponse
readManifest(HINTERNET request, const std::atomic_bool& cancelled, Clock::time_point deadline)
{
    DWORD status{};
    DWORD length = sizeof(status);
    if (!WinHttpQueryHeaders(request,
                             WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX,
                             &status,
                             &length,
                             WINHTTP_NO_HEADER_INDEX) ||
        cancelled || Clock::now() >= deadline)
    {
        return {};
    }
    if (status != HTTP_STATUS_OK)
    {
        return {status == 429 ? 429 : 0, {}};
    }

    std::array<char, kLimit + 1> bytes{};
    DWORD used = 0;
    while (used <= kLimit && !cancelled)
    {
        const auto remaining =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
        if (remaining <= 0)
        {
            return {};
        }
        DWORD timeout = static_cast<DWORD>(remaining);
        DWORD count = 0;
        if (!WinHttpSetOption(request, WINHTTP_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout)) ||
            !WinHttpReadData(request, bytes.data() + used, kLimit + 1 - used, &count) ||
            cancelled || Clock::now() >= deadline)
        {
            return {};
        }
        if (count == 0)
        {
            return {200, {bytes.data(), used}};
        }
        used += count;
    }
    return {};
}
#elif !defined(__ANDROID__)
struct Buffer
{
    const std::atomic_bool& cancelled;
    std::array<char, kLimit> bytes{};
    std::size_t used{};
};

int checkCancellation(void* context, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    return static_cast<Buffer*>(context)->cancelled ? 1 : 0;
}

std::size_t receive(char* data, std::size_t size, std::size_t count, void* context)
{
    auto& buffer = *static_cast<Buffer*>(context);
    if (!size || count > (buffer.bytes.size() - buffer.used) / size || buffer.cancelled)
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

UpdateResponse fetchUpdate(const std::atomic_bool& cancelled)
{
    if (cancelled)
    {
        return {};
    }
#if defined(_WIN32)
    const auto deadline = Clock::now() + std::chrono::seconds(10);
    Handle session{WinHttpOpen(L"MilkTower",
                               WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                               WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS,
                               0),
                   WinHttpCloseHandle};
    if (!session || !WinHttpSetTimeouts(session.get(), 1500, 3000, 1500, 3000))
    {
        return {};
    }
    Handle connection{
        WinHttpConnect(session.get(), L"nilesthump.github.io", INTERNET_DEFAULT_HTTPS_PORT, 0),
        WinHttpCloseHandle};
    if (!connection || cancelled)
    {
        return {};
    }
    Handle request{WinHttpOpenRequest(connection.get(),
                                      L"GET",
                                      L"/MilkTower/version.json",
                                      nullptr,
                                      WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES,
                                      WINHTTP_FLAG_SECURE),
                   WinHttpCloseHandle};
    DWORD disabled =
        WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION | WINHTTP_DISABLE_COOKIES;
    constexpr wchar_t kHeaders[] = L"Accept: application/json\r\nCache-Control: no-cache\r\n";
    if (!request ||
        !WinHttpSetOption(request.get(),
                          WINHTTP_OPTION_DISABLE_FEATURE,
                          &disabled,
                          sizeof(disabled)) ||
        !WinHttpSendRequest(request.get(),
                            kHeaders,
                            static_cast<DWORD>(std::size(kHeaders) - 1),
                            WINHTTP_NO_REQUEST_DATA,
                            0,
                            0,
                            0) ||
        cancelled || !WinHttpReceiveResponse(request.get(), nullptr))
    {
        return {};
    }
    return readManifest(request.get(), cancelled, deadline);
#elif defined(__ANDROID__)
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    const auto response =
        ax::JniHelper::callStaticStringMethod("io.github.nilesthump.milktower.TowerActivity",
                                              "fetchUpdate",
                                              kUrl,
                                              kLimit);
    if (cancelled || std::chrono::steady_clock::now() >= deadline)
    {
        return {};
    }
    // 前缀由 JNI 适配器依 HTTP 状态生成，正文中的数字不能改写状态。
    if (response.starts_with("200") && response.size() <= kLimit + 3)
    {
        return {200, response.substr(3)};
    }
    return {response == "429" ? 429 : 0, {}};
#else
    // Axmol 自带的 Linux 静态 libcurl 未必设置了系统根证书路径。
    const char* ca = std::getenv("SSL_CERT_FILE");
    Buffer buffer{cancelled};
    char accept[] = "Accept: application/json";
    char cache[] = "Cache-Control: no-cache";
    curl_slist cacheHeader{cache, nullptr};
    curl_slist headers{accept, &cacheHeader};
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl{curl_easy_init(), curl_easy_cleanup};
    auto* handle = curl.get();
    if (!handle || curl_easy_setopt(handle, CURLOPT_URL, kUrl.data()) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_HTTPHEADER, &headers) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 0L) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_FAILONERROR, 1L) != CURLE_OK ||
        curl_easy_setopt(handle,
                         CURLOPT_CAINFO,
                         ca && *ca ? ca : "/etc/ssl/certs/ca-certificates.crt") != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT_MS, 3000L) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_TIMEOUT_MS, 10000L) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_NOPROGRESS, 0L) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_XFERINFOFUNCTION, checkCancellation) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_XFERINFODATA, &buffer) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, receive) != CURLE_OK ||
        curl_easy_setopt(handle, CURLOPT_WRITEDATA, &buffer) != CURLE_OK)
    {
        return {};
    }
    const auto result = curl_easy_perform(handle);
    long status = 0;
    if (cancelled || curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status) != CURLE_OK)
    {
        return {};
    }
    if (result != CURLE_OK || status != 200)
    {
        return {status == 429 ? 429 : 0, {}};
    }
    return {200, {buffer.bytes.data(), buffer.used}};
#endif
}
} // namespace milk::game
