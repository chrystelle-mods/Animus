#include "UI.h"

#include <filesystem>  // SKSEMenuFramework.h's IsInstalled() uses std::filesystem
#include <string>

#include "Addiction.h"  // AddictionManager::CureAll (maintenance page)
#include "Blackout.h"
#include "Face.h"
#include "Settings.h"
#include "RadiantProstitution.h"
#include "SkoomaWhore.h"
#include "StressFear.h"
#include "Psyche/Inspector.h"
#include "SKSEMenuFramework.h"  // vendored: extern/SKSEMenuFramework (header-only, soft-links the DLL)

// This framework fork renames the ImGui namespace to ImGuiMCP (so it can't clash with other ImGui-using
// plugins). Alias it back so standard ImGui snippets read normally in this translation unit.
namespace ImGui = ImGuiMCP;

namespace
{
    std::vector<std::string> g_categoryNames;  // fixed after kDataLoaded

    // Only registered when Stress and Fear is installed.
    void __stdcall RenderStressFear()
    {
        auto& w       = Animus::Settings::Widgets();
        bool  changed = false;
        changed |= ImGui::Checkbox("Show the stress icon", &w.stress);
        changed |= ImGui::SliderFloat("Icon X", &w.x, 0.0f, 1280.0f, "%.0f");
        changed |= ImGui::SliderFloat("Icon Y", &w.y, 0.0f, 720.0f, "%.0f");
        ImGui::TextDisabled("Position of the icon's left edge on the 1280x720 HUD base. Adjustments show live.");
        if (changed) {
            Animus::Settings::Save();
        }
    }

    void __stdcall RenderSubstances()
    {
        ImGui::SeparatorText("Categories");
        if (g_categoryNames.empty()) {
            ImGui::TextDisabled("No categories are configured.");
        }
        bool changed = false;
        for (const auto& name : g_categoryNames) {
            bool on = Animus::Settings::IsCategoryEnabled(name);
            if (ImGui::Checkbox(name.c_str(), &on)) {
                Animus::Settings::SetCategoryEnabled(name, on);
                changed = true;
            }
        }
        ImGui::TextDisabled("Switching a category off cures it and ignores further uses.");

        ImGui::SeparatorText("Blackouts");
        changed |= ImGui::SliderInt("Blackout Chance", Animus::Settings::BlackoutChancePtr(), 0, 100, "%d%%");
        ImGui::TextWrapped("Chance of losing consciousness after each consumption once a blackout threshold "
                           "is reached.");

        if (Animus::Face::Available()) {
            auto& faces = Animus::Settings::Faces();
            ImGui::SeparatorText("Facial Expressions");
            changed |= ImGui::Checkbox("Drunk", &faces.drunk);
            changed |= ImGui::Checkbox("High", &faces.high);
            changed |= ImGui::Checkbox("Stoned", &faces.stoned);
            changed |= ImGui::Checkbox("Wired", &faces.wired);
        }

        if (changed) {
            Animus::Settings::Save();
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([] { Animus::AddictionManager::GetSingleton()->CureDisabledCategories(); });
            }
        }
    }

    // Runs on the framework's ImGui render thread. Edits the per-scenario chances in place (in the
    // BlackoutManager); the selector reads them on the main thread when a blackout fires. Only benign
    // float races (same model as OSafeThread's settings page) — the map's structure is fixed after load.
    void __stdcall RenderBlackoutScenarios()
    {
        auto*       mgr  = Animus::BlackoutManager::GetSingleton();
        const auto& outs = mgr->Outcomes();

        ImGui::TextWrapped(
            "When you black out, one outcome is picked at random. Each slider is that scenario's chance. Whatever is "
            "left of 100%% goes to the default (fade to black, wake about 6 hours later). If the chances add up to "
            "more than 100, they are scaled down to fit.");
        ImGui::Separator();
        ImGui::Spacing();

        if (outs.empty()) {
            ImGui::TextDisabled("No blackout scenarios are installed.");
            ImGui::TextWrapped("Every blackout uses the built-in default (fade + ~6h). Install a blackout "
                               "scenario mod to add outcomes here.");
            return;
        }

        // Total of the current chances → the normalization denominator + the default remainder.
        float total = 0.0f;
        for (const auto& o : outs) {
            total += mgr->GetChance(o.name);
        }
        const float denom      = (total <= 100.0f) ? 100.0f : total;
        const float defaultPct = (total <= 100.0f) ? (100.0f - total) : 0.0f;

        int i = 0;
        for (const auto& o : outs) {
            const std::string label = o.name + "##af_bo_" + std::to_string(i++);
            ImGui::SliderFloat(label.c_str(), mgr->ChancePtr(o.name), 0.0f, 100.0f, "%.0f");

            const float chance = mgr->GetChance(o.name);
            const float eff    = (denom > 0.0f) ? (chance / denom * 100.0f) : 0.0f;
            ImGui::SameLine();
            ImGui::TextDisabled(" -> %.0f%%", eff);

            if (!o.description.empty()) {
                ImGui::TextWrapped("%s", o.description.c_str());
            }
            ImGui::Spacing();
        }

        ImGui::Separator();
        ImGui::Text("Default (fade + ~6h): %.0f%%", defaultPct);
        ImGui::Spacing();
        ImGui::TextDisabled("Changes are saved with your game.");
    }

    // Debug / panic cleanup. Runs on the framework's ImGui render thread, so the actual game-state
    // change is queued onto the MAIN thread via the SKSE task interface.
    void __stdcall RenderDebug()
    {
        if (ImGui::Button("Remove all Animus effects")) {
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([] { Animus::AddictionManager::GetSingleton()->CureAll(); });
            }
        }
        ImGui::Spacing();
        ImGui::TextDisabled("Cures every category and strips all Animus-applied spells/effects from you");
    }
}

