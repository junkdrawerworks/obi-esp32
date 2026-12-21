#!/usr/bin/env python3
"""Cellmate case: a remix of MakerWorld 2087559 (OBI Arduino Nano case) for the XIAO ESP32-C3.

Kept from the original, unchanged: the hood that holds the OTOTEC yellow block, the 20 x 4 mm wire slot,
the spade slot, the outer shape that sits on the pack, the lid.
Changed:
  housing  walls raised by RAISE so the crimped spade and its wire clear the lid;
           USB opening enlarged to pass a USB-C plug to a XIAO sitting just behind the wall,
           with a shallow outside counterbore for the plug's overmould.
  cradle   new part: pedestal under the XIAO, a backstop with a hook over the board's far edge,
           and a strut to the far wall, so pushing a plug in can't move the board.
  lid      new post pressing on the backstop, so the cradle can't lift.

Coordinates are the original print frame: x along the box (USB wall at x=0), y across (wire slot at high y),
z = print height with the housing's rim on the bed (so "up in use" is -z). Floor inside face at z=11.4.
Everything is written to *.stl only after the whole run succeeds.
"""
import os, sys, tempfile, numpy as np, trimesh, manifold3d as mf
from shapely.geometry import Polygon

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "source", "OBI_Arduino_Nano_case_lid_Makita_18V.3mf")
OUT = HERE

# ---- parameters (mm) ---------------------------------------------------------------------------
RAISE = 7.0            # extra wall height (spade barrel top sits ~3 mm above the original rim)
FLOOR_IN = 11.4        # original floor's inside face, print z
OPEN_Y = (6.2, 15.15)  # original USB opening, measured
OPEN_Z = (3.9, 7.3)
YC = sum(OPEN_Y) / 2   # 10.675
# XIAO ESP32-C3 (Seeed): PCB 21.0 x 17.8; USB-C receptacle 8.94 x 3.16, sticks out past the PCB edge
X_PCB_L, X_PCB_W, X_PCB_T = 21.0, 17.8, 1.0
X_USB_W, X_USB_H, X_USB_OUT = 8.94, 3.16, 1.0
USB_GAP = 0.3          # receptacle face to wall inside face
# receptacle centre lines up with the original opening's centre: height above floor face
USB_C_ABOVE_FLOOR = FLOOR_IN - sum(OPEN_Z) / 2                  # 5.8
PED = USB_C_ABOVE_FLOOR - (X_PCB_T + X_USB_H / 2)              # pedestal height = PCB underside
NEW_OPEN = (10.0, 4.0)  # plug opening (y, z): passes the 8.4 x 2.6 plug shell with room for error
CBORE = (13.5, 7.5, 0.6)  # outside counterbore for the plug's overmould (y, z, depth)
WALL_IN = 1.0
PCB_X0 = WALL_IN + USB_GAP + X_USB_OUT                          # PCB's USB-end edge
PCB_X1 = PCB_X0 + X_PCB_L
STOP_X0 = PCB_X1 + 0.2                                          # backstop face
STOP_T, STOP_W = 3.0, 7.0
HOOK_OVER, HOOK_T, HOOK_GAP = 0.9, 1.2, 0.25
BASE_T = 1.5
STRUT_Y = (4.0, 7.0); STRUT_H = 3.0; FAR_WALL_IN = 45.5
PED_X = (5.0, 15.0); PED_W = 9.0
POST_W = (2.0, 4.0); POST_CLEAR = 0.2


def to_manifold(m: trimesh.Trimesh) -> mf.Manifold:
    return mf.Manifold(mf.Mesh(vert_properties=np.asarray(m.vertices, np.float32),
                               tri_verts=np.asarray(m.faces, np.uint32)))


def to_trimesh(m: mf.Manifold) -> trimesh.Trimesh:
    g = m.to_mesh()
    return trimesh.Trimesh(np.asarray(g.vert_properties)[:, :3], np.asarray(g.tri_verts), process=True)


def box(x0, x1, y0, y1, z0, z1):
    return mf.Manifold.cube([x1 - x0, y1 - y0, z1 - z0]).translate([x0, y0, z0])


def stadium_x(xa, xb, yc, zc, w, h):
    """A slot through x, w wide (y) and h tall (z) with round ends in z... ends rounded along y."""
    r = h / 2
    cyl = mf.Manifold.cylinder(xb - xa, r, r, 48).rotate([0, 90, 0]).translate([xa, 0, 0])
    a = cyl.translate([0, yc - w / 2 + r, zc]); b = cyl.translate([0, yc + w / 2 - r, zc])
    mid = box(xa, xb, yc - w / 2 + r, yc + w / 2 - r, zc - r, zc + r)
    return a + b + mid


