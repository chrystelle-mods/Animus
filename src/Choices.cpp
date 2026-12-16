#include "Choices.h"

#include "Psyche/Engine.h"
#include "Settings.h"
#include "SkyrimNet/Bridge.h"
#include "SkyrimNet/PublicAPI.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>

namespace Animus::Choices
{
    namespace
    {
        constexpr auto        kPlugin   = "Animus.esm"sv;
        constexpr RE::FormID  kSpeaker  = 0xEE0;
        constexpr RE::FormID  kOn       = 0xEE1;
        constexpr RE::FormID  kCount    = 0xEE2;
        constexpr RE::FormID  kTyping   = 0xEF5;
        constexpr RE::FormID  kTalk     = 0xEE5;
        constexpr RE::FormID  kLine     = 0xEE8;  // topic of line 1; its response is the next ID, then line 2, and so on
        constexpr RE::FormID  kOther    = 0xEF3;
        constexpr std::size_t kMaxLines = 5;
        constexpr int         kTries    = 10;

        using Clock = std::chrono::steady_clock;

        enum class State { kIdle, kWaiting, kOpening, kOpen, kClosing };

        State               g_state = State::kIdle;
        Clock::time_point   g_since;
        int                 g_tries = 0;
        int                 g_pick  = kLeft;
        RE::ActorHandle     g_npc;
        std::vector<std::string> g_lines;
        Callback            g_done;

        template <class T>
        T* Form(RE::FormID a_local)
        {
            auto* dh = RE::TESDataHandler::GetSingleton();
            return dh ? dh->LookupForm<T>(a_local, kPlugin) : nullptr;
        }

        void SetGlobal(RE::FormID a_local, float a_value)
        {
            if (auto* g = Form<RE::TESGlobal>(a_local)) g->value = a_value;
        }

