#include "StatusHud.h"

#include "OStimScene.h"
#include "Settings.h"
#include "StressFear.h"

#include <chrono>
#include <cmath>
#include <numbers>
#include <span>
#include <string>
#include <vector>

namespace
{
    constexpr const char* kContainer = "AnimusStatusHud";
    constexpr const char* kRootPath  = "_root.AnimusStatusHud";

    constexpr double kRadius     = 17.0;
    constexpr double kRingRadius = 15.0;
    constexpr double kRingWidth  = 3.0;
    constexpr int    kDiscColor  = 0x141414;
    constexpr int    kTrackColor = 0x4A4A4A;
    constexpr int    kGlyphColor = 0xE8E8E8;

    RE::GFxMovieView* HudMovie()
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) {
            return nullptr;
        }
        auto menu = ui->GetMenu(RE::HUDMenu::MENU_NAME);
        return (menu && menu->uiMovie) ? menu->uiMovie.get() : nullptr;
    }

    void Call(RE::GFxValue& a_mc, const char* a_method, std::initializer_list<RE::GFxValue> a_args)
    {
        a_mc.Invoke(a_method, nullptr, a_args.begin(), a_args.size());
    }

    void DrawCircle(RE::GFxValue& a_mc, double a_r)
    {
        const double c = a_r / std::cos(std::numbers::pi / 8.0);
        Call(a_mc, "moveTo", { a_r, 0.0 });
        for (int i = 1; i <= 8; ++i) {
            const double a  = i * std::numbers::pi / 4.0;
            const double ac = a - std::numbers::pi / 8.0;
            Call(a_mc, "curveTo", { c * std::cos(ac), c * std::sin(ac), a_r * std::cos(a), a_r * std::sin(a) });
        }
    }

    struct Pt
    {
        double x, y;
    };

    void DrawStressGlyph(RE::GFxValue& a_mc)
    {
        constexpr Pt loop0[] = { { -2.75, -11.02 }, { -2.97, -10.85 }, { -3.02, -10.43 }, { -2.55, -9.3 }, { -2.53, -8.59 }, { -2.26, -8.02 }, { -1.48, -7.52 }, { -0.2, -7.56 }, { 0.33, -7.88 }, { 0.45, -8.02 }, { 0.43, -8.59 }, { -0.01, -8.87 }, { 0.42, -9.3 }, { 0.52, -9.58 }, { 0.38, -10.29 }, { 0.04, -10.57 }, { -0.63, -10.78 }, { -1.34, -10.76 }, { -1.9, -10.52 }, { -2.33, -11.02 } };
        constexpr Pt loop1[] = { { -6.86, -10.09 }, { -7.05, -9.86 }, { -7.07, -9.44 }, { -6.71, -9.15 }, { -6.71, -9.01 }, { -7.32, -8.45 }, { -7.43, -7.88 }, { -7.34, -6.89 }, { -7.0, -6.54 }, { -6.58, -6.42 }, { -5.87, -6.43 }, { -5.16, -6.81 }, { -5.03, -5.9 }, { -4.31, -5.86 }, { -4.15, -6.18 }, { -4.08, -7.03 }, { -4.27, -8.02 }, { -5.27, -9.44 }, { -5.73, -9.86 }, { -6.15, -10.08 } };
        constexpr Pt loop2[] = { { -1.05, -9.77 }, { -1.05, -9.56 }, { -0.67, -9.72 } };
        constexpr Pt loop3[] = { { 6.45, -9.46 }, { 5.89, -9.23 }, { 5.32, -8.65 }, { 4.63, -8.3 }, { 4.33, -7.98 }, { 3.86, -6.89 }, { 3.85, -6.32 }, { 4.04, -6.06 }, { 4.47, -6.0 }, { 4.75, -6.12 }, { 4.89, -6.75 }, { 5.04, -6.86 }, { 5.46, -6.27 }, { 6.03, -6.0 }, { 6.74, -6.0 }, { 7.2, -6.32 }, { 7.52, -7.03 }, { 7.54, -7.6 }, { 7.49, -8.02 }, { 7.18, -8.45 }, { 7.66, -8.73 }, { 7.77, -9.15 }, { 7.44, -9.53 } };
        constexpr Pt loop4[] = { { -6.15, -8.08 }, { -6.43, -7.6 }, { -6.29, -7.4 }, { -5.79, -7.74 }, { -5.82, -8.02 } };
        constexpr Pt loop5[] = { { 6.03, -7.77 }, { 5.97, -7.31 }, { 6.31, -7.06 }, { 6.54, -7.31 }, { 6.51, -7.6 }, { 6.17, -7.82 } };
        constexpr Pt loop6[] = { { -0.49, -7.32 }, { -1.34, -7.22 }, { -2.75, -6.66 }, { -3.41, -6.18 }, { -4.31, -5.17 }, { -5.73, -4.68 }, { -7.0, -3.59 }, { -8.6, -1.51 }, { -9.46, 0.05 }, { -9.9, 1.89 }, { -9.83, 3.01 }, { -9.27, 4.11 }, { -8.13, 4.89 }, { -6.15, 5.62 }, { -4.84, 5.86 }, { -4.79, 6.0 }, { -5.34, 7.7 }, { -5.52, 9.25 }, { -5.3, 9.92 }, { -4.73, 10.44 }, { -2.04, 10.97 }, { -0.2, 11.02 }, { 2.63, 10.89 }, { 4.75, 10.44 }, { 5.19, 10.1 }, { 5.52, 9.4 }, { 5.35, 7.56 }, { 4.83, 6.0 }, { 8.01, 4.95 }, { 8.86, 4.48 }, { 9.43, 3.97 }, { 9.77, 3.31 }, { 9.9, 2.6 }, { 9.9, 1.47 }, { 9.75, 0.76 }, { 9.2, -0.52 }, { 8.33, -1.93 }, { 7.16, -3.44 }, { 6.17, -4.39 }, { 5.04, -4.98 }, { 4.33, -5.12 }, { 3.42, -6.18 }, { 2.2, -6.95 }, { 0.79, -7.32 } };
        constexpr Pt loop7[] = { { -0.34, -6.34 }, { -1.76, -5.97 }, { -3.01, -5.05 }, { -3.0, -4.91 }, { -2.33, -4.33 }, { -2.03, -3.49 }, { -2.04, -2.97 }, { -2.45, -2.07 }, { -3.87, -0.66 }, { -3.67, -0.09 }, { -2.47, 1.25 }, { -1.19, 1.85 }, { 0.08, 2.1 }, { 1.78, 1.68 }, { 2.49, 1.2 }, { 3.14, 0.62 }, { 3.95, -0.66 }, { 2.63, -1.93 }, { 2.28, -2.36 }, { 2.07, -2.92 }, { 2.14, -3.91 }, { 2.49, -4.48 }, { 3.08, -4.91 }, { 2.98, -5.05 }, { 2.32, -5.61 }, { 1.5, -6.05 }, { 0.5, -6.38 } };
        constexpr Pt loop8[] = { { -4.45, -4.07 }, { -5.44, -3.57 }, { -6.63, -2.36 }, { -8.21, -0.09 }, { -8.63, 0.76 }, { -8.94, 2.17 }, { -8.62, 3.17 }, { -7.71, 3.92 }, { -6.72, 4.36 }, { -3.54, 5.15 }, { -3.51, 5.71 }, { -4.24, 7.41 }, { -4.54, 8.97 }, { -4.34, 9.4 }, { -4.03, 9.6 }, { -1.05, 10.04 }, { 1.35, 10.04 }, { 3.34, 9.73 }, { 4.33, 9.41 }, { 4.55, 8.97 }, { 4.21, 7.41 }, { 3.6, 5.86 }, { 3.55, 5.15 }, { 3.76, 4.97 }, { 5.18, 4.81 }, { 6.74, 4.35 }, { 7.73, 3.92 }, { 8.53, 3.31 }, { 8.89, 2.6 }, { 8.79, 1.18 }, { 7.8, -0.8 }, { 6.52, -2.5 }, { 5.46, -3.56 }, { 4.75, -3.99 }, { 3.9, -4.09 }, { 3.17, -3.63 }, { 3.14, -3.06 }, { 4.61, -1.57 }, { 6.59, 0.14 }, { 7.2, 0.9 }, { 7.34, 1.33 }, { 7.31, 2.03 }, { 6.74, 2.75 }, { 6.31, 2.92 }, { 5.46, 2.94 }, { 3.76, 2.8 }, { 2.49, 2.51 }, { 1.35, 2.93 }, { -0.49, 3.07 }, { -1.34, 2.93 }, { -2.33, 2.52 }, { -4.73, 2.9 }, { -6.15, 2.92 }, { -6.86, 2.64 }, { -7.2, 2.32 }, { -7.29, 1.47 }, { -7.07, 0.76 }, { -6.75, 0.33 }, { -3.27, -2.78 }, { -3.0, -3.35 }, { -3.74, -4.08 } };
        constexpr Pt loop9[] = { { -4.73, 0.05 }, { -6.02, 1.18 }, { -6.29, 1.61 }, { -6.15, 1.8 }, { -5.73, 1.94 }, { -3.74, 1.7 }, { -3.68, 1.61 }, { -4.2, 1.04 } };
        constexpr Pt loop10[] = { { 4.75, 0.05 }, { 4.41, 0.76 }, { 3.66, 1.61 }, { 3.73, 1.75 }, { 5.18, 1.96 }, { 6.17, 1.83 }, { 6.36, 1.61 }, { 6.09, 1.18 } };
        const std::span<const Pt> loops[] = { std::span<const Pt>(loop0), std::span<const Pt>(loop1), std::span<const Pt>(loop2), std::span<const Pt>(loop3), std::span<const Pt>(loop4), std::span<const Pt>(loop5), std::span<const Pt>(loop6), std::span<const Pt>(loop7), std::span<const Pt>(loop8), std::span<const Pt>(loop9), std::span<const Pt>(loop10) };
        Call(a_mc, "beginFill", { static_cast<double>(kGlyphColor), 100.0 });
        for (const auto loop : loops) {
            Call(a_mc, "moveTo", { loop.front().x, loop.front().y });
            for (std::size_t i = 1; i < loop.size(); ++i) {
                Call(a_mc, "lineTo", { loop[i].x, loop[i].y });
            }
            Call(a_mc, "lineTo", { loop.front().x, loop.front().y });
        }
        Call(a_mc, "endFill", {});
    }

    bool SampleStress(float& a_frac)
    {
        const float total = Animus::StressFear::Current();
        if (total <= 0.0f) {
            return false;
        }
        a_frac = (std::min)(total, 100.0f) / 100.0f;
        return true;
    }

    int LerpColor(int a_from, int a_to, float a_t)
    {
        int out = 0;
        for (const int shift : { 16, 8, 0 }) {
            const int a = (a_from >> shift) & 0xFF;
            const int b = (a_to >> shift) & 0xFF;
            out |= static_cast<int>(std::lround(a + (b - a) * a_t)) << shift;
        }
        return out;
    }

    int StressRingColor(float a_frac)
    {
        constexpr int   kYellow = 0xF2D23C;
        constexpr int   kOrange = 0xF08C3C;
        constexpr int   kRed    = 0xE0382C;
        constexpr float kMid    = 0.45f;
        constexpr float kTop    = 0.85f;
        if (a_frac >= kTop) {
            return kRed;
        }
        if (a_frac <= kMid) {
            return LerpColor(kYellow, kOrange, (std::max)(a_frac, 0.0f) / kMid);
        }
        return LerpColor(kOrange, kRed, (a_frac - kMid) / (kTop - kMid));
    }

    struct IconDef
    {
        const char* name;
        void (*draw)(RE::GFxValue&);
        bool (*sample)(float&);
        int ringColor;
        int (*ringColorAt)(float) = nullptr;
    };

    constexpr IconDef kIcons[] = {
        { "stress", DrawStressGlyph, SampleStress, 0xF2D23C, StressRingColor },
    };
    constexpr std::size_t kIconCount = std::size(kIcons);

    struct IconState
    {
        float frac  = -1.0f;
        bool  shown = false;
    };
    IconState g_state[kIconCount];
    float     g_lastX = -1.0f;
    float     g_lastY = -1.0f;
    int       g_lastShown   = -1;
    double    g_lastAlpha   = -1.0;
    float     g_lastValue   = -2.0f;  // -2 = not sampled since load

    // Shown briefly whenever the stress level changes, then faded out (Stress and Fear doesn't decay, so every
    // change is a real event).
    using Clock = std::chrono::steady_clock;
    constexpr auto    kBrief = std::chrono::milliseconds(5000);
    constexpr auto    kFade  = std::chrono::milliseconds(1000);
    Clock::time_point g_showUntil{};
    Clock::time_point g_nextSample{};

    double CurrentAlpha(Clock::time_point a_now)
    {
        if (a_now < g_showUntil) {
            return 100.0;
        }
        if (a_now < g_showUntil + kFade) {
            return 100.0 * std::chrono::duration<double>(g_showUntil + kFade - a_now).count() /
                   std::chrono::duration<double>(kFade).count();
        }
        return 0.0;
    }

    constexpr std::string_view kHideMenus[] = {
        RE::DialogueMenu::MENU_NAME,  RE::BarterMenu::MENU_NAME,      RE::ContainerMenu::MENU_NAME,
        RE::GiftMenu::MENU_NAME,      RE::CraftingMenu::MENU_NAME,    RE::LockpickingMenu::MENU_NAME,
        RE::BookMenu::MENU_NAME,      RE::TrainingMenu::MENU_NAME,    RE::InventoryMenu::MENU_NAME,
        RE::MagicMenu::MENU_NAME,     RE::FavoritesMenu::MENU_NAME,   RE::TweenMenu::MENU_NAME,
        RE::MapMenu::MENU_NAME,       RE::JournalMenu::MENU_NAME,     RE::StatsMenu::MENU_NAME,
        RE::SleepWaitMenu::MENU_NAME, RE::RaceSexMenu::MENU_NAME,     RE::LevelUpMenu::MENU_NAME,
        RE::Console::MENU_NAME,       RE::LoadingMenu::MENU_NAME,     RE::MainMenu::MENU_NAME,
    };

    bool MenuBlocks()
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) {
            return false;
        }
        if (ui->GameIsPaused()) {
            return true;
        }
        for (const auto name : kHideMenus) {
            if (ui->IsMenuOpen(name)) {
                return true;
            }
        }
        return false;
    }

    void DrawArc(RE::GFxValue& a_mc, float a_frac, int a_color)
    {
        Call(a_mc, "clear", {});
        if (a_frac <= 0.0f) {
            return;
        }
        Call(a_mc, "lineStyle", { kRingWidth, static_cast<double>(a_color), 100.0, true, "normal", "none" });
        const int    steps = (std::max)(2, static_cast<int>(std::ceil(a_frac * 72.0f)));
        const double sweep = 2.0 * std::numbers::pi * a_frac;
        for (int i = 0; i <= steps; ++i) {
            const double a = -std::numbers::pi / 2.0 + sweep * i / steps;
            Call(a_mc, i == 0 ? "moveTo" : "lineTo", { kRingRadius * std::cos(a), kRingRadius * std::sin(a) });
        }
    }

    bool GetClip(RE::GFxMovieView* a_movie, const std::string& a_path, RE::GFxValue& a_out)
    {
        return a_movie->GetVariable(&a_out, a_path.c_str()) && a_out.IsDisplayObject();
    }

    bool Build(RE::GFxMovieView* a_movie)
    {
        RE::GFxValue root;
        if (!a_movie->GetVariable(&root, "_root") || !root.IsDisplayObject()) {
            return false;
        }
        RE::GFxValue depth;
        root.Invoke("getNextHighestDepth", &depth);
        RE::GFxValue container;
        if (!root.CreateEmptyMovieClip(&container, kContainer, depth.IsNumber() ? static_cast<std::int32_t>(depth.GetNumber()) : 9000)) {
            return false;
        }

        for (std::size_t i = 0; i < kIconCount; ++i) {
            RE::GFxValue icon;
            container.CreateEmptyMovieClip(&icon, kIcons[i].name, static_cast<std::int32_t>(i + 1));

            RE::GFxValue disc;
            icon.CreateEmptyMovieClip(&disc, "disc", 1);
            Call(disc, "beginFill", { static_cast<double>(kDiscColor), 85.0 });
            DrawCircle(disc, kRadius);
            Call(disc, "endFill", {});
            Call(disc, "lineStyle", { kRingWidth, static_cast<double>(kTrackColor), 100.0, true });
            DrawCircle(disc, kRingRadius);

            RE::GFxValue glyph;
            icon.CreateEmptyMovieClip(&glyph, "glyph", 2);
            kIcons[i].draw(glyph);

            RE::GFxValue arc;
            icon.CreateEmptyMovieClip(&arc, "arc", 3);

            icon.SetMember("_visible", false);
            g_state[i] = {};
        }
        g_lastX = -1.0f;
        g_lastY = -1.0f;
        g_lastShown     = -1;
        g_lastAlpha     = -1.0;
        logger::info("StatusHud: icon container built.");
        return true;
    }
}

