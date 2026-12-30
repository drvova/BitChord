// What only the activity can do, and the way in for java/. Android enters the app here, and the rest is Blood's own host: its
// `ANativeActivity_onCreate` is compiled as `blood_host_on_create` (see package.blood), because Blood
// lets the library export that name and no other of ours.
#include <android/api-level.h>
#include <android/asset_manager_jni.h>
#include <android/native_activity.h>
#include <jni.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "vulkan_check.h"
#undef ANativeActivity_onCreate
#undef blood_android_open
#undef blood_android_close

static JavaVM *vm;
static jobject activity;
static ANativeActivity *window;
static uint64_t app;
static bool tv;

// In main.blood. The host's own calls to the first two are renamed to the two under them, which is
// how the app's handle gets known here.
extern uint64_t blood_android_open(const uint8_t *snapshot, size_t len);
extern bool blood_android_close(uint64_t handle);
extern void bitchord_android_beat(uint64_t handle, uint32_t order, double seconds);
extern uint64_t bitchord_android_card(uint64_t handle, uint8_t *out, size_t len);
extern uint64_t bitchord_android_queue(uint64_t handle, uint8_t *out, size_t len);
extern uint64_t bitchord_android_picture(uint64_t handle, uint8_t *out, size_t len);
extern uint64_t bitchord_android_watch(uint64_t handle, const uint8_t *news, size_t news_len, uint8_t *out, size_t len);
extern uint64_t bitchord_android_source(uint64_t handle, uint64_t id, uint8_t *out, size_t len);
extern uint64_t bitchord_android_cover(uint64_t handle, uint64_t at, uint8_t *out, size_t len);
extern uint64_t bitchord_android_work(uint64_t handle, uint32_t news, uint8_t *out, size_t len);
extern uint64_t bitchord_android_car(uint64_t handle, const uint8_t *ask, size_t ask_len, uint8_t *out, size_t len);
extern uint64_t bitchord_android_car_cover(uint64_t handle, const uint8_t *key, size_t key_len, uint8_t *out, size_t len);
extern uint64_t bitchord_android_discord(uint64_t handle, uint32_t news, int64_t now, uint8_t *out, size_t len);

uint64_t bitchord_opened(const uint8_t *snapshot, size_t len) { return app = blood_android_open(snapshot, len); }
bool bitchord_closed(uint64_t handle) {
    if (handle == app) app = 0;
    return blood_android_close(handle);
}

