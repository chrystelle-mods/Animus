#include "Psyche/Engine.h"
#include "Psyche/Attitudes.h"
#include "Psyche/ExternalArousal.h"
#include "Psyche/Scenes.h"

#include "Psyche/Bus.h"
#include "Psyche/Definitions.h"
#include "Psyche/World.h"
#include "Settings.h"

#include <algorithm>
#include <cmath>

namespace Animus::Psyche
{
    namespace
    {
        constexpr float kLn2 = 0.69314718f;

        inline float F(const Facets& f, Facet x) { return f[static_cast<std::size_t>(x)]; }
        inline float HalfLife(float a_age, float a_half) { return a_age <= 0.0f ? 1.0f : std::exp(-kLn2 * a_age / a_half); }

        // Half-lives per mood dimension, in game hours (DESIGN §2.3).
        constexpr std::array<float, 3> kMoodHalfLife{ 72.0f, 6.0f, 168.0f };  // pleasure, activation, dominance
        constexpr float kTalkHalfLife = 4.0f;
        constexpr float kTalkStrength = 0.5f;  // how far a mood label pulls toward its target

        // Id entries drift back over long half-lives (addiction keeps a floor).
        float IdDrift(const IdEntry& e, float a_now)
        {
            const float age = std::max(0.0f, a_now - e.created);
            switch (e.kind) {
            case IdKind::Addiction: return 0.3f + 0.7f * HalfLife(age, 24.0f * 120.0f);
            case IdKind::Trauma:    return HalfLife(age, 24.0f * 180.0f);
            case IdKind::Grief:     return HalfLife(age, 24.0f * 90.0f);
            case IdKind::Grudge:    return HalfLife(age, 24.0f * 120.0f);
            case IdKind::Bond:      return HalfLife(age, 24.0f * 365.0f);
            default:                return 1.0f;
            }
        }

        float RankOf(RE::BGSRelationship* a_rel)
        {
            using L = RE::BGSRelationship::RELATIONSHIP_LEVEL;
            switch (a_rel->level.get()) {
            case L::kLover:        return 4.0f;
            case L::kAlly:         return 3.0f;
            case L::kConfidant:    return 2.0f;
            case L::kFriend:       return 1.0f;
            case L::kAcquaintance: return 0.0f;
            case L::kRival:        return -1.0f;
            case L::kFoe:          return -2.0f;
            case L::kEnemy:        return -3.0f;
            case L::kArchnemesis:  return -4.0f;
            default:               return 0.0f;
            }
        }

        // Does this Id entry aim at the given actor (the actor itself, its base, a faction it is in, its race)?
        bool TargetMatches(RE::FormID a_target, RE::Actor* a_actor)
        {
            if (!a_target || !a_actor) {
                return false;
            }
            if (a_actor->GetFormID() == a_target) {
                return true;
            }
            if (auto* base = a_actor->GetActorBase(); base && base->GetFormID() == a_target) {
                return true;
            }
            if (auto* race = a_actor->GetRace(); race && race->GetFormID() == a_target) {
                return true;
            }
            if (auto* fac = RE::TESForm::LookupByID<RE::TESFaction>(a_target)) {
                return a_actor->IsInFaction(fac);
            }
            return false;
        }

        float HealthRatio(RE::Actor* a)
        {
            auto* av = a ? a->AsActorValueOwner() : nullptr;
            if (!av) {
                return 1.0f;
            }
            const float max = av->GetPermanentActorValue(RE::ActorValue::kHealth);
            return max > 0.0f ? Clamp01(av->GetActorValue(RE::ActorValue::kHealth) / max) : 1.0f;
        }

        bool IsNaked(RE::Actor* a)
        {
            return a && !a->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kBody);
        }

        bool WearsRevealing(RE::Actor* a)
        {
            auto* armor = a ? a->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kBody) : nullptr;
            if (!armor) {
                return false;
            }
            bool found = false;
            armor->ForEachKeyword([&](RE::BGSKeyword* kw) {
                const std::string id = kw ? kw->GetFormEditorID() : "";
                if (id == "EroticArmor" || id.starts_with("SLA_Armor")) {
                    found = true;
                    return RE::BSContainer::ForEachResult::kStop;
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return found;
        }

        bool IsPotentialSpouse(RE::Actor* a)
        {
            static RE::TESFaction* faction = RE::TESForm::LookupByID<RE::TESFaction>(0x00019809);  // PotentialMarriageFaction
            return faction && a && a->IsInFaction(faction);
        }

        float LastMorning(float a_now)
        {
            return std::floor((a_now - 6.0f) / 24.0f) * 24.0f + 6.0f;
        }
    }

    Engine* Engine::GetSingleton()
    {
        static Engine e;
        return &e;
    }

    // ------------------------------------------------------------------ state

    ActorState* Engine::Find(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return nullptr;
        }
        auto it = _states.find(a_actor->GetFormID());
        return it == _states.end() ? nullptr : &it->second;
    }

    ActorState& Engine::Touch(RE::Actor* a_actor)
    {
        auto& st = _states[a_actor->GetFormID()];
        if (!st.seeded) {
            st.seeded = true;
            if (!a_actor->IsPlayerRef()) {
                const auto p   = PersonalityStore::GetSingleton()->Get(a_actor);
                const float now = NowHours();
                for (const auto& seed : p.seeds) {
                    const bool have = std::any_of(st.id.begin(), st.id.end(), [&](const IdEntry& x) {
                        return x.kind == seed.kind && x.target == seed.target && Normalize(x.substance) == Normalize(seed.substance);
                    });
                    if (have) continue;
                    IdEntry e;
                    e.kind       = seed.kind;
                    e.target     = seed.target;
                    e.substance  = seed.substance;
                    e.strength   = seed.strength;
                    e.visibility = seed.visibility;
                    e.created    = now - 24.0f * 365.0f;
                    e.seeded     = true;
                    st.id.push_back(e);
                }
            }
            st.worldCursor = WorldLog::GetSingleton()->LastId();
        }
        ApplyWorld(a_actor, st);
        return st;
    }

    bool Engine::HasState(RE::Actor* a_actor)
    {
        std::scoped_lock lk(_lock);
        return Find(a_actor) != nullptr;
    }

    std::vector<RE::FormID> Engine::TrackedActors()
    {
        std::scoped_lock        lk(_lock);
        std::vector<RE::FormID> out;
        out.reserve(_states.size());
        for (auto& [id, st] : _states) out.push_back(id);
        return out;
    }

    // ------------------------------------------------------------------ world events (read lazily)

    void Engine::ApplyWorld(RE::Actor* a_actor, ActorState& a_st)
    {
        if (a_actor->IsPlayerRef()) {
            a_st.worldCursor = WorldLog::GetSingleton()->LastId();
            return;
        }
        auto events = WorldLog::GetSingleton()->Since(a_st.worldCursor);
        if (events.empty()) {
            return;
        }
        a_st.worldCursor  = events.back().id;
        const auto p      = PersonalityStore::GetSingleton()->Get(a_actor);
        auto*      home   = a_actor->GetEditorLocation();
        auto*      base   = a_actor->GetActorBase();
        const float scale = 1.0f;
        const float sent  = 1.0f + 0.5f * F(p.facets, Facet::Sentimentality);
        const float fear  = 1.0f + 0.5f * F(p.facets, Facet::Fearfulness);

        for (const auto& e : events) {
            auto* where = RE::TESForm::LookupByID<RE::BGSLocation>(e.location);
            const bool resident = where && home && LocationWithin(home, where);
            switch (e.type) {
            case WorldEventType::Death:
                {
                    auto* victim = RE::TESForm::LookupByID<RE::TESNPC>(e.subject);
                    if (!victim || victim == base) break;
                    auto* rel  = base ? RE::BGSRelationship::GetRelationship(base, victim) : nullptr;
                    if (!rel && base) rel = RE::BGSRelationship::GetRelationship(victim, base);
                    const float rank = rel ? RankOf(rel) : -99.0f;
                    if (rank >= 3.0f) {
                        a_st.shifts.push_back({ e.time, -0.6f * sent * scale, 0.2f * scale, -0.2f * scale });
                        IdEntry g;
                        g.kind = IdKind::Grief; g.target = e.subject; g.strength = Clamp01(0.6f * sent);
                        g.visibility = Visibility::Close; g.created = e.time;
                        g.cause = "death"; g.memory = MemoryState::Waiting;
                        a_st.id.push_back(g);
                        if (e.causeKnown && e.cause) {
                            IdEntry gr;
                            gr.kind = IdKind::Grudge; gr.target = e.cause; gr.strength = 0.7f;
                            gr.visibility = Visibility::Public; gr.created = e.time;
                            gr.cause = "killed"; gr.other = e.subject; gr.memory = MemoryState::Waiting;
                            a_st.id.push_back(gr);
                        }
                    } else if (rank >= 1.0f) {
                        a_st.shifts.push_back({ e.time, -0.4f * sent * scale, 0.1f * scale, 0.0f });
                    } else if (rank > -50.0f && rank >= 0.0f) {
                        a_st.shifts.push_back({ e.time, -0.15f * sent * scale, 0.0f, 0.0f });
                    } else if (rank > -50.0f && rank < 0.0f) {
                        a_st.shifts.push_back({ e.time, 0.1f * scale, 0.0f, 0.05f * scale });
                    } else if (resident) {
                        a_st.shifts.push_back({ e.time, -0.1f * sent * scale, 0.0f, 0.0f });
                    }
                    break;
                }
            case WorldEventType::DragonAttack:
                if (resident) {
                    a_st.shifts.push_back({ e.time, -0.3f * scale * e.strength, 0.4f * fear * scale * e.strength, -0.3f * fear * scale * e.strength });
                }
                break;
            case WorldEventType::Victory:
                if (resident) {
                    a_st.shifts.push_back({ e.time, 0.25f * e.strength, 0.1f * e.strength, 0.15f * e.strength });
                }
                break;
            case WorldEventType::Battle:
            case WorldEventType::QuestOutcome:
                if (resident) {
                    auto* losing = RE::TESForm::LookupByID<RE::TESFaction>(e.subject);
                    const float side = losing && a_actor->IsInFaction(losing) ? 2.0f : 1.0f;
                    a_st.shifts.push_back({ e.time, -0.2f * side * scale * e.strength, 0.2f * scale * e.strength, -0.2f * side * scale * e.strength });
                }
                break;
            }
        }
    }

