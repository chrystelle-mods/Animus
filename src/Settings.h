#pragma once

// User settings (Data/SKSE/Plugins/Animus_Settings.json), kept outside the Animus/ config folder so the category
// loader's *.json scan never reads it. Written from the menu page; the file wins over the save.
namespace Animus::Settings
{
    void Load();
    void Save();

    // Per-category switch. A category absent from the file is on.
    bool IsCategoryEnabled(const std::string& a_name);
    void SetCategoryEnabled(const std::string& a_name, bool a_on);

    // Chance (%) per consumption, once a category is over its blackout threshold, that the player blacks out.
    int  BlackoutChance();
    int* BlackoutChancePtr();

    // Player expressions (need MFG Fix).
    struct FaceSettings
    {
        bool drunk      = true;
        bool high       = true;
        bool stoned     = true;
        bool wired      = true;
        bool frustrated = true;
    };
    FaceSettings& Faces();

    // World, player and SkyrimNet settings (DESIGN §5). Fields are bound directly by the menu page.
    struct PsycheSettings
    {
        // World
        int   sameSexPercent      = 5;     // % of NPCs attracted only to their own sex
        int   bisexualPercent     = 10;    // % attracted to both
        float worldLibido         = 0.0f;  // −50…+50, added to every NPC's libido when read
        int   faithfulness        = 1;     // 0 Low, 1 Normal, 2 High
        bool  useBodyGender       = true;  // Use SoS / TNG gender
        bool  worldEvents         = true;
        int   worldEventStrength  = 1;     // 0 Low, 1 Normal, 2 High
        // Player
        bool  romance             = true;
        bool  approachMen         = true;
        bool  approachWomen       = true;
        bool  spousesInterested   = true;
        bool  reactToPlayerState  = true;
        bool  cravingMessages     = true;
        // SkyrimNet
        bool  snPulls             = true;
        bool  snMemories          = true;  // lasting feelings saved as memories
        int   snNudges            = 2;     // 0 Off, 1 Rare, 2 Normal, 3 Often
    };
    PsycheSettings& Psyche();
}
