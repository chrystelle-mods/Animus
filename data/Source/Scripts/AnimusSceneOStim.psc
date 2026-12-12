Scriptname AnimusSceneOStim Hidden
{Reads an OStim thread for AnimusScenes.}

; A scene is non-consensual when the thread or scene is tagged aggressive, or a position is tagged as the
; aggressor. Victims are the positions not tagged dominant or aggressor; when no position is tagged, the
; first position (where OStim sorts the dominant actors) is the aggressor.
Function Report(int aiThread, int aiKind) global
    Actor[] actors = OThread.GetActors(aiThread)
    if !actors || actors.Length == 0
        return
    endif
    string sceneId = OThread.GetScene(aiThread)
    bool aggressive = OMetadata.HasSceneTag(sceneId, "aggressive") || OThread.HasMetadata(aiThread, "aggressive")
    string[] meta = OThread.GetMetadata(aiThread)
    int m = meta.Length
    while m > 0 && !aggressive
        m -= 1
        if StringUtil.Find(meta[m], "aggress") >= 0 || StringUtil.Find(meta[m], "noncon") >= 0
            aggressive = true
        endif
    endwhile
    bool tagged = false
    int i = actors.Length
    while i > 0
        i -= 1
        if OMetadata.HasActorTag(sceneId, i, "aggressor")
            aggressive = true
            tagged = true
        elseif OMetadata.HasActorTag(sceneId, i, "dominant")
            tagged = true
        endif
    endwhile
    Actor[] victims = new Actor[8]
    if aggressive && actors.Length > 1
        i = 0
        while i < actors.Length && i < 8
            if tagged
                if !OMetadata.HasActorTag(sceneId, i, "aggressor") && !OMetadata.HasActorTag(sceneId, i, "dominant")
                    victims[i] = actors[i]
                endif
            elseif i > 0
                victims[i] = actors[i]
            endif
            i += 1
        endwhile
    endif
    Animus.ReportScene("ostim", aiThread, aiKind, actors, victims)
EndFunction
