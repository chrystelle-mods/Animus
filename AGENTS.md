# Animus — notes for agents

You are probably here because someone is building a mod that should react to how NPCs feel, or that changes it.
This file explains what Animus does and how another mod should talk to it.

## What Animus does

1. **Gives every NPC a mind.** HEXACO personality, mood, stress and trauma, grief, grudges and bonds, sexuality,
   arousal and interest, and substance use with addiction and intoxication. All of it feeds named **vectors** (drink,
   gamble, aggression, flee, approach, arousal, seekout, avoid, help): how strongly an NPC is pulled toward each.
2. **Tracks the player's addictions** (the Addiction Framework curves), blackouts and the drunk / high faces.
3. **Sets world attitudes** (Amorous, Crude, Prudish, Irritable, Suspicious of outsiders, Judgemental, Nosy,
   Faithful, and Reverent / Fearful / Contemptuous toward the Dragonborn). Each setting multiplies what every NPC
   brings from personality and factions, so NPCs keep their differences.
4. **Writes it into SkyrimNet prompts** when SkyrimNet is installed. Without it, other mods read the same state
   through Papyrus, the C++ API and condition factions.

It is a native SKSE plugin (`Animus.dll`) plus `Animus.esm`. It also answers the SexLab Aroused / OSL Aroused
script APIs and ships `SexLabAroused.esm`.

## The API

[`data/Source/Scripts/Animus.psc`](data/Source/Scripts/Animus.psc) is the Papyrus API, with comments. The C++ API is
[`api/Animus_API.h`](api/Animus_API.h) (`Animus_RequestPluginAPI`). In short:

| Need | Use |
|---|---|
| Is Animus installed? | `SKSE.GetPluginVersion("Animus") > 0` |
| A personality value | `Animus.GetFacet(actor, "Patience")`, `Animus.GetFactor(actor, "H")` (0-100) |
| How they feel | `Animus.GetMood(actor, "pleasure")`, `GetStress`, `IsTriggered` |
| How strongly they want to do something | `Animus.GetVector(actor, "drink")`, or toward someone `GetVector(actor, "approach", target)` |
| React when a pull gets strong | `Animus.WatchVector("drink", 80.0)` + mod event `Animus_OnVectorCrossed` |
| Attraction and interest | `Animus.GetAttraction(actor, target)`, `GetInterest(actor, target)` |
| Arousal | `Animus.GetArousal`, `AddArousal`, `RegisterClimax` |
| Report a drink or drug | `Animus.NotifyActorUse(actor, "alcohol", 1.0)`; the player's uses arrive as `Animus_OnUse` |
| Something that happened to an NPC | `Animus.ReportEvent`, `AddStress`, `NudgeMood`, `AddIdEntry` (a lasting feeling with a sentence) |
| A scene from your framework | `Animus.ReportScene` |
| Keep blackouts away during your event | `Animus.BlockBlackout(actor, "MyMod", 60.0)` / `ReleaseBlackout` |

Mod events (sender = the actor): `Animus_OnVectorCrossed`, `Animus_OnIdCreated`, `Animus_OnIdTriggered`,
`Animus_OnStress`, `Animus_OnUse`, `Animus_OnAcuteStart`, `Animus_OnOffscreenSex`.

## Condition factions

For dialogue, AI packages, scenes and OAR, condition on `GetFactionRank` with no Papyrus at all. Animus keeps the
ranks current on NPCs near the player (every 1.5 s, about 20 at a time); ranks are 0-100.

| Faction (Animus.esm) | FormID | Rank |
|---|---|---|
| `AnimusVectorDrink` … `AnimusVectorArousal` | 0xEC8-0xECD | drink, gamble, aggression, flee, approach, arousal |
| `AnimusMoodPleasure`, `AnimusMoodActivation`, `AnimusMoodDominance` | 0xECE-0xED0 | mood, 50 = neutral |
| `AnimusStress` | 0xED1 | stress |
| `AnimusIntoxication` | 0xED7 | highest intoxication, the player included |
| `AnimusAttitudeReverent` | 0xEDA | respect and awe toward the player |
| `AnimusAttitudeFearful` | 0xEDB | fear of the player |
| `AnimusAttitudeContemptuous` | 0xEDC | contempt or resentment toward the player |

The three Dragonborn attitudes come from the player's fame (main quest, thane titles, guild leadership, the war, level) and vice
(public addictions, intoxication, bounty in the NPC's hold), bent by the NPC's personality and loyalties and
scaled by the player's settings. An unknown, sober player is held in none of them.

## SkyrimNet

Prompt submodules in `data/SKSE/Plugins/SkyrimNet/external/chrystelle.animus/`: `0450_animus_state` (mood, Id,
intoxication, pulls) and `0460_animus_attitudes` (how the NPC talks). Decorators for your own prompts and action
gates: `animus_state_text`, `animus_visible_text`, `animus_pulls`, `animus_inline`, `animus_attitudes_text`,
`animus_vector_<name>`, `animus_facet_<facet>`, `animus_stress`, `animus_arousal`, `animus_intoxicated`,
`animus_pleasure` / `_activation` / `_dominance`, `animus_reverent`, `animus_fearful`, `animus_contemptuous`.

## Rules of thumb

- **Report, don't overwrite.** Tell Animus what happened (a use, a scare, a scene) and let it work out mood and
  stress. Setting values directly fights its own model.
- **Arousal belongs to the arousal mod when one is installed** (OSL Aroused or SLO Aroused NG loads after Animus and
  owns it). Animus's arousal calls still work and pass through.
- **Lasting feelings go through `AddIdEntry`** with a sentence; Animus writes the SkyrimNet memory.
- **Attitudes are the player's choice.** Read them through the factions and decorators; don't change the settings.

## Data files (no code)

All in `Data/SKSE/Plugins/Animus/`; files load alphabetically and a later entry wins.

- `Substances/*.json`, `*.json` categories: what counts as alcohol, skooma, and so on.
- `Vectors/*.json`: each vector's inputs and weights (`facet.X`, `mood.X`, `acute.X`, `id.kind:substance`,
  `target.X`, `player.X`, `bias`). `target.outsider`, `target.reverent`, `target.fearful`, `target.contemptuous`
  and `player.fearful` come from the attitudes.
- `NPCs/*.json`, `Overrides/*.json`: personality for named NPCs.
- `Attitudes/*.json`: attitude wording. Keys are `attitude.flavor` (`amorous.lewd`, `fearful.wary` …); a value is a
  string, or bands `low` / `medium` / `high`, each a string or `{ "bold": ..., "shy": ... }`. `{name}` is the
  speaker, `{target}` who it's aimed at. Ship a file to re-voice a flavor.

## Source map

| File | What |
|---|---|
| `src/Psyche/Engine.cpp` | the NPC model: facets, mood, substances, stress, Id, arousal, attraction, vectors |
| `src/Psyche/Personality.cpp` | personality data layers and record-derived values |
| `src/Psyche/Attitudes.cpp` | world attitudes, fame and vice, attitude wording |
| `src/Psyche/Runtime.cpp` | event sinks, the tick, condition factions |
| `src/Psyche/Inspector.cpp` | the Attitudes, Sexuality, SkyrimNet, Inspect and World Events pages |
| `src/SkyrimNet/Bridge.cpp` | decorators and prose for SkyrimNet |
| `src/Psyche/PapyrusPsyche.cpp`, `src/Papyrus.cpp` | the natives behind `Animus.psc` |
| `src/Addiction.cpp` | the player's addiction curves |
| `src/Settings.cpp` | `Animus/Settings.json` |
