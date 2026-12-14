#include "StressFear.h"

namespace
{
    RE::TESGlobal* g_total   = nullptr;
    RE::TESGlobal* g_enabled = nullptr;
    bool           g_looked  = false;

    void Resolve()
    {
        if (g_looked) {
            return;
        }
        if (auto* dh = RE::TESDataHandler::GetSingleton()) {
            g_total   = dh->LookupForm<RE::TESGlobal>(0x801, "Stress and Fear.esp");
            g_enabled = dh->LookupForm<RE::TESGlobal>(0x8A5, "Stress and Fear.esp");
            g_looked  = true;
        }
    }

    bool Enabled()
    {
        Resolve();
        return g_total && !(g_enabled && g_enabled->value <= 0.0f);
    }
}

namespace Animus::StressFear
{
    float Current()
    {
        return Enabled() ? g_total->value : -1.0f;
    }

    bool Installed()
    {
        Resolve();
        return g_total != nullptr;
    }
}
