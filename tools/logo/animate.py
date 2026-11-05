"""Render the rigged logo: python animate.py <rigdir> <out.mp4|frames_dir> [seconds] [fps] [--frames t0,t1,...]

The drivers in rig.json are the same ones anim.html runs; this is the file-based twin.
"""
import json, math, os, subprocess, sys
import numpy as np
import cv2
from strands import strand_pose, strand_tris

RIG = sys.argv[1]
OUT = sys.argv[2]
SECS = float(sys.argv[3]) if len(sys.argv) > 3 and not sys.argv[3].startswith("--") else 12.0
FPS = int(sys.argv[4]) if len(sys.argv) > 4 and not sys.argv[4].startswith("--") else 30
only = None
if "--frames" in sys.argv:
    only = [float(v) for v in sys.argv[sys.argv.index("--frames") + 1].split(",")]

rig = json.load(open(f"{RIG}/rig.json"))
# LOOP_TURNS=N makes the animation repeat every N crank turns: N integer crank turns pass 11N teeth
# through every mesh, so all teeth line up at the seam; the flywheel (and the rod it carries) is set
# to a whole number of turns per loop, every free period and the steam are rounded to divide the
# loop, and LOOP_FADE seconds before the seam crossfade into the start for the gears' painted faces.
LOOP_TURNS = int(os.environ.get("LOOP_TURNS", "0"))
LOOP_FADE = float(os.environ.get("LOOP_FADE", "0.6"))
if LOOP_TURNS:
    LOOP_T = LOOP_TURNS / rig["crank_hz"]
    for l in rig["layers"]:
        d = l["driver"]
        if "wheel" in d or l["name"] == "flywheel":
            d["omega"] = round(d["omega"] * LOOP_TURNS) / LOOP_TURNS
        if "period" in d:
            d["period"] = LOOP_T / max(1, round(LOOP_T / d["period"]))
    for e in rig["emitters"]:
        if e.get("rate"):
            e["rate"] = max(1, round(e["rate"] * LOOP_T)) / LOOP_T
            e["cycle"] = round(e["rate"] * LOOP_T)
        else:
            e["cycle"] = LOOP_TURNS
W, H = rig["w"], rig["h"]
# the plate is transparent: a render flattens it on one colour, the logo's own unless --backdrop names one
plate = cv2.cvtColor(cv2.imread(f"{RIG}/{rig['bg']}", cv2.IMREAD_UNCHANGED), cv2.COLOR_BGRA2RGBA).astype(np.float32) / 255
backdrop = sys.argv[sys.argv.index("--backdrop") + 1] if "--backdrop" in sys.argv else rig["backdrop"]
backdrop = np.array([int(backdrop[i:i + 2], 16) for i in (1, 3, 5)], np.float32) / 255
bg = plate[..., :3] * plate[..., 3:] + backdrop * (1 - plate[..., 3:])
imgs = {}
for l in rig["layers"] + list(rig["sprites"].values()):
    if l["name"] not in imgs:
        im = cv2.imread(f"{RIG}/{l['file']}", cv2.IMREAD_UNCHANGED)
        imgs[l["name"]] = cv2.cvtColor(im, cv2.COLOR_BGRA2RGBA).astype(np.float32) / 255


# --- affine helpers (3x3, render pixel space, y down) ---------------------------------------

def I():
    return np.eye(3)


def T(dx, dy):
    m = I(); m[0, 2], m[1, 2] = dx, dy; return m


def R_about(cx, cy, a):
    c, s = math.cos(a), math.sin(a)
    return T(cx, cy) @ np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]]) @ T(-cx, -cy)


def S_about(cx, cy, sx, sy):
    return T(cx, cy) @ np.diag([sx, sy, 1.0]) @ T(-cx, -cy)


def pressure(phi):
    """Boiler pressure 0..1 at crank angle phi: eases up over the turn's first `rise`, back down over the rest."""
    p = rig["pressure"]
    u = ((phi - p["phase0"]) / (2 * math.pi)) % 1.0
    s = lambda x: x * x * (3 - 2 * x)
    return s(u / p["rise"]) if u < p["rise"] else 1 - s((u - p["rise"]) / (1 - p["rise"]))


