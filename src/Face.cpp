#include "Face.h"

#include "Addiction.h"
#include "OStimScene.h"
#include "Psyche/Engine.h"
#include "Settings.h"

#include <algorithm>
#include <cmath>

namespace
{
    // BSFaceGenKeyframeMultiple ids. Expressions: 2 DialogueHappy, 7 MoodNeutral, 8 MoodAnger, 9 MoodFear.
    // Modifiers: 2/3 BrowDown, 4/5 BrowIn, 6/7 BrowUp, 11 LookUp. Phoneme: 4 DST. Values 0..100.
    constexpr std::uint32_t kMods[] = { 2, 3, 4, 5, 6, 7, 11 };
    constexpr std::uint32_t kPhoneme  = 4;
    constexpr float         kInterval = 1.0f / 20.0f;
    constexpr float         kLerpRate = 8.0f;  // per second

    struct Expression
    {
        std::uint32_t id      = 7;
        float         value   = 0.0f;
        float         mod[17] = {};
        float         phoneme = 0.0f;
    };

    Expression g_applied;
    bool       g_active = false;
    float      g_accum  = 0.0f;
    float      g_held   = 0.0f;

    Expression Simple(std::uint32_t a_id, float a_value)
    {
        Expression e;
        e.id    = a_id;
        e.value = a_value;
        return e;
    }

    // Returns false when nothing applies (fade to neutral).
    bool Resolve(RE::PlayerCharacter* a_player, Expression& a_out)
    {
        const auto& cfg    = Animus::Settings::Faces();
        const auto* status = Animus::AddictionManager::GetSingleton();
        if (cfg.drunk && status->IsAcuteEffectActive("Drunk")) {
            a_out = Simple(2, 95.0f);
            return true;
        }
        if (cfg.high && status->IsAcuteEffectActive("High")) {
            a_out         = Simple(2, 60.0f);
            a_out.mod[11] = 65.0f;
            a_out.phoneme = 35.0f;
            return true;
        }
        if (cfg.stoned && status->IsAcuteEffectActive("Stoned")) {
            a_out = Simple(9, 40.0f);
            return true;
        }
        if (cfg.wired && status->IsAcuteEffectActive("Wired")) {
            a_out        = {};
            a_out.mod[6] = a_out.mod[7] = 75.0f;
            return true;
        }
        if (cfg.frustrated) {
            if (const float f = Animus::Psyche::Engine::GetSingleton()->Frustration(a_player); f > 0.1f) {
                const float k = 0.3f + 0.7f * f;
                a_out         = Simple(8, 40.0f * k);
                a_out.mod[2] = a_out.mod[3] = 22.0f * k;
                a_out.mod[4] = a_out.mod[5] = 18.0f * k;
                return true;
            }
        }
        return false;
    }

    void Write(RE::BSFaceGenAnimationData* a_data, const Expression& a_e)
    {
        RE::BSSpinLockGuard lock(a_data->lock);
        if (a_e.value > 1.0f) {
            a_data->SetExpressionOverride(a_e.id, a_e.value / 100.0f);
        } else {
            a_data->ClearExpressionOverride();
        }
        for (auto i : kMods) {
            if (i < a_data->modifierKeyFrame.count) {
                a_data->modifierKeyFrame.SetValue(i, a_e.mod[i] / 100.0f);
            }
        }
        if (kPhoneme < a_data->phenomeKeyFrame.count) {
            a_data->phenomeKeyFrame.SetValue(kPhoneme, a_e.phoneme / 100.0f);
        }
    }
}

namespace Animus::Face
{
    bool Available()
    {
        static const bool present = ::GetModuleHandleA("mfgfix.dll") != nullptr;
        return present;
    }

    void Reset()
    {
        g_applied = {};
        g_active  = false;
        g_held    = 0.0f;
    }

    void Hold(RE::Actor* a_actor, float a_seconds)
    {
        if (a_actor && a_actor->IsPlayerRef()) {
            g_held = std::max(g_held, a_seconds);
        }
    }

    void Tick(float a_delta)
    {
        auto* ui     = RE::UI::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!Available() || !player || !player->Is3DLoaded() || (ui && ui->GameIsPaused())) {
            return;
        }
        if ((g_accum += a_delta) < kInterval) {
            return;
        }
        const float dt = g_accum;
        g_accum        = 0.0f;

        if (g_held > 0.0f) {
            // The other mod writes every channel itself, so just let go.
            g_held -= dt;
            g_applied = {};
            g_active  = false;
            return;
        }
        auto* data = player->GetFaceGenAnimationData();
        if (!data) {
            return;
        }
        Expression target;
        const bool want = !data->dialogueData && !OStimScene::PlayerInScene() && Resolve(player, target);
        if (!want && !g_active) {
            return;  // nothing to show and nothing of ours applied: never touch the face
        }

        const float step = std::min(1.0f, kLerpRate * dt);
        auto        near_ = [step](float& a_value, float a_target) { a_value += (a_target - a_value) * step; };
        if (g_applied.id != target.id) {
            near_(g_applied.value, 0.0f);
            if (g_applied.value < 1.0f) {
                g_applied.id = target.id;
            }
        } else {
            near_(g_applied.value, target.value);
        }
        float most = std::max(g_applied.value, g_applied.phoneme);
        for (auto i : kMods) {
            near_(g_applied.mod[i], target.mod[i]);
            most = std::max(most, g_applied.mod[i]);
        }
        near_(g_applied.phoneme, target.phoneme);
        g_active = want || most > 0.5f;
        if (!g_active) {
            g_applied = {};
        }
        Write(data, g_applied);
    }
}
