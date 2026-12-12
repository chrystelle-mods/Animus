Scriptname OSLArousedNativeConfig Hidden
{OSL Aroused's native settings API. Animus owns its own arousal settings, so setters are accepted and
ignored and getters return neutral values.}

function SetMinLibidoValue(bool bPlayerVal, float newVal) global
endfunction

function SetArousalChangeRate(float newVal) global
endfunction

function SetLibidoChangeRate(float newVal) global
endfunction

function SetSceneParticipantBaseline(float newVal) global
endfunction

function SetSceneViewingBaseline(float newVal) global
endfunction

function SetSceneVictimGainsArousal(bool newVal) global
endfunction

function SetBeingNudeBaseline(float newVal) global
endfunction

function SetViewingNudeBaseline(float newVal) global
endfunction

function SetEroticArmorBaseline(float newVal, Keyword eroticKeyword) global
endfunction

float function GetEroticArmorBaseline(Keyword eroticKeyword) global
    return 0.0
endfunction

function SetDeviceTypesBaseline1(float belt, float collar, float legCuffs, float armCuffs, float bra, float gag, float piercingsNipple, float piercingsVaginal, float blindfold, float harness) global
endfunction

function SetDeviceTypesBaseline2(float plugVag, float plugAnal, float corset, float boots, float gloves, float hood, float suit, float heavyBondage, float bondageMittens) global
endfunction

function SetDeviceTypeBaseline(int deviceTypeId, float newVal) global
endfunction

bool function IsInOSLMode() global
    return true
endfunction

function SetInOSLMode(bool newVal) global
endfunction

function SetSLATimeRateHalfLife(float newVal) global
endfunction

function SetSLADefaultExposureRate(float newVal) global
endfunction

float function GetUpdateIntervalRealTimeSeconds() global
    return 120.0
endfunction

function SetSleepArousalGain(float newVal) global
endfunction

float function GetSleepArousalGain() global
    return 0.0
endfunction

function SetSpectatorArousalGain(float newVal) global
endfunction

float function GetSpectatorArousalGain() global
    return 0.0
endfunction

function SetSOSIntegrationEnabled(bool enabled) global
endfunction

function SetUseANDIntegration(bool enabled) global
endfunction

bool function GetUseANDIntegration() global
    return false
endfunction

bool function IsANDIntegrationEnabled() global
    return false
endfunction

function SetANDFactionBaseline(int factionIndex, float value) global
endfunction

float function GetANDFactionBaseline(int factionIndex) global
    return 0.0
endfunction

String function RoundFloat(float value, int decimals) global
    return AnimusLegacyArousal.Round(value, decimals)
endfunction
