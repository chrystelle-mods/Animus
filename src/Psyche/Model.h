#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Animus::Psyche
{
    // HEXACO facets plus the interstitial Altruism facet (DESIGN §2.1). Internal scale −1…+1, 0 = average.
    enum class Facet : std::uint8_t
    {
        Sincerity, Fairness, GreedAvoidance, Modesty,
        Fearfulness, Anxiety, Dependence, Sentimentality,
        SocialSelfEsteem, SocialBoldness, Sociability, Liveliness,
        Forgivingness, Gentleness, Flexibility, Patience,
        Organization, Diligence, Perfectionism, Prudence,
        AestheticAppreciation, Inquisitiveness, Creativity, Unconventionality,
        Altruism,
        kCount
    };
    inline constexpr std::size_t kFacetCount = static_cast<std::size_t>(Facet::kCount);
    using Facets = std::array<float, kFacetCount>;

    inline constexpr std::array<std::string_view, kFacetCount> kFacetNames{
        "Sincerity", "Fairness", "GreedAvoidance", "Modesty",
        "Fearfulness", "Anxiety", "Dependence", "Sentimentality",
        "SocialSelfEsteem", "SocialBoldness", "Sociability", "Liveliness",
        "Forgivingness", "Gentleness", "Flexibility", "Patience",
        "Organization", "Diligence", "Perfectionism", "Prudence",
        "AestheticAppreciation", "Inquisitiveness", "Creativity", "Unconventionality",
        "Altruism"
    };

    // Factors: H, E, X, A, C, O = mean of their four facets (Altruism belongs to none).
    inline constexpr std::array<std::string_view, 6> kFactorNames{ "H", "E", "X", "A", "C", "O" };

    enum class MoodDim : std::uint8_t { Pleasure, Activation, Dominance, kCount };
    inline constexpr std::array<std::string_view, 3> kMoodNames{ "pleasure", "activation", "dominance" };

    struct Mood
    {
        float pleasure   = 0.0f;
        float activation = 0.0f;
        float dominance  = 0.0f;
        float  Get(MoodDim d) const { return d == MoodDim::Pleasure ? pleasure : d == MoodDim::Activation ? activation : dominance; }
        float& Ref(MoodDim d) { return d == MoodDim::Pleasure ? pleasure : d == MoodDim::Activation ? activation : dominance; }
    };

    enum class IdKind : std::uint8_t { Addiction, Trauma, Grief, Grudge, Bond, kCount };
    inline constexpr std::array<std::string_view, 5> kIdKindNames{ "addiction", "trauma", "grief", "grudge", "bond" };

    enum class Visibility : std::uint8_t { Private, Close, Public };
    inline constexpr std::array<std::string_view, 3> kVisibilityNames{ "private", "close", "public" };

    // Sexuality traits (DESIGN §2.6). 0…1 internally; the API shows 0–100.
    struct Sexuality
    {
        float attractMen        = 0.0f;
        float attractWomen      = 0.0f;
        float romanticMen       = 0.0f;
        float romanticWomen     = 0.0f;
        float libido            = 0.5f;
        bool  monogamous        = true;
        bool  dominant          = false;
        bool  submissive        = false;
        bool  exhibitionist     = false;
        bool  voyeur            = false;
    };

    // Lowercase, drop spaces/underscores/dashes: "Social Boldness" == "social_boldness" == "SocialBoldness".
    std::string Normalize(std::string_view a_name);

    std::optional<Facet>      ParseFacet(std::string_view a_name);
    std::optional<std::size_t> ParseFactor(std::string_view a_name);  // index into kFactorNames
    std::optional<MoodDim>    ParseMood(std::string_view a_name);
    std::optional<IdKind>     ParseIdKind(std::string_view a_name);
    std::optional<Visibility> ParseVisibility(std::string_view a_name);

    inline float ToPublic(float a_internal) { return 50.0f + 50.0f * a_internal; }
    inline float FromPublic(float a_public) { return (a_public - 50.0f) / 50.0f; }
    inline float Clamp1(float v) { return v < -1.0f ? -1.0f : v > 1.0f ? 1.0f : v; }
    inline float Clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

    float FactorOf(const Facets& a_facets, std::size_t a_factor);

    // Game time in hours (Calendar), the clock every decay in Psyche uses.
    float NowHours();

    // Stable pseudo-random in [−1, 1] from a key and a salt (seeded variation, stable across saves).
    float Hash01(std::uint32_t a_key, std::uint32_t a_salt);
    inline float HashSigned(std::uint32_t a_key, std::uint32_t a_salt) { return Hash01(a_key, a_salt) * 2.0f - 1.0f; }
}
