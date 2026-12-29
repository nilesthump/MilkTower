#include "milk/viewmodel/Client.hpp"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>

namespace milk::viewmodel
{
namespace
{
struct Frame
{
    std::uint64_t revision;
    Screen screen;
    Screen before;
    std::vector<Beat> beats;
};

enum class Operation
{
    Tap,
    Drop,
    Back,
    Rotate,
    Suspend
};
struct Input
{
    std::uint64_t revision;
    Operation op;
    int x;
    int y;
    std::uint32_t instance;
    std::uint32_t target;
};
} // namespace

struct Client::Worker
{
    Game game;
    Frame shown;
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Input> inbox;
    std::deque<Frame> frames;
    std::uint64_t serial = 0;
    bool stopping = false;
    std::thread logic;

    explicit Worker(Game initial)
        : game(std::move(initial)),
          shown{0, game.screen(), {}, {}},
          logic(
              [this]
              {
                  run();
              })
    {
    }
    ~Worker()
    {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        wake.notify_one();
        logic.join();
    }
    void
    send(Operation op, int x = 0, int y = 0, std::uint32_t instance = 0, std::uint32_t target = 0)
    {
        std::lock_guard lock(mutex);
        if (op == Operation::Suspend && !inbox.empty() && inbox.back().op == op)
        {
            return;
        }
        if (inbox.size() < 32 || op == Operation::Suspend)
        {
            inbox.push_back({shown.revision, op, x, y, instance, target});
            wake.notify_one();
        }
    }
    void publish(Screen before)
    {
        Frame next{++serial, game.screen(), std::move(before), game.takePlayback()};
        std::lock_guard lock(mutex);
        // 长时间切到后台或网络追赶时仅保留最终投影，过期动画不得阻塞结算。
        if (frames.size() >= 16)
        {
            frames.clear();
            next.beats.clear();
            next.before = {};
        }
        frames.push_back(std::move(next));
    }
    void process(const Input& input)
    {
        if (input.op == Operation::Suspend)
        {
            game.suspend();
            return;
        }
        if (input.revision != serial)
        {
            return;
        }
        auto before = game.battleFrame();
        switch (input.op)
        {
            case Operation::Suspend:
                return;
            case Operation::Tap:
                game.tap(input.x, input.y);
                break;
            case Operation::Drop:
                game.drop(input.instance, input.target);
                break;
            case Operation::Back:
                game.back();
                break;
            case Operation::Rotate:
                if (!game.rotateHand(input.x))
                {
                    return;
                }
                break;
        }
        publish(std::move(before));
    }
    void run()
    {
        using namespace std::chrono_literals;
        for (;;)
        {
            std::unique_lock lock(mutex);
            wake.wait_for(lock,
                          8ms,
                          [&]
                          {
                              return stopping || !inbox.empty();
                          });
            if (stopping)
            {
                lock.unlock();
                game.suspend();
                return;
            }
            std::deque<Input> batch;
            batch.swap(inbox);
            lock.unlock();
            for (const auto& input : batch)
            {
                process(input);
            }
            Screen before;
            if (game.tick(true, before))
            {
                publish(std::move(before));
            }
        }
    }
};

Client::Client(Game game)
    : mWorker(std::make_unique<Worker>(std::move(game)))
{
}
Client::~Client() = default;
const Screen& Client::screen() const
{
    return mWorker->shown.screen;
}
const Screen& Client::before() const
{
    return mWorker->shown.before;
}
const std::vector<Beat>& Client::beats() const
{
    return mWorker->shown.beats;
}
bool Client::poll()
{
    std::lock_guard lock(mWorker->mutex);
    if (mWorker->frames.empty())
    {
        return false;
    }
    mWorker->shown = std::move(mWorker->frames.front());
    mWorker->frames.pop_front();
    return true;
}
void Client::tap(int x, int y)
{
    mWorker->send(Operation::Tap, x, y);
}
void Client::drop(std::uint32_t instance, std::uint32_t target)
{
    mWorker->send(Operation::Drop, 0, 0, instance, target);
}
void Client::suspend()
{
    mWorker->send(Operation::Suspend);
}
void Client::back()
{
    mWorker->send(Operation::Back);
}
void Client::rotateHand(int steps)
{
    mWorker->send(Operation::Rotate, steps);
}
} // namespace milk::viewmodel
