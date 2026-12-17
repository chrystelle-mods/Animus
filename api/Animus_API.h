// Animus_API.h — public C++ integration header for Animus.
//
// Drop this single, self-contained header into your own SKSE plugin project to drive Animus's addiction
// categories at runtime from native C++: report uses, read levels/stages, and push rate modifiers —
// WITHOUT taking Animus.esm as a master, WITHOUT linking Animus's DLL, and WITHOUT a Papyrus
// round-trip. It mirrors Animus's string-keyed Papyrus `Addiction.*` API 1:1; both delegate to the same
// core (AddictionManager), so the C++ and Papyrus paths are interchangeable.
//
// Only dependency: <cstdint> and (for the GetProcAddress helper) <Windows.h>. No CommonLibSSE / SKSE
// headers required, so a plain SKSE plugin or even a non-CommonLib DLL can consume it. It IS safe to
// include alongside CommonLibSSE-NG.
//
// ─────────────────────────────────────────────────────────────────────────────────────────────────
// ACQUIRING THE INTERFACE
// ─────────────────────────────────────────────────────────────────────────────────────────────────
// Two equivalent, load-order-independent, master-free mechanisms are provided. Both hand you the same
// singleton. Pick one:
//
//  (A) GetProcAddress — the simplest. One call, any time from your SKSEPlugin_Load onward (SKSE has
//      already loaded every plugin DLL into the process by then, so this is order-independent). If Animus
//      isn't installed you get nullptr. Recommended for most consumers:
//
//          #include "Animus_API.h"
//          static AnimusAPI::IVAnimus1* g_af = nullptr;
//          // ... at your kPostLoad or kDataLoaded (or even in SKSEPlugin_Load):
//          g_af = AnimusAPI::GetAPI();          // nullptr if Animus absent / too old
//          if (g_af) g_af->NotifyUse("sex", 1.0f);
//
//  (B) SKSE messaging (InterfaceExchange) — if you prefer the push model. In your SKSEPlugin_Load,
//      register a listener FILTERED to Animus's plugin name, then catch the delivery message. Animus broadcasts
//      its interface to all listeners at its own kPostLoad. This is order-independent: SKSE finishes
//      every plugin's SKSEPlugin_Load (where you register the listener below) BEFORE it dispatches any
//      kPostLoad, so you always have a listener in place when Animus broadcasts — whether Animus loads before or
//      after you:
//
//          // in SKSEPlugin_Load, BEFORE messaging begins:
//          SKSE::GetMessagingInterface()->RegisterListener(
//              AnimusAPI::kPluginName, Animus_MessageListener);
//
//          void Animus_MessageListener(SKSE::MessagingInterface::Message* m) {
//              if (m->type == AnimusAPI::kMessage_DeliverInterface && m->data) {
//                  auto* msg = static_cast<AnimusAPI::InterfaceMessage*>(m->data);
//                  if (msg->abiVersion >= AnimusAPI::kInterfaceVersion1) g_af = msg->api;
//              }
//          }
//
//      (The header stays SKSE-free: it only DEFINES the message id + payload struct that both sides agree
//      on; you do the RegisterListener with your own SKSE messaging interface. For LAZY or late
//      acquisition — long after kPostLoad — just call GetAPI() from mechanism A; it works any time.)
//
// ─────────────────────────────────────────────────────────────────────────────────────────────────
// THREADING CONTRACT  (READ THIS)
// ─────────────────────────────────────────────────────────────────────────────────────────────────
// EVERY method on IVAnimus1 must be called from the MAIN GAME THREAD. They touch the
// AddictionManager singleton, the player, magic effects, and (for NotifyUse/AddLevel/Cure/…) apply or
// remove spells — none of which is thread-safe. Call them from an SKSE task (SKSE::GetTaskInterface()
// ->AddTask), a Papyrus native, a game-event sink that already runs on the main thread, or your
// per-frame update. Do NOT call from a worker thread, an async continuation, or a raw std::thread.
//
// SAFE NO-OPS: an unknown / typo'd / inactive category string is always a safe no-op — exactly like
// the Papyrus API. Queries return a neutral zero (level 0.0, stage 0, false); mutators do nothing.
// So you never need to pre-check IsCategoryActive() for safety (it's only there for UI/status logic).
//
// ─────────────────────────────────────────────────────────────────────────────────────────────────

