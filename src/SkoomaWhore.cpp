#include "SkoomaWhore.h"

#include "DrinkIdle.h"
#include "Settings.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <mutex>

#include "SKSEMenuFramework.h"

namespace ImGui = ImGuiMCP;

namespace
{
    constexpr const char* kPlugin      = "SexLabSkoomaWhore.esp";
    constexpr RE::FormID  kPatchMarker = 0x03A3E4;
    constexpr RE::FormID  kDrugList    = 0x020C71;

    RE::TESBoundObject* FindDrugIn(RE::TESObjectREFR* a_ref, RE::BGSListForm* a_list)
    {
        if (!a_ref || !a_list) {
            return nullptr;
        }
        auto inv = a_ref->GetInventory([a_list](RE::TESBoundObject& a_obj) { return a_list->HasForm(&a_obj); });
        for (auto& [obj, entry] : inv) {
            if (obj && entry.first > 0) {
                return obj;
            }
        }
        return nullptr;
    }
}

namespace Animus::SkoomaWhore
{
    bool IsPatched()
    {
        static const bool patched = [] {
            auto* dh = RE::TESDataHandler::GetSingleton();
            return dh && dh->LookupForm(kPatchMarker, kPlugin) != nullptr;
        }();
        return patched;
    }

    void PushSettings()
    {
        if (!IsPatched()) {
            return;
        }
        auto*       dh = RE::TESDataHandler::GetSingleton();
        const auto& s  = Settings::SkoomaWhore();
        auto set = [dh](RE::FormID a_id, float a_value) {
            if (auto* g = dh->LookupForm<RE::TESGlobal>(a_id, kPlugin)) {
                g->value = a_value;
            }
        };
        set(0x03A3EA, (s.effects && Settings::IsCategoryEnabled("skooma")) ? 1.0f : 0.0f);
        set(0x03A3EB, std::max(0.25f, s.effectInterval));
        set(0x03A3EC, static_cast<float>(std::clamp(s.highRiskChance, 0, 100)));
        set(0x03A3E8, static_cast<float>(std::clamp(s.forcedDrugChance, 0, 100)));
        set(0x03A3ED, s.visuals ? 1.0f : 0.0f);
        set(0x03A3EE, static_cast<float>(std::clamp(s.lightVerminasPrice, 0, 2)));
        set(0x03A3EF, static_cast<float>(std::clamp(s.lightMagesFriend, 0, 2)));
        set(0x03A3F0, static_cast<float>(std::clamp(s.lightArchMage, 0, 2)));
        set(0x03A3F1, s.scum ? 1.0f : 0.0f);
        set(0x0237A4, s.comments ? 1.0f : 0.0f);
    }

    void CompelDrink()
    {
        if (!IsPatched()) {
            return;
        }
        auto* dh     = RE::TESDataHandler::GetSingleton();
        auto* drugs  = dh ? dh->LookupForm<RE::BGSListForm>(kDrugList, kPlugin) : nullptr;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* eqm    = RE::ActorEquipManager::GetSingleton();
        auto* drug   = (drugs && player) ? FindDrugIn(player, drugs) : nullptr;
        if (!drug || !eqm) {
            return;
        }
        if (auto* cmap = RE::ControlMap::GetSingleton(); cmap && !cmap->IsMovementControlsEnabled()) {
            return;
        }
        eqm->EquipObject(player, drug, nullptr, 1, nullptr, true, false, true, false);
        DrinkIdle::Play(player);
    }

    void __stdcall RenderTab()
    {
        auto& s       = Settings::SkoomaWhore();
        bool  changed = false;

        changed |= ImGui::Checkbox("Active withdrawal effects", &s.effects);
        ImGui::TextWrapped("When heavily addicted, your vision periodically blurs and you either stumble or are "
                           "compelled to drink a drug you carry.");
        if (s.effects) {
            changed |= ImGui::SliderFloat("Effect Interval (hours)", &s.effectInterval, 1.0f, 10.0f, "%.1f");
        }
        ImGui::Spacing();

        changed |= ImGui::SliderInt("High Risk Chance", &s.highRiskChance, 0, 100, "%d%%");
        ImGui::TextWrapped("Chance that a drug taken while barely addicted hooks you at once, jumping straight to a "
                           "serious addiction");
        changed |= ImGui::SliderInt("Forced Drugging Chance", &s.forcedDrugChance, 0, 100, "%d%%");
        ImGui::TextWrapped("Chance of being forced to take a random drug when an assault begins");
        ImGui::Spacing();

        changed |= ImGui::Checkbox("Drug visual effects", &s.visuals);
        if (s.visuals) {
            const char* kLightItems = "Normal\0Light\0Off\0";
            changed |= ImGui::Combo("Vaermina's Price", &s.lightVerminasPrice, kLightItems);
            changed |= ImGui::Combo("Mage's Friend", &s.lightMagesFriend, kLightItems);
            changed |= ImGui::Combo("The Arch Mage", &s.lightArchMage, kLightItems);
        }
        ImGui::Spacing();

        changed |= ImGui::Checkbox("Addicts are treated as scum by guards and innkeepers.", &s.scum);
        changed |= ImGui::Checkbox("People make humiliating comments about your addiction as you pass.", &s.comments);

        if (changed) {
            Settings::Save();
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([] { PushSettings(); });
            }
        }
    }
}

