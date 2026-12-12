;BEGIN FRAGMENT CODE - Do not edit anything between this and the end comment
;NEXT FRAGMENT INDEX 3
Scriptname QF_AnimusWakeUpInJailQuest_01 Extends Quest Hidden

;BEGIN FRAGMENT Fragment_1
Function Fragment_1()
;BEGIN CODE
Actor player = Game.GetPlayer()

; Animus only starts this quest. Everything the player sees is up to the scenario, starting with the fade.
player.PlayIdle(StaggerStart)
FadeToBlackImod.Apply()
Utility.Wait(2.5) ; let the fade finish
FadeToBlackImod.PopTo(FadeToBlackHoldImod) ; keep the screen black

; move the player while the screen is black
Faction crime = GetHoldCrimeFaction(player)
If (crime)
    crime.SendPlayerToJail(true, true)  ; gear goes to the evidence chest
EndIf

; fade back in to a first-person get-up
Game.DisablePlayerControls(abLooking = true, abCamSwitch = true)
Game.ForceFirstPerson()
FadeToBlackHoldImod.PopTo(SleepyTimeFadeIn)
FadeToBlackHoldImod.Remove()
player.PlayIdle(Idle_1stPersonWoozyGetUpFromBed)
Utility.Wait(3.0)
Game.EnablePlayerControls()
Self.Stop()  ; required: no other blackout can happen while this quest is running
;END CODE
EndFunction
;END FRAGMENT

;END FRAGMENT CODE - Do not edit anything between this and the begin comment

; The jail of the hold the player is in, or Whiterun's if that can't be told.
Faction Function GetHoldCrimeFaction(Actor akPlayer)
    Location loc = akPlayer.GetCurrentLocation()
    int guard = 0
    While (loc && guard < 25)
        If (loc == WhiterunHoldLocation)
            Return CrimeFactionWhiterun
        ElseIf (loc == HaafingarHoldLocation)
            Return CrimeFactionHaafingar
        ElseIf (loc == FalkreathHoldLocation)
            Return CrimeFactionFalkreath
        ElseIf (loc == HjaalmarchHoldLocation)
            Return CrimeFactionHjaalmarch
        ElseIf (loc == PaleHoldLocation)
            Return CrimeFactionPale
        ElseIf (loc == RiftHoldLocation)
            Return CrimeFactionRift
        ElseIf (loc == WinterholdHoldLocation)
            Return CrimeFactionWinterhold
        ElseIf (loc == EastmarchHoldLocation)
            Return CrimeFactionEastmarch
        ElseIf (loc == ReachHoldLocation)
            Return CrimeFactionReach
        EndIf
        loc = loc.GetParent()
        guard += 1
    EndWhile
    Return CrimeFactionWhiterun
EndFunction

; Each property is named after its EditorID, so Auto-Fill in the Creation Kit fills them all.
Location Property WhiterunHoldLocation   Auto
Location Property HaafingarHoldLocation  Auto
Location Property FalkreathHoldLocation  Auto
Location Property HjaalmarchHoldLocation Auto
Location Property PaleHoldLocation       Auto
Location Property RiftHoldLocation       Auto
Location Property WinterholdHoldLocation Auto
Location Property EastmarchHoldLocation  Auto
Location Property ReachHoldLocation      Auto

Faction Property CrimeFactionWhiterun    Auto
Faction Property CrimeFactionHaafingar   Auto
Faction Property CrimeFactionFalkreath   Auto
Faction Property CrimeFactionHjaalmarch  Auto
Faction Property CrimeFactionPale        Auto
Faction Property CrimeFactionRift        Auto
Faction Property CrimeFactionWinterhold  Auto
Faction Property CrimeFactionEastmarch   Auto
Faction Property CrimeFactionReach       Auto

ImageSpaceModifier Property FadeToBlackImod  Auto
ImageSpaceModifier Property FadeToBlackHoldImod  Auto
ImageSpaceModifier Property SleepyTimeFadeIn              Auto
Idle Property Idle_1stPersonWoozyGetUpFromBed Auto
Idle Property StaggerStart  Auto
