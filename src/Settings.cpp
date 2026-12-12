#include "Settings.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>

namespace
{
    namespace fs = std::filesystem;

    const fs::path kPath = fs::path("Data") / "SKSE" / "Plugins" / "Animus_Settings.json";

    std::mutex                  g_lock;
    std::map<std::string, bool> g_categories;
    int                         g_blackoutChance = 100;
    Animus::Settings::PsycheSettings g_psyche;
    Animus::Settings::FaceSettings   g_faces;

    std::string Lower(std::string a_s)
    {
        std::transform(a_s.begin(), a_s.end(), a_s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return a_s;
    }
}

namespace Animus::Settings
{
    void Load()
    {
        std::scoped_lock lk(g_lock);
        g_categories.clear();
        g_blackoutChance = 100;
        g_psyche         = {};
        g_faces          = {};

        std::error_code ec;
        if (!fs::exists(kPath, ec)) {
            logger::info("Settings: {} not found, using defaults.", kPath.string());
            return;
        }
        try {
            std::ifstream in(kPath);
            const auto    j = nlohmann::json::parse(in);
            g_blackoutChance = std::clamp(j.value("blackoutChance", 100), 0, 100);
            if (auto c = j.find("categories"); c != j.end() && c->is_object()) {
                for (auto& [name, on] : c->items()) {
                    if (on.is_boolean()) {
                        g_categories[Lower(name)] = on.get<bool>();
                    }
                }
            }
            if (auto p = j.find("faces"); p != j.end() && p->is_object()) {
                g_faces.drunk      = p->value("drunk", g_faces.drunk);
                g_faces.high       = p->value("high", g_faces.high);
                g_faces.stoned     = p->value("stoned", g_faces.stoned);
                g_faces.wired      = p->value("wired", g_faces.wired);
                g_faces.frustrated = p->value("frustrated", g_faces.frustrated);
            }
            if (auto p = j.find("psyche"); p != j.end() && p->is_object()) {
                auto& s = g_psyche;
                s.sameSexPercent     = std::clamp(p->value("sameSexPercent", s.sameSexPercent), 0, 100);
                s.bisexualPercent    = std::clamp(p->value("bisexualPercent", s.bisexualPercent), 0, 100);
                s.worldLibido        = std::clamp(p->value("worldLibido", s.worldLibido), -50.0f, 50.0f);
                s.faithfulness       = std::clamp(p->value("faithfulness", s.faithfulness), 0, 2);
                s.useBodyGender      = p->value("useBodyGender", s.useBodyGender);
                s.worldEvents        = p->value("worldEvents", s.worldEvents);
                s.worldEventStrength = std::clamp(p->value("worldEventStrength", s.worldEventStrength), 0, 2);
                s.romance            = p->value("romance", s.romance);
                s.approachMen        = p->value("approachMen", s.approachMen);
                s.approachWomen      = p->value("approachWomen", s.approachWomen);
                s.spousesInterested  = p->value("spousesInterested", s.spousesInterested);
                s.reactToPlayerState = p->value("reactToPlayerState", s.reactToPlayerState);
                s.cravingMessages    = p->value("cravingMessages", s.cravingMessages);
                s.snPulls            = p->value("snPulls", s.snPulls);
                s.snMemories         = p->value("snMemories", s.snMemories);
                s.snNudges           = std::clamp(p->value("snNudges", s.snNudges), 0, 3);
            }
            logger::info("Settings: loaded (blackoutChance {}, {} category switch(es)).", g_blackoutChance,
                         g_categories.size());
        } catch (const std::exception& e) {
            logger::error("Settings: failed to parse {}: {}", kPath.string(), e.what());
        }
    }

    void Save()
    {
        nlohmann::json j;
        {
            std::scoped_lock lk(g_lock);
            j["blackoutChance"] = g_blackoutChance;
            j["categories"]     = g_categories;
            j["faces"]          = { { "drunk", g_faces.drunk }, { "high", g_faces.high }, { "stoned", g_faces.stoned },
                                    { "wired", g_faces.wired }, { "frustrated", g_faces.frustrated } };
            const auto& s       = g_psyche;
            j["psyche"]         = {
                { "sameSexPercent", s.sameSexPercent }, { "bisexualPercent", s.bisexualPercent },
                { "worldLibido", s.worldLibido }, { "faithfulness", s.faithfulness },
                { "useBodyGender", s.useBodyGender }, { "worldEvents", s.worldEvents },
                { "worldEventStrength", s.worldEventStrength }, { "romance", s.romance },
                { "approachMen", s.approachMen }, { "approachWomen", s.approachWomen },
                { "spousesInterested", s.spousesInterested }, { "reactToPlayerState", s.reactToPlayerState },
                { "cravingMessages", s.cravingMessages }, { "snPulls", s.snPulls }, { "snMemories", s.snMemories },
                { "snNudges", s.snNudges }
            };
        }
        try {
            std::ofstream out(kPath);
            out << j.dump(2);
            logger::info("Settings: saved {}.", kPath.string());
        } catch (const std::exception& e) {
            logger::error("Settings: failed to write {}: {}", kPath.string(), e.what());
        }
    }

    bool IsCategoryEnabled(const std::string& a_name)
    {
        std::scoped_lock lk(g_lock);
        const auto       it = g_categories.find(Lower(a_name));
        return it == g_categories.end() || it->second;
    }

    void SetCategoryEnabled(const std::string& a_name, bool a_on)
    {
        std::scoped_lock lk(g_lock);
        g_categories[Lower(a_name)] = a_on;
    }

    int BlackoutChance() { return g_blackoutChance; }

    int* BlackoutChancePtr() { return &g_blackoutChance; }

    PsycheSettings& Psyche() { return g_psyche; }

    FaceSettings& Faces() { return g_faces; }
}
