Scriptname OSLAroused_ModInterface Hidden
{OSL Aroused's mod interface, answered from Animus.}

int function GetVersion() global
    return 293
endfunction

function SetUseOSLArousalMode(bool val) global
endfunction

float function GetArousal(Actor target) global
    if !target
        return 0.0
    endif
    return Animus.GetArousal(target)
endfunction

float function GetArousalMultiplier(Actor target) global
    if !target
        return 0.0
    endif
    return Animus.GetArousalGain(target)
endfunction

float function GetExposure(Actor target) global
    return GetArousal(target)
endfunction

float function ModifyArousal(Actor target, float value, string reason = "unknown") global
    return AnimusLegacyArousal.ShiftArousal(target, value)
endfunction

float function SetArousal(Actor target, float value, string reason = "unknown") global
    return AnimusLegacyArousal.PlaceArousal(target, value)
endfunction

function ModifyArousalMultiple(Actor[] actorArray, float value, string reason = "unknown") global
    int i = actorArray.Length
    while i > 0
        i -= 1
        AnimusLegacyArousal.ShiftArousal(actorArray[i], value)
    endwhile
endfunction

float function SetArousalMultiplier(Actor target, float value, string reason = "unknown") global
    return AnimusLegacyArousal.PlaceGain(target, value)
endfunction

float function ModifyArousalMultiplier(Actor target, float value, string reason = "unknown") global
    if !target
        return 0.0
    endif
    return AnimusLegacyArousal.PlaceGain(target, Animus.GetArousalGain(target) + value)
endfunction

float function GetLibido(Actor target) global
    if !target
        return 0.0
    endif
    return Animus.GetLibido(target)
endfunction

float function ModifyLibido(Actor target, float value, string reason = "unknown") global
    if !target
        return 0.0
    endif
    return AnimusLegacyArousal.PlaceLibido(target, Animus.GetLibido(target) + value)
endfunction

function RegisterOrgasm(Actor target) global
    if target
        Animus.RegisterClimax(target)
    endif
endfunction

float function GetActorDaysSinceLastOrgasm(Actor target) global
    return AnimusLegacyArousal.DaysSinceClimax(target)
endfunction

bool Function IsActorArousalLocked(Actor akRef) global
    return akRef && Animus.IsArousalLocked(akRef)
endfunction

Function SetActorArousalLocked(Actor akRef, bool val = false) global
    if akRef
        Animus.SetArousalLocked(akRef, val)
    endif
endfunction

bool Function IsActorExhibitionist(Actor akRef) global
    return akRef && Animus.IsExhibitionist(akRef)
endfunction

Function SetActorExhibitionist(Actor akRef, bool val = false) global
    if akRef
        Animus.SetExhibitionist(akRef, val)
    endif
endfunction

float function GetSLADefaultExposureRate() global
    return AnimusLegacyArousal.DefaultExposureRate()
endfunction

function Log(string msg) global
    AnimusLegacyArousal.Log("OSLAroused_ModInterface", msg)
endfunction
