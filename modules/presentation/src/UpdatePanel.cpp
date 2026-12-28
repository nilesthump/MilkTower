#include "milk/presentation/UpdatePanel.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <charconv>
#include <chrono>
#include <exception>
#include <optional>
#include <set>
#include <thread>
#include <utility>

namespace milk::presentation
{
namespace
{
using viewmodel::Kind;
using viewmodel::Rect;
using Version = std::array<std::uint32_t, 3>;
constexpr Rect kCheck{701, 212, 219, 66};
constexpr Rect kLater{346, 410, 260, 63};
constexpr Rect kDownload{674, 410, 260, 63};
constexpr auto kMint = 0x89f1c7u;
constexpr auto kGold = 0xffd079u;
constexpr auto kWhite = 0xfff2d0u;

std::optional<Version> parseVersion(std::string_view value)
{
    if (!value.starts_with('v') || value.size() < 10 || value.size() > 14 || value[5] != '.' ||
        value[8] != '.' || (value.size() > 10 && value[9] == '0'))
    {
        return {};
    }
    Version result{};
    const std::array parts{value.substr(1, 4), value.substr(6, 2), value.substr(9)};
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const auto part = parts[i];
        const auto* end = part.data() + part.size();
        const auto parsed = std::from_chars(part.data(), end, result[i]);
        if (parsed.ec != std::errc{} || parsed.ptr != end)
        {
            return {};
        }
    }
    if (result[0] < 1000 || result[1] < 1 || result[1] > 12 || result[2] > 65535)
    {
        return {};
    }
    return result;
}

nlohmann::json readManifest(std::string_view text)
{
    // JSON 默认会覆盖重复键。拒绝歧义字段，避免两端读出不同的构建。
    using Json = nlohmann::json;
    using Event = Json::parse_event_t;
    bool invalid = false;
    std::vector<std::set<std::string>> names;
    auto inspect = [&](int depth, Event event, Json& value)
    {
        invalid = invalid || depth > 64;
        if (event == Event::object_start)
        {
            names.emplace_back();
        }
        else if (event == Event::object_end)
        {
            names.pop_back();
        }
        else if (event == Event::key && !names.back().insert(value.get<std::string>()).second)
        {
            invalid = true;
        }
        return true;
    };
    auto result = Json::parse(text, inspect, false);
    return invalid ? Json{} : result;
}

UpdateResult request(const UpdateSource& source, const std::atomic_bool& cancelled)
{
    if (cancelled.load())
    {
        return {UpdateState::Failed, {}};
    }
    const auto response = source.fetch(cancelled);
    if (response.code != 200)
    {
        return {response.code == 429 ? UpdateState::Busy : UpdateState::Failed, {}};
    }
    return compareUpdate(source.local, source.android, response.body);
}

const char* status(UpdateState state)
{
    switch (state)
    {
        case UpdateState::Current:
            return "已是最新版本";
        case UpdateState::Unavailable:
            return "此版本暂无适用于当前平台的安装包。";
        case UpdateState::Invalid:
            return "无法读取版本信息，请稍后重试。";
        case UpdateState::Busy:
            return "请求过于频繁，请稍后再试。";
        case UpdateState::Failed:
            return "检查失败，请检查网络后重试。";
        case UpdateState::OpenFailed:
            return "无法打开浏览器，请从游戏官网下载。";
        case UpdateState::Idle:
            return "仅在点击检查时读取官网版本信息";
        default:
            return "";
    }
}
} // namespace

UpdateResult compareUpdate(const ClientBuild& local, bool android, std::string_view manifest)
{
    const auto here = parseVersion(local.version);
    if (!here || manifest.empty() || manifest.size() > 4096)
    {
        return {};
    }
    const auto data = readManifest(manifest);
    if (!data.contains("version") || !data.at("version").is_string() || !data.contains("builds") ||
        !data.at("builds").is_object() || data.at("builds").empty())
    {
        return {};
    }
    const auto tag = data.at("version").get<std::string>();
    const auto there = parseVersion(tag);
    if (!there)
    {
        return {};
    }
    const auto& builds = data.at("builds");
    for (const auto& value : builds)
    {
        if (!value.is_number_unsigned() || value == 0 || value.get<std::uint64_t>() > 2147483647u)
        {
            return {};
        }
    }
    const char* platform = android ? "android" : "windows";
    if (!builds.contains(platform))
    {
        return {UpdateState::Unavailable, {}};
    }
    ClientBuild remote{tag, builds.at(platform).get<std::uint32_t>()};
    const bool rebuilt = *there == *here && remote.buildNumber > local.buildNumber;
    return {*there > *here ? UpdateState::NewVersion
            : rebuilt      ? UpdateState::NewBuild
                           : UpdateState::Current,
            std::move(remote)};
}

