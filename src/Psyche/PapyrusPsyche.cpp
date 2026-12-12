#include "Papyrus.h"

#include "Psyche/Engine.h"
#include "Psyche/Scenes.h"
#include "Psyche/Personality.h"
#include "Psyche/Runtime.h"

#include <algorithm>

namespace
{
    using namespace Animus::Psyche;
    using Fixed = RE::BSFixedString;
    using Tag   = RE::StaticFunctionTag;

    Engine* E() { return Engine::GetSingleton(); }

    // --- reads (0–100 everywhere; 50 = average / neutral) ---
    float GetFacet(Tag*, RE::Actor* a, Fixed facet, bool baseline)
    {
        auto f = ParseFacet(facet.c_str());
        if (!a || !f) return 50.0f;
        return ToPublic(E()->EffectiveFacets(a, baseline)[static_cast<std::size_t>(*f)]);
    }
    float GetFactor(Tag*, RE::Actor* a, Fixed factor, bool baseline)
    {
        auto i = ParseFactor(factor.c_str());
        if (!a || !i) return 50.0f;
        return ToPublic(FactorOf(E()->EffectiveFacets(a, baseline), *i));
    }
    float GetMood(Tag*, RE::Actor* a, Fixed dim)
    {
        auto d = ParseMood(dim.c_str());
        if (!a || !d) return 50.0f;
        return ToPublic(E()->GetMood(a).Get(*d));
    }
    float GetVector(Tag*, RE::Actor* a, Fixed vector, RE::Actor* target, bool baseline)
    {
        return a ? E()->Vector(a, vector.c_str(), target, baseline) : 50.0f;
    }
    float GetSexualityTrait(Tag*, RE::Actor* a, Fixed trait)
    {
        if (!a) return 0.0f;
        const auto p = PersonalityStore::GetSingleton()->Get(a);
        const auto t = Normalize(trait.c_str());
        if (t == "libido") return E()->Libido(a) * 100.0f;
        if (t == "attractionmen" || t == "men") return p.sex.attractMen * 100.0f;
        if (t == "attractionwomen" || t == "women") return p.sex.attractWomen * 100.0f;
        if (t == "romanticmen") return p.sex.romanticMen * 100.0f;
        if (t == "romanticwomen") return p.sex.romanticWomen * 100.0f;
        if (t == "monogamous") return p.sex.monogamous ? 100.0f : 0.0f;
        if (t == "dominant") return p.sex.dominant ? 100.0f : 0.0f;
        if (t == "submissive") return p.sex.submissive ? 100.0f : 0.0f;
        if (t == "exhibitionist") return E()->IsExhibitionist(a) ? 100.0f : 0.0f;
        if (t == "voyeur") return p.sex.voyeur ? 100.0f : 0.0f;
        return 0.0f;
    }
    float GetAttraction(Tag*, RE::Actor* a, RE::Actor* t) { return E()->Attraction(a, t) * 100.0f; }
    float GetInterest(Tag*, RE::Actor* a, RE::Actor* t) { return E()->Interest(a, t) * 100.0f; }
    float GetSubstanceLevel(Tag*, RE::Actor* a, Fixed sub) { return a ? E()->SubstanceLevel(a, sub.c_str()) * 100.0f : 0.0f; }
    bool  IsActorIntoxicated(Tag*, RE::Actor* a) { return a && E()->IsIntoxicated(a); }
    float GetStress(Tag*, RE::Actor* a) { return a ? E()->Stress(a) * 100.0f : 0.0f; }
    bool  IsTriggered(Tag*, RE::Actor* a) { return a && E()->IsTriggered(a); }

