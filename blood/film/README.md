# Keys, a film

12 seconds, 9:16, 120 BPM: the keys of the player as real things, then the app itself. It is made with
[Bloodshot](https://github.com/anomalyco/bloodshot), which has its own version of Blood, so it isn't part of this workspace.

Copy `keys.blood` to `src/examples/flagship/` in a checkout of Bloodshot, and there:

    ./scripts/bloodshot build keys
    KEYS_SCREENS=…/blood/film/screens ./target/keys --lint
    KEYS_SCREENS=…/blood/film/screens ./target/keys --render keys.mp4

`screens/` has four pictures the app drew of itself, with made-up songs.
