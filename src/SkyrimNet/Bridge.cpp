#include "SkyrimNet/Bridge.h"

#include "Psyche/Attitudes.h"
#include "Psyche/Definitions.h"
#include "Psyche/Engine.h"
#include "Psyche/Personality.h"
#include "Psyche/Runtime.h"
#include "Settings.h"
#include "RadiantProstitution.h"
#include "SkoomaWhore.h"
#include "SkoomingSkyrim.h"
#include "SkyrimNet/PublicAPI.h"
#include "SkyrimNet/Actions.h"
#include "SkyrimNet/Conversations.h"
#include "SkyrimNet/Memories.h"
#include "SkyrimNet/Signs.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <set>
#include <thread>

namespace Animus::SkyrimNet
{
    using namespace Animus::Psyche;

    namespace
    {
        bool g_connected = false;

        std::string NameOf(RE::FormID a_id)
        {
            auto* form = RE::TESForm::LookupByID(a_id);
            if (!form) return "someone";
            std::string n = form->GetName();
            return n.empty() ? "someone" : n;
        }

        std::string Name(RE::Actor* a)
        {
            std::string n = a ? a->GetName() : "";
            return n.empty() ? "They" : n;
        }

        struct Phrase
        {
            Facet       facet;
            const char* down;
            const char* up;
        };
        constexpr std::array<Phrase, 14> kMoved{ {
            { Facet::Prudence, "careless", "unusually careful" },
            { Facet::SocialBoldness, "withdrawn", "bold" },
            { Facet::Patience, "short-tempered", "unusually patient" },
            { Facet::Anxiety, "at ease", "anxious" },
            { Facet::Fearfulness, "fearless", "jumpy" },
            { Facet::Liveliness, "sluggish and quiet", "lively and loud" },
            { Facet::Diligence, "unfocused", "driven" },
            { Facet::Gentleness, "rough", "gentle" },
            { Facet::Modesty, "boastful", "self-effacing" },
            { Facet::Sociability, "keeping to themselves", "chatty" },
            { Facet::SocialSelfEsteem, "unsure of themselves", "full of themselves" },
            { Facet::Forgivingness, "quick to take offence", "forgiving" },
            { Facet::Inquisitiveness, "incurious", "curious about everything" },
            { Facet::AestheticAppreciation, "dull to beauty", "struck by every little beauty" },
        } };

        const char* Band(float a_level, const char* a, const char* b, const char* c)
        {
            return a_level >= 0.7f ? c : a_level >= 0.4f ? b : a;
        }

        std::vector<std::string> IntoxicationPhrases(RE::Actor* a_actor)
        {
            auto*                    eng = Engine::GetSingleton();
            std::vector<std::string> out;
            for (const auto& name : Definitions::GetSingleton()->SubstanceNames()) {
                if (name == "combat" || name == "stress") continue;
                const float lvl = eng->SubstanceLevel(a_actor, name);
                if (lvl < 0.15f) continue;
                if (name == "alcohol") out.emplace_back(Band(lvl, "a little tipsy from alcohol", "drunk on alcohol", "very drunk on alcohol"));
                else if (name == "skooma") out.emplace_back(Band(lvl, "buzzing from skooma", "high on skooma", "flying on skooma"));
                else if (name == "cannabis") out.emplace_back(Band(lvl, "mellow", "high", "very high"));
                else if (name == "psilocybin") out.emplace_back(Band(lvl, "a little dreamy from mushrooms", "tripping on mushrooms", "deep in a mushroom trip"));
                else out.push_back(std::string(Band(lvl, "slightly affected by ", "under the influence of ", "heavily under the influence of ")) + name);
            }
            return out;
        }

        std::string IntoxicationText(RE::Actor* a_actor, bool a_visible)
        {
            std::string out;
            for (const auto& phrase : IntoxicationPhrases(a_actor)) {
                out += std::format("- {} is {}{}.\n", Name(a_actor), phrase, a_visible ? ", and it shows" : "");
            }
            return out;
        }

        std::string Feeling(float a_v, const std::string& a_whom)
        {
            return a_v <= -0.7f ? "hates " + a_whom + " and wants nothing to do with them"
                 : a_v <= -0.3f ? "dislikes " + a_whom + " and is unwilling to do them any favors"
                 : a_v <= -0.1f ? "is wary of " + a_whom
                 : a_v < 0.1f   ? "has mixed feelings about " + a_whom
                 : a_v < 0.3f   ? "likes " + a_whom
                 : a_v < 0.7f   ? "is fond of " + a_whom
                                : "is devoted to " + a_whom + " and would go out of their way to help them";
        }

