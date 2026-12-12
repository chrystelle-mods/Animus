#include "Psyche/Definitions.h"

#include "Psyche/Personality.h"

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

        std::vector<fs::path> JsonFiles(const fs::path& a_dir)
        {
            std::vector<fs::path> files;
            std::error_code       ec;
            if (!fs::exists(a_dir, ec)) {
                return files;
            }
            for (auto& e : fs::directory_iterator(a_dir, ec)) {
                if (e.is_regular_file() && e.path().extension() == ".json") {
                    files.push_back(e.path());
                }
            }
            std::sort(files.begin(), files.end());
            return files;
        }

        RE::FormID KeywordByEditorID(const std::string& a_editorID)
        {
            if (a_editorID.empty()) {
                return 0;
            }
            if (a_editorID.find('|') != std::string::npos) {
                return ResolveRef(a_editorID);
            }
            if (auto* kw = RE::TESForm::LookupByEditorID<RE::BGSKeyword>(a_editorID)) {
                return kw->GetFormID();
            }
            return 0;
        }
    }

    Definitions* Definitions::GetSingleton()
    {
        static Definitions s;
        return &s;
    }

    void Definitions::Load()
    {
        std::scoped_lock lk(_lock);
        _substances.clear();
        _vectors.clear();

        for (const auto& path : JsonFiles(kRoot / "Substances")) {
            try {
                std::ifstream in(path);
                const auto    j = nlohmann::json::parse(in);
                auto          subs = j.find("substances");
                if (subs == j.end() || !subs->is_object()) {
                    continue;
                }
                for (auto& [name, e] : subs->items()) {
                    if (!e.is_object()) continue;
                    Substance s;
                    s.name        = Normalize(name);
                    s.keyword     = KeywordByEditorID(e.value("keyword", ""));
                    s.windowHours = std::max(0.05f, e.value("windowHours", 4.0f));
                    s.threshold   = std::max(0.01f, e.value("threshold", 1.5f));
                    s.inebriating = e.value("inebriating", true);
                    if (auto o = e.find("offsets"); o != e.end() && o->is_object()) {
                        for (auto& [fname, spec] : o->items()) {
                            auto facet = ParseFacet(fname);
                            if (!facet) {
                                logger::warn("Definitions: {}: unknown facet '{}' in '{}'.", path.filename().string(), fname, name);
                                continue;
                            }
                            Offset off;
                            off.facet = *facet;
                            if (spec.is_number()) {
                                off.base = spec.get<float>();
                            } else if (spec.is_object()) {
                                off.base = spec.value("base", 0.0f);
                                if (auto t = spec.find("terms"); t != spec.end() && t->is_object()) {
                                    for (auto& [tname, k] : t->items()) {
                                        if (auto tf = ParseFacet(tname); tf && k.is_number()) {
                                            off.terms.emplace_back(*tf, k.get<float>());
                                        }
                                    }
                                }
                            }
                            s.offsets.push_back(std::move(off));
                        }
                    }
                    _substances[s.name] = std::move(s);
                }
            } catch (const std::exception& ex) {
                logger::error("Definitions: failed to read {}: {}", path.string(), ex.what());
            }
        }

        for (const auto& path : JsonFiles(kRoot / "Vectors")) {
            try {
                std::ifstream in(path);
                const auto    j = nlohmann::json::parse(in);
                auto          vecs = j.find("vectors");
                if (vecs == j.end() || !vecs->is_object()) {
                    continue;
                }
                for (auto& [name, e] : vecs->items()) {
                    if (!e.is_object()) continue;
                    VectorDef v;
                    v.name   = Normalize(name);
                    v.target = e.value("target", false);
                    v.gate   = Normalize(e.value("gate", ""));
                    if (auto in2 = e.find("inputs"); in2 != e.end() && in2->is_object()) {
                        for (auto& [key, w] : in2->items()) {
                            if (w.is_number()) {
                                v.inputs.emplace_back(key, w.get<float>());
                            }
                        }
                    }
                    _vectors[v.name] = std::move(v);  // a redefinition replaces the whole vector
                }
            } catch (const std::exception& ex) {
                logger::error("Definitions: failed to read {}: {}", path.string(), ex.what());
            }
        }
        logger::info("Definitions: {} substance(s), {} vector(s).", _substances.size(), _vectors.size());
    }

    const Substance* Definitions::FindSubstance(std::string_view a_name) const
    {
        std::scoped_lock lk(_lock);
        auto it = _substances.find(Normalize(a_name));
        return it == _substances.end() ? nullptr : &it->second;
    }

    const Substance* Definitions::SubstanceForItem(RE::TESForm* a_item) const
    {
        auto* kwf = a_item ? a_item->As<RE::BGSKeywordForm>() : nullptr;
        if (!kwf) {
            return nullptr;
        }
        std::scoped_lock lk(_lock);
        for (auto& [name, s] : _substances) {
            if (s.keyword) {
                if (auto* kw = RE::TESForm::LookupByID<RE::BGSKeyword>(s.keyword); kw && kwf->HasKeyword(kw)) {
                    return &s;
                }
            }
        }
        return nullptr;
    }

    std::vector<std::string> Definitions::SubstanceNames() const
    {
        std::scoped_lock         lk(_lock);
        std::vector<std::string> out;
        for (auto& [n, s] : _substances) out.push_back(n);
        std::sort(out.begin(), out.end());
        return out;
    }

    const VectorDef* Definitions::FindVector(std::string_view a_name) const
    {
        std::scoped_lock lk(_lock);
        auto it = _vectors.find(Normalize(a_name));
        return it == _vectors.end() ? nullptr : &it->second;
    }

    std::vector<std::string> Definitions::VectorNames() const
    {
        std::scoped_lock         lk(_lock);
        std::vector<std::string> out;
        for (auto& [n, v] : _vectors) out.push_back(n);
        std::sort(out.begin(), out.end());
        return out;
    }
}
