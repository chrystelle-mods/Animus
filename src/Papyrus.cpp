#include "Papyrus.h"

#include "Psyche/Legacy.h"

#include "Addiction.h"
#include "Blackout.h"
#include "DrinkIdle.h"
#include "RadiantProstitution.h"
#include "SkoomaWhore.h"
#include "SkoomingSkyrim.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>

namespace
{
    // ---- Real public API — class "Animus" (§9). Categories are addressed by STRING (the config key);
    // the group Form stays internal. An unknown/typo'd name resolves to key 0, which every manager call
    // treats as a safe no-op (level 0 / not addicted / ignored). ----
    std::uint32_t KeyOf(RE::BSFixedString a_name)
    {
        return Animus::AddictionManager::GetSingleton()->KeyForName(a_name.c_str());
    }

    float API_GetLevel(RE::StaticFunctionTag*, RE::BSFixedString asCategory)
    {
        return Animus::AddictionManager::GetSingleton()->GetLevel(KeyOf(asCategory));
    }
    std::int32_t API_GetStage(RE::StaticFunctionTag*, RE::BSFixedString asCategory)
    {
        return static_cast<std::int32_t>(
            Animus::AddictionManager::GetSingleton()->GetStage(KeyOf(asCategory)));
    }
    bool API_IsAddicted(RE::StaticFunctionTag*, RE::BSFixedString asCategory)
    {
        return Animus::AddictionManager::GetSingleton()->IsAddicted(KeyOf(asCategory));
    }
    bool API_IsInAcuteStatus(RE::StaticFunctionTag*, RE::BSFixedString asCategory)
    {
        return Animus::AddictionManager::GetSingleton()->IsInAcuteStatus(KeyOf(asCategory));
    }
    bool API_IsIntoxicated(RE::StaticFunctionTag*, RE::BSFixedString asCategory)
    {
        return Animus::AddictionManager::GetSingleton()->IsIntoxicated(KeyOf(asCategory));
    }
    float API_GetAcuteLevel(RE::StaticFunctionTag*, RE::BSFixedString asCategory)
    {
        return Animus::AddictionManager::GetSingleton()->GetAcuteLevel(KeyOf(asCategory));
    }
    float API_GetAcutePercent(RE::StaticFunctionTag*, RE::BSFixedString asCategory)
    {
        return Animus::AddictionManager::GetSingleton()->GetAcutePercent(KeyOf(asCategory));
    }
    bool API_IsAcuteEffectActive(RE::StaticFunctionTag*, RE::BSFixedString asEffect)
    {
        // asEffect is a shared acute-status NAME (Drunk/High/Stoned/Wired), not a category.
        const char* key = asEffect.c_str();
        return Animus::AddictionManager::GetSingleton()->IsAcuteEffectActive(key ? key : "");
    }
    float API_NotifyUse(RE::StaticFunctionTag*, RE::BSFixedString asCategory, float amount)
    {
        return Animus::AddictionManager::GetSingleton()->NotifyUse(KeyOf(asCategory), amount);
    }
    void API_SkipHours(RE::StaticFunctionTag*, float hours)
    {
        if (auto* task = SKSE::GetTaskInterface(); task && hours > 0.0f) {
            task->AddTask([hours] { Animus::AdvanceGameTime(hours); });
        }
    }
    void API_AddLevel(RE::StaticFunctionTag*, RE::BSFixedString asCategory, float amount)
    {
        Animus::AddictionManager::GetSingleton()->AddLevel(KeyOf(asCategory), amount);
    }
    void API_Cure(RE::StaticFunctionTag*, RE::BSFixedString asCategory)
    {
        Animus::AddictionManager::GetSingleton()->Cure(KeyOf(asCategory));
    }
    void API_CureAll(RE::StaticFunctionTag*)
    {
        Animus::AddictionManager::GetSingleton()->CureAll();
    }
    void API_ResetWithdrawalTimer(RE::StaticFunctionTag*, RE::BSFixedString asCategory)
    {
        Animus::AddictionManager::GetSingleton()->ResetWithdrawalTimer(KeyOf(asCategory));
    }
    std::vector<RE::BSFixedString> API_GetActiveAddictions(RE::StaticFunctionTag*)
    {
        std::vector<RE::BSFixedString> out;
        auto*                          mgr = Animus::AddictionManager::GetSingleton();
        for (auto key : mgr->GetActiveAddictions()) {
            const std::string nm = mgr->NameForKey(key);
            if (!nm.empty()) {
                out.emplace_back(nm);
            }
        }
        return out;
    }