        std::string Ago(float a_hours)
        {
            const int days = static_cast<int>(a_hours / 24.0f);
            if (days < 1) return "in the last day";
            if (days < 2) return "yesterday";
            if (days < 14) return std::format("{} days ago", days);
            if (days < 60) return std::format("{} weeks ago", days / 7);
            return std::format("{} months ago", days / 30);
        }

        // The player, then people nearby the NPC has a reason about, then the strongest feelings about anyone else.
        std::vector<PersonView> Relevant(RE::Actor* a_actor)
        {
            std::vector<PersonView> here, away;
            PersonView              you;
            you.person = 0x14;
            for (auto& v : Engine::GetSingleton()->People(a_actor)) {
                if (v.person == 0x14) you = std::move(v);
                else if (v.unseen < 0.25f && std::abs(v.value) >= 0.1f && here.size() < 3) here.push_back(std::move(v));
                else if (v.unseen >= 0.25f && std::abs(v.value) >= 0.6f && away.size() < 2) away.push_back(std::move(v));
            }
            if (you.reasons.empty()) you.value = Engine::GetSingleton()->Disposition(a_actor, RE::PlayerCharacter::GetSingleton());
            you.unseen = 0.0f;
            std::vector<PersonView> out;
            if (std::abs(you.value) >= 0.1f || !you.reasons.empty()) out.push_back(std::move(you));
            std::ranges::move(here, std::back_inserter(out));
            std::ranges::move(away, std::back_inserter(out));
            return out;
        }

        // Private: only in the character's own view.
        std::string ArousalText(RE::Actor* a_actor)
        {
            const float a = Engine::GetSingleton()->Arousal(a_actor);
            if (a < 0.6f) return {};
            return std::format("- {} {}.\n", Name(a_actor), a >= 0.9f    ? "can hardly think of anything but sex"
                                                           : a >= 0.75f ? "is aroused and finds it hard to hide"
                                                                        : "is a little distracted by desire");
        }

        std::string Join(const std::vector<std::string>& a_parts, std::string_view a_separator)
        {
            std::string out;
            for (const auto& p : a_parts) {
                if (!out.empty()) out += a_separator;
                out += p;
            }
            return out;
        }

        std::unordered_map<RE::FormID, std::string> g_busy;  // NPCs Animus marked busy, main thread only
    }

    bool IsConnected() { return g_connected; }
    bool CanPrompt() { return g_connected && PublicSendCustomPromptToLLM; }

