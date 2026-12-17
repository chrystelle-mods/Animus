#include "PCH.h"

#include "Addiction.h"
#include "Blackout.h"
#include "Casting.h"
#include "Choices.h"
#include "Config.h"
#include "Face.h"
#include "Hooks.h"
#include "OStimScene.h"
#include "Papyrus.h"
#include "RadiantProstitution.h"
#include "SkoomaWhore.h"
#include "SkoomingSkyrim.h"
#include "StatusHud.h"
#include "PluginAPI.h"
#include "Settings.h"
#include "UI.h"
#include "Psyche/Attitudes.h"
#include "Psyche/Definitions.h"
#include "Psyche/Engine.h"
#include "Psyche/Legacy.h"
#include "Psyche/Personality.h"
#include "Psyche/Runtime.h"
#include "Psyche/Scenes.h"
#include "Psyche/World.h"
#include "SkyrimNet/Bridge.h"
#include "SkyrimNet/Conversations.h"
#include "SkyrimNet/Memories.h"
#include "SkyrimNet/Actions.h"
#include "SkyrimNet/Signs.h"

using namespace SKSE;
using namespace SKSE::log;
using namespace SKSE::stl;

namespace {
    void InitializeLogging() {
        auto path = log_directory();
        if (!path) {
            report_and_fail("Animus: unable to lookup SKSE logs directory."sv);
        }
        *path /= PluginDeclaration::GetSingleton()->GetName();  // Animus.log
        *path += L".log";

        std::shared_ptr<spdlog::logger> log;
        if (IsDebuggerPresent()) {
            log = std::make_shared<spdlog::logger>("Global", std::make_shared<spdlog::sinks::msvc_sink_mt>());
        } else {
            log = std::make_shared<spdlog::logger>(
                "Global", std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true));
        }
        log->set_level(spdlog::level::info);
        log->flush_on(spdlog::level::info);

