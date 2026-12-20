"""Render the written glue M2 from its own camera (read-back check).

    python verify.py <out.png> [t_ms ...]
"""
import os
import struct
import sys

import numpy as np

import wowdata as W  # noqa: sets sys.path for blp
import blp as BLP
import export as E
import preview


def track_values(d, off, fmt):
    interp, gs, tc, to, vc, vo = struct.unpack_from("<hh4I", d, off)
    n, p = struct.unpack_from("<2I", d, vo)
    m, q = struct.unpack_from("<2I", d, to)
    sz = struct.calcsize("<" + fmt)
    ts = struct.unpack_from("<%dI" % m, d, q)
    vals = [struct.unpack_from("<" + fmt, d, p + sz * i) for i in range(n)]
    return interp, ts, vals


def load(m2_path):
    d = open(m2_path, "rb").read()
    s = open(m2_path[:-3] + "00.skin", "rb").read()
    arr = lambda o: struct.unpack_from("<2I", d, o)
    nv, ov = arr(0x3C)
    raw = np.frombuffer(d, np.uint8, nv * 48, ov).reshape(nv, 48)
    pos = raw[:, 0:12].copy().view(np.float32)
    nrm = raw[:, 20:32].copy().view(np.float32)
    uv = raw[:, 32:40].copy().view(np.float32)
    nt, ot = arr(0x50)
    texs = []
    for i in range(nt):
        ty, fl, ln, no = struct.unpack_from("<4I", d, ot + 16 * i)
        texs.append((d[no:no + ln - 1].decode(), fl))
    nr, orf = arr(0x70)
    rfs = [struct.unpack_from("<HH", d, orf + 4 * i) for i in range(nr)]
    nc, oc = arr(0x48)
    cols = [track_values(d, oc + 40 * i, "3f")[2][0] for i in range(nc)]
    ncam, ocam = arr(0x110)
    ocam += 100 * int(os.environ.get("WSG_CAM", "0"))     # which camera to render from
    cam = d[ocam:ocam + 100]
    fov = struct.unpack_from("<f", cam, 4)[0]
    pbase = np.array(struct.unpack_from("<3f", cam, 36))
    tbase = np.array(struct.unpack_from("<3f", cam, 68))
    _i, pts, pvals = track_values(d, ocam + 16, "9f")
    sarr = lambda o: struct.unpack_from("<2I", s, o)
    nsv, osv = sarr(4); sv = np.frombuffer(s, np.uint16, nsv, osv)
    nsi, osi = sarr(12); si = np.frombuffer(s, np.uint16, nsi, osi)
    nsub, osub = sarr(28)
    subs = [struct.unpack_from("<10H", s, osub + 48 * k) for k in range(nsub)]
    nb, ob = sarr(36)
    bats = [struct.unpack_from("<bbHHHhHHHHHHH", s, ob + 24 * k) for k in range(nb)]
    return dict(pos=pos, nrm=nrm, uv=uv, texs=texs, rfs=rfs, cols=cols, fov=fov, pbase=pbase,
                tbase=tbase, pts=pts, pvals=pvals, sv=sv, si=si, subs=subs, bats=bats)


def cam_at(m, t):
    ts, vals = m["pts"], m["pvals"]
    t = t % ts[-1] if ts[-1] else 0
    for i in range(len(ts) - 1):
        if ts[i] <= t <= ts[i + 1]:
            f = (t - ts[i]) / (ts[i + 1] - ts[i])
            f = f * f * (3 - 2 * f)                 # hermite, zero tangents
            a, b = np.array(vals[i][:3]), np.array(vals[i + 1][:3])
            return m["pbase"] + a + (b - a) * f
    return m["pbase"] + np.array(vals[0][:3])


def main():
    out = sys.argv[1]
    times = [int(x) for x in sys.argv[2:]] or [0]
    stage = E.STAGE
    m2p = os.path.join(stage, *E.GLUE_DIR.split("\\"), E.MODEL_NAME + ".m2")
    m = load(m2p)
    draws = []
    for b in m["bats"]:
        flags, prio, shader, subi, geo, coli, mati, layer, tcount, texi = b[:10]
        sm = m["subs"][subi]
        ist = sm[4] + (sm[1] << 16)
        tri = m["si"][ist:ist + sm[5]].astype(np.int64).reshape(-1, 3)
        used = np.unique(tri)
        remap = np.full(len(m["pos"]), -1, np.int64); remap[used] = np.arange(len(used))
        path, tfl = m["texs"][texi]
        local = os.path.join(stage, *path.split("\\"))
        key = path
        arr = None
        if os.path.exists(local):
            arr = np.asarray(BLP.Blp(open(local, "rb").read()).image(0).convert("RGBA"), np.float32) / 255
            key = "local:" + path
        rf, blend = m["rfs"][mati]
        col = np.ones(3, np.float32) if coli < 0 else np.array(m["cols"][coli], np.float32)
        draws.append({"pos": m["pos"][used], "nrm": m["nrm"][used], "uv": m["uv"][used],
                      "idx": remap[tri], "blend": blend if blend in (0, 1) else 2 if blend != 4 else 4,
                      "unlit": True, "two_sided": True, "texkey": key, "texarr": arr,
                      "wrap": (bool(tfl & 1), bool(tfl & 2)),
                      "col": np.tile(col, (len(used), 1))})
    R = preview.Renderer()
    for t in times:
        eye = cam_at(m, t)
        for size, tag in (((1600, 900), "169"), ((2150, 900), "219")):
            p = out.replace(".png", "_%d_%s.png" % (t, tag))
            R.render(draws, tuple(eye), tuple(m["tbase"]), size, m["fov"], p, hazek=0.0, near=0.5)
            print(p)


if __name__ == "__main__":
    main()
