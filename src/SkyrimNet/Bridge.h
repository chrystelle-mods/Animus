#pragma once

#include <string>
#include <unordered_map>

// Animus's optional SkyrimNet layer (DESIGN §3). Every call is a no-op when SkyrimNet isn't installed.
namespace Animus::SkyrimNet
{
    bool Connect();     // kDataLoaded: resolve SkyrimNet's API and register decorators
    bool IsConnected();

    // Persistent event (enters event history and can become memories), audience = nearby.
    void StateChange(RE::Actor* a_actor, const std::string& a_line);
    // Short-lived event for the game master to act on or ignore (tier 3).
    void Nudge(RE::Actor* a_actor, const std::string& a_key, const std::string& a_line, int a_ttlMs);
    // World knowledge scoped by a condition expression ("" = everyone).
    void WorldKnowledge(const std::string& a_text, const std::string& a_condition, const std::string& a_label);
    // Ask the model to score a generated bio's facets (runtime scoring, DESIGN §2.8). Throttled.
    void RequestScoring(RE::Actor* a_actor);

    // Prose renderers (also used by the inspector).
    std::string StateText(RE::Actor* a_actor);    // the NPC's own prompt: mood, Id, intoxication, moved facets
    std::string VisibleText(RE::Actor* a_actor);  // what others can see or know
    std::string PullsText(RE::Actor* a_actor);    // high vectors as worded tendencies (tier 2)
    std::string InlineText(RE::Actor* a_actor);   // all of it in one line, for lists of people

    // Who can't be given anything to do right now, and why ("is currently …"). Main thread.
    void UpdateBusy(const std::unordered_map<RE::FormID, std::string>& a_busy);
}
