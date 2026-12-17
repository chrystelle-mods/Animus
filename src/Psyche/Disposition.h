#pragma once

#include "Psyche/Model.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

// How one NPC feels about another person, with the reasons (docs/DISPOSITION_PLAN.md). No game calls in here, so the
// math can be tested on its own. Weights are −1…+1 internally; the API shows −100…+100.
namespace Animus::Psyche
{
    enum class MemoryState : std::uint8_t { None, Waiting, Sending };

    struct Reason
    {
        float         weight  = 0.0f;   // at `time`
        float         created = 0.0f;
        float         time    = 0.0f;   // last time it happened
        std::uint16_t count   = 1;
        std::string   cause;            // "rescued", "attacked"… "" = not known
        std::string   note;             // another mod's own sentence
        std::uint32_t other      = 0;   // a second person involved: who they killed
        Visibility    visibility = Visibility::Private;
        bool          lasting    = false;  // never fades below half, whatever its weight
        bool          seeded     = false;  // backstory: never fades, rebuilt from data on load
        std::int32_t  memoryId    = 0;
        MemoryState   memory      = MemoryState::None;
        std::uint8_t  memoryTries = 0;
    };

    struct PersonState
    {
        std::uint32_t       ref      = 0;          // the actor last seen or named, for memories
        float               lastSeen = -1000.0f;   // not saved
        Reason              rest;                  // what forgotten reasons still add up to
        std::vector<Reason> reasons;
    };

    // The holder's facets that bend fading.
    struct Temper
    {
        float forgivingness  = 0.0f;
        float sentimentality = 0.0f;
    };

    inline constexpr std::size_t kMaxReasons   = 5;
    inline constexpr float       kStrongReason = 0.4f;

    inline float ReasonNow(const Reason& a_r, float a_now, const Temper& a_t)
    {
        if (a_r.seeded) return a_r.weight;
        const float size   = std::abs(a_r.weight);
        const bool  strong = a_r.lasting || size > kStrongReason;
        const float days   = strong ? 120.0f : size >= 0.15f ? 30.0f : 5.0f;
        const float bend   = std::exp2(a_r.weight < 0.0f ? -a_t.forgivingness : a_t.sentimentality);
        const float age    = std::max(0.0f, a_now - a_r.time);
        const float left   = std::exp2(-age / (24.0f * days * bend));
        return a_r.weight * (strong ? std::max(0.5f, left) : left);
    }

    // Up to 60 reads as it is; beyond that it flattens toward 100.
    inline float SoftCap(float a_v)
    {
        const float size = std::abs(a_v);
        return size <= 0.6f ? a_v : std::copysign(0.6f + 0.4f * std::tanh((size - 0.6f) / 0.4f), a_v);
    }

    inline float FeelingToward(const PersonState* a_p, float a_start, float a_now, const Temper& a_t)
    {
        float sum = a_start;
        if (a_p) {
            sum += ReasonNow(a_p->rest, a_now, a_t);
            for (const auto& r : a_p->reasons) sum += ReasonNow(r, a_now, a_t);
        }
        return SoftCap(sum);
    }

    // Adds a reason, or strengthens the one it repeats. Returns true when it is new or stronger.
    inline bool AddReason(PersonState& a_p, Reason a_new, float a_now, const Temper& a_t)
    {
        a_new.weight = Clamp1(a_new.weight);
        if (a_new.weight == 0.0f) return false;
        if (a_new.created <= 0.0f) a_new.created = a_now;
        a_new.time = a_new.created;

        for (auto& r : a_p.reasons) {
            if (r.seeded || r.cause != a_new.cause || r.note != a_new.note || (r.weight < 0.0f) != (a_new.weight < 0.0f)) continue;
            const float before = std::abs(ReasonNow(r, a_now, a_t));
            const float add    = std::abs(a_new.weight);
            const bool  again  = a_new.time - r.time >= 1.0f;  // blows in one fight are one attack
            if (again) ++r.count;
            const float size = std::min(1.0f, std::max(add, again ? before + add / static_cast<float>(r.count) : before));
            r.weight     = std::copysign(size, r.weight);
            r.time       = std::max(r.time, a_new.time);
            r.visibility = std::max(r.visibility, a_new.visibility);
            r.lasting    = r.lasting || a_new.lasting;
            if (a_new.other) r.other = a_new.other;
            return size > before + 0.001f;
        }
        a_p.reasons.push_back(std::move(a_new));

        const auto own = std::ranges::count_if(a_p.reasons, [](const Reason& r) { return !r.seeded; });
        if (static_cast<std::size_t>(own) > kMaxReasons) {
            auto weakest = a_p.reasons.end();
            for (auto it = a_p.reasons.begin(); it != a_p.reasons.end(); ++it) {
                if (it->seeded) continue;
                if (weakest == a_p.reasons.end() || std::abs(ReasonNow(*it, a_now, a_t)) < std::abs(ReasonNow(*weakest, a_now, a_t))) weakest = it;
            }
            a_p.rest.weight = Clamp1(ReasonNow(a_p.rest, a_now, a_t) + ReasonNow(*weakest, a_now, a_t));
            a_p.rest.time   = a_now;
            a_p.reasons.erase(weakest);
        }
        return true;
    }

    // Drops what has faded away. Returns true when nothing but backstory is left.
    inline bool Forget(PersonState& a_p, float a_now, const Temper& a_t)
    {
        const auto gone = [&](const Reason& r) { return !r.seeded && std::abs(ReasonNow(r, a_now, a_t)) < 0.02f; };
        std::erase_if(a_p.reasons, gone);
        if (gone(a_p.rest)) a_p.rest = {};
        return a_p.rest.weight == 0.0f && std::ranges::all_of(a_p.reasons, &Reason::seeded);
    }

    // A sentence cut to 200 bytes, never inside a character.
    inline std::string Shorten(std::string a_text)
    {
        if (a_text.size() <= 200) return a_text;
        std::size_t end = 200;
        while (end > 0 && (static_cast<unsigned char>(a_text[end]) & 0xC0) == 0x80) --end;
        a_text.resize(end);
        return a_text;
    }

    inline const char* DispositionBand(float a_v)
    {
        return a_v <= -0.7f ? "hates" : a_v <= -0.3f ? "dislikes" : a_v <= -0.1f ? "wary" : a_v < 0.1f ? "neutral"
             : a_v < 0.3f ? "likes" : a_v < 0.7f ? "fond" : "devoted";
    }
}
