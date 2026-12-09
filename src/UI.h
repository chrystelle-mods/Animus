#pragma once

// Animus — the in-game Blackout Scenarios page, built on the SKSE Menu Framework. Register() is a no-op when
// the framework isn't installed, so it's always safe to call (Animus does not hard-depend on it).

namespace Animus::UI
{
    void Register();
}
