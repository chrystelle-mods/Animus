#include "OStimScene.h"

#include "PluginInterface/InterfaceExchangeMessage.h"
#include "PluginInterface/Threading/ThreadInterface.h"

namespace
{
    OStim::ThreadInterface* g_threads = nullptr;
}

void Animus::OStimScene::Init()
{
    OStim::InterfaceExchangeMessage msg;
    SKSE::GetMessagingInterface()->Dispatch(OStim::InterfaceExchangeMessage::MESSAGE_TYPE, &msg,
                                            sizeof(OStim::InterfaceExchangeMessage), "OStim");
    if (msg.interfaceMap) {
        g_threads = static_cast<OStim::ThreadInterface*>(msg.interfaceMap->queryInterface(OStim::ThreadInterface::NAME));
    }
    logger::info("OStim thread interface: {}.", g_threads ? "found" : "not found");
}

bool Animus::OStimScene::PlayerInScene()
{
    return g_threads && g_threads->getThread(0) != nullptr;  // the player's thread is always 0
}
