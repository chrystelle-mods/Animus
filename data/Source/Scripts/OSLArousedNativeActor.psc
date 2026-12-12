Scriptname OSLArousedNativeActor Hidden
{OSL Aroused's native akActor queries, answered in Papyrus.}

Form[] Function GetAllEquippedArmor(Actor akActor) global
    return AnimusLegacyArousal.WornArmor(akActor)
EndFunction

int[] Function GetActiveDeviceTypeIds(Actor akActor) global
    return AnimusLegacyArousal.NoInts()
EndFunction
