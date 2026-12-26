"""
Script to check the translations of the texts of the underground mod.

The texts added by the mod are translated by hand, in this repository. This
script warns when one of the complete languages misses a text, or when a
translation doesn't fit the English text: other parameters, other colours,
another number of lines, or a wrong number of plural forms.

The texts of the mod are the ones that exist in English, but in none of the
languages that are not maintained here.

Usage: python .github/check-translations.py
"""

import glob
import os
import re
import sys

from collections import Counter

LANG_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "lang")

# The languages that must be complete, with their number of plural forms (0: no plural forms).
LANGUAGES = {
    "spanish": 2,
    "brazilian_portuguese": 2,
    "french": 2,
    "german": 2,
    "italian": 2,
    "polish": 3,
    "russian": 3,
    "simplified_chinese": 0,
    "japanese": 0,
}

# These only hold the differences with English.
VARIANTS = {"english", "english_AU", "english_US"}

COLOURS = {
    "BLUE", "SILVER", "GOLD", "RED", "PURPLE", "LTBROWN", "ORANGE", "GREEN", "YELLOW", "DKGREEN",
    "CREAM", "BROWN", "WHITE", "LTBLUE", "GRAY", "DKBLUE", "BLACK", "PUSH_COLOUR", "POP_COLOUR",
}
NOT_PARAMETERS = COLOURS | {"TINY_FONT", "SMALL_FONT", "BIG_FONT", "MONO_FONT", "SPACE", "NBSP"}

STRING_LINE = re.compile(r"(STR_\w+)\s*:(.*)")
COMMAND = re.compile(r"\{(?:(\d+):)?([A-Z][A-Z_0-9]*)(?:\.[a-z]+)?\}")
PLURAL = re.compile(r"\{P (?:\d+(?::\d+)? )?([^}]*)\}")


def load(language):
    texts = {}
    with open(os.path.join(LANG_DIR, f"{language}.txt"), encoding="utf-8-sig") as f:
        for line in f:
            match = STRING_LINE.match(line.rstrip("\r\n"))
            if match:
                texts[match[1]] = match[2]
    return texts


def parameters(text):
    """List the type of each parameter, by the position it has in the English text."""
    result = {}
    position = 0
    for number, name in COMMAND.findall(text):
        if name in NOT_PARAMETERS:
            continue
        if number:
            position = int(number)
        # Translations write all kinds of nested strings as {STRING}.
        result[position] = "STRING" if re.fullmatch(r"RAW_STRING|STRING\d?", name) else name
        position += 1
    return result


def check(english, text, plural_forms):
    if parameters(english) != parameters(text):
        yield "parameters"
    count = [Counter(name for _, name in COMMAND.findall(t) if name in COLOURS) for t in (english, text)]
    if count[0] != count[1]:
        yield "colours"
    if english.count("{}") != text.count("{}"):
        yield "line breaks"
    if text.count("{") != text.count("}"):
        yield "braces"
    if not text.strip() and english.strip():
        yield "empty"
    for forms in PLURAL.findall(text):
        if len(re.findall(r'"[^"]*"|\S+', forms)) != plural_forms:
            yield "plural forms"


def main():
    names = {os.path.splitext(os.path.basename(p))[0] for p in glob.glob(os.path.join(LANG_DIR, "*.txt"))}
    english = load("english")
    elsewhere = set()
    for name in names - VARIANTS - set(LANGUAGES):
        elsewhere |= load(name).keys()
    ours = [key for key in english if key not in elsewhere]

    problems = 0
    for language, plural_forms in LANGUAGES.items():
        texts = load(language)
        found = []
        for key in ours:
            if key not in texts:
                found.append((key, "missing"))
            else:
                found.extend((key, problem) for problem in check(english[key], texts[key], plural_forms))
        for key, problem in found:
            print(f"{language}: {key}: {problem}")
        print(f"{language}: {len(ours)} texts, {len(found)} problems")
        problems += len(found)

    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
