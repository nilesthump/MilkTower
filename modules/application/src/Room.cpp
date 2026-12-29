#include "milk/application/Room.hpp"

#include "milk/ports/Fields.hpp"
#include <algorithm>
#include <random>
#include <utility>

namespace milk::application
{
namespace
{
using ports::Choice;
using ports::Intent;
using ports::LinkState;
using ports::Message;
using ports::Packet;

std::uint64_t window(const Run& run)
{
    // 同一轮内的独立选择可以交错到达。全局版本不能充当这两个动作的前置条件。
    const auto& state = run.state();
    std::uint64_t value = run.completed() * 16 + static_cast<unsigned>(state.phase);
    if (state.phase == RunPhase::Shop || state.phase == RunPhase::Story)
    {
        const auto* node = run.findNode(state.path.back());
        value = value * 1099511628211ULL +
                (state.phase == RunPhase::Shop ? node->refreshCount : node->storyStep);
    }
    if (state.phase == RunPhase::Battle)
    {
        value = value * 1099511628211ULL + run.battleState()->window;
    }
    return value;
}

bool allowed(const Run& run, std::size_t seat, Intent action)
{
    switch (action.choice)
    {
        case Choice::Route:
            return !action.target && run.state().phase == RunPhase::Map;
        case Choice::Refresh:
            return run.state().phase == RunPhase::Shop;
        case Choice::Choose:
        case Choice::ConfirmOption:
        case Choice::UndoOption:
            return run.state().phase == RunPhase::Story || run.state().phase == RunPhase::Shop;
        case Choice::BuyGear:
            return run.economy().enabled && !action.target && action.object &&
                   run.state().phase == RunPhase::Shop;
        case Choice::Equip:
        case Choice::DiscardGear:
        case Choice::RemoveCard:
            return run.economy().enabled && !action.target && run.state().phase == RunPhase::Map &&
                   (action.choice == Choice::Equip || action.object);
        case Choice::GiveGold:
        case Choice::Deposit:
        case Choice::Withdraw:
            return run.state().phase == RunPhase::Map && action.object && action.object <= 1000000;
        case Choice::Assign:
            return seat == 0;
        case Choice::Timeout:
            return !seat && run.state().phase == RunPhase::Battle &&
                   run.battleState()->phase == battle::Phase::Grace;
        case Choice::EndAll:
            return run.state().phase == RunPhase::Battle &&
                   run.battleState()->phase == battle::Phase::Choosing;
        case Choice::Take:
        case Choice::Skip:
            return !action.target && run.state().phase == RunPhase::Reward &&
                   (action.choice == Choice::Take || !action.object);
        case Choice::Play:
            return run.state().phase == RunPhase::Battle && action.object;
        case Choice::Confirm:
            return run.state().phase == RunPhase::Battle &&
                   run.battleState()->phase == battle::Phase::Grace && !action.object &&
                   !action.target;
        case Choice::Pass:
        case Choice::End:
        case Choice::Undo:
            return run.state().phase == RunPhase::Battle && !action.object && !action.target;
        case Choice::Empty:
            return false;
    }
    return false;
}
} // namespace

Room::Room(ports::Channel channel)
    : mChannel(std::move(channel))
{
}

void Room::setClock(Clock clock)
{
    mClock = std::move(clock);
}
std::chrono::steady_clock::time_point Room::now() const
{
    return mClock();
}
void Room::leave()
{
    if (mChannel.link)
    {
        mChannel.link->close();
    }
    auto clock = std::move(mClock);
    auto art = std::move(mArt);
    auto save = std::move(mSaveArt);
    auto saved = std::move(mPackage);
    auto install = std::move(mInstall);
    *this = Room(std::move(mChannel));
    mClock = std::move(clock);
    mArt = std::move(art);
    mSaveArt = std::move(save);
    catalog(std::move(saved), std::move(install));
}

void Room::open()
{
    leave();
    mPhase = RoomPhase::Menu;
    if (!mChannel.link || !mChannel.encode || !mChannel.decode)
    {
        lose("当前客户端不支持联机");
    }
}

void Room::host(std::uint16_t port, std::uint64_t seed, std::uint32_t avatar, std::uint64_t rules)
{
    open();
    if (mPhase != RoomPhase::Menu)
    {
        return;
    }
    mHost.port = port;
    mSeed = seed ? seed : 1;
    // 重开同种子地图也会建立新分支，旧房间的命令和回执不得跨房间复用。
    std::random_device source;
    mSession.value = (static_cast<std::uint64_t>(source()) << 32) | source();
    if (!mSession.value)
    {
        mSession.value = 1;
    }
    mAvatars[0] = avatar;
    mRules = rules;
    mPhase = RoomPhase::Hosting;
    mChannel.link->host(port);
}

void Room::search(std::uint16_t port)
{
    open();
    if (mPhase == RoomPhase::Menu)
    {
        mPhase = RoomPhase::Search;
        mChannel.link->search(port);
    }
}

void Room::join(ports::Endpoint endpoint, std::uint32_t avatar, std::uint64_t rules)
{
    open();
    if (mPhase != RoomPhase::Menu)
    {
        return;
    }
    mPhase = RoomPhase::Connecting;
    mSeat = 1;
    mAvatars[1] = avatar;
    mRules = rules;
    mHost = endpoint;
    mChannel.link->join(std::move(endpoint));
}

void Room::lose(std::string reason)
{
    mCanResume =
        (mPhase == RoomPhase::Active || mPhase == RoomPhase::Recovering) && !mTicket.empty();
    mPhase = RoomPhase::Lost;
    mWaiting = false;
    mNotice = std::move(reason);
    if (mChannel.link)
    {
        mChannel.link->close();
    }
}

bool Room::send(Packet packet)
{
    const auto bytes = mChannel.encode(packet);
    constexpr std::size_t kChunk = 12000;
    if (bytes.size() <= kChunk && mChannel.link->send(bytes))
    {
        return true;
    }
    if (bytes.size() > kChunk && bytes.size() <= 512 * 1024)
    {
        for (std::size_t pos = 0; pos < bytes.size(); pos += kChunk)
        {
            Packet part{Message::Fragment};
            part.sequence = pos;
            part.revision = bytes.size();
            part.payload = bytes.substr(pos, kChunk);
            if (!mChannel.link->send(mChannel.encode(part)))
            {
                lose("发送队列已满");
                return false;
            }
        }
        return true;
    }
    lose("连接已断开");
    return false;
}

namespace
{
bool validDraft(const PartyDraft& d, const RunSetup& rules)
{
    const auto count = d.avatars.size();
    if (!rules.economy.enabled || count < std::max<std::size_t>(rules.mode.minCharacters, 2) ||
        count > std::min<std::size_t>(5, rules.mode.maxCharacters) || count != d.styles.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i)
    {
        if (d.avatars[i] >= rules.mode.avatarCount ||
            (!rules.mode.allowDuplicates && std::ranges::count(d.avatars, d.avatars[i]) > 1) ||
            !std::ranges::any_of(rules.loadouts,
                                 [&](const Loadout& kit)
                                 {
                                     return kit.avatar == d.avatars[i] && kit.id == d.styles[i];
                                 }))
        {
            return false;
        }
    }
    return true;
}
} // namespace
void Room::invite(std::size_t index)
{
    if (mPhase == RoomPhase::Hosting && index < mRooms.size())
    {
        mChannel.link->invite(mRooms[index]);
    }
}
void Room::prepare(PartyDraft draft)
{
    if (mPhase == RoomPhase::Hosting && !mSeat && !mHello)
    {
        mDraft = std::move(draft);
        mDraftRevision = 1;
    }
}
const PartyDraft& Room::draft() const
{
    return mDraft;
}
void Room::publishDraft()
{
    Packet p{Message::Draft, mSession.value, 0, mDraftRevision};
    p.payload = ports::pack(mDraft.avatars, mDraft.styles);
    mReady = false;
    send(std::move(p));
}
void Room::pick(std::size_t actor, std::size_t avatar, std::uint32_t style, const RunSetup& rules)
{
    if (mPhase != RoomPhase::Lobby || mDraft.continuing || actor >= mDraft.avatars.size() ||
        actor % 2 != mSeat)
    {
        return;
    }
    Packet p{Message::Draft, mSession.value, 0, mDraftRevision};
    p.actor = static_cast<unsigned>(actor);
    p.intent = {Choice::Empty, static_cast<unsigned>(avatar), style};
    if (mSeat)
    {
        mReady = false;
        send(std::move(p));
    }
    else
    {
        auto candidate = mDraft;
        candidate.avatars[actor] = avatar;
        candidate.styles[actor] = style;
        if (validDraft(candidate, rules))
        {
            mDraft = std::move(candidate);
            ++mDraftRevision;
            publishDraft();
        }
    }
}
void Room::updateDraft(Packet p, const RunSetup& rules)
{
    if (mSeat)
    {
        auto next = mDraft;
        if (p.revision < mDraftRevision || !ports::unpack(p.payload, next.avatars, next.styles) ||
            next.avatars.size() != mDraft.avatars.size() || !validDraft(next, rules))
        {
            lose("房间选角状态不一致");
            return;
        }
        mDraft = std::move(next);
        mDraftRevision = p.revision;
        mReady = false;
        return;
    }
    // 只接受客机名下战位的选择，房主用最新完整队列回应过期请求。
    const auto i = p.actor;
    if (!mDraft.continuing && i < mDraft.avatars.size() && i % 2 == 1 &&
        p.revision == mDraftRevision)
    {
        auto next = mDraft;
        next.avatars[i] = p.intent.object;
        next.styles[i] = p.intent.target;
        if (validDraft(next, rules))
        {
            mDraft = std::move(next);
            ++mDraftRevision;
        }
    }
    publishDraft();
}
void Room::ready()
{
    if (mPhase == RoomPhase::Lobby && mSeat == 1 && !mReady)
    {
        mReady = send({Message::Ready, mSession.value, 0, mDraftRevision});
    }
}

const BranchOrigin& Room::parent() const
{
    return mParent;
}
void Room::begin(const Run& run, BranchOrigin parent)
{
    if (mPhase == RoomPhase::Lobby && !mSeat && mReady)
    {
        mPhase = RoomPhase::Active;
        mParent = std::move(parent);
        baseline(run, Message::Start);
    }
}
void Room::catalog(std::string package, Install install)
{
    mPackage = std::move(package);
    mInstall = std::move(install);
}
void Room::acceptGuest(std::uint32_t avatar)
{
    mAvatars[1] = avatar;
    mPhase = RoomPhase::Lobby;
    Packet welcome{Message::Welcome,
                   mSession.value,
                   0,
                   0,
                   0,
                   mRules,
                   0,
                   {Choice::Empty, static_cast<unsigned>(mAvatars[0])}};
    // 重连凭据只存在当前会话内存中，重新建房后必须再次准备。
    std::random_device random;
    mTicket = ports::pack(random(), random(), random(), random());
    welcome.window = mSeed;
    welcome.revision = mDraftRevision;
    welcome.payload = mDraftRevision
                          ? ports::pack(mTicket, mDraft.avatars, mDraft.styles, mDraft.continuing)
                          : mTicket;
    welcome.flags = 1;
    send(std::move(welcome));
}
void Room::handshake(Packet p, const RunSetup& setup)
{
    const auto& mode = setup.mode;
    const auto kHeroes = mode.avatarCount;
    if ((p.kind == Message::Hello || p.kind == Message::Welcome) && p.flags != 1)
    {
        lose("核心规则版本不兼容");
        return;
    }
    if (mode.minParticipants > 2 || mode.maxParticipants < 2 || mode.maxCharacters < 2)
    {
        lose("当前模式不支持双人联机");
        return;
    }
    if (mPhase == RoomPhase::Hosting && p.kind == Message::Hello && p.intent.object < kHeroes &&
        !p.session)
    {
        if (!mDraftRevision && !mode.allowDuplicates && p.intent.object == mAvatars[0])
        {
            lose("当前模式不能重复选角");
            return;
        }
        if (!offerContent(p))
        {
            lose("规则、卡牌或必要图像不一致");
        }
        return;
    }
    if (mPhase == RoomPhase::Connecting && p.kind == Message::Rules && p.session)
    {
        if (!installContent(p))
        {
            lose("无法安装房主的内容包");
            return;
        }
        send({Message::Installed, p.session, 0, 0, 0, mRules});
        return;
    }
    if (mPhase == RoomPhase::Hosting && mInstalling && p.kind == Message::Installed &&
        p.session == mSession.value && p.checksum == mRules)
    {
        acceptGuest(static_cast<unsigned>(mAvatars[1]));
        return;
    }
    if (p.kind == Message::Welcome && p.checksum != mRules)
    {
        lose("规则或卡牌目录不一致");
        return;
    }
    if (mPhase == RoomPhase::Connecting && p.kind == Message::Welcome &&
        p.intent.object < kHeroes && p.session)
    {
        if (p.revision)
        {
            if (!ports::unpack(p.payload,
                               mTicket,
                               mDraft.avatars,
                               mDraft.styles,
                               mDraft.continuing) ||
                !validDraft(mDraft, setup))
            {
                lose("房间选角配置无效");
                return;
            }
            mDraftRevision = p.revision;
        }
        else
        {
            mTicket = p.payload;
        }
        if (mTicket.empty() || mTicket.size() > 64)
        {
            lose("无效的房间确认");
            return;
        }

        mSession.value = p.session;
        mSeed = p.window;
        mAvatars[0] = p.intent.object;
        mPhase = RoomPhase::Lobby;
        return;
    }
    if (mPhase == RoomPhase::Lobby && p.session == mSession.value)
    {
        if (p.kind == Message::Draft && mDraftRevision)
        {
            updateDraft(std::move(p), setup);
            return;
        }
        if (!mSeat && p.kind == Message::Ready)
        {
            mReady = p.revision == mDraftRevision;
            return;
        }
    }
    lose("房间握手失败");
}

bool Room::commit(std::size_t seat, Intent intent, const Apply& apply)
{
    if (intent.choice == Choice::Confirm)
    {
        if (mConfirmed[mRequester])
        {
            return false;
        }
        if (!mConfirmed[1 - mRequester])
        {
            mConfirmed[mRequester] = true;
            return true;
        }
    }
    if (!apply(seat, intent))
    {
        return false;
    }
    mConfirmed = {};
    return true;
}

std::uint64_t Room::checksum(const Run& run) const
{
    return (runChecksum(run) * 4) ^ (mConfirmed[0] ? 1ULL : 0ULL) ^ (mConfirmed[1] ? 2ULL : 0ULL);
}

bool Room::authorize(Packet request, const Run& run, const Apply& apply)
{
    const auto seat = request.seat;
    mRequester = seat;
    mEvents.clear();
    const auto phase = run.state().phase;
    const auto path = run.completed();
    const auto choice = request.intent.choice;
    const bool transfer = choice == Choice::BuyGear || choice == Choice::Equip ||
                          choice == Choice::DiscardGear || choice == Choice::RemoveCard ||
                          choice == Choice::GiveGold || choice == Choice::Deposit ||
                          choice == Choice::Withdraw;
    const bool resourceOk =
        (choice != Choice::Choose && choice != Choice::ConfirmOption &&
         choice != Choice::UndoOption && choice != Choice::Refresh && !transfer) ||
        request.resource == mResource.value;
    const bool accepted =
        !blocked() && request.window == window(run) && request.epoch == run.controlVersion() &&
        request.actor < run.seats() && run.controllers()[request.actor] == seat && resourceOk &&
        allowed(run, seat, request.intent) && commit(request.actor, request.intent, apply);
    if (!accepted && !seat)
    {
        mNotice = "当前操作不可用";
        return false;
    }
    request.kind = accepted ? Message::Commit : Message::Reject;
    request.revision = accepted ? ++mRevision.value : mRevision.value;
    request.checksum = checksum(run);
    if (accepted)
    {
        if (transfer)
        {
            ++mResource.value;
        }
        if ((phase == RunPhase::Shop || phase == RunPhase::Story) &&
            (run.conflict() || request.window != window(run)))
        {
            ++mResource.value;
        }
        const auto after = run.state().phase;
        if (!mPackage.empty() &&
            ((after == RunPhase::Map && (phase != after || path != run.completed())) ||
             after == RunPhase::Victory || after == RunPhase::Defeat))
        {
            mBarrier = mRevision;
        }
        auto current = RunArchive::capture(run);
        request.payload = ports::pack(RunArchive::encode(current, mBaseline), mEvents);
        mBaseline = std::move(current);
        request.flags =
            (mConfirmed[0] ? 1 : 0) | (mConfirmed[1] ? 2 : 0) | (mBarrier.value ? 4 : 0);
        request.resource = mResource.value;
    }
    if (seat)
    {
        mLastReply = request;
    }
    mNotice.clear();
    return send(request) && accepted;
}

bool Room::submit(Intent intent, const Run& run, const Apply& apply, std::size_t actor)
{
    if (mPhase != RoomPhase::Active || mWaiting || blocked() || !allowed(run, mSeat, intent))
    {
        return false;
    }
    Packet request{Message::Request,
                   mSession.value,
                   0,
                   mRevision.value,
                   window(run),
                   0,
                   static_cast<unsigned>(mSeat),
                   intent};
    request.actor = static_cast<std::uint32_t>(actor);
    request.epoch = run.controlVersion();
    request.resource = mResource.value;
    if (!mSeat)
    {
        return authorize(request, run, apply);
    }
    request.sequence = ++mSequence.value;
    mLastRequest = request;
    mNotice.clear();
    mWaiting = send(request);
    return mWaiting;
}

void Room::receive(Packet p, Run& run, const RunSetup& setup, const Apply& apply)
{
    if (mPhase == RoomPhase::Recovering)
    {
        if (p.session != mSession.value)
        {
            lose("请原队友重新加入");
            return;
        }
        if (!mSeat && p.kind == Message::Resync && p.checksum == mRules && p.payload == mTicket)
        {
            mPhase = RoomPhase::Active;
            mNotice.clear();
            baseline(run, Message::Baseline);
        }
        else if (mSeat && p.kind == Message::Baseline)
        {
            replicate(std::move(p), run, setup);
        }
        else
        {
            lose("无法核对原队友身份");
        }
        return;
    }
    if (mPhase == RoomPhase::Lobby && p.kind == Message::Start && p.session == mSession.value &&
        mSeat && mReady)
    {
        replicate(std::move(p), run, setup);
        return;
    }
    if (mPhase != RoomPhase::Active)
    {
        handshake(std::move(p), setup);
        return;
    }
    if (p.session != mSession.value)
    {
        lose("会话不一致");
        return;
    }
    if (!mSeat)
    {
        if (p.kind == Message::Resync)
        {
            baseline(run, Message::Baseline);
            return;
        }
        if (p.kind == Message::Stored && p.revision <= mRevision.value)
        {
            if (p.flags == 1 && p.revision == mBarrier.value)
            {
                mPeerStored.value = p.revision;
            }
            release();
            return;
        }
        if (p.kind != Message::Request || p.seat != 1 || !p.sequence ||
            p.revision > mRevision.value)
        {
            lose("无效的操作来源");
            return;
        }
        if (mLastRequest && *mLastRequest == p)
        {
            send(mLastReply);
            return;
        }
        if (p.sequence != mSequence.value + 1)
        {
            lose("操作序号不连续");
            return;
        }
        mLastRequest = p;
        mSequence.value = p.sequence;
        authorize(p, run, apply);
        return;
    }
    if (p.kind == Message::Release && p.revision == mBarrier.value)
    {
        mBarrier.value = 0;
        return;
    }
    replicate(std::move(p), run, setup);
}
bool Room::poll(bool canDeliver,
                Run& run,
                const RunSetup& setup,
                const Apply& apply,
                const std::function<void()>& before)
{
    if (mPhase == RoomPhase::Offline || mPhase == RoomPhase::Menu || mPhase == RoomPhase::Lost)
    {
        return false;
    }
    auto& link = *mChannel.link;
    link.poll();
    if (!canDeliver)
    {
        return false;
    }
    // 广播受限时保留手动直连入口。
    if (mPhase == RoomPhase::Hosting && link.state() == LinkState::Hosting &&
        mLocal != link.local())
    {
        mLocal = link.local();
        return true;
    }
    if (mPhase == RoomPhase::Search ||
        (mPhase == RoomPhase::Hosting && link.state() == LinkState::Hosting))
    {
        auto current = link.rooms();
        if (current == mRooms)
        {
            return false;
        }
        mRooms = std::move(current);
        return true;
    }
    if (mPhase == RoomPhase::Recovering && now() >= mWaitUntil)
    {
        lose("等待超时，可以继续等待或接管队伍");
        return true;
    }
    if (link.state() == LinkState::Closed || link.state() == LinkState::Failed)
    {
        lose(mPhase == RoomPhase::Hosting ? "端口不可用或对方已退出"
                                          : "连接中断，请检查网络或房间地址");
        return true;
    }
    if (mPhase == RoomPhase::Hosting && link.local() != mLocal)
    {
        mLocal = link.local();
        return true;
    }
    if (link.state() != LinkState::Connected)
    {
        return false;
    }
    if (mPhase == RoomPhase::Recovering && mSeat && !mHello)
    {
        mHello = true;
        Packet p{Message::Resync, mSession.value, mSequence.value, mRevision.value, 0, mRules};
        p.payload = mTicket;
        if (!send(std::move(p)))
        {
            return true;
        }
    }
    if (mPhase == RoomPhase::Connecting && !mHello)
    {
        mHello = true;
        Packet hello{Message::Hello,
                     0,
                     0,
                     0,
                     0,
                     mRules,
                     1,
                     {Choice::Empty, static_cast<unsigned>(mAvatars[1])}};
        hello.flags = 1;
        hello.resource = mArt ? mArt->missing() : 0;
        if (!send(std::move(hello)))
        {
            return true;
        }
    }
    if (auto bytes = link.receive())
    {
        auto packet = mChannel.decode(*bytes);
        if (!packet)
        {
            lose("联机版本不兼容");
            return true;
        }
        auto p = std::move(*packet);
        if (p.kind == Message::Fragment)
        {
            fragment(p);
            if (p.kind == Message::Fragment)
            {
                return mPhase == RoomPhase::Lost;
            }
        }
        else if (!mParts.empty())
        {
            lose("消息分片中断");
            return true;
        }
        if (mPhase == RoomPhase::Active)
        {
            before();
        }
        receive(std::move(p), run, setup, apply);
        return true;
    }
    return false;
}

bool Room::canReconnect() const
{
    return mPhase == RoomPhase::Lost && mCanResume;
}
void Room::stopWaiting()
{
    if (mPhase == RoomPhase::Recovering)
    {
        lose("已暂停，等待恢复");
    }
}
void Room::reconnect()
{
    if (!canReconnect())
    {
        return;
    }
    mWaitUntil = now() + std::chrono::seconds(30);
    mPhase = RoomPhase::Recovering;
    mParts.clear();
    mHello = false;
    mCorrecting = false;
    if (mSeat)
    {
        mChannel.link->join(mHost);
    }
    else
    {
        mChannel.link->host(mHost.port);
    }
}
RoomPhase Room::phase() const
{
    return mPhase;
}
std::size_t Room::seat() const
{
    return mSeat;
}
bool Room::waiting() const
{
    return mWaiting;
}
bool Room::readyToStart() const
{
    return mReady;
}
bool Room::confirmed(std::size_t seat) const
{
    return mConfirmed.at(seat);
}
const std::string& Room::notice() const
{
    return mNotice;
}
const std::vector<ports::Endpoint>& Room::rooms() const
{
    return mRooms;
}
ports::Endpoint Room::local() const
{
    return mChannel.link ? mChannel.link->local() : ports::Endpoint{};
}
SessionId Room::session() const
{
    return mSession;
}
std::uint64_t Room::seed() const
{
    return mSeed;
}
std::array<std::size_t, 2> Room::avatars() const
{
    return mAvatars;
}
} // namespace milk::application
