#include "milk/network/Link.hpp"

#include "milk/ports/Link.hpp"

#include <asio/buffer.hpp>
#include <asio/io_context.hpp>
#include <asio/ip/address_v4.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/write.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <thread>

namespace milk::network
{
namespace
{
using ports::Endpoint;
using ports::LinkState;
using Tcp = asio::ip::tcp;
using namespace std::chrono_literals;

class LanTransport : public testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_EQ(host->state(), LinkState::Idle);
        host->host(0);
        ASSERT_EQ(host->state(), LinkState::Hosting);
        room = {"127.0.0.1", host->local().port};
        ASSERT_NE(room.port, 0);
    }

    bool wait(auto done)
    {
        const auto deadline = std::chrono::steady_clock::now() + 3s;
        do
        {
            host->poll();
            guest->poll();
            if (done())
            {
                return true;
            }
            std::this_thread::sleep_for(1ms);
        } while (std::chrono::steady_clock::now() < deadline);
        return false;
    }

    bool attached()
    {
        return wait(
            [&]
            {
                return host->state() == LinkState::Connected &&
                       guest->state() == LinkState::Connected;
            });
    }

    std::unique_ptr<ports::ILink> host = makeLink();
    std::unique_ptr<ports::ILink> guest = makeLink();
    Endpoint room;
};

TEST_F(LanTransport, InvitationRequiresConsentAndFullRoomRemainsVisible)
{
    guest->search(room.port);
    ASSERT_TRUE(wait(
        [&]
        {
            return !host->rooms().empty();
        }));
    host->invite(host->rooms().front());
    ASSERT_TRUE(wait(
        [&]
        {
            return std::ranges::any_of(guest->rooms(), &Endpoint::invited);
        }));
    EXPECT_EQ(guest->state(), LinkState::Searching);
    guest->join(room);
    ASSERT_TRUE(attached());
    auto observer = makeLink();
    observer->search(room.port);
    ASSERT_TRUE(wait(
        [&]
        {
            observer->poll();
            return std::ranges::any_of(observer->rooms(), &Endpoint::full);
        }));
    EXPECT_TRUE(host->rooms().empty());
}

TEST_F(LanTransport, DiscoveryAndDirectConnectionReuseTheSameLink)
{
    guest->search(room.port);
    ASSERT_EQ(guest->state(), LinkState::Searching);
    ASSERT_TRUE(wait(
        [&]
        {
            const auto found = guest->rooms();
            return std::ranges::find(found, room) != found.end();
        }));
    EXPECT_EQ(host->state(), LinkState::Hosting);
    guest->join(room);
    ASSERT_TRUE(attached());
    EXPECT_TRUE(guest->rooms().empty());
    EXPECT_FALSE(guest->receive());
}

TEST_F(LanTransport, DeliversOrderedBinaryFramesInBothDirections)
{
    guest->join(room);
    ASSERT_TRUE(attached());
    const std::string binary("a\0b", 3);
    const std::string maximum(16384, 'x');
    EXPECT_FALSE(guest->send({}));
    EXPECT_FALSE(guest->send(maximum + "x"));
    ASSERT_TRUE(guest->send(binary));
    ASSERT_TRUE(guest->send(maximum));
    ASSERT_TRUE(host->send("hello"));
    std::optional<std::string> first, second, reply;
    ASSERT_TRUE(wait(
        [&]
        {
            if (!first)
            {
                first = host->receive();
            }
            if (first && !second)
            {
                second = host->receive();
            }
            if (!reply)
            {
                reply = guest->receive();
            }
            return reply && second;
        }));
    EXPECT_EQ(first, binary);
    EXPECT_EQ(second, maximum);
    EXPECT_EQ(reply, "hello");
    EXPECT_FALSE(guest->receive());
    EXPECT_FALSE(host->receive());
}

TEST_F(LanTransport, CloseIsIdempotentAndClearsUnsentData)
{
    guest->join(room);
    ASSERT_TRUE(attached());
    for (int i = 0; i < 64; ++i)
    {
        ASSERT_TRUE(guest->send("pending"));
    }
    EXPECT_FALSE(guest->send("overflow"));
    guest->close();
    guest->close();
    EXPECT_EQ(guest->state(), LinkState::Idle);
    EXPECT_FALSE(guest->send("closed"));
    ASSERT_TRUE(wait(
        [&]
        {
            return host->state() != LinkState::Connected;
        }));
    EXPECT_FALSE(host->receive());
    host->host(0);
    room.port = host->local().port;
    guest->join(room);
    ASSERT_TRUE(attached());
    ASSERT_TRUE(guest->send("next session"));
    std::optional<std::string> frame;
    ASSERT_TRUE(wait(
        [&]
        {
            frame = host->receive();
            return frame.has_value();
        }));
    EXPECT_EQ(frame, "next session");
}

TEST_F(LanTransport, ConnectionErrorsAndCancelledConnectAllowRestart)
{
    guest->join({"invalid", room.port});
    EXPECT_EQ(guest->state(), LinkState::Failed);
    guest->join({"127.0.0.1", 0});
    EXPECT_EQ(guest->state(), LinkState::Failed);
    host->close();
    guest->join(room);
    ASSERT_TRUE(wait(
        [&]
        {
            return guest->state() == LinkState::Failed;
        }));
    guest->join(room);
    guest->close();
    guest->poll();
    EXPECT_EQ(guest->state(), LinkState::Idle);
}

