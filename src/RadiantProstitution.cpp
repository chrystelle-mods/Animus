#include "RadiantProstitution.h"

#include "Settings.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <mutex>
#include <string>

#include "SKSEMenuFramework.h"

namespace ImGui = ImGuiMCP;

namespace
{
    constexpr const char* kPlugin = "MF_RadiantProstitution.esp";
    constexpr const char* kScript = "mf_Handler_Config";

    constexpr RE::FormID kDebugGlobal  = 0x0B758A;  // RPPatchDebug, only in the patch's esp
    constexpr RE::FormID kHandlerQuest = 0x000D62;  // mf_Prostitute_Handler, holds mf_Handler_Config
    constexpr RE::FormID kTotalClients = 0x0063E2;
    constexpr RE::FormID kFaction      = 0x00BA68;  // mf_ProstituteFaction
    constexpr RE::FormID kRandomQuests = 0x01B354;
    constexpr RE::FormID kHomeJobs     = 0x061ADD;
    constexpr RE::FormID kCampJobs     = 0x061ADE;
    constexpr RE::FormID kDebt         = 0x0B6A86;  // mf_Debt
    constexpr RE::FormID kMaxDebt      = 0x0B6A87;
    constexpr RE::FormID kCrimeDebt    = 0x0B6A88;

    constexpr std::uint32_t kStateRecord  = 'PRPS';
    constexpr std::uint32_t kStateVersion = 1;

    std::mutex                               g_stateLock;
    Animus::RadiantProstitution::State       g_state;

    std::string NameOf(RE::Actor* a_actor)
    {
        const char* n = a_actor ? a_actor->GetDisplayFullName() : nullptr;
        return n && n[0] ? n : "";
    }

