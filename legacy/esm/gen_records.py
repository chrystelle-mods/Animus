import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))

CORE_FACTIONS = {"sla_Arousal", "sla_Exposure", "sla_ExposureRate", "sla_TimeRate", "sla_Arousal_Blocked",
                 "sla_Arousal_Locked", "sla_Naked", "sla_GenderPreference", "sla_Exhibitionist"}

GLOBALS = {
    "sla_NextMaintenance": "0",
    "sla_AnimationThreshhold": "50",
    "sla_AnimateMales": "0",
    "sla_AnimateFemales": "0",
    "sla_UseLineOfSight": "0",
}

FORMLISTS = {
    "sla_ArousedVoiceTypeList": ["013AE0", "013ADC", "013AD1", "013AD4"],
    "sla_UnArousedVoiceTypeList": ["013AE2", "013AE1", "013AD7", "013AD6"],
    "sla_NakedArmorList": [],
}

QUESTS = {
    "sla_Config": ("SLA Config", ["slaConfigScr"]),
    "sla_Framework": ("SLA Framework", ["slaFrameworkScr", "slaUtilScr"]),
    "sla_Main": ("SLA Main", ["slaMainScr"]),
    "sla_Internal": ("SLA Framework", ["slaFrameworkScr", "slaUtilScr"]),
}

FRAMEWORK_PROPS = [("slaArousal", "sla_Arousal"), ("slaMain", "sla_Main"), ("slaConfig", "sla_Config"),
                   ("slaExposure", "sla_Exposure")]


def stub_ids():
    return json.load(open(os.path.join(HERE, "stub_ids.json")))


def script(name):
    entry = {"type": "ScriptEntry", "fields": {"Name": name}}
    if name in ("slaFrameworkScr", "slaUtilScr"):
        entry["sets"] = [{"path": "Properties", "verb": "Add", "compose": {
            "type": "ScriptObjectProperty",
            "fields": {"Name": prop},
            "sets": [{"path": "Object", "value": f"@{target}"}],
        }} for prop, target in FRAMEWORK_PROPS]
    return entry


def record(entry):
    eid, kind = entry["editorid"], entry["type"]
    if kind == "Faction":
        ops = [{"field_path": "Name", "value": eid}]
        if eid in CORE_FACTIONS:
            ops.append({"field_path": "Flags", "value": "HiddenFromPC"})
        return {"record_type": "Faction", "editorid": eid, "ops": ops}
    if kind == "Keyword":
        return {"record_type": "Keyword", "editorid": eid}
    if kind in ("GlobalFloat", "GlobalShort"):
        return {"record_type": kind, "editorid": eid, "ops": [{"field_path": "Data", "value": GLOBALS[eid]}]}
    if kind == "FormList":
        items = FORMLISTS[eid]
        ops = [{"field_path": "Items", "op": "ReplaceAll", "values": [f"{i}:Skyrim.esm" for i in items]}] if items else []
        return {"record_type": "FormList", "editorid": eid, "ops": ops}
    if kind == "IdleAnimation":
        return {"record_type": "IdleAnimation", "editorid": eid, "ops": [
            {"field_path": "Filename", "value": "Actors\\Character\\Behaviors\\0_Master.hkx"},
            {"field_path": "Flags", "value": "Parent"},
            {"field_path": "RelatedIdles", "op": "ReplaceAll", "values": ["Null", "Null"]},
        ]}
    if kind == "Quest":
        name, scripts = QUESTS[eid]
        return {"record_type": "Quest", "editorid": eid, "ops": [
            {"field_path": "Name", "value": name},
            {"field_path": "Flags", "value": "StartGameEnabled, RunOnce"},
        ] + [{"field_path": "VirtualMachineAdapter.Scripts", "op": "Add", "compose": script(s)} for s in scripts]}
    sys.exit(f"unhandled type {kind}")


def main(records_path, targets_path):
    ids = stub_ids()
    order = {"Faction": 0, "Keyword": 1, "GlobalFloat": 2, "GlobalShort": 2, "FormList": 3, "IdleAnimation": 4, "Quest": 5}
    quest_order = ["sla_Config", "sla_Main", "sla_Framework", "sla_Internal"]
    key = lambda e: (order[e["type"]], quest_order.index(e["editorid"]) if e["type"] == "Quest" else 0)
    recs = [record(e) for e in sorted(ids, key=key)]
    json.dump(recs, open(records_path, "w"), indent=1)
    json.dump({e["editorid"]: e["formid"] for e in ids}, open(targets_path, "w"), indent=1)
    print(f"{len(recs)} records")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
