// Dac.java for audio/exact.h: a USB DAC as Android 14 opens it, with no mixer in between. Included by bridge.c.
typedef struct {
    uint32_t (*find)(char *name, size_t cap);
    int (*open)(uint32_t rate, uint32_t bits, uint32_t *has, uint32_t *late);
    void (*close)(void);
} Dac;
extern void bc_audio_exact_way(const Dac *way);
extern void bc_audio_exact_pull(void *out, uint32_t frames, uint32_t bits);
extern void bc_audio_exact_lost(void);
enum { DAC_OPEN, DAC_BUSY, DAC_UNFIT, DAC_FAILED };

// On the DAC's own thread, both of them.
static void dac_pull(JNIEnv *env, jclass c, jobject into, jint frames, jint bits) {
    (void)c;
    void *out = (*env)->GetDirectBufferAddress(env, into);
    if (out && frames > 0 && bits > 0 && (jlong)frames * 2 * (bits / 8) <= (*env)->GetDirectBufferCapacity(env, into)) bc_audio_exact_pull(out, (uint32_t)frames, (uint32_t)bits);
}
static void dac_lost(JNIEnv *env, jclass c) { (void)env; (void)c; bc_audio_exact_lost(); }

static struct { char *name; size_t cap; uint32_t len, rate, bits; jlong got; } ask;

// MainActivity.dac()
static bool dac_name(JNIEnv *env, const char *unused) {
    (void)unused;
    jmethodID way = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, activity), "dac", "()[B");
    jbyteArray name = way ? (*env)->CallObjectMethod(env, activity, way) : NULL;
    if ((*env)->ExceptionCheck(env) || !name) return false;
    jsize len = (*env)->GetArrayLength(env, name);
    if ((size_t)len >= ask.cap) return false;
    (*env)->GetByteArrayRegion(env, name, 0, len, (jbyte *)ask.name);
    ask.len = (uint32_t)len;
    return true;
}
// MainActivity.openDac(rate, bits)
static bool dac_open_it(JNIEnv *env, const char *unused) {
    (void)unused;
    jmethodID way = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, activity), "openDac", "(II)J");
    if (!way) return false;
    ask.got = (*env)->CallLongMethod(env, activity, way, (jint)ask.rate, (jint)ask.bits);
    return !(*env)->ExceptionCheck(env);
}
// MainActivity.closeDac()
static bool dac_close_it(JNIEnv *env, const char *unused) {
    (void)unused;
    jmethodID way = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, activity), "closeDac", "()V");
    if (way) (*env)->CallVoidMethod(env, activity, way);
    return true;
}

static uint32_t dac_find(char *name, size_t cap) {
    ask.name = name;
    ask.cap = cap;
    ask.len = 0;
    return with_java(dac_name, "") ? ask.len : 0;
}
static int dac_open(uint32_t rate, uint32_t bits, uint32_t *has, uint32_t *late) {
    ask.rate = rate;
    ask.bits = bits;
    if (!with_java(dac_open_it, "")) return DAC_FAILED;
    if (ask.got < 0) return (int)-ask.got;
    *has = (uint32_t)(ask.got & 255);
    *late = (uint32_t)(ask.got >> 8);
    return DAC_OPEN;
}
static void dac_close(void) { with_java(dac_close_it, ""); }

static const Dac java_dac = { dac_find, dac_open, dac_close };