void Animus::UI::Register()
{
    if (!SKSEMenuFramework::IsInstalled()) {
        logger::info("UI: SKSE Menu Framework not installed — Animus pages not registered.");
        return;
    }
    g_categoryNames = Animus::AddictionManager::GetSingleton()->ActiveCategoryNames();
    SKSEMenuFramework::SetSection("Animus");
    SKSEMenuFramework::AddSectionItem("Attitudes", Animus::Psyche::Inspector::RenderAttitudes);
    SKSEMenuFramework::AddSectionItem("Sexuality", Animus::Psyche::Inspector::RenderSexuality);
    SKSEMenuFramework::AddSectionItem("Substances", RenderSubstances);
    SKSEMenuFramework::AddSectionItem("Blackout Scenarios", RenderBlackoutScenarios);
    SKSEMenuFramework::AddSectionItem("World Events", Animus::Psyche::Inspector::RenderWorldEvents);
    SKSEMenuFramework::AddSectionItem("Inspect", Animus::Psyche::Inspector::RenderInspect);
    SKSEMenuFramework::AddSectionItem("Debug", RenderDebug);
    if (Animus::RadiantProstitution::IsPatched()) {
        SKSEMenuFramework::AddSectionItem("Radiant Prostitution", Animus::RadiantProstitution::RenderTab);
    }
    if (Animus::SkoomaWhore::IsPatched()) {
        SKSEMenuFramework::AddSectionItem("Skooma Whore", Animus::SkoomaWhore::RenderTab);
    }
    if (Animus::StressFear::Installed()) {
        SKSEMenuFramework::AddSectionItem("Stress & Fear", RenderStressFear);
    }
    if (GetModuleHandleA("SkyrimNet")) {
        SKSEMenuFramework::AddSectionItem("SkyrimNet", Animus::Psyche::Inspector::RenderSkyrimNet);
    }
    logger::info("UI: registered the Animus menu pages (SKSE Menu Framework).");
}
