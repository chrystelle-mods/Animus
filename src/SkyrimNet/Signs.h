#pragma once

#include <string>

// What an addiction looks like to others (Data/SKSE/Plugins/Animus/Signs/*.json): a line in the listener view by
// addiction level, and a SkyrimNet memory for an NPC who talked with the addict. Player levels come from the
// addiction curves, NPC levels from their addiction entry.
namespace Animus::SkyrimNet::Signs
{
    void Load();                         // kDataLoaded
    void Refresh();                      // main thread, every few seconds: player levels for the decorator thread
    std::string Text(RE::Actor* a_actor);  // any thread
    void OnDialogue(const char* a_json); // SkyrimNet's thread pool
    void Save(SKSE::SerializationInterface* a_intfc);
    bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version);
    void Revert();
}
