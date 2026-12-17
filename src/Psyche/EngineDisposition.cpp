#include "Psyche/Engine.h"

#include "Psyche/Attitudes.h"
#include "Psyche/Bus.h"

// The engine's side of disposition; the math is in Disposition.h.
namespace Animus::Psyche
{
    namespace
    {
        constexpr RE::FormID kPlayerRef  = 0x14;
        constexpr RE::FormID kPlayerBase = 0x7;

        Temper TemperOf(const Facets& a_f)
        {
            return { a_f[static_cast<std::size_t>(Facet::Forgivingness)], a_f[static_cast<std::size_t>(Facet::Sentimentality)] };
        }

        RE::TESNPC* BaseOf(RE::FormID a_person)
        {
            auto* form = a_person ? RE::TESForm::LookupByID(a_person) : nullptr;
            if (!form) return nullptr;
            auto* actor = form->As<RE::Actor>();
            return actor ? actor->GetActorBase() : form->As<RE::TESNPC>();
        }

        // Archnemesis, enemy, foe and rival; friend, confidant, ally and lover.
        float FromRank(float a_rank)
        {
            static constexpr std::array<float, 9> kStart{ -0.75f, -0.55f, -0.35f, -0.15f, 0.0f, 0.15f, 0.3f, 0.5f, 0.7f };
            return kStart[static_cast<std::size_t>(std::clamp(std::lround(a_rank), -4L, 4L) + 4)];
        }

        // SkyrimNet already keeps its own memory of what was said.
        bool Remembered(const Reason& a_r) { return a_r.cause != "talk" && (a_r.lasting || std::abs(a_r.weight) > kStrongReason); }
    }

    RE::FormID Engine::PersonKey(RE::Actor* a_actor)
    {
        if (!a_actor) return 0;
        if (a_actor->IsPlayerRef()) return kPlayerRef;
        auto* base = a_actor->GetActorBase();
        return base && base->IsUnique() && !base->IsDynamicForm() ? base->GetFormID() : a_actor->GetFormID();
    }

    RE::FormID Engine::PersonKey(RE::FormID a_form)
    {
        if (a_form == kPlayerBase || a_form == kPlayerRef) return kPlayerRef;
        auto* form = a_form ? RE::TESForm::LookupByID(a_form) : nullptr;
        if (!form) return 0;
        if (auto* actor = form->As<RE::Actor>()) return PersonKey(actor);
        return form->Is(RE::FormType::NPC) ? a_form : 0;
    }

    float Engine::StartingDisposition(RE::Actor* a_actor, RE::FormID a_person, bool a_regard)
    {
        float start = 0.0f;
        if (auto* base = BaseOf(a_person)) start = FromRank(RelationshipRank(a_actor->GetActorBase(), base));
        if (a_regard && a_person == kPlayerRef) {
            const auto r = Attitudes::TowardDragonborn(a_actor);
            start += 0.2f * r.reverent - 0.3f * r.contemptuous;
        }
        auto* other = a_person == kPlayerRef ? RE::PlayerCharacter::GetSingleton() : RE::TESForm::LookupByID<RE::Actor>(a_person);
        if (other) start -= 0.05f * std::min(3.0f, Attitudes::Outsider(a_actor, other));
        return start;
    }

    float Engine::Disposition(RE::Actor* a_actor, RE::Actor* a_other, bool a_regard)
    {
        if (!a_actor || !a_other || a_actor == a_other || a_actor->IsPlayerRef()) return 0.0f;
        const auto       key   = PersonKey(a_other);
        const float      start = StartingDisposition(a_actor, key, a_regard);
        const auto       t     = TemperOf(PersonalityStore::GetSingleton()->Get(a_actor).facets);
        std::scoped_lock lk(_lock);
        auto*            st = Find(a_actor);
        if (!st) st = &Touch(a_actor);
        const auto it = st->people.find(key);
        return FeelingToward(it == st->people.end() ? nullptr : &it->second, start, NowHours(), t);
    }

