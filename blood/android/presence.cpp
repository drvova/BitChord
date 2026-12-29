// Has Discord's own app on this phone show a card, through its Social SDK. Nobody signs in for that: the SDK talks to the app, which is
// signed in already. Only in builds that were given the SDK, and only for the one thread of Discord.java.
#define DISCORDPP_IMPLEMENTATION
#include "discordpp.h"
#include "../net/discord_card.h"

#include <jni.h>

#include <cstdint>
#include <memory>
#include <string>

namespace {

// As in Discord.java.
enum { WAITING = 0, TAKEN = 2, REFUSED = 4 };

std::shared_ptr<discordpp::Client> client;
int answer = WAITING;
// An answer to a card that was replaced meanwhile says nothing.
uint64_t turns = 0;

std::string text(JNIEnv *env, jbyteArray from) {
    jsize n = from ? env->GetArrayLength(from) : 0;
    std::string out(static_cast<size_t>(n), '\0');
    if (n) env->GetByteArrayRegion(from, 0, n, reinterpret_cast<jbyte *>(out.data()));
    return out;
}

}

extern "C" JNIEXPORT void JNICALL Java_com_music_bitchord_blood_Discord_show(JNIEnv *env, jclass, jlong app, jbyteArray title, jbyteArray artist, jbyteArray art, jbyteArray link, jlong from, jlong to) {
    if (!client) client = std::make_shared<discordpp::Client>();
    client->SetApplicationId(static_cast<uint64_t>(app));
    DiscordCard card{text(env, title), text(env, artist), text(env, art), text(env, link), from, to};
    answer = WAITING;
    client->UpdateRichPresence(card.activity(), [turn = ++turns](discordpp::ClientResult result) {
        if (turn == turns) answer = result.Successful() ? TAKEN : REFUSED;
    });
}

extern "C" JNIEXPORT void JNICALL Java_com_music_bitchord_blood_Discord_clear(JNIEnv *, jclass) {
    turns++;
    if (client) client->ClearRichPresence();
}

// Lets the SDK do its work, and says what became of the last card.
extern "C" JNIEXPORT jint JNICALL Java_com_music_bitchord_blood_Discord_turn(JNIEnv *, jclass) {
    discordpp::RunCallbacks();
    return answer;
}
