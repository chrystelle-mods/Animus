Scriptname slaFrameworkScr extends Quest
{SexLab Aroused's framework interface, answered from Animus.}

Faction Property slaArousal Auto
Faction Property slaExposure Auto

slaMainScr Property slaMain Auto
slaConfigScr Property slaConfig Auto

bool Property IsOSLArousedStub = true Auto

Int Property slaArousalCap = 100 AutoReadOnly

Event OnInit()
    OnGameLoaded()
EndEvent

function OnGameLoaded()
    if slaMain
        slaMain.OnGameLoaded()
    endif
    RegisterLegacyEvents()
endfunction

function RegisterLegacyEvents()
    if self == Game.GetFormFromFile(0x04290F, "SexLabAroused.esm") as Quest
        RegisterForModEvent("slaUpdateExposure", "ModifyExposure")
        RegisterForModEvent("slaSetArousalEffect", "OnSetArousalEffect")
        RegisterForModEvent("slaModArousalEffect", "OnModArousalEffect")
        RegisterForModEvent("slaOrgasm", "OnOrgasmEvent")
    endif
endfunction

; Reports SLO Aroused NG 3.4 so mods that check the version use SloangNative, which Animus also answers.
Int Function GetVersion()
    return 30400000
EndFunction

int Function GetActorArousal(Actor akRef)
    if !akRef
        return -2
    endif
    return Animus.GetArousal(akRef) as int
EndFunction

Actor Function GetMostArousedActorInLocation()
    return AnimusLegacyArousal.MostAroused()
EndFunction

int Function GetActorExposure(Actor akRef)
    if !akRef
        return -2
    endif
    return Animus.GetArousal(akRef) as int
EndFunction

float Function GetActorExposureRate(Actor akRef)
    if !akRef
        return -2.0
    endif
    return Animus.GetArousalGain(akRef) * AnimusLegacyArousal.DefaultExposureRate()
EndFunction

Float Function GetActorTimeRate(Actor akRef)
    if !akRef
        return -2.0
    endif
    return Animus.GetLibido(akRef)
EndFunction

Float Function SetActorTimeRate(Actor akRef, Float val)
    return AnimusLegacyArousal.PlaceLibido(akRef, val)
EndFunction

Float Function UpdateActorTimeRate(Actor akRef, Float val)
    if !akRef
        return 0.0
    endif
    return AnimusLegacyArousal.PlaceLibido(akRef, Animus.GetLibido(akRef) + val)
EndFunction

Int Function UpdateActorExposure(Actor act, Int modVal, String debugMsg = "")
    return AnimusLegacyArousal.ShiftArousal(act, modVal as float) as int
EndFunction

Int Function SetActorExposure(Actor akRef, Int val)
    return AnimusLegacyArousal.PlaceArousal(akRef, val as float) as int
EndFunction

Float Function SetActorExposureRate(Actor akRef, Float val)
    float rate = AnimusLegacyArousal.DefaultExposureRate()
    return AnimusLegacyArousal.PlaceGain(akRef, val / rate) * rate
EndFunction

float function UpdateActorExposureRate(Actor akRef, float val)
    if !akRef
        return 0.0
    endif
    float rate = AnimusLegacyArousal.DefaultExposureRate()
    return AnimusLegacyArousal.PlaceGain(akRef, Animus.GetArousalGain(akRef) + val / rate) * rate
endfunction

function OnActorNakedUpdated(Actor act, bool newNaked)
    Faction naked = Game.GetFormFromFile(0x077F87, "SexLabAroused.esm") as Faction
    if act && naked
        if newNaked
            act.SetFactionRank(naked, 0)
        else
            act.SetFactionRank(naked, -2)
        endif
    endif
endfunction

Event ModifyExposure(Form actForm, float val)
    AnimusLegacyArousal.ShiftArousal(actForm as Actor, val)
EndEvent

Function UpdateActorOrgasmDate(Actor akRef)
    if akRef
        Animus.RegisterClimax(akRef)
    endif
EndFunction

Float Function GetActorDaysSinceLastOrgasm(Actor akRef)
    return AnimusLegacyArousal.DaysSinceClimax(akRef)
EndFunction

Int Function GetActorHoursSinceLastSex(Actor akRef)
    if !akRef
        return -2
    endif
    return Animus.GetHoursSinceClimax(akRef) as int
EndFunction

bool Function IsActorArousalLocked(Actor akRef)
    return akRef && Animus.IsArousalLocked(akRef)
EndFunction

function SetActorArousalLocked(Actor akRef, bool val = false)
    if akRef
        Animus.SetArousalLocked(akRef, val)
    endif
endfunction

bool Function IsActorExhibitionist(Actor akRef)
    return akRef && Animus.IsExhibitionist(akRef)
endfunction

Function SetActorExhibitionist(Actor akRef, bool val = false)
    if akRef
        Animus.SetExhibitionist(akRef, val)
    endif
endfunction

bool Function IsActorArousalBlocked(Actor akRef)
    return akRef && Animus.IsArousalBlocked(akRef)
EndFunction

Function SetActorArousalBlocked(Actor akRef, Bool isBlocked)
    if akRef
        Animus.SetArousalBlocked(akRef, isBlocked)
    endif
EndFunction

Function UpdateDynamicExhibitionist(Actor who, Int threshold)
EndFunction

Float Function GetActorDaysSinceLastRape(Actor who)
    return 9999.0
EndFunction

; Named arousal effects (SLO Aroused NG)
float function GetDynamicEffectValue(Actor who, string effectId)
    return Animus.GetArousalEffect(who, effectId)
endfunction

function SetDynamicArousalEffect(Actor who, string effectId, float initialValue, int functionId, float param, float limit)
    Animus.SetArousalEffect(who, effectId, initialValue, functionId, param, limit)
endfunction

function ModDynamicArousalEffect(Form who, string effectId, float modifier, float limit)
    Animus.ModArousalEffect(who as Actor, effectId, modifier, limit)
endfunction

Event OnSetArousalEffect(Form who, string effectId, float initialValue, int functionId, float param, float limit)
    Animus.SetArousalEffect(who as Actor, effectId, initialValue, functionId, param, limit)
EndEvent

Event OnModArousalEffect(Form who, string effectId, float modifier, float limit)
    Animus.ModArousalEffect(who as Actor, effectId, modifier, limit)
EndEvent

Event OnOrgasmEvent(Form who, float enjoyment)
    if who as Actor
        Animus.RegisterClimax(who as Actor)
    endif
EndEvent

; Schlongs of Skyrim erection, from arousal
Function UpdateSOSPosition(Actor who, Int actorArousal)
    if !who || AnimusLegacyArousal.InScene(who)
        return
    endif
    int position = -1
    if actorArousal >= 90
        position = 9
    elseif actorArousal >= 50
        position = (actorArousal - 50) / 5
    endif
    HandleErection(who, position)
EndFunction

Function HandleErection(Actor who, Int position)
    if !who
        return
    endif
    if position < 0
        Debug.SendAnimationEvent(who, "SOSFlaccid")
    else
        Debug.SendAnimationEvent(who, "SOSBend" + position)
    endif
EndFunction

; 0 male, 1 female, 2 both; forConfig = 3 when no preference was set for this actor
Int Function GetGenderPreference(Actor akRef, Bool forConfig = False)
    if !akRef
        return -2
    endif
    if forConfig && !HasPreferenceOverride(akRef)
        return 3
    endif
    return Animus.GetGenderPreference(akRef)
EndFunction

Function SetGenderPreference(Actor akRef, Int gender)
    if !akRef
        return
    endif
    if gender < 0 || gender > 2
        Animus.SetGenderPreference(akRef, -1)
        StorageUtil.UnsetIntValue(akRef, "AnimusLegacyGenderPreferenceSet")
    else
        Animus.SetGenderPreference(akRef, gender)
        StorageUtil.SetIntValue(akRef, "AnimusLegacyGenderPreferenceSet", 1)
    endif
endfunction

bool function HasPreferenceOverride(Actor akRef)
    return StorageUtil.GetIntValue(akRef, "AnimusLegacyGenderPreferenceSet", 0) == 1
endfunction

function Log(string msg) global
    AnimusLegacyArousal.Log("slaFrameworkScr", msg)
endfunction
