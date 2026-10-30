"""Generate promo/impure-v04.json: the timing arithmetic lives here, the film in the JSON.

Re-time a beat by editing BEATS and re-running:  python3 promo/impure-v04.gen.py
"""
import json
from pathlib import Path

TW, TH, GAP = 1920, 1143, 64
PX, PY = TW + GAP, TH + GAP
CLIENT_Y0, CLIENT_H = 63, 1078          # measured with draw_window_chrome, soft style
FILL = round(1916 / PX * 0.996, 4)      # client fills the frame, 0.4 % overscan
STEP = 1.25                             # one window plus margin, for the slide
GRID = round((3 * TH + 2 * GAP) / 0.90 / (PX * 9 / 16), 4)   # 3x3, 5 % clear top/bottom
GCX, GCY = (3 * TW + 2 * GAP) / 2, (3 * TH + 2 * GAP) / 2
OUT, SLIDE, IN = 0.5, 0.8, 0.5          # step back, slide, step in

def centre(c, r):
    return c * PX + TW / 2, r * PY + CLIENT_Y0 + CLIENT_H / 2

BEATS = [
    dict(cell=(0, 0), clip="hook-battle", dur=9.0, title="the battle",
         caps=[("Rendered by Impure", "Vulkan · Classic++ true colour · strategic zoom")],
         shot="big-battle.json at 4K. Start close on the front line, wheel out to the strategic zoom over ~5 s, hold."),
    dict(cell=(1, 0), clip="build-drags", dur=22.0, title="building",
         caps=[("Shift-drag: a line of buildings", "add Ctrl to keep it straight"),
               ("Shift+Alt-drag: a filled rectangle", "add Ctrl for a hollow one"),
               ("Shift+Ctrl-drag: a ring", "around the unit or building under the cursor"),
               ("Alt+Z / Alt+X: spacing", "kept per building")],
         shot="place-basic.json, commander + 2 constructors. Solar line (Ctrl straight), wind rectangle, LLT ring round a fusion, then re-drag a line while tapping Alt+X. One action per caption, ~5 s each, in caption order."),
    dict(cell=(2, 0), clip="quick-build", dur=12.0, title="quick build",
         caps=[("Quick Build", "order a constructor onto a metal spot: it builds the extractor"),
               ("Extractors snap to the best spot", "hold Alt to place one exactly")],
         shot="Metal-rich map. Constructor selected, Shift-click four metal spots -> four extractors queue. Then place a mex by hand beside a spot (snaps), and one with Alt (stays)."),
    dict(cell=(2, 1), clip="battle", dur=8.0, title="the fight",
         caps=[],
         shot="b1-victim-features-wrecks.json or a big-battle take that leaves a wreck field. Breather: no caption."),
    dict(cell=(1, 1), clip="reclaim-sweep", dur=16.0, title="reclaim",
         caps=[("Reclaim sweep", "press E, choose METAL, ENERGY or ALL, then drag a ring"),
               ("The builders share it out", "nearest first")],
         shot="cob-reclaim.json / replay-forest-circle.json. Six constructors, E, METAL, ring over wrecks; metal bar visibly fills. Then E again -> ENERGY, ring over a forest. Stock interface only."),
    dict(cell=(0, 1), clip="replays", dur=18.0, title="replays",
         caps=[("Every game is recorded", "skirmish and multiplayer · REPLAYS in the main menu"),
               ("Seek, change speed, bookmark", "one player's view or the whole map · follow a player's camera"),
               ("Economy and army charts", "")],
         shot="Main menu -> REPLAYS -> the recording of the build/reclaim game. Seek on the timeline, 4x speed, toggle one player / whole map, follow camera, open the charts."),
    dict(cell=(0, 2), clip="take-over", dur=14.0, title="take over",
         caps=[("Take over", "pick a player and play on from that moment"),
               ("Every continuation is kept", "beside the recording")],
         shot="replay-four-ai.json recording. Seek to where one side breaks, Take over as it, issue orders. Then back to REPLAYS showing the branch next to the recording."),
    dict(cell=(1, 2), clip="rewind", dur=9.0, title="rewind",
         caps=[("Rewind", "go back in the skirmish you are playing")],
         shot="Skirmish: walk the commander into a defence line, it dies / nearly dies, press rewind beside the cog, it is back."),
    dict(cell=(2, 2), clip="wiki", dur=13.0, title="the wiki",
         caps=[("An in-game wiki", "tutorials for the building helpers"),
               ("Played with your mod's units", "a single-player game pauses while it is open")],
         shot="Top-bar wiki button in a skirmish (game pauses), open the line-drag tutorial. Second half: same tutorial in Total Mayhem or ProTA. Short unit names only (the long-name caption strip is open)."),
]