    // ------------------------------------------------------------------ levels

    float Engine::LevelLocked(const ActorState& a_st, std::string_view a_substance, float a_now) const
    {
        const auto* sub = Definitions::GetSingleton()->FindSubstance(a_substance);
        auto        it  = a_st.uses.find(Normalize(a_substance));
        if (!sub || it == a_st.uses.end()) {
            return 0.0f;
        }
        float sum = 0.0f;
        for (const auto& u : it->second) {
            const float age = a_now - u.time;
            if (age >= 0.0f && age < sub->windowHours) {
                sum += u.potency * (1.0f - age / sub->windowHours);
            }
        }
        for (const auto& e : a_st.id) {
            if (e.kind == IdKind::Addiction && Normalize(e.substance) == sub->name) {
                sum *= 1.0f + 0.5f * e.strength * IdDrift(e, a_now);  // sensitization
            }
        }
        return Clamp01(sum / (2.0f * sub->threshold));
    }

    float Engine::StressLocked(RE::Actor*, const ActorState& a_st, const Facets& a_base, float a_now) const
    {
        if (a_st.stressAmount <= 0.0f) {
            return 0.0f;
        }
        const float half = 24.0f * (1.0f + 0.5f * std::max(0.0f, F(a_base, Facet::Anxiety)));
        return Clamp01(a_st.stressAmount * HalfLife(a_now - a_st.stressTime, half));
    }

    float Engine::CombatLocked(const ActorState& a_st, float a_now) const
    {
        return Clamp01(a_st.combatIntensity * HalfLife(a_now - a_st.combatTime, 0.15f));
    }

    float Engine::IdActivation(const IdEntry& e, const ActorState& a_st, float a_now, RE::Actor* a_target) const
    {
        const float s     = e.strength * IdDrift(e, a_now);
        const float spike = e.triggerSize * HalfLife(a_now - e.lastTriggered, 2.0f);
        switch (e.kind) {
        case IdKind::Addiction:
            {
                float last = -1000.0f;
                if (auto it = a_st.uses.find(Normalize(e.substance)); it != a_st.uses.end() && !it->second.empty()) {
                    last = it->second.back().time;
                }
                const float since = a_now - last;
                return std::min(1.5f, s * (0.3f + 0.7f * std::min(1.0f, since / 48.0f)) + spike);
            }
        case IdKind::Trauma:
            return 0.1f * s + spike;
        case IdKind::Grief:
            return 0.3f * s + spike;
        case IdKind::Grudge:
        case IdKind::Bond:
            if (a_target) {
                return TargetMatches(e.target, a_target) ? s + spike : 0.0f;
            }
            return 0.3f * s + spike;
        default:
            return 0.0f;
        }
    }

    // ------------------------------------------------------------------ facets and mood

    Facets Engine::EffectiveLocked(RE::Actor* a_actor, ActorState* a_st, const Personality& a_p, bool a_baseline, float a_now) const
    {
        Facets f = a_p.facets;
        if (a_baseline || !a_st) {
            return f;
        }
        auto apply = [&](const Substance* sub, float level) {
            if (!sub || level <= 0.001f) return;
            for (const auto& off : sub->offsets) {
                float v = off.base;
                for (auto [facet, k] : off.terms) {
                    v += k * F(a_p.facets, facet);
                }
                f[static_cast<std::size_t>(off.facet)] += v * level;
            }
        };
        auto* defs = Definitions::GetSingleton();
        for (const auto& [name, uses] : a_st->uses) {
            apply(defs->FindSubstance(name), LevelLocked(*a_st, name, a_now));
        }
        apply(defs->FindSubstance("combat"), CombatLocked(*a_st, a_now));
        apply(defs->FindSubstance("stress"), StressLocked(a_actor, *a_st, a_p.facets, a_now));
        for (auto& x : f) {
            x = Clamp1(x);
        }
        return f;
    }

    Mood Engine::MoodLocked(RE::Actor* a_actor, ActorState* a_st, const Personality& a_p, bool a_baseline, float a_now)
    {
        const auto& b = a_p.facets;
        Mood        m;
        m.pleasure   = 0.3f * F(b, Facet::Liveliness) + 0.2f * F(b, Facet::SocialSelfEsteem) + 0.15f * F(b, Facet::Forgivingness) - 0.3f * F(b, Facet::Anxiety);
        m.activation = 0.3f * F(b, Facet::Anxiety) + 0.2f * F(b, Facet::Liveliness) - 0.25f * F(b, Facet::Patience);
        m.dominance  = 0.3f * F(b, Facet::SocialBoldness) + 0.2f * F(b, Facet::SocialSelfEsteem) - 0.3f * F(b, Facet::Fearfulness) - 0.15f * F(b, Facet::Dependence);
        if (!a_st) {
            return m;
        }
        std::array<float, 3> idShift{ 0.0f, 0.0f, 0.0f };
        for (const auto& e : a_st->id) {
            const float s = e.strength * IdDrift(e, a_now);
            switch (e.kind) {
            case IdKind::Grief:  idShift[0] -= 0.4f * s; break;
            case IdKind::Trauma: idShift[0] -= 0.15f * s; idShift[2] -= 0.25f * s; idShift[1] += 0.2f * s; break;
            case IdKind::Bond:   idShift[0] += 0.1f * s; break;
            default: break;
            }
        }
        if (a_baseline) {
            m.pleasure   = Clamp1(m.pleasure + std::tanh(idShift[0]));
            m.activation = Clamp1(m.activation + std::tanh(idShift[1]));
            m.dominance  = Clamp1(m.dominance + std::tanh(idShift[2]));
            return m;
        }
        const bool  loaded    = a_actor && a_actor->Is3DLoaded();
        const float lastSleep = loaded ? a_st->lastSleep : std::max(a_st->lastSleep, LastMorning(a_now));
        const float stress    = StressLocked(a_actor, *a_st, b, a_now);
        bool        disturbed = stress > 0.3f;
        for (const auto& e : a_st->id) {
            if (e.kind == IdKind::Trauma && e.strength * IdDrift(e, a_now) > 0.5f) disturbed = true;
        }
        const float anx       = std::max(0.0f, F(b, Facet::Anxiety));
        const float resilience = Clamp01((F(b, Facet::Liveliness) + F(b, Facet::SocialSelfEsteem)) / 2.0f);
        std::array<float, 3> sum{ 0.0f, 0.0f, 0.0f };
        for (const auto& s : a_st->shifts) {
            const float age   = a_now - s.time;
            const bool  slept = lastSleep > s.time;
            const std::array<float, 3> v{ s.p, s.a, s.d };
            for (std::size_t d = 0; d < 3; ++d) {
                if (v[d] == 0.0f) continue;
                float half = kMoodHalfLife[d] * (1.0f - 0.2f * resilience);
                if (v[d] < 0.0f && d != 1) half *= 1.5f * (1.0f + 0.5f * anx);
                float c = v[d] * HalfLife(age, half);
                if (slept) c *= disturbed ? 0.8f : (d == 2 ? 0.5f : 0.3f);
                sum[d] += c;
            }
        }
        // Soft cap: room left toward the end the shift pushes at, so values approach but never pin at ±1.
        const auto cap = [](float a_rest, float a_dev) {
            const float room = a_dev >= 0.0f ? 1.0f - a_rest : 1.0f + a_rest;
            return Clamp1(a_rest + room * std::tanh(a_dev));
        };
        m.pleasure   = cap(m.pleasure, sum[0] + idShift[0]);
        m.activation = cap(m.activation, sum[1] + idShift[1] + 0.5f * CombatLocked(*a_st, a_now) + 0.4f * stress);
        m.dominance  = cap(m.dominance, sum[2] + idShift[2] - 0.3f * stress);
        // SkyrimNet's label counts only for what the rest of the mood doesn't already explain.
        if (!BackgroundMood::Active()) {
            const float fade = kTalkStrength * HalfLife(a_now - a_st->talkTime, kTalkHalfLife);
            for (const auto d : { MoodDim::Pleasure, MoodDim::Activation, MoodDim::Dominance }) {
                const float target = a_st->talkMood.Get(d);
                const float gap    = target - m.Get(d);
                if (target * gap > 0.0f) m.Ref(d) = Clamp1(m.Get(d) + fade * gap);
            }
        }
        return m;
    }

    Facets Engine::EffectiveFacets(RE::Actor* a_actor, bool a_baseline)
    {
        const auto       p = PersonalityStore::GetSingleton()->Get(a_actor);
        std::scoped_lock lk(_lock);
        return EffectiveLocked(a_actor, Find(a_actor), p, a_baseline, NowHours());
    }

