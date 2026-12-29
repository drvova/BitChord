// The card the phones' shells give Discord's Social SDK, from the lines of `bitchord.presence.lines`. For android/presence.cpp and
// ios/discord.cpp, which include the SDK's discordpp.h before it.
#pragma once
#include <cstdint>
#include <string>

struct DiscordCard {
    std::string title, artist, art, link;
    int64_t from = 0, to = 0;

    discordpp::Activity activity() const {
        discordpp::Activity card;
        card.SetType(discordpp::ActivityTypes::Listening);
        card.SetStatusDisplayType(discordpp::StatusDisplayTypes::State);
        card.SetDetails(title);
        if (!artist.empty()) card.SetState(artist);
        discordpp::ActivityTimestamps times;
        times.SetStart(static_cast<uint64_t>(from));
        if (to > from) times.SetEnd(static_cast<uint64_t>(to));
        card.SetTimestamps(times);
        // Discord fetches it itself. Without one it shows the app's icon.
        if (!art.empty()) {
            discordpp::ActivityAssets assets;
            assets.SetLargeImage(art);
            card.SetAssets(assets);
        }
        if (!link.empty()) button(card, "Listen on YouTube Music", link);
        button(card, "Visit BitChord", "https://github.com/TeamBitChord/BitChord");
        return card;
    }

private:
    static void button(discordpp::Activity &to, const char *label, const std::string &url) {
        discordpp::ActivityButton one;
        one.SetLabel(label);
        one.SetUrl(url);
        to.AddButton(one);
    }
};
