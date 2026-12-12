#pragma once

// Sex scenes from OStim and SexLab, reported by the AnimusScenes listener quest. With Framework Unifier
// installed, an adapted framework's events are re-emitted copies and are ignored.
namespace Animus::Psyche::Scenes
{
    void Init();  // kDataLoaded: asks each framework DLL whether it is Framework Unifier's adapter

    enum class Kind : std::int32_t { Update = 0, Climax = 1, End = 2 };

    void Report(const std::string& a_source, std::int32_t a_thread, Kind a_kind,
                const std::vector<RE::Actor*>& a_actors, const std::vector<RE::Actor*>& a_victims);

    bool IsInScene(RE::Actor* a_actor);
    bool IsVictim(RE::Actor* a_actor);

    // SexLab Aroused's stored orgasm date (StorageUtil "SLAroused.LastOrgasmDate", game days), which
    // some mods read directly.
    void WriteLegacyOrgasmDate(RE::Actor* a_actor);
}
