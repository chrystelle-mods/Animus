#include "Psyche/Attitudes.h"

#include "Psyche/Definitions.h"
#include "Psyche/Engine.h"
#include "Psyche/Personality.h"
#include "Settings.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>

namespace Animus::Psyche::Attitudes
{
    namespace
    {
        namespace fs = std::filesystem;

        constexpr RE::FormID kBandit = 0x01BCC0, kForsworn = 0x043599, kThieves = 0x029DA9;
        constexpr RE::FormID kJarl = 0x050920, kPriest = 0x05159A, kCompanions = 0x048362;
        constexpr RE::FormID kSons = 0x02BF9B, kLegion = 0x02BF9A, kThalmor = 0x039F26;

        struct Wording
        {
            std::map<std::string, std::string> lines;  // "low.bold" … "high.shy", "medium" = any delivery
        };

        std::mutex                      g_lock;
        std::map<std::string, Wording>  g_wording;

        float F(const Facets& f, Facet x) { return f[static_cast<std::size_t>(x)]; }

        const Settings::AttitudeSettings& Cfg() { return Settings::Attitudes(); }

        float ValueFor(const Settings::AttitudeValue& a_general, const Settings::TowardYou& a_you, bool a_towardPlayer)
        {
            return a_towardPlayer && a_you.custom ? a_you.own.value : a_general.value;
        }

        bool InFaction(RE::Actor* a, RE::FormID id)
        {
            auto* f = RE::TESForm::LookupByID<RE::TESFaction>(id);
            return a && f && a->IsInFaction(f);
        }

        std::string ClassName(RE::Actor* a)
        {
            auto* base = a ? a->GetActorBase() : nullptr;
            std::string s = base && base->npcClass ? base->npcClass->GetFullName() : "";
            std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return s;
        }

        bool ClassHas(const std::string& a_class, std::initializer_list<const char*> a_needles)
        {
            for (auto* n : a_needles) {
                if (a_class.find(n) != std::string::npos) return true;
            }
            return false;
        }

        // Where an NPC starts on the rough side, from factions: bandits and thieves rougher, jarls and priests finer.
        float FactionRoughness(RE::Actor* a)
        {
            const auto cls = ClassName(a);
            if (InFaction(a, kBandit) || InFaction(a, kForsworn) || InFaction(a, kThieves) ||
                ClassHas(cls, { "bandit", "forsworn", "thief", "pirate", "sailor" })) return 1.6f;
            if (InFaction(a, kJarl) || InFaction(a, kPriest) || InFaction(a, kCompanions) ||
                ClassHas(cls, { "noble", "priest", "jarl" })) return 0.7f;
            return 1.0f;
        }

        float FactionPrudishness(RE::Actor* a)
        {
            const auto cls = ClassName(a);
            if (InFaction(a, kPriest) || ClassHas(cls, { "priest" })) return 1.5f;
            if (InFaction(a, kBandit) || InFaction(a, kForsworn) || ClassHas(cls, { "bandit", "pirate", "sailor" })) return 0.6f;
            return 1.0f;
        }

        // Natural values, zero or above. 1 = an average person.
        float NaturalRoughness(RE::Actor* a, const Facets& f)
        {
            const float r = 1.0f - 0.6f * FactorOf(f, 0) - 0.3f * F(f, Facet::Gentleness) - 0.3f * FactorOf(f, 4);
            return std::max(0.05f, r) * FactionRoughness(a);
        }

        float NaturalPrudishness(RE::Actor* a, const Facets& f)
        {
            float q = 1.0f + 0.4f * FactorOf(f, 4) + 0.3f * FactorOf(f, 0) - 0.5f * F(f, Facet::Unconventionality);
            q = std::max(0.05f, q) * FactionPrudishness(a);
            if (Engine::GetSingleton()->IsExhibitionist(a)) q *= 0.3f;
            return q;
        }

        float NaturalSuspicion(const Facets& f)
        {
            return std::max(0.05f, 1.0f - 0.4f * FactorOf(f, 5) - 0.3f * F(f, Facet::Fairness));
        }

        float NaturalJudgement(RE::Actor* a, const Facets& f)
        {
            const float j = 1.0f + 0.4f * FactorOf(f, 4) + 0.2f * F(f, Facet::Fairness) - 0.4f * F(f, Facet::Unconventionality);
            return std::max(0.05f, j) * (InFaction(a, kPriest) ? 1.4f : 1.0f);
        }

