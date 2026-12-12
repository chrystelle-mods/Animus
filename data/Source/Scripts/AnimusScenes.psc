Scriptname AnimusScenes extends Quest
{Reports OStim and SexLab scenes to Animus. Each framework's details are read by its own helper script,
which only runs when that framework is installed.}

bool sawSexLabOrgasm = false

Event OnInit()
    Register()
EndEvent

Function Register()
    RegisterForModEvent("ostim_thread_start", "OnOStimUpdate")
    RegisterForModEvent("ostim_thread_scenechanged", "OnOStimUpdate")
    RegisterForModEvent("ostim_actor_orgasm", "OnOStimClimax")
    RegisterForModEvent("ostim_thread_end", "OnOStimEnd")
    RegisterForModEvent("HookAnimationStart", "OnSexLabUpdate")
    RegisterForModEvent("HookStageStart", "OnSexLabUpdate")
    RegisterForModEvent("HookOrgasmStart", "OnSexLabOrgasmStart")
    RegisterForModEvent("SexLabOrgasm", "OnSexLabOrgasm")
    RegisterForModEvent("HookAnimationEnd", "OnSexLabEnd")
EndFunction

bool Function HasOStim()
    return Game.GetModByName("OStim.esp") != 255
EndFunction

bool Function HasSexLab()
    return Game.GetModByName("SexLab.esm") != 255
EndFunction

Event OnOStimUpdate(string asEvent, string asScene, float afThread, Form akSender)
    if HasOStim()
        AnimusSceneOStim.Report(afThread as int, 0)
    endif
EndEvent

Event OnOStimClimax(string asEvent, string asScene, float afThread, Form akSender)
    Actor who = akSender as Actor
    if who
        Actor[] one = new Actor[1]
        one[0] = who
        Animus.ReportScene("ostim", afThread as int, 1, one, new Actor[1])
    endif
EndEvent

Event OnOStimEnd(string asEvent, string asJson, float afThread, Form akSender)
    Animus.ReportScene("ostim", afThread as int, 2, new Actor[1], new Actor[1])
EndEvent

Event OnSexLabUpdate(int aiThread, bool abHasPlayer)
    if HasSexLab()
        AnimusSceneSexLab.Report(aiThread, 0)
    endif
EndEvent

; Classic SexLab sends only this; SexLab P+ and SLSO also send SexLabOrgasm per actor.
Event OnSexLabOrgasmStart(int aiThread, bool abHasPlayer)
    if HasSexLab() && !sawSexLabOrgasm
        AnimusSceneSexLab.Report(aiThread, 1)
    endif
EndEvent

Event OnSexLabOrgasm(Form akActor, int aiEnjoyment, int aiCount)
    sawSexLabOrgasm = true
    Actor who = akActor as Actor
    if who
        Actor[] one = new Actor[1]
        one[0] = who
        Animus.ReportScene("sexlab", -1, 1, one, new Actor[1])
    endif
EndEvent

Event OnSexLabEnd(int aiThread, bool abHasPlayer)
    Animus.ReportScene("sexlab", aiThread, 2, new Actor[1], new Actor[1])
EndEvent
