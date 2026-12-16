#pragma once

#include <string>

// Skooming Skyrim patch (Skooming Skyrim by BigBizkit.esp carrying SKBuyerInterestFaction): the addict and buyer-interest
// faction ranks follow Animus, a sale is a dose for the buyer, and the trade reaches SkyrimNet (events, memories, profile).
namespace Animus::SkoomingSkyrim
{
    [[nodiscard]] bool IsPatched();
    void Install();  // data loaded: sync each dialogue speaker on open; Sarthis Idren's death advances Vengeance is Sweet
    void SyncActor(RE::Actor* a_actor);                   // main thread
    void Sale(RE::Actor* a_buyer, RE::TESForm* a_drug);  // main thread
    // A moment from the dialogue fragments: report, guard_arrest, enforcer_search, enforcer_arrest,
    // enforcer_confiscate, enforcer_bribe. Main thread.
    void Event(const std::string& a_kind, RE::Actor* a_actor);
    void Tick();                                          // main thread, every few seconds: quest milestones
    [[nodiscard]] std::string ProfileText(RE::Actor* a_actor);  // decorator thread
    [[nodiscard]] std::string CanOffer(RE::Actor* a_actor);     // decorator thread: "1" when RespondToSkoomaOffer may run

    void Save(SKSE::SerializationInterface* a_intfc);
    bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version);
    void Revert();
}
