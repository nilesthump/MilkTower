#include "milk/presentation/UpdatePanel.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace milk::presentation
{
namespace
{
const ClientBuild kLocal{"v2026.12.0", 1701};

std::string feed(std::string version, std::string builds)
{
    return R"({"version":")" + version + R"(","builds":{)" + builds + "}}";
}

bool awaitReply(UpdatePanel& panel)
{
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    do
    {
        if (panel.poll())
        {
            return true;
        }
        std::this_thread::yield();
    } while (std::chrono::steady_clock::now() < until);
    return false;
}

bool shows(const UpdatePanel& panel, const std::string& title)
{
    std::vector<viewmodel::Item> items;
    panel.draw(items);
    return std::ranges::any_of(items,
                               [&](const auto& item)
                               {
                                   return item.value == title;
                               });
}

TEST(ClientUpdate, CompareOnlyCurrentPlatformAndIgnoreOtherMetadata)
{
    const auto text = R"({"version":"v2026.12.0","builds":{"android":1702,"windows":1701},
        "revision":"another-commit","url":"https://example.org"})";
    EXPECT_EQ(compareUpdate(kLocal, false, text).state, UpdateState::Current);
    EXPECT_EQ(compareUpdate(kLocal, true, text).state, UpdateState::NewBuild);
    EXPECT_EQ(compareUpdate(kLocal, true, text).remote.buildNumber, 1702U);
    EXPECT_EQ(compareUpdate(kLocal, true, feed("v2027.01.1", R"("windows":1702)")).state,
              UpdateState::Unavailable);
}

TEST(ClientUpdate, CalendarVersionAndPatchUseNumericOrderBeforeBuildNumber)
{
    const auto newer = feed("v2027.01.0", R"("windows":1)");
    const auto older = feed("v2026.11.98", R"("windows":9999)");
    EXPECT_EQ(compareUpdate(kLocal, false, older).state, UpdateState::Current);
    EXPECT_EQ(compareUpdate(kLocal, false, newer).state, UpdateState::NewVersion);
    EXPECT_EQ(compareUpdate({"v2026.12.9", 17}, false, feed("v2026.12.10", R"("windows":1)")).state,
              UpdateState::NewVersion);
}

TEST(ClientUpdate, InvalidOrAmbiguousDataDoesNotOfferDownloads)
{
    for (const auto* text :
         {"",
          "[]",
          "{",
          "null",
          R"({"version":"v2026.12.1","builds":{}})",
          R"({"version":"v2026.12.1","builds":{"windows":1,"windows":2}})",
          R"({"version":"v2026.12.1","builds":{"windows":1,"android":false}})",
          R"({"version":"v2026.12.1","version":"v2026.12.2","builds":{"windows":2}})"})
    {
        EXPECT_EQ(compareUpdate(kLocal, false, text).state, UpdateState::Invalid);
    }
    for (const auto* version : {"2026.12.0",
                                "v2026.13.0",
                                "v2026.00.1",
                                "v2027.01.01",
                                "v2027.01.-1",
                                "v2027.01.3abc",
                                "v2027.01.65536",
                                "v2027.01.1/elsewhere"})
    {
        EXPECT_EQ(compareUpdate(kLocal, false, feed(version, R"("windows":1)")).state,
                  UpdateState::Invalid);
    }
    for (const auto* number : {"-1", "0", "1702.0", "null", "true", "2147483648", "4294969096"})
    {
        EXPECT_EQ(
            compareUpdate(kLocal, false, feed("v2027.01.1", std::string(R"("windows":)") + number))
                .state,
            UpdateState::Invalid);
    }
    EXPECT_EQ(
        compareUpdate(kLocal, false, feed("v2027.01.1", R"("windows":1)") + std::string(4096, ' '))
            .state,
        UpdateState::Invalid);
}

