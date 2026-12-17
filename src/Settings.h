#pragma once

#include <map>
#include <string>

// User settings (Data/SKSE/Plugins/Animus/Settings.json); the category loader's *.json scan skips it by name.
// Written from the menu page; the file wins over the save.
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
    };
    FaceSettings& Faces();

    // HUD status icons; position on the 1280x720 HUD base, anchored top-left.
    struct WidgetSettings
    {
        bool  stress      = true;
        float x           = 140.0f;
        float y           = 640.0f;
    };
    WidgetSettings& Widgets();

    // World, player and SkyrimNet settings (DESIGN §5). Fields are bound directly by the menu page.
    struct PsycheSettings
    {
        // World
        int   sameSexPercent      = 5;     // % of NPCs attracted only to their own sex
        int   bisexualPercent     = 10;    // % attracted to both
        bool  useBodyGender       = true;  // Use SoS / TNG gender
        // SkyrimNet
        bool  snMemories          = true;  // lasting feelings saved as memories
        bool  snConversations     = true;  // what was said can change how NPCs feel about someone
        int   snNudges            = 2;     // 0 Off, 1 Rare, 2 Normal, 3 Often
        bool  snSubstanceActions  = true;  // NPCs can choose to drink, smoke or take something
        bool  snBuying            = true;  // ...and buy it from a merchant nearby
        bool  snAskPlayer         = true;  // ...and ask the player for it (Magelight UI)
        bool  snOnTheHouse        = false; // purchases cost them nothing
        bool  snShortLivedEvents  = false; // their uses stay in the scene, not in event history and memories
        bool  snChoices           = true;  // the player picks AI-written lines in the dialogue menu
        bool  snChoicesTalk       = true;  // "Let's talk..." on NPCs
        bool  snChoicesTyping     = true;  // "(Say something else)" in the menu
        int   snChoicesCount      = 3;     // 2-5
    };
    PsycheSettings& Psyche();

    // An attitude's world value: the player sees −50…+50, Attitudes::Multiplier turns it into ×0.5…×2.
    struct AttitudeValue
    {
        float value = 0.0f;
        int   flavor = 0;
        bool  operator==(const AttitudeValue&) const = default;
    };

    // The toward-you line: Same as everyone, or its own value and flavor.
    struct TowardYou
    {
        bool          custom = false;
        AttitudeValue own{};
        bool          operator==(const TowardYou&) const = default;
    };

    struct AttitudeSettings
    {
        // Amorous: value = intensity (multiplies libido), flavor = Subtle, Romantic, Playful, Lewd.
        AttitudeValue amorous{ 0.0f, 0 };
        TowardYou     amorousYou{};         // flavor 4 = Desires dragon blood
        bool          amorousYouOff   = false;
        bool          menToYou        = true;
        bool          womenToYou      = true;
        bool          spousesToYou    = true;
        AttitudeValue crude{};
        TowardYou     crudeYou{};
        AttitudeValue prudish{};
        TowardYou     prudishYou{};
        AttitudeValue irritable{};
        TowardYou     irritableYou{};
        AttitudeValue suspicious{};
        TowardYou     suspiciousYou{};
        AttitudeValue judgemental{};
        TowardYou     judgementalYou{};
        AttitudeValue nosy{};
        TowardYou     nosyYou{};
        int           faithful        = 1;  // 0 Low, 1 Normal, 2 High
        // Toward the Dragonborn
        AttitudeValue reverent{};
        AttitudeValue fearful{};
        AttitudeValue contemptuous{};
        bool          operator==(const AttitudeSettings&) const = default;
    };
    AttitudeSettings& Attitudes();

    // Skooma Whore tab (only shown with the patched SexLabSkoomaWhore.esp); written into SW's globals.
    struct SkoomaWhoreSettings
    {
        bool  effects            = true;
        float effectInterval     = 1.0f;
        int   highRiskChance     = 1;
        int   forcedDrugChance   = 30;
        bool  visuals            = true;
        int   lightVerminasPrice = 0;   // 0 normal, 1 light, 2 off
        int   lightMagesFriend   = 0;
        int   lightArchMage      = 0;
        bool  scum               = false;
        bool  comments           = false;
    };
    SkoomaWhoreSettings& SkoomaWhore();

    // Radiant Prostitution page: values by RadiantProstitution's setting keys, in the units the page shows. A key not
    // present takes that setting's default.
    std::map<std::string, float>& RadiantProstitution();
}
