Scriptname Animus Hidden

; Animus — public Papyrus API (global natives). Categories are addressed by their config
; STRING (the category key, e.g. "Caffeine") — stable, ASCII, treated like a function name. No Forms and
; no master required. An unknown/typo'd name is a safe no-op (level 0 / not addicted). Player-only; no
; actor arg.
;
; Mod events (RegisterForModEvent), sent as SKSE mod-callback events. The category STRING rides in the
; string arg, so handlers stay master-free:
;   "Animus_OnUse"          (string asCategory, float afGained)   ; every use, any trigger source. sender = the item
;                                                             ; used, or None when a mod reported the use
;   "Animus_OnStageChanged" (string asCategory, float afStage)    ; new stage: 0 clean / 1 satisfied / 2 withdrawal
;   "Animus_OnCured"        (string asCategory, float afZero)
;   "Animus_OnAcuteStart"   (string asCategory, float afOne)      ; acute status turned ON (Drunk/High/Wired/…)
;   "Animus_OnAcuteEnd"     (string asCategory, float afZero)     ; acute status turned OFF
;   "Animus_OnBlackout"     (string asCategory, float afPotency)  ; the player passed out (blackout tier crossed).
;                                                             ; A general notification for any mod. Animus fades to
;                                                             ; black and (separately) STARTS the chosen
;                                                             ; scenario's quest, or runs the default fade +
;                                                             ; time-skip. This is NOT the scenario trigger —
;                                                             ; a scenario is driven by its own quest being
;                                                             ; started (a start-up-stage fragment), so it
;                                                             ; needs no event and no name.
;                                                             ; Cancel anything you have in progress here: the
;                                                             ; outcome starts about a second later.

; --- query ---
float    function GetLevel(string asCategory) global native            ; 0-100, applies lazy decay
int      function GetStage(string asCategory) global native            ; 0 clean, 1 satisfied, 2 withdrawal
bool     function IsAddicted(string asCategory) global native
bool     function IsInAcuteStatus(string asCategory) global native     ; any acute status active (trailing-window potency >= threshold)
bool     function IsIntoxicated(string asCategory) global native       ; acute active AND the effect is an inebriation one (carries AnimusIntoxicated)
float    function GetAcuteLevel(string asCategory) global native       ; current trailing-window potency sum
float    function GetAcutePercent(string asCategory) global native     ; % over the acute threshold (0 = at/below, 100 = 2x)
; asEffect here is an acute STATUS name, not a category: "Drunk" / "High" / "Stoned" / "Wired" (the shared
; effect library). True if that effect is applied to the player from ANY category (the cross-category
; complement to IsInAcuteStatus, which is per-category). Unknown name is a safe no-op (false).
bool     function IsAcuteEffectActive(string asEffect) global native
string[] function GetActiveAddictions() global native                  ; category names currently addicted

; --- mutate ---
float function NotifyUse(string asCategory, float afAmount) global native  ; relay a use (potency, 1 = a standard dose); returns new level
function AddLevel(string asCategory, float afAmount) global native         ; raw level nudge (no use-timestamp)
function SkipHours(float afHours) global native                             ; advance the game clock (main thread, via GameHour)
function Cure(string asCategory) global native                            ; level->0, effects off, fires Animus_OnCured
function CureAll() global native                                          ; cure EVERY category + strip all Animus spells/effects from the player (cleanup)
; --- blackout ---
bool function IsBlackoutActive() global native                            ; from the moment it fires until the fade / scenario quest ends
; Hold blackouts back while your event runs. False = one is already under way, so cancel your event.
; Expires after afSeconds of unpaused real time (0 = 60, max 300); call again to renew. Cleared on load.
; Only the player can black out; a block on an NPC always returns true.
bool function BlockBlackout(Actor akActor, string asModName, float afSeconds = 60.0) global native
function ReleaseBlackout(Actor akActor, string asModName) global native