TEST(ClientUpdate, ManualOnlyAndExplicitConfirmationOpensFixedTag)
{
    auto calls = std::make_shared<std::atomic_int>(0);
    UpdatePanel panel({kLocal,
                       true,
                       [calls](const std::atomic_bool&)
                       {
                           ++*calls;
                           return UpdateResponse{200, feed("v2027.01.1", R"("android":1)")};
                       }});
    EXPECT_TRUE(shows(panel, "检查更新"));
    EXPECT_EQ(panel.tap(456, 162), UpdateAction::Pass);
    EXPECT_EQ(calls->load(), 0);
    EXPECT_FALSE(panel.poll());
    EXPECT_TRUE(panel.releasePage().empty());
    EXPECT_EQ(panel.tap(800, 245), UpdateAction::Consumed);
    ASSERT_TRUE(awaitReply(panel));
    EXPECT_TRUE(shows(panel, "前往下载"));
    EXPECT_TRUE(shows(panel, "稍后再说"));
    EXPECT_EQ(panel.tap(457, 163), UpdateAction::Consumed);
    EXPECT_EQ(panel.tap(755, 440), UpdateAction::Download);
    EXPECT_EQ(panel.releasePage(),
              "https://github.com/nilesthump/MilkTower/releases/tag/v2027.01.1");
    panel.opened(false);
    EXPECT_TRUE(shows(panel, "无法打开浏览器，请从游戏官网下载。"));
    EXPECT_TRUE(panel.releasePage().empty());
    EXPECT_EQ(panel.tap(800, 245), UpdateAction::Consumed);
    ASSERT_TRUE(awaitReply(panel));
    EXPECT_EQ(panel.tap(450, 440), UpdateAction::Consumed);
    EXPECT_FALSE(shows(panel, "前往下载"));
    EXPECT_EQ(panel.tap(755, 440), UpdateAction::Pass);
}

TEST(ClientUpdate, RetryOfflineBusyAndCurrent)
{
    auto calls = std::make_shared<std::atomic_int>(0);
    UpdatePanel panel({kLocal,
                       false,
                       [calls](const std::atomic_bool&)
                       {
                           const auto n = ++*calls;
                           return UpdateResponse{n == 1   ? 0
                                                 : n == 2 ? 429
                                                          : 200,
                                                 feed("v2026.12.0", R"("windows":1701)")};
                       }});
    for (const auto* label :
         {"检查失败，请检查网络后重试。", "请求过于频繁，请稍后再试。", "已是最新版本"})
    {
        EXPECT_EQ(panel.tap(800, 245), UpdateAction::Consumed);
        EXPECT_TRUE(shows(panel, "正在检查…"));
        EXPECT_EQ(panel.tap(800, 245), UpdateAction::Consumed);
        ASSERT_TRUE(awaitReply(panel));
        EXPECT_TRUE(shows(panel, label));
    }
    EXPECT_EQ(calls->load(), 3);
}

TEST(ClientUpdate, LeavingSettingsCancelsAndLateCompletionCannotOpenPrompt)
{
    using namespace std::chrono_literals;
    auto started = std::make_shared<std::promise<void>>();
    auto stopped = std::make_shared<std::promise<bool>>();
    UpdatePanel panel({kLocal,
                       false,
                       [started, stopped](const std::atomic_bool& cancel)
                       {
                           started->set_value();
                           const auto until = std::chrono::steady_clock::now() + 2s;
                           while (!cancel && std::chrono::steady_clock::now() < until)
                           {
                               std::this_thread::yield();
                           }
                           stopped->set_value(cancel);
                           return UpdateResponse{200, feed("v2027.01.1", R"("windows":1)")};
                       }});
    EXPECT_EQ(panel.tap(800, 245), UpdateAction::Consumed);
    ASSERT_EQ(started->get_future().wait_for(3s), std::future_status::ready);
    panel.leave();
    EXPECT_TRUE(stopped->get_future().get());
    EXPECT_FALSE(panel.poll());
    EXPECT_TRUE(panel.releasePage().empty());
    EXPECT_TRUE(shows(panel, "检查更新"));
}

TEST(ClientUpdate, UnversionedDeveloperBuildHasNoEntry)
{
    UpdatePanel panel({});
    EXPECT_FALSE(shows(panel, "检查更新"));
    EXPECT_EQ(panel.tap(800, 245), UpdateAction::Pass);
}
} // namespace
} // namespace milk::presentation
