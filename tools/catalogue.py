#!/usr/bin/env python3
"""catalogue.py - the signed list of versions that ZorroUpdate reads (src/update/catalogue.h has the format)

  catalogue.py make PARTS.txt OUT [SERIAL]   writes and signs it; SERIAL: one more than the last one's, by itself
  catalogue.py check FILE [DIR]              is it signed and right? DIR: compare the packages in it too

PARTS.txt (update/parts.txt; notes.txt next to it: what is new) is the catalogue without sizes and sums: "program VERSION FILE URL" and
"part ID VERSION FILE URL", FILE being the package on this computer; "file" lines of the fonts have only the names.
The key: ~/.config/deltasoft/zorro-catalogue.pem (CATALOGUE_KEY), on the laptop only: never on GitHub, in a log or a
conversation. The spare one next to it signs as well: every ZorroUpdate from 1.1 on knows both."""
import hashlib, os, re, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KEY = os.environ.get("CATALOGUE_KEY", os.path.expanduser("~/.config/deltasoft/zorro-catalogue.pem"))


def keys():
    t = open(HERE + "/src/update/keys.h").read()
    b = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", t))
    return [b[:32], b[32:64]]


def openssl(*a, data=None):
    return subprocess.run(["openssl", *a], input=data, capture_output=True)


def split(b):
    """what is signed, and the signature"""
    m = re.search(rb"\nsignature ([0-9a-f]{128})\n\Z", b)
    return (b[:m.start() + 1], bytes.fromhex(m[1].decode())) if m else (b, None)


def good(b):
    text, sig = split(b)
    if not sig:
        return False
    with tempfile.TemporaryDirectory() as d:
        open(d + "/t", "wb").write(text); open(d + "/s", "wb").write(sig)
        for k in keys():
            open(d + "/k", "wb").write(bytes.fromhex("302a300506032b6570032100") + k)
            if openssl("pkeyutl", "-verify", "-pubin", "-keyform", "DER", "-inkey", d + "/k", "-rawin", "-in", d + "/t", "-sigfile", d + "/s").returncode == 0:
                return True
    return False


def make(src, out, serial=None):
    base = os.path.dirname(os.path.abspath(src))
    if not serial:
        old = open(out, "rb").read() if os.path.exists(out) else b""
        m = re.search(rb"^serial (\d+)$", old, re.M)
        serial = int(m[1]) + 1 if m else 1
    r = ["ZorroCatalogue 1", "serial %d" % int(serial), "date " + time.strftime("%Y-%m-%d")]
    for l in open(src, encoding="utf-8").read().split("\n"):
        w = l.split()
        if not w or l.startswith("#"):
            continue
        if w[0] in ("program", "part"):
            *head, name, url = w
            path = os.path.expanduser(name); path = path if os.path.isabs(path) else os.path.join(base, path)
            b = open(path, "rb").read()
            assert url.startswith("https://") and len(url) < 250 and url.rsplit("/", 1)[1] == os.path.basename(path), l
            l = " ".join(head + [str(len(b)), hashlib.sha256(b).hexdigest(), url])
        elif w[0] == "file":
            f = os.path.expanduser(os.environ.get("FONTS_SRC", "~/Amiga/third_party/extras/fonts")) + "/" + w[1]
            assert len(w[1]) <= 30, w[1] + ": an Amiga disk keeps 30 characters of a name"
            l = " ".join(["file", w[1], str(os.path.getsize(f))] + w[2:])
        r.append(l.rstrip())
    n = base + "/notes.txt"          # what is new, for the window
    if os.path.exists(n):
        i = next(i for i, l in enumerate(r) if l.startswith("program ")) + 1
        r[i:i] = [("note " + l).rstrip() for l in open(n, encoding="utf-8").read().rstrip("\n").split("\n")]
    text = ("\n".join(r) + "\nend\n").encode("latin-1")
    assert len(text) < 60000
    with tempfile.TemporaryDirectory() as d:
        open(d + "/t", "wb").write(text)
        s = openssl("pkeyutl", "-sign", "-rawin", "-inkey", KEY, "-in", d + "/t")
        if s.returncode:
            sys.exit(s.stderr.decode())
    b = text + b"signature " + s.stdout.hex().encode() + b"\n"
    if not good(b):
        sys.exit("the key is not one of src/update/keys.h: ZorroUpdate would not take it")
    open(out, "wb").write(b)
    print("%s: serial %s, %d bytes" % (out, serial, len(b)))


def check(f, d=None):
    b = open(f, "rb").read()
    ok = good(b)
    print("signature:", "good" if ok else "WRONG")
    for l in split(b)[0].decode("latin-1").split("\n"):
        w = l.split()
        if w and w[0] in ("program", "part"):
            ver, size, sha, url = w[-4:]
            say = ""
            if d:
                p = d + "/" + url.rsplit("/", 1)[1]
                x = open(p, "rb").read() if os.path.exists(p) else b""
                same = len(x) == int(size) and hashlib.sha256(x).hexdigest() == sha
                say = "the same" if same else "DIFFERENT or missing"; ok = ok and same
            print(" ", w[1] if w[0] == "part" else "Zorro", ver, size, url, say)
    return ok


if __name__ == "__main__":
    if len(sys.argv) >= 4 and sys.argv[1] == "make":
        make(*sys.argv[2:5])
    elif len(sys.argv) >= 3 and sys.argv[1] == "check":
        sys.exit(0 if check(*sys.argv[2:4]) else 1)
    else:
        sys.exit(__doc__)
