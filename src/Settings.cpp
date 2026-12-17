#include "Settings.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>

namespace
{
    namespace fs = std::filesystem;

    const fs::path kPath = fs::path("Data") / "SKSE" / "Plugins" / "Animus" / "Settings.json";

    std::mutex                  g_lock;
    std::map<std::string, bool> g_categories;
    int                         g_blackoutChance = 100;
    Animus::Settings::PsycheSettings g_psyche;
    Animus::Settings::FaceSettings   g_faces;
    Animus::Settings::WidgetSettings g_widgets;
    Animus::Settings::SkoomaWhoreSettings g_skoomaWhore;
    std::map<std::string, float>          g_radiantProstitution;
    Animus::Settings::AttitudeSettings    g_attitudes;

    struct AttitudeField
    {
        const char*                         key;
        Animus::Settings::AttitudeValue*    value;
        Animus::Settings::TowardYou*        toward;
        int                                 flavors;
    };

    std::vector<AttitudeField> AttitudeFields(Animus::Settings::AttitudeSettings& a)
    {
        return { { "amorous", &a.amorous, &a.amorousYou, 4 },
                 { "crude", &a.crude, &a.crudeYou, 1 },
                 { "prudish", &a.prudish, &a.prudishYou, 1 },
                 { "irritable", &a.irritable, &a.irritableYou, 1 },
                 { "suspicious", &a.suspicious, &a.suspiciousYou, 1 },
                 { "judgemental", &a.judgemental, &a.judgementalYou, 1 },
                 { "nosy", &a.nosy, &a.nosyYou, 1 },
                 { "reverent", &a.reverent, nullptr, 1 },
                 { "fearful", &a.fearful, nullptr, 1 },
                 { "contemptuous", &a.contemptuous, nullptr, 1 } };
    }

