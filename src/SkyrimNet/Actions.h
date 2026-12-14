#pragma once

#include <string>

// SkyrimNet actions for an NPC choosing to use a substance (docs/SN_ACTIONS_PLAN.md).
namespace Animus::SkyrimNet::Actions
{
    void Register();                            // from Connect, once SkyrimNet is found
    std::string Carried(RE::Actor* a_actor);    // decorator: what the NPC carries, by substance (any thread)
    void Refresh();                             // main thread, every few seconds: rebuilds what Carried reads
    bool TakeExpectedUse(RE::Actor* a_actor, RE::AlchemyItem* a_item);  // the cast event of a use an action already counted

    void Save(SKSE::SerializationInterface* a_intfc);
    bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version);
    void Revert();
}
