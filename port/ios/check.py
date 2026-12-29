"""port/ios/check.py A.ppm B.ppm: is it the same picture? Two graphics chips round differently at edges: a few pixels may differ."""
import sys
def read(p):
    b = open(p, "rb").read(); head, px = b.split(b"\n", 1)
    return head, px
(h, a), (k, b) = map(read, sys.argv[1:3])
if h != k or len(a) != len(b): sys.exit("other sizes: %s, %s" % (h, k))
far = sum(max(abs(a[i + c] - b[i + c]) for c in range(3)) > 24 for i in range(0, len(a), 3)); part = 100 * far / (len(a) / 3)
print("%.3f%% of the pixels differ" % part)
sys.exit(part > 1)
