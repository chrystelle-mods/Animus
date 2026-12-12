Scriptname slaMainScr extends Quest
{SexLab Aroused's main quest interface, answered from Animus. Animus scans and updates actors natively.}

slaConfigScr Property slaConfig Auto

Float Property updateFrequency = 120.0 Auto Hidden

function OnGameLoaded()
    if !slaConfig
        slaConfig = Game.GetFormFromFile(0x01C6E0, "SexLabAroused.esm") as slaConfigScr
    endif
endfunction

bool Function IsActorNaked(Actor akRef)
    return AnimusLegacyArousal.IsNaked(akRef)
EndFunction

Actor[] function getLoadedActors(int lockNum)
    return AnimusLegacyArousal.NearbyActors()
endFunction

bool function UnlockScan(int lockNum)
    return true
endfunction

int function IsAnimatingFemales()
    return 0
endfunction

function setUpdateFrequency(Float newFreq)
    updateFrequency = newFreq
endfunction

Function UpdateDesireSpell()
endFunction

; SLO Aroused NG main-quest calls
int function GetVersion()
    return 30400000
endfunction

function RegisterDynamicEffect(string id, string title, string description)
endfunction

float function GetDynamicEffectValueByName(Actor who, string effectId)
    return Animus.GetArousalEffect(who, effectId)
endfunction

function SetDynamicArousalEffect(Form whoF, string effectId, float initialValue, int functionId, float param, float limit)
    Animus.SetArousalEffect(whoF as Actor, effectId, initialValue, functionId, param, limit)
endfunction

function ModDynamicArousalEffect(Form whoF, string effectId, float modifier, float limit)
    Animus.ModArousalEffect(whoF as Actor, effectId, modifier, limit)
endfunction

function OnOrgasmEvent(Form whoF, float enjoyment)
    if whoF as Actor
        Animus.RegisterClimax(whoF as Actor)
    endif
endfunction

float function UpdateSingleActorArousal(Actor who)
    return Animus.GetArousal(who)
endfunction

float function ForceUpdateActor(Actor who)
    return Animus.GetArousal(who)
endfunction

bool function IsActorNakedExtended(Actor who)
    return IsActorNaked(who)
endfunction

bool function IsActorNakedVanilla(Actor who)
    return IsActorNaked(who)
endfunction
