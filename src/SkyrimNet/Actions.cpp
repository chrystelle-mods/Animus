#include "SkyrimNet/Actions.h"

#include "Addiction.h"
#include "DrinkIdle.h"
#include "Psyche/Definitions.h"
#include "Psyche/Engine.h"
#include "Psyche/Runtime.h"
#include "Settings.h"
#include "SkyrimNet/Bridge.h"
#include "SkyrimNet/PublicAPI.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>
#include <mutex>
#include <set>

namespace Animus::SkyrimNet::Actions
{
    using namespace Animus::Psyche;

    namespace
    {
        constexpr std::uint32_t kRecord        = 'PSAC';
        constexpr std::uint32_t kVersion       = 2;
        constexpr float         kUseCooldown   = 2.0f / 24.0f;  // game days
        constexpr float         kPullThreshold = 70.0f;         // where a drink pull starts showing in prompts
        constexpr float         kGiverReach    = 1000.0f;
        constexpr float         kMerchantReach = 1500.0f;
        constexpr const char*   kCategory      = "animus_substances";

        std::mutex                      g_lock;
        std::map<RE::FormID, float>     g_lastUse;   // actor -> game days
        std::vector<std::pair<RE::ActorHandle, RE::FormID>> g_expected;  // uses already counted, cast event to skip
        std::map<RE::FormID, std::string> g_carried;  // decorator text, refreshed on the main thread

        constexpr float kAskCooldown    = 1.0f;  // game days between requests from one NPC
        constexpr float kRefuseCooldown = 3.0f;  // after the player says no
        std::map<RE::FormID, float> g_askAllowedAt;  // actor -> game days when they may ask again

        float Now()
        {
            auto* cal = RE::Calendar::GetSingleton();
            return cal ? cal->GetCurrentGameTime() : 0.0f;
        }

