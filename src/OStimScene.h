#pragma once

// OStim's own thread interface. Framework Unifier's OStim adapter answers it too, for SexLab scenes.
namespace Animus::OStimScene
{
    void Init();           // kPostLoad
    bool PlayerInScene();  // main thread
}
