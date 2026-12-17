#pragma once

#include "Psyche/Disposition.h"
#include "Psyche/Model.h"
#include "Psyche/Personality.h"

#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace SKSE
{
    class SerializationInterface;
}

namespace Animus::Psyche
{
    struct Use
    {
        float time    = 0.0f;
        float potency = 0.0f;
    };

    struct Shift
    {
        float time = 0.0f;
        float p = 0.0f, a = 0.0f, d = 0.0f;
    };

    struct IdEntry
    {
        IdKind      kind          = IdKind::Addiction;
        RE::FormID  target        = 0;
        std::string substance;
        float       strength      = 0.5f;  // 0…1
        Visibility  visibility    = Visibility::Private;
        float       created       = 0.0f;
        float       lastTriggered = -1000.0f;
        float       triggerSize   = 0.0f;  // spike size at the last trigger
        bool        seeded        = false; // from backstory data; rebuilt on load, so not state of its own

        // Why it formed, and the SkyrimNet memory that says so (SkyrimNet/Memories.h).
        std::string  cause;                // "rescued", "attacked", "neardeath"… "" = not known
        std::string  note;                 // another mod's own sentence, used instead of the cause's
        RE::FormID   other         = 0;    // a second person involved: who the target killed
        std::int32_t memoryId      = 0;
        MemoryState  memory        = MemoryState::None;
        std::uint8_t memoryTries   = 0;    // failed sends this session
    };

    // One person an NPC has feelings about, for reading.
    struct PersonView
    {
        RE::FormID person = 0;     // the base record for a unique NPC, the reference for anyone else, 0x14 for the player
        RE::FormID ref    = 0;     // the actor, when known
        float      value  = 0.0f;  // -1...1, the starting point included
        float      unseen = 0.0f;  // game hours since they were near each other
        float      rest   = 0.0f;
        std::vector<std::pair<Reason, float>> reasons;  // with what each weighs now, strongest first
    };

    struct PendingMemory
    {
        RE::FormID actor = 0;
        IdEntry    entry;
    };

    // While one is alive on this thread, mood is read without the part SkyrimNet reported. Everything told to SkyrimNet is
    // read this way, so its own mood label never comes back to it.
    class BackgroundMood
    {
    public:
        BackgroundMood() { ++_depth; }
        ~BackgroundMood() { --_depth; }
        BackgroundMood(const BackgroundMood&)            = delete;
        BackgroundMood& operator=(const BackgroundMood&) = delete;
        static bool Active() { return _depth > 0; }

    private:
        static inline thread_local int _depth = 0;
    };

    // A named, timed contribution to arousal, 0…100 units (SLO Aroused NG's dynamic effects).
    struct ArousalEffect
    {
        float value = 0.0f;   // at start
        int   func  = 0;      // 0 none, 1 decay, 2 linear, 3 sine, 4 delayed step
        float param = 0.0f;   // game days
        float limit = 0.0f;
        float start = 0.0f;   // game hours
    };

    // Sparse per-actor state: created when something touches an NPC, deleted once back at baseline
    // (DESIGN §2.8). Baseline personality is never stored here.
    struct ActorState
    {
        std::unordered_map<std::string, std::vector<Use>> uses;  // substance → recent uses
        std::vector<Shift>   shifts;
        std::vector<IdEntry> id;
        float lastSleep        = -1000.0f;
        float sleepSeenSince   = -1.0f;    // first tick seen asleep in this stretch
        float stressAmount     = 0.0f;     // immediate stress reaction, 0…1 at stressTime
        float stressTime       = -1000.0f;
        RE::FormID stressCue   = 0;
        std::string stressWhy;             // the cause a trauma would record
        bool  stressResolved   = true;     // the delayed-onset check has run
        float combatIntensity  = 0.0f;
        float combatTime       = -1000.0f;
        float arousal          = -1.0f;    // < 0: at baseline
        float arousalTime      = 0.0f;
        float lastClimax       = -1000.0f;
        float lastAttackShift  = -1000.0f;
        float lowHealthTime    = -1000.0f;
        RE::FormID lastAttacker = 0;
        std::uint32_t worldCursor = 0;
        bool  seeded           = false;
        Mood  talkMood{};                  // where SkyrimNet's latest mood label points; 0 = says nothing
        float talkTime         = -1000.0f;
        bool  talkLive         = false;    // still the label SkyrimNet holds, so more talk renews it
        // Legacy arousal interface overrides (DESIGN §4.2)
        float arousalGain      = 1.0f;
        float libidoOverride   = -1.0f;
        bool  arousalLocked    = false;
        bool  arousalBlocked   = false;
        std::unordered_map<std::string, ArousalEffect> arousalEffects;
        std::int8_t exhibitionistOverride = -1;
        std::int8_t genderPreference      = -1;  // −1 none, 0 male, 1 female, 2 both
        std::unordered_map<RE::FormID, PersonState> people;  // by PersonKey
    };

