#!/usr/bin/env python3
"""cob_bits_fixture -- a unit whose script reads back each bit it sets, for the replay test groups.

    tools/cob_bits_fixture.py <gamedir>               write cobbits.ufo

COBBITS is ARMSOLAR's model and FBI under a new name, with the script compiled from
research/notes/evidence/cobtrace/script-bits.bos: each pass sets ACTIVATION, ARMORED,
INBUILDSTANCE, BUSY and BUGGER_OFF to 1, keeps what the GET right after reads, and clears the bit,
in one slice, then calls a witness for each bit it read as 1 (tagpu_replay.c, THE SCRIPT'S BITS). The replay groups script-bits and stock-script-bits
judge it by the exact COB counts of a live game against its puppets; nothing here reads the game.
The archive goes into a test instance's game folder only, never into the repository (.gitignore
refuses .ufo) or a player's install.
"""
import sys
from importlib.machinery import SourceFileLoader
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BOS = ROOT / "research/notes/evidence/cobtrace/script-bits.bos"


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    ext = SourceFileLoader("cob_ext_fixture", str(ROOT / "tools/cob_ext_fixture.py")).load_module()
    ext.build(Path(sys.argv[1]), unit="COBBITS", bos=BOS, archive="cobbits.ufo")


if __name__ == "__main__":
    main()
