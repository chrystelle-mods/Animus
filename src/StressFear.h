#pragma once

// Stress and Fear.esp's total stress global (0-100); -1 when the mod is absent or switched off.
namespace Animus::StressFear
{
    [[nodiscard]] float Current();
    [[nodiscard]] bool  Installed();
}
