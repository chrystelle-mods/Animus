#include "Psyche/Runtime.h"
#include "Psyche/Attitudes.h"
#include "Psyche/ExternalArousal.h"
#include "Psyche/Scenes.h"

#include "Addiction.h"
#include "Psyche/Bus.h"
#include "Psyche/Definitions.h"
#include "Psyche/Engine.h"
#include "Psyche/Personality.h"
#include "Psyche/World.h"
#include "Settings.h"
#include "SkoomingSkyrim.h"
#include "SkyrimNet/Bridge.h"
#include "SkyrimNet/Memories.h"
#include "SkyrimNet/Actions.h"
#include "SkyrimNet/Signs.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>
#include <mutex>
#include <set>

namespace Animus::Psyche::Runtime
{
    namespace
    {
        constexpr const char* kPlugin = "Animus.esm";
        constexpr std::array<std::pair<const char*, RE::FormID>, 6> kVectorFactions{ {
            { "drink", 0xEC8 }, { "gamble", 0xEC9 }, { "aggression", 0xECA },
            { "flee", 0xECB }, { "approach", 0xECC }, { "arousal", 0xECD } } };
        constexpr std::array<RE::FormID, 3> kMoodFactions{ 0xECE, 0xECF, 0xED0 };
        constexpr RE::FormID                kStressFaction = 0xED1;
        constexpr RE::FormID                kIntoxicationFaction = 0xED7;
        constexpr RE::FormID                kReverentFaction = 0xEDA;
        constexpr RE::FormID                kFearfulFaction = 0xEDB;
        constexpr RE::FormID                kContemptuousFaction = 0xEDC;

        std::mutex                                   g_lock;
        float                                        g_accum = 0.0f;
        float                                        g_maintainAccum = 0.0f;
        std::size_t                                  g_cursor = 0;
        std::vector<std::pair<std::string, float>>   g_watches;
        std::map<std::pair<RE::FormID, std::string>, float> g_lastVector;  // watches
        std::map<std::pair<RE::FormID, std::string>, float> g_lastNudge;
        std::map<std::pair<RE::FormID, std::string>, float> g_nudgeTime;
        std::map<std::pair<RE::FormID, RE::FormID>, std::int8_t> g_lastRank;  // condition factions
        std::unordered_map<RE::FormID, float>        g_firstPlayerRank;
        std::set<RE::FormID>                         g_intoxicated;
        std::set<RE::FormID>                         g_triggered;
        std::set<RE::FormID>                         g_seen;         // checked since the load: state found then isn't news
        int                                          g_playerBand = 0;  // how intoxicated the player visibly is, 0-3
        std::unordered_map<RE::FormID, std::string>  g_moodEvent;    // the strong mood last reported
        std::unordered_map<RE::FormID, float>        g_moodTime;
        std::unordered_map<RE::FormID, float>        g_giftTime;
        std::map<RE::FormID, float>                  g_dragonAttack;  // location → time
        std::set<std::pair<RE::FormID, RE::FormID>>  g_ownedLegacy;   // (actor, SLAX faction) Animus added
        std::map<RE::FormID, int>                    g_lastArousal;   // last sla_Arousal sent per actor
        std::map<RE::FormID, bool>                   g_lastNaked;
        bool                                         g_helgenLogged = false;  // Alduin's attack, saved

        constexpr RE::FormID kUnbound        = 0x03372B;  // MQ101
        constexpr RE::FormID kHelgen         = 0x018A4A;  // HelgenLocation
        constexpr RE::FormID kFalkreathHold  = 0x01676F;  // FalkreathHoldLocation

        // Civil War city battles: CWSiegeObj runs once per city (Whiterun, then Solitude or Windhelm).
        constexpr RE::FormID kSiegeQuest   = 0x096E71;  // CWSiegeObj
        constexpr std::uint32_t kSiegeGate = 2;         // its CityGate alias
        constexpr RE::FormID kWhiterun     = 0x018A56;
        constexpr RE::FormID kSolitude     = 0x018A5A;
        constexpr RE::FormID kWindhelm     = 0x018A57;
        constexpr RE::FormID kSons         = 0x02BF9B;  // CWSonsFaction
        constexpr RE::FormID kLegion       = 0x02BF9A;  // CWImperialFaction
        RE::FormID           g_siegeCity   = 0;          // the city of the battle under way, saved
        std::set<RE::FormID> g_battlesLogged;            // cities whose battle is logged, saved

        void SetRank(RE::Actor* a_actor, RE::TESFaction* a_faction, float a_value);

        // SexLab Aroused's plugin (OSL Aroused's stub, or Animus's legacy mod): factions Animus keeps current.
        constexpr const char* kSla = "SexLabAroused.esm";
        RE::TESFaction* Sla(RE::FormID a_local)
        {
            auto* dh = RE::TESDataHandler::GetSingleton();
            return dh ? dh->LookupForm<RE::TESFaction>(a_local, kSla) : nullptr;
        }

        void SetMembership(RE::Actor* a_actor, RE::FormID a_local, bool a_on)
        {
            auto* f = Sla(a_local);
            if (!f) return;
            const auto key = std::make_pair(a_actor->GetFormID(), f->GetFormID());
            if (a_on) {
                if (!a_actor->IsInFaction(f)) {
                    a_actor->AddToFaction(f, 0);
                    g_ownedLegacy.insert(key);
                }
            } else if (g_ownedLegacy.contains(key)) {
                a_actor->RemoveFromFaction(f);
                g_ownedLegacy.erase(key);
            }
        }

