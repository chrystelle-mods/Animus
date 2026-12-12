#include "Psyche/ExternalArousal.h"

#include <Windows.h>

namespace Animus::Psyche::ExternalArousal
{
    namespace
    {
        enum class Kind { None, Osl, SloNg };

        // OSL Aroused (OSLAroused.dll), 0…100.
        using OslGet = float (*)(RE::Actor*);
        using OslSet = float (*)(RE::Actor*, float, bool);

        // SLO Aroused NG (SexlabArousedNG.dll), 0…100, named effects.
        using SlaGet   = float (*)(RE::Actor*);
        using SlaFlat  = void (*)(RE::Actor*, const char*, float);
        using SlaDecay = void (*)(RE::Actor*, const char*, float, float);
        using SlaValue = float (*)(RE::Actor*, const char*);
        using SlaClear = void (*)(RE::Actor*, const char*);

        constexpr const char* kCauses = "Animus_Causes";
        constexpr const char* kApi    = "Animus_Api";

        Kind     g_kind = Kind::None;
        OslGet   g_oslGet{};
        OslSet   g_oslSet{};
        OslSet   g_oslMod{};
        SlaGet   g_slaGet{};
        SlaFlat  g_slaFlat{};
        SlaDecay g_slaDecay{};
        SlaValue g_slaValue{};
        SlaClear g_slaClear{};

        std::mutex                                  g_lock;
        std::unordered_map<RE::FormID, float>       g_cache;
        std::unordered_map<RE::FormID, float>       g_pushed;

        template <class T>
        T Resolve(HMODULE a_mod, const char* a_name)
        {
            return reinterpret_cast<T>(::GetProcAddress(a_mod, a_name));
        }

        void SetLocal(RE::Actor* a_actor, float a_value)
        {
            if (g_kind == Kind::Osl) {
                g_oslSet(a_actor, a_value * 100.0f, true);
            } else if (g_kind == Kind::SloNg) {
                const float total = g_slaGet(a_actor);
                const float mine  = g_slaValue(a_actor, kApi);
                const float next  = mine + (a_value * 100.0f - total);
                if (std::abs(next) < 0.5f) g_slaClear(a_actor, kApi);
                else g_slaDecay(a_actor, kApi, next, 24.0f);
            }
        }

        void AddLocal(RE::Actor* a_actor, float a_amount)
        {
            if (g_kind == Kind::Osl) {
                g_oslMod(a_actor, a_amount * 100.0f, true);
            } else if (g_kind == Kind::SloNg) {
                const float next = g_slaValue(a_actor, kApi) + a_amount * 100.0f;
                if (std::abs(next) < 0.5f) g_slaClear(a_actor, kApi);
                else g_slaDecay(a_actor, kApi, next, 24.0f);
            }
        }

        void Queue(RE::Actor* a_actor, std::function<void(RE::Actor*)> a_fn)
        {
            if (!a_actor) return;
            auto handle = a_actor->CreateRefHandle();
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([handle, fn = std::move(a_fn)]() {
                    if (auto a = handle.get()) fn(a.get());
                });
            }
        }
    }

    void Detect()
    {
        if (auto* m = ::GetModuleHandleA("SexlabArousedNG.dll")) {
            g_slaGet   = Resolve<SlaGet>(m, "SLA_GetArousal");
            g_slaFlat  = Resolve<SlaFlat>(m, "SLA_AddFlatEffect");
            g_slaDecay = Resolve<SlaDecay>(m, "SLA_AddDecayingEffect");
            g_slaValue = Resolve<SlaValue>(m, "SLA_GetDynamicEffectValue");
            g_slaClear = Resolve<SlaClear>(m, "SLA_ClearDynamicEffect");
            if (g_slaGet && g_slaFlat && g_slaDecay && g_slaValue && g_slaClear) {
                g_kind = Kind::SloNg;
            } else {
                logger::warn("Arousal: SexlabArousedNG.dll has no C++ API (needs 3.3+); using Animus's own arousal.");
            }
        } else if (auto* o = ::GetModuleHandleA("OSLAroused.dll")) {
            g_oslGet = Resolve<OslGet>(o, "GetArousalExt");
            g_oslSet = Resolve<OslSet>(o, "SetArousalExt");
            g_oslMod = Resolve<OslSet>(o, "ModifyArousalExt");
            if (g_oslGet && g_oslSet && g_oslMod) {
                g_kind = Kind::Osl;
            } else {
                logger::warn("Arousal: OSLAroused.dll exports not found; using Animus's own arousal.");
            }
        }
        logger::info("Arousal: {}.", Present() ? std::string("owned by ") + Name() : std::string("Animus's own"));
    }

    bool Present() { return g_kind != Kind::None; }

    const char* Name()
    {
        switch (g_kind) {
        case Kind::Osl: return "OSL Aroused";
        case Kind::SloNg: return "SLO Aroused NG";
        default: return "Animus";
        }
    }

    bool Cached(RE::Actor* a_actor, float& a_out)
    {
        if (!Present() || !a_actor) return false;
        std::scoped_lock lk(g_lock);
        auto it = g_cache.find(a_actor->GetFormID());
        if (it == g_cache.end()) return false;
        a_out = it->second;
        return true;
    }

    void Refresh(RE::Actor* a_actor, float a_contribution)
    {
        if (!Present() || !a_actor) return;
        const auto id = a_actor->GetFormID();
        float      pushed;
        {
            std::scoped_lock lk(g_lock);
            pushed = g_pushed[id];
        }
        const float c = std::clamp(a_contribution, -100.0f, 100.0f);
        if (std::abs(c - pushed) >= 1.0f) {
            if (g_kind == Kind::SloNg) {
                if (std::abs(c) < 1.0f) g_slaClear(a_actor, kCauses);
                else g_slaFlat(a_actor, kCauses, c);
            } else {
                g_oslMod(a_actor, c - pushed, false);
            }
            pushed = c;
        }
        const float v = (g_kind == Kind::SloNg ? g_slaGet(a_actor) : g_oslGet(a_actor)) / 100.0f;
        std::scoped_lock lk(g_lock);
        g_pushed[id] = pushed;
        g_cache[id]  = std::clamp(v, 0.0f, 1.0f);
    }

    void Add(RE::Actor* a_actor, float a_amount)
    {
        if (!Present()) return;
        Queue(a_actor, [a_amount](RE::Actor* a) { AddLocal(a, a_amount); });
    }

    void Set(RE::Actor* a_actor, float a_value)
    {
        if (!Present()) return;
        Queue(a_actor, [a_value](RE::Actor* a) { SetLocal(a, a_value); });
    }
}
