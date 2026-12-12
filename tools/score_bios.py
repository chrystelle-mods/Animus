#!/usr/bin/env python3
"""Score SkyrimNet NPC bios into Animus HEXACO facets (DESIGN.md §2.1) through an OpenAI-compatible endpoint.

Method:
  - one factor (four facets; Altruism rides with Agreeableness) per call, the rubric lines and reference-panel
    anchors for exactly those facets in the prompt;
  - evidence or neutral: a score away from 50 must quote the bio, otherwise it is 50;
  - N passes (default 3) averaged; facets whose passes spread more than --flag-spread are listed for review;
  - calibration: the reference panel (hand-scored NPCs in Vanilla/Skyrim.json) is scored the same way and a
    per-facet linear map from model scores to hand scores is fitted and applied to everything else.

Output: Vanilla/Generated.json. Files in a folder load alphabetically and later files win field by field, so the
generated file must sort before Skyrim.json (C++ path sort is case-sensitive: "_" sorts after "S", "G" before).
Raw replies are cached in tools/score_cache.jsonl, so an interrupted run resumes; tools/score_review.txt lists
facets the passes disagree on and Id seeds whose target did not resolve. Panel NPCs used as prompt anchors are
left out of the calibration fit.

Standard library only.
"""

import argparse
import hashlib
import json
import re
import statistics
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
DEFAULT_BIOS = Path(r"D:\Development\SkyrimNet-GamePlugin\plugins\skyrimnet\base\prompts\characters")
VANILLA = ROOT / "data" / "SKSE" / "Plugins" / "Animus" / "Vanilla"

FACTORS = {
    "H": ("Honesty-Humility", ["Sincerity", "Fairness", "GreedAvoidance", "Modesty"]),
    "E": ("Emotionality", ["Fearfulness", "Anxiety", "Dependence", "Sentimentality"]),
    "X": ("Extraversion", ["SocialSelfEsteem", "SocialBoldness", "Sociability", "Liveliness"]),
    "A": ("Agreeableness", ["Forgivingness", "Gentleness", "Flexibility", "Patience", "Altruism"]),
    "C": ("Conscientiousness", ["Organization", "Diligence", "Perfectionism", "Prudence"]),
    "O": ("Openness to Experience", ["AestheticAppreciation", "Inquisitiveness", "Creativity", "Unconventionality"]),
}
BIO_BLOCKS = ["summary", "background", "personality", "relationships", "speech_style", "occupation", "aspirations"]
PANEL_ANCHORS = 6
SUBSTANCES = {"alcohol", "skooma"}
ID_KINDS = {"addiction", "trauma", "grief", "grudge", "bond"}
VISIBILITY = {"private", "close", "public"}


def read_bio(path):
    text = path.read_text(encoding="utf-8", errors="replace")
    blocks = {m.group(1): m.group(2).strip()
              for m in re.finditer(r"{%\s*block (\w+)\s*%}(.*?){%\s*endblock\s*%}", text, re.S)}
    parts = [f"[{b}]\n{blocks[b]}" for b in BIO_BLOCKS if blocks.get(b)]
    return "\n\n".join(parts) if parts else text.strip()


def read_rubric(path):
    lines = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        m = re.match(r"- \*\*(\w+)\*\* (.*)", line)
        if m:
            lines[m.group(1)] = m.group(2)
    return lines


def chat(args, system, user):
    body = {
        "model": args.model,
        "messages": [{"role": "system", "content": system}, {"role": "user", "content": user}],
        "temperature": args.temperature,
        "max_tokens": args.max_tokens,
    }
    req = urllib.request.Request(args.endpoint, data=json.dumps(body).encode("utf-8"),
                                 headers={"Content-Type": "application/json"})
    for attempt in range(3):
        try:
            with urllib.request.urlopen(req, timeout=args.timeout) as r:
                data = json.loads(r.read().decode("utf-8"))
            return data["choices"][0]["message"]["content"]
        except (urllib.error.URLError, TimeoutError, KeyError, json.JSONDecodeError) as e:
            if attempt == 2:
                raise
            print(f"  retry after error: {e}", file=sys.stderr)
            time.sleep(2 + 3 * attempt)


