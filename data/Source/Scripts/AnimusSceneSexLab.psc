Scriptname AnimusSceneSexLab Hidden
{Reads a SexLab thread for AnimusScenes.}

Function Report(int aiThread, int aiKind) global
    SexLabFramework sl = SexLabUtil.GetAPI()
    if !sl
        return
    endif
    sslThreadController thread = sl.GetController(aiThread)
    if !thread
        return
    endif
    Actor[] actors = thread.Positions
    if !actors || actors.Length == 0
        return
    endif
    Actor[] victims = new Actor[8]
    int i = 0
    while i < actors.Length && i < 8
        if thread.IsVictim(actors[i])
            victims[i] = actors[i]
        endif
        i += 1
    endwhile
    Animus.ReportScene("sexlab", aiThread, aiKind, actors, victims)
EndFunction