#pragma once

#include <cstdint>

namespace RE
{
    class Actor;
}

namespace AnimusAPI
{
    // ABI version of the interface below. Bumped only when the interface changes. New versions are
    // APPEND-ONLY (methods added at the end, never reordered/removed), so a pointer to a newer provider
    // is safe to use through an older header — call GetVersion() if you need a newer method to exist.
    enum InterfaceVersion : std::uint32_t
    {
        kInterfaceVersion1 = 1,
        kInterfaceVersion2 = 2,  // adds IsAcuteEffectActive (IVAnimus2)
        kInterfaceVersion3 = 3,  // adds GetAcutePercent (IVAnimus3)
        kInterfaceVersion4 = 4,  // adds the NPC model: personality, mood, Id, arousal (IVAnimus4)
        kInterfaceVersion5 = 5,  // adds blackouts, frustration and face holding (IVAnimus5)
        kInterfaceVersion6 = 6,  // adds PlayDrinkIdle (IVAnimus6)
        kInterfaceVersion7 = 7,  // adds disposition (IVAnimus7)

        kInterfaceVersionLatest = kInterfaceVersion7,
    };

    // Animus's SKSE plugin name — the sender to filter on (mechanism B) and the DLL to look up (mechanism A).
    inline constexpr const char* kPluginName = "Animus";

    // The exported acquisition function's name (mechanism A, resolved via GetProcAddress).
    inline constexpr const char* kRequestAPIExport = "Animus_RequestPluginAPI";

    class IVAnimus1;

    // SKSE message id (mechanism B). Distinctive high value to avoid clashing with Animus's own internals.
    // Animus broadcasts one of these to all listeners at its kPostLoad; the message's `data` is an
    // InterfaceMessage*. (There is no consumer→Animus request id: Animus's own listener only hears SKSE-core
    // messages, so it can't service arbitrary requesters — use GetAPI() for late/lazy acquisition.)
    enum : std::uint32_t
    {
        kMessage_DeliverInterface = 0xAF000001,  // Animus → you: data = InterfaceMessage*
    };

    // Payload of a kMessage_DeliverInterface message (the message's `data` points to one of these).
    struct InterfaceMessage
    {
        std::uint32_t          abiVersion;  // == api->GetVersion()
        IVAnimus1* api;         // the Animus singleton (stable for the process lifetime)
    };

    // ───────────────────────────────────────────────────────────────────────────────────────────────
    // The interface. A stable, pure-virtual ABI over Animus's string-keyed core. Categories are addressed
    // by their config name (a C-string: "skooma", "alcohol", "sex", "gestation", …), matching Animus's
    // master-free, string-first design. All calls are MAIN-THREAD ONLY (see the contract above).
    // ───────────────────────────────────────────────────────────────────────────────────────────────
    class IVAnimus1
    {
    public:
        // The ABI version this instance implements (one of InterfaceVersion). Guard against mismatch.
        [[nodiscard]] virtual std::uint32_t GetVersion() = 0;

        // Relay a USE of `a_category` with the given potency `a_amount` (the same units as an item's
        // ENIT AddictionChance, or any scripted magnitude). This is the key entry point: it drives the
        // full tolerance/gain/withdrawal model (timestamps the use, advances the level, feeds the acute
        // + blackout windows). Returns the category's new level (0–100). Unknown category → 0, no-op.
        virtual float NotifyUse(const char* a_category, float a_amount) = 0;

        // Current chronic level 0–100 (settles lazy decay on read). Unknown category → 0.
        [[nodiscard]] virtual float GetLevel(const char* a_category) = 0;

        // Current stage: 0 = clean, 1 = addicted-satisfied, 2 = withdrawal. Unknown category → 0.
        [[nodiscard]] virtual std::int32_t GetStage(const char* a_category) = 0;