def wave(d, t, phi):
    """The pulse of a driver: cos of the crank angle when synced, the boiler pressure as -1..1, a free sine otherwise."""
    if d.get("sync") == "pressure":
        return 2 * pressure(phi) - 1
    if d.get("sync") == "crank":
        return math.cos(phi + d.get("phase", 0.0))
    return math.sin(2 * math.pi * t / d.get("period", 2.0) + d.get("phase", 0.0))


def crank_pin(d, phi):
    a = d["a0"] + d.get("omega", 1.0) * phi
    return d["gear"][0] + d["r"] * math.cos(a), d["gear"][1] + d["r"] * math.sin(a)


def slider_x(d, phi):
    px_, py_ = crank_pin(d, phi)
    return px_ - math.sqrt(max(d["L"] ** 2 - (py_ - d["axis_y"]) ** 2, 0.0))


def fw_pin(d, phi):
    a = d["pin_a0"] + d["omega"] * phi
    return d["wheel"][0] + d["pin_r"] * math.cos(a), d["wheel"][1] + d["pin_r"] * math.sin(a)


def rod_angle(d, phi):
    x, y = fw_pin(d, phi)
    return math.atan2(y - d["pivot"][1], x - d["pivot"][0])


def transform(l, t, phi, cache):
    """The 3x3 transform of a layer at time t (crank angle phi), in render pixels."""
    d = l["driver"]
    k = d["type"]
    if k == "spin":
        return R_about(d["centre"][0], d["centre"][1], d["omega"] * phi)
    if k == "orbit":
        a0 = d["a0"]
        x0, y0 = d["centre"][0] + d["r"] * math.cos(a0), d["centre"][1] + d["r"] * math.sin(a0)
        x, y = d["centre"][0] + d["r"] * math.cos(a0 + d["omega"] * phi), d["centre"][1] + d["r"] * math.sin(a0 + d["omega"] * phi)
        return T(x - x0, y - y0)
    if k == "slider":
        return T(slider_x(d, phi) - d["x0"], 0)
    if k == "conrod":
        xc = slider_x(d, phi)
        px_, py_ = crank_pin(d, phi)
        ang = math.atan2(py_ - d["axis_y"], px_ - xc)
        return T(xc - d["x0"], 0) @ R_about(d["from"][0], d["from"][1], ang - d["ang0"])
    if k == "rod_heart":
        return R_about(d["pivot"][0], d["pivot"][1], rod_angle(d, phi) - d["a0"])
    if k == "rod_pin":
        x, y = fw_pin(d, phi)
        L = math.hypot(x - d["pivot"][0], y - d["pivot"][1])
        a0 = math.atan2(-d["axis"][1], -d["axis"][0])          # the initial pin direction from the pivot
        ang = math.atan2(y - d["pivot"][1], x - d["pivot"][0])
        dL = L - d["L0"]
        return R_about(d["pivot"][0], d["pivot"][1], ang - a0) @ T(-dL * d["axis"][0], -dL * d["axis"][1])
    if k == "pulse":
        p = wave(d, t, phi)
        s = 1 + d["amp"] * p
        sx = 1 + d["amp"] * d.get("ax", 1.0) * p
        return S_about(d["centre"][0], d["centre"][1], sx, s)
    if k == "needle":
        return R_about(d["pivot"][0], d["pivot"][1], math.radians(needle_deg(d, t, phi)))
    if k in ("glow", "strand"):
        if d.get("follow") and d["follow"] in cache:
            return cache[d["follow"]]
        return I()
    return I()


def needle_deg(d, t, phi):
    """Gauge needle, clockwise from straight up: pressure rising and falling with the crank, plus a tremble."""
    return d["mid"] + d["amp"] * wave(d, t, phi) + d["tremble"] * math.sin(2 * math.pi * d["tremble_hz"] * t)


def blink_frame(d, t):
    """Which eye frame shows at t: 0 open, else the blink sequence's frame for the time since a blink began."""
    u = t % d["period"]
    for b in d["times"]:
        for end, f in d["seq"]:
            if b <= u < b + end:
                return f
    return 0