def load_parts():
    s = trimesh.load(SRC, file_type="3mf", force="scene")
    d = s.dump(concatenate=False)
    housing = max(d, key=lambda m: m.extents[2])
    lids = [m for m in d if m is not housing and m.is_watertight]
    lid = lids[0]
    housing = housing.copy(); housing.apply_translation(-housing.bounds[0])
    lid = lid.copy(); lid.apply_translation(-lid.bounds[0])
    return housing, lid


def build():
    housing_t, lid_t = load_parts()
    assert abs(housing_t.extents[2] - 22.0) < 0.01 and abs(lid_t.extents[2] - 4.0) < 0.01

    # ---- housing: raise walls by extruding the rim section ----------------------------------------
    sec = housing_t.section(plane_origin=[0, 0, 0.5], plane_normal=[0, 0, 1])
    loops = sorted(sec.discrete, key=lambda e: -Polygon(e[:, :2]).area)
    ring = Polygon(loops[0][:, :2], [loops[1][:, :2]])
    assert ring.is_valid and abs(ring.area - (46.5 * 24.8 - 44.5 * 22.8)) < 3, ring.area
    from shapely.geometry.polygon import orient
    ccw = lambda coords: np.asarray(orient(Polygon(coords), 1.0).exterior.coords)[:-1]
    cs = mf.CrossSection(ccw(ring.exterior.coords)) - mf.CrossSection(ccw(ring.interiors[0].coords))
    assert abs(cs.area() - ring.area) < 0.5, (cs.area(), ring.area)
    ext = mf.Manifold.extrude(cs, RAISE + 0.6).translate([0, 0, -RAISE])
    H = to_manifold(housing_t) + ext
    # USB: new plug opening through the wall, and the outside counterbore
    zc = sum(OPEN_Z) / 2
    H = H - stadium_x(-1, WALL_IN + 0.5, YC, zc, NEW_OPEN[0], NEW_OPEN[1])
    H = H - stadium_x(-1, CBORE[2], YC, zc, CBORE[0], CBORE[1])
    H = H.translate([0, 0, RAISE])          # rim back on the bed

    # ---- cradle, in housing print frame first (z grows toward the rim, i.e. down in use) ----------
    # heights measured from the floor's inside face, going into the box
    def zf(a):  # height above floor (in use) -> print z (before RAISE shift)
        return FLOOR_IN - a
    y_ped = (YC - PED_W / 2, YC + PED_W / 2)
    y_stop = (YC - STOP_W / 2, YC + STOP_W / 2)
    hook_top = PED + X_PCB_T + HOOK_GAP + HOOK_T
    parts = [
        box(*PED_X, *y_ped, zf(PED), zf(0)),                                    # pedestal
        box(PED_X[1] - 0.5, STOP_X0, YC - 2.0, YC + 2.0, zf(BASE_T), zf(0)),    # bridge (clear of the block arm slot at y>=13)
        box(STOP_X0, STOP_X0 + STOP_T, STRUT_Y[0], y_stop[1], zf(BASE_T), zf(0)),  # backstop foot
        box(STOP_X0, STOP_X0 + STOP_T, *y_stop, zf(hook_top), zf(0)),           # backstop
        box(STOP_X0 - HOOK_OVER, STOP_X0, *y_stop, zf(hook_top), zf(hook_top - HOOK_T)),  # hook over PCB edge
        box(STOP_X0, FAR_WALL_IN - 0.3, *STRUT_Y, zf(STRUT_H), zf(0)),         # strut to the far wall
    ]
    C = parts[0]
    for p in parts[1:]:
        C = C + p
    C_in_frame = C.translate([0, 0, RAISE])

    # ---- lid post: lid sits on the raised rim; in lid print frame z grows into the box ------------
    rim_above_floor = FLOOR_IN + RAISE
    post_len = rim_above_floor - hook_top - POST_CLEAR
    px = (STOP_X0 + 0.5, STOP_X0 + 0.5 + POST_W[0]); py = (YC - POST_W[1] / 2, YC + POST_W[1] / 2)
    L = to_manifold(lid_t) + box(*px, *py, 1.0, 1.2 + post_len)

    # ---- XIAO and plug, for the clearance checks only --------------------------------------------
    pcb = box(PCB_X0, PCB_X1, YC - X_PCB_W / 2, YC + X_PCB_W / 2, zf(PED + X_PCB_T), zf(PED))
    usb = box(PCB_X0 - X_USB_OUT, PCB_X0 + 7.35 - X_USB_OUT, YC - X_USB_W / 2, YC + X_USB_W / 2,
              zf(PED + X_PCB_T + X_USB_H), zf(PED + X_PCB_T))
    plug = box(-8, PCB_X0 - X_USB_OUT, YC - 4.2, YC + 4.2,
               zf(USB_C_ABOVE_FLOOR + 1.3), zf(USB_C_ABOVE_FLOOR - 1.3))
    shield = box(PCB_X0 + 4, PCB_X1 - 2, YC - 6.5, YC + 6.5, zf(PED + X_PCB_T + 3.0), zf(PED + X_PCB_T))
    xiao = (pcb + usb + shield).translate([0, 0, RAISE])
    plug = plug.translate([0, 0, RAISE])
    # lid placed on the housing: lid print z=0 is its top face; in housing print frame the rim is z=0
    lid_in_frame = L.translate([0, 0, -1.2])  # plate above the rim (z<0), lip and post into the box
    return H, C, C_in_frame, L, lid_in_frame, xiao, plug, dict(PED=PED, hook_top=hook_top, post_len=post_len,
                                                                 PCB_X0=PCB_X0, STOP_X0=STOP_X0,
                                                                 orig_vol=housing_t.volume, ring_vol=ring.area * RAISE)


