#include "CompatibilityArt.hpp"
#include "Package.hpp"
#include "TowerFile.hpp"
#include "UpdateTransport.hpp"
#include "milk/storage/Store.hpp"

#include "milk/application/Run.hpp"
#include "milk/content/RuleCatalog.hpp"
#include "milk/network/Channel.hpp"
#include "milk/presentation/Scene.hpp"
#include "milk/viewmodel/Client.hpp"

#include "axmol.h"
#if defined(MILK_PLAY_AUDIO)
#include "audio/AudioEngine.h"
#endif

#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

#if defined(__ANDROID__)
#include <jni.h>
#endif

namespace milk::game
{
namespace
{
std::shared_ptr<viewmodel::Client> start(ax::FileUtils& files)
{
#if defined(__ANDROID__)
    const auto path = std::filesystem::path(files.getWritablePath()) / "content";
#else
    const auto& root = ax::FileUtils::getAppRoot();
    files.addSearchPath(root + "assets/", true);
    const auto path = std::filesystem::u8path(root) / "content";
#endif
    content::CatalogLoader loader;
    if (const auto error = loader.reload(path / "cards"))
    {
        throw std::runtime_error(error->file.filename().string() + "  " + error->field + "  " +
                                 error->message);
    }
    auto catalog = loader.current();
    auto result = loadTower(path / "tower.json", *catalog);
    if (auto* message = std::get_if<std::string>(&result))
    {
        throw std::runtime_error(*message);
    }
    auto setup = std::get<application::RunSetup>(std::move(result));
    setup.seed =
        static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    viewmodel::Names names;
    for (const auto& card : catalog->cards())
    {
        names.emplace(card.id, catalog->name(card.id));
    }
    viewmodel::Game session(std::move(setup), std::move(names), network::makeChannel());
    const auto rootDir = std::filesystem::u8path(files.getWritablePath()) / "MilkTower";
    std::filesystem::create_directories(rootDir);
    attachArt(session, rootDir / "portraits-v1.bin");
    const auto db = (rootDir / "runs.sqlite").u8string();
    session.attach(std::make_unique<storage::Store>(std::string(db.begin(), db.end())),
                   bundle(path),
                   [rootDir](std::string_view data)
                   {
                       return loadBundle(data, rootDir / "work");
                   });
    return std::make_shared<viewmodel::Client>(std::move(session));
}
} // namespace

class Client final : public ax::Application
{
public:
    bool applicationDidFinishLaunching() override
    {
        auto* director = ax::Director::getInstance();
        auto* view = director->getRenderView();
        if (!view)
        {
#if defined(__ANDROID__)
            view = ax::RenderViewImpl::create("MilkTower");
#else
            view = ax::RenderViewImpl::createWithRect("MilkTower", ax::Rect(0, 0, 1280, 720));
#endif
            director->setRenderView(view);
        }
        director->setStatsDisplay(false);
        view->setDesignResolutionSize(1280, 720, ResolutionPolicy::SHOW_ALL);
        std::shared_ptr<viewmodel::Client> game;
        std::string error;
        try
        {
            game = start(*ax::FileUtils::getInstance());
        }
        catch (const std::exception& problem)
        {
            error = problem.what();
        }
        mClient = game;
        presentation::UpdateSource updates;
#if defined(MILK_APP_VERSION) && defined(MILK_BUILD_NUMBER)
#if defined(__ANDROID__)
        constexpr bool kAndroid = true;
#else
        constexpr bool kAndroid = false;
#endif
        updates = {{MILK_APP_VERSION, MILK_BUILD_NUMBER}, kAndroid, fetchUpdate};
#endif
        director->runWithScene(
            presentation::makeScene(std::move(game), std::move(error), std::move(updates)));
        return true;
    }

    void applicationDidEnterBackground() override
    {
        if (auto client = mClient.lock())
        {
            client->suspend();
        }
#if defined(MILK_PLAY_AUDIO)
        ax::AudioEngine::pauseAll();
#endif
        ax::Director::getInstance()->stopAnimation();
    }

    void applicationWillEnterForeground() override
    {
        ax::Director::getInstance()->startAnimation();
#if defined(MILK_PLAY_AUDIO)
        ax::AudioEngine::resumeAll();
#endif
    }

private:
    std::weak_ptr<viewmodel::Client> mClient;
};
} // namespace milk::game

#if defined(__ANDROID__)
void axmol_android_app_init(JNIEnv*)
{
    static auto client = std::make_unique<milk::game::Client>();
}
#else
#if defined(_WIN32)
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
#else
int main()
#endif
{
    milk::game::Client client;
    return ax::Application::getInstance()->run();
}
#endif