        std::string Lower(std::string a_s)
        {
            std::ranges::transform(a_s, a_s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return a_s;
        }

        bool Contains(const std::string& a_hay, const std::string& a_needle)
        {
            return !a_needle.empty() && Lower(a_hay).find(Lower(a_needle)) != std::string::npos;
        }

        std::string Name(RE::TESObjectREFR* a_ref)
        {
            std::string n = a_ref ? a_ref->GetDisplayFullName() : "";
            return n.empty() ? "Someone" : n;
        }

        // The substance an item belongs to, the way Runtime::OnConsume reads it, or "".
        std::string SubstanceOf(RE::AlchemyItem* a_item)
        {
            auto* defs = Definitions::GetSingleton();
            if (const auto* sub = defs->SubstanceForItem(a_item)) return sub->name;
            if (a_item && a_item->data.addictionItem) {
                const auto name = Normalize(AddictionManager::GetSingleton()->NameForKey(a_item->data.addictionItem->GetFormID()));
                if (defs->FindSubstance(name)) return name;
            }
            return {};
        }

        // Substances an item can belong to: a keyword, or a player category with consumables.
        std::vector<std::string> UsableSubstances()
        {
            std::vector<std::string> out;
            auto*                    defs = Definitions::GetSingleton();
            const auto               cats = AddictionManager::GetSingleton()->ActiveCategoryNames();
            for (const auto& name : defs->SubstanceNames()) {
                const auto* sub = defs->FindSubstance(name);
                const bool  cat = std::ranges::any_of(cats, [&](const std::string& c) { return Normalize(c) == name; });
                if (sub && (sub->keyword || cat)) out.push_back(name);
            }
            return out;
        }

        struct Found
        {
            RE::AlchemyItem* item  = nullptr;
            std::int32_t     count = 0;
        };

        Found FindItem(RE::TESObjectREFR* a_ref, const std::string& a_substance, const std::string& a_name)
        {
            Found best;
            if (!a_ref) return best;
            auto inv = a_ref->GetInventory([](RE::TESBoundObject& a_obj) { return a_obj.Is(RE::FormType::AlchemyItem); });
            for (auto& [obj, entry] : inv) {
                auto* alch = obj ? obj->As<RE::AlchemyItem>() : nullptr;
                if (!alch || entry.first <= 0 || SubstanceOf(alch) != a_substance) continue;
                if (!a_name.empty() && Contains(alch->GetName(), a_name)) return { alch, entry.first };
                if (!best.item) best = { alch, entry.first };
            }
            return best;
        }

        // Cannabis Skyrim's smoking animations, picked from the item's name, when either Cannabis mod is loaded.
        const char* SmokeEvent(RE::AlchemyItem* a_item, bool a_female)
        {
            static const bool has = [] {
                auto* dh = RE::TESDataHandler::GetSingleton();
                return dh && (dh->LookupLoadedModByName("Cannabis.esp") || dh->LookupLoadedModByName("Cannabis - animations.esp") ||
                              dh->LookupLoadedLightModByName("Cannabis - animations.esp"));
            }();
            if (!has || !a_item) return nullptr;
            const std::string n = Lower(a_item->GetName());
            if (n.find("joint") != std::string::npos) return "CannabisSmokeJoint";
            if (n.find("blunt") != std::string::npos) return "CannabisSmokeBlunt";
            if (n.find("dragonbong") != std::string::npos || n.find("dragon bong") != std::string::npos) return "CannabisSmokeDragonBong";
            if (n.find("gourd pipe") != std::string::npos) return "CannabisSmokeGourdpipe";
            if (n.find("longpipe") != std::string::npos) return a_female ? "CannabisSmokeLongpipeBoneFemale" : "CannabisSmokeLongpipeBone";
            return nullptr;
        }

        void Say(RE::Actor* a_actor, const std::string& a_line)
        {
            if (Settings::Psyche().snShortLivedEvents) {
                Nudge(a_actor, std::format("animus_use_{:08X}", a_actor->GetFormID()), a_line, 120000);
            } else {
                StateChange(a_actor, a_line);
            }
            logger::info("Actions: {}", a_line);
        }

        // Uses the item: effects on the actor, the use counted once, the item gone, the animation.
        std::string Use(RE::Actor* a_actor, RE::AlchemyItem* a_item)
        {
            {
                std::scoped_lock lk(g_lock);
                g_lastUse[a_actor->GetFormID()] = Now();
                g_expected.emplace_back(a_actor->GetHandle(), a_item->GetFormID());
                if (g_expected.size() > 32) g_expected.erase(g_expected.begin());
            }
            Runtime::OnConsume(a_actor, a_item);
            if (auto* caster = a_actor->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant)) {
                caster->CastSpellImmediate(a_item, false, a_actor, 1.0f, false, 0.0f, nullptr);
            }
            a_actor->RemoveItem(a_item, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            auto*       base   = a_actor->GetActorBase();
            const char* smoke  = SmokeEvent(a_item, base && base->IsFemale());
            DrinkIdle::Play(a_actor, smoke ? smoke : "IdleDrinkPotion", smoke ? 15.0f : 6.0f);
            return smoke ? "smoked" : "drank";
        }

        RE::Actor* NearbyByName(RE::Actor* a_near, const std::string& a_name, float a_reach)
        {
            if (a_name.empty()) return nullptr;
            auto* pl = RE::ProcessLists::GetSingleton();
            if (!pl) return nullptr;
            for (auto& h : pl->highActorHandles) {
                auto a = h.get();
                if (a && a.get() != a_near && !a->IsDead() && Lower(a->GetDisplayFullName()) == Lower(a_name) &&
                    a->GetPosition().GetDistance(a_near->GetPosition()) <= a_reach) {
                    return a.get();
                }
            }
            return nullptr;
        }

        bool Pay(RE::Actor* a_buyer, RE::Actor* a_seller, std::int32_t a_price)
        {
            if (Settings::Psyche().snOnTheHouse || a_price <= 0) return true;
            if (a_buyer->GetGoldAmount() < a_price) return false;
            auto* gold = RE::TESForm::LookupByID<RE::TESBoundObject>(0xF);
            if (!gold) return false;
            a_buyer->RemoveItem(gold, a_price, RE::ITEM_REMOVE_REASON::kRemove, nullptr, a_seller);
            return true;
        }

        // A merchant within reach whose stock (their merchant chest or their own pockets) holds the substance.
        RE::Actor* NearbyMerchant(RE::Actor* a_near, const std::string& a_substance, const std::string& a_name,
                                  RE::TESObjectREFR*& a_stock, Found& a_found)
        {
            auto* pl = RE::ProcessLists::GetSingleton();
            if (!pl) return nullptr;
            for (auto& h : pl->highActorHandles) {
                auto a = h.get();
                if (!a || a.get() == a_near || a->IsDead() || a->IsInCombat()) continue;
                auto* faction = a->GetVendorFaction();
                if (!faction || a->GetPosition().GetDistance(a_near->GetPosition()) > kMerchantReach) continue;
                for (RE::TESObjectREFR* stock : { static_cast<RE::TESObjectREFR*>(faction->vendorData.merchantContainer),
                                                  static_cast<RE::TESObjectREFR*>(a.get()) }) {
                    if (!stock) continue;
                    if (auto f = FindItem(stock, a_substance, a_name); f.item) {
                        a_stock = stock;
                        a_found = f;
                        return a.get();
                    }
                }
            }
            return nullptr;
        }

        // ---- asking the player, through a Magelight page (Data/Magelight/Animus/views/request) ----
        class MLCallback : public RE::BSScript::IStackCallbackFunctor
        {
        public:
            explicit MLCallback(std::function<void(RE::BSScript::Variable)> a_fn) : _fn(std::move(a_fn)) {}
            void operator()(RE::BSScript::Variable a_result) override { _fn(a_result); }
            void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

        private:
            std::function<void(RE::BSScript::Variable)> _fn;
        };

        template <class... Args>
        void ML(const char* a_fn, std::function<void(RE::BSScript::Variable)> a_then, Args&&... a_args)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm) return;
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
            if (a_then) {
                cb = RE::make_smart<MLCallback>([a_then](RE::BSScript::Variable v) {
                    SKSE::GetTaskInterface()->AddTask([a_then, v] { a_then(v); });
                });
            }
            auto* args = RE::MakeFunctionArguments(std::forward<Args>(a_args)...);
            vm->DispatchStaticCall("Magelight", a_fn, args, cb);
        }

