#pragma once

#include "milk/application/Room.hpp"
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

enum class ActorPart
{
    Untagged,
    Body,
    Shadow,
    HealthText,
    HealthBar,
    Hud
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
    // 战斗精灵与其附属节点共用战位。主角为 0，敌人从 1 开始，死亡不重排。
    int actor = -1;
    ActorPart part = ActorPart::Untagged;
};

/// 命中或复活后的显示生命值直接随事件传递，表现层不再计算防御或抵挡。
struct Impact
{
    int target;
    int loss;
    bool shield;
    bool died;
    bool revived;
    int hp;
    int maxHp;
};

/// 同一拍的目标同时受击。无命中的功能牌单独播放一次施法。
struct Beat
{
    int source;
    std::vector<Impact> impacts;
    int heal = 0;
    int shields = 0;
};

enum class Action
{
    Lan,
    Leave,
    Pass,
    Host,
    Search,
    Join,
    Ready,
    Begin,
    Keypad,
    Erase,
    RoomBack,
    Connect,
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
    Game(application::RunSetup setup, Names names, ports::Channel channel = {});
    // 每帧轮询，播放或拖动期间只推进网络收发，延后交付下一条提交。
    bool tick(bool canDeliver, Screen& before);
    [[nodiscard]] const application::Room& room() const;
    [[nodiscard]] Screen screen() const;
    /// 提交前获取无交互的战场快照。离开战斗后返回空画面。
    [[nodiscard]] Screen battleFrame() const;
    /// 移交最近一次提交的播放序列，重复读取返回空，不改变规则状态。
    [[nodiscard]] std::vector<Beat> takePlayback();
    [[nodiscard]] const application::Run& run() const;
    void tap(int x, int y);
    bool rotateHand(int steps);
    void back();

private:
    static constexpr std::size_t kVisibleCards = 5;
    void handle(Button button);
    bool submit(const battle::Command& command, std::size_t seat = 0);
    bool apply(std::size_t seat, ports::Intent action);
    bool online() const;
    bool inLobby() const;
    const application::RunState& localState() const;
    const battle::Character& localHero() const;
    void drawLan(Screen& s) const;
    void lobbyButton(Button button);
    void syncRoom();
    void resetSolo();
    void play(std::optional<battle::EnemyId> target);
    const battle::CardDefinition& card(battle::DefinitionId id) const;
    const battle::BattleCard* selected() const;
    std::vector<battle::BattleCard> pile() const;
    Screen buildScreen(bool playback) const;
    void drawMap(Screen& screen) const;
    void drawBattle(Screen& screen, bool playback) const;
    void drawHand(Screen& screen, const std::vector<battle::BattleCard>& hand, bool playback) const;
    void drawReward(Screen& screen) const;
    void drawOverlay(Screen& screen) const;
    void drawCard(Screen& screen, battle::DefinitionId id, int x, int y, bool active = false) const;

    application::RunSetup mSetup;
    Names mNames;
    application::Run mRun;
    application::Room mRoom;
    std::size_t mSeat = 0;
    std::array<std::size_t, 2> mAvatars{};
    bool mWaiting = false;
    bool mConfirmed = false;
    bool mPeerConfirmed = false;
    std::string mNotice;
    std::string mAddress;
    std::string mLobbyError;
    std::size_t mHeroIndex = 0;
    std::optional<battle::CardId> mSelected;
    std::optional<Action> mOverlay;
    std::size_t mPage = 0;
    std::size_t mHandStart = 0;
    std::string mMessage;
    std::vector<Beat> mPlayback;
};
} // namespace milk::viewmodel
