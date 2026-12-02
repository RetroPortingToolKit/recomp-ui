"""Make assets/consoles/vb/img/pad_vb.tga from Evan-Amos's public-domain
photograph of the Virtual Boy controller (source and licence:
assets/consoles/vb/NOTICE.txt).

usage: python make-vb-pad-art.py Virtual-Boy-Controller.jpg OUT.tga [PREVIEW_DIR]

Needs Pillow, numpy and scipy. Download the original file first:
https://upload.wikimedia.org/wikipedia/commons/b/bc/Virtual-Boy-Controller.jpg

Background = near-white pixels (min channel >= BG_MIN, which also takes the
photo's faint floor shadow) connected to the image border. The controller mask
is eroded a few full-resolution pixels to drop the white-blended rim and
softened with a small Gaussian; colours outside the mask are replaced by the
nearest inside colour so the soft edge never carries white. The crop is then
area-averaged down to OUT_W in float premultiplied alpha. The top of the crop
is the top of the left wing, so the cord leaves the picture as a short stub,
the way the N64 pad's does. No colour change, filter or text is applied.
"""
import hashlib
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage as ndi

SOURCE_SHA256 = 'dab111ded7d4416cf35af99c15b9031fd5d7fcdb2ed5ee4917d6d8094902c740'
BG_MIN = 245
POCKET_MIN_AREA = 4000
ERODE_PX = 3
BLUR_SIGMA = 1.2
OUT_W = 320
MARGIN = 6


def main():
    src, out_tga = Path(sys.argv[1]), Path(sys.argv[2])
    prev_dir = Path(sys.argv[3]) if len(sys.argv) > 3 else None
    digest = hashlib.sha256(src.read_bytes()).hexdigest()
    if digest != SOURCE_SHA256:
        sys.exit(f'{src}: SHA-256 {digest} is not the Commons original {SOURCE_SHA256}')

    rgb = np.asarray(Image.open(src).convert('RGB'))
    h, w, _ = rgb.shape

    # Background: near-white regions touching the border, plus any enclosed
    # near-white pocket too large to be a highlight on the plastic.
    lab, n = ndi.label(rgb.min(axis=2) >= BG_MIN)
    bg_ids = set(np.unique(np.concatenate([lab[0], lab[-1], lab[:, 0], lab[:, -1]]))) - {0}
    areas = ndi.sum(np.ones_like(lab), lab, index=np.arange(1, n + 1))
    bg_ids |= {i for i, a in enumerate(areas, start=1) if a >= POCKET_MIN_AREA}
    obj = ~np.isin(lab, list(bg_ids))

    # Keep the controller only (drops isolated JPEG specks in the backdrop).
    olab, on = ndi.label(obj)
    if on > 1:
        oareas = ndi.sum(np.ones_like(olab), olab, index=np.arange(1, on + 1))
        obj = olab == 1 + int(np.argmax(oareas))

    obj = ndi.binary_erosion(obj, iterations=ERODE_PX)
    alpha = np.clip(ndi.gaussian_filter(obj.astype(np.float32), BLUR_SIGMA), 0.0, 1.0)
    _, (iy, ix) = ndi.distance_transform_edt(~obj, return_indices=True)
    rgb = rgb[iy, ix]

    ys, xs = np.nonzero(alpha > 0.02)
    left_half = alpha[:, : w // 2] > 0.02
    y0 = int(np.nonzero(left_half.any(axis=1))[0].min())
    x0, x1, y1 = xs.min(), xs.max() + 1, ys.max() + 1
    x0, y0 = max(0, x0 - MARGIN), max(0, y0 - MARGIN)
    x1, y1 = min(w, x1 + MARGIN), min(h, y1 + MARGIN)
    out_h = round(OUT_W * (y1 - y0) / (x1 - x0))

    def box(ch):
        return np.asarray(Image.fromarray(ch.astype(np.float32), 'F').resize((OUT_W, out_h), Image.BOX))

    ac = alpha[y0:y1, x0:x1]
    a_s = box(ac)
    chans = [np.where(a_s > 1e-6, box(rgb[y0:y1, x0:x1, c].astype(np.float32) * ac) / np.maximum(a_s, 1e-6), 0.0)
             for c in range(3)]
    arr = np.clip(np.rint(np.dstack(chans + [a_s * 255.0])), 0, 255).astype(np.uint8)
    arr[arr[..., 3] == 0, :3] = 0
    im = Image.fromarray(arr, 'RGBA')
    im.save(out_tga)
    print(f'wrote {out_tga} {im.size[0]}x{im.size[1]} RGBA')

    if prev_dir:
        prev_dir.mkdir(parents=True, exist_ok=True)
        for name, bgc in (('dark', (24, 20, 22)), ('magenta', (255, 0, 255))):
            comp = Image.alpha_composite(Image.new('RGBA', im.size, bgc + (255,)), im)
            comp.resize((im.width * 3, im.height * 3), Image.NEAREST).save(prev_dir / f'pad_vb_{name}_x3.png')


if __name__ == '__main__':
    main()
