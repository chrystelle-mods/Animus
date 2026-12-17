#include "SkyrimNet/Conversations.h"

#include "Psyche/Engine.h"
#include "Settings.h"
#include "SkyrimNet/Bridge.h"
#include "SkyrimNet/PublicAPI.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <map>

namespace Animus::SkyrimNet::Conversations
{
    using namespace Animus::Psyche;

    namespace
    {
        using Clock = std::chrono::steady_clock;

        constexpr auto        kOver     = std::chrono::seconds(30);  // silence that ends a conversation
        constexpr auto        kTimeout  = std::chrono::minutes(3);
        constexpr std::size_t kMinLines = 3;
        constexpr std::size_t kMaxLines = 40;
        constexpr std::size_t kMaxTalks = 12;
        constexpr float       kMostWeight = 60.0f;

        struct Line
        {
            RE::FormID  speaker = 0;
            std::string text;
        };

        struct Talk
        {
            std::vector<Line> lines;
            Clock::time_point last;
        };

        // Main thread only.
        std::map<std::pair<RE::FormID, RE::FormID>, Talk> g_talks;  // { the NPC who may remember, the other person }
        std::vector<std::pair<Clock::time_point, Line>>   g_loose;  // the player's lines sent with no listener named
        bool              g_waiting = false;
        std::uint32_t     g_request = 0;
        Clock::time_point g_asked;

        void Add(RE::FormID a_npc, RE::FormID a_other, const Line& a_line)
        {
            auto& talk = g_talks[{ a_npc, a_other }];
            talk.last  = Clock::now();
            // The same line can arrive as more than one event type.
            const bool repeat = std::ranges::any_of(talk.lines, [&](const Line& l) { return l.speaker == a_line.speaker && l.text == a_line.text; });
            if (repeat) return;
            talk.lines.push_back(a_line);
            if (talk.lines.size() > kMaxLines) talk.lines.erase(talk.lines.begin());
        }

        void Hear(RE::FormID a_from, RE::FormID a_to, std::string a_text)
        {
            constexpr RE::FormID kPlayer = 0x14;
            const auto           now     = Clock::now();
            std::erase_if(g_loose, [&](const auto& l) { return now - l.first > std::chrono::seconds(60); });
            const Line line{ a_from, std::move(a_text) };
            if (a_from == kPlayer && !a_to) {
                g_loose.emplace_back(now, line);
                return;
            }
            const RE::FormID to = a_to ? a_to : kPlayer;
            if (a_from == to) return;
            if (a_from != kPlayer) {
                if (to == kPlayer) {
                    for (const auto& [when, said] : g_loose) Add(a_from, kPlayer, said);
                    g_loose.clear();
                }
                Add(a_from, to, line);
            }
            if (to != kPlayer) Add(to, a_from, line);
        }

        std::string NameOf(RE::Actor* a_actor)
        {
            const std::string name = a_actor->GetDisplayFullName();
            return name.empty() ? "someone" : name;
        }

        void Answer(RE::FormID a_npc, RE::FormID a_other, const std::string& a_text)
        {
            const auto open = a_text.find('{'), close = a_text.rfind('}');
            if (open == std::string::npos || close == std::string::npos || close < open) {
                logger::warn("Conversations: no answer in '{}'.", a_text.substr(0, 200));
                return;
            }
            const auto j = nlohmann::json::parse(a_text.substr(open, close - open + 1), nullptr, false);
            if (!j.is_object()) {
                logger::warn("Conversations: couldn't read '{}'.", a_text.substr(0, 200));
                return;
            }
            const auto remember = j.find("remember"), weight = j.find("weight"), sentence = j.find("sentence");
            auto*      npc      = RE::TESForm::LookupByID<RE::Actor>(a_npc);
            if (!npc) return;
            if (remember == j.end() || !remember->is_boolean() || !remember->get<bool>()) {
                logger::info("Conversations: nothing for {} to remember.", NameOf(npc));
                return;
            }
            if (weight == j.end() || !weight->is_number() || sentence == j.end() || !sentence->is_string()) return;
            const float w = std::clamp(weight->get<float>(), -kMostWeight, kMostWeight);
            Reason      r;
            r.weight = w / 100.0f;
            r.cause  = "talk";
            r.note   = Shorten(sentence->get<std::string>());
            if (std::abs(w) < 5.0f || r.note.empty()) return;
            logger::info("Conversations: {} will remember ({:+.0f}): {}", NameOf(npc), w, r.note);
            Engine::GetSingleton()->AddDisposition(npc, a_other, std::move(r));
        }

