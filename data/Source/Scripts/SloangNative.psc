Scriptname SloangNative Hidden
{SLO Aroused NG's script API, answered from Animus.}

int function GetVersion() global
    return 30400000
endFunction

int function FuncNone() global
    return 0
endFunction

int function FuncDecay() global
    return 1
endFunction

int function FuncLinear() global
    return 2
endFunction

int function FuncSine() global
    return 3
endFunction

int function FuncDelayedStep() global
    return 4
endFunction

float function GetArousal(Actor who) global
    if !who
        return 0.0
    endif
    return Animus.GetArousal(who)
endFunction

int function GetArousalInt(Actor who) global
    if !who
        return 0
    endif
    return AnimusLegacyArousal.ClampFloat(Animus.GetArousal(who), 0.0, 100.0) as int
endFunction

float function GetExposure(Actor who) global
    return GetArousal(who)
endFunction

float function ModArousal(Actor who, float modifier) global
    if !who
        return 0.0
    endif
    Animus.AddArousal(who, modifier)
    return Animus.GetArousal(who)
endFunction

float function SetArousal(Actor who, float value) global
    if !who
        return 0.0
    endif
    Animus.SetArousal(who, value)
    return Animus.GetArousal(who)
endFunction

function AddFlatEffect(Actor who, string effectId, float amount) global
    if who
        Animus.SetArousalEffect(who, effectId, amount, 0, 0.0, 0.0)
    endif
endFunction

function AddDecayingEffect(Actor who, string effectId, float amount, float halveEveryHours) global
    if who
        Animus.SetArousalEffect(who, effectId, amount, 1, halveEveryHours / 24.0, 0.0)
    endif
endFunction

function AddLinearEffect(Actor who, string effectId, float startAmount, float ratePerHour, float cap) global
    if who
        Animus.SetArousalEffect(who, effectId, startAmount, 2, ratePerHour * 24.0, cap)
    endif
endFunction

function AddDelayedEffect(Actor who, string effectId, float amount, float delayHours) global
    if who
        Animus.SetArousalEffect(who, effectId, 0.0, 4, delayHours / 24.0, amount)
    endif
endFunction

function ClearDynamicEffect(Actor who, string effectId) global
    if who
        Animus.ClearArousalEffect(who, effectId)
    endif
endFunction

bool function HasDynamicEffect(Actor who, string effectId) global
    return GetDynamicEffectValue(who, effectId) != 0.0
endFunction

float function GetDynamicEffectValue(Actor who, string effectId) global
    if !who
        return 0.0
    endif
    return Animus.GetArousalEffect(who, effectId)
endFunction

function SetDynamicEffect(Actor who, string effectId, float initialValue, int functionId, float param, float limit) global
    if who
        Animus.SetArousalEffect(who, effectId, initialValue, functionId, param, limit)
    endif
endFunction

function ModDynamicEffect(Actor who, string effectId, float modifier, float limit) global
    if who
        Animus.ModArousalEffect(who, effectId, modifier, limit)
    endif
endFunction

bool function IsActorNaked(Actor who) global
    return who && AnimusLegacyArousal.IsNaked(who)
endFunction

bool function IsActorExhibitionist(Actor who) global
    return who && Animus.IsExhibitionist(who)
endFunction

function SetActorExhibitionist(Actor who, bool isExhibitionist) global
    if who
        Animus.SetExhibitionist(who, isExhibitionist)
    endif
endFunction

bool function IsArousalLocked(Actor who) global
    return who && Animus.IsArousalLocked(who)
endFunction

function SetArousalLocked(Actor who, bool isLocked) global
    if who
        Animus.SetArousalLocked(who, isLocked)
    endif
endFunction

bool function IsArousalBlocked(Actor who) global
    return who && Animus.IsArousalBlocked(who)
endFunction

function SetArousalBlocked(Actor who, bool isBlocked) global
    if who
        Animus.SetArousalBlocked(who, isBlocked)
    endif
endFunction

int function GetGenderPreference(Actor who) global
    slaFrameworkScr fw = _Framework()
    if !who || !fw
        return -1
    endif
    return fw.GetGenderPreference(who)
endFunction

function SetGenderPreference(Actor who, int gender) global
    slaFrameworkScr fw = _Framework()
    if who && fw
        fw.SetGenderPreference(who, gender)
    endif
endFunction

float function GetDaysSinceLastOrgasm(Actor who) global
    if !who
        return 0.0
    endif
    return AnimusLegacyArousal.DaysSinceClimax(who)
endFunction

function UpdateOrgasmDate(Actor who) global
    if who
        Animus.RegisterClimax(who)
    endif
endFunction

function Orgasm(Actor who, float enjoyment) global
    if who
        Animus.RegisterClimax(who)
    endif
endFunction

slaMainScr function _Main() global
    return Game.GetFormFromFile(0x042D62, "SexLabAroused.esm") as slaMainScr
endFunction

slaFrameworkScr function _Framework() global
    return Game.GetFormFromFile(0x04290F, "SexLabAroused.esm") as slaFrameworkScr
endFunction
