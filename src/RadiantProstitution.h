#pragma once

#include <string>

// Radiant Prostitution patch (MF_RadiantProstitution.esp carrying RPPatchDebug): its settings page, which replaces
// RP's SkyUI MCM. Values live in Animus_Settings.json and are pushed into RP's mf_Handler_Config script.
namespace Animus::RadiantProstitution
{
    [[nodiscard]] bool IsPatched();
    void RequestPush();             // any thread; RP's scripts ask for it on a new game and after every load
    void __stdcall RenderTab();     // SKSE Menu Framework render thread

    // RP's state for SkyrimNet's prompts, set by RP's scripts (Animus.RPJob/RPClient/RPDebt/RPProgress natives).
    // Kind: 0 none, 1 serving at the inn, 2 free-roam, 3 home delivery, 4 military camp, 5 special job.
    struct State
    {
        RE::FormID  madame = 0;
        std::string madameName;
        int         kind = 0;
        std::string quest;
        RE::FormID  client = 0;
        std::string clientName;
        RE::FormID  lender = 0;
        std::string lenderName;
        int         rank = -1;
        std::string title;
        int         clients   = 0;
        int         debt      = 0;
        int         debtLimit = 0;
        int         crimeLimit = 0;
    };
    void  SetJob(RE::Actor* a_madame, int a_kind, const std::string& a_quest);
    void  SetClient(RE::Actor* a_client);
    void  SetLender(RE::Actor* a_lender);
    void  RequestProgress();        // any thread: re-read rank, clients and debt on the main thread
    State GetState();               // any thread
    [[nodiscard]] std::string JobText(const State& a_state);
    [[nodiscard]] int         InterestRate();
    // RP's own client rules (its mf_SolicitePlayer client alias) for an NPC hiring the player now; any thread.
    [[nodiscard]] bool        CanHire(RE::Actor* a_actor);

    void Save(SKSE::SerializationInterface* a_intfc);
    bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version);
    void Revert();
}
