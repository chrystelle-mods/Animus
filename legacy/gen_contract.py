"""Writes contract.json from legacy/scripts and checks every public signature against OSL Aroused's sources.

usage: python gen_contract.py <OSL PapyrusSources dir>
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPTS = os.path.join(HERE, "scripts")
HELPER = "AnimusLegacyArousal"
LEGACY = ["slaFrameworkScr", "slaUtilScr", "slaMainScr", "slaConfigScr", "OSLAroused_ModInterface",
          "OSLArousedNative", "OSLArousedNativeActor", "OSLArousedNativeConfig"]

NOTES = {
    "OnGameLoaded": "sla_Framework only: registers the slaUpdateExposure mod event (also run from OnInit)",
    "GetVersion": "constant (SLA 20140124, slaConfig 28, OSL interface 293)",
    "GetMostArousedActorInLocation": "highest Animus.GetArousal among PapyrusUtil MiscUtil.ScanCellNPCs around the player",
    "GetLastScannedActors": "MiscUtil.ScanCellNPCs around the player",
    "getLoadedActors": "MiscUtil.ScanCellNPCs around the player",
    "IsActorNaked": "body slot (32) empty, or the worn body item is in sla_NakedArmorList",
    "IsNaked": "body slot (32) empty, or the worn body item is in sla_NakedArmorList",
    "OnActorNakedUpdated": "sets sla_Naked rank 0 / -2",
    "ModifyExposure": "slaUpdateExposure mod event handler",
    "GetActorExposureRate": "SLA rate = Animus gain x 2.0 (SLA default exposure rate)",
    "SetActorExposureRate": "Animus gain = SLA rate / 2.0",
    "UpdateActorExposureRate": "Animus gain += SLA delta / 2.0",
    "GetGenderPreference": "forConfig returns 3 unless set through SetGenderPreference (tracked in StorageUtil)",
    "IsActorArousalBlocked": "always false",
    "GetArousalBaseline": "Animus.GetVector(actor, \"arousal\", None, baseline = true)",
    "RegisterSceneStart": "no-op: Animus listens to OStim and SexLab scenes itself",
    "RemoveScene": "no-op: Animus listens to OStim and SexLab scenes itself",
    "AddKeywordToForm": "PO3_SKSEFunctions.AddKeywordToForm",
    "RemoveKeywordFromForm": "PO3_SKSEFunctions.RemoveKeywordOnForm",
    "GetArmorCountsAsClothing": "StorageUtil flag on the armor form",
    "SetArmorCountsAsClothing": "StorageUtil flag on the armor form",
    "IsWearingClothingOverride": "any worn item flagged with SetArmorCountsAsClothing",
    "FormHasKeywordString": "SKSE keyword walk, Keyword.GetString match",
    "GetRegisteredKeywords": "StorageUtil string list",
    "RegisterNewKeyword": "StorageUtil string list",
    "IsInScene": "member of SexLab.esm SexLabAnimatingFaction (SexLab or Framework Unifier); OStim-only scenes read false",
    "IsWearingEroticArmor": "WornHasKeyword(EroticArmor)",
    "GetAllEquippedArmor": "SKSE GetWornForm over the 32 biped slots",
    "RoundFloat": "Papyrus string rounding",
    "GenerateRandomFloat": "Utility.RandomFloat",
}

FUNC = re.compile(r"^\s*(?:(\w+(?:\s*\[\])?)\s+)?(function|event)\s+(\w+)\s*\((.*?)\)\s*(.*)$", re.I)
PROP = re.compile(r"^\s*(\w+(?:\s*\[\])?)\s+property\s+(\w+)(.*)$", re.I)
END = re.compile(r"^\s*end(function|event)\b", re.I)


def strip_comment(line):
    return line.split(";", 1)[0].rstrip()


def params(text):
    out = []
    for p in [x.strip() for x in text.split(",") if x.strip()]:
        m = re.match(r"(\w+(?:\s*\[\])?)\s+(\w+)\s*(?:=\s*(.+))?$", p)
        out.append({"type": m.group(1).replace(" ", "").lower(), "name": m.group(2),
                    "default": (m.group(3) or "").strip().lower() or None})
    return out


def parse(path):
    funcs, props, bodies = {}, {}, {}
    current, depth_prop = None, False
    for raw in open(path, encoding="utf-8", errors="replace"):
        line = strip_comment(raw)
        if re.match(r"^\s*endproperty\b", line, re.I):
            depth_prop = False
            continue
        pm = PROP.match(line)
        if pm and current is None:
            props[pm.group(2).lower()] = {"type": pm.group(1).lower(), "name": pm.group(2),
                                          "flags": pm.group(3).strip()}
            if not re.search(r"\bauto", pm.group(3), re.I):
                depth_prop = True
            continue
        if depth_prop:
            continue
        fm = FUNC.match(line)
        if fm and current is None:
            name = fm.group(3)
            flags = fm.group(5).lower()
            funcs[name.lower()] = {"kind": fm.group(2).lower(), "returns": (fm.group(1) or "").replace(" ", "").lower(),
                                   "name": name, "params": params(fm.group(4)), "global": "global" in flags,
                                   "native": "native" in flags, "line": line.strip()}
            if "native" not in flags:
                current = name.lower()
                bodies[current] = []
            continue
        if current is not None:
            if END.match(line):
                current = None
            else:
                bodies[current].append(line)
    return funcs, props, bodies


def calls(body, prefix):
    return sorted(set(re.findall(prefix + r"\.(\w+)\s*\(", "\n".join(body))))


def animus_calls(script, fname, all_bodies, seen=None):
    seen = seen or set()
    key = (script, fname.lower())
    if key in seen or key not in all_bodies:
        return set()
    seen.add(key)
    body = all_bodies[key]
    out = {f"Animus.{c}" for c in calls(body, "Animus")}
    for other in list(LEGACY) + [HELPER]:
        for c in calls(body, other):
            out |= animus_calls(other, c, all_bodies, seen)
    for c in re.findall(r"(?<![\w.])(\w+)\s*\(", "\n".join(body)):
        if (script, c.lower()) in all_bodies and c.lower() != fname.lower():
            out |= animus_calls(script, c, all_bodies, seen)
    return out


def signature(f):
    ps = ", ".join(p["type"] + " " + p["name"] + (" = " + p["default"] if p["default"] else "") for p in f["params"])
    head = (f["returns"] + " " if f["returns"] else "") + f["kind"] + " " + f["name"] + "(" + ps + ")"
    return head + (" global" if f["global"] else "")


def same(a, b):
    if a["returns"] != b["returns"] or a["global"] != b["global"] or a["kind"] != b["kind"]:
        return False
    if len(a["params"]) != len(b["params"]):
        return False
    return all(x["type"] == y["type"] and x["default"] == y["default"] for x, y in zip(a["params"], b["params"]))


def main(osl_dir):
    parsed = {s: parse(os.path.join(SCRIPTS, s + ".psc")) for s in LEGACY + [HELPER]}
    all_bodies = {(s, k): v for s, (_, _, b) in parsed.items() for k, v in b.items()}
    contract, problems = [], []
    for s in LEGACY:
        ours, our_props, _ = parsed[s]
        theirs, their_props, _ = parse(os.path.join(osl_dir, s + ".psc"))
        entry = {"script": s, "properties": [], "functions": []}
        for k, p in their_props.items():
            if k not in our_props or our_props[k]["type"] != p["type"]:
                problems.append(f"{s}: property {p['name']} missing or retyped")
            entry["properties"].append({"name": p["name"], "type": p["type"]})
        for k, f in theirs.items():
            if k not in ours:
                problems.append(f"{s}.{f['name']}: missing")
                continue
            o = ours[k]
            if not same(o, f):
                problems.append(f"{s}.{f['name']}: signature differs: ours '{signature(o)}' vs '{signature(f)}'")
            maps = sorted(animus_calls(s, k, all_bodies))
            item = {"signature": signature(o), "maps_to": maps or None}
            if f["native"]:
                item["note"] = "native in OSL Aroused, plain Papyrus global here"
            renamed = [f"{x['name']}->{y['name']}" for x, y in zip(f["params"], o["params"]) if x["name"] != y["name"]]
            if renamed:
                item["param_renames"] = renamed
            note = NOTES.get(f["name"]) or (None if maps else "no-op or neutral constant: Animus owns this setting or has no such state")
            if note:
                item["note"] = (item["note"] + "; " if "note" in item else "") + note
            entry["functions"].append(item)
        extra = [ours[k]["name"] for k in ours if k not in theirs]
        if extra:
            entry["additions"] = extra
        contract.append(entry)
    json.dump({"plugin": "SexLabAroused.esm", "scripts": contract}, open(os.path.join(HERE, "contract.json"), "w"), indent=1)
    print(f"{sum(len(e['functions']) for e in contract)} functions in {len(contract)} scripts")
    for p in problems:
        print("MISMATCH", p)


if __name__ == "__main__":
    main(sys.argv[1])
