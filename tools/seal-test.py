"""seal-test.py - src/seal.h against the library "cryptography" of Python, on this computer"""
import ctypes, os, random, subprocess, tempfile
from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
here = os.path.dirname(os.path.abspath(__file__))
with tempfile.TemporaryDirectory() as d:
    open(d + "/t.c", "w").write('typedef unsigned int ULONG; typedef unsigned char UBYTE; typedef int BOOL;\n#define TRUE 1\n#define FALSE 0\n#include "%s/../src/seal.h"\n'
        'void s(void *k, void *n, UBYTE *b, ULONG l, UBYTE *t) { seal(k, n, b, l, t); }\nint u(void *k, void *n, UBYTE *b, ULONG l, UBYTE *t) { return unseal(k, n, b, l, t); }\n' % here)
    subprocess.run(["gcc", "-O1", "-Wall", "-shared", "-fPIC", "-o", d + "/t.so", d + "/t.c"], check=True); L = ctypes.CDLL(d + "/t.so")
    bad = 0
    for i in range(20000):
        k = os.urandom(32) if i % 7 else bytes([i % 2 * 255]) * 32; n = os.urandom(12); m = os.urandom(random.randint(1, 600)) if i % 5 else b"\xff" * random.randint(1, 600)
        b = ctypes.create_string_buffer(m, len(m)); t = ctypes.create_string_buffer(16); L.s(k, n, b, len(m), t)
        if b.raw + t.raw != ChaCha20Poly1305(k).encrypt(n, m, None): bad += 1
        x = bytearray(b.raw); x[random.randrange(len(x))] ^= 1 << random.randrange(8); c = ctypes.create_string_buffer(bytes(x), len(x))
        if L.u(k, n, c, len(m), t): bad += 1
        if not L.u(k, n, b, len(m), t) or b.raw != m: bad += 1
print("%d wrong of 20000" % bad)