static void beat(JNIEnv *env, jclass c, jint order, jdouble seconds) {
    (void)env; (void)c;
    if (app) bitchord_android_beat(app, (uint32_t)order, seconds);
}
static jbyteArray fetch(JNIEnv *env, uint64_t (*from)(uint64_t, uint8_t *, size_t), size_t room) {
    uint8_t *b = app ? malloc(room) : NULL;
    uint64_t n = b ? from(app, b, room) : 0;
    jbyteArray out = n && n <= room ? (*env)->NewByteArray(env, (jsize)n) : NULL;
    if (out) (*env)->SetByteArrayRegion(env, out, 0, (jsize)n, (const jbyte *)b);
    free(b);
    return out;
}
static jbyteArray card(JNIEnv *env, jclass c) { (void)c; return fetch(env, bitchord_android_card, 16 << 10); }
static jbyteArray queue(JNIEnv *env, jclass c) { (void)c; return fetch(env, bitchord_android_queue, 64 << 10); }
static jbyteArray picture(JNIEnv *env, jclass c) { (void)c; return fetch(env, bitchord_android_picture, 8 << 20); }
// The ones that take something as well. `what` is what they were asked; only the main thread is ever here.
static const uint8_t *news;
static size_t news_len;
static uint64_t what;
static uint64_t ask_watch(uint64_t h, uint8_t *b, size_t n) { return bitchord_android_watch(h, news, news_len, b, n); }
static uint64_t ask_source(uint64_t h, uint8_t *b, size_t n) { return bitchord_android_source(h, what, b, n); }
static uint64_t ask_cover(uint64_t h, uint8_t *b, size_t n) { return bitchord_android_cover(h, what, b, n); }
static uint64_t ask_work(uint64_t h, uint8_t *b, size_t n) { return bitchord_android_work(h, (uint32_t)what, b, n); }
static uint64_t ask_car(uint64_t h, uint8_t *b, size_t n) { return bitchord_android_car(h, news, news_len, b, n); }
static uint64_t ask_car_cover(uint64_t h, uint8_t *b, size_t n) { return bitchord_android_car_cover(h, news, news_len, b, n); }
static jbyteArray tell(JNIEnv *env, jbyteArray said, uint64_t (*to)(uint64_t, uint8_t *, size_t), size_t room) {
    jbyte *b = said ? (*env)->GetByteArrayElements(env, said, NULL) : NULL;
    if (!b) return NULL;
    news = (const uint8_t *)b;
    news_len = (size_t)(*env)->GetArrayLength(env, said);
    jbyteArray out = fetch(env, to, room);
    news_len = 0;
    (*env)->ReleaseByteArrayElements(env, said, b, JNI_ABORT);
    return out;
}
static jbyteArray watch(JNIEnv *env, jclass c, jbyteArray said) { (void)c; return tell(env, said, ask_watch, 256 << 10); }
static jbyteArray car(JNIEnv *env, jclass c, jbyteArray ask) { (void)c; return tell(env, ask, ask_car, 1 << 20); }
static jbyteArray car_cover(JNIEnv *env, jclass c, jbyteArray key) { (void)c; return tell(env, key, ask_car_cover, 8 << 20); }
static jbyteArray source(JNIEnv *env, jclass c, jlong id) { (void)c; what = (uint64_t)id; return fetch(env, ask_source, 16 << 10); }
static jbyteArray cover(JNIEnv *env, jclass c, jint at) { (void)c; what = (uint64_t)(uint32_t)at; return fetch(env, ask_cover, 8 << 20); }
// Nothing to do is an empty answer, and none at all is for an app that isn't open yet.
static jbyteArray work(JNIEnv *env, jclass c, jint told) {
    (void)c;
    what = (uint64_t)(uint32_t)told;
    jbyteArray out = fetch(env, ask_work, 16 << 10);
    return out || !app ? out : (*env)->NewByteArray(env, 0);
}
static int64_t moment;
static uint64_t ask_discord(uint64_t h, uint8_t *b, size_t n) { return bitchord_android_discord(h, (uint32_t)what, moment, b, n); }
static jbyteArray discord(JNIEnv *env, jclass c, jint told, jlong now) {
    (void)c;
    what = (uint64_t)(uint32_t)told;
    moment = now;
    return fetch(env, ask_discord, 16 << 10);
}
// Has the window look at itself again: what it does when it gets the focus, which it has.
static void poke(JNIEnv *env, jclass c) {
    (void)env; (void)c;
    if (window && window->callbacks->onWindowFocusChanged) window->callbacks->onWindowFocusChanged(window, 1);
}

bool bitchord_is_tv(void) { return tv; }
static bool with_java(bool (*what)(JNIEnv *, const char *), const char *text);
#include "dac.h"

// Locale.getDefault().toLanguageTag(), for net/tongue.c
static char tongue[96];
const char *bitchord_tongue(void) { return tongue; }
static void hear_tongue(JNIEnv *env) {
    if ((*env)->PushLocalFrame(env, 8) != 0) { (*env)->ExceptionClear(env); return; }
    jclass locale = (*env)->FindClass(env, "java/util/Locale");
    jmethodID get = locale ? (*env)->GetStaticMethodID(env, locale, "getDefault", "()Ljava/util/Locale;") : NULL;
    jobject own = get ? (*env)->CallStaticObjectMethod(env, locale, get) : NULL;
    jmethodID tag = own ? (*env)->GetMethodID(env, locale, "toLanguageTag", "()Ljava/lang/String;") : NULL;
    jstring name = tag ? (*env)->CallObjectMethod(env, own, tag) : NULL;
    const char *text = name && !(*env)->ExceptionCheck(env) ? (*env)->GetStringUTFChars(env, name, NULL) : NULL;
    if (text) { snprintf(tongue, sizeof tongue, "%s", text); (*env)->ReleaseStringUTFChars(env, name, text); }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

// getPackageManager().hasSystemFeature("android.software.leanback")
static bool leanback(JNIEnv *env) {
    if ((*env)->PushLocalFrame(env, 8) != 0) { (*env)->ExceptionClear(env); return false; }
    jclass here = (*env)->GetObjectClass(env, activity);
    jmethodID manager = (*env)->GetMethodID(env, here, "getPackageManager", "()Landroid/content/pm/PackageManager;");
    jobject packages = manager ? (*env)->CallObjectMethod(env, activity, manager) : NULL;
    jmethodID has = packages ? (*env)->GetMethodID(env, (*env)->GetObjectClass(env, packages), "hasSystemFeature", "(Ljava/lang/String;)Z") : NULL;
    jstring name = has ? (*env)->NewStringUTF(env, "android.software.leanback") : NULL;
    bool is = name && (*env)->CallBooleanMethod(env, packages, has, name);
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); is = false; }
    (*env)->PopLocalFrame(env, NULL);
    return is;
}