def parse_json(reply):
    reply = re.sub(r"<think>.*?</think>", "", reply, flags=re.S)
    m = re.search(r"\{.*\}", reply, re.S)
    if not m:
        return None
    try:
        return json.loads(m.group(0))
    except json.JSONDecodeError:
        return None


SYSTEM = (
    "You rate fictional Skyrim characters on HEXACO personality facets from a written bio. "
    "Scale 0-100: 50 is an average Skyrim NPC, one standard deviation is about 20 points, so 30 and 70 are "
    "clearly below and above average; only a trait that defines the character reaches 10 or 90. "
    "Evidence or neutral: give a score other than 50 only when you can quote a phrase from the bio that shows "
    "it; with no evidence the score is 50. Rate described behaviour, not the character's job or race. "
    "When the bio describes a mask, rate the person behind it. Reply with JSON only."
)


def factor_prompt(bio, name, facets, rubric, anchors):
    rub = "\n".join(f"- {f}: {rubric.get(f, '')}" for f in facets)
    anc = "\n".join(f"- {n}: " + ", ".join(f"{f} {v.get(f, 50)}" for f in facets) for n, v in anchors)
    shape = ", ".join(f'"{f}": {{"score": <0-100>, "evidence": "<short quote or empty>"}}' for f in facets)
    return (f"Facets to rate, with anchors for 10 / 30 / 50 / 70 / 90:\n{rub}\n\n"
            f"Fixed reference scores for well-known NPCs (use them to place this character):\n{anc}\n\n"
            f"Character: {name}\nBio:\n{bio}\n\n"
            f"Reply with exactly this JSON object: {{{shape}}}")


ID_PROMPT = (
    "From the bio below, list lasting imprints the character starts the game with. Only clear, defining cases:\n"
    "- addiction: an established habit with alcohol or skooma (target \"alcohol\" or \"skooma\"); a recovered addict "
    "still counts, with lower strength;\n"
    "- grief: a dead spouse, child, parent, sibling or lover that still weighs on them (target: that person's name);\n"
    "- grudge: lasting hatred of a named person or group (target: the name);\n"
    "- trauma: a past event that left fear or rage toward a kind of person or creature (target: who or what);\n"
    "- bond: a person they are unusually devoted to, beyond an ordinary marriage or family tie (target: the name).\n"
    "strength 0-100 (40 mild, 70 strong, 90 consuming). visibility: \"private\" (hidden), \"close\" (family and "
    "friends know), \"public\" (the town knows). Quote the bio for each. Most characters have none: reply [] then.\n"
    "Reply with a JSON object: {\"id\": [{\"kind\": ..., \"target\": ..., \"strength\": ..., \"visibility\": ..., "
    "\"evidence\": ...}]}\n\nCharacter: %s\nBio:\n%s"
)


class Cache:
    def __init__(self, path):
        self.path = path
        self.data = {}
        if path.exists():
            for line in path.read_text(encoding="utf-8").splitlines():
                try:
                    r = json.loads(line)
                    self.data[r["k"]] = r["v"]
                except (json.JSONDecodeError, KeyError):
                    pass

    def get(self, k):
        return self.data.get(k)

    def put(self, k, v):
        self.data[k] = v
        with self.path.open("a", encoding="utf-8") as f:
            f.write(json.dumps({"k": k, "v": v}, ensure_ascii=False) + "\n")


def score_factor(args, cache, stem, bio, bio_hash, name, fkey, rubric, anchors, pass_no):
    facets = FACTORS[fkey][1]
    ck = f"{stem}|{bio_hash}|{args.model}|{fkey}|{pass_no}"
    hit = cache.get(ck)
    if hit is not None:
        return hit
    reply = chat(args, SYSTEM, factor_prompt(bio, name, facets, rubric, anchors))
    obj = parse_json(reply) or {}
    out = {}
    for f in facets:
        e = obj.get(f)
        score, ev = 50, ""
        if isinstance(e, dict):
            ev = str(e.get("evidence") or "").strip()
            try:
                score = int(round(float(e.get("score", 50))))
            except (TypeError, ValueError):
                score = 50
        elif isinstance(e, (int, float)):
            score = int(round(e))
        score = max(0, min(100, score))
        if not ev:
            score = 50
        out[f] = [score, ev]
    cache.put(ck, out)
    return out