    bool HasIdEntry(Tag*, RE::Actor* a, Fixed kind, RE::TESForm* target)
    {
        auto k = ParseIdKind(kind.c_str());
        if (!a || !k) return false;
        for (const auto& e : E()->IdEntries(a)) {
            if (e.kind == *k && (!target || e.target == target->GetFormID())) return true;
        }
        return false;
    }
    std::int32_t GetIdEntryCount(Tag*, RE::Actor* a) { return a ? static_cast<std::int32_t>(E()->IdEntries(a).size()) : 0; }
    Fixed GetIdKind(Tag*, RE::Actor* a, std::int32_t i)
    {
        auto v = E()->IdEntries(a);
        return i >= 0 && i < static_cast<std::int32_t>(v.size()) ? Fixed(kIdKindNames[static_cast<std::size_t>(v[i].kind)]) : Fixed("");
    }
    RE::TESForm* GetIdTarget(Tag*, RE::Actor* a, std::int32_t i)
    {
        auto v = E()->IdEntries(a);
        return i >= 0 && i < static_cast<std::int32_t>(v.size()) ? RE::TESForm::LookupByID(v[i].target) : nullptr;
    }
    float GetIdStrength(Tag*, RE::Actor* a, std::int32_t i)
    {
        auto v = E()->IdEntries(a);
        return i >= 0 && i < static_cast<std::int32_t>(v.size()) ? v[i].strength * 100.0f : 0.0f;
    }

    // --- writes ---
    void NotifyActorUse(Tag*, RE::Actor* a, Fixed sub, float amount) { E()->NotifyUse(a, sub.c_str(), amount); }

    void ReportGameEvent(Tag*, Fixed type, RE::Actor* subject, RE::Actor* cause, RE::TESForm*, float strength)
    {
        if (!subject) return;
        const auto t = Normalize(type.c_str());
        const float s = std::clamp(strength, 0.0f, 3.0f);
        if (t == "attack") E()->NoteAttacked(subject, cause);
        else if (t == "insult" || t == "humiliation") E()->AddShift(subject, -0.2f * s, 0.3f * s, -0.3f * s);
        else if (t == "gift") E()->AddShift(subject, 0.3f * s, 0.0f, 0.1f * s);
        else if (t == "help" || t == "healed") E()->AddShift(subject, 0.2f * s, -0.1f * s, 0.1f * s);
        else if (t == "trade") E()->AddShift(subject, 0.1f * s, 0.0f, 0.0f);
        else if (t == "theft" || t == "robbed") E()->AddShift(subject, -0.2f * s, 0.2f * s, -0.2f * s);
        else if (t == "rescue") E()->NoteRescue(subject, cause);
        else if (t == "betrayal" && cause) E()->BondToGrudge(subject, cause->GetFormID(), "betrayed");
        else if (t == "scene" || t == "consensualscene") E()->AddShift(subject, 0.3f * s, -0.3f * s, 0.0f);
        else if (t == "victim" || t == "victimscene") E()->AddStress(subject, 0.7f * std::min(s, 1.0f), cause ? cause->GetFormID() : 0, "victim");
        else if (t == "pregnant" || t == "pregnancy") E()->AddShift(subject, 0.1f * s, 0.1f * s, 0.0f);
        else logger::warn("Psyche: ReportEvent: unknown type '{}'.", type.c_str());
    }

    void AddIdEntry(Tag*, RE::Actor* a, Fixed kind, RE::TESForm* target, float strength, Fixed visibility, Fixed memory)
    {
        auto k = ParseIdKind(kind.c_str());
        if (!a || !k) return;
        IdEntry e;
        e.kind       = *k;
        e.target     = target ? target->GetFormID() : 0;
        e.note       = memory.c_str();
        e.strength   = std::clamp(strength, 0.0f, 100.0f) / 100.0f;
        e.visibility = ParseVisibility(visibility.c_str()).value_or(Visibility::Private);
        E()->AddIdEntry(a, e);
    }
    void AddAddictionEntry(Tag*, RE::Actor* a, Fixed substance, float strength, Fixed visibility)
    {
        if (!a) return;
        IdEntry e;
        e.kind       = IdKind::Addiction;
        e.substance  = Normalize(substance.c_str());
        e.strength   = std::clamp(strength, 0.0f, 100.0f) / 100.0f;
        e.visibility = ParseVisibility(visibility.c_str()).value_or(Visibility::Private);
        E()->AddIdEntry(a, e);
    }
    void NudgeMood(Tag*, RE::Actor* a, float p, float act, float d)
    {
        E()->AddShift(a, std::clamp(p, -100.0f, 100.0f) / 100.0f, std::clamp(act, -100.0f, 100.0f) / 100.0f,
                      std::clamp(d, -100.0f, 100.0f) / 100.0f);
    }
    void AddStress(Tag*, RE::Actor* a, float amount, RE::TESForm* cue)
    {
        E()->AddStress(a, std::clamp(amount, 0.0f, 100.0f) / 100.0f, cue ? cue->GetFormID() : 0);
    }
    void TriggerCue(Tag*, RE::Actor* a, RE::TESForm* cue) { if (cue) E()->TriggerCue(a, cue->GetFormID(), 1.0f); }
    void WatchVector(Tag*, Fixed vector, float threshold) { Runtime::WatchVector(vector.c_str(), threshold); }

