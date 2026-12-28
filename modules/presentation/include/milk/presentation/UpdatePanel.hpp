#pragma once

#include "milk/viewmodel/Game.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace milk::presentation
{
struct ClientBuild
{
    std::string version;
    std::uint32_t buildNumber{};
};

struct UpdateResponse
{
    int code = 0;
    std::string body;
};

struct UpdateSource
{
    ClientBuild local;
    bool android = false;
    // 后台读取固定站点。仅捕获自有值，不访问场景或会话。
    std::function<UpdateResponse(const std::atomic_bool&)> fetch;
};

enum class UpdateState
{
    Idle,
    Checking,
    Current,
    NewVersion,
    NewBuild,
    Unavailable,
    Invalid,
    Busy,
    Failed,
    OpenFailed
};

struct UpdateResult
{
    UpdateState state = UpdateState::Invalid;
    ClientBuild remote;
};

/// 读取官网 version.json，分别判断当前平台可用性和构建号。同版同号视为相同。
[[nodiscard]] UpdateResult
compareUpdate(const ClientBuild& local, bool android, std::string_view manifest);

enum class UpdateAction
{
    Pass,
    Consumed,
    Download
};

/// 主线程持有。仅点按检查时读取，离开设置后取消并丢弃之前的请求。
class UpdatePanel
{
public:
    explicit UpdatePanel(UpdateSource source);
    ~UpdatePanel();
    UpdatePanel(const UpdatePanel&) = delete;
    UpdatePanel& operator=(const UpdatePanel&) = delete;

    [[nodiscard]] bool poll();
    [[nodiscard]] bool dismiss();
    void leave();
    [[nodiscard]] UpdateAction tap(int x, int y);
    void draw(std::vector<viewmodel::Item>& items) const;
    [[nodiscard]] std::string releasePage() const;
    void opened(bool success);

private:
    void check();
    [[nodiscard]] bool found() const;

    UpdateSource mSource;
    UpdateResult mResult{UpdateState::Idle, {}};
    std::future<UpdateResult> mRequest;
    std::chrono::steady_clock::time_point mDeadline{};
    std::shared_ptr<std::atomic_bool> mCancelled;
};
} // namespace milk::presentation