namespace Animus::SkoomaWhore
{
    namespace
    {
        constexpr std::uint32_t kJobRecord  = 'PSDJ';
        constexpr std::uint32_t kJobVersion = 1;

        struct Job
        {
            RE::FormID  employer = 0;
            std::string name;
            int         cut     = 0;
            int         clients = 0;
            int         gold    = 0;
        };

        std::mutex g_jobLock;
        Job        g_job;
    }

    void JobStarted(RE::Actor* a_employer, float a_cut)
    {
        if (!a_employer) {
            return;
        }
        const char* n = a_employer->GetDisplayFullName();
        std::scoped_lock l(g_jobLock);
        g_job          = {};
        g_job.employer = a_employer->GetFormID();
        g_job.name     = n && n[0] ? n : "the den keeper";
        g_job.cut      = std::clamp(static_cast<int>(std::lround(a_cut * 100.0f)), 0, 100);
    }

    void JobClient(int a_clients, int a_gold)
    {
        std::scoped_lock l(g_jobLock);
        if (g_job.employer) {
            g_job.clients = std::max(a_clients, 0);
            g_job.gold    = std::max(a_gold, 0);
        }
    }

    void JobEnded()
    {
        std::scoped_lock l(g_jobLock);
        g_job = {};
    }

    std::string JobRole(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return {};
        }
        std::scoped_lock l(g_jobLock);
        if (!g_job.employer) {
            return {};
        }
        if (a_actor->IsPlayerRef()) {
            return "worker";
        }
        return a_actor->GetFormID() == g_job.employer ? "keeper" : "";
    }

    std::string JobEmployer()
    {
        std::scoped_lock l(g_jobLock);
        return g_job.name;
    }

    int JobCut()
    {
        std::scoped_lock l(g_jobLock);
        return g_job.cut;
    }

    int JobClients()
    {
        std::scoped_lock l(g_jobLock);
        return g_job.clients;
    }

    int JobGold()
    {
        std::scoped_lock l(g_jobLock);
        return g_job.gold;
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        Job job;
        {
            std::scoped_lock l(g_jobLock);
            job = g_job;
        }
        if (!job.employer || !a_intfc->OpenRecord(kJobRecord, kJobVersion)) {
            return;
        }
        const auto len = static_cast<std::uint32_t>(job.name.size());
        a_intfc->WriteRecordData(job.employer);
        a_intfc->WriteRecordData(len);
        a_intfc->WriteRecordData(job.name.data(), len);
        a_intfc->WriteRecordData(job.cut);
        a_intfc->WriteRecordData(job.clients);
        a_intfc->WriteRecordData(job.gold);
    }

    bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version)
    {
        if (a_type != kJobRecord) {
            return false;
        }
        if (a_version != kJobVersion) {
            return true;
        }
        Job           job;
        std::uint32_t len = 0;
        if (!a_intfc->ReadRecordData(job.employer) || !a_intfc->ReadRecordData(len) || len > 1024) {
            return true;
        }
        job.name.resize(len);
        if ((len && !a_intfc->ReadRecordData(job.name.data(), len)) || !a_intfc->ReadRecordData(job.cut) ||
            !a_intfc->ReadRecordData(job.clients) || !a_intfc->ReadRecordData(job.gold)) {
            return true;
        }
        if (!a_intfc->ResolveFormID(job.employer, job.employer)) {
            return true;
        }
        std::scoped_lock l(g_jobLock);
        g_job = std::move(job);
        return true;
    }

    void Revert()
    {
        JobEnded();
    }
}
