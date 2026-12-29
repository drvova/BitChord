# BitChord in Blood

The start of a BitChord written in [Blood](https://github.com/anomalyco/blood): one core, one player and
one interface for desktop, Android and iOS. It plays the music files on your device. The Kotlin app is
still the full one, and nothing here changes it.

| Folder | What is in it |
| --- | --- |
| `core/` | Queue, LRC lyrics, equalizer maths, the crossfade planner, playlist edits, library search. No I/O. |
| `audio/` | The player: two decks, crossfades, a ten-band filter and a limiter, over [miniaudio](https://miniaud.io). |
| `app/` | The state, what each action does, and every screen. |
| `desktop/`, `android/`, `ios/` | What each system needs to start it. |

## What it does

- Plays MP3, FLAC and WAV files from a folder and the folders inside it. Titles and artists come from file
  names (`Artist - Title.mp3`).
- Queue, shuffle, repeat, search and seeking, with a crossfade between songs.
- Lyrics from an `.lrc` file next to the song, word by word when it has word times.
- Seven equalizer sliders, with BitChord's presets.

## What it does not do yet

- YouTube Music: search, streaming, sign-in, library and downloads. Spotify import, Discord and Listen Together.
- Automix. The planner is ported, but not the song analysis that feeds it, so songs get a plain crossfade.
- Tags, cover art, and M4A, OGG or Opus files.
- Android background playback. There is no media service or notification, so Android can stop the music once
  the app is out of sight. On either phone, a hidden app stops choosing songs: at most the next one plays.
- TV and Wear OS.

## Build

Install Blood 0.0.26, the version `workspace.blood` names, and run these in this folder.

```sh
blood check && blood lint && blood test
```

**Desktop.** The window opens on `~/Music`, or on the folder you name.

```sh
blood build bitchord.desktop.main -o bitchord
./bitchord ~/some/folder
```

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
updated. `audio/vendor/miniaudio.h` is miniaudio 0.11.22 (public domain or MIT-0).
