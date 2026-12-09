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
}