def score_ids(args, cache, stem, bio, bio_hash, name):
    ck = f"{stem}|{bio_hash}|{args.model}|id"
    hit = cache.get(ck)
    if hit is not None:
        return hit
    obj = parse_json(chat(args, SYSTEM, ID_PROMPT % (name, bio))) or {}
    items = obj.get("id", []) if isinstance(obj, dict) else []
    out = [x for x in items if isinstance(x, dict)]
    cache.put(ck, out)
    return out


def resolve_ids(raw, by_name, faction_refs):
    ids, review = [], []
    for x in raw:
        kind = str(x.get("kind", "")).lower()
        target = str(x.get("target", "")).strip()
        if kind not in ID_KINDS or not str(x.get("evidence", "")).strip():
            continue
        try:
            strength = max(0, min(100, int(round(float(x.get("strength", 50))))))
        except (TypeError, ValueError):
            strength = 50
        vis = str(x.get("visibility", "private")).lower()
        vis = vis if vis in VISIBILITY else "private"
        entry = {"kind": kind, "strength": strength, "visibility": vis}
        if kind == "addiction":
            if target.lower() not in SUBSTANCES:
                review.append(f"addiction target '{target}' is not a known substance, dropped")
                continue
            entry["target"] = target.lower()
        else:
            ref = by_name.get(target.lower()) or faction_refs.get(target.lower())
            if ref:
                entry["target"] = ref
            else:
                review.append(f"{kind} target '{target}' unresolved, kept without a target")
        ids.append(entry)
    return ids, review


