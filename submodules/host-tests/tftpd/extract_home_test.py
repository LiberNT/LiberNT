#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Extract the exact tftpd HOME parser block for a host regression test
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

import argparse
from pathlib import Path


def cut(text: str, begin: str, end: str, start: int = 0) -> str:
    first = text.find(begin, start)
    if first < 0:
        raise ValueError(f"cannot find begin marker: {begin!r}")
    last = text.find(end, first)
    if last < 0:
        raise ValueError(f"cannot find end marker after {begin!r}: {end!r}")
    return text[first:last]


def extract(source: Path, template: Path, output: Path) -> None:
    text = source.read_text()
    open_section = cut(
        text,
        "FILE *openSection(const char *sectionName, MYBYTE serial, char *fileName)",
        "\nchar *readSection",
    )
    read_section = cut(text, "char *readSection(char* buff, FILE *f)", "\nchar* myGetToken")
    trim = cut(text, "char* myTrim(char *target, char *source)", "\n\n/*\nvoid mySplit")

    commented_split = text.find("void mySplit(char *name, char *value, char *source, char splitChar)")
    if commented_split < 0:
        raise ValueError("cannot find the commented mySplit implementation")
    comment_end = text.find("*/", commented_split)
    if comment_end < 0:
        raise ValueError("cannot find the end of the commented mySplit implementation")
    split = cut(
        text,
        "void mySplit(char *name, char *value, char *source, char splitChar)",
        "\n\n\nchar *IP2String",
        comment_end,
    )

    upper = cut(text, "char *myUpper(char *string)", "\n\nchar *myLower")
    validator = ""
    if "static bool isValidHomeTarget" in text:
        validator = cut(text, "static bool isValidHomeTarget", "\n\nvoid init")
    home = cut(
        text,
        '    if ((f = openSection("HOME", 1, iniFile)))',
        "\n    if (!cfig.homes[0].target[0])",
    )

    replacements = {
        "@OPEN_SECTION@": open_section,
        "@READ_SECTION@": read_section,
        "@TRIM@": trim,
        "@SPLIT@": split,
        "@UPPER@": upper,
        "@HOME_TARGET_VALIDATOR@": validator,
        "@HOME@": home,
    }
    generated = template.read_text()
    for marker, implementation in replacements.items():
        if marker not in generated:
            raise ValueError(f"template lacks marker {marker}")
        generated = generated.replace(marker, implementation)
    output.write_text(generated)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--template", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    extract(args.source, args.template, args.output)


if __name__ == "__main__":
    main()