        void Ask(RE::FormID a_npc, RE::FormID a_other, const Talk& a_talk)
        {
            auto* npc   = RE::TESForm::LookupByID<RE::Actor>(a_npc);
            auto* other = RE::TESForm::LookupByID<RE::Actor>(a_other);
            if (!npc || !other || npc->IsDead() || npc->IsPlayerRef()) return;
            nlohmann::json lines = nlohmann::json::array();
            for (const auto& l : a_talk.lines) {
                lines.push_back({ { "who", NameOf(l.speaker == a_npc ? npc : other) }, { "text", l.text } });
            }
            const nlohmann::json ctx{ { "npcName", NameOf(npc) }, { "otherName", NameOf(other) }, { "lines", lines } };
            const auto           id = ++g_request;
            g_waiting = PublicSendCustomPromptToLLM("animus_judge_conversation", "", ctx.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).c_str(),
                [id, a_npc, a_other](const char* a_response, int a_success) {
                    SKSE::GetTaskInterface()->AddTask([id, a_npc, a_other, ok = a_success == 1, text = std::string(a_response ? a_response : "")] {
                        if (id != g_request) return;  // timed out, or a save was loaded
                        g_waiting = false;
                        if (ok) Answer(a_npc, a_other, text);
                        else logger::warn("Conversations: the request failed: {}", text.substr(0, 200));
                    });
                });
            g_asked = Clock::now();
        }
    }

    void OnLine(const char* a_json)
    {
        const auto j = nlohmann::json::parse(a_json ? a_json : "", nullptr, false);
        if (!j.is_object()) return;
        const auto id   = [&](const char* k) { const auto it = j.find(k); return it != j.end() && it->is_number_unsigned() ? it->get<std::uint32_t>() : 0u; };
        const auto from = id("originatingActorFormId"), to = id("targetActorFormId");
        const auto data = j.find("data");
        if (!from || data == j.end()) return;
        const auto d = data->is_string() ? nlohmann::json::parse(data->get<std::string>(), nullptr, false) : *data;
        if (!d.is_object()) return;
        const auto said = d.find("dialogue");
        if (said == d.end() || !said->is_string() || said->get<std::string>().empty()) return;
        SKSE::GetTaskInterface()->AddTask([from, to, text = said->get<std::string>()] { Hear(from, to, text); });
    }

    void Tick()
    {
        if (!CanPrompt() || !Settings::Psyche().snConversations) {
            g_talks.clear();
            return;
        }
        const auto now = Clock::now();
        if (g_waiting && now - g_asked > kTimeout) {
            logger::warn("Conversations: no reply; moving on.");
            ++g_request;
            g_waiting = false;
        }
        std::erase_if(g_talks, [&](const auto& t) {
            const auto& [pair, talk] = t;
            const bool heard = std::ranges::any_of(talk.lines, [&](const Line& l) { return l.speaker == pair.second; });
            return now - talk.last > kOver && (talk.lines.size() < kMinLines || !heard);
        });
        while (g_talks.size() > kMaxTalks) {
            g_talks.erase(std::ranges::min_element(g_talks, {}, [](const auto& t) { return t.second.last; }));
        }
        if (g_waiting) return;
        // The player's conversations first.
        auto next = g_talks.end();
        for (auto it = g_talks.begin(); it != g_talks.end(); ++it) {
            if (now - it->second.last <= kOver) continue;
            if (next == g_talks.end() || (it->first.second == 0x14 && next->first.second != 0x14)) next = it;
        }
        if (next == g_talks.end()) return;
        const auto pair = next->first;
        const auto talk = std::move(next->second);
        g_talks.erase(next);
        Ask(pair.first, pair.second, talk);
    }

    void Revert()
    {
        g_talks.clear();
        g_loose.clear();
        g_waiting = false;
        ++g_request;
    }
}
