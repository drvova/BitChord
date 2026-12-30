// The few calls to ONNX Runtime that `hear.h` needs. The library is looked for when it is first wanted, so an app without
// it, or without the models, starts and mixes as it always did.
//
// Its C interface is one table of functions that only ever grows at its end. These are their places in it, from
// `onnxruntime_c_api.h` 1.28.0 (MIT, Microsoft): that header is half a megabyte, and has to come with every change of it.
#ifndef _WIN32
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <pthread/qos.h>
#endif
#ifdef __linux__
#include <sys/syscall.h>
#endif
#ifdef __GLIBC__
#include <malloc.h>
#endif

enum {
    ORT_MESSAGE = 2, ORT_ENV = 3, ORT_NO_TELEMETRY = 6, ORT_SESSION = 8, ORT_RUN = 9, ORT_OPTIONS = 10, ORT_NO_PATTERN = 17,
    ORT_NO_ARENA = 19, ORT_LEVEL = 23, ORT_THREADS = 24, ORT_IN_NAME = 36, ORT_OUT_NAME = 37, ORT_TENSOR = 49, ORT_DATA = 51, ORT_COUNT = 64, ORT_SHAPE = 65,
    ORT_MEMORY = 69, ORT_GIVE_BACK = 76, ORT_ALLOCATOR = 78, ORT_FREE_STATUS = 93, ORT_FREE_SESSION = 95, ORT_FREE_VALUE = 96, ORT_FREE_SHAPE = 99,
    ORT_FREE_OPTIONS = 100, ORT_CONFIG = 130,
    // The oldest library that will do: 1.17. It gives a table to whoever asks for that one or an older.
    ORT_WANTED = 17, ORT_FLOATS = 1, ORT_ALL = 99, ORT_BASIC = 1, ORT_ERRORS = 3,
};
typedef struct { const void *const *(*table)(uint32_t version); const char *(*version)(void); } OrtBase;

static struct {
    const void *const *table;
    void *env, *memory;
    atomic_int gone;  // it was looked for, and isn't there or doesn't work
} ort;

// Frees what a call has to complain about. True when it had nothing.
static bool ort_ok(void *status) {
    if (!status) return true;
    if (getenv("BITCHORD_MODELS_LOG")) fprintf(stderr, "onnxruntime: %s\n", ((const char *(*)(const void *))ort.table[ORT_MESSAGE])(status));
    ((void (*)(void *))ort.table[ORT_FREE_STATUS])(status);
    return false;
}
#define ORT(place, ...) ((void *(*)(__VA_ARGS__))ort.table[place])
static void ort_free(int place, void *it) { if (it) ((void (*)(void *))ort.table[place])(it); }

// `name` in the folder of this program, or in Resources inside a Mac's app, "" without one. Elsewhere in the system there may be another's library.
static bool beside_program(char *out, size_t room, const char *name) {
#if defined(_WIN32)
    wchar_t wide[2048];
    DWORD n = GetModuleFileNameW(NULL, wide, 2048);
    int len = n && n < 2048 ? WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)room, NULL, NULL) - 1 : -1;
#elif defined(__APPLE__)
    uint32_t most = (uint32_t)room;
    int len = _NSGetExecutablePath(out, &most) ? -1 : (int)strlen(out);
#else
    int len = (int)readlink("/proc/self/exe", out, room - 1);
#endif
    while (len > 0 && out[len - 1] != '/' && out[len - 1] != '\\') len--;
#if defined(__APPLE__)
    static const char in_app[] = "/Contents/MacOS/", kept[] = "/Contents/Resources/";
    int cut = len - (int)sizeof in_app + 1;
    if (cut > 0 && !strncmp(out + cut, in_app, sizeof in_app - 1) && (size_t)cut + sizeof kept <= room) { memcpy(out + cut, kept, sizeof kept); len = cut + (int)sizeof kept - 1; }
#endif
    if (len <= 0 || (size_t)len + strlen(name) + 1 > room) return false;
    strcpy(out + len, name);
    return true;
}

static OrtBase *ort_find(void) {
#if defined(BITCHORD_ONNXRUNTIME_LINKED)
    // An iPhone app has it inside: see `ios/build.sh`.
    extern OrtBase *OrtGetApiBase(void);
    return OrtGetApiBase();
#else
    char path[4096];
    void *at = NULL;
    const char *own = getenv("BITCHORD_ONNXRUNTIME");
#if defined(_WIN32)
    // Never by its bare name: Windows has one of its own, and an old one.
    if (own) snprintf(path, sizeof path, "%s", own);
    else if (!beside_program(path, sizeof path, "onnxruntime.dll")) return NULL;
    wchar_t wide[4096];
    HMODULE lib = MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 4096) ? LoadLibraryExW(wide, NULL, LOAD_WITH_ALTERED_SEARCH_PATH) : NULL;
    if (lib) at = (void *)GetProcAddress(lib, "OrtGetApiBase");
