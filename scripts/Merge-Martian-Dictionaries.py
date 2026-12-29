"""Deterministically compile the curated base and the zang-ai-sans dictionary into the Mojibox rule pack.

The dictionary files are unchanged copies of a pinned upstream release. No network is used at build time.
"""
import argparse
import copy
import hashlib
import json
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "resources/styles"
VERSION = "4.0.0"
# To update: copy the files from a new release, then change this block.
DICTIONARY = {
    "url": "https://github.com/vusiif/zang-ai-sans",
    "release": "v1.5.0",
    "revision": "93f8b624f32464a0e3c53cb4cbe0eeb53f6acc01",
    "license": "GPL-3.0-or-later",
    "files": {
        "own_dictionary.tsv": "adfd491a2ff5cc62de75356b5dbdd12f168352324159ca67daefc1fc902c93d3",
        "own_dictionary_ext.tsv": "a54eaf07cd8dab37cb309ed0fce7558690f7763778073b90060738ce61929527",
    },
}
WEIGHTS = (80, 40, 20)  # upstream lists the writings of a character from best to worst


def encode(value):
    return (json.dumps(value, ensure_ascii=False, indent=2) + "\n").encode("utf-8")


def read_dictionary(folder):
    """Lines of source<Tab>writings separated by spaces; a source may appear only once."""
    entries = {}
    for name, expected in DICTIONARY["files"].items():
        raw = (folder / name).read_bytes()
        if (actual := hashlib.sha256(raw).hexdigest()) != expected:
            raise ValueError(f"{name} is not the pinned {DICTIONARY['release']} file (SHA-256 {actual})")
        for number, line in enumerate(raw.decode("utf-8").splitlines(), 1):
            if not line.strip() or line.startswith("#"):
                continue
            source, tab, writings = line.partition("\t")
            writings = writings.split()
            if (not tab or len(source) != 1 or not 0 < len(writings) <= len(WEIGHTS) or source in writings
                    or len(set(writings)) != len(writings) or source in entries):
                raise ValueError(f"{name}, line {number}: expected a new character, a tab and 1-{len(WEIGHTS)} writings")
            entries[source] = writings
    return entries


def compile_pack(base, dictionary):
    pack = copy.deepcopy(base)
    pack["metadata"]["version"] = VERSION
    pack["metadata"]["license"] = DICTIONARY["license"]
    pack["metadata"]["sources"] = [
        {"label": "Mojibox original curated character/phrase mappings", "url": "", "license": "MIT",
         "notes": "Original 1.0.0 curation is retained."},
        {"label": "zang-ai-sans", "url": DICTIONARY["url"], "license": DICTIONARY["license"],
         "notes": f"Release {DICTIONARY['release']}, revision {DICTIONARY['revision']}; "
                  + "; ".join(f"{name} SHA-256 {digest}" for name, digest in DICTIONARY["files"].items())
                  + ". Preserve the upstream notice."},
    ]
    existing = {rule["source"]: rule for rule in pack["rules"]}
    for source in sorted(dictionary):
        rule = existing.get(source)
        if rule is None:
            rule = {"id": f"dictionary_u{ord(source):04x}", "kind": "character", "group": "dictionary",
                    "source": source, "candidates": []}
            pack["rules"].append(rule)
        # The order and weights of the curated writings remain.
        known = {choice["text"] for choice in rule["candidates"]}
        rule["candidates"] += [{"text": writing, "weight": weight}
                               for writing, weight in zip(dictionary[source], WEIGHTS) if writing not in known]
        if len(rule["candidates"]) > 16:
            raise ValueError(f"Too many candidates for {source!r}; refusing to silently truncate")
    pack["rule_groups"].append("dictionary")
    for preset in pack["presets"].values():
        preset["rule_groups"].append("dictionary")
    reverse = defaultdict(set)
    for rule in pack["rules"]:
        for choice in rule["candidates"]:
            reverse[choice["text"]].add(rule["source"])
    reverse_data = {"schema_version": 1, "style_id": "mars_classic", "style_version": VERSION,
                    "note": "Candidate index only; no unique or lossless reverse conversion is promised.",
                    "candidates": [{"text": text, "sources": sorted(sources)} for text, sources in sorted(reverse.items())]}
    report = {"style_id": "mars_classic", "style_version": VERSION,
              "dictionary_release": DICTIONARY["release"], "dictionary_entries": len(dictionary),
              "dictionary_pairs": sum(map(len, dictionary.values())),
              "character_rules": sum(rule["kind"] == "character" for rule in pack["rules"]),
              "phrase_rules": sum(rule["kind"] == "phrase" for rule in pack["rules"]),
              "rules": len(pack["rules"]), "candidates": sum(len(rule["candidates"]) for rule in pack["rules"]),
              "multi_candidate_rules": sum(len(rule["candidates"]) > 1 for rule in pack["rules"]),
              "max_candidates_per_rule": max(len(rule["candidates"]) for rule in pack["rules"]),
              "reverse_targets": len(reverse), "ambiguous_reverse_targets": sum(len(v) > 1 for v in reverse.values())}
    report["style_sha256"] = hashlib.sha256(encode(pack)).hexdigest()
    return pack, reverse_data, report


def validate(base, dictionary, pack, reverse, report):
    rules = {row["source"]: row for row in pack["rules"]}
    assert len(rules) == len(pack["rules"])
    assert len({row["id"] for row in pack["rules"]}) == len(pack["rules"])
    for source, writings in dictionary.items():
        assert set(writings) <= {choice["text"] for choice in rules[source]["candidates"]}
    for rule in base["rules"]:
        merged = rules[rule["source"]]
        assert merged["id"] == rule["id"] and merged["group"] == rule["group"]
        assert merged["candidates"][:len(rule["candidates"])] == rule["candidates"]
        if rule["kind"] == "phrase":
            assert merged == rule
    for row in pack["rules"]:
        choices = row["candidates"]
        assert all(choice["text"] != row["source"] and choice["weight"] > 0 for choice in choices)
        assert len({choice["text"] for choice in choices}) == len(choices)
    assert report["ambiguous_reverse_targets"] > 0
    assert any(len(row["sources"]) > 1 for row in reverse["candidates"])
    assert compile_pack(base, dict(reversed(dictionary.items()))) == (pack, reverse, report)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Verify committed generated files without modifying them")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    base = json.loads((DATA / "curation/mars_classic_base.json").read_text(encoding="utf-8"))
    dictionary = read_dictionary(DATA / "curation/zang-ai-sans")
    pack, reverse, report = compile_pack(base, dictionary)
    validate(base, dictionary, pack, reverse, report)
    artifacts = {DATA / "mars_classic.json": pack, DATA / "curation/reverse_candidates.json": reverse,
                 DATA / "curation/merge_report.json": report}
    for path, value in artifacts.items():
        if args.check or args.self_test:
            if path.read_bytes() != encode(value):
                raise ValueError(f"Generated artifact is stale: {path.name}; run {Path(__file__).name}")
        else:
            path.write_bytes(encode(value))
    print(f"Rules {report['rules']}; characters {report['character_rules']}; phrases {report['phrase_rules']}; "
          f"alternatives {report['multi_candidate_rules']}; SHA-256 {report['style_sha256']}")


if __name__ == "__main__":
    main()
