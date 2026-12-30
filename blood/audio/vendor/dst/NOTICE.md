# DST decoder

`decoder.c` derives from Peter Ross's FFmpeg DST decoder through DSD-Nexus, commit
`b3f443d4c42ccf52806eb57def3b3a34805714bd`: https://github.com/wichers/dsd-nexus/tree/b3f443d4c42ccf52806eb57def3b3a34805714bd/libs/libdst

License: LGPL-2.1-or-later. See `COPYING.LGPL-2.1`.

This is the Kotlin app's copy of it (`app/src/main/cpp/dsd/dst`), whose `NOTICE.md` lists its changes. Changed once more in
December 2026: it prints nothing, and `compat.h` finds aligned memory on Windows too.