; Sheathe, play the drink-potion idle, then return to the default idle. Any actor. The item itself is up to you.
function PlayDrinkIdle(Actor akActor) global native
; Skooma Whore patch: the player drinks a carried SW drug (SLSW_DrugsWOcure) with the drink idle.
function CompelSkoomaWhoreDrink() global native
; Skooma Whore patch: the player's den job, shown in SkyrimNet's prompts (animus_sw_job* decorators).
; afCut is the share of each payment the player keeps (0-1); aiGold is the player's share held by the den keeper.
function SkoomaWhoreJobStarted(Actor akEmployer, float afCut) global native
function SkoomaWhoreJobClient(int aiClients, int aiGold) global native
function SkoomaWhoreJobEnded() global native
; Radiant Prostitution patch: pushes the settings of Animus's Radiant Prostitution page into RP (new game, every load).
function RadiantProstitutionReady() global native
function SkoomingSkyrimEvent(string asKind, Actor akActor) global native  ; report, guard_arrest, enforcer_search/_arrest/_confiscate/_bribe
function SkoomingSkyrimSale(Actor akBuyer, Form akDrug) global native   ; Skooming Skyrim patch: the buyer takes the dose; addict ranks follow
; Radiant Prostitution patch: its state for SkyrimNet's prompts (animus_rp_* decorators).
; aiKind: 0 none, 1 serving at the inn, 2 free-roam, 3 home delivery, 4 military camp, 5 special job.
function RPJob(Actor akMadame, int aiKind, string asQuest) global native
function RPClient(Actor akClient) global native
function RPDebt(Actor akLender) global native          ; None when the debt is settled
function RPProgress() global native                    ; rank, clients and debt changed

function ResetWithdrawalTimer(string asCategory) global native            ; "Cure Hangover": clear the withdrawal clock (level unchanged)

