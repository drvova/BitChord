# Keys, a film

30 seconds, 9:16, 80.5 BPM: the keys of the player as real things, then the app itself. It is made with
[Bloodshot](https://github.com/anomalyco/bloodshot), which has its own version of Blood, so it isn't part of this workspace.

Copy `keys.blood` to `src/examples/flagship/` in a checkout of Bloodshot, and there:

    ./scripts/bloodshot build keys
    KEYS_SCREENS=…/blood/film/screens KEYS_TEXTURES=FOLDER ./target/keys --lint
    KEYS_SCREENS=…/blood/film/screens KEYS_TEXTURES=FOLDER ./target/keys --render keys.mp4

## The best picture

Bloodshot has [Open Image Denoise](https://www.openimagedenoise.org) on a Mac only. `oidn.patch` (`git apply` it before the
build) gives it to the CPU renderer on Linux as well, for when `BLOODSHOT_OIDN_LIB` names `libOpenImageDenoise.so.2`; the
one in the Python package `pyoidn` will do. Then `render.sh` makes the frames, and goes on where it stopped. They count
at 120 a second; it makes every other one, for 60 fps, which is the most TikTok takes. A 1 at its end makes them all:

    KEYS_SONG= ./target/keys --audio-out keys.wav
    KEYS_WAV=$PWD/keys.wav BLOODSHOT_OIDN_LIB=… ./render.sh BLOODSHOT FRAMES
    mkdir OUT; for f in $(seq 0 2 3577); do ln -s "$PWD/FRAMES/f$f.png" OUT/$((f / 2)).png; done
    ffmpeg -framerate 60 -i OUT/%d.png -i keys.wav -vf "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p" \
        -c:v libx264 -preset slow -crf 13 -colorspace bt709 -color_primaries bt709 -color_trc bt709 -c:a aac -b:a 320k \
        -movflags +faststart keys.mp4

`screens/` has four pictures the app drew of itself, with made-up songs.

## The phone

It is measured off a picture of a vivo phone, with its name and ZEISS on it. Those names belong to vivo and to ZEISS.

What is printed on its camera is drawn by `decals.py`, which needs numpy, OpenCV and Pillow:

    python decals.py screens

## The surfaces

`textures.py` makes the wear on the keys, the marks on the glass, the grain of plastic and paint, and the stone. What it makes
isn't in this repository, because part of it comes from pictures that are free to use but not to pass on:

1. From [Textureholic](https://textureholic.com), as `SCANS/049.png`, `067.png` and `074.png`:
   - `049`: <https://files.textureholic.com/originals/aa0f229cbfea071c0a0f1fe1f982e207364a377b45f2941db2e058d5b4491c5d.png>
   - `067`: <https://files.textureholic.com/originals/53b4386c187d0fe7f6e76c1b7ef681a646ce70f42659d610d22ec2a68e0ce4bc.png>
   - `074`: <https://files.textureholic.com/originals/caa1b7da1fd5049fd30344a08683ae5b9b1a588444533e854c61f08ac4247e3d.png>
2. From [MapSynth](https://github.com/xirtus/Mapsynth): `mapsynth preset dark_rock --size 2048 --out GROWN` and
   `mapsynth preset coast_sand_01 --size 1024 --out GROWN`
3. `python textures.py SCANS GROWN FOLDER`

## The song

The cuts fall on the beats of "3 Strikes" by Terror Jr (80.5 BPM), which isn't in here either. With `KEYS_SONG=1` the film has
only the sounds of its keys and cuts, to put the song over; without it, it has a score of its own.
The phone comes in 5.96 seconds in, on a downbeat after a beat of silence: that is where the song's drop goes.