        float NaturalNosiness(const Facets& f)
        {
            return std::max(0.1f, 1.0f + 0.4f * F(f, Facet::Sociability) + 0.2f * F(f, Facet::Inquisitiveness));
        }

        constexpr std::array<float, 5> kFlavorMultiplier{ 0.5f, 1.0f, 1.4f, 2.0f, 1.4f };

        AmorousFlavor FlavorAt(float a_position)
        {
            if (a_position < 0.75f) return AmorousFlavor::Subtle;
            if (a_position < 1.25f) return AmorousFlavor::Romantic;
            if (a_position < 2.0f) return AmorousFlavor::Playful;
            return AmorousFlavor::Lewd;
        }

        bool DragonBloodPossible(RE::Actor* a)
        {
            auto* mq105  = RE::TESForm::LookupByID<RE::TESQuest>(0x0242BA);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!mq105 || !mq105->IsCompleted() || !player || IsChildActor(a)) return false;
            auto* eng = Engine::GetSingleton();
            return eng->MaleAnatomy(a) != eng->MaleAnatomy(player);
        }

        // ----------------------------------------------------------------- fame

        std::mutex                            g_fameLock;
        float                                 g_fame = 0.0f;
        std::chrono::steady_clock::time_point g_fameAt{};

        bool Done(RE::FormID a_quest)
        {
            auto* q = RE::TESForm::LookupByID<RE::TESQuest>(a_quest);
            return q && q->IsCompleted();
        }

        float Fame()
        {
            std::scoped_lock lk(g_fameLock);
            const auto now = std::chrono::steady_clock::now();
            if (now - g_fameAt < std::chrono::seconds(5)) return g_fame;
            g_fameAt = now;
            float f = 0.0f;
            if (Done(0x02610C)) f += 0.2f;   // MQ104 Dragon Rising
            if (Done(0x0242BA)) f += 0.15f;  // MQ105 The Way of the Voice
            if (Done(0x046EF2)) f += 0.3f;   // MQ305 Dragonslayer
            for (const RE::FormID q : { 0x01CEF6u, 0x01F258u, 0x021555u, 0x03CEDAu, 0x0934FBu }) {  // C06, MG08, TG09, DB10, DBDestroy
                if (Done(q)) f += 0.05f;
            }
            if (Done(0x0D1444)) f += 0.1f;   // CWFinale
            // Thane titles: the Favor quests and FreeformRiftenThane grant the title on the way to stage 200. Whiterun's
            // comes with Dragon Rising; Favor253 only wins it back after the war, so it counts once.
            const auto thane = [](RE::FormID a_quest) {
                auto* quest = RE::TESForm::LookupByID<RE::TESQuest>(a_quest);
                return quest && (quest->IsCompleted() || quest->GetCurrentStageID() >= 200);
            };
            for (const RE::FormID q : { 0x0A2C86u, 0x0A2C9Bu, 0x0A2CA6u, 0x0A34CEu, 0x0A34D4u, 0x0A34D7u, 0x0A34DEu, 0x065BDFu }) {
                if (thane(q)) f += 0.03f;
            }
            if (Done(0x02610C) || thane(0x0A2C9E)) f += 0.03f;
            if (auto* p = RE::PlayerCharacter::GetSingleton()) f += std::min(0.1f, p->GetLevel() / 500.0f);
            g_fame = Clamp01(f);
            return g_fame;
        }

        // ----------------------------------------------------------------- wording

        std::string Band(float a_strength) { return a_strength >= 0.7f ? "high" : a_strength >= 0.4f ? "medium" : "low"; }

        std::string Lookup(const std::string& a_key, float a_strength, bool a_bold)
        {
            std::scoped_lock lk(g_lock);
            auto it = g_wording.find(a_key);
            if (it == g_wording.end()) return {};
            const auto& l = it->second.lines;
            const std::string band = Band(a_strength), delivery = a_bold ? "bold" : "shy", other = a_bold ? "shy" : "bold";
            for (const auto& k : { band + "." + delivery, band, band + "." + other, "medium." + delivery, std::string("medium"),
                                   "medium." + other, "low." + delivery, std::string("low") }) {
                if (auto f = l.find(k); f != l.end()) return f->second;
            }
            return {};
        }

        void Replace(std::string& s, std::string_view a_from, const std::string& a_to)
        {
            for (std::size_t p = s.find(a_from); p != std::string::npos; p = s.find(a_from, p + a_to.size())) {
                s.replace(p, a_from.size(), a_to);
            }
        }