    std::string StateText(RE::Actor* a_actor)
    {
        if (!a_actor || a_actor->IsPlayerRef()) return {};
        auto*       eng  = Engine::GetSingleton();
        const auto  p    = PersonalityStore::GetSingleton()->Get(a_actor);
        const auto  eff  = eng->EffectiveFacets(a_actor);
        const auto  mood = eng->GetMood(a_actor);
        const float now  = NowHours();
        const auto  who  = Name(a_actor);
        std::string out;

        out += IntoxicationText(a_actor, false);

        std::vector<std::string> moved;
        for (const auto& ph : kMoved) {
            const auto  i = static_cast<std::size_t>(ph.facet);
            const float d = eff[i] - p.facets[i];
            if (std::abs(d) >= 0.25f) moved.emplace_back(d < 0 ? ph.down : ph.up);
        }
        if (!moved.empty()) {
            std::string list;
            for (std::size_t i = 0; i < moved.size() && i < 4; ++i) {
                list += (i ? (i + 1 == std::min<std::size_t>(moved.size(), 4) ? " and " : ", ") : "") + moved[i];
            }
            out += std::format("- Right now {} is {}.\n", who, list);
        }

        if (mood.pleasure <= -0.4f) out += std::format("- {} is miserable.\n", who);
        else if (mood.pleasure <= -0.15f) out += std::format("- {} is in low spirits.\n", who);
        else if (mood.pleasure >= 0.4f) out += std::format("- {} is in high spirits.\n", who);
        if (mood.activation >= 0.45f) out += std::format("- {} is tense and on edge.\n", who);
        else if (mood.activation <= -0.45f) out += std::format("- {} is calm, almost drowsy.\n", who);
        if (mood.dominance <= -0.4f) out += std::format("- {} feels helpless.\n", who);
        else if (mood.dominance >= 0.45f) out += std::format("- {} feels fully in control.\n", who);

        const float stress = eng->Stress(a_actor);
        if (stress >= 0.3f) out += std::format("- {} is still shaken by what happened.\n", who);
        out += ArousalText(a_actor);

        for (const auto& e : eng->IdEntries(a_actor)) {
            const float spike = e.triggerSize * std::exp(-0.693f * (now - e.lastTriggered) / 2.0f);
            const std::string target = e.target ? NameOf(e.target) : e.substance;
            switch (e.kind) {
            case IdKind::Trauma:
                if (spike > 0.2f) {
                    const bool bold = p.facets[static_cast<std::size_t>(Facet::SocialBoldness)] > p.facets[static_cast<std::size_t>(Facet::Fearfulness)];
                    out += std::format("- Something about {} makes {}'s blood run {}.\n", e.target ? target : std::string("this"), who, bold ? "hot" : "cold");
                }
                break;
            case IdKind::Grief:
                if (spike > 0.2f) out += std::format("- {}'s grief for {} is raw right now.\n", who, target);
                else if (e.strength > 0.3f) out += std::format("- {} still grieves for {}.\n", who, target);
                break;
            case IdKind::Addiction:
                if (spike > 0.2f) out += std::format("- {} is addicted to {} and craves it badly right now.\n", who, target);
                else if (e.strength > 0.6f) out += std::format("- {} is badly addicted to {} and craves it.\n", who, target);
                else if (e.strength > 0.3f) out += std::format("- {} is addicted to {} and uses it often.\n", who, target);
                break;
            case IdKind::Grudge:
                if (e.strength > 0.3f) out += std::format("- {} holds a grudge against {}.\n", who, target);
                break;
            case IdKind::Bond:
                if (e.strength > 0.3f) out += std::format("- {} feels deeply bound to {}.\n", who, target);
                break;
            default: break;
            }
        }

        float fromRank = 0.0f, toRank = 0.0f;
        if (Runtime::PlayerRankChanged(a_actor, fromRank, toRank)) {
            static constexpr std::array<const char*, 9> kRank{ "an archenemy", "an enemy", "a foe", "a rival", "an acquaintance",
                                                               "a friend", "a confidant", "an ally", "a lover" };
            const int idx = std::clamp(static_cast<int>(std::lround(toRank)) + 4, 0, 8);
            const auto* player = RE::PlayerCharacter::GetSingleton();
            out += std::format("- {} now considers {} {}.\n", who, player ? player->GetName() : "the player", kRank[idx]);
        }

        if (p.source == "template") {
            float best = 0.0f;
            std::size_t bi = 0;
            for (std::size_t i = 0; i < kFacetCount; ++i) {
                if (std::abs(p.facets[i]) > std::abs(best)) { best = p.facets[i]; bi = i; }
            }
            if (std::abs(best) >= 0.5f) {
                for (const auto& ph : kMoved) {
                    if (static_cast<std::size_t>(ph.facet) == bi) {
                        out += std::format("- {} is unusually {} for their kind.\n", who, best < 0 ? ph.down : ph.up);
                        break;
                    }
                }
            }
        } else if (p.source == "record" && a_actor->GetActorBase() && a_actor->GetActorBase()->IsUnique()) {
            RequestScoring(a_actor);
        }
        return out;
    }

    std::string VisibleText(RE::Actor* a_actor)
    {
        if (!a_actor) return {};
        auto*       eng  = Engine::GetSingleton();
        const auto  who  = Name(a_actor);
        std::string out  = IntoxicationText(a_actor, true);
        out += Signs::Text(a_actor);
        if (!a_actor->IsPlayerRef()) {
            const auto mood = eng->GetMood(a_actor);
            if (mood.pleasure <= -0.5f) out += std::format("- {} looks unhappy.\n", who);
            if (mood.activation >= 0.55f) out += std::format("- {} looks tense.\n", who);
        }
        for (const auto& e : eng->IdEntries(a_actor)) {
            if (e.visibility != Visibility::Public || e.strength < 0.3f) continue;
            const std::string target = e.target ? NameOf(e.target) : e.substance;
            switch (e.kind) {
            case IdKind::Addiction: out += std::format("- {} is known to have a problem with {}.\n", who, target); break;
            case IdKind::Grief:     out += std::format("- {} is known to be grieving for {}.\n", who, target); break;
            case IdKind::Grudge:    out += std::format("- {} is known to hold a grudge against {}.\n", who, target); break;
            case IdKind::Bond:      out += std::format("- {} is known to be devoted to {}.\n", who, target); break;
            default: break;
            }
        }
        for (const auto& v : eng->People(a_actor)) {
            if (std::abs(v.value) < 0.3f) break;
            const auto known = [&](const auto& r) { return r.first.visibility == Visibility::Public && r.second * v.value > 0.0f && std::abs(r.second) >= 0.2f; };
            if (std::ranges::none_of(v.reasons, known)) continue;
            out += std::format("- {} is known to {} {}.\n", who, v.value < 0.0f ? "hold a grudge against" : "be devoted to", NameOf(v.person));
        }
        return out;
    }