    // --- arousal (also used by the legacy interface scripts) ---
    float GetArousal(Tag*, RE::Actor* a) { return a ? E()->Arousal(a) * 100.0f : 0.0f; }
    void  AddArousal(Tag*, RE::Actor* a, float amount) { E()->AddArousal(a, amount / 100.0f); }
    void  SetArousal(Tag*, RE::Actor* a, float value) { E()->SetArousal(a, value / 100.0f); }
    void  RegisterClimax(Tag*, RE::Actor* a) { E()->RegisterClimax(a); }
    void  SetArousalLocked(Tag*, RE::Actor* a, bool on) { E()->SetArousalLocked(a, on); }
    bool  IsArousalLocked(Tag*, RE::Actor* a) { return E()->IsArousalLocked(a); }
    void  SetArousalGain(Tag*, RE::Actor* a, float g) { E()->SetArousalGain(a, g); }
    float GetArousalGain(Tag*, RE::Actor* a) { return E()->GetArousalGain(a); }
    void  SetLibido(Tag*, RE::Actor* a, float l) { E()->SetLibidoOverride(a, l / 100.0f); }
    float GetLibido(Tag*, RE::Actor* a) { return a ? E()->Libido(a) * 100.0f : 0.0f; }
    void  SetExhibitionist(Tag*, RE::Actor* a, bool on) { E()->SetExhibitionist(a, on); }
    bool  IsExhibitionist(Tag*, RE::Actor* a) { return E()->IsExhibitionist(a); }
    void  SetGenderPreference(Tag*, RE::Actor* a, std::int32_t p) { E()->SetGenderPreference(a, p); }
    std::int32_t GetGenderPreference(Tag*, RE::Actor* a) { return E()->GetGenderPreference(a); }
    void NotifyOffscreenSex(Tag*, std::vector<RE::Actor*> actors, RE::Actor* victim) { Animus::Psyche::Scenes::ReportOffscreen(std::move(actors), victim); }
    float GetHoursSinceClimax(Tag*, RE::Actor* a) { return E()->HoursSinceClimax(a); }
    float GetFrustration(Tag*, RE::Actor* a) { return E()->Frustration(a) * 100.0f; }
    void  SetArousalBlocked(Tag*, RE::Actor* a, bool on) { E()->SetArousalBlocked(a, on); }
    bool  IsArousalBlocked(Tag*, RE::Actor* a) { return E()->IsArousalBlocked(a); }
    void  SetArousalEffect(Tag*, RE::Actor* a, RE::BSFixedString id, float value, std::int32_t func, float param, float limit)
    {
        E()->SetArousalEffect(a, std::string(id.c_str()), value, func, param, limit);
    }
    void  ModArousalEffect(Tag*, RE::Actor* a, RE::BSFixedString id, float modifier, float limit) { E()->ModArousalEffect(a, std::string(id.c_str()), modifier, limit); }
    void  ClearArousalEffect(Tag*, RE::Actor* a, RE::BSFixedString id) { E()->ClearArousalEffect(a, std::string(id.c_str())); }
    float GetArousalEffect(Tag*, RE::Actor* a, RE::BSFixedString id) { return E()->ArousalEffectValue(a, std::string(id.c_str())); }
    void  ReportScene(Tag*, RE::BSFixedString source, std::int32_t thread, std::int32_t kind, std::vector<RE::Actor*> actors, std::vector<RE::Actor*> victims)
    {
        Animus::Psyche::Scenes::Report(source.c_str(), thread, static_cast<Animus::Psyche::Scenes::Kind>(std::clamp(kind, 0, 2)), actors, victims);
    }
    bool  IsInScene(Tag*, RE::Actor* a) { return Animus::Psyche::Scenes::IsInScene(a); }
    bool  IsSceneVictim(Tag*, RE::Actor* a) { return Animus::Psyche::Scenes::IsVictim(a); }
}

