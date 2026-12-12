#include "Psyche/Inspector.h"

#include <filesystem>  // SKSEMenuFramework.h's IsInstalled() uses std::filesystem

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
        struct VectorRow
        {
            std::string name;
            float       current = 50.0f, baseline = 50.0f;
            std::string breakdown;
        };

        struct Snapshot
        {
            bool        valid = false;
            RE::FormID  actor = 0;
            std::string name, source, sexuality;
            Facets      base{}, eff{};
            Mood        mood{}, resting{};
            std::vector<std::string> shifts, acute, id, world;
            float       stress = 0.0f, arousal = 0.0f, lastSleepAgo = -1.0f;
            std::vector<VectorRow> vectors;
            std::string stateText, pullsText;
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
            for (const auto& e : eng->IdEntries(a)) {
                auto* t = e.target ? RE::TESForm::LookupByID(e.target) : nullptr;
                const float spike = e.triggerSize * std::exp(-0.693f * (now - e.lastTriggered) / 2.0f);
                s.id.push_back(std::format("{} -> {}: strength {:.0f}, {}, {}{}", kIdKindNames[static_cast<std::size_t>(e.kind)],
                                           t ? t->GetName() : e.substance, e.strength * 100,
                                           kVisibilityNames[static_cast<std::size_t>(e.visibility)],
                                           spike > 0.2f ? "triggered" : "dormant", e.seeded ? " (backstory)" : ""));
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            for (const auto& v : Definitions::GetSingleton()->VectorNames()) {
                VectorRow row;
                row.name = v;
                std::vector<std::pair<std::string, float>> parts;
                const auto* def    = Definitions::GetSingleton()->FindVector(v);
                RE::Actor*  target = def && def->target && player != a ? player : nullptr;
                row.current  = eng->Vector(a, v, target, false, &parts);
                row.baseline = eng->Vector(a, v, target, true);
                for (std::size_t i = 0; i < parts.size() && i < 5; ++i) {
                    row.breakdown += (i ? ", " : "") + std::format("{} {:+.2f}", parts[i].first, parts[i].second);
                }
                s.vectors.push_back(std::move(row));
            }
            s.stateText = SkyrimNet::StateText(a);
            s.pullsText = SkyrimNet::PullsText(a);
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
            for (auto& v : s.vectors) out += std::format("vector {} {:.0f} (baseline {:.0f}): {}\n", v.name, v.current, v.baseline, v.breakdown);
            out += s.stateText + s.pullsText;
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

        void __stdcall RenderInspect()
        {
            RequestBuild();
            Snapshot s;
            {
                std::scoped_lock lk(g_lock);
                s = g_snap;
            }
            if (!s.valid) {
                ImGui::TextWrapped("Look at an NPC (crosshair) to inspect them, or pin one.");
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
                ImGui::Text("Stress %.0f, arousal %.0f", s.stress * 100, s.arousal * 100);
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
            if (ImGui::CollapsingHeader("Vectors (targeted ones toward the player)")) {
                for (auto& v : s.vectors) {
                    ImGui::Text("%s: %.0f (baseline %.0f)", v.name.c_str(), v.current, v.baseline);
                    if (!v.breakdown.empty()) ImGui::TextWrapped("    %s", v.breakdown.c_str());
                }
            }
            if (ImGui::CollapsingHeader("SkyrimNet")) {
                ImGui::TextWrapped("%s", s.stateText.empty() ? "(nothing added)" : s.stateText.c_str());
                ImGui::Separator();
                ImGui::TextWrapped("%s", s.pullsText.empty() ? "(no pulls)" : s.pullsText.c_str());
            }
        }

        void __stdcall RenderWorldEvents()
        {
            RequestBuild();
            Snapshot s;
            {
                std::scoped_lock lk(g_lock);
                s = g_snap;
            }
            if (s.world.empty()) ImGui::TextDisabled("No world events in the log.");
            for (auto& x : s.world) ImGui::BulletText("%s", x.c_str());
        }

        void __stdcall RenderPeople()
        {
            auto& cfg     = Settings::Psyche();
            bool  changed = false;
            static const char* kLevels[] = { "Low", "Normal", "High" };
            static const char* kNudges[] = { "Off", "Rare", "Normal", "Often" };
            ImGui::SeparatorText("World");
            changed |= ImGui::SliderInt("Same-sex attraction", &cfg.sameSexPercent, 0, 100, "%d%%");
            changed |= ImGui::SliderInt("Bisexual", &cfg.bisexualPercent, 0, 100, "%d%%");
            changed |= ImGui::SliderFloat("World libido", &cfg.worldLibido, -50.0f, 50.0f, "%.0f");
            changed |= ImGui::Combo("Faithfulness", &cfg.faithfulness, kLevels, 3);
            changed |= ImGui::Checkbox("Use SoS / TNG gender", &cfg.useBodyGender);
            ImGui::TextDisabled("Take each character's gender from Schlongs of Skyrim or TNG when installed.");
            changed |= ImGui::Checkbox("World events", &cfg.worldEvents);
            changed |= ImGui::Combo("World event strength", &cfg.worldEventStrength, kLevels, 3);
            ImGui::SeparatorText("Player");
            changed |= ImGui::Checkbox("Romance and approaches", &cfg.romance);
            changed |= ImGui::Checkbox("Men can approach you", &cfg.approachMen);
            changed |= ImGui::Checkbox("Women can approach you", &cfg.approachWomen);
            changed |= ImGui::Checkbox("Potential spouses are interested regardless of attraction", &cfg.spousesInterested);
            changed |= ImGui::Checkbox("NPCs react to your state", &cfg.reactToPlayerState);
            changed |= ImGui::Checkbox("Craving messages", &cfg.cravingMessages);
            ImGui::SeparatorText("SkyrimNet");
            changed |= ImGui::Checkbox("Pulls in decision prompts", &cfg.snPulls);
            changed |= ImGui::Checkbox("Save lasting feelings as memories", &cfg.snMemories);
            changed |= ImGui::Combo("Nudges", &cfg.snNudges, kNudges, 4);
            if (changed) {
                Settings::Save();
                PersonalityStore::GetSingleton()->Invalidate();
            }
        }
    }

    void Register()
    {
        SKSEMenuFramework::SetSection("Animus");
        SKSEMenuFramework::AddSectionItem("People", RenderPeople);
        SKSEMenuFramework::AddSectionItem("Inspect", RenderInspect);
        SKSEMenuFramework::AddSectionItem("World Events", RenderWorldEvents);
    }
}