; --- ongoing rate modifiers (blunt, script-owned — think Actor.ModActorValue: you apply it, you remove it).
;     asKind = "gain" (addiction gain per use) | "decay" (level decay speed) | "withdrawal" (withdrawal effect
;     strength). afPercent is a summed percent: gain 100 = fully blocked, decay 100 = +100% decay speed,
;     withdrawal 100 = fully muted; negative = a potentiator. Stacks with any keyword modifiers on the same
;     kind. Persisted in the co-save. A bad kind or unknown category is a safe no-op. For a self-clearing,
;     time-bound modifier, author a magic effect with the matching keyword instead (that's what MGEFs are for).
function AddModifier(string asCategory, string asKind, float afPercent) global native  ; add to the running offset; pass negative to undo
function ClearModifier(string asCategory, string asKind) global native                 ; hard-reset that offset to 0
float function GetModifier(string asCategory, string asKind) global native             ; current effective aggregate (keyword + script)

; ==========================================================================================================
; NPC model (personality, mood, acute state, Id, arousal). Every actor-keyed value is 0-100: 50 = average
; (facets, factors) or neutral (mood). Names are case-insensitive: "SocialBoldness", "alcohol", "grief".
; Mod events (sender = the actor): Animus_OnIdTriggered (kind),
; Animus_OnIdCreated (kind), Animus_OnStress (amount), Animus_OnUse (substance), Animus_OnAcuteStart (substance).
; Animus_OnOffscreenSex: NotifyOffscreenSex was called. sender = the victim, or None. string = everyone's FormID in
; hex, comma separated. To report a scene, call the function instead of sending this.
; ==========================================================================================================

; --- read ---
float function GetFacet(Actor akActor, string asFacet, bool abBaseline = false) global native
float function GetFactor(Actor akActor, string asFactor, bool abBaseline = false) global native   ; "H","E","X","A","C","O"
float function GetMood(Actor akActor, string asDimension) global native                           ; "pleasure","activation","dominance"
float function GetSexualityTrait(Actor akActor, string asTrait) global native                     ; "libido","men","women","monogamous",...
float function GetAttraction(Actor akActor, Actor akTarget) global native
float function GetInterest(Actor akActor, Actor akTarget) global native
float function GetSubstanceLevel(Actor akActor, string asSubstance) global native
bool  function IsActorIntoxicated(Actor akActor) global native
float function GetStress(Actor akActor) global native
bool  function IsTriggered(Actor akActor) global native
bool  function HasIdEntry(Actor akActor, string asKind, Form akTarget = None) global native
int   function GetIdEntryCount(Actor akActor) global native
string function GetIdKind(Actor akActor, int aiIndex) global native
Form  function GetIdTarget(Actor akActor, int aiIndex) global native
float function GetIdStrength(Actor akActor, int aiIndex) global native

; --- write ---
function NotifyActorUse(Actor akActor, string asSubstance, float afAmount) global native
; asType: attack, insult, gift, help, trade, theft, rescue, betrayal, scene, victim, pregnancy
function ReportEvent(string asType, Actor akSubject, Actor akCause = None, Form akLocation = None, float afStrength = 1.0) global native
; asMemory: your own sentence for the SkyrimNet memory, in the actor's own words ("She drugged my drink at the inn.").
; {name}, {he}, {him} and {his} stand for the target. Empty = one of Animus's.
function AddIdEntry(Actor akActor, string asKind, Form akTarget, float afStrength, string asVisibility = "private", string asMemory = "") global native
function AddAddictionEntry(Actor akActor, string asSubstance, float afStrength, string asVisibility = "private") global native
; How an NPC feels about a person, remembered with the reasons: -100 (hates them) to 100 (devoted), 0 neutral. The player
; has no feelings of their own (always 0). Grudges and bonds about a person (AddIdEntry) count here too, so GetIdEntryCount
; leaves those out.
; afWeight: under 15 is forgotten in weeks, over 40 never quite. asSentence: why, in the NPC's own words, up to 200
; characters, with {name}, {he}, {him} and {his} for the target. The same sentence again strengthens it.
; Animus_OnDispositionChanged (string: hates, dislikes, wary, neutral, likes, fond, devoted; number: the value) is sent
; when a new reason moves them from one to another.
float function GetDisposition(Actor akActor, Actor akTarget) global native
function AddDisposition(Actor akActor, Actor akTarget, float afWeight, string asSentence = "", string asVisibility = "private") global native
function NudgeMood(Actor akActor, float afPleasure, float afActivation, float afDominance) global native   ; -100..100 shifts
function AddStress(Actor akActor, float afAmount, Form akCue = None) global native                      ; 0-100; Animus decides if it becomes trauma
function TriggerCue(Actor akActor, Form akCue) global native

; --- arousal ---
float function GetArousal(Actor akActor) global native
float function GetRestingArousal(Actor akActor) global native               ; what arousal drifts back to: libido and the time since a climax
float function GetFrustration(Actor akActor) global native                  ; NPCs, 0-100: aroused, and a long time without release (0 for the player)
function AddArousal(Actor akActor, float afAmount) global native
function SetArousal(Actor akActor, float afValue) global native
function RegisterClimax(Actor akActor) global native
; Sex that no animation framework played, such as behind a fade to black. Pass everyone who took part, including the
; player if they did, and the victim if there was one. Call once per scene. Sends Animus_OnOffscreenSex, which OMania
; listens for, so don't call OMania's version too.
function NotifyOffscreenSex(Actor[] akActors, Actor akVictim = None) global native
function SetArousalLocked(Actor akActor, bool abLocked) global native
bool  function IsArousalLocked(Actor akActor) global native
function SetArousalGain(Actor akActor, float afGain) global native
float function GetArousalGain(Actor akActor) global native
function SetLibido(Actor akActor, float afLibido) global native
float function GetLibido(Actor akActor) global native
function SetExhibitionist(Actor akActor, bool abOn) global native
bool  function IsExhibitionist(Actor akActor) global native
function SetGenderPreference(Actor akActor, int aiPreference) global native   ; -1 none, 0 men, 1 women, 2 both
int   function GetGenderPreference(Actor akActor) global native
float function GetHoursSinceClimax(Actor akActor) global native
function SetArousalBlocked(Actor akActor, bool abBlocked) global native
bool  function IsArousalBlocked(Actor akActor) global native
; Named, timed arousal contributions, 0-100 units. aiFunc: 0 none, 1 decay, 2 linear, 3 sine, 4 delayed step;
; afParam in game days. Same semantics as SLO Aroused NG's dynamic effects.
function SetArousalEffect(Actor akActor, string asId, float afValue, int aiFunc, float afParam, float afLimit) global native
function ModArousalEffect(Actor akActor, string asId, float afModifier, float afLimit) global native
function ClearArousalEffect(Actor akActor, string asId) global native
float function GetArousalEffect(Actor akActor, string asId) global native
; Sex scenes, reported by the AnimusScenes quest. aiKind: 0 start or stage change, 1 climax (akActors are
; the actors who climaxed), 2 end. akVictims may hold None entries.
function ReportScene(string asSource, int aiThread, int aiKind, Actor[] akActors, Actor[] akVictims) global native
bool  function IsInScene(Actor akActor) global native
bool  function IsSceneVictim(Actor akActor) global native