def fit(xs, ys):
    """Least-squares y = a + b*x, slope clamped so calibration cannot invert or explode a facet."""
    if len(xs) < 4 or statistics.pstdev(xs) < 1:
        return 0.0, 1.0
    mx, my = statistics.mean(xs), statistics.mean(ys)
    b = sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sum((x - mx) ** 2 for x in xs)
    b = max(0.5, min(2.0, b))
    return my - b * mx, b


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bios", type=Path, default=DEFAULT_BIOS)
    ap.add_argument("--formids", type=Path, default=HERE / "bio_formids.json",
                    help="bio file stem -> {key, name}; bios not listed here are skipped")
    ap.add_argument("--panel", type=Path, default=VANILLA / "Skyrim.json", help="hand-scored reference panel")
    ap.add_argument("--rubric", type=Path, default=ROOT / "docs" / "scoring-rubric.md")
    ap.add_argument("--out", type=Path, default=VANILLA / "Generated.json")
    ap.add_argument("--cache", type=Path, default=HERE / "score_cache.jsonl", help="raw replies, for resuming")
    ap.add_argument("--review", type=Path, default=HERE / "score_review.txt", help="facets and Id seeds to check by hand")
    ap.add_argument("--endpoint", default="http://localhost:1234/v1/chat/completions")
    ap.add_argument("--model", default="gemma-4-12b-it")
    ap.add_argument("--passes", type=int, default=3)
    ap.add_argument("--temperature", type=float, default=0.4)
    ap.add_argument("--max-tokens", type=int, default=900)
    ap.add_argument("--timeout", type=int, default=180)
    ap.add_argument("--flag-spread", type=int, default=25, help="pass spread that flags a facet for review")
    ap.add_argument("--only", nargs="*", help="score only these bio stems (e.g. ranmir_18B)")
    ap.add_argument("--limit", type=int, default=0, help="stop after this many bios (0 = all)")
    ap.add_argument("--include-panel", action="store_true",
                    help="also write panel NPCs into the output (they lose to Skyrim.json anyway)")
    ap.add_argument("--no-calibrate", action="store_true")
    ap.add_argument("--no-ids", action="store_true", help="skip the backstory Id seed call")
    args = ap.parse_args()

    if args.out.name >= "Skyrim.json":
        print(f"warning: {args.out.name} sorts after Skyrim.json and would override hand scores", file=sys.stderr)

    formids = json.loads(args.formids.read_text(encoding="utf-8"))
    panel = json.loads(args.panel.read_text(encoding="utf-8")).get("npcs", {}) if args.panel.exists() else {}
    rubric = read_rubric(args.rubric)
    by_name = {v["name"].lower(): v["key"] for v in formids.values() if v.get("name")}
    faction_refs = {k.lower(): v for k, v in json.loads(
        (HERE / "id_targets.json").read_text(encoding="utf-8")).items()} if (HERE / "id_targets.json").exists() else {}

    full_panel = [(e.get("name", k), e["facets"]) for k, e in panel.items() if len(e.get("facets", {})) == 25]
    anchors = full_panel[:PANEL_ANCHORS]
    anchor_names = {n for n, _ in anchors}
    panel_keys = set(panel)

    stems = sorted(p.stem for p in args.bios.glob("*.prompt") if not p.stem.endswith("_generic"))
    stems = [s for s in stems if s in formids]
    if args.only:
        stems = [s for s in stems if s in set(args.only)]
    calib_stems = [s for s in stems if formids[s]["key"] in panel_keys
                   and len(panel[formids[s]["key"]].get("facets", {})) == 25
                   and panel[formids[s]["key"]].get("name") not in anchor_names]
    work = [s for s in stems if formids[s]["key"] not in panel_keys or args.include_panel]
    if args.limit:
        work = work[:args.limit]
    todo = list(dict.fromkeys(work + ([] if args.no_calibrate else calib_stems)))

    cache = Cache(args.cache)
    raw, ids, review = {}, {}, {}
    for i, stem in enumerate(todo, 1):
        meta = formids[stem]
        bio = read_bio(args.bios / f"{stem}.prompt")
        bio_hash = hashlib.sha1(bio.encode("utf-8")).hexdigest()[:12]
        name = meta.get("name", stem)
        print(f"[{i}/{len(todo)}] {stem} -> {meta['key']}", file=sys.stderr)
        per_facet = {}
        for fkey in FACTORS:
            for p in range(args.passes):
                res = score_factor(args, cache, stem, bio, bio_hash, name, fkey, rubric, anchors, p)
                for f, (s, ev) in res.items():
                    per_facet.setdefault(f, []).append((s, ev))
        raw[stem] = (per_facet, bio_hash)
        if not args.no_ids and stem in work:
            ids[stem], notes = resolve_ids(score_ids(args, cache, stem, bio, bio_hash, name), by_name, faction_refs)
            if notes:
                review.setdefault(stem, []).extend(notes)

    mean = {s: {f: statistics.mean(v for v, _ in vals) for f, vals in pf.items()} for s, (pf, _) in raw.items()}

    maps = {}
    if not args.no_calibrate:
        for f in [f for _, fs in FACTORS.values() for f in fs]:
            xs, ys = [], []
            for s in calib_stems:
                if s in mean:
                    xs.append(mean[s][f])
                    ys.append(panel[formids[s]["key"]]["facets"][f])
            maps[f] = fit(xs, ys)
        print("calibration (facet: a + b*x):", file=sys.stderr)
        for f, (a, b) in maps.items():
            print(f"  {f:22s} a={a:6.1f} b={b:4.2f}", file=sys.stderr)

    out = {"format": 1, "npcs": {}}
    for stem in work:
        per_facet, bio_hash = raw[stem]
        facets = {}
        for f, vals in per_facet.items():
            scores = [v for v, _ in vals]
            if all(v == 50 for v in scores):
                continue
            m = mean[stem][f]
            a, b = maps.get(f, (0.0, 1.0))
            facets[f] = int(round(max(0, min(100, a + b * m))))
            if max(scores) - min(scores) > args.flag_spread:
                review.setdefault(stem, []).append(f"{f}: passes disagree {scores}")
        entry = {"name": formids[stem].get("name", stem), "facets": facets}
        if ids.get(stem):
            entry["id"] = ids[stem]
        out["npcs"][formids[stem]["key"]] = entry

    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(out, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    rev_path = args.review
    rev_path.write_text("".join(f"{s}\n" + "".join(f"  {n}\n" for n in notes) for s, notes in review.items()),
                        encoding="utf-8")
    print(f"wrote {len(out['npcs'])} NPCs to {args.out}; {len(review)} flagged in {rev_path}", file=sys.stderr)


if __name__ == "__main__":
    main()
