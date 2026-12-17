#include "SkyrimNet/Memories.h"

#include "Psyche/Engine.h"
#include "Settings.h"
#include "SkyrimNet/Bridge.h"
#include "SkyrimNet/PublicAPI.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <random>
#include <thread>

namespace Animus::SkyrimNet::Memories
{
    using namespace Animus::Psyche;

    namespace
    {
        namespace fs = std::filesystem;
        const fs::path kFolder = fs::path("Data") / "SKSE" / "Plugins" / "Animus" / "Memories";

        std::unordered_map<std::string, std::vector<std::string>> g_sentences;  // "kind.cause" → variants
        std::atomic<std::uint32_t>                                g_load{ 0 };  // a reply from before a load is dropped

        struct Person
        {
            std::string name;  // "" = unknown
            bool        female = false;
        };

        std::string WithArticle(std::string a_name)
        {
            const char first = static_cast<char>(std::tolower(static_cast<unsigned char>(a_name[0])));
            return std::string(std::string_view("aeiou").find(first) != std::string_view::npos ? "an " : "a ") + a_name;
        }

        Person Describe(RE::FormID a_id)
        {
            auto* form = a_id ? RE::TESForm::LookupByID(a_id) : nullptr;
            if (!form) return {};
            if (auto* race = form->As<RE::TESRace>()) {
                std::string n = race->GetName();
                if (n.empty()) return {};
                if (!race->data.flags.any(RE::RACE_DATA::Flag::kPlayable)) {
                    std::ranges::transform(n, n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                }
                return { WithArticle(n) };
            }
            auto*       actor = form->As<RE::Actor>();
            auto*       base  = actor ? actor->GetActorBase() : form->As<RE::TESNPC>();
            std::string n     = actor ? actor->GetDisplayFullName() : form->GetName();
            if (n.empty()) return {};
            const bool known = (actor && actor->IsPlayerRef()) || !base || base->IsUnique();
            return { known ? n : WithArticle(n), base && base->IsFemale() };
        }

        void Replace(std::string& a_text, std::string_view a_token, const std::string& a_with)
        {
            for (auto at = a_text.find(a_token); at != std::string::npos; at = a_text.find(a_token, at + a_with.size())) {
                a_text.replace(at, a_token.size(), a_with);
            }
        }

        // a_fixed: always the same variant, and nothing rather than a general one.
        std::string Sentence(const IdEntry& a_entry, bool a_fixed = false)
        {
            const auto        who  = Describe(a_entry.target);
            const std::string kind(kIdKindNames[static_cast<std::size_t>(a_entry.kind)]);
            std::string       text = a_entry.note;
            if (text.empty()) {
                const std::string              end = who.name.empty() ? ".unknown" : "";
                const std::vector<std::string>* variants = nullptr;
                for (const auto& key : { kind + "." + a_entry.cause + end, kind + end }) {
                    if (a_fixed && key == kind + end) break;
                    if (const auto it = g_sentences.find(key); it != g_sentences.end() && !it->second.empty()) {
                        variants = &it->second;
                        break;
                    }
                }
                if (!variants) return {};
                static std::mt19937 rng{ std::random_device{}() };
                text = a_fixed ? variants->front() : (*variants)[std::uniform_int_distribution<std::size_t>(0, variants->size() - 1)(rng)];
            }
            const auto other = Describe(a_entry.other);
            Replace(text, "{name}", who.name.empty() ? "someone" : who.name);
            Replace(text, "{other}", other.name.empty() ? "someone I loved" : other.name);
            Replace(text, "{he}", who.female ? "she" : "he");
            Replace(text, "{him}", who.female ? "her" : "him");
            Replace(text, "{his}", who.female ? "her" : "his");
            if (!text.empty()) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
            return text;
        }

        struct Job
        {
            PendingMemory pending;
            std::string   text, related;
            float         importance = 0.0f;
        };

        // Off the main thread: SkyrimNet computes an embedding for the text before it returns.
        int Send(const Job& a_job)
        {
            const auto& e       = a_job.pending.entry;
            const char* type    = e.kind == IdKind::Trauma ? "TRAUMA" : "RELATIONSHIP";
            const char* emotion = e.kind == IdKind::Bond ? "content" : e.kind == IdKind::Grudge ? "angry" : e.kind == IdKind::Grief ? "sad" : "traumatized";
            if (e.memoryId > 0) {
                if (!PublicUpdateMemory) return e.memoryId;
                const nlohmann::json change{ { "content", a_job.text }, { "importance", a_job.importance } };
                if (PublicUpdateMemory(e.memoryId, change.dump().c_str())) return e.memoryId;
            }
            const nlohmann::json tags{ "animus", kIdKindNames[static_cast<std::size_t>(e.kind)] };
            return PublicAddMemory(a_job.pending.actor, a_job.text.c_str(), a_job.importance, type, emotion, "", tags.dump().c_str(), a_job.related.c_str());
        }
    }

