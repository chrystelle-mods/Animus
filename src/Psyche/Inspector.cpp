#include "Psyche/Inspector.h"

#include <filesystem>  // SKSEMenuFramework.h's IsInstalled() uses std::filesystem

#include "Psyche/Attitudes.h"
#include "Psyche/Definitions.h"
#include "Psyche/Engine.h"
#include "Psyche/Personality.h"
#include "Psyche/World.h"
#include "Settings.h"
#include "SKSEMenuFramework.h"
#include "SkyrimNet/Bridge.h"

#include <atomic>
#include <mutex>

namespace ImGui = ImGuiMCP;

namespace Animus::Psyche::Inspector
{
    namespace
    {
        struct Snapshot
        {
            bool        valid = false;
            RE::FormID  actor = 0;
            std::string name, source, sexuality;
            Facets      base{}, eff{};
            Mood        mood{}, resting{};
            std::vector<std::string> shifts, acute, id, people, world;
            float       stress = 0.0f, arousal = 0.0f, restingArousal = 0.0f, lastSleepAgo = -1.0f;
            std::string stateText, attitudes;
        };

        std::mutex           g_lock;
        Snapshot             g_snap;
        RE::FormID           g_pinned = 0;
        std::atomic_bool     g_pending{ false };
        std::chrono::steady_clock::time_point g_last{};

        RE::Actor* PickTarget()
        {
            if (g_pinned) {
                if (auto* a = RE::TESForm::LookupByID<RE::Actor>(g_pinned)) return a;
            }
            if (auto* pick = RE::CrosshairPickData::GetSingleton()) {
                if (auto ref = pick->GetActiveTarget().get()) {
                    if (auto* a = ref->As<RE::Actor>()) return a;
                }
            }
            return nullptr;
        }

        std::string Signed(float v) { return std::format("{}{:.0f}", v >= 0 ? "+" : "", v); }

        void Build()
        {
            Snapshot s;
            auto*    a = PickTarget();
            if (!a) {
                std::scoped_lock lk(g_lock);
                g_snap = s;
                return;
            }
            auto*       eng = Engine::GetSingleton();
            const auto  p   = PersonalityStore::GetSingleton()->Get(a);
            const float now = NowHours();
            s.valid  = true;
            s.actor  = a->GetFormID();
            s.name   = a->GetName();
            s.source = a->IsPlayerRef() ? "player (no personality)" : p.source;
            s.sexuality = std::format("men {:.0f} / women {:.0f}, libido {:.0f}, {}{}{}{}{}", p.sex.attractMen * 100, p.sex.attractWomen * 100,
                                      eng->Libido(a) * 100, p.sex.monogamous ? "monogamous" : "open",
                                      p.sex.dominant ? ", dominant" : "", p.sex.submissive ? ", submissive" : "",
                                      eng->IsExhibitionist(a) ? ", exhibitionist" : "", p.sex.voyeur ? ", voyeur" : "");
            s.base    = p.facets;
            s.eff     = eng->EffectiveFacets(a);
            s.mood    = eng->GetMood(a);
            s.resting = eng->GetMood(a, true);
            {
                BackgroundMood background;
                const auto     b = eng->GetMood(a);
                const Mood     d{ s.mood.pleasure - b.pleasure, s.mood.activation - b.activation, s.mood.dominance - b.dominance };
                if (std::abs(d.pleasure) + std::abs(d.activation) + std::abs(d.dominance) > 0.01f) {
                    s.shifts.push_back(std::format("From conversation: P {} A {} D {}", Signed(d.pleasure * 100), Signed(d.activation * 100), Signed(d.dominance * 100)));
                }
            }
            for (const auto& sh : eng->ActiveShifts(a)) {
                s.shifts.push_back(std::format("{:.1f}h ago: P {} A {} D {}", now - sh.time, Signed(sh.p * 100), Signed(sh.a * 100), Signed(sh.d * 100)));
            }
            const float slept = eng->LastSleep(a);
            s.lastSleepAgo    = slept > -999.0f ? now - slept : -1.0f;
            for (const auto& name : Definitions::GetSingleton()->SubstanceNames()) {
                const float l = eng->SubstanceLevel(a, name);
                if (l > 0.005f) s.acute.push_back(std::format("{}: {:.0f}", name, l * 100));
            }
            s.stress  = eng->Stress(a);
            s.arousal = eng->Arousal(a);
            s.restingArousal = eng->RestingArousal(a);
            for (const auto& e : eng->IdEntries(a)) {
                auto* t = e.target ? RE::TESForm::LookupByID(e.target) : nullptr;
                const float spike = e.triggerSize * std::exp(-0.693f * (now - e.lastTriggered) / 2.0f);
                s.id.push_back(std::format("{} -> {}: strength {:.0f}, {}, {}{}", kIdKindNames[static_cast<std::size_t>(e.kind)],
                                           t ? t->GetName() : e.substance, e.strength * 100,
                                           kVisibilityNames[static_cast<std::size_t>(e.visibility)],
                                           spike > 0.2f ? "triggered" : "dormant", e.seeded ? " (backstory)" : ""));
            }
            for (const auto& v : eng->People(a)) {
                auto* t = RE::TESForm::LookupByID(v.person);
                auto* r3 = t ? t->As<RE::Actor>() : nullptr;
                const std::string who = v.person == 0x14 ? "You" : r3 ? r3->GetDisplayFullName() : t ? t->GetName() : "?";
                s.people.push_back(std::format("{}: {} ({})", who, Signed(v.value * 100), DispositionBand(v.value)));
                for (const auto& [r, w] : v.reasons) {
                    const std::string why   = !r.note.empty() ? r.note : !r.cause.empty() ? r.cause : r.seeded ? "backstory" : "no reason given";
                    const std::string was   = r.seeded ? "" : std::format(" (was {}, {:.0f} days ago)", Signed(r.weight * 100), (now - r.time) / 24.0f);
                    const std::string times = r.count > 1 ? std::format(" x{}", r.count) : "";
                    s.people.push_back(std::format("    {}{}: {}{}", Signed(w * 100), was, why, times));
                }
                if (v.rest != 0.0f) s.people.push_back(std::format("    {}: things they no longer recall", Signed(v.rest * 100)));
            }
            {
                BackgroundMood background;
                s.stateText = SkyrimNet::StateText(a) + SkyrimNet::DispositionText(a);
            }
            s.attitudes = Attitudes::Describe(a) + "\n" + Attitudes::Text(a);
            for (const auto& w : WorldLog::GetSingleton()->Recent(15)) {
                s.world.push_back(std::format("#{} {:.0f}h ago: {}", w.id, now - w.time, w.text));
            }
            std::scoped_lock lk(g_lock);
            g_snap = std::move(s);
        }

