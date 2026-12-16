#pragma once

#include <functional>
#include <string>
#include <vector>

// The player picks lines in the vanilla dialogue menu (docs/DIALOGUE_CHOICES_PLAN.md). Needs SkyrimNet; without it
// nothing shows and Open does nothing. Everything here runs on the main thread.
namespace Animus::Choices
{
    inline constexpr int kLeft   = -1;  // closed the menu without picking
    inline constexpr int kFailed = -2;  // the menu did not open
    inline constexpr int kTyped  = -3;  // picked "say something else"

    using Callback = std::function<void(int a_index)>;

    void Install();  // kDataLoaded
    void Tick();     // every frame
    void Reset();    // save loaded or new game

    bool Available();
    // Opens the dialogue menu with up to five lines. False when it can't start now; otherwise a_done gets the index.
    bool Open(RE::Actor* a_npc, std::vector<std::string> a_lines, Callback a_done);
}
