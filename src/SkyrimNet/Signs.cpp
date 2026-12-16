#include "SkyrimNet/Signs.h"

#include "Addiction.h"
#include "Psyche/Engine.h"
#include "Settings.h"
#include "SkyrimNet/Bridge.h"
#include "SkyrimNet/PublicAPI.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>
#include <tuple>

namespace Animus::SkyrimNet::Signs
{
    using namespace Animus::Psyche;

    namespace
    {
        namespace fs = std::filesystem;
        const fs::path kFolder = fs::path("Data") / "SKSE" / "Plugins" / "Animus" / "Signs";

        constexpr std::uint32_t kRecord  = 'PSSG';
        constexpr std::uint32_t kVersion = 1;

        struct Tier
        {
            float       level = 0.0f;  // 0-100
            std::string text;          // listener view
            std::string memory;        // the observer's memory; "" = none at this tier
        };

        std::mutex                                     g_lock;
        std::map<std::string, std::vector<Tier>>       g_tiers;        // substance → tiers, ascending
        std::map<std::string, float>                   g_playerLevels; // substance → 0-100; faction key → the player's rank (-1 = not in it)
        std::map<std::string, std::pair<std::string, RE::FormID>> g_factions;  // "faction:Plugin.esp|0xID" → (plugin, local id)
        std::map<std::tuple<RE::FormID, RE::FormID, std::string>, int> g_remembered;  // (observer, addict, substance) → tier index + 1
        std::atomic<std::uint32_t>                     g_load{ 0 };

        struct Person
        {
            std::string name;
            bool        female = false;
        };

        Person Describe(RE::Actor* a_actor)
        {
            auto*       base = a_actor ? a_actor->GetActorBase() : nullptr;
            std::string n    = a_actor ? a_actor->GetDisplayFullName() : "";
            if (n.empty()) n = "someone";
            return { n, base && base->IsFemale() };
        }

        void Replace(std::string& a_text, std::string_view a_token, const std::string& a_with)
        {
            for (auto at = a_text.find(a_token); at != std::string::npos; at = a_text.find(a_token, at + a_with.size())) {
                a_text.replace(at, a_token.size(), a_with);
            }
        }

