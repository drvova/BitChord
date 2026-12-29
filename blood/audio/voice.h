// Two effects on everything that is heard: the voice taken out, for singing along, and a wider sound.
//
// `KaraokeProcessor.kt` runs a neural network over each song. This works on any song at once and is
// plainer: a lead voice is nearly always mixed to the middle, so what both sides have in common, between
// the bass and the hiss, is turned down. What else sits in the middle there goes with it.
enum { VOICE_N = 2048, VOICE_HOP = 512, VOICE_BINS = VOICE_N / 2 + 1 };
static struct {
    float in[VOICE_N * 2], out[VOICE_N * 2];
    float window[VOICE_N], cosine[VOICE_N / 2], sine[VOICE_N / 2], share[VOICE_BINS], kept[VOICE_BINS];
    uint32_t at;       // frames since the last block, below VOICE_HOP
    float cut, wanted; // how much of the voice goes, and should
    float mids, sides; // how loud the two have been over the last seconds
    bool on, ready;
} voice;

static void voice_clear(void) {
    memset(voice.in, 0, sizeof voice.in);
    memset(voice.out, 0, sizeof voice.out);
    memset(voice.kept, 0, sizeof voice.kept);
    voice.at = 0;
    voice.mids = voice.sides = 0;
}
static float slope(float x, float from, float to) { x = (x - from) / (to - from); return x < 0 ? 0 : x > 1 ? 1 : x * x * (3 - 2 * x); }
static void voice_set(float cut) {
    if (!voice.ready) {
        const double turn = 2 * 3.14159265358979 / VOICE_N;
        for (int i = 0; i < VOICE_N; i++) voice.window[i] = (float)sqrt(0.5 - 0.5 * cos(turn * i));
        for (int i = 0; i < VOICE_N / 2; i++) { voice.cosine[i] = (float)cos(turn * i); voice.sine[i] = (float)-sin(turn * i); }
        for (int i = 0; i < VOICE_BINS; i++) {
            float hz = (float)i * RATE / VOICE_N;
            voice.share[i] = slope(hz, 110, 220) * (1 - slope(hz, 9000, 13000));
        }
        voice.ready = true;
    }
    voice.wanted = cut;
    if (cut > 0 && !voice.on) { voice_clear(); voice.on = true; voice.cut = cut; }
    if (cut <= 0) voice.on = false;
}

