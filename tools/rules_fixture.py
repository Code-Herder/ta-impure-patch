#!/usr/bin/env python3
"""Turn on a mod's rules for a replay test group, in the instance's game folder:

    python3 tools/rules_fixture.py GAMEDIR proportional_repair=1 [share_guard=1 ...]

Writes tagpu_rules.on, the test lever tagpu_profiles.c reads in place of the catalog's rules (research/notes/tadr-port/mod-rules.md),
so a test group plays a rule on the stock game's units, which no mod's install is needed for. Only the keys given are written; every
other rule keeps the stock game's, off.
"""
import sys
from pathlib import Path

KEYS = {"proportional_repair", "share_guard", "air_wrecks_fall", "offmap_air_margin"}


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    lines = []
    for kv in sys.argv[2:]:
        key, _, value = kv.partition("=")
        if key not in KEYS or not value.isdigit():
            sys.exit(f"rules_fixture: {kv!r} is not one of {sorted(KEYS)} with a whole value")
        lines.append(f"{key}={value}\n")
    (Path(sys.argv[1]) / "tagpu_rules.on").write_text("".join(lines))


if __name__ == "__main__":
    main()
