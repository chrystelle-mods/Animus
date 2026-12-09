#include "PCH.h"

#include "Addiction.h"
#include "Blackout.h"
#include "Casting.h"
#include "Config.h"
#include "Hooks.h"
#include "Papyrus.h"
#include "PluginAPI.h"
#include "Settings.h"
#include "UI.h"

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
    }
    void LoadCallback(SKSE::SerializationInterface* a_intfc) {
        Animus::AddictionManager::GetSingleton()->Load(a_intfc);
    }
    void RevertCallback(SKSE::SerializationInterface* a_intfc) {
        Animus::AddictionManager::GetSingleton()->Revert();
    }

    void MessageHandler(SKSE::MessagingInterface::Message* a_msg) {
        switch (a_msg->type) {
            case SKSE::MessagingInterface::kPostLoad:
                // Pure engine-code vtable hook — safe to install here.
                Animus::Hooks::Install();
                // Push the C++ integration interface to any listener (order-independent: consumers
                // register their "Animus"-filtered listener in their own SKSEPlugin_Load).
                Animus::PluginAPI::BroadcastInterface();
                break;
            case SKSE::MessagingInterface::kPostLoadGame:
            case SKSE::MessagingInterface::kNewGame:
                Animus::AddictionManager::GetSingleton()->CureDisabledCategories();
                break;
            case SKSE::MessagingInterface::kDataLoaded:
                Animus::Settings::Load();
                Animus::Config::Load();          // parse JSON, register categories, stamp ENIT
                Animus::BlackoutManager::GetSingleton()->Init();  // fade imods + scenario registry
                Animus::UI::Register();           // SKSE Menu Framework page (no-op if absent)
                Animus::CastingSpike::Install();  // recon: log player casts + school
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
