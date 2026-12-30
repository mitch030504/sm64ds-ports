#!/usr/bin/env python3
"""x86c.py's carry(): which xmm registers go with a call and come back, on functions made up for it"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")); import x86c
R = lambda n: 7 << 3 * n                                     # register n, whole
one = lambda f, wrote, *does: (wrote, {f: (list(does)[::-1], [])})      # a function of one block; what it does, in order
end = ("r",)
got = x86c.carry({
    1: one(1, R(3), ("c", 2), ("x", R(1), R(3)), end),       # reads xmm1 after 2, which only calls what writes it
    2: one(2, 0, ("w", 3), end),
    3: one(3, R(1), ("x", 0, R(1)), end),
    4: one(4, R(0), ("x", 0, R(0)), ("c", 5), ("x", R(0), 0), end),     # an argument in xmm0 and a result
    5: one(5, R(0), ("x", R(0), R(0)), end),
    6: one(6, R(2), ("x", 0, R(2)), end),                    # writes xmm2 for itself: nobody looks
    7: one(7, R(0), ("x", 0, R(0)), ("c", 6), ("x", R(0), 0), end),     # keeps xmm0 across 6: stays in its own variable
    8: one(8, R(0), ("x", 0, R(0)), ("c", 9), ("x", R(0), 0), end),     # through a jump
    9: one(9, 0, ("t", 5)),
})
assert got[1][1] == 0 and got[2][1] == got[3][1] == 2 and got[4] == (0, 0) and got[5] == (1, 1) and got[6] == (0, 0) and got[7] == (0, 0) and got[9] == (1, 1), got
print("carry: ok")
