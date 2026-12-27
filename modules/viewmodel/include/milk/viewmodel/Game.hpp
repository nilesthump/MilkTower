#pragma once

#include "milk/application/Run.hpp"
#include "milk/core/BattleTypes.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace milk::viewmodel
{
using Names = std::map<battle::DefinitionId, std::string>;

// 仅决定本局展示的角色。与战斗中的 CharacterId、牌组和随机流无关。
struct Hero
{
    const char* sprite;
    const char* name;
};

inline constexpr std::array kHeroes{Hero{"frog", "奶蛙"},
                                    Hero{"egg", "奶蛋"},
                                    Hero{"mouse", "奶鼠"},
                                    Hero{"chicken", "奶鸡"},
                                    Hero{"dog", "奶狗"}};

struct Rect
{
    int x, y, w, h;
    bool contains(int px, int py) const;
};

enum class Kind
{
    Box,
    Text,
    Sprite
};

/// 逻辑坐标以左上角为原点。贴图、文字与命中区使用同一套布局。
struct Item
{
    Kind kind;
    Rect rect;
    std::uint32_t rgb;
    int size = 0;
    std::string value{};
    int opacity = 255;
};

enum class Action
{
    ChooseHero,
    Route,
    Select,
    Target,
    Use,
    Cancel,
    End,
    Undo,
    Confirm,
    Take,
    Skip,
    Deck,
    Draw,
    Discard,
    Exhaust,
    Previous,
    Next,
    Restart,
    NewRun,
    Inspect,
    Close
};

struct Button
{
    Rect rect;
    Action action;
    std::uint32_t id = 0;
    float angle = 0;
    [[nodiscard]] bool contains(int x, int y) const;
};

// 牌面沿用 204 × 247 的局部坐标。槽位 0 在转盘顶点，正方向向右。
struct HandCard
{
    std::uint32_t id;
    float slot;
    bool raised;
    std::vector<Item> face;
};

[[nodiscard]] Button handPose(std::uint32_t id, float slot, float lift);

struct Screen
{
    std::vector<Item> items;
    std::vector<Button> buttons;
    std::vector<HandCard> hand;
};

/// 单机界面持有逻辑会话。仅在主线程调用，重绘不提交命令或变更随机数。
class Game
{
public:
    Game(application::RunSetup setup, Names names);
    [[nodiscard]] Screen screen() const;
    [[nodiscard]] const application::Run& run() const;
    void tap(int x, int y);
    bool rotateHand(int steps);
    void back();

private:
    static constexpr std::size_t kVisibleCards = 5;
    void handle(Button button);
    void submit(const battle::Command& command);
    void play(std::optional<battle::EnemyId> target);
    const battle::CardDefinition& card(battle::DefinitionId id) const;
    const battle::BattleCard* selected() const;
    std::vector<battle::BattleCard> pile() const;
    void drawMap(Screen& screen) const;
    void drawBattle(Screen& screen) const;
    void drawHand(Screen& screen, const std::vector<battle::BattleCard>& hand) const;
    void drawReward(Screen& screen) const;
    void drawOverlay(Screen& screen) const;
    void drawCard(Screen& screen, battle::DefinitionId id, int x, int y, bool active = false) const;

    application::RunSetup mSetup;
    Names mNames;
    application::Run mRun;
    std::size_t mHeroIndex = 0;
    std::optional<battle::CardId> mSelected;
    std::optional<Action> mOverlay;
    std::size_t mPage = 0;
    std::size_t mHandStart = 0;
    std::string mMessage;
};
} // namespace milk::viewmodel