UpdatePanel::UpdatePanel(UpdateSource source)
    : mSource(std::move(source))
{
}

UpdatePanel::~UpdatePanel()
{
    leave();
}

void UpdatePanel::leave()
{
    if (mCancelled)
    {
        mCancelled->store(true);
        mCancelled.reset();
    }
    mRequest = {};
    mResult = {UpdateState::Idle, {}};
}

void UpdatePanel::check()
{
    if (mRequest.valid())
    {
        return;
    }
    // 请求独立持有输入和结果。退出设置时只发取消信号，无须阻塞渲染线程。
    try
    {
        mDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        mCancelled = std::make_shared<std::atomic_bool>(false);
        std::packaged_task<UpdateResult()> task(
            [source = mSource, cancelled = mCancelled]
            {
                return request(source, *cancelled);
            });
        mRequest = task.get_future();
        std::thread(std::move(task)).detach();
        mResult = {UpdateState::Checking, {}};
    }
    catch (const std::exception&)
    {
        mRequest = {};
        mResult = {UpdateState::Failed, {}};
    }
}

bool UpdatePanel::poll()
{
    if (mRequest.valid() && std::chrono::steady_clock::now() >= mDeadline)
    {
        leave();
        mResult = {UpdateState::Failed, {}};
        return true;
    }
    if (!mRequest.valid() ||
        mRequest.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
    {
        return false;
    }
    try
    {
        mResult = mRequest.get();
    }
    catch (const std::exception&)
    {
        mResult = {UpdateState::Failed, {}};
    }
    mCancelled.reset();
    return true;
}

bool UpdatePanel::found() const
{
    return mResult.state == UpdateState::NewVersion || mResult.state == UpdateState::NewBuild;
}

bool UpdatePanel::dismiss()
{
    if (!found())
    {
        return false;
    }
    leave();
    return true;
}

UpdateAction UpdatePanel::tap(int x, int y)
{
    if (found())
    {
        if (kDownload.contains(x, y))
        {
            return UpdateAction::Download;
        }
        if (kLater.contains(x, y))
        {
            leave();
        }
        return UpdateAction::Consumed;
    }
    if (!mSource.fetch || !kCheck.contains(x, y))
    {
        return UpdateAction::Pass;
    }
    check();
    return UpdateAction::Consumed;
}

std::string UpdatePanel::releasePage() const
{
    return found()
               ? "https://github.com/nilesthump/MilkTower/releases/tag/" + mResult.remote.version
               : "";
}

void UpdatePanel::opened(bool success)
{
    mResult = {success ? UpdateState::Idle : UpdateState::OpenFailed, {}};
}

void UpdatePanel::draw(std::vector<viewmodel::Item>& items) const
{
    if (!mSource.fetch)
    {
        return;
    }
    const auto button = [&](Rect rect, std::string title, std::uint32_t tint)
    {
        items.push_back({Kind::Box, rect, tint});
        items.push_back({Kind::Box, {rect.x + 2, rect.y + 2, rect.w - 4, rect.h - 4}, 0x242346});
        items.push_back({Kind::Text, rect, tint, 23, std::move(title)});
    };
    const auto& local = mSource.local;
    const auto state = mResult.state;
    const bool waiting = state == UpdateState::Checking;
    items.push_back(
        {Kind::Text,
         {320, 204, 376, 38},
         kWhite,
         21,
         "当前版本  " + local.version + "  ·  构建 " + std::to_string(local.buildNumber)});
    const auto tint = state == UpdateState::Current ? kMint
                      : state == UpdateState::Idle  ? 0xc7bfefu
                                                    : kGold;
    items.push_back({Kind::Text, {273, 245, 428, 38}, tint, 19, status(state)});
    button(kCheck, waiting ? "正在检查…" : "检查更新", waiting ? 0x9895b5u : kMint);
    if (!found())
    {
        return;
    }
    items.push_back({Kind::Box, {0, 0, 1280, 720}, 0x08071c, 0, {}, 190});
    items.push_back({Kind::Box, {239, 181, 802, 357}, 0x7977a9});
    items.push_back({Kind::Box, {242, 184, 796, 351}, 0x16152e});
    const auto& remote = mResult.remote;
    const auto title =
        state == UpdateState::NewVersion
            ? "发现新版本 " + remote.version
            : remote.version + " 有新的安装包（构建 " + std::to_string(remote.buildNumber) + "）";
    items.push_back({Kind::Text, {260, 237, 760, 60}, kGold, 32, title});
    items.push_back({Kind::Text, {260, 312, 760, 44}, kWhite, 25, "是否前往 GitHub 下载？"});
    button(kLater, "稍后再说", kWhite);
    button(kDownload, "前往下载", kMint);
}
} // namespace milk::presentation