// For `Film.java`'s thread. In audio/film.c.
extern int bitchord_film_wanted(uint32_t id);
extern void bitchord_film_end(uint32_t id, bool lost);
extern bool bitchord_film_picture(uint32_t id, const uint8_t *const plane[3], const size_t room[3], const int32_t row[3], const int32_t step[3],
                                  int32_t left, int32_t top, int32_t width, int32_t height, bool sd, bool full, int64_t next);
static jint JNICALL film_wanted(JNIEnv *env, jclass c, jint id) { (void)env; (void)c; return bitchord_film_wanted((uint32_t)id); }
extern int bitchord_clip_next(uint32_t id, char path[1024], int64_t *from);
extern int bitchord_clip_when(uint32_t id, int64_t at);
static jstring JNICALL clip_next(JNIEnv *env, jclass c, jint id, jlongArray from) {
    (void)c;
    char path[1024];
    int64_t at;
    if (bitchord_clip_next((uint32_t)id, path, &at) <= 0) return NULL;
    (*env)->SetLongArrayRegion(env, from, 0, 1, &(jlong){at});
    return (*env)->NewStringUTF(env, path);
}
static jint JNICALL clip_when(JNIEnv *env, jclass c, jint id, jlong at) { (void)env; (void)c; return bitchord_clip_when((uint32_t)id, at); }
static void JNICALL film_end(JNIEnv *env, jclass c, jint id, jboolean lost) { (void)env; (void)c; bitchord_film_end((uint32_t)id, lost); }
static jboolean JNICALL film_picture(JNIEnv *env, jclass c, jint id, jobject y, jobject u, jobject v, jintArray shape, jlong next) {
    (void)c;
    jobject from[3] = {y, u, v};
    const uint8_t *plane[3];
    size_t room[3];
    for (int i = 0; i < 3; i++) {
        jlong n = from[i] ? (*env)->GetDirectBufferCapacity(env, from[i]) : 0;
        plane[i] = n > 0 ? (*env)->GetDirectBufferAddress(env, from[i]) : NULL;
        room[i] = n > 0 ? (size_t)n : 0;
    }
    jint s[12];
    if (!shape || (*env)->GetArrayLength(env, shape) != 12) return JNI_FALSE;
    (*env)->GetIntArrayRegion(env, shape, 0, 12, s);
    return bitchord_film_picture((uint32_t)id, plane, room, (int32_t[]){s[0], s[2], s[4]}, (int32_t[]){s[1], s[3], s[5]}, s[6], s[7], s[8], s[9], s[10] != 0, s[11] != 0, next);
}

static jboolean JNICALL blind(JNIEnv *env, jclass c) { (void)env; (void)c; return !vulkan_fits(); }

// Automix's models, straight from the APK, for audio/onnx.h. They may outlast a window, so the application is asked for them.
static _Atomic(AAssetManager *) assets;
static void keep_assets(JNIEnv *env) {
    if (assets || (*env)->PushLocalFrame(env, 8) != 0) { (*env)->ExceptionClear(env); return; }
    jclass here = (*env)->GetObjectClass(env, activity);
    jmethodID all = (*env)->GetMethodID(env, here, "getApplicationContext", "()Landroid/content/Context;");
    jobject whole = all ? (*env)->CallObjectMethod(env, activity, all) : NULL;
    jmethodID get = whole && !(*env)->ExceptionCheck(env) ? (*env)->GetMethodID(env, (*env)->GetObjectClass(env, whole), "getAssets", "()Landroid/content/res/AssetManager;") : NULL;
    jobject manager = get ? (*env)->CallObjectMethod(env, whole, get) : NULL;
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); manager = NULL; }
    jobject kept = manager ? (*env)->NewGlobalRef(env, manager) : NULL;  // for as long as the process lives
    if (kept) assets = AAssetManager_fromJava(env, kept);
    (*env)->PopLocalFrame(env, NULL);
}
const void *bitchord_model(const char *name, size_t *len, void **keep) {
    char path[128];
    snprintf(path, sizeof path, "models/%s", name);
    AAsset *file = assets ? AAssetManager_open(assets, path, AASSET_MODE_BUFFER) : NULL;
    const void *at = file ? AAsset_getBuffer(file) : NULL;
    if (!at) { if (file) AAsset_close(file); return NULL; }
    *len = (size_t)AAsset_getLength64(file);
    *keep = file;
    return at;
}
void bitchord_model_done(void *keep) { AAsset_close(keep); }

