#!/usr/bin/env python3
"""cob_start_fixture -- a unit whose script reads what its own SET ACTIVATION started, for the
replay test groups.

    tools/cob_start_fixture.py <gamedir>              write cobstart.ufo

COBSTART is ARMSOLAR's model and FBI under a new name, with the script compiled from
research/notes/evidence/cobtrace/setter-starts.bos: its Create sets ACTIVATION to 1 and to 0 in
turn and starts a reader after each SET, which one slice later calls a witness when the Activate
or Deactivate that SET started has run (tagpu_replay.c, THE SETTER'S STARTS). The replay groups setter-starts and
stock-setter-starts judge it by the exact COB counts of a live game against its puppets; nothing
here reads the game.
The archive goes into a test instance's game folder only, never into the repository (.gitignore
refuses .ufo) or a player's install.
"""
import sys
from importlib.machinery import SourceFileLoader
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BOS = ROOT / "research/notes/evidence/cobtrace/setter-starts.bos"


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    ext = SourceFileLoader("cob_ext_fixture", str(ROOT / "tools/cob_ext_fixture.py")).load_module()
    ext.build(Path(sys.argv[1]), unit="COBSTART", bos=BOS, archive="cobstart.ufo")


if __name__ == "__main__":
    main()
