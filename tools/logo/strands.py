"""Knot and badge tendrils as strip meshes on their paths: the pose over time and the strip's triangles.

Shared by animate.py and check_strands.py; anim.html carries the same maths in JavaScript."""
import math
import numpy as np

STRAND_LAG, STRAND_RAMP, CURL_EXP = 1.2, 0.35, 1.8


def strand_pose(g, d, t, parent_pose=None):
    """A knot tendril's centreline at t (rig px, before the knot's pulse). Over the driver's period the
    tendril sweeps left to right and back, the sweep travelling out along it (STRAND_LAG) and growing
    from nothing at the base (STRAND_RAMP); its tip is curled toward the body at the left end of the
    sweep and unrolls as it travels right. With the driver's `free_from` set, the tendril is rigid up
    to that fraction of its length and all of this happens over the rest. A branch starts where its
    parent's sample `attach` has moved to and turns with the parent there."""
    P = np.array(g["path"])
    seg = np.diff(P, axis=0)
    ln = np.hypot(*seg.T)
    th = np.arctan2(seg[:, 1], seg[:, 0])
    n = len(ln)
    f = d.get("free_from", 0.0)
    u = np.clip(((np.arange(n) + 0.5) / n - f) / (1 - f), 0, 1)
    w0 = 2 * math.pi * t / d["period"] + g["phase"]
    ramp = np.clip(u / STRAND_RAMP, 0, 1)
    ramp = ramp * ramp * (3 - 2 * ramp)
    curl = 0.5 - 0.5 * math.sin(w0)
    dth = math.radians(d["sway_deg"]) * np.sin(w0 - STRAND_LAG * u) * ramp + \
        g["curl_sign"] * math.radians(d["curl_deg"]) * curl * u ** CURL_EXP
    start = P[0]
    if parent_pose is not None:
        pP, pQ = np.array(d["parent_strand"]["path"]), parent_pose
        a = min(g["attach"], len(pP) - 2)
        rot = math.atan2(*(pQ[a + 1] - pQ[a])[::-1]) - math.atan2(*(pP[a + 1] - pP[a])[::-1])
        dth = dth + rot
        start = pQ[g["attach"]]
    th = th + dth
    return np.vstack([start, start + np.cumsum(np.stack([ln * np.cos(th), ln * np.sin(th)], 1), axis=0)])


def strand_tris(P, hw):
    """The strip's triangles around a centreline: two per segment, from its left and right edges."""
    d = np.gradient(P, axis=0)
    nrm = np.stack([-d[:, 1], d[:, 0]], 1) / np.hypot(*d.T)[:, None]
    L, R = P + nrm * hw[:, None], P - nrm * hw[:, None]
    return [t for i in range(len(P) - 1) for t in ((L[i], R[i], L[i + 1]), (R[i], R[i + 1], L[i + 1]))]
