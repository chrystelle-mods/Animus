#include "Psyche/Personality.h"

#include "Settings.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace Animus::Psyche
{
    namespace
    {
        namespace fs = std::filesystem;
        const fs::path kRoot = fs::path("Data") / "SKSE" / "Plugins" / "Animus";

        std::string Lower(std::string a_s)
        {
            std::transform(a_s.begin(), a_s.end(), a_s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return a_s;
        }

        std::string EditorOrName(const RE::TESForm* a_form)
        {
            if (!a_form) {
                return {};
            }
            std::string id = a_form->GetFormEditorID();
            if (id.empty()) {
                if (auto* full = a_form->As<RE::TESFullName>()) {
                    id = full->GetFullName();
                }
            }
            return Lower(id);
        }

        void Add(Facets& f, Facet a_facet, float v) { f[static_cast<std::size_t>(a_facet)] += v; }

        struct Rule
        {
            std::string_view needle;
            std::vector<std::pair<Facet, float>> deltas;
        };

        const std::vector<Rule>& VoiceRules()
        {
            static const std::vector<Rule> rules{
                { "coward", { { Facet::Fearfulness, 0.4f }, { Facet::SocialBoldness, -0.3f } } },
                { "arrogant", { { Facet::Modesty, -0.5f }, { Facet::SocialSelfEsteem, 0.3f } } },
                { "condescending", { { Facet::Modesty, -0.4f }, { Facet::Gentleness, -0.2f } } },
                { "drunk", { { Facet::Prudence, -0.3f }, { Facet::Diligence, -0.2f } } },
                { "brute", { { Facet::Gentleness, -0.3f }, { Facet::Patience, -0.2f } } },
                { "sultry", { { Facet::SocialBoldness, 0.3f }, { Facet::Unconventionality, 0.2f } } },
                { "seductive", { { Facet::SocialBoldness, 0.3f }, { Facet::Unconventionality, 0.2f } } },
                { "shrill", { { Facet::Anxiety, 0.2f }, { Facet::Patience, -0.2f } } },
                { "oldgrumpy", { { Facet::Patience, -0.3f }, { Facet::Forgivingness, -0.2f } } },
                { "oldkindly", { { Facet::Gentleness, 0.3f }, { Facet::Altruism, 0.3f } } },
                { "sneaky", { { Facet::Sincerity, -0.3f }, { Facet::Fairness, -0.2f } } },
                { "soldier", { { Facet::Diligence, 0.2f }, { Facet::Fearfulness, -0.2f } } },
                { "guard", { { Facet::Diligence, 0.2f }, { Facet::Fearfulness, -0.1f } } },
                { "commander", { { Facet::SocialBoldness, 0.3f }, { Facet::Organization, 0.2f } } },
                { "warlock", { { Facet::Unconventionality, 0.3f }, { Facet::Altruism, -0.2f } } },
            };
            return rules;
        }

        const std::vector<Rule>& RoleRules()
        {
            static const std::vector<Rule> rules{
                { "bandit", { { Facet::Sincerity, -0.4f }, { Facet::Fairness, -0.5f }, { Facet::Gentleness, -0.3f }, { Facet::Altruism, -0.3f } } },
                { "thie", { { Facet::Sincerity, -0.3f }, { Facet::Fairness, -0.3f }, { Facet::GreedAvoidance, -0.3f } } },
                { "darkbrotherhood", { { Facet::Altruism, -0.5f }, { Facet::Fearfulness, -0.3f }, { Facet::Gentleness, -0.4f } } },
                { "assassin", { { Facet::Altruism, -0.4f }, { Facet::Gentleness, -0.3f } } },
                { "forsworn", { { Facet::Forgivingness, -0.4f }, { Facet::Unconventionality, 0.2f } } },
                { "necromancer", { { Facet::Unconventionality, 0.4f }, { Facet::Altruism, -0.3f } } },
                { "vampire", { { Facet::Altruism, -0.3f }, { Facet::Modesty, -0.3f } } },
                { "priest", { { Facet::Altruism, 0.3f }, { Facet::Sincerity, 0.2f } } },
                { "healer", { { Facet::Altruism, 0.4f }, { Facet::Gentleness, 0.3f } } },
                { "bard", { { Facet::Liveliness, 0.4f }, { Facet::Sociability, 0.4f }, { Facet::Creativity, 0.4f }, { Facet::AestheticAppreciation, 0.3f } } },
                { "merchant", { { Facet::GreedAvoidance, -0.2f }, { Facet::Sociability, 0.1f } } },
                { "blacksmith", { { Facet::Diligence, 0.3f }, { Facet::Perfectionism, 0.2f } } },
                { "mage", { { Facet::Inquisitiveness, 0.3f }, { Facet::Creativity, 0.1f } } },
                { "wizard", { { Facet::Inquisitiveness, 0.3f } } },
                { "beggar", { { Facet::SocialSelfEsteem, -0.4f }, { Facet::Dependence, 0.3f } } },
                { "farmer", { { Facet::Diligence, 0.2f } } },
                { "companions", { { Facet::SocialBoldness, 0.2f }, { Facet::Fearfulness, -0.2f } } },
                { "jarl", { { Facet::SocialSelfEsteem, 0.3f }, { Facet::Modesty, -0.2f } } },
                { "guard", { { Facet::Diligence, 0.2f }, { Facet::Organization, 0.1f } } },
            };
            return rules;
        }

        void ApplyRules(Facets& f, const std::string& a_text, const std::vector<Rule>& a_rules)
        {
            if (a_text.empty()) {
                return;
            }
            for (const auto& r : a_rules) {
                if (a_text.find(r.needle) != std::string::npos) {
                    for (auto [facet, v] : r.deltas) {
                        Add(f, facet, v);
                    }
                }
            }
        }

        std::optional<float> PublicField(const nlohmann::json& a_obj, const char* a_key)
        {
            auto it = a_obj.find(a_key);
            if (it == a_obj.end() || !it->is_number()) {
                return std::nullopt;
            }
            return std::clamp(it->get<float>(), 0.0f, 100.0f) / 100.0f;
        }

        void ParseEntry(NpcData& d, const nlohmann::json& e, const std::string& a_file)
        {
            if (auto n = e.find("name"); n != e.end() && n->is_string()) {
                d.name = n->get<std::string>();
            }
            if (auto f = e.find("facets"); f != e.end() && f->is_object()) {
                for (auto& [k, v] : f->items()) {
                    auto facet = ParseFacet(k);
                    if (!facet || !v.is_number()) {
                        logger::warn("Personality: {}: unknown facet or bad value '{}', skipped.", a_file, k);
                        continue;
                    }
                    d.facets[static_cast<std::size_t>(*facet)] = FromPublic(std::clamp(v.get<float>(), 0.0f, 100.0f));
                }
            }
            if (auto s = e.find("sexuality"); s != e.end() && s->is_object()) {
                if (auto a = s->find("attraction"); a != s->end() && a->is_object()) {
                    if (auto v = PublicField(*a, "men")) d.attractMen = v;
                    if (auto v = PublicField(*a, "women")) d.attractWomen = v;
                }
                if (auto a = s->find("romanticAttraction"); a != s->end() && a->is_object()) {
                    if (auto v = PublicField(*a, "men")) d.romanticMen = v;
                    if (auto v = PublicField(*a, "women")) d.romanticWomen = v;
                }
                if (auto v = PublicField(*s, "libido")) d.libido = v;
                if (auto st = s->find("style"); st != s->end() && st->is_string()) {
                    d.monogamous = Lower(st->get<std::string>()) != "open";
                }
                if (auto p = s->find("preferences"); p != s->end() && p->is_array()) {
                    d.preferences.clear();
                    for (auto& x : *p) {
                        if (x.is_string()) d.preferences.push_back(Lower(x.get<std::string>()));
                    }
                }
            }
            if (auto ids = e.find("id"); ids != e.end() && ids->is_array()) {
                d.id.clear();
                for (auto& x : *ids) {
                    if (!x.is_object()) continue;
                    IdSeed seed;
                    auto kind = ParseIdKind(x.value("kind", ""));
                    if (!kind) {
                        logger::warn("Personality: {}: unknown Id kind '{}', skipped.", a_file, x.value("kind", ""));
                        continue;
                    }
                    seed.kind = *kind;
                    const std::string target = x.value("target", "");
                    if (!target.empty()) {
                        if (target.find('|') != std::string::npos) {
                            seed.target = ResolveRef(target);
                        } else {
                            seed.substance = Lower(target);
                        }
                    }
                    seed.substance = x.contains("substance") ? Lower(x.value("substance", "")) : seed.substance;
                    seed.strength = std::clamp(x.value("strength", 50.0f), 0.0f, 100.0f) / 100.0f;
                    seed.visibility = ParseVisibility(x.value("visibility", "private")).value_or(Visibility::Private);
                    d.id.push_back(seed);
                }
            }
            d.bioHash = e.value("bioHash", 0u);
        }

        void Merge(NpcData& into, const NpcData& from)
        {
            if (!from.name.empty()) into.name = from.name;
            for (std::size_t i = 0; i < kFacetCount; ++i) {
                if (from.facets[i]) into.facets[i] = from.facets[i];
            }
            if (from.attractMen) into.attractMen = from.attractMen;
            if (from.attractWomen) into.attractWomen = from.attractWomen;
            if (from.romanticMen) into.romanticMen = from.romanticMen;
            if (from.romanticWomen) into.romanticWomen = from.romanticWomen;
            if (from.libido) into.libido = from.libido;
            if (from.monogamous) into.monogamous = from.monogamous;
            if (!from.preferences.empty()) into.preferences = from.preferences;
            if (!from.id.empty()) into.id = from.id;
            if (from.bioHash) into.bioHash = from.bioHash;
        }
    }

    RE::FormID ResolveRef(std::string_view a_ref)
    {
        const auto bar = a_ref.find('|');
        if (bar == std::string_view::npos) {
            return 0;
        }
        const std::string plugin(a_ref.substr(0, bar));
        std::string       hex(a_ref.substr(bar + 1));
        try {
            const auto local = static_cast<RE::FormID>(std::stoul(hex, nullptr, 16));
            auto*      dh    = RE::TESDataHandler::GetSingleton();
            return dh ? dh->LookupFormID(local, plugin) : 0;
        } catch (...) {
            return 0;
        }
    }

    std::string FormRef(RE::FormID a_id)
    {
        auto* form = RE::TESForm::LookupByID(a_id);
        if (!form) {
            return {};
        }
        auto* file = form->GetFile(0);
        if (!file) {
            return std::format("|0x{:08X}", a_id);
        }
        return std::format("{}|0x{:06X}", file->GetFilename(), form->GetLocalFormID());
    }

    PersonalityStore* PersonalityStore::GetSingleton()
    {
        static PersonalityStore s;
        return &s;
    }

    RE::FormID PersonalityStore::DataKey(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return 0;
        }
        auto* base = a_actor->GetActorBase();
        if (!base) {
            return 0;
        }
        if (base->IsDynamicForm()) {
            if (auto* root = base->GetRootFaceNPC(); root && !root->IsDynamicForm()) {
                return root->GetFormID();
            }
        }
        return base->GetFormID();
    }

    void PersonalityStore::LoadFolder(Layer a_layer, std::string_view a_folder)
    {
        const auto dir = kRoot / a_folder;
        std::error_code ec;
        if (!fs::exists(dir, ec)) {
            return;
        }
        std::vector<fs::path> files;
        for (auto& e : fs::directory_iterator(dir, ec)) {
            if (e.is_regular_file() && Lower(e.path().extension().string()) == ".json") {
                files.push_back(e.path());
            }
        }
        std::sort(files.begin(), files.end());
        std::size_t count = 0;
        for (const auto& path : files) {
            try {
                std::ifstream in(path);
                const auto    j = nlohmann::json::parse(in);
                auto          npcs = j.find("npcs");
                if (npcs == j.end() || !npcs->is_object()) {
                    continue;
                }
                for (auto& [ref, entry] : npcs->items()) {
                    const RE::FormID id = ResolveRef(ref);
                    if (!id || !entry.is_object()) {
                        continue;  // plugin not loaded, or a bad key
                    }
                    NpcData d;
                    ParseEntry(d, entry, path.filename().string());
                    Merge(_layers[a_layer][id], d);
                    ++count;
                }
            } catch (const std::exception& e) {
                logger::error("Personality: failed to read {}: {}", path.string(), e.what());
            }
        }
        logger::info("Personality: {} entr{} from {}\\.", count, count == 1 ? "y" : "ies", a_folder);
    }

    void PersonalityStore::Load()
    {
        std::scoped_lock lk(_lock);
        for (auto& l : _layers) {
            l.clear();
        }
        _built.clear();
        LoadFolder(kCache, "Cache");
        LoadFolder(kVanilla, "Vanilla");
        LoadFolder(kNpcs, "NPCs");
        LoadFolder(kOverrides, "Overrides");
    }

    void PersonalityStore::Invalidate()
    {
        std::scoped_lock lk(_lock);
        _built.clear();
    }

    void PersonalityStore::ApplyLayer(Personality& a_p, const NpcData& a_d, std::string_view a_label, bool& a_any)
    {
        bool setFacet = false;
        for (std::size_t i = 0; i < kFacetCount; ++i) {
            if (a_d.facets[i]) {
                a_p.facets[i] = *a_d.facets[i];
                setFacet      = true;
            }
        }
        if (setFacet) {
            a_p.source = a_label;
            a_any      = true;
        }
        auto& s = a_p.sex;
        if (a_d.attractMen) { s.attractMen = *a_d.attractMen; s.romanticMen = *a_d.attractMen; }
        if (a_d.attractWomen) { s.attractWomen = *a_d.attractWomen; s.romanticWomen = *a_d.attractWomen; }
        if (a_d.romanticMen) s.romanticMen = *a_d.romanticMen;
        if (a_d.romanticWomen) s.romanticWomen = *a_d.romanticWomen;
        if (a_d.libido) s.libido = *a_d.libido;
        if (a_d.monogamous) s.monogamous = *a_d.monogamous;
        if (!a_d.preferences.empty()) {
            s.dominant = s.submissive = s.exhibitionist = s.voyeur = false;
            for (const auto& pref : a_d.preferences) {
                if (pref == "dominant") s.dominant = true;
                else if (pref == "submissive") s.submissive = true;
                else if (pref == "exhibitionist" || pref == "exhibitionism") s.exhibitionist = true;
                else if (pref == "voyeur" || pref == "voyeurism") s.voyeur = true;
            }
        }
        for (const auto& seed : a_d.id) {
            auto same = std::find_if(a_p.seeds.begin(), a_p.seeds.end(), [&](const IdSeed& x) {
                return x.kind == seed.kind && x.target == seed.target && x.substance == seed.substance;
            });
            if (same != a_p.seeds.end()) {
                *same = seed;
            } else {
                a_p.seeds.push_back(seed);
            }
        }
    }

    Personality PersonalityStore::Build(RE::Actor* a_actor, RE::FormID a_key)
    {
        Personality p;
        bool        generic = false;
        p.facets            = DeriveFromRecord(a_actor, generic);
        p.source            = generic ? "template" : "record";
        p.sex               = RollSexuality(a_actor, p.facets);
        bool any            = false;
        static constexpr std::array<std::string_view, kLayerCount> kLabels{ "runtime scoring", "vanilla data", "mod file", "override" };
        for (std::size_t l = 0; l < kLayerCount; ++l) {
            auto it = _layers[l].find(a_key);
            if (it != _layers[l].end()) {
                ApplyLayer(p, it->second, kLabels[l], any);
            }
        }
        for (auto& f : p.facets) {
            f = Clamp1(f);
        }
        return p;
    }

    Personality PersonalityStore::Get(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return {};
        }
        std::scoped_lock lk(_lock);
        const RE::FormID ref = a_actor->GetFormID();
        if (auto it = _built.find(ref); it != _built.end()) {
            return it->second;
        }
        auto built = Build(a_actor, DataKey(a_actor));
        if (_built.size() > 4000) {
            _built.clear();
        }
        _built[ref] = built;
        return built;
    }

    void PersonalityStore::WriteCache() const
    {
        nlohmann::json j;
        j["format"] = 1;
        j["npcs"]   = nlohmann::json::object();
        for (auto& [id, d] : _layers[kCache]) {
            nlohmann::json e;
            e["name"]    = d.name;
            e["bioHash"] = d.bioHash;
            nlohmann::json facets = nlohmann::json::object();
            for (std::size_t i = 0; i < kFacetCount; ++i) {
                if (d.facets[i]) {
                    facets[std::string(kFacetNames[i])] = static_cast<int>(std::lround(ToPublic(*d.facets[i])));
                }
            }
            e["facets"] = facets;
            j["npcs"][FormRef(id)] = e;
        }
        std::error_code ec;
        fs::create_directories(kRoot / "Cache", ec);
        std::ofstream out(kRoot / "Cache" / "_Runtime.json");
        out << j.dump(2);
    }

    void PersonalityStore::StoreCached(RE::FormID a_base, const Facets& a_facets, std::uint32_t a_bioHash)
    {
        std::scoped_lock lk(_lock);
        auto& d = _layers[kCache][a_base];
        for (std::size_t i = 0; i < kFacetCount; ++i) {
            d.facets[i] = Clamp1(a_facets[i]);
        }
        d.bioHash = a_bioHash;
        if (auto* npc = RE::TESForm::LookupByID<RE::TESNPC>(a_base)) {
            d.name = npc->GetName();
        }
        _built.clear();
        WriteCache();
    }

    bool PersonalityStore::HasCached(RE::FormID a_base, std::uint32_t a_bioHash) const
    {
        std::scoped_lock lk(_lock);
        auto it = _layers[kCache].find(a_base);
        return it != _layers[kCache].end() && it->second.bioHash == a_bioHash;
    }

    bool PersonalityStore::SaveOverride(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return false;
        }
        const auto p   = Get(a_actor);
        const auto key = DataKey(a_actor);
        const auto ref = FormRef(key);
        if (ref.empty() || ref.front() == '|') {
            return false;
        }
        const auto path = kRoot / "Overrides" / "_Inspector.json";
        nlohmann::json j;
        std::error_code ec;
        if (fs::exists(path, ec)) {
            try {
                std::ifstream in(path);
                j = nlohmann::json::parse(in);
            } catch (...) {
                j = nlohmann::json::object();
            }
        }
        j["format"] = 1;
        if (!j.contains("npcs") || !j["npcs"].is_object()) {
            j["npcs"] = nlohmann::json::object();
        }
        nlohmann::json facets = nlohmann::json::object();
        for (std::size_t i = 0; i < kFacetCount; ++i) {
            facets[std::string(kFacetNames[i])] = static_cast<int>(std::lround(ToPublic(p.facets[i])));
        }
        j["npcs"][ref]["name"]   = a_actor->GetName();
        j["npcs"][ref]["facets"] = facets;
        fs::create_directories(kRoot / "Overrides", ec);
        std::ofstream out(path);
        out << j.dump(2);
        logger::info("Personality: saved override for {} ({}).", a_actor->GetName(), ref);
        return true;
    }

    Facets DeriveFromRecord(RE::Actor* a_actor, bool& a_generic)
    {
        Facets f{};
        auto*  base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base) {
            a_generic = true;
            return f;
        }
        a_generic = !base->IsUnique();

        const float agg  = static_cast<float>(std::clamp(static_cast<int>(base->GetAggressionLevel()), 0, 3));
        const float conf = static_cast<float>(std::clamp(static_cast<int>(base->GetConfidenceLevel()), 0, 4));
        const float mor  = static_cast<float>(std::clamp(static_cast<int>(base->GetMoralityLevel()), 0, 3));
        const float ast  = static_cast<float>(std::clamp(static_cast<int>(base->GetAssistanceLevel()), 0, 2));
        Add(f, Facet::Patience, -0.15f * agg);
        Add(f, Facet::Gentleness, -0.15f * agg);
        Add(f, Facet::Forgivingness, -0.1f * agg);
        Add(f, Facet::Fearfulness, (2.0f - conf) * 0.2f);
        Add(f, Facet::SocialBoldness, (conf - 2.0f) * 0.12f);
        Add(f, Facet::Fairness, (mor - 1.5f) * 0.2f);
        Add(f, Facet::Sincerity, (mor - 1.5f) * 0.15f);
        Add(f, Facet::Altruism, (ast - 1.0f) * 0.15f);

        ApplyRules(f, EditorOrName(base->voiceType), VoiceRules());
        ApplyRules(f, EditorOrName(base->npcClass), RoleRules());
        for (const auto& fr : base->factions) {
            if (fr.faction && fr.rank >= 0) {
                ApplyRules(f, EditorOrName(fr.faction), RoleRules());
            }
        }

        // Seeded variation: generic NPCs vary per placed reference, unique ones per record.
        const std::uint32_t seed   = a_generic ? a_actor->GetFormID() : base->GetFormID();
        const float         spread = a_generic ? 0.3f : 0.15f;
        for (std::size_t i = 0; i < kFacetCount; ++i) {
            f[i] = Clamp1(f[i] + spread * HashSigned(seed, static_cast<std::uint32_t>(i)));
        }
        return f;
    }

    Sexuality RollSexuality(RE::Actor* a_actor, const Facets& a_facets)
    {
        Sexuality s;
        auto*     base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base) {
            return s;
        }
        const auto&         cfg    = Settings::Psyche();
        const bool          female = base->GetSex() == RE::SEX::kFemale;
        const std::uint32_t seed   = base->IsUnique() ? PersonalityStore::DataKey(a_actor) : a_actor->GetFormID();
        const float         r      = Hash01(seed, 101);
        const float         same   = cfg.sameSexPercent / 100.0f;
        const float         bi     = cfg.bisexualPercent / 100.0f;
        const float         level  = 0.75f + 0.25f * Hash01(seed, 102);
        float               men = 0.0f, women = 0.0f;
        if (r < same) {
            (female ? women : men) = level;
        } else if (r < same + bi) {
            men = women = level;
        } else {
            (female ? men : women) = level;
        }
        s.attractMen = s.romanticMen = men;
        s.attractWomen = s.romanticWomen = women;
        s.libido = Clamp01(0.5f + 0.25f * HashSigned(seed, 103) +
                           0.1f * a_facets[static_cast<std::size_t>(Facet::Unconventionality)]);

        static constexpr std::array<float, 3> kMonogamy{ 0.5f, 0.75f, 0.9f };
        const float sincerity = a_facets[static_cast<std::size_t>(Facet::Sincerity)];
        s.monogamous = Hash01(seed, 104) < Clamp01(kMonogamy[std::clamp(Settings::Attitudes().faithful, 0, 2)] + 0.2f * sincerity);

        const auto F = [&](Facet x) { return a_facets[static_cast<std::size_t>(x)]; };
        s.exhibitionist = (F(Facet::Unconventionality) + F(Facet::SocialBoldness)) / 2.0f > 0.35f && Hash01(seed, 105) < 0.5f;
        s.voyeur        = Hash01(seed, 106) < 0.08f;
        s.dominant      = F(Facet::SocialBoldness) > 0.3f && Hash01(seed, 107) < 0.3f;
        s.submissive    = !s.dominant && F(Facet::Dependence) > 0.3f && Hash01(seed, 108) < 0.3f;

        // Existing couples: an NPC is attracted to their lover's or spouse's sex.
        if (base->relationships) {
            for (auto* rel : *base->relationships) {
                if (!rel || rel->level.get() != RE::BGSRelationship::RELATIONSHIP_LEVEL::kLover) {
                    continue;
                }
                auto* other = rel->npc1 == base ? rel->npc2 : rel->npc1;
                if (!other) {
                    continue;
                }
                if (other->GetSex() == RE::SEX::kFemale) {
                    s.attractWomen = std::max(s.attractWomen, 0.7f);
                    s.romanticWomen = std::max(s.romanticWomen, 0.7f);
                } else {
                    s.attractMen = std::max(s.attractMen, 0.7f);
                    s.romanticMen = std::max(s.romanticMen, 0.7f);
                }
            }
        }
        return s;
    }
}