def vol(m):
    return m.volume() if hasattr(m, "volume") else m.get_properties().volume


def checks(H, C_f, lid_f, xiao, plug, info):
    errs = []
    added = vol(H) - info["orig_vol"]
    print(f"  housing volume added {added:.0f} mm^3 (wall ring is about {info['ring_vol']:.0f})")
    if not (0.8 * info["ring_vol"] < added < 1.05 * info["ring_vol"]):
        errs.append("housing volume is off: the wall extension is wrong")
    # the box must be open at the rim
    if vol(H ^ box(5, 40, 5, 18, 0, 2)) > 0.01:
        errs.append("rim is capped")
    def inter(a, b):
        return vol(a ^ b)
    for name, a, b in [("cradle vs housing", C_f, H), ("XIAO vs housing", xiao, H), ("XIAO vs cradle", xiao, C_f),
                       ("plug vs housing", plug, H), ("lid vs cradle", lid_f, C_f), ("lid vs XIAO", lid_f, xiao)]:
        v = inter(a, b)
        print(f"  {name:20s} overlap {v:.3f} mm^3")
        if v > 0.01:
            errs.append(name)
    # backstop really catches the PCB: pushing the XIAO +0.3 mm must hit the cradle
    v = inter(xiao.translate([0.35, 0, 0]), C_f)
    print(f"  XIAO pushed 0.35 mm  overlap {v:.3f} mm^3 (must be > 0)")
    if v <= 0: errs.append("backstop does not stop the board")
    v = inter(xiao.translate([0, 0, -0.5]), C_f)   # lifting the board in use = -z in print frame? up in use is -z
    print(f"  XIAO lifted 0.5 mm   overlap {v:.3f} mm^3 (hook, must be > 0)")
    if v <= 0: errs.append("hook does not hold the board down")
    v = inter(C_f.translate([0, 0, -0.5]), lid_f)
    print(f"  cradle lifted 0.5 mm overlap with lid post {v:.3f} mm^3 (must be > 0)")
    if v <= 0: errs.append("lid post does not hold the cradle")
    return errs


def write_stl(m, name):
    t = to_trimesh(m)
    assert t.is_watertight, name
    path = os.path.join(OUT, name)
    fd, tmp = tempfile.mkstemp(suffix=".stl", dir=OUT); os.close(fd)
    t.export(tmp)
    os.replace(tmp, path)
    print(f"  wrote {name}: {np.round(t.extents, 2).tolist()} mm, {t.volume / 1000:.2f} cm^3")


if __name__ == "__main__":
    H, C, C_f, L, lid_f, xiao, plug, info = build()
    print({k: round(v, 2) for k, v in info.items()})
    errs = checks(H, C_f, lid_f, xiao, plug, info)
    if errs:
        print("CHECKS FAILED:", errs); sys.exit(1)
    # cradle prints base-down: flip so its floor face is on the bed
    C_print = C.mirror([0, 0, 1])
    C_print = C_print.translate([0, 0, -C_print.bounding_box()[2]])
    write_stl(H.translate([0, 0, 0]), "cellmate_housing.stl")
    write_stl(C_print, "cellmate_cradle.stl")
    write_stl(L, "cellmate_lid.stl")
    print("case OK")