        void UpdateLegacy(RE::Actor* a_actor)
        {
            if (!Sla(0x03FC36) || IsChildActor(a_actor)) return;  // no SexLabAroused.esm loaded
            auto*      eng = Engine::GetSingleton();
            const auto p   = PersonalityStore::GetSingleton()->Get(a_actor);
            const float arousal = eng->Arousal(a_actor) * 100.0f;
            if (!ExternalArousal::Present()) {
            SetRank(a_actor, Sla(0x03FC36), arousal);                                         // sla_Arousal
            SetRank(a_actor, Sla(0x025837), arousal);                                         // sla_Exposure
            SetRank(a_actor, Sla(0x07649B), eng->GetArousalGain(a_actor) * 20.0f);           // sla_ExposureRate (SLA 2.0 = 1x)
            SetRank(a_actor, Sla(0x07C025), eng->Libido(a_actor) * 100.0f);                  // sla_TimeRate
            SetMembership(a_actor, 0x07649C, eng->IsArousalLocked(a_actor));                  // sla_Arousal_Locked
            {
                const auto* body  = a_actor->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kBody);
                const bool  naked = body == nullptr;
                SetMembership(a_actor, 0x077F87, naked);                                      // sla_Naked
                auto& last = g_lastNaked[a_actor->GetFormID()];
                if (last != naked) { last = naked; SendModEvent("OSLA_ActorNakedUpdated", "", naked ? 1.0f : 0.0f, a_actor); }
            }
            {
                const int rounded = static_cast<int>(arousal);
                auto [it, fresh] = g_lastArousal.try_emplace(a_actor->GetFormID(), rounded);
                if (!fresh && std::abs(it->second - rounded) >= 5) {
                    it->second = rounded;
                    SendModEvent("OSLA_ActorArousalUpdated", "", arousal, a_actor);
                }
            }
            SetRank(a_actor, Sla(0x079A72), static_cast<float>(eng->GetGenderPreference(a_actor)));  // sla_GenderPreference
            }
            if (a_actor->IsPlayerRef()) return;
            const auto& f  = p.facets;
            const auto  F  = [&](Facet x) { return f[static_cast<std::size_t>(x)]; };
            float alcohol = 0.0f, skooma = 0.0f, gambling = 0.0f;
            for (const auto& e : eng->IdEntries(a_actor)) {
                if (e.kind != IdKind::Addiction) continue;
                const auto sub = Normalize(e.substance);
                if (sub == "alcohol") alcohol = std::max(alcohol, e.strength);
                if (sub == "skooma") skooma = std::max(skooma, e.strength);
                if (sub == "gambling") gambling = std::max(gambling, e.strength);
            }
            SetMembership(a_actor, 0x0713DA, eng->IsExhibitionist(a_actor));                    // sla_Exhibitionist
            SetMembership(a_actor, 0x08FE8C, alcohol > 0.3f);                                    // SLAX_AlcoholAddictFaction
            SetMembership(a_actor, 0x08F895, skooma > 0.3f);                                     // SLAX_SkoomaAddictFaction
            SetMembership(a_actor, 0x08F8C3, skooma > 0.3f && eng->SubstanceLevel(a_actor, "skooma") < 0.05f);  // SLAX_SkoomaWithdrawalFaction
            SetMembership(a_actor, 0x08F90B, gambling > 0.3f || eng->Vector(a_actor, "gamble", nullptr, true) >= 75.0f);  // SLAX_GamblerFaction
            SetMembership(a_actor, 0x08F906, FactorOf(f, 0) >= 0.4f);                            // SLAX_HonorableFaction
            SetMembership(a_actor, 0x08F907, FactorOf(f, 3) <= -0.4f);                           // SLAX_AggressiveFaction
            SetMembership(a_actor, 0x08F90A, F(Facet::Prudence) <= -0.3f && F(Facet::Unconventionality) >= 0.3f);  // SLAX_HedonistFaction
            SetMembership(a_actor, 0x08F905, FactorOf(f, 0) <= -0.4f && p.sex.libido >= 0.7f);    // SLAX_SleazyFaction
            SetMembership(a_actor, 0x08FE88, p.sex.voyeur);                                      // SLAX_VoyeurFaction
            SetMembership(a_actor, 0x08F8A2, p.sex.attractMen >= 0.3f);                          // SLAX_AttractedToMalesFaction
            SetMembership(a_actor, 0x08F8A3, p.sex.attractWomen >= 0.3f);                        // SLAX_AttractedToFemalesFaction
            SetMembership(a_actor, 0x08F88A, p.sex.dominant);                                    // SLAX_DominantFaction
            SetMembership(a_actor, 0x08F88B, p.sex.submissive);                                  // SLAX_SubmissiveFaction
            SetMembership(a_actor, 0x08F894, eng->Libido(a_actor) >= 0.85f);                     // SLAX_SexAddictFaction
            SetMembership(a_actor, 0x08F8BF, eng->Arousal(a_actor) >= 0.8f && eng->HoursSinceClimax(a_actor) > 72.0f);  // SLAX_VisiblyFrustratedFaction
        }

        RE::TESFaction* Faction(RE::FormID a_local)
        {
            auto* dh = RE::TESDataHandler::GetSingleton();
            return dh ? dh->LookupForm<RE::TESFaction>(a_local, kPlugin) : nullptr;
        }

        RE::Actor* AsActor(RE::TESObjectREFR* a_ref) { return a_ref ? a_ref->As<RE::Actor>() : nullptr; }

        // A disapproving mood hit, at most once every two game hours per NPC.
        std::unordered_map<RE::FormID, float> g_disapproved;
        void Disapprove(RE::Actor* a_actor, float a_now, float a_pleasure)
        {
            auto& t = g_disapproved.try_emplace(a_actor->GetFormID(), -1000.0f).first->second;
            if (a_now - t < 2.0f) return;
            t = a_now;
            Engine::GetSingleton()->AddShift(a_actor, a_pleasure, 0.05f, 0.0f);
        }

