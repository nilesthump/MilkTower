#pragma once

#include "milk/viewmodel/Game.hpp"

#include <cstdint>
#include <functional>
#include <future>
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

struct UpdateSource
{
    ClientBuild local;
    // 后台读取固定站点。仅捕获自有值，不访问场景或会话。
    std::function<std::string()> fetch;
};

enum class UpdateState
{
    Checking,
    Current,
    Available,
    Failed
};

struct UpdateResult
{
    UpdateState state = UpdateState::Failed;
    ClientBuild remote;
};

/// 只读取版本信息。缺字段、非法编号均不可提示下载。同版本同构建视为相同。
[[nodiscard]] UpdateResult compareUpdate(const ClientBuild& local, std::string_view manifest);

enum class UpdateAction
{
    Pass,
    Consumed,
    Download
};

/// 主线程持有，后台只返回检查结果。弹窗仅由玩家手动打开。
class UpdatePanel
{
public:
    explicit UpdatePanel(UpdateSource source);
    [[nodiscard]] bool poll();
    [[nodiscard]] bool close();
    [[nodiscard]] UpdateAction tap(int x, int y);
    void draw(std::vector<viewmodel::Item>& items) const;
    void downloadFailed();

private:
    void check();

    UpdateSource mSource;
    UpdateResult mResult;
    std::future<UpdateResult> mRequest;
    bool mOpen = false;
    bool mLinkFailed = false;
};
} // namespace milk::presentation