__attribute__((visibility("default"))) void ANativeActivity_onCreate(ANativeActivity *a, void *saved, size_t size) {
    vm = a->vm;
    JNIEnv *env = a->env;
    if (activity) (*env)->DeleteGlobalRef(env, activity);
    activity = (*env)->NewGlobalRef(env, a->clazz);
    window = a;
    tv = leanback(env);
    hear_tongue(env);
    keep_assets(env);
    // The library exports nothing else, so Java is told where these are.
    const JNINativeMethod ways[] = {
        {"beat", "(ID)V", (void *)beat}, {"card", "()[B", (void *)card}, {"queue", "()[B", (void *)queue}, {"picture", "()[B", (void *)picture},
        {"poke", "()V", (void *)poke}, {"watch", "([B)[B", (void *)watch}, {"source", "(J)[B", (void *)source}, {"cover", "(I)[B", (void *)cover},
        {"work", "(I)[B", (void *)work}, {"discord", "(IJ)[B", (void *)discord}, {"car", "([B)[B", (void *)car}, {"carCover", "([B)[B", (void *)car_cover},
        {"pull", "(Ljava/nio/ByteBuffer;II)V", (void *)dac_pull}, {"lost", "()V", (void *)dac_lost},
        {"filmWanted", "(I)I", (void *)film_wanted}, {"clipNext", "(I[J)Ljava/lang/String;", (void *)clip_next}, {"clipWhen", "(IJ)I", (void *)clip_when}, {"filmEnd", "(IZ)V", (void *)film_end},
        {"filmPicture", "(ILjava/nio/ByteBuffer;Ljava/nio/ByteBuffer;Ljava/nio/ByteBuffer;[IJ)Z", (void *)film_picture},
        {"blind", "()Z", (void *)blind},
    };
    (*env)->RegisterNatives(env, (*env)->GetObjectClass(env, a->clazz), ways, sizeof ways / sizeof *ways);
    if (android_get_device_api_level() >= 34) bc_audio_exact_way(&java_dac);
    blood_host_on_create(a, saved, size);
}

// startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)))
static bool view(JNIEnv *env, const char *url) {
    jclass uri_class = (*env)->FindClass(env, "android/net/Uri");
    jclass intent_class = (*env)->FindClass(env, "android/content/Intent");
    jclass activity_class = (*env)->GetObjectClass(env, activity);
    if (!uri_class || !intent_class || !activity_class) return false;
    jmethodID parse = (*env)->GetStaticMethodID(env, uri_class, "parse", "(Ljava/lang/String;)Landroid/net/Uri;");
    jmethodID make = (*env)->GetMethodID(env, intent_class, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V");
    jmethodID start = (*env)->GetMethodID(env, activity_class, "startActivity", "(Landroid/content/Intent;)V");
    if (!parse || !make || !start) return false;
    jstring text = (*env)->NewStringUTF(env, url), action = (*env)->NewStringUTF(env, "android.intent.action.VIEW");
    if (!text || !action) return false;
    jobject uri = (*env)->CallStaticObjectMethod(env, uri_class, parse, text);
    if ((*env)->ExceptionCheck(env)) return false;
    jobject intent = (*env)->NewObject(env, intent_class, make, action, uri);
    if ((*env)->ExceptionCheck(env)) return false;
    // Throws when no app opens links.
    (*env)->CallVoidMethod(env, activity, start, intent);
    return !(*env)->ExceptionCheck(env);
}

// startActivity(new Intent().setClassName(this, "….LoginActivity"))
static bool login(JNIEnv *env, const char *unused) {
    (void)unused;
    jclass intent_class = (*env)->FindClass(env, "android/content/Intent");
    jclass activity_class = (*env)->GetObjectClass(env, activity);
    if (!intent_class || !activity_class) return false;
    jmethodID make = (*env)->GetMethodID(env, intent_class, "<init>", "()V");
    jmethodID name = (*env)->GetMethodID(env, intent_class, "setClassName", "(Landroid/content/Context;Ljava/lang/String;)Landroid/content/Intent;");
    jmethodID start = (*env)->GetMethodID(env, activity_class, "startActivity", "(Landroid/content/Intent;)V");
    if (!make || !name || !start) return false;
    jobject intent = (*env)->NewObject(env, intent_class, make);
    jstring page = (*env)->NewStringUTF(env, "com.music.bitchord.blood.LoginActivity");
    if (!intent || !page) return false;
    (*env)->CallObjectMethod(env, intent, name, activity, page);
    if ((*env)->ExceptionCheck(env)) return false;
    (*env)->CallVoidMethod(env, activity, start, intent);
    return !(*env)->ExceptionCheck(env);
}

// MainActivity.bars("1") for a white page
static bool bars(JNIEnv *env, const char *light) {
    jclass here = (*env)->GetObjectClass(env, activity);
    jmethodID way = here ? (*env)->GetMethodID(env, here, "bars", "(Z)V") : NULL;
    if (!way) return false;
    (*env)->CallVoidMethod(env, activity, way, (jboolean)(light[0] == '1'));
    return !(*env)->ExceptionCheck(env);
}

// MainActivity.film("7 /path")
static bool film(JNIEnv *env, const char *text) {
    jclass here = (*env)->GetObjectClass(env, activity);
    jmethodID way = here ? (*env)->GetStaticMethodID(env, here, "film", "(Ljava/lang/String;)V") : NULL;
    jstring what = way ? (*env)->NewStringUTF(env, text) : NULL;
    if (!what) return false;
    (*env)->CallStaticVoidMethod(env, here, way, what);
    return !(*env)->ExceptionCheck(env);
}

static bool with_java(bool (*what)(JNIEnv *, const char *), const char *text) {
    if (!vm || !activity) return false;
    JNIEnv *env = NULL;
    bool attached = false;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return false;
        attached = true;
    }
    bool ok = false;
    if ((*env)->PushLocalFrame(env, 16) == 0) {
        ok = what(env, text);
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        (*env)->PopLocalFrame(env, NULL);
    } else {
        (*env)->ExceptionClear(env);
    }
    if (attached) (*vm)->DetachCurrentThread(vm);
    return ok;
}