        spdlog::set_default_logger(std::move(log));
        spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] [%t] [%s:%#] %v");
    }

    // --- SKSE co-save callbacks (forward to the AddictionManager) ---
    void SaveCallback(SKSE::SerializationInterface* a_intfc) {
        Animus::AddictionManager::GetSingleton()->Save(a_intfc);
        Animus::Psyche::Engine::GetSingleton()->Save(a_intfc);
        Animus::Psyche::WorldLog::GetSingleton()->Save(a_intfc);
        Animus::Psyche::Runtime::Save(a_intfc);
        Animus::Psyche::Legacy::Save(a_intfc);
        Animus::SkyrimNet::Signs::Save(a_intfc);
        Animus::SkyrimNet::Actions::Save(a_intfc);
        Animus::SkoomaWhore::Save(a_intfc);
        Animus::SkoomingSkyrim::Save(a_intfc);
        Animus::RadiantProstitution::Save(a_intfc);
    }
    void LoadCallback(SKSE::SerializationInterface* a_intfc) {
        auto* af = Animus::AddictionManager::GetSingleton();
        af->BeginLoad();
        std::uint32_t type = 0, version = 0, length = 0;
        while (a_intfc->GetNextRecordInfo(type, version, length)) {
            if (af->LoadRecord(a_intfc, type, version)) continue;
            if (Animus::Psyche::Engine::GetSingleton()->LoadRecord(a_intfc, type, version)) continue;
            if (Animus::Psyche::WorldLog::GetSingleton()->LoadRecord(a_intfc, type, version)) continue;
            if (Animus::Psyche::Runtime::LoadRecord(a_intfc, type, version)) continue;
            if (Animus::Psyche::Legacy::LoadRecord(a_intfc, type, version)) continue;
            if (Animus::SkyrimNet::Signs::LoadRecord(a_intfc, type, version)) continue;
            if (Animus::SkyrimNet::Actions::LoadRecord(a_intfc, type, version)) continue;
            if (Animus::SkoomaWhore::LoadRecord(a_intfc, type, version)) continue;
            if (Animus::SkoomingSkyrim::LoadRecord(a_intfc, type, version)) continue;
            if (Animus::RadiantProstitution::LoadRecord(a_intfc, type, version)) continue;
            logger::warn("Animus: unexpected record {:08X}, skipping.", type);
        }
    }
    void RevertCallback(SKSE::SerializationInterface* a_intfc) {
        Animus::AddictionManager::GetSingleton()->Revert();
        Animus::Psyche::Engine::GetSingleton()->Revert();
        Animus::Psyche::WorldLog::GetSingleton()->Revert();
        Animus::Psyche::Runtime::Revert();
        Animus::Psyche::Scenes::Revert();
        Animus::Psyche::Legacy::Revert();
        Animus::SkyrimNet::Memories::Revert();
        Animus::SkyrimNet::Conversations::Revert();
        Animus::SkyrimNet::Signs::Revert();
        Animus::SkyrimNet::Actions::Revert();
        Animus::SkoomaWhore::Revert();
        Animus::SkoomingSkyrim::Revert();
        Animus::RadiantProstitution::Revert();
    }

    void MessageHandler(SKSE::MessagingInterface::Message* a_msg) {
        switch (a_msg->type) {
            case SKSE::MessagingInterface::kPostLoad:
                // Pure engine-code vtable hook — safe to install here.
                Animus::Hooks::Install();
                Animus::OStimScene::Init();
                // Push the C++ integration interface to any listener (order-independent: consumers
                // register their "Animus"-filtered listener in their own SKSEPlugin_Load).
                Animus::PluginAPI::BroadcastInterface();
                Animus::Psyche::Runtime::OnPostLoad();
                break;
            case SKSE::MessagingInterface::kPostLoadGame:
            case SKSE::MessagingInterface::kNewGame:
                Animus::AddictionManager::GetSingleton()->CureDisabledCategories();
                Animus::Face::Reset();
                Animus::StatusHud::Reset();
                Animus::SkoomaWhore::PushSettings();
                Animus::SkyrimNet::RegisterEventSchema();
                Animus::Choices::Reset();
                break;
            case SKSE::MessagingInterface::kDataLoaded:
                Animus::Settings::Load();
                Animus::Config::Load();          // parse JSON, register categories, stamp ENIT
                Animus::BlackoutManager::GetSingleton()->Init();  // fade imods + scenario registry
                Animus::UI::Register();           // SKSE Menu Framework page (no-op if absent)
                Animus::SkoomaWhore::PushSettings();
                Animus::CastingSpike::Install();  // consumption sink (player + NPCs)
                Animus::Psyche::Definitions::GetSingleton()->Load();
                Animus::Psyche::PersonalityStore::GetSingleton()->Load();
                Animus::Psyche::Attitudes::Load();
                Animus::Psyche::Runtime::OnDataLoaded();
                Animus::SkoomingSkyrim::Install();
                Animus::Choices::Install();
                logger::info("kDataLoaded reached — Animus is live.");
                break;
            default:
                break;
        }
    }
}  // namespace

extern "C" DLLEXPORT constinit auto SKSEPlugin_Version = []() {
    SKSE::PluginVersionData v;
    v.PluginVersion(REL::Version("0.1.0.0"sv));
    v.PluginName("Animus");
    v.UsesAddressLibrary();  // one DLL across SE / AE / VR
    v.UsesNoStructs();
    return v;
}();

extern "C" DLLEXPORT bool SKSEPlugin_Query(const SKSE::QueryInterface*, SKSE::PluginInfo* a_info) {
    a_info->infoVersion = SKSE::PluginInfo::kVersion;
    a_info->name = "Animus";
    a_info->version = 0x00010000;  // 0.1.0.0 packed
    return true;
}

extern "C" DLLEXPORT bool SKSEPlugin_Load(const LoadInterface* a_skse) {
    InitializeLogging();

    auto* plugin = PluginDeclaration::GetSingleton();
    logger::info("{} {} is loading...", plugin->GetName(), plugin->GetVersion());

    Init(a_skse);

    if (!SKSE::GetMessagingInterface()->RegisterListener(MessageHandler)) {
        return false;
    }

    if (auto* papyrus = SKSE::GetPapyrusInterface()) {
        papyrus->Register(Animus::Papyrus::Bind);
    }

    if (auto* serial = SKSE::GetSerializationInterface()) {
        serial->SetUniqueID(Animus::AddictionManager::kSerializationID);
        serial->SetSaveCallback(SaveCallback);
        serial->SetLoadCallback(LoadCallback);
        serial->SetRevertCallback(RevertCallback);
        logger::info("Animus: registered co-save serialization callbacks.");
    }

    logger::info("{} finished loading.", plugin->GetName());
    return true;
}
