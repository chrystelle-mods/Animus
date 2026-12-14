#pragma once

// Menu pages (SKSE Menu Framework): Attitudes, Sexuality and SkyrimNet settings, the tuning inspector, the world event log.
// UI::Register places them.
namespace Animus::Psyche::Inspector
{
    void __stdcall RenderAttitudes();
    void __stdcall RenderSexuality();
    void __stdcall RenderSkyrimNet();
    void __stdcall RenderInspect();
    void __stdcall RenderWorldEvents();
}