    // Child races, including vampire children and added races named "child". They never have arousal, attraction or
    // interest, and nobody has any toward them.
    bool IsChildActor(RE::Actor* a_actor);

    // Everything Animus computes for an NPC. Thread-safe: SkyrimNet decorators call in from worker threads.
    class Engine
    {
    public:
        static Engine* GetSingleton();

        // --- reads ---
        Facets  EffectiveFacets(RE::Actor* a_actor, bool a_baseline = false);
        Mood    GetMood(RE::Actor* a_actor, bool a_baseline = false);
        Mood    RestingMood(RE::Actor* a_actor);
        float   SubstanceLevel(RE::Actor* a_actor, std::string_view a_substance);  // 0…1
        bool    IsIntoxicated(RE::Actor* a_actor);
        void    RecentUse(RE::Actor* a_actor, std::string_view a_substance, float& a_potency, std::uint32_t& a_days);  // past week
        float   Stress(RE::Actor* a_actor);    // 0…1
        bool    IsTriggered(RE::Actor* a_actor);
        float   Arousal(RE::Actor* a_actor);   // 0…1
        float   Libido(RE::Actor* a_actor);    // 0…1 after the world adjustment
        float   Attraction(RE::Actor* a_actor, RE::Actor* a_target, bool a_romantic = false);
        float   Interest(RE::Actor* a_actor, RE::Actor* a_target);
        float   RestingArousal(RE::Actor* a_actor);  // what it drifts back to: libido and the time since a climax
        float   Craving(RE::Actor* a_actor, std::string& a_substance);  // strongest addiction they aren't already feeding, 0…1.5
        std::vector<IdEntry> IdEntries(RE::Actor* a_actor);
        std::vector<Shift>   ActiveShifts(RE::Actor* a_actor);
        bool    MaleAnatomy(RE::Actor* a_actor);
        float   RelationshipRank(RE::Actor* a_actor, RE::Actor* a_other);  // −4…4
        bool    HasState(RE::Actor* a_actor);
        float   Disposition(RE::Actor* a_actor, RE::Actor* a_other, bool a_regard = true);  // -1...1; a_regard: fame and vice count
        std::vector<PersonView> People(RE::Actor* a_actor);  // everyone they have a reason about, strongest feeling first
        bool    HasFeeling(RE::Actor* a_actor, IdKind a_kind, RE::FormID a_target);  // an Id entry, or a grudge / bond by disposition
        static RE::FormID PersonKey(RE::Actor* a_actor);
        static RE::FormID PersonKey(RE::FormID a_form);  // 0 when it isn't a person
        float   LastSleep(RE::Actor* a_actor);
        void    ProbeCombat(RE::Actor* a_actor, float& a_lowHealthTime, RE::FormID& a_lastAttacker);

        // --- writes ---
        void NotifyUse(RE::Actor* a_actor, std::string_view a_substance, float a_amount);
        void ClearUses(RE::Actor* a_actor, std::string_view a_substance);   // slept it off
        void AddShift(RE::Actor* a_actor, float a_p, float a_a, float a_d, float a_time = -1.0f);
        void SetTalkMood(RE::Actor* a_actor, const Mood& a_target);  // replaces the last one
        void EndTalkMood(RE::Actor* a_actor);                        // SkyrimNet is back to neutral: let it fade
        void RenewTalkMood(RE::Actor* a_actor);                      // they spoke again and the label still stands
        void AddStress(RE::Actor* a_actor, float a_amount, RE::FormID a_cue, std::string_view a_why = {});   // amount 0…1
        void AddCombatStress(RE::Actor* a_actor, float a_amount);
        void AddIdEntry(RE::Actor* a_actor, const IdEntry& a_entry);  // a grudge or bond about a person becomes a reason
        void AddDisposition(RE::Actor* a_actor, RE::FormID a_target, Reason a_reason);
        void Report(std::string_view a_type, RE::Actor* a_subject, RE::Actor* a_cause, float a_strength);  // another mod's event
        void Meet(RE::Actor* a_actor, RE::Actor* a_other);  // they are near each other
        void TriggerCue(RE::Actor* a_actor, RE::FormID a_cue, float a_size = 1.0f);
        void TriggerEntry(RE::Actor* a_actor, std::size_t a_index, float a_size);
        void AddArousal(RE::Actor* a_actor, float a_amount);  // 0…1 scale, legacy gain applied
        void SetArousal(RE::Actor* a_actor, float a_value);
        void RegisterClimax(RE::Actor* a_actor, bool a_moodShift = true);
        void MarkSleep(RE::Actor* a_actor, float a_time);
        void NoteAttacked(RE::Actor* a_victim, RE::Actor* a_attacker);
        void NoteRescue(RE::Actor* a_rescued, RE::Actor* a_rescuer);
        void BondToGrudge(RE::Actor* a_actor, RE::FormID a_target, std::string_view a_why);

