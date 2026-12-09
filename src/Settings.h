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
}