def draw_mesh(canvas, img, src_tris, dst_tris):
    """Composite a sprite onto the canvas through a triangle mesh (src in sprite px, dst in canvas px)."""
    for s3, d3 in zip(src_tris, dst_tris):
        d3 = np.array(d3, np.float32)
        c = d3.mean(0)
        dx = d3 + (d3 - c) / np.maximum(np.hypot(*(d3 - c).T)[:, None], 1e-3) * 0.7     # cover the seams
        x0, y0 = np.floor(dx.min(0)).astype(int)
        x1, y1 = np.ceil(dx.max(0)).astype(int) + 1
        x0, y0, x1, y1 = max(x0, 0), max(y0, 0), min(x1, W), min(y1, H)
        if x1 <= x0 or y1 <= y0:
            continue
        M = cv2.getAffineTransform(np.array(s3, np.float32), d3 - np.float32([x0, y0]))
        warped = cv2.warpAffine(img, M, (x1 - x0, y1 - y0), flags=cv2.INTER_LINEAR, borderValue=0)
        tri = np.zeros((y1 - y0, x1 - x0), np.uint8)
        cv2.fillConvexPoly(tri, np.round((dx - [x0, y0]) * 4).astype(np.int32), 1, cv2.LINE_8, 2)
        a = warped[..., 3:4] * tri[..., None]
        dst = canvas[y0:y1, x0:x1]
        dst *= (1 - a)
        dst += warped[..., :3] * a


def glow_alpha(d, t, phi):
    return d["alpha"] * (0.5 + 0.5 * wave(d, t, phi))


def draw(canvas, img, M, alpha=1.0, additive=False):
    """Composite an RGBA sprite warped by M (3x3) onto the float canvas."""
    h, w = img.shape[:2]
    corners = np.array([[0, 0, 1], [w, 0, 1], [0, h, 1], [w, h, 1]], float) @ M.T
    x0, y0 = int(np.floor(corners[:, 0].min())) - 1, int(np.floor(corners[:, 1].min())) - 1
    x1, y1 = int(np.ceil(corners[:, 0].max())) + 1, int(np.ceil(corners[:, 1].max())) + 1
    x0, y0, x1, y1 = max(x0, 0), max(y0, 0), min(x1, W), min(y1, H)
    if x1 <= x0 or y1 <= y0:
        return
    Ml = (T(-x0, -y0) @ M)[:2]
    warped = cv2.warpAffine(img, Ml, (x1 - x0, y1 - y0), flags=cv2.INTER_LINEAR, borderMode=cv2.BORDER_CONSTANT, borderValue=0)
    a = warped[..., 3:4] * alpha
    dst = canvas[y0:y1, x0:x1]
    if additive:
        dst += warped[..., :3] * a
    else:
        dst *= (1 - a)
        dst += warped[..., :3] * a


def wind_drift(b, t):
    """Rightward distance the wind carries a puff born at b by time t: the integral of the wind speed,
    scaled by age / (age + catch) so a puff leaves the vent upright and bends over as the wind takes it."""
    w = rig["wind"]
    d = t - b
    for amp, per, ph in w["var"]:
        d += amp * per / (2 * math.pi) * (math.cos(2 * math.pi * b / per + ph) - math.cos(2 * math.pi * t / per + ph))
    age = t - b
    return w["speed"] * d * age / (age + w["catch"])


def particles(e, t, phi, hz):
    """The live particles of an emitter at time t: (sprite name, x, y, scale, alpha)."""
    out = []
    life, rate = e["life"], e["rate"]
    dx, dy = e["dir"]
    n = math.hypot(dx, dy)
    dx, dy = dx / n, dy / n
    if e.get("sync") == "stroke":
        per = 1.0 / hz
        t_ex = 0.35 * per                          # a breath after the piston reaches the end of its stroke
        idx = range(int(math.floor((t - life - t_ex) / per)), int(math.floor((t - t_ex) / per)) + 1)
        births = [t_ex + i * per for i in idx]
    else:
        idx = range(int(math.floor((t - life) * rate)), int(math.floor(t * rate)) + 1)
        births = [i / rate for i in idx]
    for i, b in zip(idx, births):
        age = t - b
        if age < 0 or age > life:
            continue
        u = age / life
        ii = i % e["cycle"] if e.get("cycle") else i
        seed = (ii * 0.618) % 1.0
        sway = e["sway"] * math.sin(2 * math.pi * age / 1.7 + seed * 6.283)
        x = e["origin"][0] + dx * e["speed"] * age + (-dy) * sway + wind_drift(b, t)
        y = e["origin"][1] + dy * e["speed"] * age + dx * sway
        sc = e["grow"][0] + (e["grow"][1] - e["grow"][0]) * (u ** 0.8)
        a = e["alpha"] * min(1.0, age / e["fade_in"]) * (1 - u) ** 1.3
        if e.get("thicken") == "pressure":
            p = pressure(2 * math.pi * hz * b)        # the pressure the puff left the boiler at
            a *= 0.2 + 0.8 * p
            sc *= 0.65 + 0.6 * p
        out.append((e["sprites"][ii % len(e["sprites"])], x, y, sc, a))
    return out