    Mood Engine::GetMood(RE::Actor* a_actor, bool a_baseline)
    {
        const auto       p = PersonalityStore::GetSingleton()->Get(a_actor);
        std::scoped_lock lk(_lock);
        auto*            st = Find(a_actor);
        if (st) {
            ApplyWorld(a_actor, *st);
        }
        return MoodLocked(a_actor, st, p, a_baseline, NowHours());
    }

    Mood Engine::RestingMood(RE::Actor* a_actor)
    {
        const auto p = PersonalityStore::GetSingleton()->Get(a_actor);
        std::scoped_lock lk(_lock);
        return MoodLocked(a_actor, nullptr, p, true, NowHours());
    }

    float Engine::SubstanceLevel(RE::Actor* a_actor, std::string_view a_substance)
    {
        std::scoped_lock lk(_lock);
        auto*            st = Find(a_actor);
        return st ? LevelLocked(*st, a_substance, NowHours()) : 0.0f;
    }

    void Engine::RecentUse(RE::Actor* a_actor, std::string_view a_substance, float& a_potency, std::uint32_t& a_days)
    {
        a_potency = 0.0f;
        a_days    = 0;
        const auto* sub = Definitions::GetSingleton()->FindSubstance(a_substance);
        if (!sub) return;
        std::scoped_lock lk(_lock);
        auto*            st = Find(a_actor);
        if (!st) return;
        auto it = st->uses.find(sub->name);
        if (it == st->uses.end()) return;
        const float now     = NowHours();
        float       lastDay = -1000.0f;
        for (const auto& u : it->second) {
            if (now - u.time > 24.0f * 7.0f) continue;
            a_potency += u.potency;
            if (u.time - lastDay > 12.0f) { ++a_days; lastDay = u.time; }
        }
    }

    bool Engine::IsIntoxicated(RE::Actor* a_actor)
    {
        std::scoped_lock lk(_lock);
        auto*            st = Find(a_actor);
        if (!st) return false;
        const float now = NowHours();
        for (const auto& [name, uses] : st->uses) {
            const auto* sub = Definitions::GetSingleton()->FindSubstance(name);
            if (sub && sub->inebriating && LevelLocked(*st, name, now) >= 0.4f) return true;
        }
        return false;
    }

    float Engine::Stress(RE::Actor* a_actor)
    {
        const auto       p = PersonalityStore::GetSingleton()->Get(a_actor);
        std::scoped_lock lk(_lock);
        auto*            st = Find(a_actor);
        return st ? StressLocked(a_actor, *st, p.facets, NowHours()) : 0.0f;
    }

    bool Engine::IsTriggered(RE::Actor* a_actor)
    {
        std::scoped_lock lk(_lock);
        auto*            st = Find(a_actor);
        if (!st) return false;
        const float now = NowHours();
        return std::any_of(st->id.begin(), st->id.end(), [&](const IdEntry& e) {
            return e.triggerSize * HalfLife(now - e.lastTriggered, 2.0f) > 0.2f;
        });
    }

    std::vector<IdEntry> Engine::IdEntries(RE::Actor* a_actor)
    {
        std::scoped_lock lk(_lock);
        auto*            st = Find(a_actor);
        if (!st) {
            if (!a_actor || a_actor->IsPlayerRef()) return {};
            st = &Touch(a_actor);
        }
        return st->id;
    }

    std::vector<Shift> Engine::ActiveShifts(RE::Actor* a_actor)
    {
        std::scoped_lock lk(_lock);
        auto*            st = Find(a_actor);
        return st ? st->shifts : std::vector<Shift>{};
    }

    float Engine::LastSleep(RE::Actor* a_actor)
    {
        std::scoped_lock lk(_lock);
        auto*            st = Find(a_actor);
        return st ? st->lastSleep : -1000.0f;
    }

    void Engine::ProbeCombat(RE::Actor* a_actor, float& a_lowHealthTime, RE::FormID& a_lastAttacker)
    {
        std::scoped_lock lk(_lock);
        if (auto* st = Find(a_actor)) {
            a_lowHealthTime = st->lowHealthTime;
            a_lastAttacker  = st->lastAttacker;
        }
    }

    // ------------------------------------------------------------------ romance and arousal

