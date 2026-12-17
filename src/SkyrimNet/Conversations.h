#pragma once

// After a conversation, asks the model once per NPC whether the other person did anything they would still remember in a
// month. If so it becomes a reason in their disposition (docs/DISPOSITION_PLAN.md). The NPC's own tone and what they
// already feel are kept out of the question, so a cold NPC doesn't talk themselves into disliking someone.
namespace Animus::SkyrimNet::Conversations
{
    void OnLine(const char* a_json);  // SkyrimNet's thread pool
    void Tick();                      // main thread, every few seconds
    void Revert();
}
