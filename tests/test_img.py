"""Round-trip tests for tools/img.py and tools/pak.py using synthetic images only.

Run: ./bin/python -I tests/test_img.py
"""
import os
import sys
import tempfile

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import img  # noqa: E402
import pak  # noqa: E402

fails = 0


def check(cond, msg):
    global fails
    if not cond:
        fails += 1
        print("FAIL:", msg)


def premul(a):
    a = a.copy()
    a[..., :3] = (a[..., :3].astype(np.uint32) * a[..., 3:4] // 255).astype(np.uint8)
    return a


rng = np.random.default_rng(1)

# Exact palette image (<=255 colors) must round-trip losslessly as T8.
pal = rng.integers(0, 256, (40, 4), dtype=np.uint8)
pal[:, 3] = 255
px = premul(pal[rng.integers(0, 40, (37, 53))])
payload, info = img.encode_texture(px, (100, 70))
check(info["psm"] == "T8", f"exact -> T8, got {info['psm']}")
check(np.array_equal(img.decode_texture(payload), px), "T8 lossless round trip")
check(info["tw"] == 64 and info["th"] == 64, f"pow2 {info['tw']}x{info['th']}")
check(info["bw"] % 16 == 0 and info["bw"] > 53 and info["bh"] % 8 == 0 and info["bh"] > 37, f"buffer {info['bw']}x{info['bh']}")

# Edge replication: border column/row equals last content column/row.
payload, info = img.encode_texture(px, (100, 70))
import struct  # noqa: E402
_, psm, _, w_, h_, tw_, th_, _, _, cc, bw_, bh_ = struct.unpack_from(img.TEX_HDR_FMT, payload)
raw = np.frombuffer(payload, np.uint8, bw_ * bh_, img.TEX_HDR_SIZE + cc * 4)
lin = raw.reshape(bh_ // 8, bw_ // 16, 8, 16).transpose(0, 2, 1, 3).reshape(bh_, bw_)
check(np.array_equal(lin[:h_, w_], lin[:h_, w_ - 1]), "right border replicated")
check(np.array_equal(lin[h_, :w_ + 1], lin[h_ - 1, :w_ + 1]), "bottom border replicated")

# Smooth opaque gradient -> dithered 5650, error bounded.
y, x = np.mgrid[0:100, 0:200]
grad = np.stack([x * 255 // 199, y * 255 // 99, (x + y) * 255 // 298, np.full_like(x, 255)], -1).astype(np.uint8)
payload, info = img.encode_texture(grad, (200, 100))
check(info["psm"] == "5650", f"gradient -> 5650, got {info['psm']}")
dec = img.decode_texture(payload).astype(int)
check(np.abs(dec - grad).max() <= 9, f"5650 max err {np.abs(dec - grad).max()}")

# Smooth alpha gradient -> 4444.
a = np.zeros((64, 64, 4), np.uint8)
a[..., 0] = 200
a[..., 1] = x[:64, :64] * 4
a[..., 2] = y[:64, :64] * 4
a[..., 3] = (x[:64, :64] * 4).clip(0, 255)
a = premul(a)
payload, info = img.encode_texture(a, (64, 64))
check(info["psm"] in ("4444", "T8"), f"alpha grad psm {info['psm']}")
check(np.abs(img.decode_texture(payload).astype(int) - a).max() <= 20, "alpha grad err")

# Animation grid scaling keeps integral frames.
sheet = Image.fromarray(rng.integers(0, 256, (35, 35 * 4, 4), dtype=np.uint8), "RGBA")
out = img.scale_image(sheet, 0.375, (35, 35))
check(out.shape[:2] == (13, 52), f"grid scaled shape {out.shape}")

# Pixel-art half scale: 35px frames -> 18px frames (padded), exact 2x2 box average.
out = img.scale_image(sheet, 0.5, (35, 35))
check(out.shape[:2] == (18, 72), f"half grid shape {out.shape}")
solid = Image.new("RGBA", (4, 2), (200, 100, 50, 255))
check(np.array_equal(img.scale_image(solid, 0.5)[0, 0], [200, 100, 50, 255]), "half box solid")

# Lossy T8: fully transparent pixels must stay exactly transparent.
noisy = rng.integers(0, 256, (40, 40, 4), dtype=np.uint8)
noisy[..., 3] = np.where(rng.random((40, 40)) < 0.5, 0, 255)
noisy = premul(noisy)
payload, info = img.encode_texture(noisy, (40, 40), force_psm=img.PSM_T8)
dec = img.decode_texture(payload)
check(not np.any(dec[noisy[..., 3] == 0]), "lossy T8 keeps transparent pixels transparent")

# PAK round trip.
with tempfile.TemporaryDirectory() as d:
    w = pak.PakWriter()
    w.add("a/b.xml", pak.TYPE_DATA, b"<x>" * 100, compress=True)
    w.add("c.bin", pak.TYPE_RAW, b"\x01\x02\x03")
    path = os.path.join(d, "t.pak")
    w.write(path)
    r = pak.PakReader(path)
    check(r.read("a/b.xml") == b"<x>" * 100, "pak zlib entry")
    check(r.read("c.bin") == b"\x01\x02\x03", "pak raw entry")
    check(all(e[0] % 64 == 0 for e in r.entries.values()), "pak alignment")
    check(pak.fnv1a32("") == 0x811C9DC5 and pak.fnv1a32("a") == 0xE40C292C, "fnv1a32")

print("python tests:", "FAIL" if fails else "ok")
sys.exit(1 if fails else 0)