        // True iff the addiction latch is engaged (stage 1 or 2). Unknown category → false.
        [[nodiscard]] virtual bool IsAddicted(const char* a_category) = 0;

        // Nudge the level directly by `a_amount` (may be negative), WITHOUT a use-timestamp — so it
        // moves tolerance/withdrawal state but not the "last use" clock or the acute/blackout windows.
        // Use NotifyUse for a real consumption; use this for scripted adjustments. Unknown → no-op.
        virtual void AddLevel(const char* a_category, float a_amount) = 0;

        // Accumulate a script-owned rate modifier for (category, kind). `a_kind` is "gain", "decay",
        // or "withdrawal" (case-insensitive). Percent is summed with any keyword-derived modifiers into
        // one aggregate: gain 100 = fully block addiction gain, decay 100 = +100% decay speed,
        // withdrawal 100 = fully mute the withdrawal effect; negative = potentiate. Persists in Animus's
        // co-save. Bad kind or unknown category → no-op. (See ClearModifier to reset.)
        virtual void AddModifier(const char* a_category, const char* a_kind, float a_percent) = 0;

        // Hard-reset the script-owned modifier for (category, kind) back to 0. Bad kind / unknown → no-op.
        virtual void ClearModifier(const char* a_category, const char* a_kind) = 0;

        // Read the EFFECTIVE modifier aggregate for (category, kind) — keyword sources + script offset.
        // Bad kind or unknown category → 0.
        [[nodiscard]] virtual float GetModifier(const char* a_category, const char* a_kind) = 0;

        // Cure one category: level → 0, effects off, fires Animus_OnCured. Unknown → no-op.
        virtual void Cure(const char* a_category) = 0;

        // "Cure hangover": clear the withdrawal clock (reset time-since-last-use) but KEEP the level, so
        // withdrawal restarts from satisfied without losing tolerance. Unknown → no-op.
        virtual void ResetWithdrawalTimer(const char* a_category) = 0;

        // Is this category enabled by a loaded config (activated), as opposed to an inert roster slot or
        // an unknown name, and not switched off by the player? For UI/status logic only — you never need this for call safety. Unknown → false.
        [[nodiscard]] virtual bool IsCategoryActive(const char* a_category) = 0;

        // Acute axis (short-term "how affected right now"): true if any acute status is active for the
        // category (trailing-window potency ≥ threshold). Unknown → false.
        [[nodiscard]] virtual bool IsInAcuteStatus(const char* a_category) = 0;

        // As above, but true only when the active acute effect carries Animus's inebriation keyword
        // (Drunk/High/Stoned — NOT Wired). Unknown → false.
        [[nodiscard]] virtual bool IsIntoxicated(const char* a_category) = 0;

        // The current trailing-window potency sum for the acute axis. Unknown → 0.
        [[nodiscard]] virtual float GetAcuteLevel(const char* a_category) = 0;

        // Cure EVERY category and strip all Animus-applied spells off the player (the panic/cleanup button).
        virtual void CureAll() = 0;

        // (v1 intentionally omits an "enumerate active categories" call: returning a container across the
        // DLL boundary isn't ABI-safe. Track the category names you care about on your side, or query
        // IsCategoryActive/IsAddicted per name.)
    };

    // ───────────────────────────────────────────────────────────────────────────────────────────────
    // v2 — append-only extension of v1. Single-inheritance, so a v2 pointer and its v1 base share one
    // address: an instance is safe to use through either interface. Acquire with GetAPI2() (GetProcAddress)
    // or, over messaging, static_cast the delivered `api` to IVAnimus2* once abiVersion >= 2.
    // ───────────────────────────────────────────────────────────────────────────────────────────────
    class IVAnimus2 : public IVAnimus1
    {
    public:
        // Is the shared acute-status EFFECT with this key currently applied to the player? `a_effectKey` is
        // a named status from Animus's shared library — "Drunk", "High", "Stoned", or "Wired" (case-insensitive)
        // — which any number of categories may drive. Returns the ref-counted applied state: true iff some
        // active category is driving that effect right now. Unknown key → false.
        //
        // This complements v1's per-category acute queries: IsInAcuteStatus(category) tells you WHICH
        // category is acute; IsAcuteEffectActive(key) tells you whether a given status effect is active at
        // all, across every category (e.g. "is the player High from anything?"). Main-thread only.
        [[nodiscard]] virtual bool IsAcuteEffectActive(const char* a_effectKey) = 0;
    };

