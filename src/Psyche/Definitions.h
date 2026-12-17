#pragma once

#include "Psyche/Model.h"

#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace Animus::Psyche
{
    // One facet offset: (base + Σ k·baselineFacet) × level (DESIGN §2.4).
    struct Offset
    {
        Facet                               facet = Facet::Sincerity;
        float                               base  = 0.0f;
        std::vector<std::pair<Facet, float>> terms;
    };

    // A substance, or an event-driven acute state ("combat", "stress"). Defined by Animus
    // (Substances/*.json); items join a substance by carrying its keyword.
    struct Substance
    {
        std::string         name;
        RE::FormID          keyword     = 0;
        float               windowHours = 4.0f;  // a use fades out over this window
        float               threshold   = 1.5f;  // potency sum at which the level reaches 0.5
        bool                inebriating = true;  // counts for IsIntoxicated
        std::vector<Offset> offsets;
    };

    class Definitions
    {
    public:
        static Definitions* GetSingleton();

        void Load();  // kDataLoaded: Substances/ (later files win)

        const Substance* FindSubstance(std::string_view a_name) const;
        const Substance* SubstanceForItem(RE::TESForm* a_item) const;  // by keyword
        std::vector<std::string> SubstanceNames() const;

    private:
        mutable std::mutex                          _lock;
        std::unordered_map<std::string, Substance>  _substances;  // normalized name
    };
}