// In place, and backwards too when `back`, without the division.
static void fourier(float *re, float *im, bool back) {
    for (uint32_t i = 1, j = 0; i < VOICE_N; i++) {
        uint32_t bit = VOICE_N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (uint32_t len = 2; len <= VOICE_N; len <<= 1) {
        uint32_t half = len / 2, step = VOICE_N / len;
        for (uint32_t i = 0; i < VOICE_N; i += len) for (uint32_t k = 0; k < half; k++) {
            float c = voice.cosine[k * step], s = back ? -voice.sine[k * step] : voice.sine[k * step];
            float *ar = &re[i + k], *ai = &im[i + k], *br = ar + half, *bi = ai + half;
            float tr = *br * c - *bi * s, ti = *br * s + *bi * c;
            *br = *ar - tr; *bi = *ai - ti;
            *ar += tr; *ai += ti;
        }
    }
}

// Both sides go through one transform, left as the real part and right as the imaginary one.
static void voice_block(void) {
    static float re[VOICE_N], im[VOICE_N];
    float mids = 0, sides = 0;
    for (int i = 0; i < VOICE_N; i++) {
        float m = voice.in[i * 2] + voice.in[i * 2 + 1], d = voice.in[i * 2] - voice.in[i * 2 + 1];
        mids += m * m;
        sides += d * d;
    }
    voice.mids += (mids - voice.mids) * 0.005f;
    voice.sides += (sides - voice.sides) * 0.005f;
    // In mono everything is in the middle, and nothing would be left.
    bool mono = voice.sides < voice.mids * 1e-4f;
    voice.cut += ((mono ? 0 : voice.wanted) - voice.cut) * (mono ? 0.05f : 0.3f);
    for (int i = 0; i < VOICE_N; i++) { re[i] = voice.in[i * 2] * voice.window[i]; im[i] = voice.in[i * 2 + 1] * voice.window[i]; }
    fourier(re, im, false);
    for (int i = 0; i <= VOICE_N / 2; i++) {
        int j = (VOICE_N - i) % VOICE_N;
        float lr = (re[i] + re[j]) / 2, li = (im[i] - im[j]) / 2, rr = (im[i] + im[j]) / 2, ri = (re[j] - re[i]) / 2;
        // 1 when the sides are the same, 0 when they have nothing in common.
        float same = 2 * (lr * rr + li * ri) / (lr * lr + li * li + rr * rr + ri * ri + 1e-12f);
        // Quick to turn down and slower to come back, or it would twitter.
        float mask = slope(same, 0.55f, 0.92f), *kept = &voice.kept[i];
        *kept += (mask - *kept) * (mask > *kept ? 0.7f : 0.3f);
        float take = *kept * voice.share[i] * voice.cut, mr = (lr + rr) / 2 * take, mi = (li + ri) / 2 * take;
        lr -= mr; li -= mi; rr -= mr; ri -= mi;
        re[i] = lr - ri; im[i] = li + rr;
        re[j] = lr + ri; im[j] = rr - li;
    }
    fourier(re, im, true);
    memmove(voice.out, voice.out + VOICE_HOP * 2, (VOICE_N - VOICE_HOP) * 2 * sizeof(float));
    memset(voice.out + (VOICE_N - VOICE_HOP) * 2, 0, VOICE_HOP * 2 * sizeof(float));
    // The windows of four blocks add up to 2.
    for (int i = 0; i < VOICE_N; i++) {
        voice.out[i * 2] += re[i] * voice.window[i] / (2.0f * VOICE_N);
        voice.out[i * 2 + 1] += im[i] * voice.window[i] / (2.0f * VOICE_N);
    }
    memmove(voice.in, voice.in + VOICE_HOP * 2, (VOICE_N - VOICE_HOP) * 2 * sizeof(float));
}
// What comes out went in VOICE_N frames ago.
static void voice_run(float *b, uint32_t n) {
    if (!voice.on) return;
    for (uint32_t i = 0; i < n; i++) {
        float *in = &voice.in[(VOICE_N - VOICE_HOP + voice.at) * 2], *out = &voice.out[voice.at * 2];
        in[0] = b[i * 2]; in[1] = b[i * 2 + 1];
        b[i * 2] = out[0]; b[i * 2 + 1] = out[1];
        if (++voice.at == VOICE_HOP) { voice.at = 0; voice_block(); }
    }
}
static uint32_t voice_behind(void) { return voice.on ? VOICE_N : 0; }

// `SpatialAudioProcessor.kt`: the sides further apart, and a little of each one in the other ear, later
// and duller, as in a room. Its limiter is the one everything goes through anyway.
enum { ROOM = RATE * 15 / 1000 };
static struct { float ring[ROOM * 2], low[2], share; uint32_t at; bool on; } room;
static void room_run(float *b, uint32_t n) {
    if (!room.on && room.share < 0.001f) {
        if (room.share != 0) { memset(room.ring, 0, sizeof room.ring); room.low[0] = room.low[1] = room.share = 0; }
        return;
    }
    for (uint32_t i = 0; i < n; i++) {
        float l = b[i * 2], r = b[i * 2 + 1], mid = (l + r) * 0.5f, side = (l - r) * 0.5f * 2.5f, *was = &room.ring[room.at * 2];
        room.low[0] += 0.3f * (was[1] - room.low[0]);
        room.low[1] += 0.3f * (was[0] - room.low[1]);
        was[0] = l; was[1] = r;
        if (++room.at == ROOM) room.at = 0;
        // Comes and goes over some 10 ms, so that switching it doesn't click.
        room.share += ((room.on ? 1.0f : 0.0f) - room.share) * 0.002f;
        b[i * 2] = l + ((mid + side + room.low[0] * 0.2f) * 0.82f - l) * room.share;
        b[i * 2 + 1] = r + ((mid - side + room.low[1] * 0.2f) * 0.82f - r) * room.share;
    }
}
