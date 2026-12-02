"""Generate the bundled spelling list from Kaikki's English Wiktionary JSONL."""

import argparse
from collections import defaultdict
import gzip
import json
from pathlib import Path
import re


HEADWORD = re.compile(r"[ァ-ヺ][ァ-ヺー]*(?:・[ァ-ヺ][ァ-ヺー]*)*")
SPELLING = re.compile(r"[A-Za-z0-9]+(?:[ .'/&+-][A-Za-z0-9]+)*")
BORROWING = re.compile(r"^(?:Borrowed from|From) English ", re.I | re.M)

# Common abbreviations, semantic shifts, and loans via other languages.
# Replacements also apply to alternative spellings of the Japanese headword.
REVIEWED = {
    "エアコン": ("air conditioner",),
    "カンニング": ("cheating",),
    "クレーム": ("complaint", "claim"),
    "コンセント": ("outlet", "wall socket"),
    "コーヒー": ("coffee",),
    "サラリーマン": ("office worker",),
    "シュークリーム": ("cream puff",),
    "スマホ": ("smartphone",),
    "トランプ": ("playing cards", "Trump"),
    "ノートパソコン": ("laptop", "notebook computer"),
    "ハイテンション": ("high spirits",),
    "パソコン": ("PC", "personal computer"),
    "フライドポテト": ("french fries",),
    "ブレード": ("blade", "braid"),
    "ホーク": ("hawk", "fork"),
    "マンション": ("condominium", "apartment building"),
    "リモコン": ("remote control",),
}


def spellings(records):
    direct = defaultdict(set)
    aliases = defaultdict(set)
    for record in records:
        word = record["word"]
        if (
            record.get("lang_code") != "ja"
            or len(word) < 2
            or not HEADWORD.fullmatch(word)
        ):
            continue
        for sense in record.get("senses", []):
            if "alternative" not in sense.get("tags", []):
                continue
            for alternative in sense.get("alt_of", []):
                glosses = re.findall(r"“([^”]+)”", alternative.get("extra", ""))
                aliases[word].add((alternative["word"], tuple(glosses)))
        text = record.get("etymology_text", "")
        if text.startswith("Etymology tree"):
            prefix = BORROWING.search(text)
        else:
            prefix = BORROWING.match(text)
        if not prefix:
            continue
        for template in record.get("etymology_templates", []):
            args = template.get("args", {})
            value = args.get("3", "")
            if (
                template["name"] not in {"bor", "bor+", "borrowed", "lbor"}
                or args.get("1") != "ja"
                or args.get("2") != "en"
                or not SPELLING.fullmatch(value)
                or not re.search(r"[A-Za-z]", value)
            ):
                continue
            # Use only the direct source of the headword. Later templates may
            # describe ancestors, comparisons, or the parts of a compound.
            if not text.startswith(value, prefix.end()):
                continue
            tail = text[prefix.end() + len(value):]
            if not tail or tail.startswith((".", ",", ";", " (", "\n")):
                direct[word].add(value)

    originals = {**direct, **REVIEWED}
    result = originals.copy()
    for word, alternatives in aliases.items():
        if word in REVIEWED:
            continue
        values = set(result.get(word, ()))
        for target, glosses in alternatives:
            candidates = originals.get(target, ())
            # An alternate form can refer to just one homophone. For example,
            # ホーク refers to the 'fork' sense of フォーク, not 'folk'.
            if glosses:
                values.update(set(candidates).intersection(glosses))
            elif len(candidates) == 1:
                values.update(candidates)
        if values:
            result[word] = values
    # Common nouns precede names with the same reading, e.g. fork before Falk.
    for word in result.keys() - REVIEWED.keys():
        result[word] = sorted(result[word], key=lambda v: (v[0].isupper(), v))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dump", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    with gzip.open(args.dump, "rt", encoding="utf-8") as source:
        rows = spellings(map(json.loads, source))
    with args.output.open("w", encoding="utf-8", newline="\n") as output:
        for word in sorted(rows):
            print(word, *rows[word], sep="\t", file=output)
    print(f"{len(rows)} readings, {sum(map(len, rows.values()))} spelling pairs")


if __name__ == "__main__":
    main()
