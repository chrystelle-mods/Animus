Scriptname slaConfigScr extends Quest
{SexLab Aroused's settings interface. Animus owns the arousal settings; these read fixed legacy defaults.}

Float Property DefaultExposureRate
    Float Function Get()
        return AnimusLegacyArousal.DefaultExposureRate()
    EndFunction
EndProperty

Float Property TimeRateHalfLife
    Float Function Get()
        return 2.0
    EndFunction
EndProperty

Int Property SexOveruseEffect
    Int Function Get()
        return 5
    EndFunction
EndProperty

Bool Property IsDesireSpell Auto

Int Function GetVersion()
    return 28
EndFunction