    std::string DispositionText(RE::Actor* a_actor)
    {
        if (!a_actor || a_actor->IsPlayerRef()) return {};
        const auto  who = Name(a_actor);
        const float now = NowHours();
        std::string out;
        for (const auto& v : Relevant(a_actor)) {
            std::string why;
            int         told = 0;
            for (const auto& [r, weight] : v.reasons) {  // strongest first
                if (v.unseen >= 0.25f || told == 2 || std::abs(weight) < 0.05f) break;
                const auto sentence = Memories::Why(r, v.ref ? v.ref : v.person);
                if (sentence.empty()) continue;
                why += std::format("{}\"{}\" ({})", told++ ? "; " : " What stays with them: ", sentence, Ago(now - r.time));
            }
            if (std::abs(v.value) < 0.1f && why.empty()) continue;
            out += std::format("- {} {}.{}\n", who, Feeling(v.value, NameOf(v.person)), why);
        }
        return out;
    }

    std::string InlineText(RE::Actor* a_actor)
    {
        if (!a_actor || a_actor->IsPlayerRef()) return {};
        auto*                    eng   = Engine::GetSingleton();
        const auto               mood  = eng->GetMood(a_actor);
        std::vector<std::string> state = IntoxicationPhrases(a_actor);
        if (mood.pleasure <= -0.4f) state.emplace_back("miserable");
        else if (mood.pleasure >= 0.4f) state.emplace_back("in high spirits");
        if (mood.activation >= 0.45f) state.emplace_back("tense");
        if (mood.dominance <= -0.4f) state.emplace_back("feeling helpless");
        if (eng->Stress(a_actor) >= 0.3f) state.emplace_back("shaken");
        if (state.size() > 4) state.resize(4);

        std::vector<std::string> parts;
        if (!state.empty()) parts.push_back(Join(state, ", "));
        std::string craved;
        if (eng->Craving(a_actor, craved) >= 0.6f) parts.push_back("craves " + craved);
        for (const auto& v : Relevant(a_actor)) {
            if (v.unseen < 0.25f && std::abs(v.value) >= 0.3f) parts.push_back((v.value < 0.0f ? "dislikes " : "is fond of ") + NameOf(v.person));
        }
        return parts.empty() ? std::string{} : "Right now: " + Join(parts, "; ") + ".";
    }

    void UpdateBusy(const std::unordered_map<RE::FormID, std::string>& a_busy)
    {
        if (!g_connected || !PublicSetActorBusy || !PublicClearActorBusy || !PublicIsActorBusy) return;
        std::erase_if(g_busy, [&](const auto& b) {
            if (a_busy.contains(b.first)) return false;
            PublicClearActorBusy(b.first);
            return true;
        });
        for (const auto& [id, reason] : a_busy) {
            if (g_busy.contains(id) || PublicIsActorBusy(id)) continue;  // another mod's flag stays as it is
            if (PublicSetActorBusy(id, reason.c_str())) g_busy.emplace(id, reason);
        }
    }

    void StateChange(RE::Actor* a_actor, const std::string& a_line)
    {
        if (!g_connected || !PublicRegisterEvent || !a_actor || !a_actor->Is3DLoaded()) return;
        PublicRegisterEvent("persistent_generic", a_line.c_str(), a_actor->GetFormID(), 0, nullptr, 0);
    }