        // Legacy overrides
        void SetArousalLocked(RE::Actor* a_actor, bool a_on);
        bool IsArousalLocked(RE::Actor* a_actor);
        void SetArousalGain(RE::Actor* a_actor, float a_gain);
        float GetArousalGain(RE::Actor* a_actor);
        void SetLibidoOverride(RE::Actor* a_actor, float a_libido);
        void SetExhibitionist(RE::Actor* a_actor, bool a_on);
        bool IsExhibitionist(RE::Actor* a_actor);
        void SetGenderPreference(RE::Actor* a_actor, int a_pref);
        int  GetGenderPreference(RE::Actor* a_actor);
        bool HasGenderPreference(RE::Actor* a_actor);  // set by another mod rather than from personality
        float HoursSinceClimax(RE::Actor* a_actor);
        float Frustration(RE::Actor* a_actor);  // NPCs, 0…1: aroused, and a long time without release (0 for the player)
        void SetArousalBlocked(RE::Actor* a_actor, bool a_on);
        bool IsArousalBlocked(RE::Actor* a_actor);

        // Named arousal effects, 0…100 units; param in game days (SLO Aroused NG semantics).
        void  SetArousalEffect(RE::Actor* a_actor, const std::string& a_id, float a_value, int a_func, float a_param, float a_limit);
        void  ModArousalEffect(RE::Actor* a_actor, const std::string& a_id, float a_modifier, float a_limit);
        void  ClearArousalEffect(RE::Actor* a_actor, const std::string& a_id);
        float ArousalEffectValue(RE::Actor* a_actor, const std::string& a_id);
        std::vector<std::pair<std::string, float>> ArousalEffects(RE::Actor* a_actor);

        // Housekeeping on the slow tick: prune states back at baseline, sleep checks, delayed onset.
        void Maintain();

        std::vector<PendingMemory> TakePendingMemories();  // marks them as being sent
        void FinishMemory(const PendingMemory& a_sent, std::int32_t a_memoryId, bool a_ok);
        std::vector<RE::FormID> TrackedActors();
        void ClearActor(RE::Actor* a_actor);
        void ClearAll();

        void Save(SKSE::SerializationInterface* a_intfc);
        bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version);
        void Revert();

        static constexpr std::uint32_t kStateRecord = 'PSST';
        static constexpr std::uint32_t kVersion     = 5;

    private:
        ActorState&       Touch(RE::Actor* a_actor);            // lock held
        ActorState*       Find(RE::Actor* a_actor);             // lock held
        void              ApplyWorld(RE::Actor* a_actor, ActorState& a_st);  // lock held
        float             LevelLocked(const ActorState& a_st, std::string_view a_substance, float a_now) const;
        float             StressLocked(RE::Actor* a_actor, const ActorState& a_st, const Facets& a_base, float a_now) const;
        float             CombatLocked(const ActorState& a_st, float a_now) const;
        float             IdActivation(const IdEntry& a_e, const ActorState& a_st, float a_now, RE::Actor* a_target) const;
        Mood              MoodLocked(RE::Actor* a_actor, ActorState* a_st, const Personality& a_p, bool a_baseline, float a_now);
        Facets            EffectiveLocked(RE::Actor* a_actor, ActorState* a_st, const Personality& a_p, bool a_baseline, float a_now) const;
        float             RestingArousalLocked(ActorState* a_st, const Personality& a_p, float a_now) const;
        float             ArousalLocked(RE::Actor* a_actor, ActorState* a_st, const Personality& a_p, float a_now) const;
        float             LibidoLocked(ActorState* a_st, const Personality& a_p) const;
        static float      EffectAt(const ArousalEffect& a_e, float a_now);
        float             EffectsLocked(const ActorState* a_st, float a_now) const;
        float             RelationshipRank(RE::TESNPC* a_base, RE::TESNPC* a_other) const;
        float             StartingDisposition(RE::Actor* a_actor, RE::FormID a_person, bool a_regard);
        static void       AddReasonTo(ActorState& a_st, const Facets& a_facets, RE::FormID a_person, RE::FormID a_ref, Reason a_reason);
        float             BondsLocked(const ActorState& a_st, const Facets& a_facets, float a_now) const;
        static void       ForgetPeople(ActorState& a_st, const Facets& a_facets, float a_now);
        bool              AtBaseline(const ActorState& a_st, float a_now) const;

        std::recursive_mutex                          _lock;
        std::unordered_map<RE::FormID, ActorState>    _states;
    };
}
