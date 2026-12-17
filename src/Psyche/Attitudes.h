#pragma once

#include <string>

// World attitudes (docs/ATTITUDES_PLAN.md). Each setting multiplies a per-NPC natural value from personality and factions,
// so NPCs keep their order whatever the slider says.
namespace Animus::Psyche::Attitudes
{
    void Load();  // kDataLoaded: wording files in SKSE/Plugins/Animus/Attitudes/

    float Multiplier(float a_value);  // −50…+50 → ×0.5…×2

    enum class AmorousFlavor : int { Subtle, Romantic, Playful, Lewd, DragonBlood };

    // Amorous
    float LibidoMultiplier();                                  // the world intensity
    float InterestTowardPlayerRatio();                         // the toward-you intensity on top of the world one
    bool  AllowedTowardPlayer(RE::Actor* a_actor);             // Off, Men / Women can be amorous toward you
    bool  SpousesTowardPlayer();
    AmorousFlavor Amorous(RE::Actor* a_actor, bool a_towardPlayer);

    // Numbers used by the engine and runtime
    float Patience(RE::Actor* a_actor, float a_patience, bool a_towardPlayer);  // Irritable applied
    float Offence(bool a_towardPlayer);                                          // Irritable: how much worse a slight lands
    float Outsider(RE::Actor* a_actor, RE::Actor* a_target);                     // Suspicious of outsiders, 0…3
    float NudityArousalScale(RE::Actor* a_actor);                                // Prudish toward you
    bool  Scandalised(RE::Actor* a_actor, bool a_towardPlayer);
    float Judgement(RE::Actor* a_actor, bool a_towardPlayer);                    // Judgemental position
    float NoticeChance();                                                        // Nosy toward everyone

    struct Regard
    {
        float reverent     = 0.0f;  // 0…1
        float fearful      = 0.0f;
        float contemptuous = 0.0f;
        bool  starstruck   = false;
        bool  resentful    = false;
    };
    Regard TowardDragonborn(RE::Actor* a_actor);

    // SkyrimNet: how this NPC talks, one line per attitude that shows.
    std::string Text(RE::Actor* a_actor);
    // Inspector: every per-NPC value.
    std::string Describe(RE::Actor* a_actor);

    void ApplyPreset(int a_preset);
    bool MatchesPreset(int a_preset);  // the current settings are exactly what the preset sets
    inline constexpr const char* kPresets[] = { "As written", "Romantic Skyrim", "Rough Skyrim", "Dragon's seed", "Feared" };
}