    // Main thread.
    void ReadProgress()
    {
        auto* dh     = RE::TESDataHandler::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!dh || !player) {
            return;
        }
        int         rank = -1;
        std::string title;
        if (auto* faction = dh->LookupForm<RE::TESFaction>(kFaction, kPlugin); faction && player->IsInFaction(faction)) {
            rank  = player->GetFactionRank(faction, true);
            int i = 0;
            for (auto* data : faction->rankData) {
                if (data && i == rank) {
                    const bool  female = player->GetActorBase() && player->GetActorBase()->IsFemale();
                    const char* t      = female ? data->femaleRankTitle.c_str() : data->maleRankTitle.c_str();
                    title              = t ? t : "";
                    break;
                }
                ++i;
            }
        }
        const auto global = [dh](RE::FormID a_id) {
            auto* g = dh->LookupForm<RE::TESGlobal>(a_id, kPlugin);
            return g ? static_cast<int>(g->value) : 0;
        };
        std::scoped_lock l(g_stateLock);
        g_state.rank       = rank;
        g_state.title      = std::move(title);
        g_state.clients    = global(kTotalClients);
        g_state.debt       = g_state.lender ? global(kDebt) : 0;
        g_state.debtLimit  = global(kMaxDebt);
        g_state.crimeLimit = global(kCrimeDebt);
    }

    enum class Kind { kFloat, kInt, kToggle };
    enum class Tab { kSettings, kQuests };

    struct Option
    {
        const char* key;      // the key mf_Handler_Config.RPSet takes
        const char* label;
        Kind        kind;
        float       min;
        float       max;
        float       def;      // the original's default
        const char* format;
        const char* section;  // "" = no heading
        Tab         tab;
    };

    // In the units the page shows; RPSet converts hours to RP's days.
    constexpr Option kOptions[] = {
        { "rankStride", "Rank Hurdle", Kind::kInt, 1, 20, 5, "%d", "", Tab::kSettings },
        { "npcHire", "Enable NPCs to hire tavern wenches", Kind::kToggle, 0, 1, 0, nullptr, "", Tab::kSettings },
        { "limitHours", "Limit working hours to 5pm until 3am", Kind::kToggle, 0, 1, 1, nullptr, "", Tab::kSettings },
        { "hirePrice", "Price to hire a tavern wench", Kind::kFloat, 0, 100, 50, "%.0f septims", "", Tab::kSettings },

        { "baseGold", "Base gold per client", Kind::kFloat, 0, 100, 50, "%.0f septims", "Rewards", Tab::kSettings },
        { "madameCut", "Madame's cut", Kind::kFloat, 0, 100, 30, "%.0f%%", "Rewards", Tab::kSettings },
        { "goldPerRank", "Gold bonus per rank", Kind::kFloat, 0, 20, 20, "%.0f septims", "Rewards", Tab::kSettings },
        { "goldPerSpeech", "Gold bonus per point of Speech", Kind::kFloat, 0, 2, 1, "%.1f septims", "Rewards", Tab::kSettings },
        { "tip", "Tip modifier", Kind::kFloat, 0, 3, 1.5f, "%.1fx", "Rewards", Tab::kSettings },
        { "oral", "Oral modifier", Kind::kFloat, 0, 4, 1.5f, "%.1fx", "Rewards", Tab::kSettings },
        { "anal", "Anal modifier", Kind::kFloat, 0, 4, 1.8f, "%.1fx", "Rewards", Tab::kSettings },
        { "vaginal", "Vaginal modifier", Kind::kFloat, 0, 4, 2.0f, "%.1fx", "Rewards", Tab::kSettings },
        { "rape", "Rape modifier", Kind::kFloat, 0, 4, 1.0f, "%.1fx", "Rewards", Tab::kSettings },

        { "bountyDown", "Bounty multiplier down rate", Kind::kFloat, 0.02f, 1, 0.1f, "%.2f", "Punishment", Tab::kSettings },
        { "bountyUp", "Bounty multiplier up rate", Kind::kFloat, 0.1f, 4, 1.0f, "%.1f", "Punishment", Tab::kSettings },
        { "bountyMax", "Maximum bounty multiplier", Kind::kFloat, 2, 100, 10, "%.1f", "Punishment", Tab::kSettings },

        { "initialDebt", "Initial debt when enslaved (Simple Slavery)", Kind::kInt, 1000, 30000, 6000, "%d septims", "Indebtedness", Tab::kSettings },
        { "interest", "Daily interest rate", Kind::kInt, 1, 100, 10, "%d%%", "Indebtedness", Tab::kSettings },

        { "failCooldown", "Fail cooldown", Kind::kFloat, 0, 24, 24, "%.0f hours", "", Tab::kQuests },
        { "restrictToTown", "Restrict free-roam to the current innkeeper's town", Kind::kToggle, 0, 1, 1, nullptr, "", Tab::kQuests },

        { "homeCooldown", "Cooldown", Kind::kFloat, 0, 24, 24, "%.0f hours", "Home Delivery", Tab::kQuests },
        { "homeReward", "Reward modifier", Kind::kFloat, 0.1f, 4, 1.9f, "%.1fx", "Home Delivery", Tab::kQuests },
        { "homeGuest", "Guest chance", Kind::kInt, 0, 100, 50, "%d%%", "Home Delivery", Tab::kQuests },
        { "homeClientsMale", "Male clients", Kind::kToggle, 0, 1, 1, nullptr, "Home Delivery", Tab::kQuests },

        { "campCooldown", "Cooldown", Kind::kFloat, 0, 72, 72, "%.0f hours", "Military Camp", Tab::kQuests },
        { "campReward", "Reward modifier", Kind::kFloat, 0.1f, 4, 2.4f, "%.1fx", "Military Camp", Tab::kQuests },
        { "campTarget", "Target clients", Kind::kInt, 1, 20, 5, "%d", "Military Camp", Tab::kQuests },
        { "campExpire", "Expire time", Kind::kFloat, 0, 12, 6, "%.0f hours", "Military Camp", Tab::kQuests },

        { "randomCooldown", "Cooldown", Kind::kFloat, 0, 48, 48, "%.0f hours", "Random Quest", Tab::kQuests },
        { "gearCost", "Gear cost for theft", Kind::kInt, 0, 400, 100, "%d septims", "Random Quest", Tab::kQuests },
        { "itemCost", "Item cost for theft", Kind::kInt, 0, 100, 10, "%d septims", "Random Quest", Tab::kQuests },
        { "goldTheft", "Gold theft", Kind::kFloat, 0, 100, 100, "%.0f%%", "Random Quest", Tab::kQuests },
        { "randomReward", "Effective reward", Kind::kInt, 0, 2000, 1400, "%d septims", "Random Quest", Tab::kQuests },

        { "graceTime", "Grace time", Kind::kFloat, 0, 72, 24, "%.0f hours", "Getting Your Stuff Back", Tab::kQuests },
    };

    constexpr const char* kLoggingKey = "logging";

    float Value(const Option& a_opt)
    {
        auto&      map = Animus::Settings::RadiantProstitution();
        const auto it  = map.find(a_opt.key);
        float      v   = it != map.end() ? it->second : a_opt.def;
        v              = std::clamp(v, a_opt.min, a_opt.max);
        return a_opt.kind == Kind::kFloat ? v : std::round(v);
    }

    RE::VMHandle HandlerHandle()
    {
        auto* dh    = RE::TESDataHandler::GetSingleton();
        auto* quest = dh ? dh->LookupForm<RE::TESQuest>(kHandlerQuest, kPlugin) : nullptr;
        auto* vm    = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!quest || !vm) {
            return 0;
        }
        auto* policy = vm->GetObjectHandlePolicy();
        return policy ? policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest) : 0;
    }

    void Call(const char* a_function, RE::BSScript::IFunctionArguments* a_args)
    {
        auto* vm     = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto  handle = HandlerHandle();
        if (!vm || !handle) {
            return;
        }
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
        vm->DispatchMethodCall(handle, kScript, a_function, a_args, cb);
    }

    // Main thread.
    void Push()
    {
        if (!Animus::RadiantProstitution::IsPatched()) {
            return;
        }
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (auto* g = dh->LookupForm<RE::TESGlobal>(kDebugGlobal, kPlugin)) {
            auto&      map = Animus::Settings::RadiantProstitution();
            const auto it  = map.find(kLoggingKey);
            g->value       = (it != map.end() && it->second != 0.0f) ? 1.0f : 0.0f;
        }
        if (!HandlerHandle()) {
            return;  // no game loaded yet
        }
        ReadProgress();
        for (const auto& opt : kOptions) {
            Call("RPSet", RE::MakeFunctionArguments(RE::BSFixedString(opt.key), Value(opt)));
        }
    }

    // The read-only values, read on the main thread for the page.
    struct Snapshot
    {
        bool        valid = false;
        int         rank  = -1;
        std::string title;
        int         clients = 0;
        int         quests  = 0;
        int         thresholds[5]{};
    };

    std::mutex                            g_snapLock;
    Snapshot                              g_snap;
    std::chrono::steady_clock::time_point g_lastRead{};

    void ReadSnapshot()
    {
        Snapshot s;
        auto*    dh     = RE::TESDataHandler::GetSingleton();
        auto*    player = RE::PlayerCharacter::GetSingleton();
        if (!dh || !player || !HandlerHandle()) {
            std::scoped_lock l(g_snapLock);
            g_snap = s;
            return;
        }
        s.valid = true;
        if (auto* faction = dh->LookupForm<RE::TESFaction>(kFaction, kPlugin)) {
            s.rank = player->IsInFaction(faction) ? player->GetFactionRank(faction, true) : -1;
            int i  = 0;
            for (auto* data : faction->rankData) {
                if (data && i == s.rank) {
                    const bool female = player->GetActorBase() && player->GetActorBase()->IsFemale();
                    const char* t     = female ? data->femaleRankTitle.c_str() : data->maleRankTitle.c_str();
                    s.title           = t ? t : "";
                    break;
                }
                ++i;
            }
        }
        if (auto* g = dh->LookupForm<RE::TESGlobal>(kTotalClients, kPlugin)) {
            s.clients = static_cast<int>(g->value);
        }
        for (auto id : { kRandomQuests, kHomeJobs, kCampJobs }) {
            if (auto* list = dh->LookupForm<RE::BGSListForm>(id, kPlugin)) {
                s.quests += static_cast<int>(list->forms.size() + (list->scriptAddedTempForms ? list->scriptAddedTempForms->size() : 0));
            }
        }
        auto*                                    vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        RE::BSTSmartPointer<RE::BSScript::Object> obj;
        if (vm && vm->FindBoundObject(HandlerHandle(), kScript, obj) && obj) {
            static constexpr const char* kRanks[] = { "ProstituteRank1", "ProstituteRank2", "ProstituteRank3",
                                                      "ProstituteRank4", "ProstituteRank5" };
            for (int i = 0; i < 5; ++i) {
                if (auto* var = obj->GetProperty(kRanks[i])) {
                    s.thresholds[i] = var->GetSInt();
                }
            }
        }
        std::scoped_lock l(g_snapLock);
        g_snap = std::move(s);
    }

    void RequestSnapshot()
    {
        const auto now = std::chrono::steady_clock::now();
        if (now - g_lastRead < std::chrono::seconds(1)) {
            return;
        }
        g_lastRead = now;
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([] { ReadSnapshot(); });
        }
    }

    void Button(const char* a_label, const char* a_name)
    {
        if (ImGui::Button(a_label)) {
            const std::string name = a_name;
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([name] { Call("RPButton", RE::MakeFunctionArguments(RE::BSFixedString(name))); });
            }
        }
    }

    bool RenderOption(const Option& a_opt)
    {
        auto&       map   = Animus::Settings::RadiantProstitution();
        float       v     = Value(a_opt);
        const auto  label = std::string(a_opt.label) + "##" + a_opt.key;
        bool        changed = false;
        switch (a_opt.kind) {
        case Kind::kToggle:
            {
                bool b = v != 0.0f;
                if (ImGui::Checkbox(label.c_str(), &b)) {
                    v       = b ? 1.0f : 0.0f;
                    changed = true;
                }
                break;
            }
        case Kind::kInt:
            {
                int i = static_cast<int>(v);
                if (ImGui::SliderInt(label.c_str(), &i, static_cast<int>(a_opt.min), static_cast<int>(a_opt.max), a_opt.format)) {
                    v       = static_cast<float>(i);
                    changed = true;
                }
                break;
            }
        default:
            changed = ImGui::SliderFloat(label.c_str(), &v, a_opt.min, a_opt.max, a_opt.format);
            break;
        }
        if (changed) {
            map[a_opt.key] = v;
        }
        return changed;
    }

    bool RenderTabOptions(Tab a_tab, const Snapshot& a_snap)
    {
        bool        changed = false;
        const char* section = "";
        for (const auto& opt : kOptions) {
            if (opt.tab != a_tab) {
                continue;
            }
            if (std::string_view(opt.section) != section) {
                section = opt.section;
                ImGui::Spacing();
                ImGui::SeparatorText(section);
            }
            changed |= RenderOption(opt);
            if (std::string_view(opt.key) == "rankStride" && a_snap.valid) {
                const auto* t = a_snap.thresholds;
                ImGui::TextDisabled("Ranks at %d, %d, %d, %d and %d clients", t[0], t[1], t[2], t[3], t[4]);
            }
        }
        return changed;
    }
}

