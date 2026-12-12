#pragma once

// A dedicated arousal mod (OSL Aroused or SLO Aroused NG), when installed, owns arousal.
// Animus reads it and adds its own causes into it (DESIGN §4.2).
namespace Animus::Psyche::ExternalArousal
{
    void        Detect();
    bool        Present();
    const char* Name();

    // Last value read on the update tick, 0…1. False when not read yet.
    bool Cached(RE::Actor* a_actor, float& a_out);

    // Main thread only (the update tick). a_contribution is Animus's own share, -100…100.
    void Refresh(RE::Actor* a_actor, float a_contribution);

    // Any thread; queued to the main thread. 0…1 scale.
    void Add(RE::Actor* a_actor, float a_amount);
    void Set(RE::Actor* a_actor, float a_value);
}
