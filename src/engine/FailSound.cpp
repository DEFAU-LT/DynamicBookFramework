#include "engine/FailSound.h"

#include <atomic>
#include <chrono>

namespace engine::FailSound
{
    namespace
    {
        constexpr auto            kGap = std::chrono::milliseconds(400);
        std::atomic<std::int64_t>       g_last{ 0 };
    }

    void Play()
    {
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        auto       last = g_last.load();
        if (now - last < kGap.count() || !g_last.compare_exchange_strong(last, now)) {
            return;
        }
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask([] { RE::PlaySound("UIActivateFail"); });
        }
    }
}
