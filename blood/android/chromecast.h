// TLS for net/chromecast.c, by way of CastLine.java. A line belongs to the thread that opened it, which is Java's too meanwhile.
static _Thread_local struct { JNIEnv *env; jobject line; jbyteArray room; jmethodID read, write, close; } pipe_line;

static bool pipe_threw(JNIEnv *env) {
    if (!(*env)->ExceptionCheck(env)) return false;
    (*env)->ExceptionClear(env);
    return true;
}
void bitchord_pipe_close(void) {
    JNIEnv *env = pipe_line.env;
    if (!env) return;
    if (pipe_line.line) { (*env)->CallVoidMethod(env, pipe_line.line, pipe_line.close); pipe_threw(env); }
    pipe_line.env = NULL;
    pipe_line.line = NULL;
    // What was made here goes with it.
    (*vm)->DetachCurrentThread(vm);
}
bool bitchord_pipe_open(uint32_t ip, uint32_t port) {
    JNIEnv *env = NULL;
    if (!vm || !activity || (*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return false;
    pipe_line.env = env;
    pipe_line.line = NULL;
    // A thread like this one only finds the system's classes by name, but the activity knows the app's.
    jclass here = (*env)->GetObjectClass(env, activity);
    jmethodID dial = (*env)->GetStaticMethodID(env, here, "castLine", "(II)Lcom/music/bitchord/blood/CastLine;");
    jobject line = dial ? (*env)->CallStaticObjectMethod(env, here, dial, (jint)ip, (jint)port) : NULL;
    if (!pipe_threw(env) && line) {
        jclass its = (*env)->GetObjectClass(env, line);
        pipe_line.read = (*env)->GetMethodID(env, its, "read", "([BI)I");
        if (pipe_line.read) pipe_line.write = (*env)->GetMethodID(env, its, "write", "([B)Z");
        if (pipe_line.read && pipe_line.write) pipe_line.close = (*env)->GetMethodID(env, its, "close", "()V");
        if (!pipe_threw(env)) pipe_line.room = (*env)->NewByteArray(env, 16384);
        if (!pipe_threw(env) && pipe_line.room) { pipe_line.line = line; return true; }
    }
    bitchord_pipe_close();
    return false;
}
int64_t bitchord_pipe_read(uint8_t *out, size_t len, uint32_t ms) {
    JNIEnv *env = pipe_line.env;
    jint n = (*env)->CallIntMethod(env, pipe_line.line, pipe_line.read, pipe_line.room, (jint)ms);
    if (pipe_threw(env) || n < 0 || (size_t)n > len) return -1;
    if (n > 0) (*env)->GetByteArrayRegion(env, pipe_line.room, 0, n, (jbyte *)out);
    return n;
}
bool bitchord_pipe_write(const uint8_t *data, size_t len) {
    JNIEnv *env = pipe_line.env;
    jbyteArray b = (*env)->NewByteArray(env, (jsize)len);
    if (!b) { pipe_threw(env); return false; }
    (*env)->SetByteArrayRegion(env, b, 0, (jsize)len, (const jbyte *)data);
    bool ok = (*env)->CallBooleanMethod(env, pipe_line.line, pipe_line.write, b);
    if (pipe_threw(env)) ok = false;
    (*env)->DeleteLocalRef(env, b);
    return ok;
}
