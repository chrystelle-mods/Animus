#pragma once

// The player's expression while drunk, high, stoned or wired. Writes the engine's face data directly; MFG Fix
// (soft dependency) is what makes it stick, so nothing runs without it. Off when SkyrimNet is loaded. Released
// during dialogue, OStim scenes, and while another mod holds the face. Main thread only.
namespace Animus::Face
{
    bool Available();
    void Tick(float a_delta);
    void Hold(RE::Actor* a_actor, float a_seconds);
    void Reset();  // on load: forget what was applied
}