        void RequestBuild()
        {
            if (g_pending || std::chrono::steady_clock::now() - g_last < std::chrono::milliseconds(500)) return;
            g_pending = true;
            g_last    = std::chrono::steady_clock::now();
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([] { Build(); g_pending = false; });
            } else {
                g_pending = false;
            }
        }

        std::string AsText(const Snapshot& s)
        {
            std::string out = std::format("{} ({})\nsexuality: {}\n", s.name, s.source, s.sexuality);
            for (std::size_t i = 0; i < kFacetCount; ++i) {
                out += std::format("{}: {:.0f} -> {:.0f}\n", kFacetNames[i], ToPublic(s.base[i]), ToPublic(s.eff[i]));
            }
            out += std::format("mood P {:.0f} A {:.0f} D {:.0f} (rest {:.0f}/{:.0f}/{:.0f}), stress {:.0f}, arousal {:.0f}\n",
                               ToPublic(s.mood.pleasure), ToPublic(s.mood.activation), ToPublic(s.mood.dominance),
                               ToPublic(s.resting.pleasure), ToPublic(s.resting.activation), ToPublic(s.resting.dominance),
                               s.stress * 100, s.arousal * 100);
            for (auto& x : s.acute) out += "acute " + x + "\n";
            for (auto& x : s.id) out += "id " + x + "\n";
            for (auto& x : s.people) out += "disposition " + x + "\n";
            out += s.stateText + s.attitudes;
            return out;
        }