    void RegisterEventSchema()
    {
        if (!g_connected) return;
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm) return;
        const std::string fields =
            R"([{"name":"animus_type","type":0,"required":true,"description":"What changed: player_intoxication"},)"
            R"({"name":"level","type":1,"required":false,"description":"1 a little, 2 clearly, 3 very intoxicated"},)"
            R"({"name":"substance","type":0,"required":false,"description":"alcohol, skooma and so on"},)"
            R"({"name":"msg","type":0,"required":true,"description":"What can be seen, in a sentence"}])";
        const std::string formats = R"({"recent_events":"{{msg}}","raw":"{{msg}}","compact":"{{msg}}","verbose":"{{msg}}"})";
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
        auto args = RE::MakeFunctionArguments(std::string("animus_event"), std::string("Animus"),
                                              std::string("Changes in a character's state that others can see, from Animus"),
                                              std::string(fields), std::string(formats), false, static_cast<std::int32_t>(0),
                                              true, false);
        vm->DispatchStaticCall("SkyrimNetApi", "RegisterEventSchema", args, cb);
        delete args;
    }

    void PlayerIntoxication(RE::Actor* a_player, int a_band)
    {
        if (!g_connected || !PublicRegisterEvent || !a_player || !a_player->Is3DLoaded()) return;
        auto*       eng  = Engine::GetSingleton();
        std::string best = "alcohol";
        float       lvl  = 0.0f;
        for (const auto& s : Definitions::GetSingleton()->SubstanceNames()) {
            const auto* sub = Definitions::GetSingleton()->FindSubstance(s);
            if (!sub || !sub->inebriating) continue;
            const float l = eng->SubstanceLevel(a_player, s);
            if (l > lvl) { lvl = l; best = s; }
        }
        const auto phrases = IntoxicationPhrases(a_player);
        if (phrases.empty()) return;
        const nlohmann::json payload{ { "animus_type", "player_intoxication" }, { "level", a_band }, { "substance", best },
                                      { "msg", std::format("{} is {}, and it shows.", Name(a_player), phrases.front()) } };
        PublicRegisterEvent("animus_event", payload.dump().c_str(), a_player->GetFormID(), 0, nullptr, 0);
    }

    void Nudge(RE::Actor* a_actor, const std::string& a_key, const std::string& a_line, int a_ttlMs)
    {
        if (!g_connected || !a_actor) return;
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm) return;
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
        auto args = RE::MakeFunctionArguments(std::string(a_key), std::string("animus_nudge"), std::string(a_line),
                                              std::string(""), static_cast<std::int32_t>(a_ttlMs), std::move(a_actor),
                                              static_cast<RE::Actor*>(nullptr));
        vm->DispatchStaticCall("SkyrimNetApi", "RegisterShortLivedEvent", args, cb);
        delete args;
    }

    void AddMemory(RE::FormID a_owner, const std::string& a_text, float a_importance, const char* a_type, RE::FormID a_related)
    {
        if (!g_connected || !PublicAddMemory || !a_owner || a_text.empty()) return;
        const std::string type    = a_type ? a_type : "EXPERIENCE";
        const std::string related = a_related ? nlohmann::json::array({ a_related }).dump() : "";
        std::thread([a_owner, a_text, a_importance, type, related] {
            if (!PublicIsMemorySystemReady || !PublicIsMemorySystemReady()) return;
            const nlohmann::json tags{ "animus", "skooma" };
            PublicAddMemory(a_owner, a_text.c_str(), a_importance, type.c_str(), "", "", tags.dump().c_str(), related.c_str());
        }).detach();
    }

    void WorldKnowledge(const std::string& a_text, const std::string& a_condition, const std::string& a_label)
    {
        if (!g_connected || !PublicAddWorldKnowledge) return;
        PublicAddWorldKnowledge(a_text.c_str(), a_condition.c_str(), true, 0.7f, a_label.c_str());
    }

    namespace
    {
        std::mutex              g_scoreLock;
        std::set<RE::FormID>    g_attempted;
        std::atomic<std::uint32_t> g_pending{ 0 };  // the request awaiting a reply, 0 = none
        std::uint32_t           g_lastId = 0;
        std::chrono::steady_clock::time_point g_lastRequest{};
        constexpr auto          kReplyTimeout = std::chrono::minutes(3);
    }

    void RequestScoring(RE::Actor* a_actor)
    {
        if (!g_connected || !PublicSendCustomPromptToLLM || !PublicGetBioTemplateName || !PublicFormIDToUUID || !a_actor) return;
        const RE::FormID base = PersonalityStore::DataKey(a_actor);
        {
            std::scoped_lock lk(g_scoreLock);
            if (g_attempted.contains(base)) return;
            const auto waited = std::chrono::steady_clock::now() - g_lastRequest;
            if (waited < (g_pending ? kReplyTimeout : std::chrono::seconds(20))) return;
            if (g_pending.exchange(0)) logger::warn("SkyrimNet: no reply to a personality request; moving on.");
            g_attempted.insert(base);
            g_lastRequest = std::chrono::steady_clock::now();
        }
        const std::string tmpl = PublicGetBioTemplateName(a_actor->GetFormID());
        if (tmpl.empty()) return;
        const auto hash = static_cast<std::uint32_t>(std::hash<std::string>{}(tmpl));
        if (PersonalityStore::GetSingleton()->HasCached(base, hash)) return;
        const auto uuid = PublicFormIDToUUID(a_actor->GetFormID());
        nlohmann::json ctx;
        ctx["actorUUID"] = uuid;
        ctx["facetNames"] = std::vector<std::string>(kFacetNames.begin(), kFacetNames.end());
        const std::uint32_t id = ++g_lastId;
        g_pending = id;
        const bool queued = PublicSendCustomPromptToLLM("animus_score_bio", "", ctx.dump().c_str(), [base, hash, id](const char* a_response, int a_success) {
            auto expected = id;  // a late reply must not end a newer request's wait
            g_pending.compare_exchange_strong(expected, 0);
            if (!a_success || !a_response) return;
            try {
                std::string text = a_response;
                const auto  open = text.find('{');
                const auto  close = text.rfind('}');
                if (open == std::string::npos || close == std::string::npos || close < open) return;
                const auto j = nlohmann::json::parse(text.substr(open, close - open + 1));
                Facets      f{};
                std::size_t found = 0;
                for (std::size_t i = 0; i < kFacetCount; ++i) {
                    const std::string key(kFacetNames[i]);
                    if (j.contains(key) && j[key].is_number()) {
                        f[i] = FromPublic(std::clamp(j[key].get<float>(), 0.0f, 100.0f));
                        ++found;
                    }
                }
                if (found >= 20) {
                    PersonalityStore::GetSingleton()->StoreCached(base, f, hash);
                }
            } catch (...) {
            }
        });
        if (!queued) g_pending = 0;
    }

    namespace
    {
        // Where each of SkyrimNet's mood labels points: pleasure, activation, dominance. 0 = the label says nothing about it.
        constexpr std::array<std::pair<std::string_view, Mood>, 14> kMoodLabels{ {
            { "HAPPY", { 0.5f, 0.2f, 0.2f } },
            { "SAD", { -0.5f, -0.2f, -0.3f } },
            { "ANGRY", { -0.4f, 0.6f, 0.3f } },
            { "AFRAID", { -0.4f, 0.6f, -0.6f } },
            { "SURPRISED", { 0.0f, 0.5f, 0.0f } },
            { "DISGUSTED", { -0.4f, 0.2f, 0.2f } },
            { "CONFUSED", { -0.1f, 0.2f, -0.2f } },
            { "CURIOUS", { 0.2f, 0.2f, 0.0f } },
            { "PROUD", { 0.4f, 0.2f, 0.5f } },
            { "ASHAMED", { -0.4f, 0.1f, -0.5f } },
            { "SARCASTIC", { -0.1f, 0.1f, 0.2f } },
            { "FLIRTATIOUS", { 0.4f, 0.3f, 0.2f } },
            { "ASSERTIVE", { 0.0f, 0.2f, 0.5f } },
            { "GENTLE", { 0.3f, -0.3f, 0.1f } },
        } };

        void OnMoodLabel(RE::Actor* a_actor, const std::string& a_payload)
        {
            std::string label = a_payload;
            if (const auto j = nlohmann::json::parse(a_payload, nullptr, false); j.is_object()) {
                const auto it = j.find("mood");
                label = it != j.end() && it->is_string() ? it->get<std::string>() : std::string{};
            }
            std::ranges::transform(label, label.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            auto* eng = Engine::GetSingleton();
            if (label == "NEUTRAL") {
                eng->EndTalkMood(a_actor);
                return;
            }
            const auto it = std::ranges::find(kMoodLabels, std::string_view(label), &std::pair<std::string_view, Mood>::first);
            if (it == kMoodLabels.end()) {
                logger::warn("SkyrimNet: mood not understood: '{}'.", a_payload);
                eng->EndTalkMood(a_actor);
                return;
            }
            eng->SetTalkMood(a_actor, it->second);
            logger::info("SkyrimNet: {} is {}.", a_actor->GetName(), label);
        }

        // SkyrimNet reports a mood only when its label changes, about a second after the line is written.
        class MoodSink : public RE::BSTEventSink<SKSE::ModCallbackEvent>
        {
        public:
            static MoodSink* Get() { static MoodSink s; return &s; }
            RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
            {
                if (!a_event || !a_event->sender) return RE::BSEventNotifyControl::kContinue;
                const std::string_view name    = a_event->eventName.c_str();
                const bool             changed = name == "SkyrimNet_MoodChanged";
                if (!changed && name != "SkyrimNet_SpeechComplete") return RE::BSEventNotifyControl::kContinue;
                SKSE::GetTaskInterface()->AddTask([id = a_event->sender->GetFormID(), changed, payload = std::string(a_event->strArg.c_str())] {
                    auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                    if (!actor || actor->IsPlayerRef()) return;
                    if (changed) OnMoodLabel(actor, payload);
                    else Engine::GetSingleton()->RenewTalkMood(actor);
                });
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    bool Connect()
    {
        if (!FindFunctions() || !PublicGetVersion) {
            logger::info("SkyrimNet: not installed; the SkyrimNet layer stays off.");
            return false;
        }
        const int version = PublicGetVersion();
        if (version < 5) {
            logger::warn("SkyrimNet: API v{} is too old; the SkyrimNet layer stays off.", version);
            return false;
        }
        g_connected = true;
        if (PublicRegisterDecorator) {
            auto reg = [](const char* name, const char* desc, std::function<std::string(RE::Actor*)> fn) {
                if (PublicHasDecorator && PublicHasDecorator(name)) return;
                PublicRegisterDecorator(name, desc, [fn = std::move(fn)](RE::Actor* a) {
                    BackgroundMood background;
                    return fn(a);
                });
            };
            reg("animus_state_text", "Animus: this NPC's mood, Id and intoxication as prose", [](RE::Actor* a) { return StateText(a); });
            reg("animus_visible_text", "Animus: what others can see or know about this character", [](RE::Actor* a) { return VisibleText(a); });
            reg("animus_carried_substances", "Animus: drinks and other substances this character carries", [](RE::Actor* a) { return Actions::Carried(a); });
            reg("animus_inline", "Animus: state, cravings and feelings about people nearby in one line", [](RE::Actor* a) { return InlineText(a); });
            reg("animus_disposition_text", "Animus: how this NPC feels about the player and people nearby, and why", [](RE::Actor* a) { return DispositionText(a); });
            reg("animus_disposition", "Animus: how this NPC feels about the player, -100 to 100", [](RE::Actor* a) { return std::to_string(std::lround(Engine::GetSingleton()->Disposition(a, RE::PlayerCharacter::GetSingleton()) * 100.0f)); });
            reg("animus_attitudes_text", "Animus: how this NPC talks, from the world attitudes", [](RE::Actor* a) { return Attitudes::Text(a); });
            reg("animus_reverent", "Animus: Reverent toward the player 0-100", [](RE::Actor* a) { return std::to_string(std::lround(Attitudes::TowardDragonborn(a).reverent * 100.0f)); });
            reg("animus_fearful", "Animus: Fearful toward the player 0-100", [](RE::Actor* a) { return std::to_string(std::lround(Attitudes::TowardDragonborn(a).fearful * 100.0f)); });
            reg("animus_contemptuous", "Animus: Contemptuous toward the player 0-100", [](RE::Actor* a) { return std::to_string(std::lround(Attitudes::TowardDragonborn(a).contemptuous * 100.0f)); });
            reg("animus_stress", "Animus: stress 0-100", [](RE::Actor* a) { return std::to_string(std::lround(Engine::GetSingleton()->Stress(a) * 100.0f)); });
            reg("animus_arousal", "Animus: arousal 0-100", [](RE::Actor* a) { return std::to_string(std::lround(Engine::GetSingleton()->Arousal(a) * 100.0f)); });
            reg("animus_intoxicated", "Animus: 1 if visibly intoxicated", [](RE::Actor* a) { return std::string(Engine::GetSingleton()->IsIntoxicated(a) ? "1" : "0"); });
            reg("animus_pleasure", "Animus: mood pleasure 0-100", [](RE::Actor* a) { return std::to_string(std::lround(ToPublic(Engine::GetSingleton()->GetMood(a).pleasure))); });
            reg("animus_activation", "Animus: mood activation 0-100", [](RE::Actor* a) { return std::to_string(std::lround(ToPublic(Engine::GetSingleton()->GetMood(a).activation))); });
            reg("animus_dominance", "Animus: mood dominance 0-100", [](RE::Actor* a) { return std::to_string(std::lround(ToPublic(Engine::GetSingleton()->GetMood(a).dominance))); });
            reg("animus_sw_job", "Animus (Skooma Whore): worker for the player, keeper for the den keeper, while the player works a den", [](RE::Actor* a) { return Animus::SkoomaWhore::JobRole(a); });
            reg("animus_ss_profile", "Animus (Skooming Skyrim): this NPC's part in the player's skooma trade, as prose", [](RE::Actor* a) { return Animus::SkoomingSkyrim::ProfileText(a); });
            reg("animus_ss_can_offer", "Animus (Skooming Skyrim): 1 when the player carries skooma and could offer it to this NPC", [](RE::Actor* a) { return Animus::SkoomingSkyrim::CanOffer(a); });
            reg("animus_sw_job_employer", "Animus (Skooma Whore): the den keeper's name while the player works a den", [](RE::Actor*) { return Animus::SkoomaWhore::JobEmployer(); });
            reg("animus_sw_job_cut", "Animus (Skooma Whore): percent of each payment the player keeps", [](RE::Actor*) { return std::to_string(Animus::SkoomaWhore::JobCut()); });
            reg("animus_sw_job_clients", "Animus (Skooma Whore): clients served this shift", [](RE::Actor*) { return std::to_string(Animus::SkoomaWhore::JobClients()); });
            {
                namespace RP = Animus::RadiantProstitution;
                reg("animus_rp_worker", "Animus (Radiant Prostitution): 1 for the player while working, ranked or in debt", [](RE::Actor* a) {
                    if (!a || !a->IsPlayerRef() || !RP::IsPatched()) return std::string("0");
                    const auto st = RP::GetState();
                    return std::string(st.rank >= 0 || st.kind || st.lender ? "1" : "0");
                });
                reg("animus_rp_is_madame", "Animus (Radiant Prostitution): 1 for whoever gave the player the current job", [](RE::Actor* a) {
                    const auto st = RP::GetState();
                    return std::string(a && st.madame && a->GetFormID() == st.madame ? "1" : "0");
                });
                reg("animus_rp_is_client", "Animus (Radiant Prostitution): 1 for the player's current client", [](RE::Actor* a) {
                    const auto st = RP::GetState();
                    return std::string(a && st.client && a->GetFormID() == st.client ? "1" : "0");
                });
                reg("animus_rp_is_lender", "Animus (Radiant Prostitution): 1 for whoever the player owes", [](RE::Actor* a) {
                    const auto st = RP::GetState();
                    return std::string(a && st.lender && a->GetFormID() == st.lender ? "1" : "0");
                });
                reg("animus_rp_can_hire", "Animus (Radiant Prostitution): 1 when this NPC may hire the player now, by RP's own client rules", [](RE::Actor* a) {
                    return std::string(RP::CanHire(a) ? "1" : "0");
                });
                reg("animus_rp_title", "Animus (Radiant Prostitution): the player's rank title, or empty", [](RE::Actor*) { return RP::GetState().title; });
                reg("animus_rp_clients", "Animus (Radiant Prostitution): clients the player has had", [](RE::Actor*) { return std::to_string(RP::GetState().clients); });
                reg("animus_rp_job", "Animus (Radiant Prostitution): the player's current job, or empty", [](RE::Actor*) { return RP::JobText(RP::GetState()); });
                reg("animus_rp_madame", "Animus (Radiant Prostitution): who gave the player the current job", [](RE::Actor*) { return RP::GetState().madameName; });
                reg("animus_rp_client", "Animus (Radiant Prostitution): the player's current client", [](RE::Actor*) { return RP::GetState().clientName; });
                reg("animus_rp_lender", "Animus (Radiant Prostitution): who the player owes, or empty", [](RE::Actor*) { return RP::GetState().lenderName; });
                reg("animus_rp_debt", "Animus (Radiant Prostitution): septims the player owes", [](RE::Actor*) { return std::to_string(RP::GetState().debt); });
                reg("animus_rp_debt_limit", "Animus (Radiant Prostitution): the debt the lender agreed to", [](RE::Actor*) { return std::to_string(RP::GetState().debtLimit); });
                reg("animus_rp_crime_limit", "Animus (Radiant Prostitution): the debt at which the lender sets the guards on the player", [](RE::Actor*) { return std::to_string(RP::GetState().crimeLimit); });
                reg("animus_rp_interest", "Animus (Radiant Prostitution): daily interest, percent", [](RE::Actor*) { return std::to_string(RP::InterestRate()); });
            }
            reg("animus_sw_job_gold", "Animus (Skooma Whore): the player's share the den keeper holds", [](RE::Actor*) { return std::to_string(Animus::SkoomaWhore::JobGold()); });
            for (std::size_t i = 0; i < kFacetCount; ++i) {
                const std::string facet(kFacetNames[i]);
                const std::string name = "animus_facet_" + Normalize(facet);
                reg(name.c_str(), "Animus: effective facet 0-100", [i](RE::Actor* a) {
                    return std::to_string(std::lround(ToPublic(Engine::GetSingleton()->EffectiveFacets(a)[i])));
                });
            }
        }
        Actions::Register();
        if (auto* src = SKSE::GetModCallbackEventSource()) src->AddEventSink(MoodSink::Get());
        if (PublicRegisterEventCallback) {
            for (const char* type : { "dialogue", "dialogue_player_text", "dialogue_player_stt" }) {
                PublicRegisterEventCallback(type, [](const char* json) { Signs::OnDialogue(json); });
            }
            for (const char* type : { "dialogue", "dialogue_npc", "dialogue_player", "dialogue_player_text", "dialogue_player_stt" }) {
                PublicRegisterEventCallback(type, [](const char* json) { Conversations::OnLine(json); });
            }
        }
        logger::info("SkyrimNet: connected (API v{}); Animus decorators registered.", version);
        return true;
    }
}