def section_figure(path):
    """Top view (as seen in use, looking into the box) and a side section through the USB axis."""
    import matplotlib; matplotlib.use("Agg"); import matplotlib.pyplot as plt
    H, C, C_f, L, lid_f, xiao, plug, info = build()
    Ht, Ct, Xt, Lt = (to_trimesh(m) for m in (H, C_f, xiao, lid_f))
    fig, ax = plt.subplots(1, 2, figsize=(14, 5))
    a = ax[0]; a.set_title("Plan at 1 mm above the floor (housing, cradle) + XIAO outline")
    zfl = FLOOR_IN + RAISE
    for m, z, c in [(Ht, zfl - 1.0, "k"), (Ct, zfl - 1.0, "tab:orange"), (Ct, zfl - 4.5, "tab:red"), (Xt, zfl - PED - 0.5, "tab:blue")]:
        s = m.section(plane_origin=[0, 0, z], plane_normal=[0, 0, 1])
        if s is not None:
            for e in s.discrete: a.plot(e[:, 0], e[:, 1], c, lw=1)
    a.set_aspect("equal"); a.invert_yaxis(); a.grid(True, lw=.3); a.set_xlabel("x (USB wall at 0)"); a.set_ylabel("y (wire slot side at bottom)")
    a = ax[1]; a.set_title(f"Section at y={YC:.2f} (USB axis), lid on; up in use is up")
    for m, c in [(Ht, "k"), (Ct, "tab:orange"), (Xt, "tab:blue"), (Lt, "tab:green")]:
        s = m.section(plane_origin=[0, YC, 0], plane_normal=[0, 1, 0])
        if s is not None:
            for e in s.discrete: a.plot(e[:, 0], -e[:, 2], c, lw=1)
    a.set_aspect("equal"); a.grid(True, lw=.3)
    plt.tight_layout(); plt.savefig(path, dpi=80)


if __name__ == "__main__" and len(sys.argv) > 1 and sys.argv[1] == "--figure":
    section_figure(sys.argv[2])