    void ReadValue(const nlohmann::json& a_obj, Animus::Settings::AttitudeValue& a_out, int a_flavors)
    {
        a_out.value  = std::clamp(a_obj.value("value", a_out.value), -50.0f, 50.0f);
        a_out.flavor = std::clamp(a_obj.value("flavor", a_out.flavor), 0, std::max(0, a_flavors - 1));
    }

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
        g_widgets        = {};
        g_skoomaWhore    = {};
        g_radiantProstitution.clear();
        g_attitudes      = {};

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
            }
            if (auto p = j.find("widgets"); p != j.end() && p->is_object()) {
                g_widgets.stress      = p->value("stress", g_widgets.stress);
                g_widgets.x           = std::clamp(p->value("x", g_widgets.x), 0.0f, 1280.0f);
                g_widgets.y           = std::clamp(p->value("y", g_widgets.y), 0.0f, 720.0f);
            }
            if (auto p = j.find("skoomaWhore"); p != j.end() && p->is_object()) {
                auto& w = g_skoomaWhore;
                w.effects            = p->value("effects", w.effects);
                w.effectInterval     = std::clamp(p->value("effectInterval", w.effectInterval), 1.0f, 10.0f);
                w.highRiskChance     = std::clamp(p->value("highRiskChance", w.highRiskChance), 0, 100);
                w.forcedDrugChance   = std::clamp(p->value("forcedDrugChance", w.forcedDrugChance), 0, 100);
                w.visuals            = p->value("visuals", w.visuals);
                w.lightVerminasPrice = std::clamp(p->value("lightVerminasPrice", w.lightVerminasPrice), 0, 2);
                w.lightMagesFriend   = std::clamp(p->value("lightMagesFriend", w.lightMagesFriend), 0, 2);
                w.lightArchMage      = std::clamp(p->value("lightArchMage", w.lightArchMage), 0, 2);
                w.scum               = p->value("scum", w.scum);
                w.comments           = p->value("comments", w.comments);
            }
            if (auto p = j.find("radiantProstitution"); p != j.end() && p->is_object()) {
                for (auto& [k, v] : p->items()) {
                    if (v.is_number()) {
                        g_radiantProstitution[k] = v.get<float>();
                    } else if (v.is_boolean()) {
                        g_radiantProstitution[k] = v.get<bool>() ? 1.0f : 0.0f;
                    }
                }
            }
            if (auto p = j.find("psyche"); p != j.end() && p->is_object()) {
                auto& s = g_psyche;
                s.sameSexPercent     = std::clamp(p->value("sameSexPercent", s.sameSexPercent), 0, 100);
                s.bisexualPercent    = std::clamp(p->value("bisexualPercent", s.bisexualPercent), 0, 100);
                s.useBodyGender      = p->value("useBodyGender", s.useBodyGender);
                s.snMemories         = p->value("snMemories", s.snMemories);
                s.snConversations    = p->value("snConversations", s.snConversations);
                s.snNudges           = std::clamp(p->value("snNudges", s.snNudges), 0, 3);
                s.snSubstanceActions = p->value("snSubstanceActions", s.snSubstanceActions);
                s.snBuying           = p->value("snBuying", s.snBuying);
                s.snAskPlayer        = p->value("snAskPlayer", s.snAskPlayer);
                s.snOnTheHouse       = p->value("snOnTheHouse", s.snOnTheHouse);
                s.snShortLivedEvents = p->value("snShortLivedEvents", s.snShortLivedEvents);
                s.snChoices          = p->value("snChoices", s.snChoices);
                s.snChoicesTalk      = p->value("snChoicesTalk", s.snChoicesTalk);
                s.snChoicesTyping    = p->value("snChoicesTyping", s.snChoicesTyping);
                s.snChoicesCount     = std::clamp(p->value("snChoicesCount", s.snChoicesCount), 2, 5);
            }
            if (auto p = j.find("attitudes"); p != j.end() && p->is_object()) {
                auto& a = g_attitudes;
                for (auto& [key, value, toward, flavors] : AttitudeFields(a)) {
                    if (auto o = p->find(key); o != p->end() && o->is_object()) {
                        ReadValue(*o, *value, flavors);
                        if (toward) {
                            if (auto y = o->find("towardYou"); y != o->end() && y->is_object()) {
                                toward->custom = y->value("custom", false);
                                ReadValue(*y, toward->own, std::string_view(key) == "amorous" ? 5 : flavors);
                            }
                        }
                    }
                }
                if (auto o = p->find("amorous"); o != p->end() && o->is_object()) {
                    if (auto y = o->find("towardYou"); y != o->end() && y->is_object()) {
                        a.amorousYouOff = y->value("off", a.amorousYouOff);
                        a.menToYou      = y->value("men", a.menToYou);
                        a.womenToYou    = y->value("women", a.womenToYou);
                        a.spousesToYou  = y->value("spouses", a.spousesToYou);
                    }
                }
                a.faithful = std::clamp(p->value("faithful", a.faithful), 0, 2);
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
                                    { "wired", g_faces.wired } };
            j["widgets"]        = { { "stress", g_widgets.stress },
                                    { "x", g_widgets.x }, { "y", g_widgets.y } };
            const auto& w       = g_skoomaWhore;
            j["skoomaWhore"]    = {
                { "effects", w.effects }, { "effectInterval", w.effectInterval },
                { "highRiskChance", w.highRiskChance }, { "forcedDrugChance", w.forcedDrugChance },
                { "visuals", w.visuals }, { "lightVerminasPrice", w.lightVerminasPrice },
                { "lightMagesFriend", w.lightMagesFriend }, { "lightArchMage", w.lightArchMage },
                { "scum", w.scum }, { "comments", w.comments }
            };
            j["radiantProstitution"] = g_radiantProstitution;
            const auto& s       = g_psyche;
            j["psyche"]         = {
                { "sameSexPercent", s.sameSexPercent }, { "bisexualPercent", s.bisexualPercent },
                { "useBodyGender", s.useBodyGender },
                { "snMemories", s.snMemories }, { "snConversations", s.snConversations },
                { "snNudges", s.snNudges }, { "snSubstanceActions", s.snSubstanceActions }, { "snBuying", s.snBuying }, { "snAskPlayer", s.snAskPlayer },
                { "snOnTheHouse", s.snOnTheHouse }, { "snShortLivedEvents", s.snShortLivedEvents },
                { "snChoices", s.snChoices }, { "snChoicesTalk", s.snChoicesTalk }, { "snChoicesTyping", s.snChoicesTyping },
                { "snChoicesCount", s.snChoicesCount }
            };
            auto&          a = g_attitudes;
            nlohmann::json att;
            for (auto& [key, value, toward, flavors] : AttitudeFields(a)) {
                nlohmann::json o = { { "value", value->value }, { "flavor", value->flavor } };
                if (toward) {
                    o["towardYou"] = { { "custom", toward->custom }, { "value", toward->own.value }, { "flavor", toward->own.flavor } };
                }
                att[key] = std::move(o);
            }
            att["amorous"]["towardYou"]["off"]     = a.amorousYouOff;
            att["amorous"]["towardYou"]["men"]     = a.menToYou;
            att["amorous"]["towardYou"]["women"]   = a.womenToYou;
            att["amorous"]["towardYou"]["spouses"] = a.spousesToYou;
            att["faithful"] = a.faithful;
            j["attitudes"]  = std::move(att);
        }
        try {
            std::error_code ec;
            fs::create_directories(kPath.parent_path(), ec);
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

    WidgetSettings& Widgets() { return g_widgets; }

    SkoomaWhoreSettings& SkoomaWhore() { return g_skoomaWhore; }
    std::map<std::string, float>& RadiantProstitution() { return g_radiantProstitution; }

    AttitudeSettings& Attitudes() { return g_attitudes; }
}