bool Animus::Papyrus::BindPsyche(RE::BSScript::IVirtualMachine* a_vm)
{
    constexpr auto C = "Animus";
    a_vm->RegisterFunction("GetFacet", C, GetFacet);
    a_vm->RegisterFunction("GetFactor", C, GetFactor);
    a_vm->RegisterFunction("GetMood", C, GetMood);
    a_vm->RegisterFunction("GetVector", C, GetVector);
    a_vm->RegisterFunction("GetSexualityTrait", C, GetSexualityTrait);
    a_vm->RegisterFunction("GetAttraction", C, GetAttraction);
    a_vm->RegisterFunction("GetInterest", C, GetInterest);
    a_vm->RegisterFunction("GetSubstanceLevel", C, GetSubstanceLevel);
    a_vm->RegisterFunction("IsActorIntoxicated", C, IsActorIntoxicated);
    a_vm->RegisterFunction("GetStress", C, GetStress);
    a_vm->RegisterFunction("IsTriggered", C, IsTriggered);
    a_vm->RegisterFunction("HasIdEntry", C, HasIdEntry);
    a_vm->RegisterFunction("GetIdEntryCount", C, GetIdEntryCount);
    a_vm->RegisterFunction("GetIdKind", C, GetIdKind);
    a_vm->RegisterFunction("GetIdTarget", C, GetIdTarget);
    a_vm->RegisterFunction("GetIdStrength", C, GetIdStrength);
    a_vm->RegisterFunction("NotifyActorUse", C, NotifyActorUse);
    a_vm->RegisterFunction("ReportEvent", C, ReportGameEvent);
    a_vm->RegisterFunction("AddIdEntry", C, AddIdEntry);
    a_vm->RegisterFunction("AddAddictionEntry", C, AddAddictionEntry);
    a_vm->RegisterFunction("NudgeMood", C, NudgeMood);
    a_vm->RegisterFunction("AddStress", C, AddStress);
    a_vm->RegisterFunction("TriggerCue", C, TriggerCue);
    a_vm->RegisterFunction("WatchVector", C, WatchVector);
    a_vm->RegisterFunction("GetArousal", C, GetArousal);
    a_vm->RegisterFunction("GetFrustration", C, GetFrustration);
    a_vm->RegisterFunction("AddArousal", C, AddArousal);
    a_vm->RegisterFunction("SetArousal", C, SetArousal);
    a_vm->RegisterFunction("RegisterClimax", C, RegisterClimax);
    a_vm->RegisterFunction("SetArousalLocked", C, SetArousalLocked);
    a_vm->RegisterFunction("IsArousalLocked", C, IsArousalLocked);
    a_vm->RegisterFunction("SetArousalBlocked", C, SetArousalBlocked);
    a_vm->RegisterFunction("IsArousalBlocked", C, IsArousalBlocked);
    a_vm->RegisterFunction("SetArousalEffect", C, SetArousalEffect);
    a_vm->RegisterFunction("ModArousalEffect", C, ModArousalEffect);
    a_vm->RegisterFunction("ClearArousalEffect", C, ClearArousalEffect);
    a_vm->RegisterFunction("GetArousalEffect", C, GetArousalEffect);
    a_vm->RegisterFunction("ReportScene", C, ReportScene);
    a_vm->RegisterFunction("IsInScene", C, IsInScene);
    a_vm->RegisterFunction("IsSceneVictim", C, IsSceneVictim);
    a_vm->RegisterFunction("SetArousalGain", C, SetArousalGain);
    a_vm->RegisterFunction("GetArousalGain", C, GetArousalGain);
    a_vm->RegisterFunction("SetLibido", C, SetLibido);
    a_vm->RegisterFunction("GetLibido", C, GetLibido);
    a_vm->RegisterFunction("SetExhibitionist", C, SetExhibitionist);
    a_vm->RegisterFunction("IsExhibitionist", C, IsExhibitionist);
    a_vm->RegisterFunction("SetGenderPreference", C, SetGenderPreference);
    a_vm->RegisterFunction("GetGenderPreference", C, GetGenderPreference);
    a_vm->RegisterFunction("NotifyOffscreenSex", C, NotifyOffscreenSex);
    a_vm->RegisterFunction("GetHoursSinceClimax", C, GetHoursSinceClimax);
    logger::info("Animus: registered the NPC (Psyche) API.");
    return true;
}
