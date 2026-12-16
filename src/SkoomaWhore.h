#pragma once

// Skooma Whore patch (SexLabSkoomaWhore.esp carrying the patch marker): its settings tab and the compelled drink.
namespace Animus::SkoomaWhore
{
    [[nodiscard]] bool IsPatched();
    void PushSettings();       // the tab's settings into SW's globals. Main thread.
    void CompelDrink();        // drink a carried SW drug with the drink idle. Main thread.
    void __stdcall RenderTab();   // SKSE Menu Framework render thread

    // The player's den job (SLSW_PlayerProstitution), for SkyrimNet's prompts. Saved in the co-save.
    void JobStarted(RE::Actor* a_employer, float a_cut);  // a_cut: the share of each payment the player keeps, 0-1
    void JobClient(int a_clients, int a_gold);
    void JobEnded();

    // Decorator values; any thread. Role: "worker" for the player, "keeper" for the employer, "" otherwise.
    [[nodiscard]] std::string JobRole(RE::Actor* a_actor);
    [[nodiscard]] std::string JobEmployer();
    [[nodiscard]] int         JobCut();      // percent the player keeps
    [[nodiscard]] int         JobClients();
    [[nodiscard]] int         JobGold();     // the player's share held by the employer

    void Save(SKSE::SerializationInterface* a_intfc);
    bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version);
    void Revert();
}