        void CopyToClipboard(const std::string& a_text)
        {
            if (!OpenClipboard(nullptr)) return;
            EmptyClipboard();
            if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, a_text.size() + 1)) {
                std::memcpy(GlobalLock(mem), a_text.c_str(), a_text.size() + 1);
                GlobalUnlock(mem);
                SetClipboardData(CF_TEXT, mem);
            }
            CloseClipboard();
        }

        void InspectPage()
        {
            RequestBuild();
            Snapshot s;
            {
                std::scoped_lock lk(g_lock);
                s = g_snap;
            }
            if (!s.valid) {
                ImGui::TextWrapped("Look at an NPC to inspect them");
                return;
            }
            ImGui::SeparatorText(s.name.c_str());
            ImGui::Text("Personality from: %s", s.source.c_str());
            ImGui::TextWrapped("Sexuality: %s", s.sexuality.c_str());
            bool pinned = g_pinned == s.actor;
            if (ImGui::Checkbox("Pin this NPC", &pinned)) g_pinned = pinned ? s.actor : 0;
            ImGui::SameLine();
            if (ImGui::Button("Save as override")) {
                const RE::FormID id = s.actor;
                if (auto* task = SKSE::GetTaskInterface()) {
                    task->AddTask([id] {
                        if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id)) PersonalityStore::GetSingleton()->SaveOverride(a);
                    });
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Copy snapshot")) CopyToClipboard(AsText(s));

            if (ImGui::CollapsingHeader("Facets (baseline -> effective)")) {
                for (std::size_t f = 0; f < 6; ++f) {
                    ImGui::Text("%s: %.0f -> %.0f", std::string(kFactorNames[f]).c_str(), ToPublic(FactorOf(s.base, f)), ToPublic(FactorOf(s.eff, f)));
                }
                for (std::size_t i = 0; i < kFacetCount; ++i) {
                    const float b = ToPublic(s.base[i]), e = ToPublic(s.eff[i]);
                    const std::string label = std::format("{}: {:.0f}{}", kFacetNames[i], b, std::abs(e - b) >= 1.0f ? std::format(" -> {:.0f}", e) : "");
                    ImGui::ProgressBar(e / 100.0f, ImGuiMCP::ImVec2(-FLT_MIN, 0), label.c_str());
                }
            }
            if (ImGui::CollapsingHeader("Mood")) {
                ImGui::Text("Pleasure %.0f (rest %.0f)", ToPublic(s.mood.pleasure), ToPublic(s.resting.pleasure));
                ImGui::Text("Activation %.0f (rest %.0f)", ToPublic(s.mood.activation), ToPublic(s.resting.activation));
                ImGui::Text("Dominance %.0f (rest %.0f)", ToPublic(s.mood.dominance), ToPublic(s.resting.dominance));
                ImGui::Text("Stress %.0f", s.stress * 100);
                ImGui::Text("Arousal %.0f (rest %.0f)", s.arousal * 100, s.restingArousal * 100);
                if (s.lastSleepAgo >= 0.0f) ImGui::Text("Last slept %.1f game hours ago", s.lastSleepAgo);
                for (auto& x : s.shifts) ImGui::BulletText("%s", x.c_str());
            }
            if (ImGui::CollapsingHeader("Acute")) {
                if (s.acute.empty()) ImGui::TextDisabled("Nothing active.");
                for (auto& x : s.acute) ImGui::BulletText("%s", x.c_str());
            }
            if (ImGui::CollapsingHeader("Id entries")) {
                if (s.id.empty()) ImGui::TextDisabled("None.");
                for (auto& x : s.id) ImGui::BulletText("%s", x.c_str());
            }
            if (ImGui::CollapsingHeader("Disposition")) {
                if (s.people.empty()) ImGui::TextDisabled("No feelings about anyone in particular.");
                for (auto& x : s.people) ImGui::TextWrapped("%s", x.c_str());
            }
            if (ImGui::CollapsingHeader("Attitudes")) {
                ImGui::TextWrapped("%s", s.attitudes.c_str());
            }
            if (ImGui::CollapsingHeader("SkyrimNet")) {
                ImGui::TextWrapped("%s", s.stateText.empty() ? "(nothing added)" : s.stateText.c_str());
            }
        }

        void WorldEventsPage()
        {
            RequestBuild();
            Snapshot s;
            {
                std::scoped_lock lk(g_lock);
                s = g_snap;
            }
            if (s.world.empty()) ImGui::TextDisabled("No world events yet");
            for (auto& x : s.world) ImGui::BulletText("%s", x.c_str());
        }

        void SexualityPage()
        {
            auto& cfg     = Settings::Psyche();
            bool  changed = false;
            changed |= ImGui::SliderInt("Same-sex only", &cfg.sameSexPercent, 0, 100, "%d%%");
            changed |= ImGui::SliderInt("Bisexual", &cfg.bisexualPercent, 0, 100, "%d%%");
            changed |= ImGui::Checkbox("Use SoS / TNG gender", &cfg.useBodyGender);
            ImGui::TextDisabled("Take each character's gender from Schlongs of Skyrim or TNG when installed.");
            if (changed) {
                Settings::Save();
                PersonalityStore::GetSingleton()->Invalidate();
            }
        }

        void SkyrimNetPage()
        {
            auto& cfg     = Settings::Psyche();
            bool  changed = false;
            static const char* kNudges[] = { "Off", "Rare", "Normal", "Often" };
            changed |= ImGui::Checkbox("Save lasting feelings as memories", &cfg.snMemories);
            changed |= ImGui::Checkbox("NPCs remember how they were treated in conversation", &cfg.snConversations);
            if (cfg.snConversations) ImGui::TextDisabled("Uses one short AI request per NPC after each conversation.");
            changed |= ImGui::Combo("Hints about cravings", &cfg.snNudges, kNudges, 4);
            changed |= ImGui::Checkbox("NPCs choose to drink, smoke or take something", &cfg.snSubstanceActions);
            if (cfg.snSubstanceActions) {
                changed |= ImGui::Checkbox("They can buy from a merchant nearby", &cfg.snBuying);
                changed |= ImGui::Checkbox("They can ask you for some (Magelight UI)", &cfg.snAskPlayer);
                changed |= ImGui::Checkbox("Purchases are on the house", &cfg.snOnTheHouse);
                changed |= ImGui::Checkbox("Keep their uses out of memories", &cfg.snShortLivedEvents);
            }
            if (SkyrimNet::CanPrompt()) {
                ImGui::SeparatorText("Dialogue Choices");
                changed |= ImGui::Checkbox("Choose your lines in the dialogue menu", &cfg.snChoices);
                if (cfg.snChoices) {
                    changed |= ImGui::Checkbox("Show \"Let's talk...\" on NPCs", &cfg.snChoicesTalk);
                    changed |= ImGui::SliderInt("Number of choices", &cfg.snChoicesCount, 2, 5);
                    changed |= ImGui::Checkbox("Include \"(Say something else)\" to type your own", &cfg.snChoicesTyping);
                }
            }
            if (changed) Settings::Save();
        }
    }

    namespace
    {
        bool Value(const char* a_label, Settings::AttitudeValue& a_v, const char* const* a_flavors = nullptr, int a_count = 0,
                   const char* a_valueLabel = "Intensity")
        {
            bool changed = ImGui::SliderFloat(std::format("{}##{}", a_valueLabel, a_label).c_str(), &a_v.value, -50.0f, 50.0f, "%.0f");
            if (a_flavors) changed |= ImGui::Combo(std::format("Flavor##{}", a_label).c_str(), &a_v.flavor, a_flavors, a_count);
            return changed;
        }

        bool Toward(const char* a_label, Settings::TowardYou& a_you, const Settings::AttitudeValue& a_general,
                    const char* const* a_flavors = nullptr, int a_count = 0)
        {
            static const char* kModes[] = { "Same as everyone", "Custom" };
            int  mode    = a_you.custom ? 1 : 0;
            bool changed = false;
            if (ImGui::Combo(std::format("Toward you##{}", a_label).c_str(), &mode, kModes, 2)) {
                if (mode == 1 && !a_you.custom) a_you.own = a_general;
                a_you.custom = mode == 1;
                changed      = true;
            }
            if (a_you.custom) {
                ImGui::Indent();
                changed |= Value(std::format("{}you", a_label).c_str(), a_you.own, a_flavors, a_count);
                ImGui::Unindent();
            }
            return changed;
        }

        void AttitudesPage()
        {
            auto& a       = Settings::Attitudes();
            bool  changed = false;
            static const char* kAmorous[]    = { "Subtle", "Romantic", "Playful", "Lewd" };
            static const char* kAmorousYou[] = { "Subtle", "Romantic", "Playful", "Lewd", "Desires dragon blood" };
            static const char* kLevels[]     = { "Low", "Normal", "High" };
            static int         preset        = -1;
            static int         pending       = 0;
            constexpr int      kPresetCount  = static_cast<int>(std::size(Attitudes::kPresets));

            if (preset < 0) {
                preset = 0;
                for (int i = 0; i < kPresetCount; ++i) {
                    if (Attitudes::MatchesPreset(i)) { preset = i; break; }
                }
            }
            int choice = preset;
            if (ImGui::Combo("Preset", &choice, Attitudes::kPresets, kPresetCount) && choice != preset) {
                if (Attitudes::MatchesPreset(preset)) {
                    preset = choice;
                    Attitudes::ApplyPreset(preset);
                    changed = true;
                } else {
                    pending = choice;
                    ImGui::OpenPopup("Replace your changes?");
                }
            }
            if (ImGui::BeginPopupModal("Replace your changes?")) {
                ImGui::Text("%s will overwrite the changes you made to the attitudes.", Attitudes::kPresets[pending]);
                if (ImGui::Button("Apply preset")) {
                    preset = pending;
                    Attitudes::ApplyPreset(preset);
                    changed = true;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            ImGui::SeparatorText("Desire");
            changed |= Value("amorous", a.amorous, kAmorous, 4);
            static const char* kModes[] = { "Same as everyone", "Custom", "Off" };
            int mode = a.amorousYouOff ? 2 : a.amorousYou.custom ? 1 : 0;
            if (ImGui::Combo("Toward you##amorous", &mode, kModes, 3)) {
                if (mode == 1 && !a.amorousYou.custom) a.amorousYou.own = a.amorous;
                a.amorousYou.custom = mode == 1;
                a.amorousYouOff     = mode == 2;
                changed             = true;
            }
            if (a.amorousYou.custom) {
                ImGui::Indent();
                changed |= Value("amorousyou", a.amorousYou.own, kAmorousYou, 5);
                if (a.amorousYou.own.flavor == 4) {
                    ImGui::TextDisabled("After The Way of the Voice, from those who could bear or father your child. Others are Lewd.");
                }
                ImGui::Unindent();
            }
            if (!a.amorousYouOff) {
                changed |= ImGui::Checkbox("Men can be amorous toward you", &a.menToYou);
                changed |= ImGui::Checkbox("Women can be amorous toward you", &a.womenToYou);
                changed |= ImGui::Checkbox("Potential spouses are amorous regardless of attraction", &a.spousesToYou);
            }

            ImGui::SeparatorText("Crudeness");
            changed |= Value("crude", a.crude);
            changed |= Toward("crude", a.crudeYou, a.crude);
            ImGui::SeparatorText("Prudishness");
            changed |= Value("prudish", a.prudish);
            changed |= Toward("prudish", a.prudishYou, a.prudish);
            ImGui::SeparatorText("Irritability");
            changed |= Value("irritable", a.irritable);
            changed |= Toward("irritable", a.irritableYou, a.irritable);
            ImGui::SeparatorText("Suspicion of Outsiders");
            changed |= Value("suspicious", a.suspicious);
            changed |= Toward("suspicious", a.suspiciousYou, a.suspicious);
            ImGui::SeparatorText("Judgement");
            changed |= Value("judgemental", a.judgemental);
            changed |= Toward("judgemental", a.judgementalYou, a.judgemental);
            ImGui::SeparatorText("Nosiness");
            changed |= Value("nosy", a.nosy);
            changed |= Toward("nosy", a.nosyYou, a.nosy);
            ImGui::SeparatorText("Faithfulness");
            changed |= ImGui::Combo("Level##faithful", &a.faithful, kLevels, 3);

            ImGui::SeparatorText("Toward the Dragonborn");
            ImGui::TextWrapped("Your fame and your vices decide which of these each NPC holds; the sliders set how strongly.");
            changed |= Value("reverent", a.reverent, nullptr, 0, "Reverence");
            changed |= Value("fearful", a.fearful, nullptr, 0, "Fear");
            changed |= Value("contemptuous", a.contemptuous, nullptr, 0, "Contempt");

            if (changed) {
                Settings::Save();
                PersonalityStore::GetSingleton()->Invalidate();
            }
        }
    }

    void __stdcall RenderAttitudes() { AttitudesPage(); }
    void __stdcall RenderSexuality() { SexualityPage(); }
    void __stdcall RenderSkyrimNet() { SkyrimNetPage(); }
    void __stdcall RenderInspect() { InspectPage(); }
    void __stdcall RenderWorldEvents() { WorldEventsPage(); }
}