    // ───────────────────────────────────────────────────────────────────────────────────────────────
    // v3 — append-only extension of v2. Single-inheritance, so a v3 pointer shares one address with its
    // v1/v2 bases. Acquire with GetAPI3() (GetProcAddress) or static_cast a delivered `api` once
    // abiVersion >= 3.
    // ───────────────────────────────────────────────────────────────────────────────────────────────
    class IVAnimus3 : public IVAnimus2
    {
    public:
        // Acute intensity as a PERCENT OVER the acute threshold — a category-agnostic, potency-scale-free
        // signal for conditioning on "how affected right now": 0 = off / exactly at threshold, 100 = twice
        // the threshold, 200 = three times, unbounded above. Prefer this over GetAcuteLevel when you want a
        // standardized number across categories whose potency scales differ. Mirrored by the per-category
        // `Animus<Cat>AcutePercent` GlobalFloat (for CK/OAR/dialogue conditions). Unknown / not-acute → 0.
        [[nodiscard]] virtual float GetAcutePercent(const char* a_category) = 0;
    };

    // ───────────────────────────────────────────────────────────────────────────────────────────────
    // v4 — the NPC model (DESIGN §4). Actor-keyed; every value 0–100 (50 = average, or neutral for mood).
    // Names are case-insensitive ("SocialBoldness", "drink", "grief"). Main-thread only.
    // ───────────────────────────────────────────────────────────────────────────────────────────────
    class IVAnimus4 : public IVAnimus3
    {
    public:
        [[nodiscard]] virtual float GetFacet(RE::Actor* a_actor, const char* a_facet, bool a_baseline) = 0;
        [[nodiscard]] virtual float GetFactor(RE::Actor* a_actor, const char* a_factor, bool a_baseline) = 0;
        // All 25 facets at once, in the DESIGN §2.1 order (Sincerity … Altruism).
        virtual void GetFacets(RE::Actor* a_actor, float a_out[25], bool a_baseline) = 0;
        [[nodiscard]] virtual float GetMood(RE::Actor* a_actor, const char* a_dimension) = 0;
        virtual float Reserved1(RE::Actor*, const char*, RE::Actor*, bool) = 0;  // removed; keeps the order below. Always 50.
        [[nodiscard]] virtual float GetAttraction(RE::Actor* a_actor, RE::Actor* a_target) = 0;
        [[nodiscard]] virtual float GetInterest(RE::Actor* a_actor, RE::Actor* a_target) = 0;
        [[nodiscard]] virtual float GetArousal(RE::Actor* a_actor) = 0;
        [[nodiscard]] virtual float GetStress(RE::Actor* a_actor) = 0;
        [[nodiscard]] virtual float GetSubstanceLevel(RE::Actor* a_actor, const char* a_substance) = 0;
        [[nodiscard]] virtual bool  IsActorIntoxicated(RE::Actor* a_actor) = 0;
        [[nodiscard]] virtual bool  HasIdEntry(RE::Actor* a_actor, const char* a_kind, std::uint32_t a_targetFormID) = 0;
        virtual void NotifyActorUse(RE::Actor* a_actor, const char* a_substance, float a_amount) = 0;
        // Types: attack, insult, gift, help, trade, theft, rescue, betrayal, scene, victim, pregnancy.
        virtual void ReportGameEvent(const char* a_type, RE::Actor* a_subject, RE::Actor* a_cause, float a_strength) = 0;
        virtual void AddStress(RE::Actor* a_actor, float a_amount, std::uint32_t a_cueFormID) = 0;
        virtual void AddIdEntry(RE::Actor* a_actor, const char* a_kind, std::uint32_t a_targetFormID, float a_strength,
                                const char* a_visibility) = 0;
        virtual void NudgeMood(RE::Actor* a_actor, float a_pleasure, float a_activation, float a_dominance) = 0;
        virtual void TriggerCue(RE::Actor* a_actor, std::uint32_t a_cueFormID) = 0;
        virtual void AddArousal(RE::Actor* a_actor, float a_amount) = 0;
        virtual void RegisterClimax(RE::Actor* a_actor) = 0;
    };

