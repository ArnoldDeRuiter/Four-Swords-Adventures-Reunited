// Between the app and companion/player.h, and the sound. Everything but the sound's callbacks comes from the app's main thread
#include <jni.h>
#include <aaudio/AAudio.h>
#include <android/bitmap.h>
#include <android/log.h>
#include "../../../../../mixer.h"

static CompanionPlayer player;

class Sound {
public:
    void begin() {
        broken = false;
        AAudioStreamBuilder *b = nullptr;
        if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return;
        AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setChannelCount(b, 2);
        AAudioStreamBuilder_setDataCallback(b, fill, this);
        AAudioStreamBuilder_setErrorCallback(b, [](AAudioStream *, void *self, aaudio_result_t) { ((Sound *)self)->broken = true; }, this);
        aaudio_result_t r = AAudioStreamBuilder_openStream(b, &stream);
        AAudioStreamBuilder_delete(b);
        if (r == AAUDIO_OK) {
            mixer.begin(AAudioStream_getSampleRate(stream));
            r = AAudioStream_requestStart(stream);
        }
        if (r != AAUDIO_OK) __android_log_print(ANDROID_LOG_WARN, "companion", "No sound: %s", AAudio_convertResultToText(r));
    }
    void end() {
        if (stream) AAudioStream_close(stream);
        stream = nullptr;
    }
    void look() { // Headphones that come or go end it
        if (broken) end(), begin();
    }

private:
    AAudioStream *stream = nullptr;
    std::atomic<bool> broken{ false };
    DeviceMixer mixer{ player };

    static aaudio_data_callback_result_t fill(AAudioStream *, void *self, void *to, int32_t count) {
        ((Sound *)self)->mixer.fill((int16_t *)to, count);
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
};
static Sound sound;

#define NATIVE(type, name) extern "C" JNIEXPORT type JNICALL Java_reunited_companion_Native_##name

NATIVE(jboolean, start)(JNIEnv *env, jobject, jint device, jstring address) {
    const char *const text = env->GetStringUTFChars(address, nullptr);
    const bool good = player.start(device, text);
    env->ReleaseStringUTFChars(address, text);
    sound.end();
    if (good) sound.begin();
    return good;
}
NATIVE(void, stop)(JNIEnv *, jobject) {
    sound.end();
    player.stop();
}
NATIVE(void, hold)(JNIEnv *, jobject, jint buttons) { player.hold(buttons); }
NATIVE(jint, status)(JNIEnv *, jobject) { return player.status(); }
NATIVE(jint, player)(JNIEnv *, jobject) { return player.player(); }
NATIVE(jboolean, shakes)(JNIEnv *, jobject) { return player.shakes(); }
NATIVE(jboolean, inUse)(JNIEnv *, jobject) { return player.inUse(); }
NATIVE(void, watch)(JNIEnv *, jobject, jboolean on, jboolean fast) { player.watch(on, fast); }
static int tvWidth = 0;
NATIVE(jint, tvWidth)(JNIEnv *, jobject) { return tvWidth; }
NATIVE(jint, tvPicture)(JNIEnv *env, jobject, jobject bitmap, jint seen) {
    AndroidBitmapInfo info;
    void *dots;
    if (AndroidBitmap_getInfo(env, bitmap, &info) || info.width != TvOnDevice::WIDTH || info.height != TvOnDevice::HEIGHT ||
        info.format != ANDROID_BITMAP_FORMAT_RGBA_8888 || AndroidBitmap_lockPixels(env, bitmap, &dots))
        return seen;
    const uint32_t number = player.tv.picture((uint32_t *)dots, info.stride / 4, seen, tvWidth);
    AndroidBitmap_unlockPixels(env, bitmap);
    return number;
}
NATIVE(jint, picture)(JNIEnv *env, jobject, jobject bitmap, jint seen) {
    sound.look();
    AndroidBitmapInfo info;
    void *dots;
    if (AndroidBitmap_getInfo(env, bitmap, &info) || info.width != CompanionPlayer::WIDTH || info.height != CompanionPlayer::HEIGHT ||
        info.format != ANDROID_BITMAP_FORMAT_RGBA_8888 || AndroidBitmap_lockPixels(env, bitmap, &dots))
        return seen;
    const uint32_t number = player.picture((uint32_t *)dots, info.stride / 4, seen);
    AndroidBitmap_unlockPixels(env, bitmap);
    return number;
}