        bool MenuOpen()
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME);
        }

        void Go(State a_state)
        {
            g_state = a_state;
            g_since = Clock::now();
        }

        float Elapsed() { return std::chrono::duration<float>(Clock::now() - g_since).count(); }

        void Clear(RE::Actor* a_npc)
        {
            SetGlobal(kCount, 0.0f);
            if (auto* f = Form<RE::TESFaction>(kSpeaker); f && a_npc) a_npc->RemoveFromFaction(f);
        }

        void Finish(int a_result)
        {
            auto npc = g_npc.get();
            Clear(npc.get());
            auto done = std::move(g_done);
            g_done    = nullptr;
            g_npc     = {};
            g_lines.clear();
            Go(State::kIdle);
            logger::info("Choices: finished with {}.", a_result);
            if (done) done(a_result);
        }

        void Prepare(RE::Actor* a_npc)
        {
            for (std::size_t i = 0; i < g_lines.size(); ++i) {
                const auto id = static_cast<RE::FormID>(kLine + i * 2);
                if (auto* topic = Form<RE::TESTopic>(id)) topic->fullName = g_lines[i].c_str();
                if (auto* info = Form<RE::TESTopicInfo>(id + 1)) info->saidOnce = false;
            }
            if (auto* info = Form<RE::TESTopicInfo>(kOther)) info->saidOnce = false;
            SetGlobal(kCount, static_cast<float>(g_lines.size()));
            if (auto* f = Form<RE::TESFaction>(kSpeaker)) a_npc->AddToFaction(f, 0);
        }

        void LogMenu()
        {
            auto* mtm = RE::MenuTopicManager::GetSingleton();
            if (!mtm || !mtm->dialogueList) return;
            for (auto* d : *mtm->dialogueList) {
                if (!d) continue;
                logger::info("Choices: menu shows '{}' ({}, {}).", d->topicText.c_str() ? d->topicText.c_str() : "",
                             d->parentQuest && d->parentQuest->GetFormEditorID() ? d->parentQuest->GetFormEditorID() : "?",
                             d->neverSaid ? "new" : "said");
            }
        }

        void Picked(int a_index)
        {
            if (g_state != State::kOpen && g_state != State::kClosing) return;
            logger::info("Choices: picked {}.", a_index);
            g_pick = a_index;
        }

        // ---- a conversation: write the lines, open the menu, let the NPC answer, again ----

        constexpr float kWriteTimeout  = 45.0f;
        constexpr float kReplyTimeout  = 45.0f;
        constexpr float kTypeTimeout   = 120.0f;
        constexpr float kSpeechWait    = 10.0f;  // for a voiceless reply, how long to leave it on screen
        constexpr float kSpeechGap     = 1.0f;   // between two sentences of one reply
        constexpr float kMaxDistance   = 700.0f;

        enum class Phase { kNone, kWriting, kMenu, kReply, kTyping };

        struct Conversation
        {
            Phase                    phase = Phase::kNone;
            RE::ActorHandle          npc;
            RE::FormID               npcID = 0;
            std::uint32_t            request = 0;
            std::string              lastLine;
            std::vector<std::string> lines;
            Clock::time_point        since;       // this phase
            Clock::time_point        replyAt;     // when the reply's text came in
            Clock::time_point        spokeAt;     // when its last sentence ended
            bool                     speaking = false;
            bool                     spoke    = false;
        };
        Conversation  g_talk;
        std::uint32_t g_request = 0;

        float Since(Clock::time_point a_from) { return std::chrono::duration<float>(Clock::now() - a_from).count(); }

        void Enter(Phase a_phase)
        {
            g_talk.phase = a_phase;
            g_talk.since = Clock::now();
        }

        template <class... Args>
        void CallSkyrimNet(const char* a_function, Args... a_args)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm) return;
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
            auto* args = RE::MakeFunctionArguments(std::move(a_args)...);
            vm->DispatchStaticCall("SkyrimNetApi", a_function, args, cb);
            delete args;
        }

        // SkyrimNet drops its package when the dialogue menu closes, so this is called again after every pick.
        void HoldInPlace(RE::Actor* a_npc)
        {
            CallSkyrimNet("RegisterPackageEx", static_cast<RE::Actor*>(a_npc), std::string("TalkToPlayer"), std::int32_t{ -1 }, false,
                          std::string("Animus"), std::string("Dialogue choices"), false);
        }

        void EndTalk(const char* a_why)
        {
            if (g_talk.phase == Phase::kNone) return;
            logger::info("Choices: conversation with {:08X} over ({}).", g_talk.npcID, a_why);
            if (auto npc = g_talk.npc.get()) {
                CallSkyrimNet("UnregisterPackageEx", static_cast<RE::Actor*>(npc.get()), std::string("TalkToPlayer"), std::string("Animus"));
            }
            g_talk = {};
        }

        std::vector<std::string> ParseLines(const std::string& a_text)
        {
            std::vector<std::string> out;
            const auto open  = a_text.find('{');
            const auto close = a_text.rfind('}');
            if (open == std::string::npos || close == std::string::npos || close < open) return out;
            const auto j = nlohmann::json::parse(a_text.substr(open, close - open + 1), nullptr, false);
            if (!j.is_object() || !j.contains("lines") || !j["lines"].is_array()) return out;
            for (const auto& l : j["lines"]) {
                if (!l.is_string()) continue;
                auto s = l.get<std::string>();
                std::ranges::replace_if(s, [](char c) { return c == '\n' || c == '\r' || c == '\t'; }, ' ');
                const auto first = s.find_first_not_of(' ');
                if (first == std::string::npos) continue;
                out.push_back(s.substr(first, s.find_last_not_of(' ') - first + 1));
            }
            return out;
        }

        void WriteLines()
        {
            auto& talk   = g_talk;
            talk.request = ++g_request;
            talk.lines.clear();
            Enter(Phase::kWriting);
            const auto uuid = PublicFormIDToUUID ? PublicFormIDToUUID(talk.npcID) : 0;
            if (!uuid) return EndTalk("SkyrimNet doesn't know this NPC");
            const nlohmann::json ctx{ { "npcUUID", uuid },
                                      { "count", Settings::Psyche().snChoicesCount },
                                      { "lastLine", talk.lastLine },
                                      { "situation", "" },
                                      { "meanings", nlohmann::json::array() } };
            const bool queued = PublicSendCustomPromptToLLM(
                "animus_choices", "", ctx.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).c_str(),
                [id = talk.request, sent = Clock::now()](const char* a_response, int a_success) {
                    SKSE::GetTaskInterface()->AddTask([id, sent, ok = a_success == 1, text = std::string(a_response ? a_response : "")] {
                        if (g_talk.phase != Phase::kWriting || g_talk.request != id) return;
                        if (ok) g_talk.lines = ParseLines(text);
                        logger::info("Choices: {} lines written in {:.1f} s.", g_talk.lines.size(), Since(sent));
                        if (g_talk.lines.empty()) {
                            logger::warn("Choices: no lines in the answer: {}", text.substr(0, 300));
                            EndTalk("no lines");
                        }
                    });
                });
            if (!queued) EndTalk("SkyrimNet refused the request");
        }

        void OnPick(int a_index)
        {
            auto npc = g_talk.npc.get();
            if (g_talk.phase != Phase::kMenu || !npc) return;
            g_talk.speaking = g_talk.spoke = false;
            if (a_index >= 0) {
                Enter(Phase::kReply);
                HoldInPlace(npc.get());
                // The pick is in SkyrimNet's history already, so an empty narration only asks for the answer.
                CallSkyrimNet("DirectNarration", std::string(""), static_cast<RE::Actor*>(npc.get()),
                              static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton()));
            } else if (a_index == kTyped) {
                Enter(Phase::kTyping);
                HoldInPlace(npc.get());
                CallSkyrimNet("TriggerTextInput");
            } else {
                EndTalk(a_index == kFailed ? "the menu didn't open" : "menu closed");
            }
        }

        void StartTalk(RE::ActorHandle a_npc)
        {
            auto npc = a_npc.get();
            if (!npc || !Available() || Psyche::IsChildActor(npc.get())) return;
            EndTalk("another one started");
            g_talk.npc   = a_npc;
            g_talk.npcID = npc->GetFormID();
            logger::info("Choices: conversation with {} ({:08X}).", npc->GetName(), g_talk.npcID);
            HoldInPlace(npc.get());
            WriteLines();
        }

        void TickTalk()
        {
            auto& talk = g_talk;
            if (talk.phase == Phase::kNone) return;
            auto  npc    = talk.npc.get();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!npc || npc->IsDead() || !npc->Is3DLoaded()) return EndTalk("the NPC is gone");
            if (talk.phase == Phase::kMenu) return;
            if (npc->IsInCombat() || player->IsInCombat()) return EndTalk("combat");
            if (npc->GetPosition().GetDistance(player->GetPosition()) > kMaxDistance) return EndTalk("too far away");

            const float waited = Since(talk.since);
            switch (talk.phase) {
                case Phase::kWriting:
                    if (talk.lines.empty()) {
                        if (waited > kWriteTimeout) EndTalk("no answer from the AI");
                        break;
                    }
                    if (!talk.lastLine.empty()) {  // let the NPC finish the reply first
                        if (talk.speaking) {
                            if (Since(talk.replyAt) < 60.0f) break;
                        } else if (talk.spoke ? Since(talk.spokeAt) < kSpeechGap : Since(talk.replyAt) < kSpeechWait) {
                            break;
                        }
                    }
                    Enter(Phase::kMenu);
                    if (!Open(npc.get(), talk.lines, OnPick)) EndTalk("the menu can't open now");
                    break;
                case Phase::kReply:
                    if (waited > kReplyTimeout) EndTalk("the NPC didn't answer");
                    break;
                case Phase::kTyping:
                    if (waited > kTypeTimeout) EndTalk("nothing typed");
                    break;
                default:
                    break;
            }
        }

        void OnEvent(const char* a_json)
        {
            const auto j = nlohmann::json::parse(a_json ? a_json : "", nullptr, false);
            if (!j.is_object()) return;
            const auto  id   = [&](const char* k) { return j.contains(k) && j[k].is_number_unsigned() ? j[k].get<std::uint32_t>() : 0u; };
            const auto  from = id("originatingActorFormId");
            const auto  to   = id("targetActorFormId");
            const auto  type = j.value("type", "");
            std::string line;
            if (j.contains("data")) {
                const auto d = j["data"].is_string() ? nlohmann::json::parse(j["data"].get<std::string>(), nullptr, false) : j["data"];
                if (d.is_object() && d.contains("dialogue") && d["dialogue"].is_string()) line = d["dialogue"].get<std::string>();
            }
            if (line.empty()) return;
            SKSE::GetTaskInterface()->AddTask([from, to, type, line] {
                auto& talk = g_talk;
                if (type == "dialogue_player_text") {
                    if (talk.phase == Phase::kTyping) Enter(Phase::kReply);
                    return;
                }
                if (from != talk.npcID || (to && to != 0x14) || (talk.phase != Phase::kReply && talk.phase != Phase::kTyping)) return;
                logger::info("Choices: the NPC answered after {:.1f} s.", Since(talk.since));
                talk.lastLine = line;
                talk.replyAt  = Clock::now();
                WriteLines();
            });
        }

        class SpeechSink : public RE::BSTEventSink<SKSE::ModCallbackEvent>
        {
        public:
            static SpeechSink* Get() { static SpeechSink s; return &s; }
            RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
            {
                if (!a_event || !a_event->sender) return RE::BSEventNotifyControl::kContinue;
                const std::string_view name = a_event->eventName.c_str();
                const bool             start = name == "SkyrimNet_AudioStarted";
                if (!start && name != "SkyrimNet_AudioEnded") return RE::BSEventNotifyControl::kContinue;
                SKSE::GetTaskInterface()->AddTask([id = a_event->sender->GetFormID(), start] {
                    if (g_talk.phase == Phase::kNone || id != g_talk.npcID) return;
                    g_talk.speaking = start;
                    if (!start) {
                        g_talk.spoke   = true;
                        g_talk.spokeAt = Clock::now();
                    }
                });
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void SyncGlobals()
        {
            const auto& cfg = Settings::Psyche();
            SetGlobal(kOn, Available() && cfg.snChoicesTalk ? 1.0f : 0.0f);
            SetGlobal(kTyping, cfg.snChoicesTyping ? 1.0f : 0.0f);
        }

        class InfoSink : public RE::BSTEventSink<RE::TESTopicInfoEvent>
        {
        public:
            static InfoSink* Get() { static InfoSink s; return &s; }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* a_event, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
            {
                if (!a_event || a_event->type != RE::TESTopicInfoEvent::TopicInfoEventType::kTopicBegin) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const auto it = std::ranges::find(ids, a_event->topicInfoFormID, &std::pair<RE::FormID, int>::first);
                if (it == ids.end()) return RE::BSEventNotifyControl::kContinue;
                auto* ref = a_event->speakerRef.get();
                auto* npc = ref ? ref->As<RE::Actor>() : nullptr;
                SKSE::GetTaskInterface()->AddTask([index = it->second, h = npc ? npc->GetHandle() : RE::ActorHandle{}] {
                    if (index == kTalkPick) {
                        StartTalk(h);
                    } else {
                        Picked(index);
                    }
                });
                return RE::BSEventNotifyControl::kContinue;
            }

            static constexpr int                    kTalkPick = 100;
            std::vector<std::pair<RE::FormID, int>> ids;
        };
    }

    void Install()
    {
        auto*      sink = InfoSink::Get();
        const auto add  = [sink](RE::FormID a_local, int a_index) {
            if (auto* info = Form<RE::TESTopicInfo>(a_local)) {
                sink->ids.emplace_back(info->GetFormID(), a_index);
            } else {
                logger::warn("Choices: response {:X} is missing from Animus.esm.", a_local);
            }
        };
        add(kTalk, InfoSink::kTalkPick);
        for (std::size_t i = 0; i < kMaxLines; ++i) add(static_cast<RE::FormID>(kLine + i * 2 + 1), static_cast<int>(i));
        add(kOther, kTyped);
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) holder->AddEventSink<RE::TESTopicInfoEvent>(sink);
        if (SkyrimNet::CanPrompt()) {
            if (auto* src = SKSE::GetModCallbackEventSource()) src->AddEventSink(SpeechSink::Get());
            if (PublicRegisterEventCallback) {
                for (const char* type : { "dialogue", "dialogue_player_text" }) PublicRegisterEventCallback(type, OnEvent);
            }
        }
        Reset();
        logger::info("Choices: ready with {} responses; {}.", sink->ids.size(), Available() ? "on" : "off, SkyrimNet is missing or too old");
    }

    void Reset()
    {
        g_done  = nullptr;
        g_npc   = {};
        g_lines.clear();
        g_state = State::kIdle;
        g_talk = {};
        SetGlobal(kCount, 0.0f);
        SyncGlobals();
    }

    bool Available() { return SkyrimNet::CanPrompt() && Settings::Psyche().snChoices; }

    bool Open(RE::Actor* a_npc, std::vector<std::string> a_lines, Callback a_done)
    {
        if (!Available() || g_state != State::kIdle || !a_npc || a_npc->IsPlayerRef() || a_npc->IsDead() || !a_npc->Is3DLoaded() ||
            a_npc->IsInCombat() || Psyche::IsChildActor(a_npc)) {
            return false;
        }
        std::erase_if(a_lines, [](const std::string& l) { return l.empty(); });
        if (a_lines.empty()) return false;
        if (a_lines.size() > kMaxLines) a_lines.resize(kMaxLines);
        g_npc   = a_npc->GetHandle();
        g_lines = std::move(a_lines);
        g_done  = std::move(a_done);
        g_tries = 0;
        g_pick  = kLeft;
        Go(State::kWaiting);
        return true;
    }

    void Tick()
    {
        static Clock::time_point synced;
        if (Since(synced) > 1.0f) {
            synced = Clock::now();
            SyncGlobals();
        }
        TickTalk();
        if (g_state == State::kIdle) return;
        auto npc = g_npc.get();
        if (!npc || npc->IsDead()) return Finish(kFailed);
        const bool open = MenuOpen();

        switch (g_state) {
            case State::kWaiting:  // the menu a conversation started from has to close first
                if (open) {
                    if (Elapsed() > 8.0f) Finish(kFailed);
                    break;
                }
                if (Elapsed() < 0.2f) break;
                if (npc->IsInCombat()) return Finish(kFailed);
                Prepare(npc.get());
                ++g_tries;
                npc->ActivateRef(RE::PlayerCharacter::GetSingleton(), 0, nullptr, 0, false);
                Go(State::kOpening);
                break;
            case State::kOpening:
                if (open) {
                    logger::info("Choices: menu opened on try {} after {:.2f} s.", g_tries, Elapsed());
                    Go(State::kOpen);
                } else if (Elapsed() > 0.3f) {  // the game ignores it while the NPC is still finishing the last line
                    if (g_tries >= kTries) return Finish(kFailed);
                    Go(State::kWaiting);
                }
                break;
            case State::kOpen:
                {
                    static bool logged = false;
                    if (!logged && Elapsed() > 1.0f) {
                        logged = true;
                        LogMenu();
                    }
                    if (!open) {
                        logged = false;
                        Go(State::kClosing);
                    }
                }
                break;
            case State::kClosing:  // the pick can arrive a moment after the menu closes
                if (Elapsed() > 0.3f) Finish(g_pick);
                break;
            default:
                break;
        }
    }
}