def layout_figure(path):
    """Labelled plan of the case as seen from above in use, plus the USB-axis section. For guide step 4.1."""
    import matplotlib; matplotlib.use("Agg"); import matplotlib.pyplot as plt
    from matplotlib.patches import Polygon as P
    H, C, C_f, L, lid_f, xiao, plug, info = build()
    Ht, Ct, Xt, Lt = (to_trimesh(m) for m in (H, C_f, xiao, lid_f))
    zfl = FLOOR_IN + RAISE
    fig, ax = plt.subplots(1, 2, figsize=(13, 5.4), gridspec_kw=dict(width_ratios=[1.25, 1]))
    a = ax[0]
    def fill(mesh, z, fc, ec, lw=1.0, alpha=1.0):
        s = mesh.section(plane_origin=[0, 0, z], plane_normal=[0, 0, 1])
        if s is None: return
        polys = s.to_2D()[0].polygons_full if hasattr(s, "to_2D") else []
        T = s.to_2D()[1]
        for pg in polys:
            ext = np.c_[np.asarray(pg.exterior.coords), np.zeros(len(pg.exterior.coords)), np.ones(len(pg.exterior.coords))]
            xy = (T @ ext.T).T[:, :2]
            a.add_patch(P(xy, closed=True, fc=fc, ec=ec, lw=lw, alpha=alpha))
            for hole in pg.interiors:
                h = np.c_[np.asarray(hole.coords), np.zeros(len(hole.coords)), np.ones(len(hole.coords))]
                hxy = (T @ h.T).T[:, :2]
                a.add_patch(P(hxy, closed=True, fc="white", ec=ec, lw=lw))
    fill(Ht, zfl + 0.8, "#e2e2e2", "#555", lw=0.9)   # inside the floor: shows its slots as white
    fill(Ht, zfl - 0.3, "#9a9a9a", "#333")          # just above the floor: walls and shelves
    fs = Ht.section(plane_origin=[0, 0, zfl + 0.8], plane_normal=[0, 0, 1])   # floor slots, outlined on top
    for e in fs.discrete:
        if np.ptp(e[:, 0]) < 40: a.fill(e[:, 0], e[:, 1], fc="white", ec="#222", lw=1.0, zorder=3)
    fill(Ct, zfl - 0.5, "#f0a020", "#8a5a00")         # cradle footprint
    fill(Ct, zfl - (info["hook_top"] - 0.3), "#c0392b", "#7b1d12")   # backstop + hook
    s = Xt.section(plane_origin=[0, 0, zfl - PED - 0.5], plane_normal=[0, 0, 1])
    for e in s.discrete: a.plot(e[:, 0], e[:, 1], color="#1f5fbf", lw=1.6, ls="--")
    # pads on the XIAO edges
    for k in range(7):
        x = PCB_X0 + (X_PCB_L - 15.24) / 2 + 2.54 * k
        a.plot([x], [YC + X_PCB_W / 2], "s", ms=4, color="#1f5fbf"); a.plot([x], [YC - X_PCB_W / 2], "s", ms=4, color="#1f5fbf")
    x1 = PCB_X0 + (X_PCB_L - 15.24) / 2
    a.annotate("D1", (x1 + 2.54, YC + X_PCB_W / 2), (x1 + 2.0, YC + X_PCB_W / 2 - 3.2), fontsize=8, color="#1f5fbf")
    a.annotate("D2", (x1 + 5.08, YC + X_PCB_W / 2), (x1 + 4.6, YC + X_PCB_W / 2 - 3.2), fontsize=8, color="#1f5fbf")
    a.annotate("GND", (x1 + 2.54, YC - X_PCB_W / 2), (x1 + 1.2, YC - X_PCB_W / 2 + 3.6), fontsize=8, color="#1f5fbf")
    lab = dict(fontsize=8.5, ha="center")
    a.text(26, 25.6, "wire slot: the ribbon comes up here\n(yellow block in the hood under the floor)", fontsize=8.5, ha="center", va="top")
    a.annotate("spade slot (1 mm)", (42.6, 15.5), (40.5, 19.2), fontsize=8.5, ha="center", arrowprops=dict(arrowstyle="->", lw=0.8))
    a.text(-3.2, YC, "USB-C\nopening", fontsize=8.5, ha="center", va="center", rotation=90)
    a.text(10, YC, "pedestal", **lab)
    a.annotate("backstop + hook", (25.0, YC - 2.0), (30.5, YC + 1.0), fontsize=8, color="#7b1d12", arrowprops=dict(arrowstyle="->", lw=0.8, color="#7b1d12"))
    a.text(35, 5.5, "strut to the far wall", fontsize=8, ha="center", va="center")
    a.text(12.5, 0.2, "XIAO, shield up (dashed)", fontsize=8.5, ha="center", color="#1f5fbf", va="bottom")
    a.text(47.6, YC, "far wall", fontsize=8.5, rotation=90, va="center")
    a.set_xlim(-5, 49); a.set_ylim(28.5, -2.5); a.set_aspect("equal"); a.axis("off")
    a.set_title("Looking down into the box, lid off (USB wall on the left)", fontsize=10)
    b = ax[1]
    for m, fc, ec in [(Ht, "#d9d9d9", "#333"), (Ct, "#f0a020", "#8a5a00"), (Xt, "#9ec5ff", "#1f5fbf"), (Lt, "#b7e1b0", "#2d7a2d")]:
        s = m.section(plane_origin=[0, YC, 0], plane_normal=[0, 1, 0])
        if s is None: continue
        for e in s.discrete:
            b.add_patch(P(np.c_[e[:, 0], zfl - e[:, 2]], closed=True, fc=fc, ec=ec, lw=0.8))
    b.annotate("plug goes in here", (0, USB_C_ABOVE_FLOOR), (-14, USB_C_ABOVE_FLOOR + 6), fontsize=8.5,
               arrowprops=dict(arrowstyle="->", lw=0.8))
    b.text(12, PED + 4.6, "XIAO", fontsize=8.5, color="#1f5fbf", ha="center")
    b.text(25, 9.2, "lid post", fontsize=8.5, color="#2d7a2d", ha="left")
    b.text(10, 0.6, "cradle", fontsize=8.5, color="#8a5a00", ha="center")
    b.text(36, -1.9, "floor (hood is under it, not in this cut)", fontsize=8, ha="center")
    b.set_xlim(-16, 48); b.set_ylim(-3.5, zfl + 3); b.set_aspect("equal"); b.axis("off")
    b.set_title("Side cut through the USB socket, lid on", fontsize=10)
    plt.tight_layout(); plt.savefig(path, dpi=110)


if __name__ == "__main__" and len(sys.argv) > 1 and sys.argv[1] == "--layout":
    layout_figure(sys.argv[2])