        struct Request
        {
            bool                      active = false;
            std::string               token;
            std::int32_t              view = 0;
            std::function<void(bool)> then;
        };
        Request g_request;  // main thread

        bool MagelightLoaded()
        {
            static const bool loaded = REX::W32::GetModuleHandleW(L"Magelight.dll") != nullptr;
            return loaded;
        }

        bool CanAskPlayer(RE::Actor* a_actor)
        {
            if (!Settings::Psyche().snAskPlayer || !MagelightLoaded() || g_request.active) return false;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || player->GetPosition().GetDistance(a_actor->GetPosition()) > kGiverReach) return false;
            std::scoped_lock lk(g_lock);
            const auto       it = g_askAllowedAt.find(a_actor->GetFormID());
            return it == g_askAllowedAt.end() || Now() >= it->second;
        }

        bool NamesPlayer(const std::string& a_from)
        {
            if (a_from.empty()) return false;
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto f = Lower(a_from);
            return f == "player" || f == "you" || (player && f == Lower(player->GetDisplayFullName()));
        }

        void CloseRequest()
        {
            if (g_request.view) {
                ML("ReleaseUIMode", nullptr, RE::BSFixedString("Animus"));
                ML("ShowView", nullptr, std::int32_t(g_request.view), false);
            }
            g_request.active = false;
            g_request.token.clear();
        }

        void Answer(bool a_yes)
        {
            if (!g_request.active) return;
            auto then = g_request.then;
            CloseRequest();
            if (then) then(a_yes);
        }

        // The player answers a yes/no on the request page; a_then runs on the main thread with the answer.
        void Prompt(const std::string& a_body, const char* a_yes, const char* a_no, std::function<void(bool)> a_then)
        {
            g_request = { true, std::format("a{}", std::rand()), 0, std::move(a_then) };
            const std::string token = g_request.token;
            const nlohmann::json arg = { { "token", token }, { "body", a_body }, { "yes", a_yes }, { "no", a_no } };
            auto fail = [token](const char* a_why) {
                if (g_request.active && g_request.token == token) {
                    logger::info("Actions: request prompt not shown ({}).", a_why);
                    g_request.active = false;
                }
            };
            ML("RegisterMod", [=](RE::BSScript::Variable) {
                ML("FindView", [=](RE::BSScript::Variable v) {
                    const auto view = v.IsInt() ? v.GetSInt() : 0;
                    if (!view || g_request.token != token) return fail("no view");
                    g_request.view = view;
                    ML("RegisterListener", [=](RE::BSScript::Variable) {
                        ML("Call", nullptr, std::int32_t(view), RE::BSFixedString("animusShow"), RE::BSFixedString(arg.dump()));
                        ML("ShowView", nullptr, std::int32_t(view), true);
                        ML("RequestUIMode", [=](RE::BSScript::Variable ok) {
                            if (!(ok.IsBool() && ok.GetBool())) {
                                ML("ShowView", nullptr, std::int32_t(view), false);
                                fail("UI mode refused");
                            }
                        }, std::int32_t(view), true);
                    }, std::int32_t(view), RE::BSFixedString("AnimusChoice"));
                }, RE::BSFixedString("Animus"), RE::BSFixedString("request"));
            }, RE::BSFixedString("Animus"), RE::BSFixedString("Animus"));
        }

        void AskPlayerFor(RE::Actor* a_npc, const std::string& a_substance, const std::string& a_item)
        {
            {
                std::scoped_lock lk(g_lock);
                g_askAllowedAt[a_npc->GetFormID()] = Now() + kAskCooldown;
            }
            const std::string body = std::format("{} asks you for {}.", Name(a_npc), a_item.empty() ? "some " + a_substance : a_item);
            Prompt(body, "Give", "Refuse", [h = a_npc->GetHandle(), a_substance, a_item](bool a_give) {
                auto  holder = h.get();
                auto* npc    = holder.get();
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!npc || !player || npc->IsDead()) return;
                const std::string who = Name(npc), you = Name(player);
                if (!a_give) {
                    {
                        std::scoped_lock lk(g_lock);
                        g_askAllowedAt[npc->GetFormID()] = Now() + kRefuseCooldown;
                    }
                    Say(npc, std::format("{} refused to give {} any {}.", you, who, a_substance));
                    return;
                }
                auto f = FindItem(player, a_substance, a_item);
                if (!f.item) {
                    Say(npc, std::format("{} had no {} to give {}.", you, a_substance, who));
                    return;
                }
                player->RemoveItem(f.item, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, nullptr, npc);
                const auto verb = Use(npc, f.item);
                Say(npc, std::format("{} gave {} {}, and {} {} it.", you, who, f.item->GetName(), who, verb));
            });
        }

        class ChoiceSink : public RE::BSTEventSink<SKSE::ModCallbackEvent>
        {
        public:
            static ChoiceSink* Get() { static ChoiceSink s; return &s; }
            RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
            {
                if (!a_event) return RE::BSEventNotifyControl::kContinue;
                const std::string name = a_event->eventName.c_str();
                const std::string arg  = a_event->strArg.c_str();
                const auto        view = static_cast<std::int32_t>(a_event->numArg);
                if (name == "Magelight_JS_AnimusChoice") {
                    SKSE::GetTaskInterface()->AddTask([arg] {
                        const auto bar = arg.find('|');
                        if (bar == std::string::npos || !g_request.active || arg.substr(0, bar) != g_request.token) return;
                        Answer(arg.substr(bar + 1) == "give");
                    });
                } else if (name == "Magelight_UIModeExited" || name == "Magelight_ViewDestroyed" || name == "Magelight_RenderDead") {
                    SKSE::GetTaskInterface()->AddTask([view] {
                        if (g_request.active && g_request.view && view == g_request.view) Answer(false);
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void Execute(RE::ActorHandle a_handle, std::string a_substance, std::string a_item, std::string a_from)
        {
            auto  holder = a_handle.get();
            auto* actor  = holder.get();
            if (!actor || actor->IsDead()) return;
            const std::string who = Name(actor);

            // 1. A named NPC hands one over, or sells it if they trade.
            if (auto* giver = NearbyByName(actor, a_from, kGiverReach); giver && !giver->IsPlayerRef()) {
                if (auto f = FindItem(giver, a_substance, a_item); f.item) {
                    if (giver->GetVendorFaction()) {
                        const auto price = f.item->GetGoldValue();
                        if (!Pay(actor, giver, price)) {
                            Say(actor, std::format("{} wanted to buy {} from {} but couldn't afford it.", who, f.item->GetName(), Name(giver)));
                            return;
                        }
                        giver->RemoveItem(f.item, 1, RE::ITEM_REMOVE_REASON::kSelling, nullptr, actor);
                        const auto verb = Use(actor, f.item);
                        Say(actor, std::format("{} bought {} from {} and {} it.", who, f.item->GetName(), Name(giver), verb));
                    } else {
                        giver->RemoveItem(f.item, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, nullptr, actor);
                        const auto verb = Use(actor, f.item);
                        Say(actor, std::format("{} gave {} {}, and {} {} it.", Name(giver), who, f.item->GetName(), who, verb));
                    }
                    return;
                }
            }

            // 2. The player, when named: asked through the request page.
            if (NamesPlayer(a_from) && CanAskPlayer(actor)) {
                AskPlayerFor(actor, a_substance, a_item);
                return;
            }

            // 3. Their own.
            if (auto f = FindItem(actor, a_substance, a_item); f.item) {
                const auto verb = Use(actor, f.item);
                Say(actor, std::format("{} {} {}.", who, verb, f.item->GetName()));
                return;
            }

            // 4. A nearby merchant.
            if (Settings::Psyche().snBuying) {
                RE::TESObjectREFR* stock = nullptr;
                Found              f;
                if (auto* seller = NearbyMerchant(actor, a_substance, a_item, stock, f)) {
                    if (!Pay(actor, seller, f.item->GetGoldValue())) {
                        Say(actor, std::format("{} wanted to buy {} from {} but couldn't afford it.", who, f.item->GetName(), Name(seller)));
                        return;
                    }
                    stock->RemoveItem(f.item, 1, RE::ITEM_REMOVE_REASON::kSelling, nullptr, actor);
                    const auto verb = Use(actor, f.item);
                    Say(actor, std::format("{} bought {} from {} and {} it.", who, f.item->GetName(), Name(seller), verb));
                    return;
                }
            }

            Say(actor, std::format("{} looked for some {} but had none.", who, a_substance));
        }

        void ExecuteOffer(RE::ActorHandle a_handle, std::string a_substance, std::string a_item, std::string a_to)
        {
            auto  holder = a_handle.get();
            auto* actor  = holder.get();
            if (!actor || actor->IsDead()) return;
            const std::string who = Name(actor);
            auto              f   = FindItem(actor, a_substance, a_item);
            if (!f.item) {
                Say(actor, std::format("{} wanted to share some {} but had none.", who, a_substance));
                return;
            }
            {
                std::scoped_lock lk(g_lock);
                g_lastUse[actor->GetFormID()] = Now();
            }
            if (a_to.empty() || NamesPlayer(a_to)) {
                if (!CanAskPlayer(actor)) return;
                {
                    std::scoped_lock lk(g_lock);
                    g_askAllowedAt[actor->GetFormID()] = Now() + kAskCooldown;
                }
                RE::AlchemyItem* item = f.item;
                Prompt(std::format("{} offers you {}.", who, item->GetName()), "Accept", "Decline",
                       [h = actor->GetHandle(), item](bool a_accept) {
                           auto  holder = h.get();
                           auto* npc    = holder.get();
                           auto* player = RE::PlayerCharacter::GetSingleton();
                           if (!npc || !player || npc->IsDead()) return;
                           const std::string you = Name(player), from = Name(npc);
                           if (!a_accept) {
                               {
                                   std::scoped_lock lk(g_lock);
                                   g_askAllowedAt[npc->GetFormID()] = Now() + kRefuseCooldown;
                               }
                               Say(npc, std::format("{} declined the {} {} offered.", you, item->GetName(), from));
                               return;
                           }
                           if (!FindItem(npc, SubstanceOf(item), item->GetName()).item) return;
                           npc->RemoveItem(item, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, nullptr, player);
                           Say(npc, std::format("{} accepted {} from {}.", you, item->GetName(), from));
                       });
                return;
            }
            auto* target = NearbyByName(actor, a_to, kGiverReach);
            if (!target || target->IsPlayerRef() || IsChildActor(target)) return;
            actor->RemoveItem(f.item, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, nullptr, target);
            const auto verb = Use(target, f.item);
            Say(actor, std::format("{} shared {} with {}, and {} {} it.", who, f.item->GetName(), Name(target), Name(target), verb));
        }

        bool CarriesAny(RE::Actor* a_actor)
        {
            std::scoped_lock lk(g_lock);
            return g_carried.contains(a_actor->GetFormID());
        }

        // The model sometimes copies the schema's shape and nests the values under "properties".
        nlohmann::json Params(const std::string& a_params)
        {
            auto j = nlohmann::json::parse(a_params);
            if (auto p = j.find("properties"); p != j.end() && p->is_object() && !j.contains("substance")) return *p;
            return j;
        }

        bool BasicEligible(RE::Actor* a_actor)
        {
            if (!a_actor || a_actor->IsPlayerRef() || a_actor->IsDead() || a_actor->IsInCombat()) return false;
            if (!Settings::Psyche().snSubstanceActions || IsChildActor(a_actor)) return false;
            if (PublicIsActorBusy && PublicIsActorBusy(a_actor->GetFormID())) return false;
            std::scoped_lock lk(g_lock);
            const auto       it = g_lastUse.find(a_actor->GetFormID());
            return it == g_lastUse.end() || Now() - it->second >= kUseCooldown;
        }

        bool OfferEligible(RE::Actor* a_actor) { return BasicEligible(a_actor) && CarriesAny(a_actor); }

        // Someone with a pull, an addiction, or something on hand can take it.
        bool Eligible(RE::Actor* a_actor)
        {
            if (!BasicEligible(a_actor)) return false;
            if (CarriesAny(a_actor)) return true;
            auto* eng = Engine::GetSingleton();
            if (eng->Vector(a_actor, "drink") >= kPullThreshold) return true;
            for (const auto& e : eng->IdEntries(a_actor)) {
                if (e.kind == IdKind::Addiction && e.strength > 0.3f) return true;
            }
            return false;
        }
    }

    void Register()
    {
        if (!PublicRegisterCPPAction || !PublicRegisterCPPSubCategory) {
            logger::info("Actions: this SkyrimNet has no C++ actions; substance actions are off.");
            return;
        }
        const auto subs = UsableSubstances();
        if (subs.empty()) return;
        if (auto* src = SKSE::GetModCallbackEventSource()) src->AddEventSink(ChoiceSink::Get());

        const char* triggers = "dialogue,dialogue_player_text,dialogue_player_stt";
        PublicRegisterCPPSubCategory(kCategory, "Drinking, smoking or taking something: alcohol, skooma and the like.",
                                     [](RE::Actor* a) { return Eligible(a) || OfferEligible(a); }, triggers, 50, "{}", kCategory, "", "");

        nlohmann::json schema = {
            { "type", "object" },
            { "properties",
              { { "substance", { { "type", "string" }, { "enum", subs }, { "description", "What they want." } } },
                { "item", { { "type", "string" }, { "description", "A particular item by name, e.g. Nord Mead. Optional." } } },
                { "from", { { "type", "string" }, { "description", "The name of a nearby person to get it from. Optional." } } } } },
            { "required", nlohmann::json::array({ "substance" }) }
        };
        const bool ok = PublicRegisterCPPAction(
            "animus_use_substance",
            "Use only when {{ npc.name }} wants a drink, a smoke or another substance right now: they take one they carry, "
            "get one from the named person (they may ask the player), or buy one from a merchant nearby. Not for food.",
            Eligible,
            [](RE::Actor* a_actor, std::string a_params) {
                if (!a_actor) return false;
                std::string sub, item, from;
                try {
                    const auto j = Params(a_params);
                    sub  = Normalize(j.value("substance", ""));
                    item = j.value("item", "");
                    from = j.value("from", "");
                } catch (...) {
                    return false;
                }
                if (sub.empty()) return false;
                SKSE::GetTaskInterface()->AddTask([h = a_actor->GetHandle(), sub, item, from] { Execute(h, sub, item, from); });
                return true;
            },
            triggers, "CPP_NESTED_ACTION", 50, schema.dump(), kCategory, "", "");
        logger::info("Actions: animus_use_substance registered ({}) for {} substance(s).", ok ? "ok" : "failed", subs.size());

        nlohmann::json offerSchema = {
            { "type", "object" },
            { "properties",
              { { "substance", { { "type", "string" }, { "enum", subs }, { "description", "What they share." } } },
                { "item", { { "type", "string" }, { "description", "A particular item they carry, by name. Optional." } } },
                { "to", { { "type", "string" }, { "description", "Who they offer it to: a nearby person's name, or player." } } } } },
            { "required", nlohmann::json::array({ "substance", "to" }) }
        };
        const bool ok2 = PublicRegisterCPPAction(
            "animus_offer_substance",
            "Use only when {{ npc.name }} offers someone a drink, a smoke or another substance they carry, to share it. "
            "The player can accept or decline.",
            OfferEligible,
            [](RE::Actor* a_actor, std::string a_params) {
                if (!a_actor) return false;
                std::string sub, item, to;
                try {
                    const auto j = Params(a_params);
                    sub  = Normalize(j.value("substance", ""));
                    item = j.value("item", "");
                    to   = j.value("to", "");
                } catch (...) {
                    return false;
                }
                if (sub.empty()) return false;
                SKSE::GetTaskInterface()->AddTask([h = a_actor->GetHandle(), sub, item, to] { ExecuteOffer(h, sub, item, to); });
                return true;
            },
            triggers, "CPP_NESTED_ACTION", 50, offerSchema.dump(), kCategory, "", "");
        logger::info("Actions: animus_offer_substance registered ({}).", ok2 ? "ok" : "failed");
    }

    std::string Carried(RE::Actor* a_actor)
    {
        if (!a_actor) return {};
        std::scoped_lock lk(g_lock);
        const auto       it = g_carried.find(a_actor->GetFormID());
        return it == g_carried.end() ? std::string() : it->second;
    }

    namespace
    {
        std::string CarriedNow(RE::Actor* a_actor)
        {
        std::map<std::string, std::vector<std::string>> bySub;
        auto inv = a_actor->GetInventory([](RE::TESBoundObject& a_obj) { return a_obj.Is(RE::FormType::AlchemyItem); });
        for (auto& [obj, entry] : inv) {
            auto* alch = obj ? obj->As<RE::AlchemyItem>() : nullptr;
            if (!alch || entry.first <= 0) continue;
            const auto sub = SubstanceOf(alch);
            if (sub.empty()) continue;
            bySub[sub].push_back(entry.first > 1 ? std::format("{} ({})", alch->GetName(), entry.first) : alch->GetName());
        }
        std::string out;
        for (const auto& [sub, items] : bySub) {
            out += "- " + sub + ": ";
            for (std::size_t i = 0; i < items.size(); ++i) out += (i ? ", " : "") + items[i];
            out += "\n";
        }
        return out;
        }
    }

    void Refresh()
    {
        std::map<RE::FormID, std::string> fresh;
        if (auto* pl = RE::ProcessLists::GetSingleton()) {
            for (auto& h : pl->highActorHandles) {
                if (auto a = h.get(); a && !a->IsDead()) {
                    if (auto text = CarriedNow(a.get()); !text.empty()) fresh[a->GetFormID()] = std::move(text);
                }
            }
        }
        std::scoped_lock lk(g_lock);
        g_carried = std::move(fresh);
    }

    bool TakeExpectedUse(RE::Actor* a_actor, RE::AlchemyItem* a_item)
    {
        if (!a_actor || !a_item) return false;
        std::scoped_lock lk(g_lock);
        const auto       it = std::ranges::find_if(g_expected, [&](const auto& e) {
            return e.first == a_actor->GetHandle() && e.second == a_item->GetFormID();
        });
        if (it == g_expected.end()) return false;
        g_expected.erase(it);
        return true;
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        std::scoped_lock lk(g_lock);
        if (!a_intfc->OpenRecord(kRecord, kVersion)) return;
        for (const auto* m : { &g_lastUse, &g_askAllowedAt }) {
            a_intfc->WriteRecordData(static_cast<std::uint32_t>(m->size()));
            for (const auto& [id, t] : *m) {
                a_intfc->WriteRecordData(id);
                a_intfc->WriteRecordData(t);
            }
        }
    }

    bool LoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version)
    {
        if (a_type != kRecord) return false;
        if (a_version != kVersion) return true;
        std::scoped_lock lk(g_lock);
        for (auto* m : { &g_lastUse, &g_askAllowedAt }) {
            std::uint32_t n = 0;
            a_intfc->ReadRecordData(n);
            for (std::uint32_t i = 0; i < n; ++i) {
                RE::FormID id = 0, resolved = 0;
                float      t  = 0.0f;
                if (!a_intfc->ReadRecordData(id) || !a_intfc->ReadRecordData(t)) return true;
                if (a_intfc->ResolveFormID(id, resolved)) (*m)[resolved] = t;
            }
        }
        return true;
    }

    void Revert()
    {
        std::scoped_lock lk(g_lock);
        g_lastUse.clear();
        g_expected.clear();
        g_askAllowedAt.clear();
        g_request = {};
    }
}