#else
    void *lib = NULL;
#if defined(__ANDROID__)
    (void)own; (void)path;
    lib = dlopen("libonnxruntime.so", RTLD_NOW | RTLD_LOCAL);
#elif defined(__APPLE__)
    if (own || beside_program(path, sizeof path, "libonnxruntime.dylib")) lib = dlopen(own ? own : path, RTLD_NOW | RTLD_LOCAL);
#else
    if (own || beside_program(path, sizeof path, "libonnxruntime.so.1")) lib = dlopen(own ? own : path, RTLD_NOW | RTLD_LOCAL);
    if (!lib && !own) lib = dlopen("libonnxruntime.so.1", RTLD_NOW | RTLD_LOCAL);
#endif
    if (lib) at = dlsym(lib, "OrtGetApiBase");
#endif
    return at ? ((OrtBase *(*)(void))at)() : NULL;
#endif
}

// Two threads load models: the one that hears songs for Automix, and the one of `sing.h`.
static atomic_flag ort_taken = ATOMIC_FLAG_INIT;
static void ort_enter(void) { while (atomic_flag_test_and_set(&ort_taken)) ma_sleep(5); }
static void ort_leave(void) { atomic_flag_clear(&ort_taken); }

// Only for who has entered. What it finds stays loaded.
static bool ort_there(void) {
    if (atomic_load(&ort.gone)) return false;
    if (ort.memory) return true;
#ifdef __GLIBC__
    // Large blocks go back to the system at once. Or else it keeps what a model let go of, and needs 440 MB in place of 260.
    mallopt(M_MMAP_THRESHOLD, 1 << 20);
#endif
    OrtBase *base = ort_find();
    ort.table = base ? base->table(ORT_WANTED) : NULL;
    if (ort.table && ort_ok(ORT(ORT_ENV, int, const char *, void **)(ORT_ERRORS, "bitchord", &ort.env))) {
        ort_ok(ORT(ORT_NO_TELEMETRY, const void *)(ort.env));
        if (ort_ok(ORT(ORT_MEMORY, int, int, void **)(1, 0, &ort.memory)) && ort.memory) return true;
    }
    atomic_store(&ort.gone, 1);
    return false;
}

static bool ort_ready(void) {
    ort_enter();
    bool ok = ort_there();
    ort_leave();
    return ok;
}

// A model's file as it is, for as long as it is being read.
typedef struct { const void *at; size_t len; void *keep; bool packed; } ModelFile;
#ifdef __ANDROID__
// In android/bridge.c: straight from the APK, where it isn't compressed.
extern const void *bitchord_model(const char *name, size_t *len, void **keep);
extern void bitchord_model_done(void *keep);
#endif
// One that isn't part of the app, by its whole path.
static bool model_map(ModelFile *m, const char *path) {
#ifdef _WIN32
    FILE *f = open_plain((const uint8_t *)path, strlen(path));
    long size = f && !fseek(f, 0, SEEK_END) ? ftell(f) : -1;
    if (size > 0 && !fseek(f, 0, SEEK_SET)) m->keep = malloc((size_t)size);
    if (m->keep && fread(m->keep, 1, (size_t)size, f) == (size_t)size) { m->at = m->keep; m->len = (size_t)size; }
    if (f) fclose(f);
    if (!m->at) free(m->keep);
#else
    int f = open(path, O_RDONLY | O_CLOEXEC);
    struct stat is;
    if (f >= 0 && !fstat(f, &is) && is.st_size > 0) {
        void *at = mmap(NULL, (size_t)is.st_size, PROT_READ, MAP_PRIVATE, f, 0);
        if (at != MAP_FAILED) { m->at = m->keep = at; m->len = (size_t)is.st_size; }
    }
    if (f >= 0) close(f);
#endif
    return m->at;
}
static bool model_open(ModelFile *m, const char *name) {
    if (strchr(name, '/') || strchr(name, '\\')) return model_map(m, name);
#ifdef __ANDROID__
    m->at = bitchord_model(name, &m->len, &m->keep);
    m->packed = true;
    return m->at;
#else
    char path[4096], tail[128];
    const char *own = getenv("BITCHORD_MODELS");
    snprintf(tail, sizeof tail, "models/%s", name);
    if (own) { if (snprintf(path, sizeof path, "%s/%s", own, name) >= (int)sizeof path) return false; }
    else if (!beside_program(path, sizeof path, tail)) return false;
    return model_map(m, path);
#endif
}
static void model_close(ModelFile *m) {
#ifdef __ANDROID__
    if (m->packed) { bitchord_model_done(m->keep); return; }
#endif
#ifdef _WIN32
    free(m->keep);
#else
    munmap(m->keep, m->len);
#endif
}