    // v5 — blackouts, frustration and faces. Listen for the "Animus_OnBlackout" mod event and cancel anything in progress; the
    // outcome (teleport, time-skip) starts about a second later. Main-thread only.
    class IVAnimus5 : public IVAnimus4
    {
    public:
        // True from the moment a blackout fires until its fade or scenario quest has finished.
        [[nodiscard]] virtual bool IsBlackoutActive() = 0;
        // Hold blackouts back while your event runs. False = one is already under way: cancel your event.
        // Expires by itself after a_seconds of unpaused real time (0 = 60, max 300); call again to renew.
        // Cleared on load. Only the player can black out, so a block on an NPC always returns true.
        virtual bool BlockBlackout(RE::Actor* a_actor, const char* a_modName, float a_seconds) = 0;
        virtual void ReleaseBlackout(RE::Actor* a_actor, const char* a_modName) = 0;

        // NPCs, 0-100: aroused, and a long time without release. Always 0 for the player.
        [[nodiscard]] virtual float GetFrustration(RE::Actor* a_actor) = 0;
        // Your mod is driving this actor's facial expression: Animus leaves it alone for a_seconds. Call again
        // while you still need it.
        virtual void HoldFace(RE::Actor* a_actor, float a_seconds) = 0;
        // Sex that no animation framework played, such as behind a fade to black. Pass everyone who took part,
        // including the player if they did, and the victim or nullptr. Call once per scene. Sends
        // "Animus_OnOffscreenSex", which OMania listens for too.
        virtual void NotifyOffscreenSex(RE::Actor* const* a_actors, std::uint32_t a_count, RE::Actor* a_victim) = 0;
        // AddIdEntry with your own sentence for the SkyrimNet memory, in the actor's own words ("She drugged my drink
        // at the inn."). {name}, {he}, {him} and {his} stand for the target.
        virtual void AddIdEntryWithMemory(RE::Actor* a_actor, const char* a_kind, std::uint32_t a_targetFormID, float a_strength,
                                          const char* a_visibility, const char* a_memory) = 0;
    };

    // v6 — the drink idle. Main-thread only.
    class IVAnimus6 : public IVAnimus5
    {
    public:
        // Sheathe, play the drink-potion idle, then return to the default idle. Any actor. Plays the animation only.
        virtual void PlayDrinkIdle(RE::Actor* a_actor) = 0;
    };

    // v7 - disposition: how an NPC feels about a person, remembered with the reasons. Main-thread only.
    class IVAnimus7 : public IVAnimus6
    {
    public:
        // -100 (hates them) to 100 (devoted); 0 is neutral. The player has no feelings of their own: always 0.
        [[nodiscard]] virtual float GetDisposition(RE::Actor* a_actor, RE::Actor* a_target) = 0;
        // Something they will remember about a person (an actor or NPC record). a_weight: -100 to 100; under 15 is forgotten
        // in weeks, over 40 never quite. a_sentence: why, in the actor's own words, up to 200 characters; {name}, {he}, {him}
        // and {his} stand for the target. The same sentence again strengthens it. a_visibility: private, close or public.
        virtual void AddDisposition(RE::Actor* a_actor, std::uint32_t a_targetFormID, float a_weight, const char* a_sentence,
                                    const char* a_visibility) = 0;
    };
}

