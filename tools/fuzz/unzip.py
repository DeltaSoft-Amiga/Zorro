#!/usr/bin/env python3
"""unzip.py [ROUNDS] - src/unzip.c on this computer: archives of every kind against Python's own, then damaged ones (nothing may break)"""
import io, os, random, subprocess, sys, tempfile, zipfile, zlib
H = os.path.dirname(os.path.abspath(__file__)); T = tempfile.mkdtemp(); X = T + "/x"; random.seed(5)
subprocess.run(["gcc", "-g", "-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover", "-I" + H + "/../../src", "-o", X, H + "/unzip.c", H + "/../../src/unzip.c"], check=True)
words = [bytes(random.choices(b"abcdefghij \n", k=random.randint(1, 12))) for _ in range(300)]
def data():
    n = random.choice([0, 1, 2, 50, 700, 9000, 32767, 32768, 32769, 70000, 300000]); k = random.random()
    if k < .3: return random.randbytes(n)
    if k < .7: return b"".join(random.choices(words, k=n // 6 + 1))[:n]
    if k < .8: return bytes(n)
    return b"".join(random.choice([random.randbytes(300), random.choice(words) * 40]) for _ in range(n // 300 + 1))[:n]
class Out(io.RawIOBase):                # cannot seek: sizes come after the data
    def __init__(s): s.b = bytearray()
    def writable(s): return True
    def write(s, d): s.b += d; return len(d)
def run(b, *a):
    open(T + "/a.zip", "wb").write(b); return subprocess.run([X, T + "/a.zip", *a], capture_output=True, text=True)
R = int(sys.argv[1]) if len(sys.argv) > 1 else 300; samples = []
for i in range(R):
    o = Out() if i % 5 == 4 else io.BytesIO(); all_ = b""
    if i % 7 == 3: o.write(b"#!prefix\n" * random.randint(1, 500))
    st = random.choice([zlib.Z_DEFAULT_STRATEGY, zlib.Z_FIXED, zlib.Z_HUFFMAN_ONLY, zlib.Z_RLE]); real = zlib.compressobj
    zipfile._get_compressor.__globals__["zlib"].compressobj = lambda l=-1, m=8, w=-15, *_: real(l, m, w, random.choice([1, 8, 9]), st)
    with zipfile.ZipFile(o, "w", zipfile.ZIP_DEFLATED if i % 11 else zipfile.ZIP_STORED, compresslevel=random.choice([0, 1, 6, 9])) as z:
        z.comment = b"PK\5\6" * random.choice([0, 0, 1, 900])
        for n in range(random.randint(1, 8)): d = data(); z.writestr("d/f%d" % n, d); all_ += d
    zipfile._get_compressor.__globals__["zlib"].compressobj = real
    b = bytes(o.b if isinstance(o, Out) else o.getvalue()); r = run(b, T + "/o")
    if r.returncode or open(T + "/o", "rb").read() != all_: print("WRONG", i, r.stdout, r.stderr[-1500:]); open("/tmp/bad.zip", "wb").write(b); sys.exit(1)
    if len(b) < 40000: samples.append(b)
print(R, "archives right"); bad = 0
for i in range(R * 5):
    b = bytearray(random.choice(samples))
    for _ in range(random.randint(1, 6)): b[random.randrange(len(b))] = random.randrange(256)
    if random.random() < .2: del b[random.randrange(len(b)):]
    r = run(bytes(b)); bad += r.returncode == 1
    if r.returncode not in (0, 1) or r.stderr: print("BROKE", r.returncode, r.stderr[-2500:]); open("/tmp/bad.zip", "wb").write(b); sys.exit(1)
print(R * 5, "damaged ones,", bad, "refused, none broke anything")
