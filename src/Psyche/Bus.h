#pragma once

#include <string>

namespace Animus::Psyche
{
    // Sends an SKSE mod event (sender = the actor). Safe from any thread: queued to the main thread.
    void SendModEvent(const char* a_name, std::string a_str, float a_num, RE::TESForm* a_sender);
    // HUD message (no period at the end, per house style).
    void Notify(const std::string& a_text);
}
