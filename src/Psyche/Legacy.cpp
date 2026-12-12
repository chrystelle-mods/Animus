#include "Psyche/Legacy.h"

#include "Psyche/Engine.h"

namespace Animus::Psyche::Legacy
{
    namespace
    {
        using Tag = RE::StaticFunctionTag;

        constexpr std::uint32_t kRecord = 'LGCY';

        std::mutex               g_lock;
        std::set<RE::FormID>     g_clothing;  // armor another mod marked as counting as clothing
        std::vector<std::string> g_keywords;  // keyword names registered through OSL Aroused's API

        // Living actors in the player's cell.
        std::vector<RE::Actor*> CellActors(Tag*)
        {
            std::vector<RE::Actor*> out;
            auto*                   player = RE::PlayerCharacter::GetSingleton();
            auto*                   lists  = RE::ProcessLists::GetSingleton();
            const auto*             cell   = player ? player->GetParentCell() : nullptr;
            if (!player || !lists) return out;
            out.push_back(player);
            if (!cell) return out;
            for (auto* handles : { &lists->highActorHandles, &lists->middleHighActorHandles, &lists->middleLowActorHandles, &lists->lowActorHandles }) {
                for (auto& h : *handles) {
                    auto a = h.get();
                    if (a && !a->IsPlayerRef() && !a->IsDead() && !a->IsDisabled() && a->GetParentCell() == cell) out.push_back(a.get());
                }
            }
            return out;
        }

        std::vector<RE::TESForm*> WornArmor(Tag*, RE::Actor* a_actor)
        {
            std::vector<RE::TESForm*> out;
            if (!a_actor) return out;
            for (std::uint32_t slot = 0; slot < 32; ++slot) {
                auto* worn = a_actor->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << slot));
                if (worn && std::find(out.begin(), out.end(), worn) == out.end()) out.push_back(worn);
            }
            return out;
        }

        std::vector<float>        NoFloats(Tag*) { return {}; }
        std::vector<std::int32_t> NoInts(Tag*) { return {}; }

        bool HasGenderPreference(Tag*, RE::Actor* a_actor) { return Engine::GetSingleton()->HasGenderPreference(a_actor); }

        bool IsClothing(Tag*, RE::TESForm* a_armor)
        {
            std::scoped_lock lk(g_lock);
            return a_armor && g_clothing.contains(a_armor->GetFormID());
        }

        void SetClothing(Tag*, RE::TESForm* a_armor, bool a_on)
        {
            if (!a_armor) return;
            std::scoped_lock lk(g_lock);
            if (a_on) g_clothing.insert(a_armor->GetFormID());
            else g_clothing.erase(a_armor->GetFormID());
        }

        std::vector<RE::BSFixedString> GetKeywords(Tag*)
        {
            std::scoped_lock lk(g_lock);
            return { g_keywords.begin(), g_keywords.end() };
        }

        bool AddKeyword(Tag*, RE::BSFixedString a_name)
        {
            if (a_name.empty()) return false;
            std::scoped_lock lk(g_lock);
            for (const auto& k : g_keywords) {
                if (_stricmp(k.c_str(), a_name.c_str()) == 0) return false;
            }
            g_keywords.emplace_back(a_name.c_str());
            return true;
        }
    }

    bool Bind(RE::BSScript::IVirtualMachine* a_vm)
    {
        constexpr auto C = "AnimusLegacyArousal";
        a_vm->RegisterFunction("CellActors", C, CellActors);
        a_vm->RegisterFunction("WornArmor", C, WornArmor);
        a_vm->RegisterFunction("NoFloats", C, NoFloats);
        a_vm->RegisterFunction("NoInts", C, NoInts);
        a_vm->RegisterFunction("HasGenderPreference", C, HasGenderPreference);
        a_vm->RegisterFunction("IsClothing", C, IsClothing);
        a_vm->RegisterFunction("SetClothing", C, SetClothing);
        a_vm->RegisterFunction("GetKeywords", C, GetKeywords);
        a_vm->RegisterFunction("AddKeyword", C, AddKeyword);
        return true;
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        std::scoped_lock lk(g_lock);
        if (!a_intfc->OpenRecord(kRecord, 1)) return;
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(g_clothing.size()));
        for (const auto id : g_clothing) a_intfc->WriteRecordData(id);
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(g_keywords.size()));
        for (const auto& k : g_keywords) {
            const auto len = static_cast<std::uint32_t>(k.size());
            a_intfc->WriteRecordData(len);
            a_intfc->WriteRecordData(k.data(), len);
        }
    }

    bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version)
    {
        if (a_type != kRecord) return false;
        if (a_version != 1) return true;
        std::scoped_lock lk(g_lock);
        std::uint32_t    n = 0;
        a_intfc->ReadRecordData(n);
        for (std::uint32_t i = 0; i < n; ++i) {
            RE::FormID id = 0;
            if (!a_intfc->ReadRecordData(id)) return true;
            if (a_intfc->ResolveFormID(id, id)) g_clothing.insert(id);
        }
        a_intfc->ReadRecordData(n);
        for (std::uint32_t i = 0; i < n; ++i) {
            std::uint32_t len = 0;
            if (!a_intfc->ReadRecordData(len) || len == 0 || len > 1024) return true;
            std::string k(len, '\0');
            if (a_intfc->ReadRecordData(k.data(), len) != len) return true;
            g_keywords.push_back(std::move(k));
        }
        return true;
    }

    void Revert()
    {
        std::scoped_lock lk(g_lock);
        g_clothing.clear();
        g_keywords.clear();
    }
}
