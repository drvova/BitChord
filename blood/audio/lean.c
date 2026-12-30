// Which way is up for the phone: Android's own sensors here, and on iOS `ios/lean.m`. A computer isn't tilted.
// `out` is how much of up is along the screen's right and its top, for a phone that stands on its lower edge 0 and 1.
#include <stdbool.h>
#include <stddef.h>
#if defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
typedef int bc_audio_lean_is_in_lean_m;
#elif defined(__ANDROID__)
#include <android/looper.h>
#include <android/sensor.h>
#include <dlfcn.h>

// By name, for a libandroid that nobody else links: the app has it loaded, as every one with a window does.
static struct {
    bool looked, on, told;
    float up[2];
    ASensorEventQueue *queue;
    const ASensor *sensor;
    int (*enable)(ASensorEventQueue *, const ASensor *);
    int (*disable)(ASensorEventQueue *, const ASensor *);
    int (*rate)(ASensorEventQueue *, const ASensor *, int32_t);
    ssize_t (*events)(ASensorEventQueue *, ASensorEvent *, size_t);
} g;

static int heard(int fd, int what, void *data) {
    (void)fd; (void)what; (void)data;
    ASensorEvent e[8];
    ssize_t n;
    while ((n = g.events(g.queue, e, 8)) > 0) {
        g.up[0] = e[n - 1].acceleration.x / 9.81f;
        g.up[1] = e[n - 1].acceleration.y / 9.81f;
        g.told = true;
    }
    return 1;
}

static void look(void) {
    g.looked = true;
    void *lib = dlopen("libandroid.so", RTLD_NOW);
    if (!lib) return;
    ALooper *(*here)(void) = (ALooper *(*)(void))dlsym(lib, "ALooper_forThread");
    ASensorManager *(*manager)(const char *) = (ASensorManager *(*)(const char *))dlsym(lib, "ASensorManager_getInstanceForPackage");
    const ASensor *(*usual)(ASensorManager *, int) = (const ASensor *(*)(ASensorManager *, int))dlsym(lib, "ASensorManager_getDefaultSensor");
    ASensorEventQueue *(*make)(ASensorManager *, ALooper *, int, ALooper_callbackFunc, void *) =
        (ASensorEventQueue *(*)(ASensorManager *, ALooper *, int, ALooper_callbackFunc, void *))dlsym(lib, "ASensorManager_createEventQueue");
    g.enable = (int (*)(ASensorEventQueue *, const ASensor *))dlsym(lib, "ASensorEventQueue_enableSensor");
    g.disable = (int (*)(ASensorEventQueue *, const ASensor *))dlsym(lib, "ASensorEventQueue_disableSensor");
    g.rate = (int (*)(ASensorEventQueue *, const ASensor *, int32_t))dlsym(lib, "ASensorEventQueue_setEventRate");
    g.events = (ssize_t (*)(ASensorEventQueue *, ASensorEvent *, size_t))dlsym(lib, "ASensorEventQueue_getEvents");
    if (!here || !manager || !usual || !make || !g.enable || !g.disable || !g.rate || !g.events) return;
    // The app is drawn on the main thread, which has one.
    ALooper *looper = here();
    ASensorManager *all = manager("com.music.bitchord.blood");
    if (!looper || !all) return;
    // Without what shakes it, where the phone works that out itself.
    g.sensor = usual(all, ASENSOR_TYPE_GRAVITY);
    if (!g.sensor) g.sensor = usual(all, ASENSOR_TYPE_ACCELEROMETER);
    if (g.sensor) g.queue = make(all, looper, 0, heard, NULL);
}

bool bc_audio_lean(bool on, float *out, size_t n) {
    if (on && !g.looked) look();
    if (!g.queue || n < 2) return false;
    if (on != g.on) {
        g.told = false;
        if (!on) g.disable(g.queue, g.sensor);
        else if (g.enable(g.queue, g.sensor) < 0) return false;
        else g.rate(g.queue, g.sensor, 20000);
        g.on = on;
    }
    out[0] = g.up[0];
    out[1] = g.up[1];
    return on && g.told;
}
#else
bool bc_audio_lean(bool on, float *out, size_t n) { (void)on; (void)out; (void)n; return false; }
#endif