        std::string Fill(std::string a_text, const Person& a_who)
        {
            Replace(a_text, "{name}", a_who.name);
            Replace(a_text, "{he}", a_who.female ? "she" : "he");
            Replace(a_text, "{him}", a_who.female ? "her" : "him");
            Replace(a_text, "{his}", a_who.female ? "her" : "his");
            if (!a_text.empty()) a_text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(a_text[0])));
            return a_text;
        }

        // Caller holds g_lock.
        float LevelLocked(RE::Actor* a_actor, const std::string& a_substance)
        {
            if (g_factions.contains(a_substance)) {
                if (!a_actor->IsPlayerRef()) return -1.0f;  // faction signs describe the player only
                const auto it = g_playerLevels.find(a_substance);
                return it == g_playerLevels.end() ? -1.0f : it->second;
            }
            if (a_actor->IsPlayerRef()) {
                const auto it = g_playerLevels.find(a_substance);
                return it == g_playerLevels.end() ? 0.0f : it->second;
            }
            float best = 0.0f;
            for (const auto& e : Engine::GetSingleton()->IdEntries(a_actor)) {
                if (e.kind == IdKind::Addiction && Normalize(e.substance) == a_substance) best = std::max(best, e.strength * 100.0f);
            }
            return best;
        }

        // Caller holds g_lock. Index of the highest tier reached, or -1.
        int TierLocked(RE::Actor* a_actor, const std::string& a_substance)
        {
            const auto it = g_tiers.find(a_substance);
            if (it == g_tiers.end()) return -1;
            const float level = LevelLocked(a_actor, a_substance);
            int         found = -1;
            for (int i = 0; i < static_cast<int>(it->second.size()); ++i) {
                if (level >= it->second[i].level) found = i;
            }
            return found;
        }

        void Remember(RE::Actor* a_observer, RE::Actor* a_addict)
        {
            if (!a_observer || !a_addict || a_observer == a_addict || a_observer->IsPlayerRef() || a_observer->IsDead()) return;
            if (!Settings::Psyche().snMemories || !PublicAddMemory) return;
            struct Job { RE::FormID observer; RE::FormID addict; std::string text; };
            std::vector<Job> jobs;
            {
                std::scoped_lock lk(g_lock);
                for (const auto& [substance, tiers] : g_tiers) {
                    int tier = TierLocked(a_addict, substance);
                    while (tier >= 0 && tiers[tier].memory.empty()) --tier;
                    if (tier < 0) continue;
                    auto& seen = g_remembered[{ a_observer->GetFormID(), a_addict->GetFormID(), substance }];
                    if (seen > tier) continue;
                    seen = tier + 1;
                    jobs.push_back({ a_observer->GetFormID(), a_addict->GetFormID(), Fill(tiers[tier].memory, Describe(a_addict)) });
                }
            }
            if (jobs.empty()) return;
            std::thread([jobs = std::move(jobs), load = g_load.load()] {
                for (const auto& job : jobs) {
                    if (load != g_load) return;
                    try {
                        const std::string related = std::format("[{}]", job.addict);
                        PublicAddMemory(job.observer, job.text.c_str(), 0.6f, "KNOWLEDGE", "", "", R"(["animus","addiction"])", related.c_str());
                        logger::info("Signs: {:08X} remembers: {}", job.observer, job.text);
                    } catch (...) {
                    }
                }
            }).detach();
        }
    }

    void Load()
    {
        std::scoped_lock lk(g_lock);
        g_tiers.clear();
        g_factions.clear();
        std::error_code       ec;
        std::vector<fs::path> files;
        for (const auto& f : fs::directory_iterator(kFolder, ec)) {
            if (f.path().extension() == ".json") files.push_back(f.path());
        }
        std::ranges::sort(files);
        for (const auto& path : files) {
            try {
                std::ifstream in(path);
                const auto    j = nlohmann::json::parse(in);
                for (const auto& [substance, list] : j.at("signs").items()) {
                    std::vector<Tier> tiers;
                    for (const auto& t : list) {
                        tiers.push_back({ std::clamp(t.value("level", 0.0f), 0.0f, 100.0f), t.value("text", ""), t.value("memory", "") });
                    }
                    std::ranges::sort(tiers, {}, &Tier::level);
                    if (substance.starts_with("faction:")) {
                        // "faction:Plugin.esp|0x00BA68": level is the player's rank in that faction
                        const auto spec = substance.substr(8);
                        const auto bar  = spec.find('|');
                        if (bar == std::string::npos) continue;
                        g_factions[substance] = { spec.substr(0, bar), static_cast<RE::FormID>(std::stoul(spec.substr(bar + 1), nullptr, 16)) };
                        g_tiers[substance]    = std::move(tiers);
                        continue;
                    }
                    g_tiers[Normalize(substance)] = std::move(tiers);
                }
            } catch (const std::exception& e) {
                logger::error("Signs: {}: {}", path.string(), e.what());
            }
        }
        logger::info("Signs: {} substance(s) with visible signs.", g_tiers.size());
    }

    void Refresh()
    {
        auto*                        af = AddictionManager::GetSingleton();
        std::map<std::string, float> levels;
        {
            std::scoped_lock lk(g_lock);
            for (const auto& [substance, tiers] : g_tiers) {
                if (g_factions.contains(substance)) continue;
                const auto key = af->KeyForName(substance);
                if (key) levels[substance] = af->GetLevel(key);
            }
            auto* dh     = RE::TESDataHandler::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            for (const auto& [key, form] : g_factions) {
                auto* faction   = dh ? dh->LookupForm<RE::TESFaction>(form.second, form.first) : nullptr;
                levels[key]     = (faction && player && player->IsInFaction(faction)) ? static_cast<float>(player->GetFactionRank(faction, true)) : -1.0f;
            }
        }
        std::scoped_lock lk(g_lock);
        g_playerLevels = std::move(levels);
    }

    std::string Text(RE::Actor* a_actor)
    {
        if (!a_actor) return {};
        std::string      out;
        std::scoped_lock lk(g_lock);
        for (const auto& [substance, tiers] : g_tiers) {
            const int tier = TierLocked(a_actor, substance);
            if (tier >= 0 && !tiers[tier].text.empty()) out += "- " + Fill(tiers[tier].text, Describe(a_actor)) + "\n";
        }
        return out;
    }

    void OnDialogue(const char* a_json)
    {
        RE::FormID speaker = 0, listener = 0;
        try {
            const auto j = nlohmann::json::parse(a_json);
            speaker      = j.value("originatingActorFormId", 0u);
            listener     = j.value("targetActorFormId", 0u);
        } catch (...) {
            return;
        }
        if (!speaker || !listener || speaker == listener) return;
        SKSE::GetTaskInterface()->AddTask([speaker, listener] {
            auto* a = RE::TESForm::LookupByID<RE::Actor>(speaker);
            auto* b = RE::TESForm::LookupByID<RE::Actor>(listener);
            Remember(a, b);
            Remember(b, a);
        });
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        std::scoped_lock lk(g_lock);
        if (!a_intfc->OpenRecord(kRecord, kVersion)) return;
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(g_remembered.size()));
        for (const auto& [key, tier] : g_remembered) {
            const auto& [observer, addict, substance] = key;
            a_intfc->WriteRecordData(observer);
            a_intfc->WriteRecordData(addict);
            a_intfc->WriteRecordData(static_cast<std::uint32_t>(substance.size()));
            a_intfc->WriteRecordData(substance.data(), static_cast<std::uint32_t>(substance.size()));
            a_intfc->WriteRecordData(tier);
        }
    }

    bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version)
    {
        if (a_type != kRecord) return false;
        if (a_version != kVersion) return true;
        std::scoped_lock lk(g_lock);
        std::uint32_t    count = 0;
        a_intfc->ReadRecordData(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            RE::FormID    observer = 0, addict = 0;
            std::uint32_t len  = 0;
            int           tier = 0;
            if (!a_intfc->ReadRecordData(observer) || !a_intfc->ReadRecordData(addict) || !a_intfc->ReadRecordData(len) || len > 256) break;
            std::string substance(len, '\0');
            if (!a_intfc->ReadRecordData(substance.data(), len) || !a_intfc->ReadRecordData(tier)) break;
            RE::FormID o = 0, a = 0;
            if (!a_intfc->ResolveFormID(observer, o) || !a_intfc->ResolveFormID(addict, a)) continue;
            g_remembered[{ o, a, substance }] = tier;
        }
        return true;
    }

    void Revert()
    {
        std::scoped_lock lk(g_lock);
        g_remembered.clear();
        ++g_load;
    }
}
