// What only the activity can do. Android enters the app here, and the rest is Blood's own host: its
// `ANativeActivity_onCreate` is compiled as `blood_host_on_create` (see package.blood), because Blood
// lets the library export that name and no other of ours.
#include <android/native_activity.h>
#include <jni.h>
#include <stdbool.h>
#include <stddef.h>
#undef ANativeActivity_onCreate

static JavaVM *vm;
static jobject activity;

__attribute__((visibility("default"))) void ANativeActivity_onCreate(ANativeActivity *a, void *saved, size_t size) {
    vm = a->vm;
    JNIEnv *env = a->env;
    if (activity) (*env)->DeleteGlobalRef(env, activity);
    activity = (*env)->NewGlobalRef(env, a->clazz);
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

bool bitchord_open_url(const char *url) {
    if (!vm || !activity) return false;
    JNIEnv *env = NULL;
    bool attached = false;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return false;
        attached = true;
    }
    bool ok = false;
    if ((*env)->PushLocalFrame(env, 16) == 0) {
        ok = view(env, url);
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        (*env)->PopLocalFrame(env, NULL);
    } else {
        (*env)->ExceptionClear(env);
    }
    if (attached) (*vm)->DetachCurrentThread(vm);
    return ok;
}
