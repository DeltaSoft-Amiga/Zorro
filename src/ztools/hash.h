/* SHA-256, SHA-1, MD5 and CRC-32 of a stream of bytes, as text. (RFC 6234, 3174 and 1321; the 68000 is big endian) */
typedef struct {
    int   kind;                         /* 0 SHA-256, 1 SHA-1, 2 MD5, 3 CRC-32 */
    ULONG s[8], hi, lo, fill;           /* bits so far */
    UBYTE b[64];
} Hash;

static const ULONG sha_k[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,
    0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,
    0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,
    0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,
    0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,
    0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
static const ULONG md5_k[64] = {
    0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,0x698098d8,0x8b44f7af,0xffff5bb1,
    0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,
    0xd8a1e681,0xe7d3fbc8,0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,0xfffa3942,
    0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,
    0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,
    0x85845dd1,0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391 };
static const UBYTE md5_r[16] = { 7,12,17,22, 5,9,14,20, 4,11,16,23, 6,10,15,21 };
static ULONG crc_t[256];

#define ROR(x, n) ((x) >> (n) | (x) << (32 - (n)))
#define ROL(x, n) ((x) << (n) | (x) >> (32 - (n)))

static void hash_block(Hash *h, const UBYTE *p)
{
    ULONG w[80], a = h->s[0], b = h->s[1], c = h->s[2], d = h->s[3], e = h->s[4], t;
    int i;
    if (h->kind == 2) {
        for (i = 0; i < 16; i++, p += 4)
            w[i] = p[0] | (ULONG)p[1] << 8 | (ULONG)p[2] << 16 | (ULONG)p[3] << 24;
        for (i = 0; i < 64; i++) {
            ULONG f, r = md5_r[(i >> 4) * 4 + (i & 3)];
            int g;
            if (i < 16)      { f = (b & c) | (~b & d); g = i; }
            else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
            else if (i < 48) { f = b ^ c ^ d;          g = (3 * i + 5) & 15; }
            else             { f = c ^ (b | ~d);       g = (7 * i) & 15; }
            f += a + md5_k[i] + w[g];
            a = d; d = c; c = b;
            b += ROL(f, r);
        }
        h->s[0] += a; h->s[1] += b; h->s[2] += c; h->s[3] += d;
        return;
    }
    for (i = 0; i < 16; i++, p += 4)
        w[i] = (ULONG)p[0] << 24 | (ULONG)p[1] << 16 | (ULONG)p[2] << 8 | p[3];
    if (h->kind == 1) {
        for (; i < 80; i++) {
            t = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16];
            w[i] = ROL(t, 1);
        }
        for (i = 0; i < 80; i++) {
            if (i < 20)      t = ((b & c) | (~b & d)) + 0x5a827999;
            else if (i < 40) t = (b ^ c ^ d) + 0x6ed9eba1;
            else if (i < 60) t = ((b & c) | (b & d) | (c & d)) + 0x8f1bbcdc;
            else             t = (b ^ c ^ d) + 0xca62c1d6;
            t += ROL(a, 5) + e + w[i];
            e = d; d = c; c = ROR(b, 2); b = a; a = t;
        }
    } else {
        ULONG f = h->s[5], g = h->s[6], k = h->s[7], u;
        for (; i < 64; i++) {
            t = w[i - 15]; u = w[i - 2];
            w[i] = w[i - 16] + (ROR(t, 7) ^ ROR(t, 18) ^ t >> 3) + w[i - 7] + (ROR(u, 17) ^ ROR(u, 19) ^ u >> 10);
        }
        for (i = 0; i < 64; i++) {
            t = k + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + sha_k[i] + w[i];
            u = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            k = g; g = f; f = e; e = d + t; d = c; c = b; b = a; a = t + u;
        }
        h->s[5] += f; h->s[6] += g; h->s[7] += k;
    }
    h->s[0] += a; h->s[1] += b; h->s[2] += c; h->s[3] += d; h->s[4] += e;
}

static void hash_begin(Hash *h, int kind)
{
    static const ULONG s2[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    static const ULONG s1[8] = { 0x67452301,0xefcdab89,0x98badcfe,0x10325476,0xc3d2e1f0,0,0,0 };
    ULONG i, j, c;
    h->kind = kind;
    h->hi = h->lo = h->fill = 0;
    for (i = 0; i < 8; i++)
        h->s[i] = kind == 0 ? s2[i] : kind == 3 ? ~0UL : s1[i];
    if (kind == 3 && !crc_t[1])
        for (i = 0; i < 256; i++) {
            for (c = i, j = 0; j < 8; j++)
                c = c & 1 ? c >> 1 ^ 0xEDB88320 : c >> 1;
            crc_t[i] = c;
        }
}

static void hash_add(Hash *h, const UBYTE *p, ULONG n)
{
    ULONG was = h->lo;
    if (h->kind == 3) {
        ULONG c = h->s[0];
        while (n--)
            c = crc_t[(c ^ *p++) & 255] ^ c >> 8;
        h->s[0] = c;
        return;
    }
    h->lo += n << 3;
    h->hi += (n >> 29) + (h->lo < was);
    while (n) {
        ULONG k = 64 - h->fill;
        if (!h->fill && n >= 64) {
            hash_block(h, p);
            p += 64;
            n -= 64;
            continue;
        }
        if (k > n) k = n;
        memcpy(h->b + h->fill, p, k);
        h->fill += k;
        p += k;
        n -= k;
        if (h->fill == 64) {
            hash_block(h, h->b);
            h->fill = 0;
        }
    }
}

static void hash_end(Hash *h, char *out)
{
    static const UBYTE words[4] = { 8, 5, 4, 1 };
    ULONG hi = h->hi, lo = h->lo;
    int i;
    if (h->kind == 3)
        h->s[0] = ~h->s[0];
    else {
        UBYTE one = 0x80, z = 0, len[8];
        hash_add(h, &one, 1);
        while (h->fill != 56)
            hash_add(h, &z, 1);
        for (i = 0; i < 8; i++)
            len[h->kind == 2 ? i : 7 - i] = i < 4 ? lo >> (i * 8) : hi >> ((i - 4) * 8);
        hash_add(h, len, 8);
    }
    for (i = 0; i < words[h->kind]; i++) {
        ULONG v = h->s[i];
        if (h->kind == 2)
            v = v >> 24 | (v >> 8 & 0xFF00) | (v << 8 & 0xFF0000) | v << 24;
        snprintf(out + i * 8, 9, "%08lx", (unsigned long)v);
    }
}
