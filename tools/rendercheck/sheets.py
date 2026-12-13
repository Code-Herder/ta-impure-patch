"""What the render check photographs, and where each subject stands: subjects are packed into screens, one
view of the game each, and screens into sheets, each one scenario on the check's map."""
from collections import namedtuple

import ground

Thing = namedtuple("Thing", "name reach sea mobile commander")
# a subject: what it is, its state, its variant; `unit` the scenario's keys for it, None for a wreck's
Subject = namedtuple("Subject", "thing state variant unit")
# a placed subject: its screen in the sheet, the picture box's centre and half edge on the window
Placed = namedtuple("Placed", "subject screen x y r pos")

RES = (1920, 1080)
VIEW = (128, 32, 1920, 1048)    # the world's part of the window (the engine's panel and bars round it)
MARGIN = (8, 8, 8, 16)          # left, top, right, bottom
# what the game writes over the world: its message lines, and the paused level's word (x0, y0, x1, y1 in the view)
WRITTEN = ((0, 0, 520, 160), (740, 440, 1052, 580))
MAX_UNITS, MAX_WRECKS = 1400, 1000
COLS, ROWS = 2, 7               # screens across each terrain, and down it
EDGE = 256                      # world units kept clear of the map's edges and of the shore
W, H = VIEW[2] - VIEW[0], VIEW[3] - VIEW[1]

# ticks a state is given before its pictures, and the scenario keys it adds
SETTLE = {"idle": 150, "build": 3, "frame": 3, "wreck": 10, "hurt": 8}
CLEARED = 150                   # ticks the emptied level is given, for its smoke to go
STATES = tuple(SETTLE)
# how built a building under construction is, by state
BUILT = {"build": (50, 75), "frame": (25,)}
# States photographed with the ground shadows off. A quarter built, the engine has erased the whole model and
# still cuts the whole model's outline out of its ground shadow; Impure's model and that cut-out are placed
# from the exact projected corners and the engine's from corners floored to whole pixels, so an edge can stand
# a row apart, which on a finished model is a colour difference and here is shadow on bare ground. Without the
# shadow the frame state compares the wire alone; build, idle, hurt and wreck keep the shadows.
SHADOWLESS = {"frame"}


def subjects(state, units, wrecks):
    still = {"fire": "hold", "stance": "hold"}
    if state == "wreck":
        return [Subject(t, state, "sea" if t.sea else "land", None) for t in wrecks]
    if state == "idle":
        # off the axes, where a model turned the wrong way cannot look right
        return [Subject(t, state, str(f), dict(still, facing=f)) for t in units
                for f in ((30, 120, 210, 300) if t.mobile else (0,))]
    if state in BUILT:
        # the engine draws a mobile unit under construction only in the factory that builds it
        return [Subject(t, state, str(n), dict(still, facing=0, nanoframe=n))
                for t in units if not t.mobile for n in BUILT[state]]
    return [Subject(t, state, "50", dict(still, facing=30 if t.mobile else 0, health=50)) for t in units]


def eye(sea, screen):
    return ((ground.HALF if sea else 0) + EDGE + (screen % COLS) * W, EDGE + (screen // COLS) * H)


def shelves(reaches):
    """(screen, x, y) of the corner of each of a list of boxes, largest first, in rows down each screen."""
    screen, x, y, deep = 0, MARGIN[0], MARGIN[1], 0
    for r in reaches:
        while True:
            hit = next((k for k in WRITTEN if x < k[2] and k[0] < x + 2 * r and y < k[3] and k[1] < y + 2 * r), None)
            if y + 2 * r > H - MARGIN[3]:
                screen, x, y, deep = screen + 1, MARGIN[0], MARGIN[1], 0
            elif x + 2 * r > W - MARGIN[2]:
                # a row nothing fitted in, beside what is written, is as deep as the box that did not
                x, y, deep = MARGIN[0], y + (deep or 2 * r), 0
            elif hit:
                x = hit[2]
            else:
                break
        yield screen, x, y
        x, deep = x + 2 * r, max(deep, 2 * r)


def sheets(subs):
    """[[Placed]]: each sheet's subjects, every one's box clear of the others' and inside its screen. A sheet
    holds COLS * ROWS screens of each terrain, and no more subjects than one scenario takes."""
    parts = {}
    for sea in (False, True):
        todo = sorted((s for s in subs if s.thing.sea == sea), key=lambda s: -s.thing.reach)
        reaches = [min(s.thing.reach, (H - MARGIN[1] - MARGIN[3]) // 2) for s in todo]
        for s, r, (screen, x, y) in zip(todo, reaches, shelves(reaches)):
            part, screen = divmod(screen, COLS * ROWS)
            px, py = x + r, y + r
            ex, ez = eye(sea, screen)
            # the engine draws a point of height h at h/2 above its place on the ground
            pos = (ex + px, ez + py + (ground.SEA if sea else ground.LAND) // 2)
            parts.setdefault((part, screen, sea), []).append(Placed(s, (sea, screen), VIEW[0] + px, VIEW[1] + py, r, pos))
    done, last = [], None
    for (part, _screen, _sea), some in sorted(parts.items(), key=lambda kv: (kv[0][0], kv[0][2], kv[0][1])):
        if part != last or len(done[-1]) + len(some) > (MAX_UNITS if some[0].subject.unit is not None else MAX_WRECKS):
            done.append([])
            last = part
        done[-1] += some
    return done


SETUP = {
    "map": ground.NAME, "res": f"{RES[0]}x{RES[1]}", "unit_limit": 1500, "clear_existing": True,
    "clear_features": True, "los": "permanent", "mapping": True, "objective": "off", "commander_death": False,
    "switches": {"shootall": False, "noshake": True},
    "players": [{"slot": 0, "controller": "human", "color": 0, "metal": 100000, "energy": 100000,
                 "storage": {"metal": 1000000, "energy": 1000000}},
                {"slot": 1, "controller": "ai", "color": 1, "metal": 1000, "energy": 1000}],
}


EMPTY = {"format": "ta-scenario/1", "seed": 1, "on_error": "skip", "setup": SETUP}


def look(x, y):
    """The scenario that only moves the camera, its view's middle to (x, y)."""
    return {"format": "ta-scenario/1", "setup": {"clear_existing": False, "switches": SETUP["switches"]},
            "camera": {"at": [x, y]}}


def scenario(placed):
    doc = {"format": "ta-scenario/1", "description": "render check", "seed": 1, "on_error": "skip",
           "setup": dict(SETUP, clear_features=False), "units": [], "features": []}
    for i, p in enumerate(placed):
        s = p.subject
        if s.unit is None:
            doc["features"].append({"id": f"f{i}", "type": s.thing.name, "pos": list(p.pos), "facing": 30})
        else:
            doc["units"].append({"id": f"u{i}", "type": s.thing.name, "owner": 0, "pos": list(p.pos), **s.unit})
    return doc


def restored(plan):
    """A mod's plan ({state: [[Placed]]}) as JSON kept it, its named tuples as lists."""
    def placed(p):
        (thing, *rest), screen, *at = p
        return Placed(Subject(Thing(*thing), *rest), tuple(screen), *at)
    return {state: [[placed(p) for p in sheet] for sheet in todo] for state, todo in plan.items()}