        std::string Line(const std::string& a_key, float a_strength, bool a_bold, const std::string& a_name, const std::string& a_target)
        {
            std::string s = Lookup(a_key, a_strength, a_bold);
            if (s.empty()) return {};
            Replace(s, "{name}", a_name);
            Replace(s, "{target}", a_target);
            return "- " + s + "\n";
        }

        void ParseFile(const fs::path& a_path)
        {
            try {
                std::ifstream in(a_path);
                const auto    j = nlohmann::json::parse(in);
                auto          a = j.find("attitudes");
                if (a == j.end() || !a->is_object()) return;
                for (auto& [key, entry] : a->items()) {
                    auto& w = g_wording[key];
                    if (entry.is_string()) {
                        w.lines["medium"] = entry.get<std::string>();
                        continue;
                    }
                    if (!entry.is_object()) continue;
                    for (auto& [band, v] : entry.items()) {
                        if (v.is_string()) {
                            w.lines[band] = v.get<std::string>();
                        } else if (v.is_object()) {
                            for (auto& [delivery, text] : v.items()) {
                                if (text.is_string()) w.lines[band + "." + delivery] = text.get<std::string>();
                            }
                        }
                    }
                }
            } catch (const std::exception& e) {
                logger::error("Attitudes: failed to parse {}: {}", a_path.string(), e.what());
            }
        }
    }

    void Load()
    {
        std::scoped_lock lk(g_lock);
        g_wording.clear();
        const fs::path  dir = fs::path("Data") / "SKSE" / "Plugins" / "Animus" / "Attitudes";
        std::error_code ec;
        if (!fs::exists(dir, ec)) {
            logger::info("Attitudes: no wording folder; SkyrimNet lines stay empty.");
            return;
        }
        std::vector<fs::path> files;
        for (auto& e : fs::directory_iterator(dir, ec)) {
            if (e.is_regular_file() && e.path().extension() == ".json") files.push_back(e.path());
        }
        std::ranges::sort(files);
        for (auto& f : files) ParseFile(f);
        logger::info("Attitudes: {} wording file(s), {} entries.", files.size(), g_wording.size());
    }

    float Multiplier(float a_value) { return std::exp2(std::clamp(a_value, -50.0f, 50.0f) / 50.0f); }

    float LibidoMultiplier() { return Multiplier(Cfg().amorous.value); }

    float InterestTowardPlayerRatio()
    {
        const auto& c = Cfg();
        return c.amorousYou.custom ? Multiplier(c.amorousYou.own.value) / Multiplier(c.amorous.value) : 1.0f;
    }

    bool AllowedTowardPlayer(RE::Actor* a_actor)
    {
        const auto& c = Cfg();
        if (c.amorousYouOff || !a_actor) return false;
        auto*      base = a_actor->GetActorBase();
        const bool male = Engine::GetSingleton()->MaleAnatomy(a_actor) || (base && base->GetSex() == RE::SEX::kMale);
        return male ? c.menToYou : c.womenToYou;
    }

    bool SpousesTowardPlayer() { return Cfg().spousesToYou; }

    AmorousFlavor Amorous(RE::Actor* a_actor, bool a_towardPlayer)
    {
        const auto& c      = Cfg();
        int         flavor = a_towardPlayer && c.amorousYou.custom ? c.amorousYou.own.flavor : c.amorous.flavor;
        const bool  dragon = flavor == static_cast<int>(AmorousFlavor::DragonBlood);
        if (dragon && !(a_towardPlayer && DragonBloodPossible(a_actor))) flavor = static_cast<int>(AmorousFlavor::Lewd);
        const auto  p = PersonalityStore::GetSingleton()->Get(a_actor);
        const float position = NaturalRoughness(a_actor, p.facets) * kFlavorMultiplier[std::clamp(flavor, 0, 4)];
        if (flavor == static_cast<int>(AmorousFlavor::DragonBlood)) return AmorousFlavor::DragonBlood;
        return FlavorAt(position);
    }

    float Patience(RE::Actor*, float a_patience, bool a_towardPlayer)
    {
        const auto& c = Cfg();
        const float m = Multiplier(ValueFor(c.irritable, c.irritableYou, a_towardPlayer));
        return Clamp1(1.0f - (1.0f - a_patience) * m);
    }

    float Offence(bool a_towardPlayer) { return Multiplier(ValueFor(Cfg().irritable, Cfg().irritableYou, a_towardPlayer)); }

    float Outsider(RE::Actor* a_actor, RE::Actor* a_target)
    {
        if (!a_actor || !a_target || a_actor == a_target) return 0.0f;
        auto*       r1 = a_actor->GetRace();
        auto*       r2 = a_target->GetRace();
        std::string n1 = r1 ? r1->GetFullName() : "", n2 = r2 ? r2->GetFullName() : "";
        float       weight = (n1.empty() || n2.empty() || n1 == n2) ? 0.0f : 1.0f;
        if (auto* loc = a_actor->GetCurrentLocation()) {
            const std::string where = loc->GetFullName();
            if (where.find("Windhelm") != std::string::npos && n1 == "Nord" && (n2 == "Dark Elf" || n2 == "Argonian")) weight = 1.5f;
            if (where.find("Markarth") != std::string::npos && InFaction(a_target, kForsworn)) weight = 1.5f;
        }
        if (weight <= 0.0f) return 0.0f;
        const auto  p = PersonalityStore::GetSingleton()->Get(a_actor);
        const auto& c = Cfg();
        return weight * NaturalSuspicion(p.facets) * Multiplier(ValueFor(c.suspicious, c.suspiciousYou, a_target->IsPlayerRef()));
    }

    namespace
    {
        float PrudishPosition(RE::Actor* a, bool a_towardPlayer)
        {
            const auto  p = PersonalityStore::GetSingleton()->Get(a);
            const auto& c = Cfg();
            return NaturalPrudishness(a, p.facets) * Multiplier(ValueFor(c.prudish, c.prudishYou, a_towardPlayer));
        }

        float CrudePosition(RE::Actor* a, bool a_towardPlayer)
        {
            const auto  p = PersonalityStore::GetSingleton()->Get(a);
            const auto& c = Cfg();
            return NaturalRoughness(a, p.facets) * Multiplier(ValueFor(c.crude, c.crudeYou, a_towardPlayer));
        }
    }

    float NudityArousalScale(RE::Actor* a_actor) { return std::clamp(2.0f - PrudishPosition(a_actor, true), 0.0f, 2.0f); }

    bool Scandalised(RE::Actor* a_actor, bool a_towardPlayer) { return PrudishPosition(a_actor, a_towardPlayer) >= 1.4f; }

    float Judgement(RE::Actor* a_actor, bool a_towardPlayer)
    {
        const auto  p = PersonalityStore::GetSingleton()->Get(a_actor);
        const auto& c = Cfg();
        return NaturalJudgement(a_actor, p.facets) * Multiplier(ValueFor(c.judgemental, c.judgementalYou, a_towardPlayer));
    }

    float NoticeChance() { return std::min(1.0f, Multiplier(Cfg().nosy.value)); }

    Regard TowardDragonborn(RE::Actor* a_actor)
    {
        Regard r;
        auto*  player = RE::PlayerCharacter::GetSingleton();
        if (!a_actor || !player || a_actor->IsPlayerRef() || IsChildActor(a_actor)) return r;
        auto*       eng  = Engine::GetSingleton();
        const auto  p    = PersonalityStore::GetSingleton()->Get(a_actor);
        const auto& c    = Cfg();
        const float fame = Fame();

        // Vice: what this NPC can know of the player's habits and crimes.
        float addiction = 0.0f;
        for (const auto& e : eng->IdEntries(player)) {
            if (e.kind == IdKind::Addiction && e.visibility == Visibility::Public) addiction = std::max(addiction, e.strength);
        }
        const float known = Clamp01(0.5f * NaturalNosiness(p.facets) * Multiplier(ValueFor(c.nosy, c.nosyYou, true)));
        float       intox = 0.0f;
        for (const auto& name : Definitions::GetSingleton()->SubstanceNames()) {
            const auto* sub = Definitions::GetSingleton()->FindSubstance(name);
            if (sub && sub->inebriating) intox = std::max(intox, eng->SubstanceLevel(player, name));
        }
        if (eng->IsIntoxicated(player)) intox = std::max(intox, 0.5f);
        const auto* crime  = a_actor->GetCrimeFaction();
        const float bounty = crime ? std::min(0.6f, player->GetCrimeGoldValue(crime) / 1000.0f) : 0.0f;
        float       vice   = 1.0f - (1.0f - addiction * known) * (1.0f - intox) * (1.0f - bounty);
        vice = Clamp01(vice * std::min(2.0f, Judgement(a_actor, true)));

        const auto& f = p.facets;
        float rev  = fame * (1.0f - vice) * std::max(0.05f, 1.0f + 0.4f * FactorOf(f, 0));
        float fear = fame * vice * std::max(0.05f, 1.0f + 0.6f * F(f, Facet::Fearfulness));
        float cont = (1.0f - fame) * vice * std::max(0.05f, 1.0f + 0.4f * FactorOf(f, 0) - 0.3f * F(f, Facet::Gentleness));

        const bool sons = InFaction(player, kSons), legion = InFaction(player, kLegion);
        if (InFaction(a_actor, kThalmor) || (sons && InFaction(a_actor, kLegion)) || (legion && InFaction(a_actor, kSons))) {
            cont += rev;
            rev         = 0.0f;
            r.resentful = cont > 0.0f;
        }
        r.reverent     = Clamp01(rev * Multiplier(c.reverent.value));
        r.fearful      = Clamp01(fear * Multiplier(c.fearful.value));
        r.contemptuous = Clamp01(cont * Multiplier(c.contemptuous.value));
        r.starstruck   = r.reverent >= 0.2f && (eng->Interest(a_actor, player) >= 0.3f ||
                                               (F(f, Facet::Liveliness) > 0.3f && F(f, Facet::SocialSelfEsteem) < 0.0f));
        return r;
    }

    std::string Text(RE::Actor* a_actor)
    {
        if (!a_actor || a_actor->IsPlayerRef() || IsChildActor(a_actor)) return {};
        auto*             eng    = Engine::GetSingleton();
        auto*             player = RE::PlayerCharacter::GetSingleton();
        const auto        p      = PersonalityStore::GetSingleton()->Get(a_actor);
        const auto&       f      = p.facets;
        const auto&       c      = Cfg();
        const std::string name   = a_actor->GetDisplayFullName();
        const std::string you    = player ? player->GetDisplayFullName() : "the player";
        const bool        bold   = F(f, Facet::SocialBoldness) >= 0.0f;
        std::string       out;

        static constexpr std::array<const char*, 5> kAmorous{ "subtle", "romantic", "playful", "lewd", "dragonblood" };

        // Amorous, toward the people they fancy and toward the player.
        const float libido = eng->Libido(a_actor);
        if (libido * std::max(p.sex.attractMen, p.sex.attractWomen) >= 0.35f) {
            out += Line(std::string("amorous.") + kAmorous[static_cast<int>(Amorous(a_actor, false))], libido, bold, name, "people they fancy");
        }
        if (player) {
            const float interest = eng->Interest(a_actor, player);
            if (interest >= 0.15f) {
                out += Line(std::string("amorous.") + kAmorous[static_cast<int>(Amorous(a_actor, true))], interest, bold, name, you);
            }
        }

        // Crude: how rough everyday speech is.
        auto crude = [&](bool a_you) -> std::string {
            const float x = CrudePosition(a_actor, a_you);
            if (x < 0.6f) return "crude.refined";
            if (x >= 2.0f) return "crude.vulgar";
            if (x >= 1.3f) return "crude.rough";
            return {};
        };
        if (auto k = crude(false); !k.empty()) out += Line(k, 0.5f, bold, name, "others");
        if (c.crudeYou.custom) {
            if (auto k = crude(true); !k.empty() && k != crude(false)) out += Line(k, 0.5f, bold, name, you);
        }

        // Prudish: reactions to nudity, revealing clothes and public affection.
        auto prudish = [&](bool a_you) -> std::string {
            const float x = PrudishPosition(a_actor, a_you);
            if (x >= 1.4f) return "prudish.scandalised";
            if (x < 0.6f) return "prudish.appreciative";
            return {};
        };
        if (auto k = prudish(false); !k.empty()) out += Line(k, 0.5f, bold, name, "others");
        if (c.prudishYou.custom) {
            if (auto k = prudish(true); !k.empty() && k != prudish(false)) out += Line(k, 0.5f, bold, name, you);
        }

        // Irritable
        auto irritable = [&](bool a_you) -> std::string {
            const float patience = Patience(a_actor, F(f, Facet::Patience), a_you);
            if (patience <= -0.5f) return "irritable.short";
            if (patience >= 0.6f) return "irritable.patient";
            return {};
        };
        if (auto k = irritable(false); !k.empty()) out += Line(k, 0.5f, bold, name, "others");
        if (c.irritableYou.custom) {
            if (auto k = irritable(true); !k.empty() && k != irritable(false)) out += Line(k, 0.5f, bold, name, you);
        }

        // Suspicious of outsiders: toward the player when the player is one.
        if (player) {
            const float o = Outsider(a_actor, player);
            if (o >= 1.5f) out += Line("suspicious.hostile", std::min(1.0f, o / 3.0f), bold, name, you);
            else if (o > 0.0f && o < 0.6f) out += Line("suspicious.tolerant", 0.5f, bold, name, you);
        }

        // Judgemental: toward drunks, addicts and gamblers.
        if (const float j = Judgement(a_actor, false); j >= 1.3f) {
            const char* k = F(f, Facet::Gentleness) + F(f, Facet::Altruism) > 0.3f ? "judgemental.pitying"
                          : FactorOf(f, 3) < -0.2f                                    ? "judgemental.scornful"
                                                                                       : "judgemental.mocking";
            out += Line(k, std::min(1.0f, j / 2.0f), bold, name, "others");
        }

        // Toward the Dragonborn
        const auto r = TowardDragonborn(a_actor);
        if (r.reverent >= 0.2f) out += Line(r.starstruck ? "reverent.starstruck" : "reverent.respectful", r.reverent, bold, name, you);
        if (r.fearful >= 0.2f) out += Line(r.fearful >= 0.5f ? "fearful.terrified" : "fearful.wary", r.fearful, bold, name, you);
        if (r.contemptuous >= 0.2f) out += Line(r.resentful ? "contemptuous.resentful" : "contemptuous.contemptuous", r.contemptuous, bold, name, you);
        return out;
    }

    std::string Describe(RE::Actor* a_actor)
    {
        if (!a_actor || a_actor->IsPlayerRef()) return {};
        const auto  p = PersonalityStore::GetSingleton()->Get(a_actor);
        const auto  r = TowardDragonborn(a_actor);
        static constexpr std::array<const char*, 5> kAmorous{ "Subtle", "Romantic", "Playful", "Lewd", "Desires dragon blood" };
        return std::format(
            "Natural roughness {:.2f}, prudishness {:.2f}, suspicion {:.2f}, judgement {:.2f}\n"
            "Amorous: {} (toward you {})\nCrude position {:.2f}, Prudish position {:.2f}\n"
            "Fame {:.2f}: Reverent {:.0f}{}, Fearful {:.0f}, Contemptuous {:.0f}{}",
            NaturalRoughness(a_actor, p.facets), NaturalPrudishness(a_actor, p.facets), NaturalSuspicion(p.facets),
            NaturalJudgement(a_actor, p.facets), kAmorous[static_cast<int>(Amorous(a_actor, false))],
            kAmorous[static_cast<int>(Amorous(a_actor, true))], CrudePosition(a_actor, false), PrudishPosition(a_actor, false),
            Fame(), r.reverent * 100, r.starstruck ? " (starstruck)" : "", r.fearful * 100, r.contemptuous * 100,
            r.resentful ? " (resentful)" : "");
    }

    namespace
    {
        Settings::AttitudeSettings PresetValues(int a_preset)
        {
            const auto& cur = Settings::Attitudes();
            Settings::AttitudeSettings c{};
            c.faithful = cur.faithful; c.menToYou = cur.menToYou; c.womenToYou = cur.womenToYou; c.spousesToYou = cur.spousesToYou;
            switch (a_preset) {
            case 1:  // Romantic Skyrim
                c.amorous = { 20.0f, static_cast<int>(AmorousFlavor::Romantic) };
                c.crude   = { -15.0f, 0 };
                break;
            case 2:  // Rough Skyrim
                c.amorous   = { 25.0f, static_cast<int>(AmorousFlavor::Lewd) };
                c.crude     = { 30.0f, 0 };
                c.irritable = { 30.0f, 0 };
                c.prudish   = { -30.0f, 0 };
                break;
            case 3:  // Dragon's seed
                c.amorousYou = { true, { 35.0f, static_cast<int>(AmorousFlavor::DragonBlood) } };
                c.reverent   = { 35.0f, 0 };
                break;
            case 4:  // Feared
                c.fearful     = { 40.0f, 0 };
                c.reverent    = { -30.0f, 0 };
                c.judgemental = { 30.0f, 0 };
                c.nosy        = { 30.0f, 0 };
                break;
            default: break;
            }
            return c;
        }
    }

    void ApplyPreset(int a_preset) { Settings::Attitudes() = PresetValues(a_preset); }

    bool MatchesPreset(int a_preset) { return PresetValues(a_preset) == Settings::Attitudes(); }
}