    void Load()
    {
        g_sentences.clear();
        std::error_code       ec;
        std::vector<fs::path> files;
        for (const auto& f : fs::directory_iterator(kFolder, ec)) {
            if (f.path().extension() == ".json") files.push_back(f.path());
        }
        std::ranges::sort(files);
        for (const auto& path : files) {
            try {
                std::ifstream in(path);
                const auto    j = nlohmann::json::parse(in);
                for (const auto& [key, list] : j.at("memories").items()) {
                    g_sentences[Normalize(key)] = list.get<std::vector<std::string>>();
                }
            } catch (const std::exception& e) {
                logger::error("Memories: {}: {}", path.string(), e.what());
            }
        }
        logger::info("Memories: {} kinds of sentence loaded.", g_sentences.size());
    }

    void Flush()
    {
        if (!IsConnected() || !Settings::Psyche().snMemories || !PublicAddMemory) return;
        if (!PublicIsMemorySystemReady || !PublicIsMemorySystemReady()) return;
        if (PublicGetTimelineState && PublicGetTimelineState() == 1) return;

        auto*            eng = Engine::GetSingleton();
        std::vector<Job> jobs;
        for (auto& p : eng->TakePendingMemories()) {
            Job job{ std::move(p) };
            job.text = Sentence(job.pending.entry);
            if (job.text.empty()) {
                eng->FinishMemory(job.pending, job.pending.entry.memoryId, true);
                continue;
            }
            job.importance = std::min(0.95f, 0.6f + 0.35f * job.pending.entry.strength);
            auto* target   = RE::TESForm::LookupByID<RE::Actor>(job.pending.entry.target);
            job.related    = target ? std::format("[{}]", target->GetFormID()) : "[]";
            logger::info("Memories: {:08X}: {}", job.pending.actor, job.text);
            jobs.push_back(std::move(job));
        }
        if (jobs.empty()) return;
        std::thread([jobs = std::move(jobs), load = g_load.load()] {
            for (const auto& job : jobs) {
                if (load != g_load) return;
                int id = 0;
                try {
                    id = Send(job);
                } catch (...) {
                }
                SKSE::GetTaskInterface()->AddTask([pending = job.pending, id, load] {
                    if (load == g_load) Engine::GetSingleton()->FinishMemory(pending, id, id > 0);
                });
            }
        }).detach();
    }

    void Revert() { ++g_load; }

    std::string Why(const Reason& a_reason, RE::FormID a_person)
    {
        IdEntry e;
        e.kind   = a_reason.weight < 0.0f ? IdKind::Grudge : IdKind::Bond;
        e.target = a_person;
        e.cause  = a_reason.cause == "rescued" && a_reason.count > 1 ? "rescuedagain" : a_reason.cause;
        e.note   = a_reason.note;
        e.other  = a_reason.other;
        return Sentence(e, true);
    }
}
