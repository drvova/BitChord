# BitChord in Blood

The start of a BitChord written in [Blood](https://github.com/anomalyco/blood): one core, one player and
one interface for desktop, Android and iOS. It plays the music files on your device and browses YouTube Music. The Kotlin app is
still the full one, and nothing here changes it.

| Folder | What is in it |
| --- | --- |
| `core/` | Queue, LRC lyrics, equalizer maths, the crossfade planner, playlist edits, library search, and reading YouTube Music's pages. No I/O. |
| `audio/` | The player: two decks, crossfades, a ten-band filter and a limiter, over [miniaudio](https://miniaud.io). Streams are decoded by [libopus](https://opus-codec.org). |
| `net/` | Requests, each on a thread of its own, over Blood's HTTP client. |
| `app/` | The state, what each action does, and every screen. |
| `desktop/`, `android/`, `ios/` | What each system needs to start it. |

## What it does

- Plays MP3, FLAC and WAV files from a folder and the folders inside it. Titles and artists come from file
  names (`Artist - Title.mp3`).
- Queue, shuffle, repeat, search and seeking, with a crossfade between songs.
- Lyrics from an `.lrc` file next to the song, word by word when it has word times.
- Seven equalizer sliders, with BitChord's presets.
- Home, Explore and search from YouTube Music, signed out. A song there plays in the app, while it is still
  arriving, and the songs beside it follow.
- Choosing the audio output, from the player.
- Looks like the Kotlin app: its typefaces, icons, colours and sizes, the floating tab bar and mini player, and
  the full-screen player with colours taken from the cover. The cover comes from the song's MP3 or FLAC tag, or
  from `cover.jpg` or the like beside it. A song without one gets a coloured tile.
- The bars are frosted glass. Blood blurs only on Apple's systems, so `app/frost.blood` does it on the CPU, for all.

## What it does not do yet

- YouTube Music signed in: your library there, the Radio tab (it needs an account) and downloads.
- Online songs that only play for an account, or that need YouTube's proof that a browser asked, and live
  broadcasts. YouTube also turns some networks away as bots, and then nothing online plays.
- Swiping YouTube Music's shelves. They move with buttons, because Blood scrolls only up and down.
- Spotify import, Discord and Listen Together.
- Automix. The planner is ported, but not the song analysis that feeds it, so songs get a plain crossfade.
- Titles and artists from tags, and M4A, OGG or Opus files.
- Android background playback. There is no media service or notification, so Android can stop the music once
  the app is out of sight. On either phone, a hidden app stops choosing songs: at most the next one plays.
- TV and Wear OS.

## Build

Install Blood 0.0.26, the version `workspace.blood` names, and run these in this folder.

```sh
blood check && blood test
blood lint   # exits 1 on its warnings, and there are a few
```

**Desktop.** The window opens on `~/Music`, or on the folder you name.

```sh
desktop/build.sh
target/desktop/bitchord ~/some/folder
```

Blood's own TLS is new: it calls itself unaudited, speaks only TLS 1.3 and knows no proxy. `BITCHORD_RELAY` names
an HTTP address to put in front of every request instead, for testing: `http://127.0.0.1:8099`.

Keep the `fonts` folder beside the program. Without it, text is in the system's typeface.

Linux also needs [wgpu-native](https://github.com/gfx-rs/wgpu-native) where the C compiler finds it.

**Android** 9 or newer, 64-bit ARM, with Vulkan. Set `ANDROID_NDK_HOME` and `ANDROID_HOME`:

```sh
android/build.sh
adb install target/android/bitchord.apk
adb push song.mp3 /sdcard/Android/data/com.music.bitchord.blood/files/Music/   # after opening it once
```

It installs next to the Kotlin app.

**iOS** 17.4 or newer, on a Mac with Xcode and a checkout of Blood at the same version:

```sh
BLOOD_SRC=~/src/blood ios/build.sh sim
xcrun simctl install booted target/ios-sim-arm64/BitChord.app
```

`ios/build.sh device` builds for a phone; the script says how to sign it. Copy songs into BitChord's folder
in the Files app.

## Copied code

`android/android/`, `android/mac/` and the `android/ui_*.h` files are unchanged copies from Blood 0.0.26's
`pkg/ui` (MIT), because its build only reads C files inside the package. Copy them again when Blood is
updated. `ios/host.m` adds what Blood's iOS host leaves out; look at it again then too. `audio/vendor/miniaudio.h` is miniaudio 0.11.22 (public domain or MIT-0).
