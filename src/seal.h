/* ChaCha20 and Poly1305 as in RFC 8439, for keep.c (and tools/seal-test.py).
 * ULONG has 32 bits; keys, nonces and tags are in the byte order of the RFC */

static ULONG le32(const void *p)
{
    const UBYTE *b = p;
    return b[0] | ((ULONG)b[1] << 8) | ((ULONG)b[2] << 16) | ((ULONG)b[3] << 24);
}

static void put32(void *p, ULONG v)
{
    UBYTE *b = p;
    b[0] = v; b[1] = v >> 8; b[2] = v >> 16; b[3] = v >> 24;
}

#define ROL(v, n) ((v) << (n) | (v) >> (32 - (n)))
#define QR(a, b, c, d) \
    a += b; d ^= a; d = ROL(d, 16); c += d; b ^= c; b = ROL(b, 12); \
    a += b; d ^= a; d = ROL(d, 8);  c += d; b ^= c; b = ROL(b, 7)

/* 64 bytes of the stream */
static void chacha_block(const ULONG *key, ULONG count, const ULONG *nonce, ULONG *out)
{
    ULONG x[16], s[16];
    int i;
    s[0] = 0x61707865; s[1] = 0x3320646e; s[2] = 0x79622d32; s[3] = 0x6b206574;
    for (i = 0; i < 8; i++) s[4 + i] = le32(key + i);
    s[12] = count;
    for (i = 0; i < 3; i++) s[13 + i] = le32(nonce + i);
    for (i = 0; i < 16; i++) x[i] = s[i];
    for (i = 0; i < 10; i++) {
        QR(x[0], x[4], x[8], x[12]);  QR(x[1], x[5], x[9], x[13]);
        QR(x[2], x[6], x[10], x[14]); QR(x[3], x[7], x[11], x[15]);
        QR(x[0], x[5], x[10], x[15]); QR(x[1], x[6], x[11], x[12]);
        QR(x[2], x[7], x[8], x[13]);  QR(x[3], x[4], x[9], x[14]);
    }
    for (i = 0; i < 16; i++) put32(out + i, x[i] + s[i]);
}

static void chacha_xor(const ULONG *key, const ULONG *nonce, UBYTE *b, ULONG n)
{
    ULONG out[16], count = 1, i;
    while (n) {
        ULONG k = n < 64 ? n : 64;
        chacha_block(key, count++, nonce, out);
        for (i = 0; i < k; i++) *b++ ^= ((UBYTE *)out)[i];
        n -= k;
    }
}

/* Poly1305 with numbers of 8 bits: slow and simple, the texts are short.
 * The message is b, filled up with 0 to 16, and the two lengths */
static void poly_step(ULONG *h, const ULONG *r, const UBYTE *m)
{
    ULONG x[17], u = 0;
    int i, j;
    for (i = 0; i < 17; i++) { u += h[i] + (i < 16 ? m[i] : 1); h[i] = u & 255; u >>= 8; }
    for (i = 0; i < 17; i++) {
        x[i] = 0;
        for (j = 0; j < 17; j++) x[i] += h[j] * (j <= i ? r[i - j] : 320 * r[i + 17 - j]);
    }
    for (u = 0, i = 0; i < 16; i++) { u += x[i]; h[i] = u & 255; u >>= 8; }
    u += x[16]; h[16] = u & 3;
    u = 5 * (u >> 2);
    for (i = 0; i < 16; i++) { u += h[i]; h[i] = u & 255; u >>= 8; }
    h[16] += u;
}

static void poly_tag(const ULONG *key, const ULONG *nonce, const UBYTE *b, ULONG n, UBYTE *tag)
{
    ULONG otk[16], h[17], r[17], g[17], u, neg;
    const UBYTE *k = (const UBYTE *)otk;
    UBYTE m[16];
    ULONG at;
    int i;
    chacha_block(key, 0, nonce, otk);
    for (i = 0; i < 17; i++) h[i] = 0;
    for (i = 0; i < 16; i++) r[i] = k[i];
    r[16] = 0;
    r[3] &= 15; r[7] &= 15; r[11] &= 15; r[15] &= 15;
    r[4] &= 252; r[8] &= 252; r[12] &= 252;
    for (at = 0; at < n; at += 16) {
        for (i = 0; i < 16; i++) m[i] = at + i < n ? b[at + i] : 0;
        poly_step(h, r, m);
    }
    for (i = 0; i < 16; i++) m[i] = 0;
    put32(m + 8, n);
    poly_step(h, r, m);
    /* h mod 2^130-5 */
    for (u = 5, i = 0; i < 17; i++) { u += h[i]; g[i] = u & 255; u >>= 8; }
    neg = g[16] & 4 ? 0 : 1;            /* smaller than it: h stays */
    if (!neg) for (i = 0; i < 17; i++) h[i] = g[i];
    for (u = 0, i = 0; i < 16; i++) { u += h[i] + k[16 + i]; tag[i] = u; u >>= 8; }
}

static void seal(const ULONG *key, const ULONG *nonce, UBYTE *b, ULONG n, UBYTE *tag)
{
    chacha_xor(key, nonce, b, n);
    poly_tag(key, nonce, b, n, tag);
}

/* FALSE: changed, damaged, or another key; b is as it was then */
static BOOL unseal(const ULONG *key, const ULONG *nonce, UBYTE *b, ULONG n, const UBYTE *tag)
{
    UBYTE t[16], d = 0;
    int i;
    poly_tag(key, nonce, b, n, t);
    for (i = 0; i < 16; i++) d |= t[i] ^ tag[i];
    if (d)
        return FALSE;
    chacha_xor(key, nonce, b, n);
    return TRUE;
}
