#pragma once

#include "milk/viewmodel/Game.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace milk::presentation
{
enum class Scope
{
    Process,
    Run,
    Chapter,
    Encounter,
    Effect
};

struct Picture
{
    std::string file;
    Scope scope;
    std::optional<viewmodel::Rect> region;
    bool flip = false;
    /// 从原图顶部量取的接触点，含透明边距。随原始素材等比缩放。
    float contactY = 1;
};

struct Layout
{
    int inset;
    int dialogInset;
    float snapTolerance;
    float swipe;
    std::size_t budget;
};

struct Timing
{
    float windup;
    float flight;
    float cast;
    float chainGap;
    float chainWindup;
    float chainFlight;
    float recovery;
    float fall;
    float fast;
};

enum class Interaction
{
    Ignore,
    Inspect,
    Speed,
    Skip
};

struct Control
{
    Interaction action;
    viewmodel::Rect rect;
    std::string label;
};

/// 局部替换仅按稳定显示键解析。内容包不具备声明命令、伤害或命中集合的能力。
struct ClientPlan
{
    Layout layout{};
    Timing timing{};
    std::string version;
    std::string font;
    std::map<std::string, Picture> pictures;
    std::map<std::string, std::string> captions;
    std::map<std::string, std::string> audio;
    std::vector<Control> toolbar;
    [[nodiscard]] std::string translate(const std::string& value) const;
};

/// 解析一份本地外观包，失败返回诊断，调用方不得安装半份配置。
[[nodiscard]] std::variant<ClientPlan, std::string> parseClientPlan(std::string_view json,
                                                                    std::string_view platform);

[[nodiscard]] std::string themeFor(viewmodel::Ambience mood);
[[nodiscard]] std::string impactCue(const viewmodel::Beat& beat);

struct Point
{
    float x;
    float y;
};

enum class HandGesture
{
    Pending,
    Slide,
    Play,
    Cancel
};

/// 手势首个越阈方向决定用途。斜向上一旦进入出牌，不再触发横滑和点按。
[[nodiscard]] HandGesture classifyHand(Point delta, float threshold, bool onCard, bool canSlide);

/// 输入和输出均以左上角为原点。显示使用正向变换，命中使用严格匹配的逆变换。
struct Transform
{
    float x;
    float y;
    float scale;
    [[nodiscard]] Point project(Point local) const;
    [[nodiscard]] Point unproject(Point display) const;
};

struct Viewport
{
    Transform world;
    Transform page;
    Transform overlay;
};

inline constexpr viewmodel::Rect kPlayArea{432, 100, 796, 262};

/// 以战场坐标检测松手位置。空值表示取消，0 表示无需指定敌人的出牌。
[[nodiscard]] std::optional<std::uint32_t> dropTarget(const Viewport& viewport,
                                                      const viewmodel::Screen& screen,
                                                      std::uint32_t instance,
                                                      Point display);

/// 安全区以 1280 × 720 设计坐标表示，pixelScale 是设计坐标到物理像素的比例。
[[nodiscard]] Viewport fitViewport(const Layout& layout, viewmodel::Rect safe, float pixelScale);
/// 战位和页面独立缩放。拒绝缩放后的空隙，避免把空白转为攻击目标。
[[nodiscard]] std::optional<Point>
mapTap(const Viewport& viewport, const viewmodel::Screen& screen, Point display);
[[nodiscard]] Interaction
playbackInput(const ClientPlan& plan, const viewmodel::Screen& current, int x, int y);

/// 非战斗页面与队尾目标不一致或待播批次过多时，丢弃过期演出。
[[nodiscard]] bool discardPlayback(std::size_t pending,
                                   viewmodel::Ambience destination,
                                   const viewmodel::Screen& latest);

/// 每个节点是一整批并击。后继依赖前一批的命中或收尾，永远不重算伤害。
struct Stage
{
    std::optional<std::size_t> after;
    float start;
    float launch;
    float hit;
    float finish;
    int strike;
};

[[nodiscard]] std::vector<Stage> sequence(const std::vector<viewmodel::Beat>& beats,
                                          const Timing& timing);

/// 主线程维护的资源账本。异步任务仅凭文件键回填，不保留页面或节点。
class Residency
{
public:
    using Files = std::set<std::string>;
    /// 用本次引用替换指定作用域的旧引用，只返回需要新发起的加载。
    [[nodiscard]] Files replace(Scope scope, const Files& files);
    void complete(const std::string& file, std::size_t decodedBytes);
    [[nodiscard]] bool settled() const;
    [[nodiscard]] bool available(const std::string& file) const;
    /// 仅返回可由主线程释放的无引用纹理，仍在显示的纹理可以暂时超出预算。
    [[nodiscard]] std::vector<std::string> trim(std::size_t budget, const Files& pinned = {});

private:
    struct Entry
    {
        std::set<Scope> owners;
        std::optional<std::size_t> bytes;
        std::uint64_t used = 0;
    };
    std::map<std::string, Entry> mEntries;
    std::uint64_t mClock = 0;
};
} // namespace milk::presentation
