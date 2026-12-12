Scriptname AnimusLegacyArousal Hidden
{Shared helpers for the SexLab Aroused / OSL Aroused interface scripts answered from Animus.}

float function DefaultExposureRate() global
    return 2.0
endfunction

float function DaysSinceClimax(Actor akActor) global
    if !akActor
        return 0.0
    endif
    return Animus.GetHoursSinceClimax(akActor) / 24.0
endfunction

float function ShiftArousal(Actor akActor, float afAmount) global
    if !akActor
        return 0.0
    endif
    Animus.AddArousal(akActor, afAmount)
    return Animus.GetArousal(akActor)
endfunction

float function PlaceArousal(Actor akActor, float afValue) global
    if !akActor
        return 0.0
    endif
    Animus.SetArousal(akActor, afValue)
    return Animus.GetArousal(akActor)
endfunction

float function PlaceGain(Actor akActor, float afGain) global
    if !akActor
        return 0.0
    endif
    if afGain < 0.0
        afGain = 0.0
    endif
    Animus.SetArousalGain(akActor, afGain)
    return Animus.GetArousalGain(akActor)
endfunction

float function PlaceLibido(Actor akActor, float afLibido) global
    if !akActor
        return 0.0
    endif
    Animus.SetLibido(akActor, ClampFloat(afLibido, 0.0, 100.0))
    return Animus.GetLibido(akActor)
endfunction

float function ClampFloat(float afValue, float afMin, float afMax) global
    if afValue < afMin
        return afMin
    elseif afValue > afMax
        return afMax
    endif
    return afValue
endfunction

FormList function NakedArmorList() global
    return Game.GetFormFromFile(0x08CD5C, "SexLabAroused.esm") as FormList
endfunction

bool function IsNaked(Actor akActor) global
    if !akActor
        return false
    endif
    Form body = akActor.GetWornForm(0x00000004)
    if !body
        return true
    endif
    FormList naked = NakedArmorList()
    return naked && naked.HasForm(body)
endfunction

Actor[] function CellActors() global native
Form[] function WornArmor(Actor akActor) global native
float[] function NoFloats() global native
int[] function NoInts() global native
bool function HasGenderPreference(Actor akActor) global native
bool function IsClothing(Form akArmor) global native
function SetClothing(Form akArmor, bool abOn) global native
string[] function GetKeywords() global native
bool function AddKeyword(string asName) global native

Actor function MostAroused() global
    Actor player = Game.GetPlayer()
    Actor[] near = CellActors()
    Actor best = None
    float bestValue = -1.0
    int i = near.Length
    while i > 0
        i -= 1
        Actor a = near[i]
        if a && a != player && !a.IsDead() && !a.IsChild()
            float v = Animus.GetArousal(a)
            if v > bestValue
                bestValue = v
                best = a
            endif
        endif
    endwhile
    return best
endfunction

bool function InScene(Actor akActor) global
    if !akActor
        return false
    endif
    if Animus.IsInScene(akActor)
        return true
    endif
    Faction animating = Game.GetFormFromFile(0x00E50F, "SexLab.esm") as Faction
    return animating && akActor.IsInFaction(animating)
endfunction

bool function HasKeywordNamed(Form akForm, string asKeyword) global
    if !akForm || asKeyword == ""
        return false
    endif
    int i = akForm.GetNumKeywords()
    while i > 0
        i -= 1
        Keyword k = akForm.GetNthKeyword(i)
        if k && k.GetString() == asKeyword
            return true
        endif
    endwhile
    return false
endfunction

string function Round(float afValue, int aiDecimals) global
    if aiDecimals <= 0
        return Math.Floor(afValue + 0.5) as string
    endif
    float scale = Math.Pow(10.0, aiDecimals as float)
    bool negative = afValue < 0.0
    int scaled = Math.Floor(Math.abs(afValue) * scale + 0.5)
    int whole = (scaled as float / scale) as int
    string frac = (scaled - (whole as float * scale) as int) as string
    while StringUtil.GetLength(frac) < aiDecimals
        frac = "0" + frac
    endwhile
    string sign = ""
    if negative && scaled != 0
        sign = "-"
    endif
    return sign + whole + "." + frac
endfunction

function Log(string asScript, string asMessage) global
    Debug.Trace("[Animus Legacy Arousal] [" + asScript + "] " + asMessage)
endfunction
