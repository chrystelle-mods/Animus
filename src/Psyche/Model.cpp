#include "Psyche/Model.h"

#include <algorithm>
#include <cctype>

namespace Animus::Psyche
{
    std::string Normalize(std::string_view a_name)
    {
        std::string out;
        out.reserve(a_name.size());
        for (const char c : a_name) {
            if (c == ' ' || c == '_' || c == '-') {
                continue;
            }
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
        return out;
    }

    namespace
    {
        template <std::size_t N>
        std::optional<std::size_t> Find(const std::array<std::string_view, N>& a_names, std::string_view a_name)
        {
            const auto key = Normalize(a_name);
            for (std::size_t i = 0; i < N; ++i) {
                if (Normalize(a_names[i]) == key) {
                    return i;
                }
            }
            return std::nullopt;
        }
    }

    std::optional<Facet> ParseFacet(std::string_view a_name)
    {
        if (auto i = Find(kFacetNames, a_name)) {
            return static_cast<Facet>(*i);
        }
        return std::nullopt;
    }

    std::optional<std::size_t> ParseFactor(std::string_view a_name)
    {
        static constexpr std::array<std::string_view, 6> kLong{ "HonestyHumility", "Emotionality", "Extraversion",
                                                               "Agreeableness", "Conscientiousness", "Openness" };
        if (auto i = Find(kFactorNames, a_name)) {
            return i;
        }
        return Find(kLong, a_name);
    }

    std::optional<MoodDim> ParseMood(std::string_view a_name)
    {
        if (auto i = Find(kMoodNames, a_name)) {
            return static_cast<MoodDim>(*i);
        }
        return std::nullopt;
    }

    std::optional<IdKind> ParseIdKind(std::string_view a_name)
    {
        if (auto i = Find(kIdKindNames, a_name)) {
            return static_cast<IdKind>(*i);
        }
        return std::nullopt;
    }

    std::optional<Visibility> ParseVisibility(std::string_view a_name)
    {
        if (auto i = Find(kVisibilityNames, a_name)) {
            return static_cast<Visibility>(*i);
        }
        if (Normalize(a_name) == "closerelations") {
            return Visibility::Close;
        }
        return std::nullopt;
    }

    float FactorOf(const Facets& a_facets, std::size_t a_factor)
    {
        if (a_factor >= 6) {
            return 0.0f;
        }
        const std::size_t base = a_factor * 4;
        return (a_facets[base] + a_facets[base + 1] + a_facets[base + 2] + a_facets[base + 3]) / 4.0f;
    }

    float NowHours()
    {
        auto* cal = RE::Calendar::GetSingleton();
        return cal ? cal->GetHoursPassed() : 0.0f;
    }

    float Hash01(std::uint32_t a_key, std::uint32_t a_salt)
    {
        std::uint32_t x = a_key * 0x9E3779B1u ^ (a_salt + 0x7F4A7C15u);
        x ^= x >> 16;
        x *= 0x85EBCA6Bu;
        x ^= x >> 13;
        x *= 0xC2B2AE35u;
        x ^= x >> 16;
        return static_cast<float>(x & 0xFFFFFF) / static_cast<float>(0xFFFFFF);
    }
}
