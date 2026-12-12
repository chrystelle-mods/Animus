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

    // A vector: inputs and weights; raw = Σ w·input, value = 50 + 50·tanh(raw) (DESIGN §2.7).
    struct VectorDef
    {
        std::string                                name;
        bool                                       target = false;
        std::string                                gate;   // "attraction": × attraction to the target
        std::vector<std::pair<std::string, float>> inputs; // prefixed keys: facet., factor., mood., acute., id., sex., target., arousal, bias
    };

    // Urges about a particular person; with no target given, they are read toward the player.
    inline bool IsSocialVector(std::string_view a_name) { return a_name == "seekout" || a_name == "avoid" || a_name == "help"; }

    class Definitions
    {
    public:
        static Definitions* GetSingleton();

        void Load();  // kDataLoaded: Substances/ and Vectors/ (later files win; a vector is replaced whole)

        const Substance* FindSubstance(std::string_view a_name) const;
        const Substance* SubstanceForItem(RE::TESForm* a_item) const;  // by keyword
        std::vector<std::string> SubstanceNames() const;

        const VectorDef* FindVector(std::string_view a_name) const;
        std::vector<std::string> VectorNames() const;

    private:
        mutable std::mutex                          _lock;
        std::unordered_map<std::string, Substance>  _substances;  // normalized name
        std::unordered_map<std::string, VectorDef>  _vectors;     // normalized name
    };
}