// Buzz.play(activity, how), for audio/buzz.c
static bool buzz(JNIEnv *env, const char *how) {
    jclass here = (*env)->GetObjectClass(env, activity);
    jmethodID way = here ? (*env)->GetMethodID(env, here, "buzz", "(I)V") : NULL;
    if (!way) return false;
    (*env)->CallVoidMethod(env, activity, way, (jint)atoi(how));
    return !(*env)->ExceptionCheck(env);
}
void bitchord_buzz(uint32_t how) {
    char text[12];
    snprintf(text, sizeof text, "%u", how);
    with_java(buzz, text);
}

bool bitchord_open_url(const char *url) { return with_java(view, url); }
bool bitchord_film(uint32_t id, const char *path) {
    char text[4096];
    int n = snprintf(text, sizeof text, "%u %s", id, path);
    return n > 0 && (size_t)n < sizeof text && with_java(film, text);
}
// Hand.give(activity, path, keep): the path begins with "1" when it is to be kept in the photos.
static bool hand(JNIEnv *env, const char *text) {
    jclass here = (*env)->GetObjectClass(env, activity);
    jmethodID way = here ? (*env)->GetMethodID(env, here, "hand", "(Ljava/lang/String;Z)Z") : NULL;
    jstring path = way ? (*env)->NewStringUTF(env, text + 1) : NULL;
    return path && (*env)->CallBooleanMethod(env, activity, way, path, (jboolean)(text[0] == '1')) && !(*env)->ExceptionCheck(env);
}
bool bitchord_hand(const char *path, bool keep) {
    char text[4096];
    int n = snprintf(text, sizeof text, "%d%s", keep, path);
    return n > 0 && (size_t)n < sizeof text && with_java(hand, text);
}
// A file out of the app's package, for ink.c, which lets go of it.
uint8_t *bitchord_asset(const char *name, size_t *len) {
    AAsset *file = assets ? AAssetManager_open(assets, name, AASSET_MODE_BUFFER) : NULL;
    off64_t n = file ? AAsset_getLength64(file) : 0;
    uint8_t *out = n > 0 ? malloc((size_t)n) : NULL;
    if (out && AAsset_read(file, out, (size_t)n) != n) { free(out); out = NULL; }
    if (file) AAsset_close(file);
    *len = out ? (size_t)n : 0;
    return out;
}
bool bitchord_sign_in(void) { return with_java(login, ""); }
// MainActivity.choose()
static bool choose(JNIEnv *env, const char *text) {
    (void)text;
    jclass here = (*env)->GetObjectClass(env, activity);
    jmethodID way = here ? (*env)->GetMethodID(env, here, "choose", "()Z") : NULL;
    return way && (*env)->CallBooleanMethod(env, activity, way) && !(*env)->ExceptionCheck(env);
}
bool bitchord_choose(void) { return with_java(choose, ""); }
// Whether a finger has hold of something that slides up and down: read in native_activity.c.
_Atomic bool bitchord_held;
void bitchord_hold(bool on) { bitchord_held = on; }

void bitchord_bars(bool light) { with_java(bars, light ? "1" : "0"); }

#include "chromecast.h"