TEST_F(LanTransport, ReassemblesPartialAndCoalescedFramesAndIgnoresKeepAlive)
{
    asio::io_context context;
    Tcp::socket peer(context);
    peer.connect({asio::ip::address_v4::loopback(), room.port});
    ASSERT_TRUE(wait(
        [&]
        {
            return host->state() == LinkState::Connected;
        }));
    asio::write(peer, asio::buffer("\0\0", 2));
    host->poll();
    EXPECT_FALSE(host->receive());
    asio::write(peer, asio::buffer("\0\3ab", 4));
    host->poll();
    EXPECT_FALSE(host->receive());
    asio::write(peer, asio::buffer("c\0\0\0\0\0\0\0\1x", 10));
    std::optional<std::string> first, second;
    ASSERT_TRUE(wait(
        [&]
        {
            if (!first)
            {
                first = host->receive();
            }
            if (first && !second)
            {
                second = host->receive();
            }
            return second.has_value();
        }));
    EXPECT_EQ(first, "abc");
    EXPECT_EQ(second, "x");
    EXPECT_FALSE(host->receive());
}

TEST_F(LanTransport, RejectsTruncationAndOversizedLengthBeforeDelivery)
{
    for (const auto& bad : {std::string("\0\0\0\3ab", 6), std::string("\0\0\x40\1", 4)})
    {
        host->host(0);
        asio::io_context context;
        Tcp::socket peer(context);
        peer.connect({asio::ip::address_v4::loopback(), host->local().port});
        ASSERT_TRUE(wait(
            [&]
            {
                return host->state() == LinkState::Connected;
            }));
        asio::write(peer, asio::buffer(bad));
        peer.shutdown(Tcp::socket::shutdown_send);
        ASSERT_TRUE(wait(
            [&]
            {
                return host->state() == LinkState::Failed;
            }));
        EXPECT_FALSE(host->receive());
    }
}

// 有意不调用 poll，验证逻辑和画面暂停时网络仍在收发。
bool waitBackground(auto done)
{
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    do
    {
        if (done())
        {
            return true;
        }
        std::this_thread::sleep_for(1ms);
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
}

TEST(ThreadedTransport, DiscoveryAndOrderedDeliveryProgressWithoutFrameUpdates)
{
    auto host = makeThreadedLink();
    auto guest = makeThreadedLink();
    EXPECT_EQ(host->state(), LinkState::Idle);
    host->host(0);
    ASSERT_EQ(host->state(), LinkState::Hosting);
    ASSERT_TRUE(waitBackground(
        [&]
        {
            return host->local().port != 0;
        }));
    const Endpoint room{"127.0.0.1", host->local().port};
    guest->search(room.port);
    ASSERT_EQ(guest->state(), LinkState::Searching);
    ASSERT_TRUE(waitBackground(
        [&]
        {
            const auto rooms = guest->rooms();
            return std::ranges::find(rooms, room) != rooms.end();
        }));
    guest->join(room);
    ASSERT_TRUE(waitBackground(
        [&]
        {
            return host->state() == LinkState::Connected && guest->state() == LinkState::Connected;
        }));
    EXPECT_TRUE(guest->rooms().empty());
    EXPECT_FALSE(host->send({}));
    EXPECT_FALSE(host->send(std::string(16385, 'x')));
    ASSERT_TRUE(guest->send(std::string("a\0b", 3)));

    int sent = 0;
    int delivered = 0;
    ASSERT_TRUE(waitBackground(
        [&]
        {
            while (sent < 200 && host->send(std::to_string(sent)))
            {
                ++sent;
            }
            while (const auto frame = guest->receive())
            {
                EXPECT_EQ(*frame, std::to_string(delivered));
                ++delivered;
            }
            return delivered == 200;
        }));
    EXPECT_EQ(host->receive(), std::string("a\0b", 3));
    guest->close();
    EXPECT_EQ(guest->state(), LinkState::Idle);
    EXPECT_FALSE(guest->receive());
    EXPECT_TRUE(waitBackground(
        [&]
        {
            return host->state() == LinkState::Closed || host->state() == LinkState::Failed;
        }));
}

TEST(ThreadedTransport, PendingRequestsNeverPublishStaleErrorsAfterRestart)
{
    auto link = makeThreadedLink();
    link->join({"invalid", 1});
    ASSERT_TRUE(waitBackground(
        [&]
        {
            return link->state() == LinkState::Failed;
        }));
    for (int i = 0; i < 100; ++i)
    {
        link->join({"invalid", 1});
        link->search(0);
        link->host(0);
        EXPECT_EQ(link->state(), LinkState::Hosting);
        link->close();
        EXPECT_EQ(link->state(), LinkState::Idle);
        EXPECT_EQ(link->local().port, 0);
    }
    link->host(0);
    ASSERT_TRUE(waitBackground(
        [&]
        {
            return link->local().port != 0;
        }));
    EXPECT_EQ(link->state(), LinkState::Hosting);
    link->close();
    link->close();
    EXPECT_EQ(link->state(), LinkState::Idle);
}

TEST(ThreadedTransport, DestructionWakesIdleAndActiveWorkers)
{
    for (int i = 0; i < 12; ++i)
    {
        auto link = makeThreadedLink();
        link->close();
        link->host(0);
        ASSERT_TRUE(waitBackground(
            [&]
            {
                return link->local().port != 0;
            }));
        if (i % 2 == 0)
        {
            link->close();
        }
        else
        {
            link->join({"127.0.0.1", link->local().port});
        }
    }
}
} // namespace
} // namespace milk::network
