#pragma once

#include <string>

namespace SKSE
{
    class SerializationInterface;
}

// Game-facing glue for Psyche: event sinks, the slow tick, condition factions, vector watches.
namespace Animus::Psyche::Runtime
{
    void OnPostLoad();
    void OnDataLoaded();
    void Tick(float a_deltaSeconds);  // every frame from the frame hook; throttled internally

    // A consumable was used by an actor (the cast sink calls this for the player and NPCs).
    void OnConsume(RE::Actor* a_actor, RE::AlchemyItem* a_item);
    void OnConsume(RE::Actor* a_actor, RE::IngredientItem* a_item);  // eaten, matched by keyword only

    void WatchVector(const std::string& a_vector, float a_threshold);

    // Did this NPC's relationship rank toward the player change since Animus first saw them?
    bool PlayerRankChanged(RE::Actor* a_actor, float& a_from, float& a_to);

    void Save(SKSE::SerializationInterface* a_intfc);
    bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version);
    void Revert();
}