namespace Animus::RadiantProstitution
{
    bool IsPatched()
    {
        static const bool patched = [] {
            auto* dh = RE::TESDataHandler::GetSingleton();
            return dh && dh->LookupForm(kDebugGlobal, kPlugin) != nullptr;
        }();
        return patched;
    }

    void RequestPush()
    {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([] { Push(); });
        }
    }

    void __stdcall RenderTab()
    {
        RequestSnapshot();
        Snapshot snap;
        {
            std::scoped_lock l(g_snapLock);
            snap = g_snap;
        }
        bool changed = false;
        if (ImGui::BeginTabBar("RadiantProstitutionTabs")) {
            if (ImGui::BeginTabItem("Settings")) {
                changed |= RenderTabOptions(Tab::kSettings, snap);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Quests")) {
                changed |= RenderTabOptions(Tab::kQuests, snap);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Debug")) {
                if (snap.valid) {
                    if (snap.rank >= 0) {
                        ImGui::Text("Player rank: %d%s%s", snap.rank, snap.title.empty() ? "" : " - ", snap.title.c_str());
                    } else {
                        ImGui::Text("Player rank: none");
                    }
                    ImGui::Text("Total clients: %d", snap.clients);
                    ImGui::Text("Registered random quests: %d", snap.quests);
                } else {
                    ImGui::TextDisabled("Load a game to see these.");
                }
                ImGui::Spacing();
                auto& map     = Settings::RadiantProstitution();
                bool  logging = map.contains(kLoggingKey) && map[kLoggingKey] != 0.0f;
                if (ImGui::Checkbox("Papyrus logging", &logging)) {
                    map[kLoggingKey] = logging ? 1.0f : 0.0f;
                    changed          = true;
                }
                ImGui::Spacing();
                ImGui::SeparatorText("Tools");
                Button("Reset all quests", "resetQuests");
                Button("Release free-roam client", "releaseClient");
                Button("Reset NPC scenes", "resetNPCScenes");
                Button("Get your stuff back (cheat)", "stuffBack");
                Button("Rebuild quest lists", "rebuildLists");
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        if (changed) {
            Settings::Save();
            RequestPush();
        }
    }
}

namespace Animus::RadiantProstitution
{
    void SetJob(RE::Actor* a_madame, int a_kind, const std::string& a_quest)
    {
        std::scoped_lock l(g_stateLock);
        g_state.madame     = a_madame && a_kind > 0 ? a_madame->GetFormID() : 0;
        g_state.madameName = g_state.madame ? NameOf(a_madame) : "";
        g_state.kind       = g_state.madame ? a_kind : 0;
        g_state.quest      = g_state.madame ? a_quest : "";
    }

    void SetClient(RE::Actor* a_client)
    {
        std::scoped_lock l(g_stateLock);
        g_state.client     = a_client ? a_client->GetFormID() : 0;
        g_state.clientName = NameOf(a_client);
    }

    void SetLender(RE::Actor* a_lender)
    {
        std::scoped_lock l(g_stateLock);
        g_state.lender     = a_lender ? a_lender->GetFormID() : 0;
        g_state.lenderName = NameOf(a_lender);
    }

    void RequestProgress()
    {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([] { ReadProgress(); });
        }
    }

    State GetState()
    {
        std::scoped_lock l(g_stateLock);
        return g_state;
    }

    std::string JobText(const State& a_state)
    {
        switch (a_state.kind) {
        case 1:
            return "serving food and drink at the inn";
        case 2:
            return "selling sex to the inn's patrons";
        case 3:
            return a_state.quest.empty() ? "a home delivery" : "a home delivery, \"" + a_state.quest + "\"";
        case 4:
            return a_state.quest.empty() ? "work at a military camp" : "work at a military camp, \"" + a_state.quest + "\"";
        case 5:
            return a_state.quest.empty() ? "a special job" : "a special job, \"" + a_state.quest + "\"";
        default:
            return {};
        }
    }

    int InterestRate()
    {
        for (const auto& opt : kOptions) {
            if (std::string_view(opt.key) == "interest") {
                return static_cast<int>(Value(opt));
            }
        }
        return 10;
    }

    bool CanHire(RE::Actor* a_actor)
    {
        if (!a_actor || a_actor->IsPlayerRef() || !IsPatched() || a_actor->IsDead() || a_actor->IsChild() || a_actor->IsGuard()) {
            return false;
        }
        {
            const State st = GetState();
            if (st.kind != 2 || st.client) {
                return false;  // only while working the inn's patrons, one client at a time
            }
        }
        auto* dh   = RE::TESDataHandler::GetSingleton();
        auto* base = a_actor->GetActorBase();
        if (!dh || !base) {
            return false;
        }
        auto* npcKeyword = RE::TESForm::LookupByID<RE::BGSKeyword>(0x13794);  // ActorTypeNPC
        if (npcKeyword && !a_actor->HasKeyword(npcKeyword)) {
            return false;
        }
        if (auto* cls = base->npcClass) {
            const auto id = cls->GetFormID();
            if (id == 0x13279 || id == 0x1327B || id == 0x1325D) {  // Child, Beggar, Bard
                return false;
            }
        }
        for (RE::FormID id : { 0x5C84Eu, 0x5091Bu, 0x53514u }) {  // CurrentFollower, JobInnkeeper, JobBard
            if (auto* f = RE::TESForm::LookupByID<RE::TESFaction>(id); f && a_actor->IsInFaction(f)) {
                return false;
            }
        }
        if (base->GetFormID() == 0x39F83) {  // WICourierNPC
            return false;
        }
        auto* refractory = dh->LookupForm<RE::EffectSetting>(0x0063EA, kPlugin);  // mf_Refractory
        if (auto* target = a_actor->AsMagicTarget(); refractory && target && target->HasMagicEffect(refractory)) {
            return false;
        }
        return true;
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        const State st = GetState();
        if (!a_intfc->OpenRecord(kStateRecord, kStateVersion)) {
            return;
        }
        const auto str = [a_intfc](const std::string& a_s) {
            const auto len = static_cast<std::uint32_t>(a_s.size());
            a_intfc->WriteRecordData(len);
            a_intfc->WriteRecordData(a_s.data(), len);
        };
        a_intfc->WriteRecordData(st.madame);
        str(st.madameName);
        a_intfc->WriteRecordData(st.kind);
        str(st.quest);
        a_intfc->WriteRecordData(st.client);
        str(st.clientName);
        a_intfc->WriteRecordData(st.lender);
        str(st.lenderName);
    }

    bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version)
    {
        if (a_type != kStateRecord) {
            return false;
        }
        if (a_version != kStateVersion) {
            return true;
        }
        State      st;
        const auto str = [a_intfc](std::string& a_s) {
            std::uint32_t len = 0;
            if (!a_intfc->ReadRecordData(len) || len > 1024) {
                return false;
            }
            a_s.resize(len);
            return len == 0 || a_intfc->ReadRecordData(a_s.data(), len);
        };
        const auto form = [a_intfc](RE::FormID& a_id) {
            if (!a_intfc->ReadRecordData(a_id)) {
                return false;
            }
            if (a_id && !a_intfc->ResolveFormID(a_id, a_id)) {
                a_id = 0;
            }
            return true;
        };
        if (!form(st.madame) || !str(st.madameName) || !a_intfc->ReadRecordData(st.kind) || !str(st.quest) ||
            !form(st.client) || !str(st.clientName) || !form(st.lender) || !str(st.lenderName)) {
            return true;
        }
        std::scoped_lock l(g_stateLock);
        g_state = std::move(st);
        return true;
    }

    void Revert()
    {
        std::scoped_lock l(g_stateLock);
        g_state = {};
    }
}