    // Parse the modifier-kind string (case-insensitive) → ModKind. A typo returns nullopt (logged no-op).
    std::optional<Animus::ModKind> ParseKind(RE::BSFixedString a_kind)
    {
        std::string k = a_kind.c_str() ? a_kind.c_str() : "";
        std::transform(k.begin(), k.end(), k.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (k == "gain") {
            return Animus::ModKind::kGain;
        }
        if (k == "decay") {
            return Animus::ModKind::kDecay;
        }
        if (k == "withdrawal") {
            return Animus::ModKind::kWithdrawal;
        }
        return std::nullopt;
    }

    void API_AddModifier(RE::StaticFunctionTag*, RE::BSFixedString asCategory, RE::BSFixedString asKind, float afPercent)
    {
        const auto kind = ParseKind(asKind);
        if (!kind) {
            logger::warn("Animus.AddModifier: bad kind '{}' (want gain|decay|withdrawal) — ignored.",
                         asKind.c_str());
            return;
        }
        Animus::AddictionManager::GetSingleton()->AddModifier(KeyOf(asCategory), *kind, afPercent);
    }
    void API_ClearModifier(RE::StaticFunctionTag*, RE::BSFixedString asCategory, RE::BSFixedString asKind)
    {
        const auto kind = ParseKind(asKind);
        if (!kind) {
            logger::warn("Animus.ClearModifier: bad kind '{}' (want gain|decay|withdrawal) — ignored.",
                         asKind.c_str());
            return;
        }
        Animus::AddictionManager::GetSingleton()->ClearModifier(KeyOf(asCategory), *kind);
    }
    float API_GetModifier(RE::StaticFunctionTag*, RE::BSFixedString asCategory, RE::BSFixedString asKind)
    {
        const auto kind = ParseKind(asKind);
        if (!kind) {
            logger::warn("Animus.GetModifier: bad kind '{}' (want gain|decay|withdrawal) — returning 0.",
                         asKind.c_str());
            return 0.0f;
        }
        return Animus::AddictionManager::GetSingleton()->GetModifier(KeyOf(asCategory), *kind);
    }
}

namespace
{
    bool API_IsBlackoutActive(RE::StaticFunctionTag*) { return Animus::BlackoutManager::GetSingleton()->IsActive(); }
    bool API_BlockBlackout(RE::StaticFunctionTag*, RE::Actor* akActor, RE::BSFixedString asMod, float afSeconds)
    {
        // Only the player can black out, so a block on anyone else always holds.
        return akActor && (!akActor->IsPlayerRef() || Animus::BlackoutManager::GetSingleton()->Block(asMod.c_str(), afSeconds));
    }
    void API_PlayDrinkIdle(RE::StaticFunctionTag*, RE::Actor* akActor)
    {
        if (!akActor) {
            return;
        }
        const auto h = akActor->GetHandle();
        SKSE::GetTaskInterface()->AddTask([h] { Animus::DrinkIdle::Play(h.get().get()); });
    }

    void API_CompelSkoomaWhoreDrink(RE::StaticFunctionTag*)
    {
        SKSE::GetTaskInterface()->AddTask([] { Animus::SkoomaWhore::CompelDrink(); });
    }

    void API_SkoomaWhoreJobStarted(RE::StaticFunctionTag*, RE::Actor* akEmployer, float afCut)
    {
        Animus::SkoomaWhore::JobStarted(akEmployer, afCut);
    }
    void API_SkoomaWhoreJobClient(RE::StaticFunctionTag*, std::int32_t aiClients, std::int32_t aiGold)
    {
        Animus::SkoomaWhore::JobClient(aiClients, aiGold);
    }
    void API_RPJob(RE::StaticFunctionTag*, RE::Actor* akMadame, std::int32_t aiKind, RE::BSFixedString asQuest)
    {
        Animus::RadiantProstitution::SetJob(akMadame, aiKind, asQuest.c_str());
    }
    void API_RPClient(RE::StaticFunctionTag*, RE::Actor* akClient)
    {
        Animus::RadiantProstitution::SetClient(akClient);
    }
    void API_RPDebt(RE::StaticFunctionTag*, RE::Actor* akLender)
    {
        Animus::RadiantProstitution::SetLender(akLender);
        Animus::RadiantProstitution::RequestProgress();
    }
    void API_RPProgress(RE::StaticFunctionTag*)
    {
        Animus::RadiantProstitution::RequestProgress();
    }
    void API_RadiantProstitutionReady(RE::StaticFunctionTag*)
    {
        Animus::RadiantProstitution::RequestPush();
    }
    void API_SkoomaWhoreJobEnded(RE::StaticFunctionTag*)
    {
        Animus::SkoomaWhore::JobEnded();
    }
    void API_SkoomingSkyrimSale(RE::StaticFunctionTag*, RE::Actor* akBuyer, RE::TESForm* akDrug)
    {
        if (!akBuyer || !akDrug) {
            return;
        }
        const auto h = akBuyer->GetHandle();
        SKSE::GetTaskInterface()->AddTask([h, akDrug] { Animus::SkoomingSkyrim::Sale(h.get().get(), akDrug); });
    }
    void API_SkoomingSkyrimEvent(RE::StaticFunctionTag*, RE::BSFixedString asKind, RE::Actor* akActor)
    {
        if (!akActor) {
            return;
        }
        const auto        h = akActor->GetHandle();
        const std::string kind(asKind.c_str());
        SKSE::GetTaskInterface()->AddTask([h, kind] { Animus::SkoomingSkyrim::Event(kind, h.get().get()); });
    }