namespace Animus::StatusHud
{
    void Tick()
    {
        auto* movie = HudMovie();
        if (!movie) {
            return;
        }

        RE::GFxValue container;
        if (!movie->GetVariable(&container, kRootPath) || !container.IsDisplayObject()) {
            if (!Build(movie) || !movie->GetVariable(&container, kRootPath)) {
                return;
            }
        }

        const auto& cfg = Settings::Widgets();
        const auto  now = Clock::now();
        if (now >= g_nextSample) {
            g_nextSample      = now + std::chrono::milliseconds(250);
            const float value = Animus::StressFear::Current();
            if (g_lastValue > -2.0f && value >= 0.0f && value != g_lastValue) {
                g_showUntil = now + kBrief;
            }
            g_lastValue = value;
        }

        const double alpha = cfg.stress ? CurrentAlpha(now) : 0.0;
        const int    shown = (alpha > 0.0 && !OStimScene::PlayerInScene() && !MenuBlocks()) ? 1 : 0;
        if (shown != g_lastShown) {
            container.SetMember("_visible", shown == 1);
            g_lastShown = shown;
        }
        if (!shown) {
            return;
        }
        if (std::fabs(alpha - g_lastAlpha) >= 1.0 || (alpha == 100.0 && g_lastAlpha != 100.0)) {
            container.SetMember("_alpha", alpha);
            g_lastAlpha = alpha;
        }
        if (cfg.x != g_lastX || cfg.y != g_lastY) {
            container.SetMember("_x", static_cast<double>(cfg.x));
            container.SetMember("_y", static_cast<double>(cfg.y));
            g_lastX = cfg.x;
            g_lastY = cfg.y;
        }

        for (std::size_t i = 0; i < kIconCount; ++i) {
            auto&             st   = g_state[i];
            float             frac = 0.0f;
            kIcons[i].sample(frac);
            const std::string path = std::string(kRootPath) + "." + kIcons[i].name;
            if (!st.shown) {
                RE::GFxValue icon;
                if (GetClip(movie, path, icon)) {
                    icon.SetMember("_visible", true);
                }
                st.shown = true;
            }
            const float pct = frac < 0.0f ? 0.0f : (frac > 1.0f ? 1.0f : frac);
            if (st.frac < 0.0f || std::fabs(pct - st.frac) > 0.002f) {
                RE::GFxValue arc;
                if (GetClip(movie, path + ".arc", arc)) {
                    DrawArc(arc, pct, kIcons[i].ringColorAt ? kIcons[i].ringColorAt(pct) : kIcons[i].ringColor);
                }
                st.frac = pct;
            }
        }
    }

    void Reset()
    {
        g_lastValue = -2.0f;
        g_showUntil = {};
    }
}
