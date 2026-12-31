"""Do the trails of ribbon_trails.lua have their own colour? Exit code 1 when one is solid white or not there.

  python ribbon_trails_report.py <qa-runs folder>

Picture 1 is without a trail, 2-4 are Sprint's (pale blue), 5-7 Dash's (green). Compared are the two sides of the body in the same
picture, at the height of its chest: the trail is on one of them. `solid` is the share of that side that is burnt out to white, `lift`
by how much it is brighter than the other one, red / green / blue."""
import glob, sys
import numpy as np
from PIL import Image

pictures = [np.asarray(Image.open(f).convert('RGB'), float) for f in sorted(glob.glob(sys.argv[1] + '/*.tga'))]
if len(pictures) != 7: sys.exit(f'CHECK FAIL {len(pictures)} pictures instead of 7')


def sides(p, dash):
    """left and right of the body, where a trail is. Sprint's is long and reaches from the shoulders to the hips, Dash's is neither."""
    h, w = p.shape[:2]; rows = slice(int(h * .48), int(h * (.515 if dash else .57))); far, near = (.38 if dash else .30), .44
    return p[rows, int(w * far):int(w * near)], p[rows, int(w * (1 - near)):int(w * (1 - far))]


def mean(band): return band.reshape(-1, 3).mean(axis=0)


bad = 0
for i, p in enumerate(pictures):
    dash = i > 3; right = i in (2, 5)                                      # there it runs to the left
    trail, bare = sides(p, dash)[::-1] if right else sides(p, dash)
    was, beside = sides(pictures[0], dash)[::-1] if right else sides(pictures[0], dash)
    solid = (trail.min(axis=2) > 235).mean(); r, g, b = mean(trail) - mean(bare) - mean(was) + mean(beside)
    # Blue light on yellow grass: the blue rises most. Green light: the green does. White light does neither: red and green are bright already.
    # Sprint's burns out a little on noon grass even in its own colour. Measured with and without HD models, in its own colour and in white:
    # Sprint 0 to 8% and 33 to 45%, Dash 0% and 2.4 to 34%.
    ok = i == 0 or (solid < .02 and g - r > 4 and b > 6 if dash else solid < .15 and b > 25)
    bad += not ok
    print(f"CHECK {'ok' if ok else 'FAIL'} {i + 1} {'none' if i == 0 else 'Dash' if dash else 'Sprint'}: solid {solid:.1%}, lift {r:+.0f} {g:+.0f} {b:+.0f}")
sys.exit(bad > 0)