        // Alduin's attack on Helgen, once per playthrough: from the moment the dragon appears in Unbound (stage 150),
        // or when an intro-skipping mod moves the quest past it or completes it. Falkreath Hold feels it; all of
        // Skyrim knows.
        void LogHelgen()
        {
            if (g_helgenLogged) return;
            auto* quest = RE::TESForm::LookupByID<RE::TESQuest>(kUnbound);
            if (!quest || (!quest->IsCompleted() && quest->GetCurrentStageID() < 150)) return;
            g_helgenLogged = true;
            WorldEvent we;
            we.type     = WorldEventType::DragonAttack;
            we.location = kFalkreathHold;
            we.strength = 1.0f;
            we.text     = "A dragon attacked Helgen and burned it to the ground.";
            WorldLog::GetSingleton()->Add(we);
            SkyrimNet::WorldKnowledge(we.text, "", "Dragon attack");
            logger::info("World: logged the dragon attack on Helgen.");
        }

        RE::FormID CityOf(RE::TESObjectREFR* a_ref)
        {
            for (auto* loc = a_ref ? a_ref->GetEditorLocation() : nullptr; loc; loc = loc->parentLoc) {
                const auto id = loc->GetFormID();
                if (id == kWhiterun || id == kSolitude || id == kWindhelm) return id;
            }
            return 0;
        }

        // A city battle won by the player's side. The attacked city's residents always lose by it (Whiterun is
        // attacked by the Stormcloaks; the final battle is the player's side attacking the other capital); the
        // winning side's capital is pleased.
        void LogCityBattle()
        {
            auto* quest = RE::TESForm::LookupByID<RE::TESQuest>(kSiegeQuest);
            if (!quest) return;
            if (quest->IsRunning()) {
                if (auto ref = quest->GetAliasedRef(kSiegeGate).get(); ref) {
                    if (const auto city = CityOf(ref.get())) g_siegeCity = city;
                }
            }
            const bool won = quest->IsCompleted() || quest->GetCurrentStageID() >= 9000;
            if (!won || !g_siegeCity || g_battlesLogged.contains(g_siegeCity)) return;
            auto*      player = RE::PlayerCharacter::GetSingleton();
            auto*      sons   = RE::TESForm::LookupByID<RE::TESFaction>(kSons);
            if (!player || !sons) return;
            const bool sonsWon     = player->IsInFaction(sons);
            const bool sonsAttack  = g_siegeCity == kWhiterun || sonsWon;
            const bool attackerWon = sonsAttack == sonsWon;
            auto*      city        = RE::TESForm::LookupByID<RE::BGSLocation>(g_siegeCity);
            const std::string name     = city ? city->GetName() : "the city";
            const std::string attacker = sonsAttack ? "The Stormcloaks" : "The Imperial Legion";
            const std::string winner   = sonsWon ? "the Stormcloaks" : "the Imperial Legion";
            g_battlesLogged.insert(g_siegeCity);

            WorldEvent battle;
            battle.type     = WorldEventType::Battle;
            battle.location = g_siegeCity;
            battle.subject  = sonsWon ? kLegion : kSons;
            battle.strength = 1.0f;
            if (g_siegeCity == kWindhelm) {
                battle.text = "The Imperial Legion took Windhelm and executed Ulfric Stormcloak. The rebellion is over.";
            } else if (g_siegeCity == kSolitude) {
                battle.text = "The Stormcloaks took Solitude and executed General Tullius. The Empire has been driven out of Skyrim.";
            } else {
                battle.text = attackerWon ? std::format("{} took {} after a bloody battle.", attacker, name)
                                          : std::format("{} attacked {} and were driven back by {}.", attacker, name, winner);
            }
            WorldLog::GetSingleton()->Add(battle);
            SkyrimNet::WorldKnowledge(battle.text, "", "Civil War");

            WorldEvent victory;
            victory.type     = WorldEventType::Victory;
            victory.location = sonsWon ? kWindhelm : kSolitude;
            victory.strength = 1.0f;
            victory.text     = std::format("{} celebrates {}'s victory at {}.", sonsWon ? "Windhelm" : "Solitude", winner, name);
            WorldLog::GetSingleton()->Add(victory);
            logger::info("World: logged the battle for {} ({} won).", name, winner);
            g_siegeCity = 0;
        }

        // Nosy: whether a visible change is noticed and talked about.
        bool Noticed()
        {
            const float chance = Attitudes::NoticeChance();
            return chance >= 1.0f || static_cast<float>(std::rand()) / RAND_MAX < chance;
        }

        std::vector<RE::Actor*> LoadedActors()
        {
            std::vector<RE::Actor*> out;
            auto* pl = RE::ProcessLists::GetSingleton();
            if (!pl) return out;
            for (auto& h : pl->highActorHandles) {
                if (auto a = h.get(); a && !a->IsDead() && a->Is3DLoaded()) out.push_back(a.get());
            }
            return out;
        }

        void SetRank(RE::Actor* a_actor, RE::TESFaction* a_faction, float a_value)
        {
            if (!a_faction) return;
            const auto rank = static_cast<std::int8_t>(std::clamp(std::lround(a_value), 0L, 100L));
            auto& last = g_lastRank[{ a_actor->GetFormID(), a_faction->GetFormID() }];
            if (last == rank && a_actor->IsInFaction(a_faction)) return;
            last = rank;
            a_actor->AddToFaction(a_faction, rank);
        }

        std::string SubstanceDrunkWord(const std::string& a_sub)
        {
            if (a_sub == "alcohol") return "visibly drunk";
            if (a_sub == "skooma") return "visibly high on skooma";
            if (a_sub == "cannabis") return "visibly high";
            if (a_sub == "psilocybin") return "visibly tripping on mushrooms";
            return "visibly intoxicated";
        }