def main(out):
    t = 0.0
    cam, caps, wins = [], [], []
    # opening: the whole desktop, frozen under the title card
    cam.append(dict(t=0.0, cx=GCX, cy=GCY, cols=GRID))
    caps.append(dict(t0=0.6, t1=5.0, text="Total Annihilation: Impure",
                     sub="what's new in v0.4", big=True))
    t = 5.5
    cam.append(dict(t=t, cx=GCX, cy=GCY, cols=GRID, ease="linear"))
    t += 2.0
    for i, b in enumerate(BEATS):
        cx, cy = centre(*b["cell"])
        cam.append(dict(t=round(t, 3), cx=cx, cy=cy, cols=FILL, ease="smooth"))
        arrive = t
        wins.append(dict(col=b["cell"][0], row=b["cell"][1], variant=i, clip=b["clip"],
                         label=b["clip"], t_open=0.0, fade=0.0,
                         phase=round(-(arrive - 1.0), 3),
                         game_title=f"Total Annihilation — {b['title']}",
                         _shot=b["shot"]))
        # captions spread over the hold, 0.6 s clear of each end
        n = len(b["caps"])
        if n:
            slot = (b["dur"] - 1.2) / n
            for k, (head, sub) in enumerate(b["caps"]):
                c = dict(t0=round(arrive + 0.6 + k * slot, 2),
                         t1=round(arrive + 0.6 + (k + 1) * slot - 0.5, 2), text=head)
                if sub:
                    c["sub"] = sub
                caps.append(c)
        t += b["dur"]
        cam.append(dict(t=round(t, 3), cx=cx, cy=cy, cols=FILL, ease="linear"))
        if i + 1 < len(BEATS):
            nx, ny = centre(*BEATS[i + 1]["cell"])
            t += OUT;   cam.append(dict(t=round(t, 3), cx=cx, cy=cy, cols=STEP, ease="smooth"))
            t += SLIDE; cam.append(dict(t=round(t, 3), cx=nx, cy=ny, cols=STEP, ease="smooth"))
            t += IN
    # ending: back to the whole desktop, frozen under the end card
    t += 2.5
    cam.append(dict(t=round(t, 3), cx=GCX, cy=GCY, cols=GRID, ease="smooth"))
    caps.append(dict(t0=round(t + 0.3, 2), t1=round(t + 6.0, 2),
                     text="Total Annihilation: Impure",
                     sub="v0.4 · github.com/Code-Herder/ta-impure-patch",
                     big=True, fade_out=0))
    t += 6.0
    spec = {
        "name": "impure-v04",
        "duration": round(t, 2),
        "_about": [
            "Generated by promo/impure-v04.gen.py -- edit that, not this file.",
            "The v0.4 feature film: a desktop of nine game windows, one per feature,",
            "toured in a serpentine. Generated geometry, so the numbers below are",
            "arithmetic, not taste:",
            f"  tile 1920x1143 leaves a 1916x1078 client in the soft style (16:9 to",
            f"  0.02 %); fill cols {FILL} puts the client edge-to-edge with 0.4 %",
            f"  overscan; grid cols {GRID} holds the 3x3 desktop 5 % clear top and bottom.",
            "Transitions step back to one window plus margin, slide one cell, step",
            "in (0.5 + 0.8 + 0.5 s). The camera is frozen whenever a caption is up.",
            "Each window's `phase` starts its footage 1 s before the camera arrives,",
            "so a clip is shot from the beginning of its action, not mid-way.",
            "Captions are README claims (tagpu/release/README.txt, v0.4); a caption",
            "with no line there does not go in."
        ],
        "stage": {"tile": {"w": TW, "h": TH}, "gap": {"x": GAP, "y": GAP},
                  "bg": [16, 18, 22]},
        "camera": cam,
        "windows": wins,
        "captions": caps,
        "terminal_style": "soft",
    }
    with open(out, "w") as f:
        json.dump(spec, f, indent=2, ensure_ascii=False)
        f.write("\n")
    print(f"{out}: {t:.1f} s, {len(cam)} keys, {len(caps)} captions")

main(Path(__file__).with_name("impure-v04.json"))
