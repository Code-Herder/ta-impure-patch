"""Check that no two knot tendrils touch at any moment of the loop: python check_strands.py <rigdir>

Two tendrils' painted bodies (the strip without its rim allowance) must keep a gap wherever they are
apart at rest; the parts that already meet at rest (the roots at the body, a branch at its parent)
are left out. Exit 1 on a touch."""
import json, math, sys
import numpy as np
from strands import strand_pose

rig = json.load(open(f"{sys.argv[1]}/rig.json"))
A = rig["scale"]
RIM = 2.0 * A
strands = [l for l in rig["layers"] if l["driver"]["type"] == "strand" and l["driver"].get("follow") == "knot"]


def pose(l, t):
    d = l["driver"]
    parent = strand_pose(d["parent_strand"], d, t) if "parent_strand" in d else None
    return strand_pose(d["strand"], d, t, parent)


def clearance(P, hp, Q, hq):
    """Smallest gap between two strips' painted edges, sampled at their centreline points."""
    D = np.hypot(P[:, None, 0] - Q[None, :, 0], P[:, None, 1] - Q[None, :, 1])
    return (D - hp[:, None] - hq[None, :]).min()


worst = {}
rest = {}
for t in np.arange(0, 8, 0.05):
    poses = [pose(l, t) for l in strands]
    for i in range(len(strands)):
        for j in range(i + 1, len(strands)):
            hi = np.maximum(np.array(strands[i]["driver"]["strand"]["hw"]) - RIM, 0.5)
            hj = np.maximum(np.array(strands[j]["driver"]["strand"]["hw"]) - RIM, 0.5)
            # only the samples apart at rest: a gap there must never close
            if (i, j) not in rest:
                P0, Q0 = pose(strands[i], 0.0), pose(strands[j], 0.0)
                Drest = np.hypot(P0[:, None, 0] - Q0[None, :, 0], P0[:, None, 1] - Q0[None, :, 1]) - hi[:, None] - hj[None, :]
                rest[(i, j)] = Drest > 2.0
            P, Q = poses[i], poses[j]
            D = np.hypot(P[:, None, 0] - Q[None, :, 0], P[:, None, 1] - Q[None, :, 1]) - hi[:, None] - hj[None, :]
            m = D[rest[(i, j)]].min() if rest[(i, j)].any() else np.inf
            if m < worst.get((i, j), (np.inf, 0))[0]:
                worst[(i, j)] = (m, t)
bad = False
for (i, j), (m, t) in sorted(worst.items()):
    print(f"{strands[i]['name']} / {strands[j]['name']}: smallest gap {m / A:+.2f} units at t={t:.2f}")
    bad |= m <= 0
sys.exit(1 if bad else 0)
