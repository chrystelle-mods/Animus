#pragma once

#include <mutex>
#include <string>
#include <vector>

namespace SKSE
{
    class SerializationInterface;
}

namespace Animus::Psyche
{
    enum class WorldEventType : std::uint8_t { Death, DragonAttack, Battle, QuestOutcome, Victory };

    // One entry in the shared world event log (DESIGN §2.5). NPCs read it lazily when next evaluated.
    struct WorldEvent
    {
        std::uint32_t  id       = 0;
        WorldEventType type     = WorldEventType::Death;
        float          time     = 0.0f;
        RE::FormID     location = 0;  // where it happened (a BGSLocation)
        RE::FormID     subject  = 0;  // the dead NPC's base record, the battle's losing faction, …
        RE::FormID     cause    = 0;  // the killer actor, if any
        bool           causeKnown = false;  // witnessed, or the killer got a bounty
        float          strength = 1.0f;
        std::string    text;          // for SkyrimNet world knowledge
    };

    class WorldLog
    {
    public:
        static WorldLog* GetSingleton();

        std::uint32_t Add(WorldEvent a_event);
        std::vector<WorldEvent> Since(std::uint32_t a_cursor) const;
        std::uint32_t LastId() const;
        std::vector<WorldEvent> Recent(std::size_t a_max) const;

        void Save(SKSE::SerializationInterface* a_intfc);
        bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version);
        void Revert();

        static constexpr std::uint32_t kRecord  = 'PSWL';
        static constexpr std::uint32_t kVersion = 1;

    private:
        void Prune();

        mutable std::mutex      _lock;
        std::vector<WorldEvent> _events;
        std::uint32_t           _nextId = 1;
    };

    // Is a_inner the same location as a_outer, or nested inside it?
    bool LocationWithin(RE::BGSLocation* a_inner, RE::BGSLocation* a_outer);
}
