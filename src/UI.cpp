#include "UI.h"

#include <filesystem>  // SKSEMenuFramework.h's IsInstalled() uses std::filesystem
#include <string>

#include "Addiction.h"  // AddictionManager::CureAll (maintenance page)
#include "Blackout.h"
#include "Face.h"
#include "Settings.h"
#include "Psyche/Inspector.h"
#include "SKSEMenuFramework.h"  // vendored: extern/SKSEMenuFramework (header-only, soft-links the DLL)

// This framework fork renames the ImGui namespace to ImGuiMCP (so it can't clash with other ImGui-using
// plugins). Alias it back so standard ImGui snippets read normally in this translation unit.
namespace ImGui = ImGuiMCP;

namespace
{
    std::vector<std::string> g_categoryNames;  // fixed after kDataLoaded

    void __stdcall RenderSettings()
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
            changed |= ImGui::Checkbox("Sexually frustrated", &faces.frustrated);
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
            "When the player blacks out, one outcome is chosen at random by weight. Set each scenario's "
            "chance below (0-100).");
        ImGui::Spacing();
        ImGui::BulletText("If the total is UNDER 100, the rest is the default.");
        ImGui::BulletText("If the total is OVER 100, the chances are scaled down to proportions "
                          "(e.g. two at 100 = 50%% each).");
        ImGui::BulletText("Default = fade to black, then wake ~6 game-hours later. No scenario needed.");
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

    // Maintenance / panic cleanup. Runs on the framework's ImGui render thread, so the actual game-state
    // change is queued onto the MAIN thread via the SKSE task interface.
    void __stdcall RenderMaintenance()
    {
        ImGui::TextWrapped("If a buggy or auto-consume consumable (from another mod) left you with a stuck "
                           "Animus effect, this clears it.");
        ImGui::Spacing();
        if (ImGui::Button("Remove all Animus effects")) {
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([] { Animus::AddictionManager::GetSingleton()->CureAll(); });
            }
        }
        ImGui::Spacing();
        ImGui::TextDisabled("Cures every category and strips all Animus-applied spells/effects off you.");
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
    SKSEMenuFramework::AddSectionItem("Settings", RenderSettings);
    SKSEMenuFramework::AddSectionItem("Blackout Scenarios", RenderBlackoutScenarios);
    SKSEMenuFramework::AddSectionItem("Maintenance", RenderMaintenance);
    Animus::Psyche::Inspector::Register();
    logger::info("UI: registered the Animus menu pages (SKSE Menu Framework).");
}
