Scriptname OSLArousedNative Hidden
{OSL Aroused's native API, answered in Papyrus from Animus. No DLL binding: these are plain global functions.}

float function GetArousal(Actor akActor) global
    return OSLAroused_ModInterface.GetArousal(akActor)
endfunction

float[] function GetArousalMultiple(Actor[] actorArray) global
    float[] out = PapyrusUtil.FloatArray(actorArray.Length)
    int i = actorArray.Length
    while i > 0
        i -= 1
        out[i] = OSLAroused_ModInterface.GetArousal(actorArray[i])
    endwhile
    return out
endfunction

float function GetArousalNoSideEffects(Actor akActor) global
    return OSLAroused_ModInterface.GetArousal(akActor)
endfunction

float function SetArousal(Actor akActor, float value) global
    return AnimusLegacyArousal.PlaceArousal(akActor, value)
endfunction

function SetArousalMultiple(Actor[] actorArray, float value) global
    int i = actorArray.Length
    while i > 0
        i -= 1
        AnimusLegacyArousal.PlaceArousal(actorArray[i], value)
    endwhile
endfunction

float function ModifyArousal(Actor akActor, float value) global
    return AnimusLegacyArousal.ShiftArousal(akActor, value)
endfunction

function ModifyArousalMultiple(Actor[] actorArray, float value) global
    OSLAroused_ModInterface.ModifyArousalMultiple(actorArray, value)
endfunction

float function GetArousalMultiplier(Actor akActor) global
    return OSLAroused_ModInterface.GetArousalMultiplier(akActor)
endfunction

float function ModifyArousalMultiplier(Actor akActor, float value) global
    return OSLAroused_ModInterface.ModifyArousalMultiplier(akActor, value)
endfunction

float function SetArousalMultiplier(Actor akActor, float value) global
    return AnimusLegacyArousal.PlaceGain(akActor, value)
endfunction

float function GetLibido(Actor akActor) global
    return OSLAroused_ModInterface.GetLibido(akActor)
endfunction

float function SetLibido(Actor akActor, float newVal) global
    return AnimusLegacyArousal.PlaceLibido(akActor, newVal)
endfunction

float function ModifyLibido(Actor akActor, float modVal) global
    return OSLAroused_ModInterface.ModifyLibido(akActor, modVal)
endfunction

float function GetArousalBaseline(Actor akActor) global
    if !akActor
        return 0.0
    endif
    return Animus.GetVector(akActor, "arousal", None, true)
endfunction

float function GetExposure(Actor akActor) global
    return OSLAroused_ModInterface.GetArousal(akActor)
endfunction

float function GetActorTimeRate(Actor akActor) global
    return OSLAroused_ModInterface.GetLibido(akActor)
endfunction

float function SetActorTimeRate(Actor akActor, float val) global
    return AnimusLegacyArousal.PlaceLibido(akActor, val)
endfunction

float function ModifyActorTimeRate(Actor akActor, float val) global
    return OSLAroused_ModInterface.ModifyLibido(akActor, val)
endfunction

float function GetDaysSinceLastOrgasm(Actor akActor) global
    return AnimusLegacyArousal.DaysSinceClimax(akActor)
endfunction

Actor[] function GetLastScannedActors() global
    return AnimusLegacyArousal.NearbyActors()
endfunction

Actor function GetMostArousedActorInLocation() global
    return AnimusLegacyArousal.MostAroused()
endfunction

bool function IsActorNaked(Actor akActor) global
    return AnimusLegacyArousal.IsNaked(akActor)
endfunction

function RegisterSceneStart(bool bIsOStim, int sceneId, Actor[] participants) global
endfunction

function RemoveScene(bool bIsOstim, int sceneId) global
endfunction

function RegisterActorOrgasm(Actor actorRef) global
    OSLAroused_ModInterface.RegisterOrgasm(actorRef)
endfunction

bool function IsActorExhibitionist(Actor actorRef) global
    return OSLAroused_ModInterface.IsActorExhibitionist(actorRef)
endfunction

function SetActorExhibitionist(Actor actorRef, bool bIsExhibitionist) global
    OSLAroused_ModInterface.SetActorExhibitionist(actorRef, bIsExhibitionist)
endfunction

bool function IsActorArousalLocked(Actor actorRef) global
    return OSLAroused_ModInterface.IsActorArousalLocked(actorRef)
endfunction

function SetActorArousalLocked(Actor actorRef, bool bIsLocked) global
    OSLAroused_ModInterface.SetActorArousalLocked(actorRef, bIsLocked)
endfunction

function UpdatePlayerNudityCheck(bool enabled) global
endfunction

function UpdateHourlyNudityArousalModifier(float arousalMod) global
endfunction

function UpdateDefaultArousalMultiplier(float newMultiplier) global
endfunction

function UpdateHourlySceneParticipantArousalModifier(float arousalMod) global
endfunction

function UpdateHourlySceneViewerArousalModifier(float arousalMod) global
endfunction

bool function AddKeywordToForm(Form akForm, Keyword akKeyword) global
    if !akForm || !akKeyword
        return false
    endif
    PO3_SKSEFunctions.AddKeywordToForm(akForm, akKeyword)
    return true
endfunction

bool function RemoveKeywordFromForm(Form akForm, Keyword akKeyword) global
    if !akForm || !akKeyword
        return false
    endif
    return PO3_SKSEFunctions.RemoveKeywordOnForm(akForm, akKeyword)
endfunction

bool function GetArmorCountsAsClothing(Form armorForm) global
    return armorForm && StorageUtil.GetIntValue(armorForm, "AnimusLegacyCountsAsClothing", 0) == 1
endfunction

function SetArmorCountsAsClothing(Form armorForm, bool countsAsClothing) global
    if !armorForm
        return
    endif
    if countsAsClothing
        StorageUtil.SetIntValue(armorForm, "AnimusLegacyCountsAsClothing", 1)
    else
        StorageUtil.UnsetIntValue(armorForm, "AnimusLegacyCountsAsClothing")
    endif
endfunction

bool function FormHasKeywordString(Form akForm, string kwd) global
    return AnimusLegacyArousal.HasKeywordNamed(akForm, kwd)
endfunction

string[] function GetRegisteredKeywords() global
    return StorageUtil.StringListToArray(None, "AnimusLegacyKeywords")
endfunction

bool function RegisterNewKeyword(string kwd) global
    if kwd == "" || StorageUtil.StringListFind(None, "AnimusLegacyKeywords", kwd) >= 0
        return false
    endif
    StorageUtil.StringListAdd(None, "AnimusLegacyKeywords", kwd, false)
    return true
endfunction

float function GenerateRandomFloat(float min, float max) global
    return Utility.RandomFloat(min, max)
endfunction

float function ClampFloat(float val, float min, float max) global
    return AnimusLegacyArousal.ClampFloat(val, min, max)
endfunction

function DumpArousalData() global
endfunction

function ClearSecondaryArousalData() global
endfunction

function ClearAllArousalData() global
endfunction

bool function IsNaked(Actor akActor) global
    return AnimusLegacyArousal.IsNaked(akActor)
endfunction

bool function IsViewingNaked(Actor akActor) global
    return false
endfunction

bool function IsInScene(Actor akActor) global
    return AnimusLegacyArousal.InSexLabScene(akActor)
endfunction

bool function IsViewingScene(Actor akActor) global
    return false
endfunction

bool function IsWearingEroticArmor(Actor akActor) global
    Keyword erotic = Game.GetFormFromFile(0x08C7F6, "SexLabAroused.esm") as Keyword
    return akActor && erotic && akActor.WornHasKeyword(erotic)
endfunction

bool function IsWearingClothingOverride(Actor akActor) global
    if !akActor
        return false
    endif
    Form[] worn = AnimusLegacyArousal.WornArmor(akActor)
    int i = worn.Length
    while i > 0
        i -= 1
        if GetArmorCountsAsClothing(worn[i])
            return true
        endif
    endwhile
    return false
endfunction

float function WornDeviceBaselineGain(Actor akActor) global
    return 0.0
endfunction

float function GetANDNudityScore(Actor akActor) global
    return 0.0
endfunction

float[] function GetANDFactionContributions(Actor akActor) global
    return PapyrusUtil.FloatArray(0)
endfunction
