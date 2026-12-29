// What a broadcast can come wrapped in: AES-128 in CBC mode (RFC 8216, METHOD=AES-128), and fragmented
// MP4. A broadcast under DRM has neither: its key is only given to a certified player.
enum { AES_ROUNDS = 10 };

typedef struct { uint8_t box[256], back[256], keys[16 * (AES_ROUNDS + 1)]; } Aes;

static uint8_t aes_twice(uint8_t x) { return (uint8_t)(x << 1 ^ (x >> 7) * 0x1B); }
static uint8_t aes_times(uint8_t x, int by) {
    uint8_t out = 0;
    for (; by; by >>= 1, x = aes_twice(x)) if (by & 1) out ^= x;
    return out;
}

static void aes_open(Aes *a, const uint8_t key[16]) {
    // The substitution box: each number's inverse in the field, and then an affine map (FIPS 197, 5.1.1).
    uint8_t p = 1, q = 1;
    do {
        p = p ^ aes_twice(p);
        q ^= (uint8_t)(q << 1);
        q ^= (uint8_t)(q << 2);
        q ^= (uint8_t)(q << 4);
        if (q & 0x80) q ^= 0x09;
        uint8_t x = q;
        for (int i = 1; i < 5; i++) x ^= (uint8_t)(q << i | q >> (8 - i));
        a->box[p] = x ^ 0x63;
    } while (p != 1);
    a->box[0] = 0x63;
    for (int i = 0; i < 256; i++) a->back[a->box[i]] = (uint8_t)i;
    memcpy(a->keys, key, 16);
    uint8_t round = 1;
    for (size_t i = 16; i < sizeof a->keys; i += 4) {
        uint8_t t[4];
        memcpy(t, a->keys + i - 4, 4);
        if (i % 16 == 0) {
            uint8_t first = t[0];
            t[0] = a->box[t[1]] ^ round;
            t[1] = a->box[t[2]];
            t[2] = a->box[t[3]];
            t[3] = a->box[first];
            round = aes_twice(round);
        }
        for (int j = 0; j < 4; j++) a->keys[i + (size_t)j] = a->keys[i + (size_t)j - 16] ^ t[j];
    }
}

static void aes_unlock(const Aes *a, uint8_t b[16]) {
    for (int i = 0; i < 16; i++) b[i] ^= a->keys[AES_ROUNDS * 16 + i];
    for (int r = AES_ROUNDS - 1; r >= 0; r--) {
        uint8_t t[16];
        for (int c = 0; c < 4; c++) for (int y = 0; y < 4; y++) t[(c + y) % 4 * 4 + y] = a->back[b[c * 4 + y]];
        for (int i = 0; i < 16; i++) t[i] ^= a->keys[r * 16 + i];
        if (!r) { memcpy(b, t, 16); break; }
        for (int c = 0; c < 4; c++) for (int y = 0; y < 4; y++) {
            const uint8_t *k = t + c * 4;
            b[c * 4 + y] = aes_times(k[y], 14) ^ aes_times(k[(y + 1) % 4], 11) ^ aes_times(k[(y + 2) % 4], 13) ^ aes_times(k[(y + 3) % 4], 9);
        }
    }
}

// Unlocks `len` bytes where they are. `lock` is the key and then the first block's vector. The length
// without the padding, or 0 when the key does not fit.
static size_t cbc_unlock(uint8_t *b, size_t len, const uint8_t lock[32]) {
    if (!len || len % 16) return 0;
    Aes a;
    aes_open(&a, lock);
    uint8_t before[16], here[16];
    memcpy(before, lock + 16, 16);
    for (size_t at = 0; at < len; at += 16) {
        memcpy(here, b + at, 16);
        aes_unlock(&a, b + at);
        for (int i = 0; i < 16; i++) b[at + (size_t)i] ^= before[i];
        memcpy(before, here, 16);
    }
    uint8_t pad = b[len - 1];
    if (!pad || pad > 16) return 0;
    for (size_t i = len - pad; i < len; i++) if (b[i] != pad) return 0;
    return len - pad;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

// The box of a kind in [b, b+len): what is in it, or NULL.
static const uint8_t *box_find(const uint8_t *b, size_t len, const char *kind, size_t *n) {
    while (len >= 8) {
        size_t size = be32(b), head = 8;
        if (size == 1) {
            if (len < 16 || be32(b + 8)) return NULL;
            size = be32(b + 12);
            head = 16;
        } else if (!size) size = len;
        if (size < head || size > len) return NULL;
        if (!memcmp(b + 4, kind, 4)) { *n = size - head; return b + head; }
        b += size;
        len -= size;
    }
    return NULL;
}
static const uint8_t *box_path(const uint8_t *b, size_t len, const char *const *kinds, size_t *n) {
    for (; *kinds; kinds++) {
        b = box_find(b, len, *kinds, &len);
        if (!b) return NULL;
    }
    *n = len;
    return b;
}
static bool is_mp4(const uint8_t *b, size_t len) {
    if (len < 8) return false;
    static const char kinds[][5] = {"ftyp", "moov", "styp", "moof", "sidx", "emsg", "prft"};
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++) if (!memcmp(b + 4, kinds[i], 4)) return true;
    return false;
}

// One number of an MPEG-4 descriptor's length, seven bits to a byte.
static size_t descriptor(const uint8_t **p, const uint8_t *end) {
    size_t n = 0;
    for (int i = 0; i < 4 && *p < end; i++) {
        uint8_t x = *(*p)++;
        n = n << 7 | (x & 127);
        if (!(x & 128)) break;
    }
    return n;
}

// How the sound in a `moov` is made: the AudioSpecificConfig, out of the `esds` box.
static const uint8_t *mp4_config(const uint8_t *b, size_t len, size_t *n) {
    size_t all;
    const uint8_t *moov = box_find(b, len, "moov", &all);
    while (moov) {
        size_t in, most;
        const uint8_t *trak = box_find(moov, all, "trak", &in);
        if (!trak) return NULL;
        const uint8_t *next = trak + in;
        const uint8_t *stsd = box_path(trak, in, (const char *const[]){"mdia", "minf", "stbl", "stsd", NULL}, &most);
        const uint8_t *mp4a = stsd && most > 8 ? box_find(stsd + 8, most - 8, "mp4a", &most) : NULL;
        const uint8_t *esds = mp4a && most > 28 ? box_find(mp4a + 28, most - 28, "esds", &most) : NULL;
        if (esds && most > 4) {
            const uint8_t *p = esds + 4, *end = esds + most;
            while (p < end) {
                uint8_t tag = *p++;
                size_t size = descriptor(&p, end);
                if (tag == 3) {
                    if (end - p < 3) return NULL;
                    uint8_t flags = p[2];
                    size_t skip = 3 + (flags & 0x80 ? 2u : 0) + (flags & 0x20 ? 2u : 0);
                    if (flags & 0x40) { if (end - p <= (ptrdiff_t)skip) return NULL; skip += 1 + (size_t)p[skip]; }
                    if ((size_t)(end - p) < skip) return NULL;
                    p += skip;
                } else if (tag == 4) {
                    if (end - p < 13) return NULL;
                    p += 13;
                } else if (tag == 5) {
                    if (size > (size_t)(end - p) || size < 2) return NULL;
                    *n = size;
                    return p;
                } else return NULL;
            }
        }
        all -= (size_t)(next - moov);
        moov = next;
    }
    return NULL;
}
