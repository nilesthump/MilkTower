#pragma once

#include "milk/application/Progress.hpp"
#include "milk/application/Room.hpp"
#include "milk/application/Run.hpp"
#include "milk/core/BattleTypes.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace milk::viewmodel
{
using Names = std::map<battle::DefinitionId, std::string>;

// 角色表位置选择外观及起始牌组。战位身份与随机流独立。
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
    // 身体矩形底边指向接触点。飞行高度独立于地面投影和战位纵深。
    int hover = 0;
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
    Inventory,
    Treasures,
    RemoveCard,
    Equip,
    DiscardGear,
    ConfirmRemoval,
    GearShop,
    BuyGear,
    SelectItem,
    SelectOwner,
    Solo,
    DraftNext,
    DraftSeat,
    Invite,
    Exit,
    SaveAndExit,
    Refresh,
    Reconnect,
    Wallet,
    GiveGold,
    Deposit,
    Withdraw,
    Control,
    TeamSize,
    SwitchSeat,
    Choose,
    ConfirmOption,
    UndoOption,
    EndAll,
    TakeOver,
    Rehost,
    Assign,
    Resume,
    RetrySave,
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
    Close,
    InspectPile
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
    bool needsTarget = false;
    bool affordable = false;
};

[[nodiscard]] Button handPose(std::uint32_t id, float slot, float lift);

enum class Ambience
{
    Map,
    Battle,
    Boss,
    Reward,
    Victory,
    Defeat
};

struct Screen
{
    std::vector<Item> items;
    std::vector<Button> buttons;
    std::vector<HandCard> hand;
    // 仅供拖动预览。未选牌时不能经由常规点选触发。
    std::vector<Button> dropTargets{};
    std::size_t overlayStart = SIZE_MAX;
    bool battle = false;
    std::shared_ptr<const application::Portraits> portraits{};
    Ambience ambience = Ambience::Map;
    bool online = false;
    bool settingsPanel = false;
    bool exitRequested = false;
};

/// 逻辑线程独占会话。重绘仅发布投影，不提交命令或变更随机数。
class Game
{
public:
    Game(application::RunSetup setup, Names names, ports::Channel channel = {});
    using Load =
        std::function<std::optional<std::pair<application::RunSetup, Names>>(std::string_view)>;
    void attach(std::unique_ptr<ports::IStore> store, std::string data, Load loader);
    void suspend();
    void art(application::Portraits data, application::Room::SaveArt save);
    void setClock(application::Room::Clock clock);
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
    /// 逻辑线程复核当前可操作手牌与目标。无目标牌用 0，不模拟两次点按。
    void drop(std::uint32_t instance, std::uint32_t target);
    void back();

private:
    static constexpr std::size_t kVisibleCards = 5;
    application::Progress mProgress;
    Load mLoader;
    std::string mStartingPackage;
    void resume();
    void actionAt(int x, int y);
    bool step(bool canDeliver, Screen& before);
    void connectCatalog();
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
    [[nodiscard]] ports::Intent intentFor(Button button) const;
    void dispatch(ports::Intent action);
    void navigate(Button button);
    bool applyBattle(std::size_t seat, ports::Intent action);
    bool applyAndPublish(std::size_t seat, ports::Intent intent);
    const battle::CardDefinition& card(battle::DefinitionId id) const;
    const battle::BattleCard* selected() const;
    std::vector<battle::BattleCard> pile() const;
    Screen buildScreen(bool playback) const;
    enum class Page
    {
        Playing,
        Main,
        SoloCount,
        HostCount,
        SoloHeroes,
        Members,
        LanHeroes
    };
    Page mPageState = Page::Playing;
    bool mExit = false;
    std::size_t mDraftSeat = 0;
    application::PartyDraft mLocalDraft;
    void drawPreparation(Screen& screen) const;
    bool prepareButton(Button button);
    void drawEquipment(Screen& screen) const;
    std::size_t mInventorySeat = 0;
    std::uint32_t mItem = 0;
    void drawWallet(Screen& screen) const;
    void drawOptions(Screen& screen) const;
    void drawSeats(Screen& screen) const;
    void startParty(bool lan);
    void focusSeat(std::size_t seat);
    bool updateGrace(Screen& before);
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
    std::vector<std::size_t> mAvatars{0};
    std::size_t mPartySize = 1;
    std::uint64_t mGraceWindow = 0;
    std::chrono::steady_clock::time_point mDeadline{};
    bool mContinuing = false;
    bool mWaiting = false;
    bool mConfirmed = false;
    bool mPeerConfirmed = false;
    std::string mNotice;
    std::string mAddress;
    std::string mLobbyError;
    std::size_t mHeroIndex = 0;
    std::optional<battle::CardId> mSelected;
    // 导航只保存视图状态。关闭子弹窗恢复上层页码，切换会话时 reset 整个栈。
    struct Overlay
    {
        Action action;
        std::size_t page = 0;
        battle::DefinitionId definition{};
    };
    class OverlayStack
    {
    public:
        void push(Action action, battle::DefinitionId definition = {});
        void pop();
        void reset();
        [[nodiscard]] explicit operator bool() const;
        [[nodiscard]] bool operator==(Action action) const;
        [[nodiscard]] const Overlay& top() const;
        void turnPage(bool next);

    private:
        std::vector<Overlay> mLayers;
    };
    struct HandFocus
    {
        std::size_t floor = 0;
        std::uint64_t window = 0;
        std::uint64_t ownerVersion = 0;
        std::optional<battle::CardId> selected;
        std::size_t start = 0;
    };
    void switchSeat(std::size_t seat);
    bool canRehost() const;
    void drawPile(Screen& screen) const;
    void inspectCard(Screen& screen, battle::DefinitionId id) const;
    std::array<HandFocus, kHeroes.size()> mHands{};
    OverlayStack mOverlay;
    std::size_t mPage = 0;
    std::size_t mHandStart = 0;
    std::string mMessage;
    std::vector<Beat> mPlayback;
};
} // namespace milk::viewmodel
