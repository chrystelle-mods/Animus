#pragma once

// HUD status icon (player): the stress level from Stress and Fear. Same look as OMania's icons, in its own
// container so the two rows sit side by side.
namespace Animus::StatusHud
{
    void Tick();   // main loop
    void Reset();  // on load: the next reading is a baseline, not a change
}