    std::vector<PersonView> Engine::People(RE::Actor* a_actor)
    {
        std::vector<PersonView> out;
        if (!a_actor || a_actor->IsPlayerRef()) return out;
        const auto  t   = TemperOf(PersonalityStore::GetSingleton()->Get(a_actor).facets);
        const float now = NowHours();
        {
            std::scoped_lock lk(_lock);
            auto*            st = Find(a_actor);
            if (!st) st = &Touch(a_actor);
            for (const auto& [key, p] : st->people) {
                if (p.reasons.empty() && p.rest.weight == 0.0f) continue;
                PersonView v{ key, p.ref, 0.0f, now - p.lastSeen, ReasonNow(p.rest, now, t), {} };
                for (const auto& r : p.reasons) v.reasons.emplace_back(r, ReasonNow(r, now, t));
                std::ranges::sort(v.reasons, std::greater{}, [](const auto& r) { return std::abs(r.second); });
                out.push_back(std::move(v));
            }
        }
        for (auto& v : out) {
            float sum = StartingDisposition(a_actor, v.person, true) + v.rest;
            for (const auto& r : v.reasons) sum += r.second;
            v.value = SoftCap(sum);
        }
        std::ranges::sort(out, std::greater{}, [](const PersonView& v) { return std::abs(v.value); });
        return out;
    }

    // Lock held.
    void Engine::AddReasonTo(ActorState& a_st, const Facets& a_facets, RE::FormID a_person, RE::FormID a_ref, Reason a_reason)
    {
        auto&       p     = a_st.people[a_person];
        const auto  cause = a_reason.cause;
        const auto  note  = a_reason.note;
        const bool  bad   = a_reason.weight < 0.0f;
        if (a_ref) p.ref = a_ref;
        if (!AddReason(p, std::move(a_reason), NowHours(), TemperOf(a_facets))) return;
        for (auto& r : p.reasons) {
            if (!r.seeded && r.cause == cause && r.note == note && (r.weight < 0.0f) == bad && Remembered(r)) r.memory = MemoryState::Waiting;
        }
    }

    void Engine::AddDisposition(RE::Actor* a_actor, RE::FormID a_target, Reason a_reason)
    {
        const auto key = PersonKey(a_target);
        if (!a_actor || !key || a_actor->IsPlayerRef() || key == PersonKey(a_actor)) return;
        const auto  facets = PersonalityStore::GetSingleton()->Get(a_actor).facets;
        const float start  = StartingDisposition(a_actor, key, true);
        auto*       target = RE::TESForm::LookupByID<RE::Actor>(a_target);
        // Something Animus saw lands by temper; another mod's own weight is taken as it is.
        if (!a_reason.cause.empty() && !a_reason.lasting) {
            const auto t = TemperOf(facets);
            a_reason.weight *= a_reason.weight < 0.0f ? (1.0f - 0.3f * t.forgivingness) * Attitudes::Offence(key == kPlayerRef) : 1.0f + 0.3f * t.sentimentality;
        }
        float       before = 0.0f, after = 0.0f;
        {
            std::scoped_lock lk(_lock);
            auto&            st  = Touch(a_actor);
            const float      now = NowHours();
            const auto       t   = TemperOf(facets);
            before = FeelingToward(&st.people[key], start, now, t);
            AddReasonTo(st, facets, key, target ? a_target : 0, std::move(a_reason));
            after = FeelingToward(&st.people[key], start, now, t);
        }
        const std::string band = DispositionBand(after);
        if (band != DispositionBand(before)) SendModEvent("Animus_OnDispositionChanged", band, after * 100.0f, a_actor);
    }