// Reads a model, for `threads` at once: NULL when it isn't there. As `BeatTracker.kt` has it: no block of memory is kept
// from one run to the next, and once more with fewer liberties when the Android library lacks something for all of them.
static void *ort_load(const char *name, int threads) {
    ModelFile file = {0};
    void *session = NULL;
    ort_enter();
    if (!ort_there() || !model_open(&file, name)) { ort_leave(); return NULL; }
    for (int level = ORT_ALL; !session && level; level = level == ORT_ALL ? ORT_BASIC : 0) {
        void *options = NULL;
        if (!ort_ok(ORT(ORT_OPTIONS, void **)(&options))) break;
        ort_ok(ORT(ORT_THREADS, void *, int)(options, threads));
        ort_ok(ORT(ORT_LEVEL, void *, int)(options, level));
        ort_ok(ORT(ORT_NO_ARENA, void *)(options));
        ort_ok(ORT(ORT_NO_PATTERN, void *)(options));
        // A thread with nothing to do sleeps, instead of asking for work in a circle.
        ort_ok(ORT(ORT_CONFIG, void *, const char *, const char *)(options, "session.intra_op.allow_spinning", "0"));
        // Beyond two threads some land on slower cores: work is handed out in small pieces, as they come free.
        if (threads > 2) ort_ok(ORT(ORT_CONFIG, void *, const char *, const char *)(options, "session.dynamic_block_base", "4"));
        if (!ort_ok(ORT(ORT_SESSION, const void *, const void *, size_t, const void *, void **)(ort.env, file.at, file.len, options, &session))) session = NULL;
        ort_free(ORT_FREE_OPTIONS, options);
    }
    model_close(&file);
    ort_leave();
    return session;
}
// What a model calls its first input, or its first output.
static bool ort_name(void *session, int place, char *out, size_t room) {
    void *allocator = NULL;
    char *name = NULL;
    if (!ort_ok(ORT(ORT_ALLOCATOR, void **)(&allocator)) || !ort_ok(ORT(place, const void *, size_t, void *, char **)(session, 0, allocator, &name)) || !name) return false;
    bool ok = snprintf(out, room, "%s", name) < (int)room;
    ort_ok(ORT(ORT_GIVE_BACK, void *, void *)(allocator, name));
    return ok;
}

// Runs it over one tensor. Its first `outs` answers are for `ort_answer`, and to be freed. False when it failed.
static bool ort_run(void *session, const char *in, float *data, size_t len, const int64_t *shape, size_t rank, const char *const *names, size_t outs, void **values) {
    void *tensor = NULL;
    for (size_t i = 0; i < outs; i++) values[i] = NULL;
    if (!ort_ok(ORT(ORT_TENSOR, const void *, void *, size_t, const int64_t *, size_t, int, void **)(ort.memory, data, len * sizeof *data, shape, rank, ORT_FLOATS, &tensor))) return false;
    bool ok = ort_ok(ORT(ORT_RUN, void *, const void *, const char *const *, const void *const *, size_t, const char *const *, size_t, void **)
        (session, NULL, &in, (const void *const *)&tensor, 1, names, outs, values));
    ort_free(ORT_FREE_VALUE, tensor);
    return ok;
}
// The numbers of an answer, when there are `len` of them.
static const float *ort_answer(void *value, size_t len) {
    void *shape = NULL;
    float *data = NULL;
    size_t n = 0;
    if (!value || !ort_ok(ORT(ORT_SHAPE, const void *, void **)(value, &shape))) return NULL;
    bool ok = ort_ok(ORT(ORT_COUNT, const void *, size_t *)(shape, &n)) && n == len && ort_ok(ORT(ORT_DATA, void *, void **)(value, (void **)&data));
    ort_free(ORT_FREE_SHAPE, shape);
    return ok ? data : NULL;
}

// The device is too warm for work that can wait: what `TrackAnalyzer.kt` calls severe. Asked at most every five seconds.
static bool too_warm(void) {
    static bool warm;
#ifdef __ANDROID__
    static int64_t asked;
    static void *manager;
    static int (*status)(void *);
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    if (asked && t.tv_sec - asked < 5) return warm;
    // From Android 11 on.
    if (!asked) {
        void *(*get)(void) = (void *(*)(void))dlsym(RTLD_DEFAULT, "AThermal_acquireManager");
        status = (int (*)(void *))dlsym(RTLD_DEFAULT, "AThermal_getCurrentThermalStatus");
        manager = get && status ? get() : NULL;
    }
    asked = t.tv_sec ? t.tv_sec : 1;
    warm = manager && status(manager) >= 3;
#elif defined(__OBJC__)
    warm = NSProcessInfo.processInfo.thermalState >= NSProcessInfoThermalStateSerious;
#endif
    return warm;
}

// This thread, and those the library starts from it, give way to all others.
static void step_back(void) {
#if defined(_WIN32)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#elif defined(__APPLE__)
    pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#elif defined(__linux__)
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#endif
}
