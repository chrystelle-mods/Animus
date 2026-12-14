#pragma once

// Skooma Whore patch (SexLabSkoomaWhore.esp carrying the patch marker): its settings tab and the compelled drink.
namespace Animus::SkoomaWhore
{
    [[nodiscard]] bool IsPatched();
    void PushSettings();       // the tab's settings into SW's globals. Main thread.
    void CompelDrink();        // drink a carried SW drug with the drink idle. Main thread.
    void __stdcall RenderTab();   // SKSE Menu Framework render thread
}
