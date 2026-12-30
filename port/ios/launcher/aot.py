"""port/ios/launcher/aot.py PROGRAM OUT: Mono's compiler, a Mac program, made into a library an iPhone loads. OUT.main says where its main() begins (native.c).
What an older chip does not have is taken care of there too; one instruction is exchanged here, ldapr for ldar, which promises more"""
import struct, sys

with open(sys.argv[1], "rb") as f: b = bytearray(f.read())
if struct.unpack_from("<II", b) != (0xFEEDFACF, 0x0100000C): sys.exit("not a program for arm64")
flags, at, main, text = struct.unpack_from("<I", b, 24)[0], 32, 0, None
struct.pack_into("<I", b, 12, 6); struct.pack_into("<I", b, 24, flags & ~0x200000 | 0x100000)                # a library; not PIE; it hands on no others
for _ in range(struct.unpack_from("<I", b, 16)[0]):
    c, s = struct.unpack_from("<II", b, at)
    if c == 0x32: struct.pack_into("<II", b, at + 8, 2, 15 << 16)                                           # LC_BUILD_VERSION: iOS 15
    elif c == 0x19:                                                                                         # LC_SEGMENT_64
        if b[at + 8:at + 18] == b"__PAGEZERO": struct.pack_into("<QQ", b, at + 24, 0x100000000 - 0x4000, 0x4000)     # 4 GB of nothing: a library may not have that
        for q in range(at + 72, at + 72 + 80 * struct.unpack_from("<I", b, at + 64)[0], 80):
            if b[q:q + 16].rstrip(b"\0") == b"__text": text = struct.unpack_from("<I", b, q + 48)[0], struct.unpack_from("<Q", b, q + 40)[0]
    elif c == 0xE:                                                                                          # LC_LOAD_DYLINKER becomes LC_ID_DYLIB
        if s < 32: sys.exit("no room for the library's name")
        b[at:at + s] = struct.pack("<6I", 0xD, s, 24, 0, 0x10000, 0x10000) + b"aot\0".ljust(s - 24, b"\0")
    elif c == 0x80000028: main = struct.unpack_from("<Q", b, at + 8)[0]                                     # LC_MAIN
    elif c in (0xC, 0x80000018):                                                                            # iOS' frameworks have no Versions
        o = struct.unpack_from("<I", b, at + 8)[0]; n = bytes(b[at + o:at + s]).split(b"\0")[0]
        for v in (b"/Versions/A/", b"/Versions/C/"): n = n.replace(v, b"/")
        b[at + o:at + s] = n.ljust(s - o, b"\0")
    at += s
if not main or not text: sys.exit("no main() in it")
for old, new in ((b"\0_pthread_jit_write_protect_np\0", b"\0_pthread_yield_np\0"), (b"\0_syslog$DARWIN_EXTSN\0", b"\0_syslog\0")):      # iOS has them not, and here they are not called or the same
    if b.count(old) < 1: sys.exit("%s is not there" % old.decode())
    b = b.replace(old, new.ljust(len(old), b"\0"))
for p in range(text[0], text[0] + text[1] // 4 * 4, 4):
    w = struct.unpack_from("<I", b, p)[0]
    if w & 0x3FFFFC00 == 0x38BFC000: struct.pack_into("<I", b, p, w & 0xC00003FF | 0x08DFFC00)
with open(sys.argv[2], "wb") as f: f.write(b)
with open(sys.argv[2] + ".main", "w") as f: f.write("%d\n" % main)
