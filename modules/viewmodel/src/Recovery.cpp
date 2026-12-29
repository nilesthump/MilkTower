#include "milk/ports/Fields.hpp"
#include "milk/viewmodel/Game.hpp"

#include <algorithm>
#include <utility>

namespace milk::viewmodel
{
void Game::art(application::Portraits data, application::Room::SaveArt save)
{
    mRoom.art(std::move(data), std::move(save));
}
void Game::attach(std::unique_ptr<ports::IStore> store, std::string data, Load loader)
{
    if (mSetup.economy.enabled)
    {
        mStartingPackage = data;
    }
    mLoader = std::move(loader);
    mProgress.attach(std::move(store), std::move(data));
}
void Game::connectCatalog()
{
    if (!mLoader)
    {
        return;
    }
    mRoom.catalog(mProgress.package(),
                  [this](std::string_view bytes, std::uint64_t hash)
                  {
                      auto incoming = mLoader(bytes);
                      if (!incoming || incoming->first.mode.maxParticipants < 2 ||
                          application::rulesChecksum(incoming->first) != hash ||
                          !mProgress.install(std::string(bytes)))
                      {
                          return false;
                      }
                      incoming->first.seed = mSetup.seed;
                      mSetup = std::move(incoming->first);
                      mNames = std::move(incoming->second);
                      if (!mSetup.economy.enabled)
                      {
                          mPageState = Page::Playing;
                          startParty(false);
                      }
                      return true;
                  });
}
void Game::suspend()
{
    if (mRoom.canReconnect())
    {
        mProgress.saveForExit(false);
        return;
    }
    if (mPageState == Page::Playing)
    {
        mProgress.observe(mRun, mRoom, true);
    }
}
void Game::resume()
{
    const auto point = mProgress.latest();
    if (!mLoader || !point || point->packages.size() != 1)
    {
        return;
    }
    auto loaded = mLoader(point->packages.front().data);
    std::uint64_t checksum = 0;
    std::string blob;
    application::Records records;
    mMessage = "存档或规则包无法读取，保留原存档";
    if (!loaded || !ports::unpack(point->payload, checksum, blob) ||
        !application::RunArchive::merge(records, blob))
    {
        return;
    }
    auto run = application::RunArchive::restore(loaded->first, records);
    const bool wasGuest = run && point->mode == "guest" && run->playerIds().size() == 2 &&
                          std::ranges::find(run->controllers(), 1) != run->controllers().end();
    if (!run ||
        (application::RunArchive::legacy(records) ? application::legacyRunChecksum(*run)
                                                  : application::runChecksum(*run)) != checksum ||
        !run->assign(std::vector<std::size_t>(run->seats(), 0)) || !mProgress.adopt(*point))
    {
        return;
    }
    if (wasGuest)
    {
        auto ids = run->playerIds();
        std::swap(ids[0], ids[1]);
        (void)run->bindPlayers(std::move(ids));
    }
    mPageState = Page::Playing;
    mRoom.leave();
    loaded->first.seed = mSetup.seed;
    mSetup = std::move(loaded->first);
    mNames = std::move(loaded->second);
    mRun = std::move(*run);
    mPartySize = mRun.seats();
    mAvatars = mRun.avatars();
    focusSeat(0);
    mMessage = "已从存档继续";
    syncRoom();
}
void Game::tap(int x, int y)
{
    actionAt(x, y);
    if (mPageState == Page::Playing)
    {
        mProgress.observe(mRun, mRoom);
    }
}
bool Game::tick(bool canDeliver, Screen& before)
{
    const bool exiting = mProgress.savingExit();
    const auto saved = mProgress.poll(mRoom);
    if (exiting && !mProgress.savingExit())
    {
        resetSolo();
        return true;
    }
    if (saved)
    {
        syncRoom();
    }
    const bool recovering = mRoom.phase() == application::RoomPhase::Recovering;
    const auto changed = step(canDeliver, before);
    if (changed && mPageState == Page::Playing)
    {
        mProgress.observe(mRun, mRoom, recovering && online());
    }
    return changed || saved;
}
} // namespace milk::viewmodel