def frame(t):
    if LOOP_TURNS and t > LOOP_T - LOOP_FADE:
        w = (t - (LOOP_T - LOOP_FADE)) / LOOP_FADE
        w = w * w * (3 - 2 * w)
        return (frame_raw(t).astype(np.float32) * (1 - w) + frame_raw(t - LOOP_T).astype(np.float32) * w).astype(np.uint8)
    return frame_raw(t)


def frame_raw(t):
    hz = rig["crank_hz"]
    phi = 2 * math.pi * hz * t
    canvas = bg.copy()
    cache = {}
    for l in rig["layers"]:
        if l["name"] == "bg" or l.get("view") == "rerendered":
            continue
        M = transform(l, t, phi, cache)
        cache[l["name"]] = M
        d = l["driver"]
        if d["type"] == "blink" and blink_frame(d, t) != d["show"]:
            continue
        if d["type"] == "strand":
            g = d["strand"]
            parent = strand_pose(d["parent_strand"], d, t) if "parent_strand" in d else None
            Q = strand_pose(g, d, t, parent)
            Qh = np.hstack([Q, np.ones((len(Q), 1))]) @ M.T
            hw = np.array(g["hw"])
            src = [[v - (l["x"], l["y"]) for v in tri] for tri in strand_tris(np.array(g["path"]), hw)]
            draw_mesh(canvas, imgs[l["name"]], src, strand_tris(Qh[:, :2], hw * math.sqrt(abs(np.linalg.det(M[:2, :2])))))
            continue
        if d["type"] == "glow":
            draw(canvas, imgs[l["name"]], M @ T(l["x"], l["y"]), glow_alpha(d, t, phi), additive=True)
        else:
            draw(canvas, imgs[l["name"]], M @ T(l["x"], l["y"]))
    for e in rig["emitters"]:
        for name, x, y, sc, a in particles(e, t, phi, hz):
            sp = rig["sprites"][name]
            M = T(x, y) @ np.diag([sc, sc, 1.0]) @ T(-sp["cx"], -sp["cy"])
            draw(canvas, imgs[name], M, a)
    return (np.clip(canvas, 0, 1) * 255).astype(np.uint8)


if only is not None:
    os.makedirs(OUT, exist_ok=True)
    for t in only:
        cv2.imwrite(f"{OUT}/t{t:05.2f}.png", cv2.cvtColor(frame(t), cv2.COLOR_RGB2BGR))
    print("wrote", len(only), "frames")
    sys.exit()

n = int(round((LOOP_T if LOOP_TURNS else SECS) * FPS))
if OUT.endswith(".mp4") or OUT.endswith(".webm"):
    cmd = ["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", str(FPS), "-i", "-"]
    if OUT.endswith(".mp4"):
        cmd += ["-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "18", "-movflags", "+faststart", OUT]
    else:
        cmd += ["-c:v", "libvpx-vp9", "-b:v", "0", "-crf", "30", "-pix_fmt", "yuv420p", OUT]
    p = subprocess.Popen(cmd, stdin=subprocess.PIPE)
    for i in range(n):
        p.stdin.write(frame(i / FPS).tobytes())
    p.stdin.close()
    p.wait()
    print("wrote", OUT, n, "frames")
else:
    os.makedirs(OUT, exist_ok=True)
    for i in range(n):
        cv2.imwrite(f"{OUT}/f{i:04d}.png", cv2.cvtColor(frame(i / FPS), cv2.COLOR_RGB2BGR))
    print("wrote", n, "frames to", OUT)