        // A mood strong enough for others to notice. a_scale < 1 asks whether it still holds.
        std::string StrongMood(const Mood& a_m, float a_scale)
        {
            const float s = a_scale;
            if (a_m.pleasure <= -0.4f * s && a_m.activation >= 0.45f * s && a_m.dominance >= -0.1f) return "furious";
            if (a_m.activation >= 0.45f * s && a_m.dominance <= -0.4f * s) return "badly frightened";
            if (a_m.pleasure <= -0.6f * s) return "in despair";
            if (a_m.pleasure >= 0.6f * s && a_m.activation >= 0.2f * s) return "overjoyed";
            return {};
        }

        void UpdateActor(RE::Actor* a_actor, float a_now)
        {
            auto*       eng = Engine::GetSingleton();
            const auto& cfg = Settings::Psyche();
            const bool  player = a_actor->IsPlayerRef();

            // Condition factions (CK / OAR), NPCs only.
            if (!player) {
                for (auto [name, id] : kVectorFactions) {
                    SetRank(a_actor, Faction(id), eng->Vector(a_actor, name));
                }
                const auto m = eng->GetMood(a_actor);
                SetRank(a_actor, Faction(kMoodFactions[0]), ToPublic(m.pleasure));
                SetRank(a_actor, Faction(kMoodFactions[1]), ToPublic(m.activation));
                SetRank(a_actor, Faction(kMoodFactions[2]), ToPublic(m.dominance));
                SetRank(a_actor, Faction(kStressFaction), eng->Stress(a_actor) * 100.0f);
                const auto r = Attitudes::TowardDragonborn(a_actor);
                SetRank(a_actor, Faction(kReverentFaction), r.reverent * 100.0f);
                SetRank(a_actor, Faction(kFearfulFaction), r.fearful * 100.0f);
                SetRank(a_actor, Faction(kContemptuousFaction), r.contemptuous * 100.0f);
            }
            {
                // Highest inebriating substance level, 0-100: drives drunk/drugged animations (OAR FactionRank).
                float intox = 0.0f;
                for (const auto& name : Definitions::GetSingleton()->SubstanceNames()) {
                    const auto* sub = Definitions::GetSingleton()->FindSubstance(name);
                    if (sub && sub->inebriating) intox = std::max(intox, eng->SubstanceLevel(a_actor, name));
                }
                SetRank(a_actor, Faction(kIntoxicationFaction), intox * 100.0f);
                if (ExternalArousal::Present() && !IsChildActor(a_actor)) {
                    // Animus's own causes, added into the arousal mod's total.
                    BackgroundMood background;  // SkyrimNet reads the total
                    const auto     m = eng->GetMood(a_actor);
                    const float    c = 15.0f * intox - 15.0f * std::max(0.0f, -m.pleasure) - 10.0f * std::max(0.0f, -m.dominance) - 20.0f * eng->Stress(a_actor);
                    ExternalArousal::Refresh(a_actor, c);
                }
            }

            UpdateLegacy(a_actor);
            SkoomingSkyrim::SyncActor(a_actor);

            // Vector watches and SkyrimNet nudges.
            if (!player) {
                std::vector<std::string> names;
                for (auto& [v, t] : g_watches) names.push_back(v);
                const bool nudge = SkyrimNet::IsConnected() && cfg.snNudges > 0 && eng->HasState(a_actor);
                if (nudge) {
                    for (auto& v : Definitions::GetSingleton()->VectorNames()) {
                        if (!IsSocialVector(v)) names.push_back(v);
                    }
                }
                std::sort(names.begin(), names.end());
                names.erase(std::unique(names.begin(), names.end()), names.end());
                for (const auto& v : names) {
                    auto* const target = IsSocialVector(v) ? RE::PlayerCharacter::GetSingleton() : nullptr;
                    const float value  = eng->Vector(a_actor, v, target);
                    auto&       last  = g_lastVector[{ a_actor->GetFormID(), v }];
                    for (auto& [wv, th] : g_watches) {
                        if (Normalize(wv) == v && last < th && value >= th) {
                            SendModEvent("Animus_OnVectorCrossed", v, value, a_actor);
                        }
                    }
                    last = value;
                    if (!nudge || IsSocialVector(v)) continue;
                    BackgroundMood background;
                    const float    pull     = eng->Vector(a_actor, v, target);
                    auto&          lastPull = g_lastNudge[{ a_actor->GetFormID(), v }];
                    if (lastPull < 85.0f && pull >= 85.0f) {
                        static constexpr std::array<float, 4> kCooldown{ 0.0f, 4.0f, 2.0f, 1.0f };
                        auto& t = g_nudgeTime[{ a_actor->GetFormID(), v }];
                        if (a_now - t >= kCooldown[std::clamp(cfg.snNudges, 0, 3)]) {
                            t = a_now;
                            const std::string who = a_actor->GetName();
                            std::string line;
                            if (v == "drink") line = who + " keeps glancing toward the drinks.";
                            else if (v == "gamble") line = who + " is itching for a wager.";
                            else if (v == "aggression") line = who + " looks ready to start a fight.";
                            else if (v == "flee") line = who + " looks like they want to be anywhere else.";
                            else if (v == "approach") line = who + " is in a bold, flirtatious mood.";
                            else if (v == "arousal") line = who + " seems distracted by desire.";
                            else line = who + " feels a strong pull toward " + v + ".";
                            SkyrimNet::Nudge(a_actor, std::format("animus_{}_{:08X}", v, a_actor->GetFormID()), line, 120000);
                        }
                    }
                    lastPull = pull;
                }
            }

            // State-change events for SkyrimNet (Animus-held state only).
            const RE::FormID id = a_actor->GetFormID();
            const bool       known = !g_seen.insert(id).second;
            const bool       intox = eng->IsIntoxicated(a_actor);
            if (intox && !g_intoxicated.contains(id)) {
                g_intoxicated.insert(id);
                std::string best = "alcohol";
                float       lvl  = 0.0f;
                for (auto& s : Definitions::GetSingleton()->SubstanceNames()) {
                    const float l = eng->SubstanceLevel(a_actor, s);
                    if (l > lvl) { lvl = l; best = s; }
                }
                if (known && Noticed()) SkyrimNet::StateChange(a_actor, std::format("{} is {}.", a_actor->GetName(), SubstanceDrunkWord(best)));
            } else if (!intox && g_intoxicated.contains(id)) {
                g_intoxicated.erase(id);
                if (Noticed()) SkyrimNet::StateChange(a_actor, std::format("{} has sobered up.", a_actor->GetName()));
            }
            if (player) {
                // Each step up (a little, clearly, very) is news to those nearby; a step down only once clearly below it.
                constexpr float kBands[] = { 0.0f, 0.15f, 0.4f, 0.7f };
                float           lvl      = 0.0f;
                for (const auto& s : Definitions::GetSingleton()->SubstanceNames()) {
                    const auto* sub = Definitions::GetSingleton()->FindSubstance(s);
                    if (sub && sub->inebriating) lvl = std::max(lvl, eng->SubstanceLevel(a_actor, s));
                }
                const int band = lvl >= kBands[3] ? 3 : lvl >= kBands[2] ? 2 : lvl >= kBands[1] ? 1 : 0;
                if (band > g_playerBand) {
                    g_playerBand = band;
                    if (known) SkyrimNet::PlayerIntoxication(a_actor, band);
                } else if (band < g_playerBand && lvl < kBands[g_playerBand] - 0.05f) {
                    g_playerBand = band;
                }
            }
            const bool trig = eng->IsTriggered(a_actor);
            if (trig && !g_triggered.contains(id)) {
                g_triggered.insert(id);
                if (known && Noticed()) SkyrimNet::StateChange(a_actor, std::format("{} is visibly shaken.", a_actor->GetName()));
            } else if (!trig) {
                g_triggered.erase(id);
            }
            if (!player && eng->HasState(a_actor) && !a_actor->IsInCombat()) {
                BackgroundMood    background;
                const auto        m    = eng->GetMood(a_actor);
                const std::string mood = StrongMood(m, 1.0f);
                auto&             last = g_moodEvent[id];
                if (!mood.empty() && mood != last) {
                    last = mood;
                    auto& t = g_moodTime.try_emplace(id, -1000.0f).first->second;
                    if (known && a_now - t >= 6.0f && Noticed()) {
                        t = a_now;
                        SkyrimNet::StateChange(a_actor, std::format("{} is {}.", a_actor->GetName(), mood));
                    }
                } else if (mood.empty() && StrongMood(m, 0.7f).empty()) {
                    last.clear();
                }
            }

            // Proximity cues for person-targeted Id entries.
            if (!player && eng->HasState(a_actor)) {
                for (const auto& e : eng->IdEntries(a_actor)) {
                    if (!e.target) continue;
                    auto* t = RE::TESForm::LookupByID<RE::Actor>(e.target);
                    if (t && t->Is3DLoaded() && t->GetPosition().GetDistance(a_actor->GetPosition()) < 1500.0f) {
                        eng->TriggerCue(a_actor, e.target, 0.5f);
                    }
                }
            }

            // First-seen rank toward the player (for "relationship changed in play").
            if (!player && !g_firstPlayerRank.contains(id)) {
                g_firstPlayerRank[id] = eng->RelationshipRank(a_actor, RE::PlayerCharacter::GetSingleton());
            }
        }

