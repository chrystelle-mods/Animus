#pragma once

namespace Animus::DrinkIdle
{
    // Sheathe, play an animation event (the drink-potion idle by default), return to the default idle after
    // a_holdSeconds. Main thread.
    void Play(RE::Actor* a_actor, const char* a_event = "IdleDrinkPotion", float a_holdSeconds = 6.0f);
    void Tick();
}