    void Engine::Report(std::string_view a_type, RE::Actor* a_subject, RE::Actor* a_cause, float a_strength)
    {
        if (!a_subject) return;
        const auto  t    = Normalize(a_type);
        const float s    = std::clamp(a_strength, 0.0f, 3.0f);
        const auto  feel = [&](float a_weight, const char* a_why, Visibility a_visibility) {
            if (!a_cause) return;
            Reason r;
            r.weight = Clamp1(a_weight * s); r.cause = a_why; r.visibility = a_visibility;
            AddDisposition(a_subject, a_cause->GetFormID(), std::move(r));
        };
        if (t == "attack") {
            NoteAttacked(a_subject, a_cause);
            feel(-0.5f, "attacked", Visibility::Public);
        } else if (t == "insult" || t == "humiliation") {
            AddShift(a_subject, -0.2f * s, 0.3f * s, -0.3f * s);
            feel(t == "insult" ? -0.15f : -0.35f, "insulted", Visibility::Close);
        } else if (t == "gift") {
            AddShift(a_subject, 0.3f * s, 0.0f, 0.1f * s);
            feel(0.1f, "gift", Visibility::Close);
        } else if (t == "help" || t == "healed") {
            AddShift(a_subject, 0.2f * s, -0.1f * s, 0.1f * s);
            feel(0.15f, "helped", Visibility::Close);
        } else if (t == "trade") {
            AddShift(a_subject, 0.1f * s, 0.0f, 0.0f);
            feel(0.03f, "traded", Visibility::Private);
        } else if (t == "theft" || t == "robbed") {
            AddShift(a_subject, -0.2f * s, 0.2f * s, -0.2f * s);
            feel(-0.25f, "stole", Visibility::Public);
        } else if (t == "rescue") {
            NoteRescue(a_subject, a_cause);
        } else if (t == "betrayal") {
            if (a_cause) BondToGrudge(a_subject, a_cause->GetFormID(), "betrayed");
        } else if (t == "scene" || t == "consensualscene") {
            AddShift(a_subject, 0.3f * s, -0.3f * s, 0.0f);
            if (!IsChildActor(a_subject)) feel(0.1f, "scene", Visibility::Private);
        } else if (t == "victim" || t == "victimscene") {
            AddStress(a_subject, 0.7f * std::min(s, 1.0f), a_cause ? a_cause->GetFormID() : 0, "victim");
            if (!IsChildActor(a_subject)) feel(-0.9f, "victim", Visibility::Private);
        } else if (t == "pregnant" || t == "pregnancy") {
            AddShift(a_subject, 0.1f * s, 0.1f * s, 0.0f);
        } else {
            logger::warn("Psyche: ReportEvent: unknown type '{}'.", a_type);
        }
    }

    bool Engine::HasFeeling(RE::Actor* a_actor, IdKind a_kind, RE::FormID a_target)
    {
        if (!a_actor) return false;
        for (const auto& e : IdEntries(a_actor)) {
            if (e.kind == a_kind && (!a_target || e.target == a_target)) return true;
        }
        if (a_kind != IdKind::Grudge && a_kind != IdKind::Bond) return false;
        const float sign = a_kind == IdKind::Bond ? 1.0f : -1.0f;
        const auto  key  = PersonKey(a_target);
        if (a_target && !key) return false;
        for (const auto& v : People(a_actor)) {
            if (a_target && v.person != key) continue;
            if (v.value * sign >= 0.3f) return true;
            // A grudge or bond that has faded still counts, unless the feeling has turned around.
            const auto deep = [&](const auto& r) { return (r.first.lasting || r.first.seeded) && r.second * sign > 0.0f; };
            if (v.value * sign > 0.0f && std::ranges::any_of(v.reasons, deep)) return true;
        }
        return false;
    }

    void Engine::Meet(RE::Actor* a_actor, RE::Actor* a_other)
    {
        if (!a_actor || !a_other || a_actor == a_other || a_actor->IsPlayerRef()) return;
        const auto  key = PersonKey(a_other);
        const float now = NowHours();
        {
            std::scoped_lock lk(_lock);
            auto*            st = Find(a_actor);
            if (!st) return;
            const auto it = st->people.find(key);
            if (it == st->people.end()) return;
            const float away    = now - it->second.lastSeen;
            it->second.ref      = a_other->GetFormID();
            it->second.lastSeen = now;
            if (away < 2.0f) return;  // together all day is one meeting
        }
        const float v = Disposition(a_actor, a_other);
        if (std::abs(v) < 0.3f) return;
        const float s = 0.5f * std::abs(v);
        if (v < 0.0f) AddShift(a_actor, -0.1f * s, 0.3f * s, 0.1f * s);
        else AddShift(a_actor, 0.2f * s, 0.0f, 0.1f * s);
        SendModEvent("Animus_OnIdTriggered", v < 0.0f ? "grudge" : "bond", 50.0f, a_actor);
    }

    float Engine::BondsLocked(const ActorState& a_st, const Facets& a_facets, float a_now) const
    {
        const auto t   = TemperOf(a_facets);
        float      sum = 0.0f;
        for (const auto& [key, p] : a_st.people) {
            float good = 0.0f;
            for (const auto& r : p.reasons) {
                if (r.lasting || r.seeded || r.weight > kStrongReason) good += std::max(0.0f, ReasonNow(r, a_now, t));
            }
            sum += std::min(1.0f, good);
        }
        return sum;
    }

    void Engine::ForgetPeople(ActorState& a_st, const Facets& a_facets, float a_now)
    {
        const auto t = TemperOf(a_facets);
        std::erase_if(a_st.people, [&](auto& kv) { return Forget(kv.second, a_now, t) && kv.second.reasons.empty(); });
    }
}
