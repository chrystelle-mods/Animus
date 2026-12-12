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
