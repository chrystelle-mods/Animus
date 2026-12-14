#include "DrinkIdle.h"

#include <chrono>
#include <string>
#include <vector>

namespace
{
    enum class DrinkPhase { kSheathe, kPlay, kHold };

    struct Entry
    {
        RE::ActorHandle                       actor;
        DrinkPhase                            phase;
        std::chrono::steady_clock::time_point next;
        std::chrono::steady_clock::time_point deadline;
        std::string                           event;
        float                                 hold;
    };

    std::vector<Entry> g_entries;

    bool Step(Entry& a_entry, std::chrono::steady_clock::time_point a_now)
    {
        using namespace std::chrono;
        auto* actor = a_entry.actor.get().get();
        if (!actor || actor->IsDead()) {
            return false;
        }
        if (a_now < a_entry.next) {
            return true;
        }
        switch (a_entry.phase) {
        case DrinkPhase::kSheathe:
            if (actor->IsWeaponDrawn()) {
                if (a_now < a_entry.deadline) {
                    return true;
                }
                logger::info("Drink idle: {:08X} still has a weapon drawn, idle skipped.", actor->GetFormID());
                return false;
            }
            actor->NotifyAnimationGraph("IdleForceDefaultState");
            a_entry.phase = DrinkPhase::kPlay;
            a_entry.next  = a_now + milliseconds(250);
            return true;
        case DrinkPhase::kPlay: {
            const bool ok = actor->NotifyAnimationGraph(a_entry.event);
            logger::info("Drink idle: {} on {:08X} -> {}", a_entry.event, actor->GetFormID(), ok);
            a_entry.phase = DrinkPhase::kHold;
            a_entry.next  = a_now + milliseconds(static_cast<std::int64_t>(a_entry.hold * 1000.0f));
            return true;
        }
        default:
            actor->NotifyAnimationGraph("IdleForceDefaultState");
            return false;
        }
    }
}

namespace Animus::DrinkIdle
{
    void Play(RE::Actor* a_actor, const char* a_event, float a_holdSeconds)
    {
        if (!a_actor) {
            return;
        }
        if (a_actor->IsWeaponDrawn()) {
            a_actor->DrawWeaponMagicHands(false);
        }
        const auto handle = a_actor->GetHandle();
        std::erase_if(g_entries, [&](const Entry& a_entry) { return a_entry.actor == handle; });
        const auto now = std::chrono::steady_clock::now();
        g_entries.push_back({ handle, DrinkPhase::kSheathe, now + std::chrono::milliseconds(500), now + std::chrono::milliseconds(2000),
                              a_event ? a_event : "IdleDrinkPotion", a_holdSeconds });
    }

    void Tick()
    {
        static auto last = std::chrono::steady_clock::now();
        const auto  now  = std::chrono::steady_clock::now();
        const auto  gap  = now - last;
        last             = now;
        if (g_entries.empty()) {
            return;
        }
        if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) {
            for (auto& e : g_entries) {
                e.next += gap;
                e.deadline += gap;
            }
            return;
        }
        std::erase_if(g_entries, [&](Entry& a_entry) { return !Step(a_entry, now); });
    }
}
