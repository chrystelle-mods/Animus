#include "PluginAPI.h"

#include "Addiction.h"
#include "Blackout.h"
#include "DrinkIdle.h"
#include "Face.h"
#include "Settings.h"
#include "Animus_API.h"  // the shipped interface definition (api/)
#include "Psyche/Engine.h"
#include "Psyche/Scenes.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>

namespace
{
    using namespace Animus;

    // Category name → internal group key. Null / unknown / typo'd → 0, which every manager call treats as
    // a safe no-op (level 0 / not addicted / ignored) — identical to the Papyrus API's behavior.
    std::uint32_t KeyOf(const char* a_category)
    {
        return AddictionManager::GetSingleton()->KeyForName(a_category ? a_category : "");
    }

    // "gain" | "decay" | "withdrawal" (case-insensitive) → ModKind; anything else → nullopt (logged no-op).
    std::optional<ModKind> ParseKind(const char* a_kind)
    {
        std::string k = a_kind ? a_kind : "";
        std::transform(k.begin(), k.end(), k.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (k == "gain") {
            return ModKind::kGain;
        }
        if (k == "decay") {
            return ModKind::kDecay;
        }
        if (k == "withdrawal") {
            return ModKind::kWithdrawal;
        }
        return std::nullopt;
    }

    // The concrete interface. A THIN export layer: every method forwards to AddictionManager, the same
    // singleton src/Papyrus.cpp's API_* natives call — no logic of its own. Main-thread only (documented
    // in the shipped header): these touch the manager, player, and magic effects.
    class AnimusAPIImpl final : public AnimusAPI::IVAnimus6
    {
    public:
        std::uint32_t GetVersion() override { return AnimusAPI::kInterfaceVersionLatest; }

        float NotifyUse(const char* a_category, float a_amount) override
        {
            return AddictionManager::GetSingleton()->NotifyUse(KeyOf(a_category), a_amount);
        }
        float GetLevel(const char* a_category) override
        {
            return AddictionManager::GetSingleton()->GetLevel(KeyOf(a_category));
        }
        std::int32_t GetStage(const char* a_category) override
        {
            return static_cast<std::int32_t>(AddictionManager::GetSingleton()->GetStage(KeyOf(a_category)));
        }
        bool IsAddicted(const char* a_category) override
        {
            return AddictionManager::GetSingleton()->IsAddicted(KeyOf(a_category));
        }
        void AddLevel(const char* a_category, float a_amount) override
        {
            AddictionManager::GetSingleton()->AddLevel(KeyOf(a_category), a_amount);
        }
        void AddModifier(const char* a_category, const char* a_kind, float a_percent) override
        {
            if (const auto kind = ParseKind(a_kind)) {
                AddictionManager::GetSingleton()->AddModifier(KeyOf(a_category), *kind, a_percent);
            } else {
                logger::warn("PluginAPI::AddModifier: bad kind '{}' (want gain|decay|withdrawal) — ignored.",
                             a_kind ? a_kind : "(null)");
            }
        }
        void ClearModifier(const char* a_category, const char* a_kind) override
        {
            if (const auto kind = ParseKind(a_kind)) {
                AddictionManager::GetSingleton()->ClearModifier(KeyOf(a_category), *kind);
            } else {
                logger::warn("PluginAPI::ClearModifier: bad kind '{}' (want gain|decay|withdrawal) — ignored.",
                             a_kind ? a_kind : "(null)");
            }
        }
        float GetModifier(const char* a_category, const char* a_kind) override
        {
            if (const auto kind = ParseKind(a_kind)) {
                return AddictionManager::GetSingleton()->GetModifier(KeyOf(a_category), *kind);
            }
            logger::warn("PluginAPI::GetModifier: bad kind '{}' (want gain|decay|withdrawal) — returning 0.",
                         a_kind ? a_kind : "(null)");
            return 0.0f;
        }
        void Cure(const char* a_category) override
        {
            AddictionManager::GetSingleton()->Cure(KeyOf(a_category));
        }
        void ResetWithdrawalTimer(const char* a_category) override
        {
            AddictionManager::GetSingleton()->ResetWithdrawalTimer(KeyOf(a_category));
        }
        bool IsCategoryActive(const char* a_category) override
        {
            // Registered (activated by a config) ⟺ the name resolves to a non-zero group key. Inert roster
            // slots and unknown names never register a name → key 0.
            const std::string name = a_category ? a_category : "";
            return AddictionManager::GetSingleton()->KeyForName(name) != 0 && Settings::IsCategoryEnabled(name);
        }
        bool IsInAcuteStatus(const char* a_category) override
        {
            return AddictionManager::GetSingleton()->IsInAcuteStatus(KeyOf(a_category));
        }
        bool IsIntoxicated(const char* a_category) override
        {
            return AddictionManager::GetSingleton()->IsIntoxicated(KeyOf(a_category));
        }
        float GetAcuteLevel(const char* a_category) override
        {
            return AddictionManager::GetSingleton()->GetAcuteLevel(KeyOf(a_category));
        }
        void CureAll() override { AddictionManager::GetSingleton()->CureAll(); }

        // --- v2 ---
        bool IsAcuteEffectActive(const char* a_effectKey) override
        {
            return AddictionManager::GetSingleton()->IsAcuteEffectActive(a_effectKey ? a_effectKey : "");
        }

        // --- v3 ---
        float GetAcutePercent(const char* a_category) override
        {
            return AddictionManager::GetSingleton()->GetAcutePercent(KeyOf(a_category));
        }

        // --- v4: the NPC model ---
        static Psyche::Engine* E() { return Psyche::Engine::GetSingleton(); }
        static std::string S(const char* a) { return a ? a : ""; }
        float GetFacet(RE::Actor* a, const char* facet, bool baseline) override
        {
            auto f = Psyche::ParseFacet(S(facet));
            return a && f ? Psyche::ToPublic(E()->EffectiveFacets(a, baseline)[static_cast<std::size_t>(*f)]) : 50.0f;
        }
        float GetFactor(RE::Actor* a, const char* factor, bool baseline) override
        {
            auto i = Psyche::ParseFactor(S(factor));
            return a && i ? Psyche::ToPublic(Psyche::FactorOf(E()->EffectiveFacets(a, baseline), *i)) : 50.0f;
        }
        void GetFacets(RE::Actor* a, float out[25], bool baseline) override
        {
            const auto f = a ? E()->EffectiveFacets(a, baseline) : Psyche::Facets{};
            for (std::size_t i = 0; i < Psyche::kFacetCount; ++i) out[i] = Psyche::ToPublic(f[i]);
        }
        float GetMood(RE::Actor* a, const char* dim) override
        {
            auto d = Psyche::ParseMood(S(dim));
            return a && d ? Psyche::ToPublic(E()->GetMood(a).Get(*d)) : 50.0f;
        }
        float GetVector(RE::Actor* a, const char* v, RE::Actor* t, bool baseline) override { return a ? E()->Vector(a, S(v), t, baseline) : 50.0f; }
        float GetAttraction(RE::Actor* a, RE::Actor* t) override { return E()->Attraction(a, t) * 100.0f; }
        float GetInterest(RE::Actor* a, RE::Actor* t) override { return E()->Interest(a, t) * 100.0f; }
        float GetArousal(RE::Actor* a) override { return a ? E()->Arousal(a) * 100.0f : 0.0f; }
        float GetStress(RE::Actor* a) override { return a ? E()->Stress(a) * 100.0f : 0.0f; }
        float GetSubstanceLevel(RE::Actor* a, const char* sub) override { return a ? E()->SubstanceLevel(a, S(sub)) * 100.0f : 0.0f; }
        bool  IsActorIntoxicated(RE::Actor* a) override { return a && E()->IsIntoxicated(a); }
        bool  HasIdEntry(RE::Actor* a, const char* kind, std::uint32_t target) override
        {
            auto k = Psyche::ParseIdKind(S(kind));
            if (!a || !k) return false;
            for (const auto& e : E()->IdEntries(a)) {
                if (e.kind == *k && (!target || e.target == target)) return true;
            }
            return false;
        }
        void NotifyActorUse(RE::Actor* a, const char* sub, float amount) override { E()->NotifyUse(a, S(sub), amount); }
        void ReportGameEvent(const char* type, RE::Actor* subject, RE::Actor* cause, float strength) override
        {
            if (!subject) return;
            const auto t = Psyche::Normalize(S(type));
            const float s = std::clamp(strength, 0.0f, 3.0f);
            if (t == "attack") E()->NoteAttacked(subject, cause);
            else if (t == "insult" || t == "humiliation") E()->AddShift(subject, -0.2f * s, 0.3f * s, -0.3f * s);
            else if (t == "gift") E()->AddShift(subject, 0.3f * s, 0.0f, 0.1f * s);
            else if (t == "help" || t == "healed") E()->AddShift(subject, 0.2f * s, -0.1f * s, 0.1f * s);
            else if (t == "trade") E()->AddShift(subject, 0.1f * s, 0.0f, 0.0f);
            else if (t == "theft" || t == "robbed") E()->AddShift(subject, -0.2f * s, 0.2f * s, -0.2f * s);
            else if (t == "rescue") E()->NoteRescue(subject, cause);
            else if (t == "betrayal" && cause) E()->BondToGrudge(subject, cause->GetFormID(), "betrayed");
            else if (t == "scene" || t == "consensualscene") E()->AddShift(subject, 0.3f * s, -0.3f * s, 0.0f);
            else if (t == "victim" || t == "victimscene") E()->AddStress(subject, 0.7f * std::min(s, 1.0f), cause ? cause->GetFormID() : 0, "victim");
            else if (t == "pregnant" || t == "pregnancy") E()->AddShift(subject, 0.1f * s, 0.1f * s, 0.0f);
        }
        void AddStress(RE::Actor* a, float amount, std::uint32_t cue) override { E()->AddStress(a, std::clamp(amount, 0.0f, 100.0f) / 100.0f, cue); }
        void AddIdEntry(RE::Actor* a, const char* kind, std::uint32_t target, float strength, const char* vis) override
        {
            auto k = Psyche::ParseIdKind(S(kind));
            if (!a || !k) return;
            Psyche::IdEntry e;
            e.kind = *k; e.target = target; e.strength = std::clamp(strength, 0.0f, 100.0f) / 100.0f;
            e.visibility = Psyche::ParseVisibility(S(vis)).value_or(Psyche::Visibility::Private);
            E()->AddIdEntry(a, e);
        }
        void AddIdEntryWithMemory(RE::Actor* a, const char* kind, std::uint32_t target, float strength, const char* vis, const char* memory) override
        {
            auto k = Psyche::ParseIdKind(S(kind));
            if (!a || !k) return;
            Psyche::IdEntry e;
            e.kind = *k; e.target = target; e.strength = std::clamp(strength, 0.0f, 100.0f) / 100.0f;
            e.visibility = Psyche::ParseVisibility(S(vis)).value_or(Psyche::Visibility::Private);
            e.note = S(memory);
            E()->AddIdEntry(a, e);
        }
        void NudgeMood(RE::Actor* a, float p, float act, float d) override { E()->AddShift(a, p / 100.0f, act / 100.0f, d / 100.0f); }
        void TriggerCue(RE::Actor* a, std::uint32_t cue) override { E()->TriggerCue(a, cue, 1.0f); }
        void AddArousal(RE::Actor* a, float amount) override { E()->AddArousal(a, amount / 100.0f); }
        void RegisterClimax(RE::Actor* a) override { E()->RegisterClimax(a); }

        // --- v5: blackouts ---
        bool IsBlackoutActive() override { return BlackoutManager::GetSingleton()->IsActive(); }
        bool BlockBlackout(RE::Actor* a, const char* mod, float seconds) override
        {
            return a && (!a->IsPlayerRef() || BlackoutManager::GetSingleton()->Block(S(mod), seconds));
        }
        void ReleaseBlackout(RE::Actor* a, const char* mod) override
        {
            if (a && a->IsPlayerRef()) BlackoutManager::GetSingleton()->Release(S(mod));
        }
        float GetFrustration(RE::Actor* a) override { return E()->Frustration(a) * 100.0f; }
        void  HoldFace(RE::Actor* a, float seconds) override { Face::Hold(a, seconds); }
        void  PlayDrinkIdle(RE::Actor* a) override { DrinkIdle::Play(a); }
        void  NotifyOffscreenSex(RE::Actor* const* actors, std::uint32_t count, RE::Actor* victim) override
        {
            if (actors) Psyche::Scenes::ReportOffscreen({ actors, actors + count }, victim);
        }
    };

    // Process-lifetime singletons: the interface object + the messaging payload that points at it.
    AnimusAPIImpl               g_apiImpl;
    AnimusAPI::InterfaceMessage g_apiMessage{ AnimusAPI::kInterfaceVersionLatest,
                                                          &g_apiImpl };
}

// GetProcAddress target (mechanism A). extern "C" → exported undecorated as "Animus_RequestPluginAPI" on x64.
// Returns the singleton, or nullptr if the caller wants a newer ABI than we implement. The singleton uses
// single inheritance (v3 : v2 : v1), so its address is valid for every interface pointer.
extern "C" DLLEXPORT void* Animus_RequestPluginAPI(std::uint32_t a_abiVersion)
{
    if (a_abiVersion > AnimusAPI::kInterfaceVersionLatest) {
        return nullptr;
    }
    return &g_apiImpl;
}

namespace Animus::PluginAPI
{
    void BroadcastInterface()
    {
        if (auto* messaging = SKSE::GetMessagingInterface()) {
            messaging->Dispatch(AnimusAPI::kMessage_DeliverInterface, &g_apiMessage,
                                sizeof(g_apiMessage), nullptr);  // nullptr receiver = all listeners
            logger::info("PluginAPI: broadcast C++ interface v{} to listeners.",
                         static_cast<int>(AnimusAPI::kInterfaceVersionLatest));
        }
    }
}
