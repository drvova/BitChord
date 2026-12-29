// Has Discord show what plays, through its Social SDK. On an iPhone that wants a linked account: Discord's own page asks for it, and what
// comes back is a token for the presence alone, which the keychain holds. app/discord.blood says what to do and when.
// BITCHORD_DISCORD_APP is the entry in Discord's developer portal that people link their account to: see ios/build.sh.
#define DISCORDPP_IMPLEMENTATION
#include <discord_partner_sdk/discordpp.h>
#include "../net/discord_card.h"
#include "discord.h"

#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {

constexpr uint64_t APP = BITCHORD_DISCORD_APP;
// `news` of `Phone.discord`.
enum : uint32_t { NOTHING = 0, TAKEN = 2, REFUSED = 4, UNLINKED = 5, FAILED = 6, LINKED = 7 };
// A token is good for a week, and is renewed when less than this is left.
constexpr int64_t EARLY = 24 * 60 * 60;

struct Token {
    std::string refresh, access;
    int64_t until = 0;
};

std::shared_ptr<discordpp::Client> client;
std::optional<Token> token;
std::optional<DiscordCard> card;
bool linking = false, renewing = false, joining = false;
// Discord closed the line on the token.
bool stale = false;
uint32_t once = NOTHING;
// Answers to an account that was unlinked meanwhile, and to a card that was replaced, say nothing.
uint64_t account = 0, turns = 0;
int64_t clock_ = 0;

std::vector<std::string> split(const std::string &text) {
    std::vector<std::string> out(1);
    for (char c : text) { if (c == '\n') out.emplace_back(); else out.back() += c; }
    return out;
}

void keep(Token t) {
    bitchord_discord_keep((t.refresh + "\n" + t.access + "\n" + std::to_string(t.until)).c_str());
    token = std::move(t);
    stale = false;
}

void refused() {
    if (card) once = REFUSED;
    card.reset();
}

void forget() {
    account++;
    turns++;
    token.reset();
    card.reset();
    stale = renewing = joining = false;
    bitchord_discord_keep(nullptr);
    client->ClearRichPresence();
    client->Disconnect();
}

void show() {
    if (!card) return;
    client->UpdateRichPresence(card->activity(), [turn = ++turns](discordpp::ClientResult result) {
        if (turn != turns) return;
        if (result.Successful()) once = TAKEN; else refused();
    });
}

void join() {
    joining = true;
    client->UpdateToken(discordpp::AuthorizationTokenType::Bearer, token->access, [mine = account](discordpp::ClientResult result) {
        if (mine != account) return;
        joining = false;
        if (result.Successful()) client->Connect(); else { stale = true; refused(); }
    });
}

void renew() {
    renewing = true;
    client->RefreshToken(APP, token->refresh, [mine = account](discordpp::ClientResult result, std::string access, std::string refresh, discordpp::AuthorizationTokenType, int32_t seconds, std::string) {
        if (mine != account) return;
        renewing = false;
        if (result.Successful()) {
            keep({refresh, access, clock_ + seconds});
            join();
            return;
        }
        int status = static_cast<int>(result.Status());
        // It was taken back, in Discord's settings. Anything else is tried again.
        if (result.Type() == discordpp::ErrorType::HTTPError && (status == 400 || status == 401)) forget(); else refused();
    });
}

void open() {
    if (client) return;
    client = std::make_shared<discordpp::Client>();
    client->SetApplicationId(APP);
    client->SetStatusChangedCallback([](discordpp::Client::Status status, discordpp::Client::Error error, int32_t) {
        // What it showed before is gone with the old line.
        if (status == discordpp::Client::Status::Ready) show();
        if (status != discordpp::Client::Status::Disconnected) return;
        if (error == discordpp::Client::Error::UnexpectedClose) stale = true;
        refused();
    });
    char raw[8192];
    size_t n = bitchord_discord_kept(raw, sizeof raw);
    std::vector<std::string> parts = split(std::string(raw, n));
    if (parts.size() == 3 && !parts[0].empty()) token = Token{parts[0], parts[1], std::strtoll(parts[2].c_str(), nullptr, 10)};
}

void link() {
    if (linking || token) return;
    linking = true;
    auto failed = [] { linking = false; once = FAILED; };
    auto proof = client->CreateAuthorizationCodeVerifier();
    discordpp::AuthorizationArgs args;
    args.SetClientId(APP);
    args.SetScopes(discordpp::Client::GetDefaultPresenceScopes());
    args.SetCodeChallenge(proof.Challenge());
    client->Authorize(args, [proof, failed](discordpp::ClientResult result, std::string code, std::string back) {
        if (!result.Successful()) { failed(); return; }
        client->GetToken(APP, code, proof.Verifier(), back, [failed](discordpp::ClientResult got, std::string access, std::string refresh, discordpp::AuthorizationTokenType, int32_t seconds, std::string) {
            if (!got.Successful()) { failed(); return; }
            linking = false;
            keep({refresh, access, clock_ + seconds});
        });
    });
}

void unlink() {
    if (!token) return;
    // Whether or not that arrives, nothing here knows it any more.
    client->RevokeToken(APP, token->refresh, [](discordpp::ClientResult) {});
    forget();
}

void reach() {
    if (renewing || joining) return;
    switch (client->GetStatus()) {
        case discordpp::Client::Status::Ready: show(); return;
        case discordpp::Client::Status::Disconnected: break;
        // It is on its way, and shows the card then.
        default: return;
    }
    if (stale || token->until - clock_ < EARLY) renew(); else join();
}

}

uint32_t bitchord_discord_news(int64_t now) {
    clock_ = now;
    open();
    discordpp::RunCallbacks();
    if (once != NOTHING) { uint32_t it = once; once = NOTHING; return it; }
    if (linking) return NOTHING;
    return token ? LINKED : UNLINKED;
}

void bitchord_discord_hear(const char *said, int64_t now) {
    clock_ = now;
    std::string text = said;
    if (text.empty()) return;
    open();
    if (text == "link") { link(); return; }
    if (text == "unlink") { unlink(); return; }
    if (!token) return;
    if (text == "off") {
        turns++;
        card.reset();
        client->ClearRichPresence();
        return;
    }
    std::vector<std::string> c = split(text);
    if (c.size() != 7) return;
    card = DiscordCard{c[1], c[2], c[3], c[4], std::strtoll(c[5].c_str(), nullptr, 10), std::strtoll(c[6].c_str(), nullptr, 10)};
    reach();
}
