#include "milk/presentation/UpdatePanel.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <future>
#include <string>
#include <thread>
#include <vector>

namespace milk::presentation
{
namespace
{
const ClientBuild kLocal{"v2026.12.0", 1701};

std::string feed(std::string version, std::string number)
{
    return R"({"schemaVersion":1,"version":")" + version + R"(","buildNumber":)" + number + "}";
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

TEST(ClientUpdate, SameVersionAndBuildIgnoreCommitAndWebsiteMetadata)
{
    const auto feedWithOrigin = R"({"schemaVersion":1,"version":"v2026.12.0","buildNumber":1701,
        "revision":"another-commit","downloads":{"android":{"artifact":13}}})";
    EXPECT_EQ(compareUpdate(kLocal, feedWithOrigin).state, UpdateState::Current);
    EXPECT_EQ(compareUpdate(kLocal, feed("v2026.12.0", "1700")).state, UpdateState::Current);
    EXPECT_EQ(compareUpdate(kLocal, feed("v2026.12.0", "1702")).state, UpdateState::Available);
}

TEST(ClientUpdate, CalendarVersionAndPatchUseNumericOrderBeforeBuildNumber)
{
    EXPECT_EQ(compareUpdate(kLocal, feed("v2026.11.98", "9999")).state, UpdateState::Current);
    EXPECT_EQ(compareUpdate(kLocal, feed("v2027.01.0", "1")).state, UpdateState::Available);
    EXPECT_EQ(compareUpdate({"v2026.12.9", 17}, feed("v2026.12.10", "1")).state,
              UpdateState::Available);
}

TEST(ClientUpdate, InvalidOrMissingDataDoesNotOfferDownloads)
{
    for (const auto* text : {"",
                             "[]",
                             "{",
                             "null",
                             R"({"schemaVersion":1})",
                             R"({"schemaVersion":2,"version":"v2026.12.0","buildNumber":1702})"})
    {
        EXPECT_EQ(compareUpdate(kLocal, text).state, UpdateState::Failed);
    }
    for (const auto* version : {"2026.12.0",
                                "v2026.13.0",
                                "v2026.00.1",
                                "v2027.01.01",
                                "v2027.01.-1",
                                "v2027.01.3abc",
                                "v2027.01.4294967296"})
    {
        EXPECT_EQ(compareUpdate(kLocal, feed(version, "1800")).state, UpdateState::Failed);
    }
    for (const auto* number : {"-1", "0", "1702.0", "null", "true", "2100000001", "4294969096"})
    {
        EXPECT_EQ(compareUpdate(kLocal, feed("v2027.01.1", number)).state, UpdateState::Failed);
    }
    EXPECT_EQ(compareUpdate(kLocal, feed("v2027.01.1", "1") + std::string(8192, ' ')).state,
              UpdateState::Failed);
}

TEST(ClientUpdate, BackgroundResultOnlyHighlightsTheEntryAndNeverStartsADownload)
{
    UpdatePanel panel({kLocal,
                       []
                       {
                           return feed("v2026.12.1", "1701");
                       }});
    ASSERT_TRUE(awaitReply(panel));
    EXPECT_TRUE(shows(panel, "发现新版本"));
    EXPECT_FALSE(shows(panel, "打开下载页"));
    EXPECT_EQ(panel.tap(361, 283), UpdateAction::Pass);
    EXPECT_EQ(panel.tap(450, 120), UpdateAction::Consumed);
    EXPECT_TRUE(shows(panel, "打开下载页"));
    EXPECT_EQ(panel.tap(361, 283), UpdateAction::Consumed);
    EXPECT_EQ(panel.tap(767, 460), UpdateAction::Download);
    panel.downloadFailed();
    EXPECT_TRUE(shows(panel, "请访问 nilesthump.github.io/MilkTower/"));
    EXPECT_TRUE(panel.close());
    EXPECT_EQ(panel.tap(767, 460), UpdateAction::Pass);
}

TEST(ClientUpdate, ManualRetryAfterOfflineStartupRecoversAndRequestsDoNotOverlap)
{
    std::promise<void> trigger;
    const auto ready = trigger.get_future().share();
    int requests = 0;
    UpdatePanel panel({kLocal,
                       [&requests, ready]
                       {
                           ready.wait();
                           return ++requests == 1 ? std::string{} : feed("v2026.12.0", "1701");
                       }});
    EXPECT_EQ(panel.tap(450, 120), UpdateAction::Consumed);
    EXPECT_TRUE(shows(panel, "正在检查更新"));
    EXPECT_EQ(panel.tap(780, 470), UpdateAction::Consumed);
    trigger.set_value();
    ASSERT_TRUE(awaitReply(panel));
    EXPECT_EQ(requests, 1);
    EXPECT_TRUE(shows(panel, "暂时无法检查更新"));
    EXPECT_EQ(panel.tap(780, 470), UpdateAction::Consumed);
    ASSERT_TRUE(awaitReply(panel));
    EXPECT_EQ(requests, 2);
    EXPECT_TRUE(shows(panel, "已是最新版本"));
    EXPECT_EQ(panel.tap(400, 470), UpdateAction::Consumed);
    EXPECT_FALSE(shows(panel, "已是最新版本"));
}

TEST(ClientUpdate, UnversionedDeveloperBuildHasNoEntry)
{
    UpdatePanel panel({});
    EXPECT_FALSE(shows(panel, "检查更新"));
    EXPECT_EQ(panel.tap(450, 120), UpdateAction::Pass);
}
} // namespace
} // namespace milk::presentation