    bool Engine::MaleAnatomy(RE::Actor* a_actor)
    {
        auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base) return false;
        const bool male = base->GetSex() == RE::SEX::kMale;
        if (!Settings::Psyche().useBodyGender) {
            return male;
        }
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (auto* sos = dh ? dh->LookupForm<RE::TESFaction>(0x00AFF8, "Schlongs of Skyrim.esp") : nullptr) {
            return a_actor->IsInFaction(sos);
        }
        auto* gentified   = dh ? dh->LookupForm<RE::BGSListForm>(0xE00, "TheNewGentleman.esp") : nullptr;
        auto* ungentified = dh ? dh->LookupForm<RE::BGSListForm>(0xE01, "TheNewGentleman.esp") : nullptr;
        if (gentified || ungentified) {
            if (male) {
                return !(ungentified && (ungentified->HasForm(base) || ungentified->HasForm(a_actor)));
            }
            return gentified && (gentified->HasForm(base) || gentified->HasForm(a_actor));
        }
        return male;
    }

    float Engine::RelationshipRank(RE::Actor* a_actor, RE::Actor* a_other)
    {
        auto* a = a_actor ? a_actor->GetActorBase() : nullptr;
        auto* b = a_other ? a_other->GetActorBase() : nullptr;
        if (!a || !b) return 0.0f;
        auto* rel = RE::BGSRelationship::GetRelationship(a, b);
        if (!rel) rel = RE::BGSRelationship::GetRelationship(b, a);
        return rel ? RankOf(rel) : 0.0f;
    }

    bool IsChildActor(RE::Actor* a_actor)
    {
        if (!a_actor) return false;
        const auto named = [](const char* a_text) {
            std::string s = a_text ? a_text : "";
            std::ranges::transform(s, s.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            return s.find("child") != std::string::npos;
        };
        const auto* race = a_actor->GetRace();
        return a_actor->IsChild() || (race && (race->IsChildRace() || named(race->GetName()) || named(race->GetFormEditorID())));
    }

    float Engine::Attraction(RE::Actor* a_actor, RE::Actor* a_target, bool a_romantic)
    {
        if (IsChildActor(a_actor) || IsChildActor(a_target)) return 0.0f;
        if (!a_actor || !a_target) return 0.0f;
        const auto p = PersonalityStore::GetSingleton()->Get(a_actor);
        float men   = a_romantic ? p.sex.romanticMen : p.sex.attractMen;
        float women = a_romantic ? p.sex.romanticWomen : p.sex.attractWomen;
        {
            std::scoped_lock lk(_lock);
            if (auto* st = Find(a_actor); st && st->genderPreference >= 0) {
                men   = (st->genderPreference == 0 || st->genderPreference == 2) ? 1.0f : 0.0f;
                women = (st->genderPreference == 1 || st->genderPreference == 2) ? 1.0f : 0.0f;
            }
        }
        auto* tbase = a_target->GetActorBase();
        const bool female = tbase && tbase->GetSex() == RE::SEX::kFemale;
        float att = female ? women : men;
        if (female && Settings::Psyche().useBodyGender && MaleAnatomy(a_target)) {
            att = std::max(women, men);
        }
        if (a_target->IsPlayerRef() && Attitudes::SpousesTowardPlayer() && IsPotentialSpouse(a_actor)) {
            att = std::max(att, 0.7f);
        }
        return Clamp01(att);
    }

    float Engine::LibidoLocked(ActorState* a_st, const Personality& a_p) const
    {
        float lib = (a_st && a_st->libidoOverride >= 0.0f) ? a_st->libidoOverride : a_p.sex.libido;
        return Clamp01(lib * Attitudes::LibidoMultiplier());
    }

    float Engine::Libido(RE::Actor* a_actor)
    {
        if (IsChildActor(a_actor)) return 0.0f;
        const auto       p = PersonalityStore::GetSingleton()->Get(a_actor);
        std::scoped_lock lk(_lock);
        return LibidoLocked(Find(a_actor), p);
    }

    float Engine::ArousalLocked(RE::Actor* a_actor, ActorState* a_st, const Personality& a_p, float a_now) const
    {
        if (IsChildActor(a_actor)) return 0.0f;
        const float lib       = LibidoLocked(a_st, a_p);
        const float sinceDays = a_st ? (a_now - a_st->lastClimax) / 24.0f : 3.0f;
        float       baseline  = 0.5f * lib + lib * std::min(0.3f, std::max(0.0f, sinceDays) * 0.05f);
        if (!a_st || a_st->arousal < 0.0f) {
            return Clamp01(baseline);
        }
        if (a_st->arousalLocked) {
            return Clamp01(a_st->arousal);
        }
        const float k = HalfLife(a_now - a_st->arousalTime, 1.0f);
        (void)a_actor;
        return Clamp01(baseline + (a_st->arousal - baseline) * k);
    }

    float Engine::Arousal(RE::Actor* a_actor)
    {
        if (IsChildActor(a_actor)) return 0.0f;
        if (float ext; ExternalArousal::Cached(a_actor, ext)) {
            return ext;
        }
        const auto       p = PersonalityStore::GetSingleton()->Get(a_actor);
        std::scoped_lock lk(_lock);
        auto*            st  = Find(a_actor);
        const float      now = NowHours();
        float            a   = ArousalLocked(a_actor, st, p, now);
        const Mood       m   = MoodLocked(a_actor, st, p, false, now);
        a *= 1.0f + 0.3f * std::min(0.0f, m.pleasure) + 0.3f * std::min(0.0f, m.dominance);
        return Clamp01(a + EffectsLocked(st, now) / 100.0f);
    }

    float Engine::Interest(RE::Actor* a_actor, RE::Actor* a_target)
    {
        if (!a_actor || !a_target || a_actor == a_target) return 0.0f;
        if (a_target->IsPlayerRef() && !Attitudes::AllowedTowardPlayer(a_actor)) return 0.0f;
        const float att  = Attraction(a_actor, a_target, true);
        if (att <= 0.0f) return 0.0f;
        const float rank = RelationshipRank(a_actor, a_target);
        float       bond = 0.0f, grudge = 0.0f;
        {
            std::scoped_lock lk(_lock);
            if (auto* st = Find(a_actor)) {
                const float now = NowHours();
                for (const auto& e : st->id) {
                    if (e.kind == IdKind::Bond) bond += IdActivation(e, *st, now, a_target);
                    if (e.kind == IdKind::Grudge) grudge += IdActivation(e, *st, now, a_target);
                }
            }
        }
        const float arousal = Arousal(a_actor);
        const float drink   = SubstanceLevel(a_actor, "alcohol");
        const Mood  m       = GetMood(a_actor);
        const float v = 0.3f + 0.25f * std::max(0.0f, rank) / 4.0f + 0.25f * bond + 0.2f * arousal + 0.1f * drink + 0.1f * m.pleasure - 0.5f * grudge;
        return Clamp01(att * v * (a_target->IsPlayerRef() ? Attitudes::InterestTowardPlayerRatio() : 1.0f));
    }

    // ------------------------------------------------------------------ vectors

    float Engine::Vector(RE::Actor* a_actor, std::string_view a_vector, RE::Actor* a_target, bool a_baseline,
                         std::vector<std::pair<std::string, float>>* a_breakdown)
    {
        const auto* def = Definitions::GetSingleton()->FindVector(a_vector);
        if (!def || !a_actor) {
            return 50.0f;
        }
        if (const auto v = Normalize(a_vector); (v == "arousal" || v == "approach") && (IsChildActor(a_actor) || IsChildActor(a_target))) {
            return 0.0f;
        }
        if (!def->target) {
            a_target = nullptr;
        }
        const auto  p     = PersonalityStore::GetSingleton()->Get(a_actor);
        const float now   = NowHours();
        Facets      eff;
        Mood        mood;
        ActorState  snap;
        float       stress = 0.0f, combat = 0.0f, arousal = 0.0f;
        std::unordered_map<std::string, float> levels;
        {
            std::scoped_lock lk(_lock);
            auto*            st = Find(a_actor);
            if (st) ApplyWorld(a_actor, *st);
            eff  = EffectiveLocked(a_actor, st, p, a_baseline, now);
            mood = MoodLocked(a_actor, st, p, a_baseline, now);
            if (st) {
                snap = *st;
                if (!a_baseline) {
                    stress = StressLocked(a_actor, *st, p.facets, now);
                    combat = CombatLocked(*st, now);
                    for (const auto& [name, u] : st->uses) levels[name] = LevelLocked(*st, name, now);
                }
            }
            arousal = ArousalLocked(a_actor, st, p, now);
        }
        auto& patience = eff[static_cast<std::size_t>(Facet::Patience)];
        patience = Attitudes::Patience(a_actor, patience, a_target && a_target->IsPlayerRef());

        auto input = [&](const std::string& key) -> float {
            const auto dot = key.find('.');
            const std::string head = Normalize(dot == std::string::npos ? key : key.substr(0, dot));
            const std::string tail = dot == std::string::npos ? std::string() : key.substr(dot + 1);
            if (head == "bias") return 1.0f;
            if (head == "facet") { auto f = ParseFacet(tail); return f ? eff[static_cast<std::size_t>(*f)] : 0.0f; }
            if (head == "factor") { auto i = ParseFactor(tail); return i ? FactorOf(eff, *i) : 0.0f; }
            if (head == "mood") { auto d = ParseMood(tail); return d ? mood.Get(*d) : 0.0f; }
            if (head == "acute") { auto it = levels.find(Normalize(tail)); return it == levels.end() ? 0.0f : it->second; }
            if (head == "player") {
                // The Dragonborn attitudes while the player is close, for untargeted vectors (flee).
                auto* pc = RE::PlayerCharacter::GetSingleton();
                if (!pc || pc == a_actor || pc->GetPosition().GetDistance(a_actor->GetPosition()) > 1500.0f) return 0.0f;
                const auto r = Attitudes::TowardDragonborn(a_actor);
                const auto t = Normalize(tail);
                return t == "reverent" ? r.reverent : t == "fearful" ? r.fearful : t == "contemptuous" ? r.contemptuous : 0.0f;
            }
            if (head == "stress") return stress;
            if (head == "combat") return combat;
            if (head == "arousal") return arousal;
            if (head == "sex") {
                const auto t = Normalize(tail);
                if (t == "libido") return Libido(a_actor);
                if (t == "exhibitionist") return p.sex.exhibitionist ? 1.0f : 0.0f;
                if (t == "voyeur") return p.sex.voyeur ? 1.0f : 0.0f;
                if (t == "dominant") return p.sex.dominant ? 1.0f : 0.0f;
                if (t == "submissive") return p.sex.submissive ? 1.0f : 0.0f;
                if (t == "monogamous") return p.sex.monogamous ? 1.0f : 0.0f;
                return 0.0f;
            }
            if (head == "id") {
                const auto colon = tail.find(':');
                auto kind = ParseIdKind(colon == std::string::npos ? tail : tail.substr(0, colon));
                const std::string sub = colon == std::string::npos ? std::string() : Normalize(tail.substr(colon + 1));
                if (!kind) return 0.0f;
                float sum = 0.0f;
                for (const auto& e : snap.id) {
                    if (e.kind != *kind) continue;
                    if (!sub.empty() && Normalize(e.substance) != sub) continue;
                    sum += IdActivation(e, snap, now, a_target);
                }
                return a_baseline ? std::min(sum, 0.5f) : sum;
            }
            if (head == "target") {
                if (!a_target) return 0.0f;
                const auto t = Normalize(tail);
                if (t == "relationship") return RelationshipRank(a_actor, a_target) / 4.0f;
                if (t == "interest") return Interest(a_actor, a_target);
                if (t == "attraction") return Attraction(a_actor, a_target);
                if (t == "player") return a_target->IsPlayerRef() ? 1.0f : 0.0f;
                if (t == "drunk") return SubstanceLevel(a_target, "alcohol");
                if (t == "intoxicated") return IsIntoxicated(a_target) ? 1.0f : 0.0f;
                if (t == "naked") return IsNaked(a_target) ? 1.0f : 0.0f;
                if (t == "revealing") return (IsNaked(a_target) || WearsRevealing(a_target)) ? 1.0f : 0.0f;
                if (t == "hurt") return 1.0f - HealthRatio(a_target);
                if (t == "armed") return a_target->IsWeaponDrawn() ? 1.0f : 0.0f;
                if (t == "aroused") return Arousal(a_target);
                if (t == "outsider") return Attitudes::Outsider(a_actor, a_target);
                if (t == "reverent" || t == "fearful" || t == "contemptuous") {
                    if (!a_target->IsPlayerRef()) return 0.0f;
                    const auto r = Attitudes::TowardDragonborn(a_actor);
                    return t == "reverent" ? r.reverent : t == "fearful" ? r.fearful : r.contemptuous;
                }
                if (t == "trauma") {
                    float sum = 0.0f;
                    for (const auto& e : snap.id) {
                        if (e.kind == IdKind::Trauma && e.target && TargetMatches(e.target, a_target)) {
                            sum += e.strength * IdDrift(e, now) + e.triggerSize * HalfLife(now - e.lastTriggered, 2.0f);
                        }
                    }
                    return sum;
                }
                if (t == "grudge" || t == "bond") {
                    const auto k = t == "grudge" ? IdKind::Grudge : IdKind::Bond;
                    float sum = 0.0f;
                    for (const auto& e : snap.id) if (e.kind == k) sum += IdActivation(e, snap, now, a_target);
                    return sum;
                }
                return 0.0f;
            }
            return 0.0f;
        };

        float raw = 0.0f;
        for (const auto& [key, w] : def->inputs) {
            const float c = w * input(key);
            raw += c;
            if (a_breakdown && std::abs(c) > 0.0001f) {
                a_breakdown->emplace_back(key, c);
            }
        }
        float value = 50.0f + 50.0f * std::tanh(raw);
        if (def->gate == "attraction") {
            float gate = 0.0f;
            if (a_target) {
                gate = Attraction(a_actor, a_target);
                if (a_target->IsPlayerRef() && !Attitudes::AllowedTowardPlayer(a_actor)) gate = 0.0f;
            } else {
                gate = std::max(p.sex.attractMen, p.sex.attractWomen);
            }
            value *= gate;
            if (a_breakdown) a_breakdown->emplace_back("gate.attraction", gate);
        }
        if (a_breakdown) {
            std::sort(a_breakdown->begin(), a_breakdown->end(), [](auto& x, auto& y) { return std::abs(x.second) > std::abs(y.second); });
        }
        return std::clamp(value, 0.0f, 100.0f);
    }

    // ------------------------------------------------------------------ writes

    void Engine::NotifyUse(RE::Actor* a_actor, std::string_view a_substance, float a_amount)
    {
        if (!a_actor || a_amount <= 0.0f) return;
        const auto* sub = Definitions::GetSingleton()->FindSubstance(a_substance);
        if (!sub) {
            logger::warn("Psyche: NotifyUse: unknown substance '{}'.", a_substance);
            return;
        }
        const float now = NowHours();
        bool        created = false;
        {
            std::scoped_lock lk(_lock);
            auto&            st   = Touch(a_actor);
            auto&            uses = st.uses[sub->name];
            const float      before = LevelLocked(st, sub->name, now);
            uses.push_back({ now, a_amount });
            std::erase_if(uses, [now](const Use& u) { return now - u.time > 24.0f * 7.0f; });
            const float after = LevelLocked(st, sub->name, now);
            if (before < 0.4f && after >= 0.4f && sub->inebriating) {
                SendModEvent("Animus_OnAcuteStart", sub->name, after * 100.0f, a_actor);
            }
            // Addiction forms from steady use over days, never one night.
            float week = 0.0f;
            std::uint32_t days = 0;
            float lastDay = -1000.0f;
            for (const auto& u : uses) {
                week += u.potency;
                if (u.time - lastDay > 12.0f) { ++days; lastDay = u.time; }
            }
            auto it = std::find_if(st.id.begin(), st.id.end(), [&](const IdEntry& e) {
                return e.kind == IdKind::Addiction && Normalize(e.substance) == sub->name;
            });
            if (it != st.id.end()) {
                it->strength = Clamp01(it->strength + 0.01f * a_amount);
            } else if (week >= 8.0f * sub->threshold && days >= 4) {
                IdEntry e;
                e.kind = IdKind::Addiction; e.substance = sub->name; e.strength = 0.4f;
                e.visibility = Visibility::Close; e.created = now;
                st.id.push_back(e);
                created = true;
            }
        }
        SendModEvent("Animus_OnUse", sub->name, a_amount, a_actor);
        if (created) {
            SendModEvent("Animus_OnIdCreated", "addiction", 40.0f, a_actor);
        }
    }

    void Engine::AddShift(RE::Actor* a_actor, float a_p, float a_a, float a_d, float a_time)
    {
        if (!a_actor || a_actor->IsPlayerRef()) return;
        std::scoped_lock lk(_lock);
        Touch(a_actor).shifts.push_back({ a_time > 0.0f ? a_time : NowHours(), a_p, a_a, a_d });
    }

    void Engine::SetTalkMood(RE::Actor* a_actor, const Mood& a_target)
    {
        if (!a_actor || a_actor->IsPlayerRef()) return;
        std::scoped_lock lk(_lock);
        auto&            st = Touch(a_actor);
        st.talkMood = a_target;
        st.talkTime = NowHours();
        st.talkLive = true;
    }

    void Engine::EndTalkMood(RE::Actor* a_actor)
    {
        std::scoped_lock lk(_lock);
        if (auto* st = Find(a_actor)) st->talkLive = false;
    }

    void Engine::RenewTalkMood(RE::Actor* a_actor)
    {
        std::scoped_lock lk(_lock);
        if (auto* st = Find(a_actor); st && st->talkLive) st->talkTime = NowHours();
    }

    void Engine::AddStress(RE::Actor* a_actor, float a_amount, RE::FormID a_cue, std::string_view a_why)
    {
        if (a_why == "victim" && IsChildActor(a_actor)) return;
        if (!a_actor || a_amount <= 0.0f) return;
        const auto  p   = PersonalityStore::GetSingleton()->Get(a_actor);
        const float now = NowHours();
        bool        trauma = false;
        float       traumaStrength = 0.0f;
        {
            std::scoped_lock lk(_lock);
            auto&            st      = Touch(a_actor);
            const float      current = StressLocked(a_actor, st, p.facets, now);
            st.stressAmount   = Clamp01(current + a_amount);
            st.stressTime     = now;
            if (a_cue || !a_why.empty()) {
                st.stressCue = a_cue;
                st.stressWhy = a_why;
            }
            st.stressResolved = false;
            if (!a_actor->IsPlayerRef()) {
                st.shifts.push_back({ now, -0.4f * a_amount, 0.0f, -0.2f * a_amount });
            }
            int   prior   = 0;
            float support = 0.0f;
            for (const auto& e : st.id) {
                if (e.kind == IdKind::Trauma) ++prior;
                if (e.kind == IdKind::Bond) support += 0.1f * e.strength;
            }
            const auto& f    = p.facets;
            const float risk = a_amount * (1.0f + 0.5f * F(f, Facet::Fearfulness) + 0.5f * F(f, Facet::Anxiety) -
                                           0.3f * F(f, Facet::SocialSelfEsteem) - 0.3f * F(f, Facet::SocialBoldness)) *
                                   (1.0f + 0.3f * static_cast<float>(prior)) -
                               std::min(0.3f, support);
            if (risk > 0.85f) {
                IdEntry e;
                e.kind = IdKind::Trauma; e.target = st.stressCue; e.strength = std::clamp(0.3f + 1.5f * (risk - 0.85f), 0.3f, 0.8f);
                e.visibility = Visibility::Private; e.created = now;
                e.cause = st.stressWhy; e.memory = MemoryState::Waiting;
                st.id.push_back(e);
                st.stressResolved = true;
                trauma = true;
                traumaStrength = e.strength;
            }
        }
        SendModEvent("Animus_OnStress", "", a_amount * 100.0f, a_actor);
        if (trauma) {
            SendModEvent("Animus_OnIdCreated", "trauma", traumaStrength * 100.0f, a_actor);
        }
    }

    void Engine::AddCombatStress(RE::Actor* a_actor, float a_amount)
    {
        if (!a_actor) return;
        std::scoped_lock lk(_lock);
        auto&            st  = Touch(a_actor);
        const float      now = NowHours();
        st.combatIntensity   = Clamp01(CombatLocked(st, now) + a_amount);
        st.combatTime        = now;
    }

    void Engine::AddIdEntry(RE::Actor* a_actor, const IdEntry& a_entry)
    {
        if (!a_actor) return;
        {
            std::scoped_lock lk(_lock);
            auto&            st = Touch(a_actor);
            auto it = std::find_if(st.id.begin(), st.id.end(), [&](const IdEntry& e) {
                return e.kind == a_entry.kind && e.target == a_entry.target && Normalize(e.substance) == Normalize(a_entry.substance);
            });
            const bool remembered = a_entry.kind != IdKind::Addiction;
            if (it != st.id.end()) {
                const bool why = (!a_entry.cause.empty() && a_entry.cause != it->cause) || (!a_entry.note.empty() && a_entry.note != it->note);
                if (remembered && (why || a_entry.strength >= it->strength + 0.1f)) it->memory = MemoryState::Waiting;
                if (why) {
                    it->cause = a_entry.cause;
                    it->note  = a_entry.note;
                    it->other = a_entry.other;
                }
                it->strength   = std::max(it->strength, a_entry.strength);
                it->visibility = std::max(it->visibility, a_entry.visibility);
                it->seeded     = false;
            } else {
                IdEntry e = a_entry;
                if (e.created <= 0.0f) e.created = NowHours();
                if (remembered) e.memory = MemoryState::Waiting;
                st.id.push_back(e);
            }
        }
        SendModEvent("Animus_OnIdCreated", std::string(kIdKindNames[static_cast<std::size_t>(a_entry.kind)]),
                     a_entry.strength * 100.0f, a_actor);
    }

    void Engine::TriggerEntry(RE::Actor* a_actor, std::size_t a_index, float a_size)
    {
        IdKind kind{};
        {
            std::scoped_lock lk(_lock);
            auto*            st = Find(a_actor);
            if (!st || a_index >= st->id.size()) return;
            auto&       e   = st->id[a_index];
            const float now = NowHours();
            if (now - e.lastTriggered < 0.25f) return;  // a cue keeps matching; one spike per quarter hour
            const float s = e.strength * IdDrift(e, now) * a_size;
            e.lastTriggered = now;
            e.triggerSize   = s;
            e.seeded        = false;
            kind            = e.kind;
            if (!a_actor->IsPlayerRef()) {
                if (e.kind == IdKind::Trauma) st->shifts.push_back({ now, -0.3f * s, 0.5f * s, -0.3f * s });
                else if (e.kind == IdKind::Grief) st->shifts.push_back({ now, -0.3f * s, 0.0f, 0.0f });
                else if (e.kind == IdKind::Grudge) st->shifts.push_back({ now, -0.1f * s, 0.3f * s, 0.1f * s });
                else if (e.kind == IdKind::Bond) st->shifts.push_back({ now, 0.2f * s, 0.0f, 0.1f * s });
            }
            if (e.kind == IdKind::Trauma) {
                st->combatIntensity = Clamp01(st->combatIntensity + 0.3f * s);  // startle
                st->combatTime      = now;
            }
        }
        SendModEvent("Animus_OnIdTriggered", std::string(kIdKindNames[static_cast<std::size_t>(kind)]), a_size * 100.0f, a_actor);
    }

    void Engine::TriggerCue(RE::Actor* a_actor, RE::FormID a_cue, float a_size)
    {
        if (!a_actor || !a_cue) return;
        std::vector<std::size_t> hits;
        {
            std::scoped_lock lk(_lock);
            auto*            st = Find(a_actor);
            if (!st) {
                st = &Touch(a_actor);
            }
            auto* cueActor = RE::TESForm::LookupByID<RE::Actor>(a_cue);
            for (std::size_t i = 0; i < st->id.size(); ++i) {
                const auto& e = st->id[i];
                if (!e.target) continue;
                if (e.target == a_cue || (cueActor && TargetMatches(e.target, cueActor))) {
                    hits.push_back(i);
                }
            }
        }
        for (auto i : hits) {
            TriggerEntry(a_actor, i, a_size);
        }
    }

    void Engine::AddArousal(RE::Actor* a_actor, float a_amount)
    {
        if (IsChildActor(a_actor)) return;
        if (!a_actor) return;
        if (ExternalArousal::Present()) {
            ExternalArousal::Add(a_actor, a_amount * GetArousalGain(a_actor));
            return;
        }
        const auto       p = PersonalityStore::GetSingleton()->Get(a_actor);
        std::scoped_lock lk(_lock);
        auto&            st  = Touch(a_actor);
        const float      now = NowHours();
        if (st.arousalLocked || st.arousalBlocked) return;
        const float cur = ArousalLocked(a_actor, &st, p, now);
        st.arousal      = Clamp01(cur + a_amount * st.arousalGain);
        st.arousalTime  = now;
    }

    void Engine::SetArousal(RE::Actor* a_actor, float a_value)
    {
        if (IsChildActor(a_actor)) return;
        if (!a_actor) return;
        if (ExternalArousal::Present()) {
            ExternalArousal::Set(a_actor, a_value);
            return;
        }
        std::scoped_lock lk(_lock);
        auto&            st = Touch(a_actor);
        if (st.arousalLocked || st.arousalBlocked) return;
        st.arousal     = Clamp01(a_value);
        st.arousalTime = NowHours();
    }

    void Engine::RegisterClimax(RE::Actor* a_actor, bool a_moodShift)
    {
        if (IsChildActor(a_actor)) return;
        if (!a_actor) return;
        {
            std::scoped_lock lk(_lock);
            auto&            st = Touch(a_actor);
            const float      now = NowHours();
            st.lastClimax  = now;
            st.arousal     = 0.05f;
            st.arousalTime = now;
            if (a_moodShift && !a_actor->IsPlayerRef()) {
                st.shifts.push_back({ now, 0.3f, -0.3f, 0.0f });
            }
        }
        Scenes::WriteLegacyOrgasmDate(a_actor);
        if (!ExternalArousal::Present()) {
            SendModEvent("OSLA_ActorArousalUpdated", "", 5.0f, a_actor);
        }
    }

    void Engine::MarkSleep(RE::Actor* a_actor, float a_time)
    {
        std::scoped_lock lk(_lock);
        if (auto* st = Find(a_actor)) {
            st->lastSleep = a_time;
        }
    }

    void Engine::NoteAttacked(RE::Actor* a_victim, RE::Actor* a_attacker)
    {
        if (!a_victim || a_victim->IsDead()) return;
        const auto  p      = PersonalityStore::GetSingleton()->Get(a_victim);
        const float now    = NowHours();
        const float health = HealthRatio(a_victim);
        bool        nearDeath = false;
        {
            std::scoped_lock lk(_lock);
            auto&            st = Touch(a_victim);
            st.combatIntensity  = Clamp01(CombatLocked(st, now) + 0.25f);
            st.combatTime       = now;
            if (a_attacker) st.lastAttacker = a_attacker->GetFormID();
            if (now - st.lastAttackShift > 1.0f && !a_victim->IsPlayerRef()) {
                st.lastAttackShift = now;
                const float fear   = F(p.facets, Facet::Fearfulness);
                const float bold   = F(p.facets, Facet::SocialBoldness);
                const float dom    = bold > 0.3f && fear < 0.0f ? 0.1f : -0.2f * (1.0f + 0.5f * fear);
                st.shifts.push_back({ now, -0.3f, 0.5f * (1.0f + 0.3f * fear), dom });
            }
            if (health < 0.3f) {
                st.lowHealthTime = now;
            }
            auto* as = a_victim->AsActorState();
            nearDeath = health < 0.10f || (as && as->IsBleedingOut());
            if (nearDeath && now - st.stressTime < 1.0f && st.stressAmount > 0.5f) {
                nearDeath = false;  // already counted in this fight
            }
        }
        if (nearDeath) {
            RE::FormID cue = 0;
            if (a_attacker) {
                cue = a_attacker->GetRace() ? a_attacker->GetRace()->GetFormID() : a_attacker->GetFormID();
            }
            AddStress(a_victim, 0.7f, cue, "neardeath");
        }
    }

    void Engine::NoteRescue(RE::Actor* a_rescued, RE::Actor* a_rescuer)
    {
        if (!a_rescued || !a_rescuer || a_rescued->IsPlayerRef()) return;
        float strength = 0.0f;
        {
            std::scoped_lock lk(_lock);
            auto&            st = Touch(a_rescued);
            auto&            n  = st.rescues[a_rescuer->GetFormID()];
            strength = 0.5f / static_cast<float>(1 + n);
            n = static_cast<std::uint16_t>(std::min<int>(n + 1, 1000));
            st.shifts.push_back({ NowHours(), 0.3f * strength * 2.0f, -0.2f, 0.2f });
        }
        IdEntry e;
        e.kind = IdKind::Bond; e.target = a_rescuer->GetFormID(); e.strength = strength;
        e.visibility = Visibility::Public; e.cause = "rescued";
        {
            std::scoped_lock lk(_lock);
            auto&            st = Touch(a_rescued);
            auto it = std::find_if(st.id.begin(), st.id.end(), [&](const IdEntry& x) { return x.kind == IdKind::Bond && x.target == e.target; });
            if (it != st.id.end()) {
                it->strength = Clamp01(it->strength + strength);
                it->seeded   = false;
                if (it->cause != "rescuedagain" && it->note.empty()) {
                    it->cause  = it->cause.empty() ? "rescued" : "rescuedagain";
                    it->memory = MemoryState::Waiting;
                }
                return;
            }
        }
        AddIdEntry(a_rescued, e);
    }

    void Engine::BondToGrudge(RE::Actor* a_actor, RE::FormID a_target, std::string_view a_why)
    {
        if (!a_actor || !a_target) return;
        float strength = 0.5f;
        {
            std::scoped_lock lk(_lock);
            auto&            st = Touch(a_actor);
            for (auto it = st.id.begin(); it != st.id.end(); ++it) {
                if (it->kind == IdKind::Bond && it->target == a_target) {
                    strength = std::max(strength, it->strength);
                    st.id.erase(it);
                    break;
                }
            }
        }
        IdEntry g;
        g.kind = IdKind::Grudge; g.target = a_target; g.strength = strength; g.visibility = Visibility::Public;
        g.cause = a_why;
        AddIdEntry(a_actor, g);
    }

    // ------------------------------------------------------------------ legacy overrides

    void Engine::SetArousalLocked(RE::Actor* a, bool on) { if (!a) return; std::scoped_lock lk(_lock); Touch(a).arousalLocked = on; }
    bool Engine::IsArousalLocked(RE::Actor* a) { std::scoped_lock lk(_lock); auto* st = Find(a); return st && st->arousalLocked; }
    void Engine::SetArousalGain(RE::Actor* a, float g) { if (!a) return; std::scoped_lock lk(_lock); Touch(a).arousalGain = std::clamp(g, 0.0f, 10.0f); }
    float Engine::GetArousalGain(RE::Actor* a) { std::scoped_lock lk(_lock); auto* st = Find(a); return st ? st->arousalGain : 1.0f; }
    void Engine::SetLibidoOverride(RE::Actor* a, float l) { if (!a) return; std::scoped_lock lk(_lock); Touch(a).libidoOverride = Clamp01(l); }
    void Engine::SetExhibitionist(RE::Actor* a, bool on) { if (!a) return; std::scoped_lock lk(_lock); Touch(a).exhibitionistOverride = on ? 1 : 0; }
    bool Engine::IsExhibitionist(RE::Actor* a)
    {
        {
            std::scoped_lock lk(_lock);
            if (auto* st = Find(a); st && st->exhibitionistOverride >= 0) return st->exhibitionistOverride == 1;
        }
        return a && PersonalityStore::GetSingleton()->Get(a).sex.exhibitionist;
    }
    void Engine::SetGenderPreference(RE::Actor* a, int pref) { if (!a) return; std::scoped_lock lk(_lock); Touch(a).genderPreference = static_cast<std::int8_t>(std::clamp(pref, -1, 2)); }
    bool Engine::HasGenderPreference(RE::Actor* a)
    {
        std::scoped_lock lk(_lock);
        const auto* st = a ? Find(a) : nullptr;
        return st && st->genderPreference >= 0;
    }
    int Engine::GetGenderPreference(RE::Actor* a)
    {
        {
            std::scoped_lock lk(_lock);
            if (auto* st = Find(a); st && st->genderPreference >= 0) return st->genderPreference;
        }
        if (!a) return 2;
        const auto p = PersonalityStore::GetSingleton()->Get(a);
        if (p.sex.attractMen > 0.3f && p.sex.attractWomen > 0.3f) return 2;
        return p.sex.attractWomen > p.sex.attractMen ? 1 : 0;
    }
    // NPCs only: the player's mind is the player's own.
    float Engine::Frustration(RE::Actor* a)
    {
        if (!a || a->IsPlayerRef()) return 0.0f;
        const float want = std::clamp((Arousal(a) - 0.5f) / 0.5f, 0.0f, 1.0f);
        const float wait = std::clamp((HoursSinceClimax(a) - 24.0f) / 72.0f, 0.0f, 1.0f);
        return want * wait;
    }

    float Engine::HoursSinceClimax(RE::Actor* a)
    {
        std::scoped_lock lk(_lock);
        auto* st = Find(a);
        return NowHours() - (st ? st->lastClimax : -24.0f * 30.0f);
    }

    // ------------------------------------------------------------------ housekeeping

    bool Engine::AtBaseline(const ActorState& st, float now) const
    {
        for (const auto& [name, uses] : st.uses) {
            if (!uses.empty()) return false;
        }
        for (const auto& e : st.id) {
            if (!e.seeded) return false;
        }
        for (const auto& s : st.shifts) {
            if (now - s.time < 24.0f * 21.0f) return false;
        }
        if (now - st.stressTime < 24.0f * 7.0f || !st.stressResolved) return false;
        if (now - st.combatTime < 1.0f) return false;
        if (now - st.talkTime < 24.0f) return false;
        if (st.arousal >= 0.0f && now - st.arousalTime < 6.0f) return false;
        if (st.arousalBlocked || !st.arousalEffects.empty()) return false;
        if (st.arousalLocked || st.arousalGain != 1.0f || st.libidoOverride >= 0.0f || st.exhibitionistOverride >= 0 ||
            st.genderPreference >= 0 || !st.rescues.empty()) return false;
        if (now - st.lastClimax < 24.0f * 7.0f) return false;
        return true;
    }

    void Engine::Maintain()
    {
        const float now = NowHours();
        std::vector<std::pair<RE::FormID, IdEntry>> delayed;
        {
            std::scoped_lock lk(_lock);
            for (auto it = _states.begin(); it != _states.end();) {
                auto& st    = it->second;
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(it->first);
                for (auto& [name, uses] : st.uses) {
                    std::erase_if(uses, [now](const Use& u) { return now - u.time > 24.0f * 7.0f; });
                }
                std::erase_if(st.shifts, [now](const Shift& s) { return now - s.time > 24.0f * 30.0f; });
                if (actor && actor->Is3DLoaded()) {
                    auto* as = actor->AsActorState();
                    if (as && as->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping) {
                        if (st.sleepSeenSince < 0.0f) st.sleepSeenSince = now;
                        else if (now - st.sleepSeenSince >= 2.0f) st.lastSleep = now;
                    } else {
                        st.sleepSeenSince = -1.0f;
                    }
                }
                if (!st.stressResolved && now - st.stressTime > 72.0f) {
                    st.stressResolved = true;
                    const auto p = actor ? PersonalityStore::GetSingleton()->Get(actor) : Personality{};
                    if (StressLocked(actor, st, p.facets, now) > 0.1f) {
                        IdEntry e;
                        e.kind = IdKind::Trauma; e.target = st.stressCue; e.strength = std::max(0.2f, Clamp01(st.stressAmount * 0.6f));
                        e.visibility = Visibility::Private; e.cause = st.stressWhy;
                        delayed.push_back({ it->first, e });
                    }
                }
                if (!actor || AtBaseline(st, now)) {
                    it = _states.erase(it);
                } else {
                    ++it;
                }
            }
        }
        for (const auto& [id, e] : delayed) {
            if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
                AddIdEntry(actor, e);
            }
        }
    }

    std::vector<PendingMemory> Engine::TakePendingMemories()
    {
        constexpr std::uint8_t     kMaxTries = 5;
        std::vector<PendingMemory> out;
        std::scoped_lock           lk(_lock);
        for (auto& [id, st] : _states) {
            if (id == 0x14 || (id >> 24) == 0xFF || !RE::TESForm::LookupByID<RE::Actor>(id)) continue;
            for (auto& e : st.id) {
                if (e.memory != MemoryState::Waiting || e.memoryTries >= kMaxTries) continue;
                e.memory = MemoryState::Sending;
                out.push_back({ id, e });
            }
        }
        return out;
    }

    void Engine::FinishMemory(const PendingMemory& a_sent, std::int32_t a_memoryId, bool a_ok)
    {
        std::scoped_lock lk(_lock);
        const auto       st = _states.find(a_sent.actor);
        if (st == _states.end()) return;
        for (auto& e : st->second.id) {
            if (e.kind != a_sent.entry.kind || e.target != a_sent.entry.target || e.created != a_sent.entry.created) continue;
            if (a_ok) e.memoryId = a_memoryId;
            else ++e.memoryTries;
            if (e.memory == MemoryState::Sending) e.memory = a_ok ? MemoryState::None : MemoryState::Waiting;
            return;
        }
    }

    void Engine::ClearActor(RE::Actor* a_actor)
    {
        std::scoped_lock lk(_lock);
        if (a_actor) _states.erase(a_actor->GetFormID());
    }

    void Engine::ClearAll()
    {
        std::scoped_lock lk(_lock);
        _states.clear();
    }

    // ------------------------------------------------------------------ co-save

    namespace
    {
        void WriteString(SKSE::SerializationInterface* s, const std::string& v)
        {
            const auto len = static_cast<std::uint32_t>(v.size());
            s->WriteRecordData(len);
            if (len) s->WriteRecordData(v.data(), len);
        }
        std::string ReadString(SKSE::SerializationInterface* s)
        {
            std::uint32_t len = 0;
            s->ReadRecordData(len);
            std::string v(len, '\0');
            if (len) s->ReadRecordData(v.data(), len);
            return v;
        }
        RE::FormID Resolve(SKSE::SerializationInterface* s, RE::FormID id)
        {
            RE::FormID out = 0;
            return id && s->ResolveFormID(id, out) ? out : 0;
        }
    }

    void Engine::Save(SKSE::SerializationInterface* s)
    {
        std::scoped_lock lk(_lock);
        if (!s->OpenRecord(kStateRecord, kVersion)) return;
        const auto count = static_cast<std::uint32_t>(_states.size());
        s->WriteRecordData(count);
        for (const auto& [id, st] : _states) {
            s->WriteRecordData(id);
            s->WriteRecordData(static_cast<std::uint32_t>(st.uses.size()));
            for (const auto& [name, uses] : st.uses) {
                WriteString(s, name);
                s->WriteRecordData(static_cast<std::uint32_t>(uses.size()));
                for (const auto& u : uses) { s->WriteRecordData(u.time); s->WriteRecordData(u.potency); }
            }
            s->WriteRecordData(static_cast<std::uint32_t>(st.shifts.size()));
            for (const auto& x : st.shifts) { s->WriteRecordData(x.time); s->WriteRecordData(x.p); s->WriteRecordData(x.a); s->WriteRecordData(x.d); }
            std::uint32_t ids = 0;
            for (const auto& e : st.id) if (!e.seeded) ++ids;
            s->WriteRecordData(ids);
            for (const auto& e : st.id) {
                if (e.seeded) continue;
                s->WriteRecordData(static_cast<std::uint8_t>(e.kind));
                s->WriteRecordData(e.target);
                WriteString(s, e.substance);
                s->WriteRecordData(e.strength);
                s->WriteRecordData(static_cast<std::uint8_t>(e.visibility));
                s->WriteRecordData(e.created);
                s->WriteRecordData(e.lastTriggered);
                s->WriteRecordData(e.triggerSize);
                WriteString(s, e.cause);
                WriteString(s, e.note);
                s->WriteRecordData(e.other);
                s->WriteRecordData(e.memoryId);
                s->WriteRecordData(static_cast<std::uint8_t>(e.memory != MemoryState::None));
            }
            s->WriteRecordData(st.lastSleep);
            s->WriteRecordData(st.stressAmount);
            s->WriteRecordData(st.stressTime);
            s->WriteRecordData(st.stressCue);
            WriteString(s, st.stressWhy);
            s->WriteRecordData(static_cast<std::uint8_t>(st.stressResolved));
            s->WriteRecordData(st.combatIntensity);
            s->WriteRecordData(st.combatTime);
            s->WriteRecordData(st.arousal);
            s->WriteRecordData(st.arousalTime);
            s->WriteRecordData(st.lastClimax);
            s->WriteRecordData(st.worldCursor);
            s->WriteRecordData(st.arousalGain);
            s->WriteRecordData(st.libidoOverride);
            s->WriteRecordData(static_cast<std::uint8_t>(st.arousalLocked));
            s->WriteRecordData(st.exhibitionistOverride);
            s->WriteRecordData(st.genderPreference);
            s->WriteRecordData(static_cast<std::uint32_t>(st.rescues.size()));
            for (const auto& [who, n] : st.rescues) { s->WriteRecordData(who); s->WriteRecordData(n); }
            s->WriteRecordData(static_cast<std::uint8_t>(st.arousalBlocked));
            s->WriteRecordData(static_cast<std::uint32_t>(st.arousalEffects.size()));
            for (const auto& [name, e] : st.arousalEffects) {
                WriteString(s, name);
                s->WriteRecordData(e.value); s->WriteRecordData(e.func); s->WriteRecordData(e.param);
                s->WriteRecordData(e.limit); s->WriteRecordData(e.start);
            }
            s->WriteRecordData(st.talkMood.pleasure); s->WriteRecordData(st.talkMood.activation);
            s->WriteRecordData(st.talkMood.dominance); s->WriteRecordData(st.talkTime);
        }
    }

    bool Engine::LoadRecord(SKSE::SerializationInterface* s, std::uint32_t a_type, std::uint32_t a_version)
    {
        if (a_type != kStateRecord) return false;
        std::scoped_lock lk(_lock);
        _states.clear();
        if (a_version != kVersion && a_version != 3) return true;
        std::uint32_t count = 0;
        s->ReadRecordData(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            RE::FormID id = 0;
            s->ReadRecordData(id);
            ActorState st;
            std::uint32_t nUses = 0;
            s->ReadRecordData(nUses);
            for (std::uint32_t k = 0; k < nUses; ++k) {
                auto name = ReadString(s);
                std::uint32_t n = 0;
                s->ReadRecordData(n);
                auto& v = st.uses[name];
                for (std::uint32_t j = 0; j < n; ++j) { Use u; s->ReadRecordData(u.time); s->ReadRecordData(u.potency); v.push_back(u); }
            }
            std::uint32_t nShifts = 0;
            s->ReadRecordData(nShifts);
            for (std::uint32_t k = 0; k < nShifts; ++k) { Shift x; s->ReadRecordData(x.time); s->ReadRecordData(x.p); s->ReadRecordData(x.a); s->ReadRecordData(x.d); st.shifts.push_back(x); }
            std::uint32_t nIds = 0;
            s->ReadRecordData(nIds);
            for (std::uint32_t k = 0; k < nIds; ++k) {
                IdEntry e;
                std::uint8_t kind = 0, vis = 0;
                s->ReadRecordData(kind);
                s->ReadRecordData(e.target);
                e.substance = ReadString(s);
                s->ReadRecordData(e.strength);
                s->ReadRecordData(vis);
                s->ReadRecordData(e.created);
                s->ReadRecordData(e.lastTriggered);
                s->ReadRecordData(e.triggerSize);
                std::uint8_t waiting = 0;
                e.cause = ReadString(s);
                e.note  = ReadString(s);
                s->ReadRecordData(e.other);
                s->ReadRecordData(e.memoryId);
                s->ReadRecordData(waiting);
                e.other  = Resolve(s, e.other);
                e.memory = waiting ? MemoryState::Waiting : MemoryState::None;
                e.kind = static_cast<IdKind>(kind);
                e.visibility = static_cast<Visibility>(vis);
                e.target = Resolve(s, e.target);
                st.id.push_back(e);
            }
            std::uint8_t resolved = 1, locked = 0;
            s->ReadRecordData(st.lastSleep);
            s->ReadRecordData(st.stressAmount);
            s->ReadRecordData(st.stressTime);
            s->ReadRecordData(st.stressCue);
            st.stressWhy = ReadString(s);
            s->ReadRecordData(resolved);
            s->ReadRecordData(st.combatIntensity);
            s->ReadRecordData(st.combatTime);
            s->ReadRecordData(st.arousal);
            s->ReadRecordData(st.arousalTime);
            s->ReadRecordData(st.lastClimax);
            s->ReadRecordData(st.worldCursor);
            s->ReadRecordData(st.arousalGain);
            s->ReadRecordData(st.libidoOverride);
            s->ReadRecordData(locked);
            s->ReadRecordData(st.exhibitionistOverride);
            s->ReadRecordData(st.genderPreference);
            std::uint32_t nResc = 0;
            s->ReadRecordData(nResc);
            for (std::uint32_t k = 0; k < nResc; ++k) {
                RE::FormID who = 0; std::uint16_t n = 0;
                s->ReadRecordData(who); s->ReadRecordData(n);
                if (auto r = Resolve(s, who)) st.rescues[r] = n;
            }
            std::uint8_t blocked = 0;
            s->ReadRecordData(blocked);
            st.arousalBlocked = blocked != 0;
            std::uint32_t nFx = 0;
            s->ReadRecordData(nFx);
            for (std::uint32_t k = 0; k < nFx; ++k) {
                auto name = ReadString(s);
                ArousalEffect e;
                s->ReadRecordData(e.value); s->ReadRecordData(e.func); s->ReadRecordData(e.param);
                s->ReadRecordData(e.limit); s->ReadRecordData(e.start);
                st.arousalEffects[name] = e;
            }
            if (a_version >= 4) {
                s->ReadRecordData(st.talkMood.pleasure); s->ReadRecordData(st.talkMood.activation);
                s->ReadRecordData(st.talkMood.dominance); s->ReadRecordData(st.talkTime);
            }
            st.stressResolved = resolved != 0;
            st.arousalLocked  = locked != 0;
            st.stressCue      = Resolve(s, st.stressCue);
            const RE::FormID resolvedId = Resolve(s, id);
            if (resolvedId) {
                _states[resolvedId] = std::move(st);  // seeded entries are rebuilt on the next touch
            }
        }
        return true;
    }

    // ------------------------------------------------------------------ named arousal effects

    float Engine::EffectAt(const ArousalEffect& a_e, float a_now)
    {
        const float days = std::max(0.0f, a_now - a_e.start) / 24.0f;
        switch (a_e.func) {
        case 1: {
            if (a_e.param == 0.0f) return a_e.value;
            if (a_e.param > 0.0f) {
                const float v = a_e.value * std::pow(0.5f, days / a_e.param);
                return a_e.value >= 0.0f ? std::max(v, std::min(a_e.limit, a_e.value)) : std::min(v, std::max(a_e.limit, a_e.value));
            }
            const float v = a_e.value * std::pow(2.0f, days / -a_e.param);
            return a_e.value >= 0.0f ? std::min(v, std::max(a_e.limit, a_e.value)) : std::max(v, std::min(a_e.limit, a_e.value));
        }
        case 2: {
            const float v = a_e.value + a_e.param * days;
            return a_e.param >= 0.0f ? std::min(v, std::max(a_e.limit, a_e.value)) : std::max(v, std::min(a_e.limit, a_e.value));
        }
        case 3: return (std::sin(days * a_e.param) + 1.0f) * a_e.limit;
        case 4: return days < a_e.param ? 0.0f : a_e.limit;
        default: return a_e.value;
        }
    }

    float Engine::EffectsLocked(const ActorState* a_st, float a_now) const
    {
        if (!a_st) return 0.0f;
        float sum = 0.0f;
        for (const auto& [name, e] : a_st->arousalEffects) sum += EffectAt(e, a_now);
        return sum;
    }

    void Engine::SetArousalEffect(RE::Actor* a_actor, const std::string& a_id, float a_value, int a_func, float a_param, float a_limit)
    {
        if (!a_actor || a_id.empty()) return;
        std::scoped_lock lk(_lock);
        auto&       st  = Touch(a_actor);
        const float now = NowHours();
        auto        it  = st.arousalEffects.find(a_id);
        float       v   = a_value;
        if (v == 0.0f) {
            v = it != st.arousalEffects.end() ? EffectAt(it->second, now) : 0.0f;
        }
        if (v == 0.0f && a_func == 0) {
            st.arousalEffects.erase(a_id);
            return;
        }
        st.arousalEffects[a_id] = { v, std::clamp(a_func, 0, 4), a_param, a_limit, now };
    }

    void Engine::ModArousalEffect(RE::Actor* a_actor, const std::string& a_id, float a_modifier, float a_limit)
    {
        if (!a_actor || a_id.empty()) return;
        std::scoped_lock lk(_lock);
        auto&       st  = Touch(a_actor);
        const float now = NowHours();
        auto        it  = st.arousalEffects.find(a_id);
        if (it == st.arousalEffects.end()) {
            const float v = a_modifier > 0.0f ? std::min(a_modifier, a_limit) : std::max(a_modifier, a_limit);
            if (v != 0.0f) st.arousalEffects[a_id] = { v, 0, 0.0f, 0.0f, now };
            return;
        }
        float v = EffectAt(it->second, now) + a_modifier;
        v       = a_modifier > 0.0f ? std::min(v, a_limit) : std::max(v, a_limit);
        it->second.value = v;
        it->second.start = now;
        if (v == 0.0f && it->second.func == 0) st.arousalEffects.erase(it);
    }

    void Engine::ClearArousalEffect(RE::Actor* a_actor, const std::string& a_id)
    {
        std::scoped_lock lk(_lock);
        if (auto* st = Find(a_actor)) st->arousalEffects.erase(a_id);
    }

    float Engine::ArousalEffectValue(RE::Actor* a_actor, const std::string& a_id)
    {
        std::scoped_lock lk(_lock);
        auto* st = Find(a_actor);
        if (!st) return 0.0f;
        auto it = st->arousalEffects.find(a_id);
        return it == st->arousalEffects.end() ? 0.0f : EffectAt(it->second, NowHours());
    }

    std::vector<std::pair<std::string, float>> Engine::ArousalEffects(RE::Actor* a_actor)
    {
        std::vector<std::pair<std::string, float>> out;
        std::scoped_lock lk(_lock);
        if (auto* st = Find(a_actor)) {
            const float now = NowHours();
            for (const auto& [name, e] : st->arousalEffects) out.emplace_back(name, EffectAt(e, now));
        }
        return out;
    }

    void Engine::ClearUses(RE::Actor* a_actor, std::string_view a_substance)
    {
        std::scoped_lock lk(_lock);
        if (auto* st = Find(a_actor)) st->uses.erase(Normalize(a_substance));
    }

    void Engine::SetArousalBlocked(RE::Actor* a, bool on) { if (!a) return; std::scoped_lock lk(_lock); Touch(a).arousalBlocked = on; }
    bool Engine::IsArousalBlocked(RE::Actor* a) { std::scoped_lock lk(_lock); auto* st = Find(a); return st && st->arousalBlocked; }

    void Engine::Revert()
    {
        std::scoped_lock lk(_lock);
        _states.clear();
    }
}
