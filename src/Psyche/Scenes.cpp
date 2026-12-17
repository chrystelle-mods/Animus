#include "Psyche/Scenes.h"

#include "Psyche/Bus.h"
#include "Psyche/Engine.h"

#include <Windows.h>

namespace Animus::Psyche::Scenes
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        struct Scene
        {
            std::vector<RE::FormID> actors;
            std::set<RE::FormID>    victims;
            Clock::time_point       started;
        };

        std::mutex                                    g_lock;
        std::vector<Scene>                            g_scenes;
        std::map<std::string, std::size_t>            g_keys;      // "source:thread" -> scene index
        std::unordered_map<RE::FormID, Clock::time_point> g_lastClimax;

        constexpr auto kClimaxWindow = std::chrono::seconds(6);

        std::set<std::string> g_adapted;  // frameworks presented by Framework Unifier ("sexlab", "ostim")

        std::string Key(const std::string& a_source, std::int32_t a_thread) { return a_source + ":" + std::to_string(a_thread); }

        Scene* FindByActor(RE::FormID a_id)
        {
            for (auto& s : g_scenes) {
                if (std::find(s.actors.begin(), s.actors.end(), a_id) != s.actors.end()) return &s;
            }
            return nullptr;
        }

        void Watchers(const Scene& a_scene, float a_amount)
        {
            if (!a_scene.victims.empty()) return;
            auto* pl = RE::ProcessLists::GetSingleton();
            if (!pl) return;
            std::vector<RE::Actor*> parts;
            for (auto id : a_scene.actors) {
                if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id)) parts.push_back(a);
            }
            if (parts.empty()) return;
            auto* eng = Engine::GetSingleton();
            for (auto& h : pl->highActorHandles) {
                auto w = h.get();
                if (!w || w->IsDead() || !w->Is3DLoaded()) continue;
                if (std::find(a_scene.actors.begin(), a_scene.actors.end(), w->GetFormID()) != a_scene.actors.end()) continue;
                float best = 0.0f;
                for (auto* p : parts) {
                    if (w->GetPosition().GetDistance(p->GetPosition()) > 1500.0f) continue;
                    best = std::max(best, eng->Attraction(w.get(), p));
                }
                if (best > 0.0f) eng->AddArousal(w.get(), a_amount * best);
            }
        }

        RE::FormID Aggressor(const Scene& a_scene)
        {
            for (auto id : a_scene.actors) {
                if (!a_scene.victims.contains(id)) return id;
            }
            return 0;
        }

        void Climax(RE::Actor* a_actor, bool a_victim)
        {
            const auto now = Clock::now();
            auto [it, fresh] = g_lastClimax.try_emplace(a_actor->GetFormID(), now);
            if (!fresh) {
                if (now - it->second < kClimaxWindow) return;
                it->second = now;
            }
            Engine::GetSingleton()->RegisterClimax(a_actor, !a_victim);
        }
    }

    void Init()
    {
        using AdaptedFn = bool (*)();
        const std::pair<const char*, const char*> dlls[] = { { "SexLabUtil.dll", "sexlab" }, { "OStim.dll", "ostim" } };
        for (const auto& [dll, source] : dlls) {
            auto* mod = ::GetModuleHandleA(dll);
            auto  fn  = mod ? reinterpret_cast<AdaptedFn>(::GetProcAddress(mod, "IsAdapted")) : nullptr;
            if (fn && fn()) {
                g_adapted.insert(source);
                logger::info("Scenes: {} is Framework Unifier's adapter; its scene events are ignored.", dll);
            }
        }
    }

    void Revert()
    {
        std::scoped_lock lk(g_lock);
        g_scenes.clear();
        g_keys.clear();
        g_lastClimax.clear();
    }

    // What a scene leaves between the people in it.
    void Remember(const std::vector<RE::FormID>& a_actors, const std::function<bool(RE::FormID)>& a_isVictim)
    {
        const bool forced = std::ranges::any_of(a_actors, a_isVictim);
        for (const auto id : a_actors) {
            auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!a || a->IsPlayerRef() || IsChildActor(a) || (forced && !a_isVictim(id))) continue;
            for (const auto other : a_actors) {
                auto* b = RE::TESForm::LookupByID<RE::Actor>(other);
                if (!b || other == id || IsChildActor(b) || (forced && a_isVictim(other))) continue;
                Reason r;
                r.weight = forced ? -0.9f : 0.1f;
                r.cause  = forced ? "victim" : "scene";
                Engine::GetSingleton()->AddDisposition(a, other, std::move(r));
            }
        }
    }

    void Report(const std::string& a_source, std::int32_t a_thread, Kind a_kind,
                const std::vector<RE::Actor*>& a_actors, const std::vector<RE::Actor*>& a_victims)
    {
        if (g_adapted.contains(a_source)) return;
        auto*                   eng = Engine::GetSingleton();
        std::vector<RE::FormID> ids;
        for (auto* a : a_actors) if (a) ids.push_back(a->GetFormID());
        std::set<RE::FormID> victims;
        for (auto* v : a_victims) if (v) victims.insert(v->GetFormID());

        std::scoped_lock lk(g_lock);
        const auto key = Key(a_source, a_thread);

        if (a_kind == Kind::Climax) {
            for (auto* a : a_actors) {
                if (!a) continue;
                const auto* s = FindByActor(a->GetFormID());
                Climax(a, s && s->victims.contains(a->GetFormID()));
            }
            return;
        }

        auto it = g_keys.find(key);
        if (a_kind == Kind::Update) {
            if (it == g_keys.end()) {
                Scene s{ ids, victims, Clock::now() };
                g_scenes.push_back(s);
                g_keys[key] = g_scenes.size() - 1;
                for (auto* a : a_actors) {
                    if (a && !victims.contains(a->GetFormID())) eng->AddArousal(a, 0.15f);
                }
                Watchers(s, 0.1f);
                logger::info("Scenes: {} started ({} actor(s), {} victim(s)).", key, ids.size(), victims.size());
            } else {
                auto& s = g_scenes[it->second];
                for (auto id : ids) {
                    if (std::find(s.actors.begin(), s.actors.end(), id) == s.actors.end()) s.actors.push_back(id);
                }
                s.victims.insert(victims.begin(), victims.end());
                Watchers(s, 0.03f);
            }
            return;
        }

        // End
        if (it == g_keys.end()) return;
        const std::size_t idx = it->second;
        const Scene       s   = g_scenes[idx];
        const RE::FormID  agg = Aggressor(s);
        for (auto id : s.actors) {
            auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!a) continue;
            if (s.victims.contains(id)) {
                eng->AddStress(a, 0.8f, agg, "victim");
            } else if (s.victims.empty() && !a->IsPlayerRef()) {
                eng->AddShift(a, 0.2f, -0.2f, 0.0f);
            }
        }
        Remember(s.actors, [&](RE::FormID id) { return s.victims.contains(id); });
        logger::info("Scenes: {} ended.", key);
        g_scenes.erase(g_scenes.begin() + static_cast<std::ptrdiff_t>(idx));
        for (auto k = g_keys.begin(); k != g_keys.end();) {
            if (k->second == idx) { k = g_keys.erase(k); continue; }
            if (k->second > idx) --k->second;
            ++k;
        }
    }

    void ReportOffscreen(std::vector<RE::Actor*> a_actors, RE::Actor* a_victim)
    {
        a_actors.push_back(a_victim);
        std::vector<RE::Actor*> actors;
        for (auto* a : a_actors) {
            if (!a) continue;
            if (a->IsChild()) return;
            if (std::find(actors.begin(), actors.end(), a) == actors.end()) actors.push_back(a);
        }
        if (actors.size() < 2) return;

        auto*       eng = Engine::GetSingleton();
        std::string ids;
        for (auto* a : actors) {
            if (a == a_victim) {
                eng->AddStress(a, 0.8f, (actors[0] == a ? actors[1] : actors[0])->GetFormID(), "victim");
            } else {
                eng->RegisterClimax(a);
                if (!a_victim && !a->IsPlayerRef()) eng->AddShift(a, 0.2f, -0.2f, 0.0f);
            }
            ids += std::format("{}{:08X}", ids.empty() ? "" : ",", a->GetFormID());
        }
        std::vector<RE::FormID> forms;
        for (auto* a : actors) forms.push_back(a->GetFormID());
        Remember(forms, [&](RE::FormID id) { return a_victim && id == a_victim->GetFormID(); });
        logger::info("Scenes: offscreen sex between {}; victim {:08X}.", ids, a_victim ? a_victim->GetFormID() : 0);
        SendModEvent("Animus_OnOffscreenSex", ids, 0.0f, a_victim);
    }

    bool IsInScene(RE::Actor* a_actor)
    {
        if (!a_actor) return false;
        std::scoped_lock lk(g_lock);
        return FindByActor(a_actor->GetFormID()) != nullptr;
    }

    std::vector<RE::FormID> Participants()
    {
        std::scoped_lock        lk(g_lock);
        std::vector<RE::FormID> out;
        for (const auto& s : g_scenes) out.insert(out.end(), s.actors.begin(), s.actors.end());
        return out;
    }

    bool IsVictim(RE::Actor* a_actor)
    {
        if (!a_actor) return false;
        std::scoped_lock lk(g_lock);
        const auto* s = FindByActor(a_actor->GetFormID());
        return s && s->victims.contains(a_actor->GetFormID());
    }

    void WriteLegacyOrgasmDate(RE::Actor* a_actor)
    {
        static const bool hasPapyrusUtil = ::GetModuleHandleA("PapyrusUtil.dll") != nullptr;
        if (!a_actor || !hasPapyrusUtil) return;
        auto handle = a_actor->CreateRefHandle();
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([handle]() {
                auto a  = handle.get();
                auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
                auto* cal = RE::Calendar::GetSingleton();
                if (!a || !vm || !cal) return;
                RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
                auto args = RE::MakeFunctionArguments(static_cast<RE::TESForm*>(a.get()), RE::BSFixedString("SLAroused.LastOrgasmDate"),
                                                      static_cast<float>(cal->GetCurrentGameTime()));
                vm->DispatchStaticCall("StorageUtil", "SetFloatValue", args, cb);
            });
        }
    }
}
