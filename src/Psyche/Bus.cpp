#include "Psyche/Bus.h"

namespace Animus::Psyche
{
    void SendModEvent(const char* a_name, std::string a_str, float a_num, RE::TESForm* a_sender)
    {
        const std::string name = a_name;
        auto send = [name, str = std::move(a_str), a_num, a_sender]() {
            SKSE::ModCallbackEvent ev{ RE::BSFixedString(name), RE::BSFixedString(str), a_num, a_sender };
            if (auto* src = SKSE::GetModCallbackEventSource()) {
                src->SendEvent(&ev);
            }
        };
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask(send);
        } else {
            send();
        }
    }

    void Notify(const std::string& a_text)
    {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([a_text]() { RE::SendHUDMessage::ShowHUDMessage(a_text.c_str()); });
        }
    }
}
