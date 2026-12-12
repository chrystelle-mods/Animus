#pragma once

// Writes an NPC's lasting feelings (Id entries other than addictions) as SkyrimNet memories, one per feeling, so
// dialogue and other SkyrimNet mods can use them as reasons to act. The sentences are in
// Data/SKSE/Plugins/Animus/Memories/*.json.
namespace Animus::SkyrimNet::Memories
{
    void Load();    // kDataLoaded
    void Flush();   // main thread, every few seconds: sends what is waiting
    void Revert();
}