        void PlayerIdFromAddiction()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* af     = AddictionManager::GetSingleton();
            if (!player) return;
            auto entries = Engine::GetSingleton()->IdEntries(player);
            for (const auto& name : af->ActiveCategoryNames()) {
                const auto key = af->KeyForName(name);
                if (!af->IsAddicted(key) || !Definitions::GetSingleton()->FindSubstance(name)) continue;
                const bool have = std::any_of(entries.begin(), entries.end(), [&](const IdEntry& e) {
                    return e.kind == IdKind::Addiction && Normalize(e.substance) == Normalize(name);
                });
                if (have) continue;
                IdEntry e;
                e.kind = IdKind::Addiction; e.substance = Normalize(name);
                e.strength = Clamp01(af->GetLevel(key) / 100.0f); e.visibility = Visibility::Private;
                Engine::GetSingleton()->AddIdEntry(player, e);
            }
        }

        // ---------------------------------------------------------------- event sinks

        class Sinks :
            public RE::BSTEventSink<RE::TESHitEvent>,
            public RE::BSTEventSink<RE::TESCombatEvent>,
            public RE::BSTEventSink<RE::TESDeathEvent>,
            public RE::BSTEventSink<RE::TESContainerChangedEvent>,
            public RE::BSTEventSink<RE::TESActorLocationChangeEvent>
        {
        public:
            static Sinks* Get() { static Sinks s; return &s; }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent* e, RE::BSTEventSource<RE::TESHitEvent>*) override
            {
                auto* victim   = e ? AsActor(e->target.get()) : nullptr;
                auto* attacker = e ? AsActor(e->cause.get()) : nullptr;
                if (victim && attacker && victim != attacker) {
                    Engine::GetSingleton()->NoteAttacked(victim, attacker);
                    // Betrayal: a real attack by the player on someone who trusts them.
                    if (attacker->IsPlayerRef() && !victim->IsPlayerRef() && victim->IsHostileToActor(attacker)) {
                        auto* eng = Engine::GetSingleton();
                        if (eng->RelationshipRank(victim, attacker) >= 1.0f) {
                            eng->BondToGrudge(victim, attacker->GetFormID(), "attacked");
                        }
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESCombatEvent* e, RE::BSTEventSource<RE::TESCombatEvent>*) override
            {
                auto* a = e ? AsActor(e->actor.get()) : nullptr;
                auto* t = e ? AsActor(e->targetActor.get()) : nullptr;
                if (!a || !t || e->newState.get() != RE::ACTOR_COMBAT_STATE::kCombat) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                Engine::GetSingleton()->TriggerCue(a, t->GetFormID(), 1.0f);
                Engine::GetSingleton()->AddCombatStress(a, 0.2f);
                // A dragon attacking a town or city.
                auto* race = a->GetRace();
                auto* loc  = a->GetCurrentLocation();
                if (race && loc && loc->GetFormID() != kHelgen && race->HasKeywordString("ActorTypeDragon") &&
                    (loc->HasKeywordString("LocTypeCity") || loc->HasKeywordString("LocTypeTown"))) {
                    std::scoped_lock lk(g_lock);
                    const float      now = NowHours();
                    auto&            t0  = g_dragonAttack[loc->GetFormID()];
                    if (now - t0 > 24.0f) {
                        t0 = now;
                        WorldEvent we;
                        we.type = WorldEventType::DragonAttack; we.location = loc->GetFormID(); we.strength = 1.0f;
                        we.text = std::format("A dragon attacked {}.", loc->GetName());
                        WorldLog::GetSingleton()->Add(we);
                        SkyrimNet::WorldKnowledge(we.text, std::format("contains(get_location(actorUUID), \"{}\")", loc->GetName()), "Dragon attack");
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* e, RE::BSTEventSource<RE::TESDeathEvent>*) override
            {
                if (!e || !e->dead) return RE::BSEventNotifyControl::kContinue;
                auto* victim = AsActor(e->actorDying.get());
                auto* killer = AsActor(e->actorKiller.get());
                if (!victim) return RE::BSEventNotifyControl::kContinue;
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* eng    = Engine::GetSingleton();
                const bool hostileVictim = player && victim->IsHostileToActor(player);

                // Rescue: the player killed whoever had an NPC near death.
                if (killer && killer->IsPlayerRef()) {
                    const float now = NowHours();
                    for (auto* a : LoadedActors()) {
                        if (a == victim || a->IsPlayerRef()) continue;
                        if (eng->HasState(a)) {
                            float lastLow = -1000.0f;
                            RE::FormID lastAtt = 0;
                            eng->ProbeCombat(a, lastLow, lastAtt);
                            if (lastAtt == victim->GetFormID() && now - lastLow < 0.5f) {
                                eng->NoteRescue(a, killer);
                            }
                        }
                    }
                }

                // Witnesses: a non-hostile victim dying nearby.
                if (!hostileVictim) {
                    for (auto* a : LoadedActors()) {
                        if (a == victim || a->IsPlayerRef() || a->IsHostileToActor(victim)) continue;
                        if (a->GetPosition().GetDistance(victim->GetPosition()) > 2000.0f) continue;
                        const auto p    = PersonalityStore::GetSingleton()->Get(a);
                        const float fear = 1.0f + 0.5f * p.facets[static_cast<std::size_t>(Facet::Fearfulness)];
                        eng->AddShift(a, -0.3f, 0.4f * fear, -0.2f * fear);
                    }
                }

                // Named NPCs: the world log reaches family, friends and fellow residents. Named hostiles (bandit chiefs,
                // necromancers, vampire lords) are aggressive by nature in their record and are left out; a townsperson
                // who only turned on the player keeps their unaggressive base value and still counts.
                auto* base       = victim->GetActorBase();
                auto* av         = victim->AsActorValueOwner();
                const bool named = base && base->IsUnique() && !victim->IsPlayerRef();
                const bool hostile = av && av->GetBaseActorValue(RE::ActorValue::kAggression) >= 1.0f;
                if (named && !hostile) {
                    WorldEvent we;
                    we.type       = WorldEventType::Death;
                    auto* loc     = victim->GetEditorLocation() ? victim->GetEditorLocation() : victim->GetCurrentLocation();
                    we.location   = loc ? loc->GetFormID() : 0;
                    we.subject    = PersonalityStore::DataKey(victim);
                    we.cause      = killer ? killer->GetFormID() : 0;
                    we.causeKnown = killer && killer->IsPlayerRef() && !hostileVictim;
                    we.text       = std::format("{} has died.", victim->GetName());
                    WorldLog::GetSingleton()->Add(we);
                    if (loc) {
                        SkyrimNet::WorldKnowledge(we.text, std::format("contains(get_location(actorUUID), \"{}\")", loc->GetName()), "Death");
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* e, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
            {
                if (!e || e->oldContainer != 0x14 || !e->newContainer) return RE::BSEventNotifyControl::kContinue;
                auto* npc = RE::TESForm::LookupByID<RE::Actor>(e->newContainer);
                if (!npc || npc->IsDead() || npc->IsPlayerRef()) return RE::BSEventNotifyControl::kContinue;
                auto* item = RE::TESForm::LookupByID(e->baseObj);
                if (!item) return RE::BSEventNotifyControl::kContinue;
                {
                    std::scoped_lock lk(g_lock);
                    auto&            t   = g_giftTime[npc->GetFormID()];
                    const float      now = NowHours();
                    if (now - t < 1.0f) return RE::BSEventNotifyControl::kContinue;
                    t = now;
                }
                const auto  p     = PersonalityStore::GetSingleton()->Get(npc);
                const float greed = -p.facets[static_cast<std::size_t>(Facet::GreedAvoidance)];
                Engine::GetSingleton()->AddShift(npc, 0.3f * (1.0f + 0.5f * greed), 0.0f, 0.1f);
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESActorLocationChangeEvent* e, RE::BSTEventSource<RE::TESActorLocationChangeEvent>*) override
            {
                auto* a = e ? AsActor(e->actor.get()) : nullptr;
                if (!a || !e->newLoc) return RE::BSEventNotifyControl::kContinue;
                auto* eng = Engine::GetSingleton();
                eng->TriggerCue(a, e->newLoc->GetFormID(), 1.0f);
                for (std::uint32_t i = 0; i < e->newLoc->GetNumKeywords(); ++i) {
                    if (auto kw = e->newLoc->GetKeywordAt(i); kw && *kw) {
                        eng->TriggerCue(a, (*kw)->GetFormID(), 1.0f);
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }

        };
    }

    void OnPostLoad() {}

    void OnDataLoaded()
    {
        ExternalArousal::Detect();
        Scenes::Init();
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESHitEvent>(Sinks::Get());
            holder->AddEventSink<RE::TESCombatEvent>(Sinks::Get());
            holder->AddEventSink<RE::TESDeathEvent>(Sinks::Get());
            holder->AddEventSink<RE::TESContainerChangedEvent>(Sinks::Get());
            holder->AddEventSink<RE::TESActorLocationChangeEvent>(Sinks::Get());
        }
        SkyrimNet::Connect();
        SkyrimNet::Memories::Load();
        SkyrimNet::Signs::Load();
        logger::info("Psyche: event sinks installed.");
    }

    void OnConsume(RE::Actor* a_actor, RE::AlchemyItem* a_item)
    {
        if (!a_actor || !a_item) return;
        auto* defs = Definitions::GetSingleton();
        const Substance* sub = defs->SubstanceForItem(a_item);
        float potency = 1.0f;
        if (!sub && a_item->data.addictionItem) {
            const auto name = AddictionManager::GetSingleton()->NameForKey(a_item->data.addictionItem->GetFormID());
            sub     = defs->FindSubstance(name);
            potency = a_item->data.addictionChance > 0.0f ? a_item->data.addictionChance : 1.0f;
        }
        if (!sub) return;
        if (auto* kwf = a_item->As<RE::BGSKeywordForm>()) {
            if (kwf->HasKeywordString("AnimusWeak")) potency *= 0.5f;
            if (kwf->HasKeywordString("AnimusStrong")) potency *= 1.5f;
        }
        Engine::GetSingleton()->NotifyUse(a_actor, sub->name, potency);
    }

    void OnConsume(RE::Actor* a_actor, RE::IngredientItem* a_item)
    {
        if (!a_actor || !a_item) return;
        const Substance* sub = Definitions::GetSingleton()->SubstanceForItem(a_item);
        if (!sub) return;
        float potency = 1.0f;
        if (a_item->HasKeywordString("AnimusWeak")) potency *= 0.5f;
        if (a_item->HasKeywordString("AnimusStrong")) potency *= 1.5f;
        Engine::GetSingleton()->NotifyUse(a_actor, sub->name, potency);
    }

    void WatchVector(const std::string& a_vector, float a_threshold)
    {
        std::scoped_lock lk(g_lock);
        for (auto& [v, t] : g_watches) {
            if (Normalize(v) == Normalize(a_vector) && t == a_threshold) return;
        }
        g_watches.emplace_back(Normalize(a_vector), a_threshold);
    }

    bool PlayerRankChanged(RE::Actor* a_actor, float& a_from, float& a_to)
    {
        if (!a_actor) return false;
        float first = 0.0f;
        {
            std::scoped_lock lk(g_lock);
            auto it = g_firstPlayerRank.find(a_actor->GetFormID());
            if (it == g_firstPlayerRank.end()) return false;
            first = it->second;
        }
        const float now = Engine::GetSingleton()->RelationshipRank(a_actor, RE::PlayerCharacter::GetSingleton());
        if (now == first) return false;
        a_from = first;
        a_to   = now;
        return true;
    }

    void Tick(float a_delta)
    {
        g_accum += a_delta;
        g_maintainAccum += a_delta;
        if (g_accum < 1.5f) return;
        g_accum = 0.0f;
        auto* ui = RE::UI::GetSingleton();
        if (!ui || ui->GameIsPaused() || !RE::PlayerCharacter::GetSingleton()) return;

        const float now    = NowHours();
        auto*       player = RE::PlayerCharacter::GetSingleton();
        std::vector<RE::Actor*> actors = LoadedActors();
        std::erase_if(actors, [&](RE::Actor* a) { return a->GetPosition().GetDistance(player->GetPosition()) > 4000.0f; });
        {
            std::scoped_lock lk(g_lock);
            const std::size_t n = std::min<std::size_t>(20, actors.size());
            for (std::size_t i = 0; i < n; ++i) {
                UpdateActor(actors[(g_cursor + i) % actors.size()], now);
            }
            if (!actors.empty()) g_cursor = (g_cursor + n) % actors.size();
            UpdateActor(player, now);
        }

        if (SkyrimNet::IsConnected()) {
            std::unordered_map<RE::FormID, std::string> busy;
            for (const auto id : Scenes::Participants()) busy.emplace(id, "occupied with someone");
            for (auto* a : actors) {
                const auto* state = a->AsActorState();
                if (state && state->GetLifeState() == RE::ACTOR_LIFE_STATE::kUnconcious) busy.insert_or_assign(a->GetFormID(), "unconscious");
            }
            busy.erase(player->GetFormID());
            SkyrimNet::UpdateBusy(busy);
        }

        // Nudity of the player: arousal in nearby NPCs attracted to them, scaled by Prudish toward you; the scandalised
        // take a mood hit instead.
        if (!player->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kBody)) {
            for (auto* a : actors) {
                if (a->IsPlayerRef() || IsChildActor(a) || a->GetPosition().GetDistance(player->GetPosition()) >= 1000.0f) continue;
                if (!ExternalArousal::Present()) {
                    const float att = Engine::GetSingleton()->Attraction(a, player);
                    if (att > 0.0f) Engine::GetSingleton()->AddArousal(a, 0.02f * att * Attitudes::NudityArousalScale(a));
                }
                if (Attitudes::Scandalised(a, true)) Disapprove(a, now, -0.15f);
            }
        }

        // Judgemental: someone visibly intoxicated nearby.
        {
            std::vector<RE::Actor*> drunk;
            for (auto* a : actors) if (Engine::GetSingleton()->IsIntoxicated(a)) drunk.push_back(a);
            if (Engine::GetSingleton()->IsIntoxicated(player)) drunk.push_back(player);
            for (auto* a : actors) {
                if (a->IsPlayerRef() || IsChildActor(a) || drunk.empty()) continue;
                for (auto* d : drunk) {
                    if (d == a || d->GetPosition().GetDistance(a->GetPosition()) >= 1000.0f) continue;
                    const float j = Attitudes::Judgement(a, d->IsPlayerRef());
                    if (j >= 1.3f) Disapprove(a, now, -0.05f * std::min(3.0f, j));
                    break;
                }
            }
        }

        if (g_maintainAccum >= 10.0f) {
            g_maintainAccum = 0.0f;
            LogHelgen();
            LogCityBattle();
            Engine::GetSingleton()->Maintain();
            PlayerIdFromAddiction();
            SkyrimNet::Signs::Refresh();
            SkyrimNet::Actions::Refresh();
            SkyrimNet::Memories::Flush();
            SkoomingSkyrim::Tick();
        }
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        std::scoped_lock lk(g_lock);
        if (!a_intfc->OpenRecord('PSRT', 3)) return;
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(g_firstPlayerRank.size()));
        for (auto& [id, r] : g_firstPlayerRank) { a_intfc->WriteRecordData(id); a_intfc->WriteRecordData(r); }
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(g_watches.size()));
        for (auto& [v, t] : g_watches) {
            const auto len = static_cast<std::uint32_t>(v.size());
            a_intfc->WriteRecordData(len);
            a_intfc->WriteRecordData(v.data(), len);
            a_intfc->WriteRecordData(t);
        }
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(g_ownedLegacy.size()));
        for (auto& [a, f] : g_ownedLegacy) { a_intfc->WriteRecordData(a); a_intfc->WriteRecordData(f); }
        a_intfc->WriteRecordData(static_cast<std::uint8_t>(g_helgenLogged ? 1 : 0));
        a_intfc->WriteRecordData(g_siegeCity);
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(g_battlesLogged.size()));
        for (const auto id : g_battlesLogged) a_intfc->WriteRecordData(id);
    }

    bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version)
    {
        if (a_type != 'PSRT') return false;
        std::scoped_lock lk(g_lock);
        g_firstPlayerRank.clear();
        g_watches.clear();
        g_helgenLogged = false;
        g_siegeCity    = 0;
        g_battlesLogged.clear();
        if (a_version < 1 || a_version > 3) return true;
        std::uint32_t n = 0;
        a_intfc->ReadRecordData(n);
        for (std::uint32_t i = 0; i < n; ++i) {
            RE::FormID id = 0; float r = 0.0f;
            a_intfc->ReadRecordData(id); a_intfc->ReadRecordData(r);
            RE::FormID out = 0;
            if (a_intfc->ResolveFormID(id, out)) g_firstPlayerRank[out] = r;
        }
        a_intfc->ReadRecordData(n);
        for (std::uint32_t i = 0; i < n; ++i) {
            std::uint32_t len = 0;
            a_intfc->ReadRecordData(len);
            std::string v(len, '\0');
            if (len) a_intfc->ReadRecordData(v.data(), len);
            float t = 0.0f;
            a_intfc->ReadRecordData(t);
            g_watches.emplace_back(v, t);
        }
        if (a_version >= 2) {
            a_intfc->ReadRecordData(n);
            for (std::uint32_t i = 0; i < n; ++i) {
                RE::FormID a = 0, f = 0, ra = 0, rf = 0;
                a_intfc->ReadRecordData(a); a_intfc->ReadRecordData(f);
                if (a_intfc->ResolveFormID(a, ra) && a_intfc->ResolveFormID(f, rf)) g_ownedLegacy.insert({ ra, rf });
            }
        }
        if (a_version >= 3) {
            std::uint8_t helgen = 0;
            a_intfc->ReadRecordData(helgen);
            g_helgenLogged = helgen != 0;
            a_intfc->ReadRecordData(g_siegeCity);
            a_intfc->ReadRecordData(n);
            for (std::uint32_t i = 0; i < n; ++i) {
                RE::FormID id = 0;
                a_intfc->ReadRecordData(id);
                g_battlesLogged.insert(id);
            }
        }
        return true;
    }

    void Revert()
    {
        std::scoped_lock lk(g_lock);
        g_firstPlayerRank.clear();
        g_watches.clear();
        g_lastVector.clear();
        g_lastNudge.clear();
        g_nudgeTime.clear();
        g_lastRank.clear();
        g_intoxicated.clear();
        g_triggered.clear();
        g_seen.clear();
        g_playerBand = 0;
        g_moodEvent.clear();
        g_moodTime.clear();
        SkyrimNet::UpdateBusy({});
        g_giftTime.clear();
        g_dragonAttack.clear();
        g_ownedLegacy.clear();
        g_lastArousal.clear();
        g_lastNaked.clear();
        g_disapproved.clear();
        g_helgenLogged = false;
        g_siegeCity    = 0;
        g_battlesLogged.clear();
    }
}
