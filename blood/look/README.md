# Looking at every page

A program that walks through the app with a made-up library and no network, and a script that looks at the pictures with OpenCV. Neither is
part of the app. No screen is needed. On Linux, with a Vulkan driver (Mesa's `lavapipe` will do) and `pip install opencv-python-headless numpy`:

```sh
blood build bitchord.look.main -o /tmp/look/look
look/look.py walk /tmp/look/look /tmp/look/out          # --quick for two walks instead of all
look/look.py check /tmp/look/out
look/look.py diff /tmp/look/out /tmp/look/kept
look/look.py keep /tmp/look/out /tmp/look/kept
```

- `walk` takes a picture of every page, menu and sheet: in English on four sizes of a phone's and a tablet's screen, three of a computer's window and a television, black and white, and in the other 19 languages
  on a phone. `LOOK_ONLY=library,player` takes only those.
- `check` says what is cut off, off the screen, hard to read, small for a finger, or on top of something else, in `report.txt`, and draws it
  in the pictures in `marked`. It measures; whether it matters is for you to say.
- `keep` keeps the English pictures as the ones that are right, and `diff` marks what has moved since, in `moved`. Compare pictures from
  the same machine: another driver draws letters a little differently.

`LOOK_COVERS=/a/folder` with folders `0` to `11` in it, each with a `cover.jpg`, gives each song a cover, and `LOOK_SWAY=left` or `right` tilts the phone.
`LOOK_DOWN=260` scrolls each page that many points down first.
`look crop PICTURE...` says which square of each the app shows, and `look depth FOLDER PICTURE...` writes what stands in front on each and
what is behind it, to tune `app/crop.blood` and `app/depth.blood` by.

The pages are in `pages` in `main.blood`. A new menu or sheet needs a line there.

## Keys, the knob and the glass

`look/metal/metal.sh OUT` renders what light does to the place for a finger in a key, to the volume's knob, to the caps of the faders, to the
window of the song's scale with its glass and its needle, and to the coat of the plate they are in, with Baku, once, and writes the pictures down as numbers: `app/metal_art.blood`, drawn by `app/metal.blood`.

## The panel of dots

The pages with nothing on them yet have a round panel of lights on which something turns: `app/panel.blood`.
`look/panel/panel.sh OUT` renders the headphones, the tape, the radio and the pair of rings from 36 sides with Baku, a
headless Blender, and writes down how bright each of the 56 by 56 lights is: `app/panel_art.blood`. The app draws the dots.
Covers for songs without one are dots as well, and drawn by the app alone: `app/dots.blood`.