    void API_ReleaseBlackout(RE::StaticFunctionTag*, RE::Actor* akActor, RE::BSFixedString asMod)
    {
        if (akActor && akActor->IsPlayerRef()) {
            Animus::BlackoutManager::GetSingleton()->Release(asMod.c_str());
        }
    }
}

bool Animus::Papyrus::Bind(RE::BSScript::IVirtualMachine* a_vm)
{
    // Public API (class "Animus", §9) — string-keyed, master-free.
    a_vm->RegisterFunction("GetLevel", "Animus", API_GetLevel);
    a_vm->RegisterFunction("GetStage", "Animus", API_GetStage);
    a_vm->RegisterFunction("IsAddicted", "Animus", API_IsAddicted);
    a_vm->RegisterFunction("IsInAcuteStatus", "Animus", API_IsInAcuteStatus);
    a_vm->RegisterFunction("IsIntoxicated", "Animus", API_IsIntoxicated);
    a_vm->RegisterFunction("GetAcuteLevel", "Animus", API_GetAcuteLevel);
    a_vm->RegisterFunction("GetAcutePercent", "Animus", API_GetAcutePercent);
    a_vm->RegisterFunction("IsAcuteEffectActive", "Animus", API_IsAcuteEffectActive);
    a_vm->RegisterFunction("NotifyUse", "Animus", API_NotifyUse);
    a_vm->RegisterFunction("AddLevel", "Animus", API_AddLevel);
    a_vm->RegisterFunction("SkipHours", "Animus", API_SkipHours);
    a_vm->RegisterFunction("Cure", "Animus", API_Cure);
    a_vm->RegisterFunction("CureAll", "Animus", API_CureAll);
    a_vm->RegisterFunction("ResetWithdrawalTimer", "Animus", API_ResetWithdrawalTimer);
    a_vm->RegisterFunction("GetActiveAddictions", "Animus", API_GetActiveAddictions);
    a_vm->RegisterFunction("AddModifier", "Animus", API_AddModifier);
    a_vm->RegisterFunction("ClearModifier", "Animus", API_ClearModifier);
    a_vm->RegisterFunction("GetModifier", "Animus", API_GetModifier);
    a_vm->RegisterFunction("IsBlackoutActive", "Animus", API_IsBlackoutActive);
    a_vm->RegisterFunction("BlockBlackout", "Animus", API_BlockBlackout);
    a_vm->RegisterFunction("ReleaseBlackout", "Animus", API_ReleaseBlackout);
    a_vm->RegisterFunction("PlayDrinkIdle", "Animus", API_PlayDrinkIdle);
    a_vm->RegisterFunction("CompelSkoomaWhoreDrink", "Animus", API_CompelSkoomaWhoreDrink);
    a_vm->RegisterFunction("SkoomaWhoreJobStarted", "Animus", API_SkoomaWhoreJobStarted);
    a_vm->RegisterFunction("SkoomaWhoreJobClient", "Animus", API_SkoomaWhoreJobClient);
    a_vm->RegisterFunction("SkoomaWhoreJobEnded", "Animus", API_SkoomaWhoreJobEnded);
    a_vm->RegisterFunction("RadiantProstitutionReady", "Animus", API_RadiantProstitutionReady);
    a_vm->RegisterFunction("SkoomingSkyrimSale", "Animus", API_SkoomingSkyrimSale);
    a_vm->RegisterFunction("SkoomingSkyrimEvent", "Animus", API_SkoomingSkyrimEvent);
    a_vm->RegisterFunction("RPJob", "Animus", API_RPJob);
    a_vm->RegisterFunction("RPClient", "Animus", API_RPClient);
    a_vm->RegisterFunction("RPDebt", "Animus", API_RPDebt);
    a_vm->RegisterFunction("RPProgress", "Animus", API_RPProgress);

    logger::info("Animus: registered public API (Addiction.*).");
    BindPsyche(a_vm);
    Psyche::Legacy::Bind(a_vm);
    return true;
}
