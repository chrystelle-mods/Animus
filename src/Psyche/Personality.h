#pragma once

#include "Psyche/Model.h"

#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Animus::Psyche
{
    struct IdSeed
    {
        IdKind     kind       = IdKind::Addiction;
        RE::FormID target     = 0;      // a form (actor, faction, race, location); 0 = none
        std::string substance;          // addiction target by name ("alcohol")
        float      strength   = 0.5f;   // 0…1
        Visibility visibility = Visibility::Private;
    };

    // One layer's entry for one NPC: everything optional, so missing fields fall through (DESIGN §2.8).
    struct NpcData
    {
        std::string                                 name;
        std::array<std::optional<float>, kFacetCount> facets;  // internal −1…+1
        std::optional<float> attractMen, attractWomen, romanticMen, romanticWomen, libido;
        std::optional<bool>  monogamous;
        std::vector<std::string> preferences;
        std::vector<IdSeed>  id;
        std::uint32_t        bioHash = 0;  // Cache layer only
    };

    struct Personality
    {
        Facets              facets{};
        Sexuality           sex{};
        std::string         source;       // highest layer that set a facet
        std::vector<IdSeed> seeds;
        bool                maleAnatomy = false;  // set per read by Sexuality code, not cached here
    };

    // Baseline personality for every NPC, from data files then record-derived values then templates.
    // Data, never save data. Thread-safe (SkyrimNet decorators read it from worker threads).
    class PersonalityStore
    {
    public:
        static PersonalityStore* GetSingleton();

        void Load();  // kDataLoaded: read Vanilla/, NPCs/, Overrides/, Cache/
        Personality Get(RE::Actor* a_actor);
        void Invalidate();  // settings changed: rebuild rolls on next read

        // Runtime scoring through SkyrimNet writes here (Cache/_Runtime.json).
        void StoreCached(RE::FormID a_base, const Facets& a_facets, std::uint32_t a_bioHash);
        bool HasCached(RE::FormID a_base, std::uint32_t a_bioHash) const;
        // Inspector: write this NPC's current baseline facets to Overrides/_Inspector.json.
        bool SaveOverride(RE::Actor* a_actor);

        static RE::FormID DataKey(RE::Actor* a_actor);  // the base NPC record data files are keyed by

    private:
        enum Layer : std::uint8_t { kCache, kVanilla, kNpcs, kOverrides, kLayerCount };

        Personality Build(RE::Actor* a_actor, RE::FormID a_key);
        void        ApplyLayer(Personality& a_p, const NpcData& a_d, std::string_view a_label, bool& a_any);
        void        LoadFolder(Layer a_layer, std::string_view a_folder);
        void        WriteCache() const;

        mutable std::mutex                                   _lock;
        std::array<std::unordered_map<RE::FormID, NpcData>, kLayerCount> _layers;
        std::unordered_map<RE::FormID, Personality>          _built;  // by actor ref FormID
    };

    // Record-derived facets (tier 4) and faction/class templates with seeded variation (tier 5).
    Facets DeriveFromRecord(RE::Actor* a_actor, bool& a_generic);
    Sexuality RollSexuality(RE::Actor* a_actor, const Facets& a_facets);

    // "Plugin.esp|0xID" → runtime FormID (0 if the plugin isn't loaded).
    RE::FormID ResolveRef(std::string_view a_ref);
    std::string FormRef(RE::FormID a_id);  // runtime FormID → "Plugin.esp|0xID"
}
