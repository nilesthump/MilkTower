#pragma once
#include "milk/viewmodel/Game.hpp"

#include <cstdint>
#include <memory>

namespace milk::viewmodel
{
/// 主线程仅持有已发布的只读帧。输入带上所见窗口，逻辑线程复核并决定是否接收。
class Client
{
public:
    explicit Client(Game game);
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    [[nodiscard]] const Screen& screen() const;
    [[nodiscard]] const Screen& before() const;
    [[nodiscard]] const std::vector<Beat>& beats() const;
    bool poll();
    void tap(int x, int y);
    void drop(std::uint32_t instance, std::uint32_t target);
    void back();
    void suspend();
    void rotateHand(int steps);

private:
    struct Worker;
    std::unique_ptr<Worker> mWorker;
};
} // namespace milk::viewmodel