// ─────────────────────────────────────────────────────────────────────────────────────────────────
// Mechanism (A) helper: acquire the interface via GetProcAddress. Header-only, needs only <Windows.h>.
// Returns nullptr if Animus isn't loaded or doesn't support the requested ABI version. Caches the result.
// ─────────────────────────────────────────────────────────────────────────────────────────────────
#ifndef ADDICTIONFRAMEWORK_API_NO_GETPROC

    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
        #define ADDICTIONFRAMEWORK_API_DEFINED_WLM
    #endif
    #include <Windows.h>
    #ifdef ADDICTIONFRAMEWORK_API_DEFINED_WLM
        #undef WIN32_LEAN_AND_MEAN
        #undef ADDICTIONFRAMEWORK_API_DEFINED_WLM
    #endif

namespace AnimusAPI
{
    // The exported signature: extern "C" void* Animus_RequestPluginAPI(std::uint32_t abiVersion).
    using RequestAPIFn = void* (*)(std::uint32_t);

    // Raw acquisition against a specific ABI version. nullptr = Animus absent, too old to export the API, or
    // too old to provide the requested version. The returned void* points at the singleton; cast it to the
    // interface matching the version you requested.
    [[nodiscard]] inline void* RequestAPIRaw(std::uint32_t a_abiVersion)
    {
        const HMODULE handle = GetModuleHandleA("Animus.dll");
        if (!handle) {
            return nullptr;  // Animus not installed / not loaded
        }
        const auto request = reinterpret_cast<RequestAPIFn>(GetProcAddress(handle, kRequestAPIExport));
        if (!request) {
            return nullptr;  // Animus too old to export the C++ API
        }
        return request(a_abiVersion);
    }

    // Acquire the v1 interface. Safe to call repeatedly (cached). nullptr = Animus not present. A v2+ Animus still
    // answers this (v1 is the base subobject), so existing v1 consumers are unaffected.
    [[nodiscard]] inline IVAnimus1* GetAPI()
    {
        static IVAnimus1* cached =
            static_cast<IVAnimus1*>(RequestAPIRaw(kInterfaceVersion1));
        return cached;
    }

    // Acquire the v2 interface (adds IsAcuteEffectActive). Cached. nullptr = Animus absent OR older than v2 —
    // so a non-null return doubles as the version guard.
    [[nodiscard]] inline IVAnimus2* GetAPI2()
    {
        static IVAnimus2* cached =
            static_cast<IVAnimus2*>(RequestAPIRaw(kInterfaceVersion2));
        return cached;
    }

    // Acquire the v3 interface (adds GetAcutePercent). Cached. nullptr = Animus absent OR older than v3 —
    // so a non-null return doubles as the version guard.
    [[nodiscard]] inline IVAnimus3* GetAPI3()
    {
        static IVAnimus3* cached =
            static_cast<IVAnimus3*>(RequestAPIRaw(kInterfaceVersion3));
        return cached;
    }

    // Acquire the v4 interface (the NPC model). Cached. nullptr = Animus absent OR older than v4.
    [[nodiscard]] inline IVAnimus4* GetAPI4()
    {
        static IVAnimus4* cached =
            static_cast<IVAnimus4*>(RequestAPIRaw(kInterfaceVersion4));
        return cached;
    }

    // Acquire the v5 interface (blackouts). Cached. nullptr = Animus absent OR older than v5.
    [[nodiscard]] inline IVAnimus5* GetAPI5()
    {
        static IVAnimus5* cached =
            static_cast<IVAnimus5*>(RequestAPIRaw(kInterfaceVersion5));
        return cached;
    }

    // Acquire the v6 interface (drink idle). Cached. nullptr = Animus absent OR older than v6.
    [[nodiscard]] inline IVAnimus6* GetAPI6()
    {
        static IVAnimus6* cached =
            static_cast<IVAnimus6*>(RequestAPIRaw(kInterfaceVersion6));
        return cached;
    }

    // Acquire the v7 interface (disposition). Cached. nullptr = Animus absent OR older than v7.
    [[nodiscard]] inline IVAnimus7* GetAPI7()
    {
        static IVAnimus7* cached =
            static_cast<IVAnimus7*>(RequestAPIRaw(kInterfaceVersion7));
        return cached;
    }
}

#endif  // ADDICTIONFRAMEWORK_API_NO_GETPROC
