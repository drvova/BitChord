# BitChord in Blood

The start of a BitChord written in [Blood](https://github.com/anomalyco/blood): one core, one player and
one interface for desktop, Android and iOS. It plays the music files on your device and browses YouTube Music. It is a port of
[BitChord](https://github.com/TeamBitChord/BitChord) 1.12, called the Kotlin app below. That one's source was in this repository until
commit `18f11629`.

| Folder | What is in it |
| --- | --- |
| `core/` | Queue, LRC lyrics, equalizer maths, the crossfade planner, playlist edits, library search, and reading YouTube Music's pages. No I/O. |
| `audio/` | The player: two decks, crossfades, a ten-band filter and a limiter, over [miniaudio](https://miniaud.io). Streams are decoded by [libopus](https://opus-codec.org), and live broadcasts by [FAAD2](https://github.com/knik0/faad2). |
| `net/` | Requests, each on a thread of its own, over Blood's HTTP client. |
| `app/` | The state, what each action does, and every screen. |
| `desktop/`, `android/`, `ios/` | What each system needs to start it. |
| `assets/` | The typefaces, the models and the icon, which the apps have in common. |
| `watchos/` | The Apple Watch app, in Swift, because Blood has nothing for watches. The Wear OS app is in `../wearos/`. |

## What it does

- Plays MP3, FLAC, WAV, M4A (AAC and Apple Lossless), Ogg Vorbis, Opus and DSD (DSF, and DFF, packed or not) files from a folder and the folders inside it. Titles and
  artists come from the files' tags, or from their names (`Artist - Title.mp3`) without any.
- Queue, shuffle, repeat, search and seeking.
- A menu on every song, behind its three dots or a right click: like it, play it next, add it to the queue or a playlist,
  start its radio, download it, and move or remove it in the queue and in your own playlists.
- Likes and playlists. Signed in, they are your account's on YouTube Music, and a change it refuses is undone. Without
  an account, and for your own files, they are kept on this device.
- Automix: the playing song and the next are studied on the device for their beat, key, energy and ends, and mixed the
  way the planner picks, with bass swaps, filters, echoes and the next song at this one's tempo, which it then
  leaves again in small steps. The queue names the mix. Songs that can't be studied in time get a crossfade.
- The Kotlin app's two models hear the ending of the playing song and the opening of the next: one finds the beats, the other
  where somebody sings, so that two voices are kept apart in a mix. It takes a few seconds of work and some 260 MB of memory for each
  part, off to the side, and what they found is kept, for about 150 songs. Until they are done, on a device that is too warm, and where the models
  or ONNX Runtime are missing, a mix is planned from what the app measures itself, and then two songs can sing at once.
  They run on Linux. For Android they are in the app, but no phone has run them yet. The code for a Mac, Windows and iPhones has not
  been run, and an iPhone app gets them only when it is built with ONNX Runtime.
- Or a crossfade of up to 12 seconds, when Automix is off.
- Songs made equally loud, by what YouTube measured or a file's ReplayGain tag. Speeds from half to double at the same
  pitch, and silences left out. A party has neither.
- Spatial sound for headphones, as the Kotlin app makes it.
- Karaoke: the microphone beside the lyrics turns the vocals down, as far as you like, with the Kotlin app's voice model, which is in
  the app. On a test song, a spoken voice over synthesized music, 5% of the voice was left and 85% of the music. The Kotlin app's
  larger model, for the drums, the bass and the instruments as well, is fetched when you ask for it (27 MB) on a device with enough
  cores. That one has not been run here yet, only a stand-in of the same shape. Where the models or ONNX Runtime are missing, and for
  broadcasts, what both sides have in common between the bass and the hiss is turned down instead: that takes other things in the
  middle with it, and does nothing for a song in mono.
- On Android, the music in the car: Home, what you heard lately, liked songs and the library with its playlists, moods and downloads, with
  covers, a search, the queue, and buttons to like, shuffle, repeat and start a radio. "Play so and so" works there and on the phone.
- On Android, two widgets for the home screen, which are the Kotlin app's own layouts, and a tile among the quick settings.
- In the Kotlin app's 20 languages: the system's, or another one under *Settings*, *Look*. Every phrase is there in each. They were translated by machine: nobody who speaks them has read them through yet. YouTube Music is asked in it too. `core/phrases_*.blood` have the texts,
  one on a line in every language, and a test counts the lines.
- A sleep timer, in the menu of the playing song: after some minutes, with a fade, or when the song is over.
- Smaller streams to save data, set apart for Wi-Fi and mobile data on the phones.
- Lyrics from an `.lrc` file next to the song, word by word when it has word times.
- Lyrics translated under each line, into one of 24 languages. The lyrics you look at go to Google Translate for it, by
  an address Google doesn't promise to keep.
- Lyrics to share: tap the arrow over them, or hold a line, and pick up to 250 letters. They make a picture, or a film of up to three minutes in
  which each line lights up as it is sung, with that part of the song. As a story or as a card. BitChord writes the film itself, so it
  is the same everywhere. A song from the network has its sound in it once the player has all of it. A tap on a line plays from there.
- What you listened to: songs, artists and hours for a week, a month, a year or in all. It stays on the device, and a
  switch turns it off. With a token from [ListenBrainz](https://listenbrainz.org) your plays go there too, and wait
  while there is no network. The same goes for Libre.fm, and for Last.fm with a key you make there: say yes in the browser.
- Music on a WebDAV server, as Nextcloud and most network drives are: its songs join the library, and each is brought
  here whole before it plays, the next one while there is time. The last gigabyte stays on the device. Without https
  only for a server at home. The password is in a file of its own beside the settings, readable to nobody else, and
  in no backup. Songs of this device can be copied there, one from its menu or a whole playlist from its page's; where the
  name is taken you say whether to keep both, overwrite or skip. It goes on while the app may run: Android and iOS stop an app
  out of sight that plays nothing.
- Addons: music servers you add yourself, by pasting an address under Settings, Addons. BitChord comes with none and
  suggests none. They are searched beside YouTube Music, each with its own rows or the reason it has none, and their
  songs play, queue, go in playlists and download (into the folder "Addons") from there; the player names the addon.
  Whoever runs one sees what you search and play. They can be ordered, switched off, renamed and removed, and asked
  for another quality. A song comes here whole before it plays, up to 256 MB. When YouTube Music refuses a song,
  addons are asked for it, and only a recording with the same title and singer whose length is known to be within two
  seconds takes its place. Outside your own network an address must be HTTPS, also where an addon sends BitChord on
  to. An address can hold a key: it is kept in a file only you can read, masked on screen, and in no backup. A song
  that comes in pieces (HLS or DASH) is put together into one ordinary file first, also when its pieces are locked
  with AES-128; the best version is taken, or the lightest when you save data. Not opened: live broadcasts from
  addons, DRM, AC-4, addons that want proof from the phone's hardware, and lists of modules that run their own code.
  Tried against a stand-in server, not with anyone's real addon.
- Dolby Digital and Digital Plus in an MP4, folded down to stereo by FFmpeg's decoder. That is what a Dolby Atmos mix from an addon is;
  a switch under Settings, Addons asks for those. The sounds overhead are not heard: only Dolby's own decoder can read them, and
  unlike the Kotlin app this one doesn't use it on the phones that have it. The stereo mix is asked for unless you say otherwise.
- Music on a file share of a Windows PC or a network drive, over SMB 2 or 3, next to WebDAV and in the same way:
  `smb://server/share/folder`, or `\\server\share\folder`, with a port after the server if it has its own. As a guest, or
  with a name (`DOMAIN\name` where there is a domain) and a password, which itself is never sent. With a name everything is
  signed, and encrypted when the server wants it. A guest shares no secret with the server, so nothing protects what he
  hears. Only a server at home, by IPv4, and never through the proxy. The app never speaks SMB 1, and knows no Kerberos,
  no DFS and no list of a server's shares. It was tried against Samba 4.19, and not yet against Windows.
- Your own music server: Subsonic, which Navidrome, Gonic, Airsonic, Ampache and others speak, and Jellyfin. *Settings, Music on a server*. Its songs join the
  library and its playlists stand under it, with their covers. A song comes here whole before it plays, the next one ahead of time, so the equalizer, Automix and
  the rest work as with a file; the last gigabyte stays. Its lyrics come from the server too, and are asked for nowhere else. A song's menu downloads it into the folder *Server* of
  the music folder. The password isn't kept: Subsonic gets a salted hash of it, or takes an API key, and Jellyfin gives a token for it. Without https only a server at home. Its playlists
  can be made, renamed, sorted, filled and deleted here unless they are somebody else's, likes go both ways, and it hears what you play while the app remembers
  that at all. What it can't be told now waits on the device until it is back. WMA, APE and other kinds that the app can't play come as an MP3 with
  320 kbit/s, if the server can convert them: not all are set up to. Tried against
  Gonic 0.23; Jellyfin only against a stand-in written from its documentation.
- Playing on a speaker of the network that speaks DLNA, from the player's output button. It fetches what would be heard
  here, so mixes, equalizer and online songs all go there, and its volume is the slider's. It is a few seconds behind:
  so are pause and skip, and the lyrics run ahead of it. Windows asks once whether BitChord may
  be reached from the network, and needs a yes. An iPhone finds no speakers until Apple grants the app multicast.
- Bit-perfect USB, off at first: a DAC on USB gets a song's own samples, from FLAC, WAV and Apple Lossless, and is opened at each song's
  rate and depth. Nothing touches them, so the equalizer, mixes, speed and BitChord's volume are off meanwhile, and there is
  a short silence where the rate changes. The settings say what is happening, and why when a song goes the usual way. MP3, AAC, Vorbis and
  Opus, so all of YouTube Music, are not lossless: they go at their own rate, rounded once to 24 bits. Not tried with a real DAC yet,
  on any system:
  - Android 14 and later, on a phone whose maker built it in.
  - Linux, where the DAC must be free. `BITCHORD_DAC=hw:1,0` names one that isn't on USB. What ALSA gives out was compared, byte
    for byte, with what `ffmpeg` decodes.
  - Windows, with WASAPI's exclusive mode, so other apps are silent on that DAC meanwhile. Windows has a switch against that for
    each DAC, and then the settings say so. `BITCHORD_DAC` can be a part of another output's name. The player's C code was built
    with MinGW and run in Wine, against made-up devices, and through Wine's own sound driver, compared as above. That driver has
    no events in exclusive mode, so there the check made them. The app as a whole starts on Windows and its tests pass there, but nobody has used it there yet.
  - macOS, with hog mode: the DAC is BitChord's alone, at the song's rate, in whole numbers. Where it takes only floats from an app,
    those hold 24 bits exactly, and a song with more plays as usual. It gets its old format back after three seconds of pause, on
    quitting, and after a crash when BitChord starts again. This only ran against a stand-in for Apple's sound system, never on a Mac.
- The same on a Chromecast, or a group of them, without Google's library: about eight seconds behind, because it
  wants that much in hand. Pausing it, setting its volume or closing it from elsewhere is noticed here. It shows
  "BitChord" and not the song's name or cover, and the sound goes there uncompressed. Its certificate can't be checked,
  as each makes its own, so only addresses at home are called. Linux needs OpenSSL 3 or 1.1 for it, and Windows
  has what it takes. So far it has only met a stand-in for a Chromecast, not a real one: `checks/cast/run.sh`. Android's TLS part met it outside of a phone, and
  what the Mac and iPhone have of their own hasn't run at all.
- A proxy, HTTP or SOCKS5, with a login where it wants one. Everything goes through it or not at all, except Google's
  sign-in page on the phones, which is the system's browser, and speakers, file shares and a watch at home.
- A look for a newer version once a day, among this repository's releases with a tag like `blood-v0.2`. It opens the page.
- A backup of likes, playlists, history and settings in one file in the music folder.
- The same backup in your Google Drive: now, or by itself every day, week or month while the app is open, on the phones
  only on Wi-Fi unless you say otherwise. Each device keeps one there, as in the Kotlin app, over which it writes. You see
  them all, and can restore or delete one after a question. It wants a client ID that you make: see
  [Backups to Google Drive](#backups-to-google-drive). It has been tried against a stand-in for Google, not yet the real one.
- Replay, in the settings and in December also on Home: your minutes, songs, artists, albums, genres and days of a week, month,
  year or all time, as a page, as a story of cards that go on by themselves, and as one more story for the year. A card or the
  whole page can be shared as a picture; a desktop saves it under *Pictures*. It counts what this device played. An artist's
  picture is the cover of their song you played most. For genres it asks MusicBrainz, one artist a second, by name and with
  nothing else; a switch turns that off.
- What all your devices played, added up over your Google Drive: *Your listening* shows this device or all of them. Each
  device sends its own months only, after a backup or once a day while backups go by themselves, and reads the others'. A
  play is counted once, also after a restore, and a new device can go on as an old one. It too has met only a stand-in for
  Google. What holds between this app and the Kotlin one is under
  [All your devices together](#all-your-devices-together).
- Covers with depth, on phones: what stands in front on a cover moves a little against what is behind it when you tilt the phone. The app
  works out by itself what that is, on the device; patterns, letters and plain colours stay still. *Settings, Player, 3D covers* turns it
  off, and so does the system's own setting for less motion.
- A light theme, for everything but the player, which keeps the colours of the cover. A television stays dark.
- A parametric equalizer: up to 20 filters, each a bell, a shelf, a pass or a notch. A graph shows what they do together and what each does; drag a point for
  its frequency and gain and the grips beside it for its width, use the faders and bars, or set it by number. BitChord's presets are curves to begin with.
  The preamp makes room by itself, or is yours to set. Curves are kept by name, and *Import filters* reads the text of Equalizer APO, Room EQ Wizard and AutoEq,
  as *Export as a file* writes it. Filters for one side only, all-pass filters and graphic curves in such a file are left out, and it says how many.
- Or a pad instead, to pull the sound warmer or brighter; and with either the balance between left and right.
- What is heard now stands behind the curve, pitch by pitch, so one sees what a filter takes hold of. It is off for whoever wants
  less motion, and has nothing to show while sound goes out bit-perfect.
- In a wide window the graph and the faders are on the left and all there is to the chosen filter is on the right, so nothing has to be scrolled to.
- A target in the graph: the dashed line is what your headphones need. *Match it* makes your own filters do it, and can be undone.
- Sound tuned for your headphones: *Settings, Equalizer, Tune for my headphones* looks a model up in
  [AutoEq](https://github.com/jaakkopasanen/AutoEq)'s list of several thousand, and puts the correction measured for it under your own equalizer. The list and
  the ten filters of your model come from GitHub, once; after that it needs no network. AutoEq's results are MIT, copyright (c) 2018-2022 Jaakko Pasanen.
- Home the way you want it: the button beside its title hides rows and moves them up. A row that is new comes behind yours. Playlists, here or
  on YouTube Music, can be pinned to the top of the library, and playlists, albums and the songs on this device sorted by title, or turned
  round; this device's also by when they came. The first time, the app asks what to call you and offers to sign in, and both can be skipped.
- Home, Explore and search from YouTube Music. A song there plays in the app, while it is still
  arriving, and the songs beside it follow.
- Signing in to YouTube Music, for your liked songs, playlists, albums, artists, subscriptions and podcasts, and the
  Radio tab. The phones show Google's own page; on a desktop you paste your browser's cookie. The session is kept in
  a file only you can read and goes only to YouTube. Signing out deletes it.
- Telling YouTube Music what you played, while you are signed in, so its history and recommendations follow: that a song
  began, that it went on, and which seconds of it were heard, also around pauses and seeks. It goes for YouTube Music's songs and
  their downloads, not for broadcasts or your own files. A switch in the settings turns it off, and so does not remembering
  what you play. A play waits for the network while its song is on, but not until the app is opened again, and closing the
  app in the middle of a song loses up to half a minute of it. The requests are the Kotlin app's. They were only tried
  against a made-up YouTube, never with a real account.
- Public Spotify playlists: paste the link, and the songs are looked up on YouTube Music. The playlist is kept on this
  device, says what wasn't found, and asks for no Spotify account.
- Your own Spotify playlists, private ones and Liked Songs too: sign in on Spotify's page in the browser. Spotify asks two things of you: Premium,
  and a client ID, which you make for free at developer.spotify.com. *Library, Import a playlist, Your own Spotify playlists* leads through it. The app
  only reads there, and nothing plays from Spotify. Its [terms for developers](https://developer.spotify.com/terms) are between you and them. It was tested with a
  stand-in for Spotify, not with an account there.
- Playlists as files, without signing in anywhere: *Library, Import a playlist, Import a playlist file* reads CSV, as Exportify, Soundiiz, TuneMyMusic and Google Takeout write it, M3U, XSPF, JSPF, and
  the XML and text files of Apple Music and iTunes. A song that is in your library, or that the file links to on YouTube, is taken as it is, and the
  rest is looked up on YouTube Music. A playlist's menu writes CSV, M3U, XSPF, JSPF and XML: a phone hands the file to an app you choose, a desktop puts it into the
  music folder. Choosing a file on a phone or in a desktop's own dialog was built and compiled, but not tried on a real phone, Mac or Windows PC.
- Links from other apps. A YouTube Music link opens its song, album, artist, playlist or search here, a song from a file manager
  plays, and an invitation fills in the party's code and waits for you to press *Join*. On Android, use *Share* or *Open with*. A tap on a web link
  also comes here once you allow it, under *Open by default* in Android's settings for the app: only a site's owner can do that for you. On an iPhone it is
  songs and `bitchord://` invitations, since iOS gives web links only to apps that the site names. On a desktop, name the link or the song when you start
  the app. The other way around, a song's menu shares its link, and a party shows its invitation as a QR code; a desktop copies them.
- Listen Together, with everyone in the Kotlin app too: start a party or join one by its code, over the same server
  (`backend/`), or one of your own. A song, a pause, a skip or a seek happens for everybody, or only the host decides.
  A call silences only the phone that rings. Files on your device play for you alone. A party has no repeat and no
  Automix, its queue stays with you when you leave, and closing the app leaves the party.
- On a desktop, showing the song in Discord: a switch in the settings, off at first. It goes through Discord's own app on the
  same computer, so there is nothing to sign in to.
- The same on an Android phone, through the Discord app there, in builds that were given [Discord's Social SDK](#discord-on-android). It wasn't
  tried with the real SDK or the real app yet, only built and tested against stand-ins made from Discord's documentation.
- And on an iPhone, in builds that were given it. There Discord wants your account linked first: turning the switch on opens Discord's own page
  for that, once, and turning it off unlinks it. What the app gets may show what you play and see your friends list, which it doesn't
  read, and stays in the phone's keychain. Its logic is tested against a stand-in as well, and it wasn't built on a Mac yet.
- Neither uses your account's own token, as the Kotlin app does: Discord's terms forbid that, and it only works by passing for Discord's own
  web client.
- Android TV, with the same APK and a remote: the arrows go to the nearest control, OK presses it, and Back leads to the
  tabs, to Home and out. The arrow keys do the same on a desktop, where `BITCHORD_TV=1` shows the television's layout.
- On a desktop, the pages, the search and your playlists on the left, the player along the foot of the window, and the queue or the lyrics on the right.
  Songs stand in columns, and a click on Title, Artist or Album sorts your own by it. A right click on a song, an album or a playlist opens a menu at the
  pointer. Space plays and pauses; with Ctrl, or Command on a Mac: left and right for the song before and after, up and down
  for the volume, F for the search, 1 to 4 for the pages and a comma for the settings. A window narrower than 900 points is laid out as a phone is.
- Wear OS, with the Kotlin app's own watch app: the song, its cover and colours, play, skip, seek, like, shuffle, repeat, the
  queue with its covers, and the phone's volume on the crown. The app has to be open on the phone.
- Playing on the watch's own speaker or headphones, chosen on the watch or among the phone's outputs. The phone passes the
  songs on, those on the device and online ones, so it has to stay in reach, and the buttons on both work. The sound is
  plain there: no equalizer, mixing, speed or levelling. Live broadcasts and parties come back to the phone. The watch's own
  player decides which files it can play, and one it can't stops there. Asked from the watch while the phone app is out of
  sight and silent, Android may not let the phone go on, and then the song stays on the phone, paused.
- Picking the phone's output from the watch: its speaker, a cable, Bluetooth. The phone's own list has the same ones.
- Installing the watch app from the phone's settings, with no computer, and updating it there later: see
  [BitChord on a watch](#bitchord-on-a-watch). The phone talks to the watch as `adb` does, in code of its own, because Android
  keeps from apps what the usual library needs and the way around that is megabytes. It was tried against the real `adbd` and
  the real pairing of an Android 14 image, running on Linux, but the installer behind them was a stand-in, and so was the
  finding on the Wi-Fi. No real phone or watch has done it yet.
- BitChord for desktop, the Kotlin app's companion on Windows and Linux, on the same network. Pair it once by comparing six digits.
  Then the music goes to the computer from the outputs, or comes from there, and whichever doesn't play is the remote of the other:
  the queue, seeking, volume, repeat, shuffle, hearts. Its addons can be added here. It is off until you turn on *Visible to your
  computer* in the settings, because the app then listens on your network, on port 47231. Everything after the pairing is encrypted.
  The handshake was held against the Kotlin app's own test numbers, and the rest was tried with a stand-in computer written in Python.
  It hasn't met the real desktop app yet.
- Apple Watch, with an app of its own in `watchos/` that looks and works like the one for Wear OS: the song, its cover and
  colours, play, skip, seek, like, shuffle, repeat and the queue with its covers. It is a remote: nothing plays on the watch.
  The crown turns BitChord's own volume, the slider in the phone's player, or that of the speaker the music is on, because
  iOS lets no app set the phone's. The app has to have been opened on the phone, and to be still there: iOS wakes it for
  the watch when it is out of sight, but may not let it start to play then, and the watch goes on showing it paused. Not even
  compiled for a watch yet: see [Tests of the Apple Watch app](#tests-of-the-apple-watch-app).
- Radio: the queue goes on with songs like the last one.
- Whole playlists and albums as downloads, from their menu. Two switches, both off at first, keep that up: every song you like is downloaded,
  and downloaded playlists get the songs added to them since, more than 50 at a time only when you say so. Nothing is removed by itself.
  Without a network a downloaded playlist opens with what is here.
- Downloads, with the cover and the lyrics, into `YouTube Music` in your music folder. They play offline. A switch, on at first, has them
  wait for Wi-Fi on the phones. They also wait while there is no network, and go on with the part they were at. What is still to
  come is written down: a closed app goes on with it when it is opened again, at the start of the song it was at. When a song can't
  be written, on a full disk say, the ones after it are called off, and the app says why.
- Going on with downloads while the app is out of sight and silent:
  - On Android, with a quiet notification of the song, how far it is, how many come after it, and a button that cancels them all. It is there
    only as long as they are, and music may start and stop meanwhile. Android 13 and later ask whether BitChord may notify; after a no it
    downloads all the same, and is listed only among the system's active apps. Swiping the app away closes it, and
    the downloads wait until it is opened again. Android 15 stops them after six hours a day out of sight, and BitChord itself does when
    nothing has moved for ten minutes, for want of Wi-Fi say: then a notification says that they are paused, and that too lasts until
    the app is opened. A backup to Google Drive that has begun is brought to its end
    in the same way. This ran in tests of the Java and of the app's own part, and not yet on a phone.
  - On an iPhone, for as long as iOS allows, about half a minute, or as long as music plays. After that they wait until the app is opened again.
    This part passed only a syntax check.
- Lyrics for online songs, from six places: [lrc.red](https://lrc.red), BetterLyrics, LyricsPlus and Unison, which know many songs word by
  word, then [LRCLIB](https://lrclib.net) and KuGou. Each one asked gets the song's title, artist and length. In the settings you choose which are asked and in
  which order, and whether to look on past whole lines for lyrics that go word by word. The playing song's menu asks one of them for this song
  only, and shifts all lyrics by up to five seconds, earlier or later.
- Live broadcasts, also in MP4 pieces and encrypted with AES-128.
- Playlists of up to 5000 songs, which load as you scroll and as they play.
- A song YouTube Music refuses is asked for once more as you, when you are signed in.
- Playing on when the app is out of sight, with the controls on the lock screen and, on Android, a notification.
- Choosing the audio output, from the player.
- Looks like the Kotlin app: its typefaces, icons, colours and sizes, the floating tab bar and mini player, and
  the full-screen player with colours taken from the cover. The cover comes from the song's MP3 or FLAC tag, or
  from `cover.jpg` or the like beside it. A song without one gets a coloured tile.
- Yours to dress, in the settings: the player on the cover's colours, on a blur of it or on lights that drift; heavier type; and a player without the
  volume, the line of lyrics, the handle, where the song comes from, or the phone's clock. The home screen has 23 icons to choose from on Android and 9 on
  iPhones and iPads, by their names. Nobody has seen the ones for iPhones on a phone yet.
- Moving covers: a short silent film in place of the cover in the open player, for the songs and downloads from YouTube
  Music that have one in the list the Kotlin app's community keeps, under 200 so far. The whole list is read, on the device, so
  nobody hears of songs that aren't in it. The host of a film sees that somebody plays its song when the film is first
  fetched. A film is fetched once, up to 8 MB, and the last 150 MB of them stay. It stands still
  while the music does, and stops when the player is closed. An album's page has its cover at the top, and there the film of a
  song on that album plays, with or without music, until the cover is scrolled away or something else opens. Only one runs at a
  time. The player's colours follow the film ten times a second, as in the Kotlin app. A switch turns it off, and another allows it on mobile data.
  A desktop shows them on Windows, and on Linux or a Mac with the `ffmpeg` program installed, and goes on while its window is
  minimized; the few that are MPEG-TS stand still on an iPhone. Decoding on an Android phone and on an iPhone is written
  and compiles, or passes a syntax check, but has not been seen running there yet.
- Music videos: when a song from YouTube Music is a video, its pictures play in place of the cover and keep the song's time, also after a
  seek or at another speed. A touch shows them on the whole screen. *Play the music video* in the playing song's menu looks for the video
  of a song that is only sound. Switches turn them off, allow them on mobile data, or have them fill the cover's place. The pictures have
  up to 480 lines and there is no choice of quality. Windows decodes them by itself, unless it is an "N" edition without Microsoft's Media
  Feature Pack. A Mac and Linux need `ffmpeg`. They were watched on Linux with a video of our
  own; with YouTube's, and on a phone, nobody has yet.
- *Song details* in a song's menu: album, day of release, plays on YouTube and who made it. *What you hear* shows what the sound goes through: the file's
  format, rate and bitrate, what the app changes, the output, and the first thing that keeps it from being bit-perfect. A switch puts the
  format on the player.
- The phone vibrates on controls, with a rhythm of its own for each kind. A switch turns that off, and so does the system's own. Not yet felt on a phone.
- On Android, the player over the lock screen, once you switch it on and let BitChord draw over other apps: a clock, the cover, a bar to seek
  with, the buttons, a flashlight and a way into the app. It stands over the phone's own lock screen and doesn't replace it: swipe up or press Back to
  get there. It ran in tests of the Java only.
- The shelves of YouTube Music's pages move under a finger, with a trackpad, and with shift and the wheel, besides their buttons. One
  that is flung slows down as on Android and stops with a card in front. How it feels on a touch screen has not been tried: it
  was driven with a mouse on Linux and by tests. On Linux a trackpad moves the page only up and down, for Blood passes on
  nothing else there. On a television there are only the remote and its arrows.
- The bars at the bottom are blocks of keys, as in the player, where the Kotlin app has frosted glass. What the look is made of is in `app/parts.blood` and `app/deck.blood`.

## What it does not do yet

- Handing a link to a desktop app that is open already: it starts a second one.
- A page that runs from right to left: Hebrew and Persian are read that way, but the buttons stay where they are. On Linux, Blood also sets a whole line in one
  direction, which would garble Hebrew with numbers, Latin words or a second line. The app says those in English there; names of songs aren't spared. Notifications, widgets, the tile and the watch are in English.
- In a car, playing before you opened the app on the phone: the car says so. Nor starting a party there and showing its code. It was built against
  what Google documents and tested without a car: nobody has seen it in one yet.
- In Replay's story: playing a piece of each song, and the taps that the Kotlin app lets you feel. In its shared pictures, Arabic, Hebrew
  and Indian scripts aren't joined up and ordered as they should be. Saving one to the photos needs Android 10; sharing doesn't.
- Looking for new songs in downloaded playlists while the app is closed: it looks when it opens, and every six hours while it plays. The Kotlin app
  has Android wake it twice a day.
- Of the settings for looks: blurring glass, less motion, a cover that doesn't reach the edges, and a picture of each app icon to choose by.
- In the library: a grid in place of rows, a playlist's own menu without opening it, and the song number of a file on the device to sort an album by.
- A song's likes and comments, which the Kotlin app reads off YouTube's web page by passing for a browser.
- On the lock screen player: lyrics, moving and tall covers, and swiping to the next song. Xiaomi's phones have two more switches of their own
  for windows over the lock screen, which the app doesn't look at or lead you to.
- Lyrics from BiniLyrics and QQ Music, which mostly repeat the others, from YouTube's captions and its *Lyrics* tab, which it gives with times only to its own phone app,
  and from Genius, which has no times. The words of a second voice, where a source marks them, are left out.
- On shared lyrics: the glow and the small lift that the Kotlin app gives the word being sung, and a moving cover behind them. Of Arabic, Hebrew
  and Indian scripts what is said above of Replay's pictures.
- DSD goes to a DAC as ordinary sound at 176.4 kHz or below, and never as DSD.
- Songs that need YouTube's proof that a browser asked. YouTube also turns some networks away as bots, and then
  nothing online plays.
- Live broadcasts with DRM: Widevine and FairPlay open only for licensed players.
- Downloading on an iPhone for longer than the half minute or so that iOS gives an app out of sight. iOS would go on by itself only with whole
  files that its own downloader fetches. A song comes here in parts, over Blood's own connection, from an address that is soon too old.
- Automix's models on Macs with an Intel processor and on Windows for ARM: the build has no ONNX Runtime for those.
- Being the computer that calls: BitChord for desktop finds this app, on a phone or a Linux desktop, but this app doesn't look for a phone
  to pair with, and on Windows it can't be found either. On Linux it isn't announced: the desktop app finds it by asking for the port.
- Installing the watch app on a watch that isn't found on the Wi-Fi: there is no field to type its address in. Nor over Bluetooth.
- Counting the plays of the Kotlin app and of this one together, unless both sign in through one Google project. Nor do the
  two read each other's backups.
- Bit-perfect sound on phones that have to have their USB port taken over for it.
- Bit-perfect sound on iPhones and iPads. Apple gives no app a DAC of its own. An app can ask for a sample rate, and Apple calls that
  [a hint](https://developer.apple.com/library/archive/qa/qa1631/_index.html); it can read the rate that came of it, but not the
  depth, nor whether the system mixed something in or turned the volume down. So nothing could be promised, and the setting isn't there.
- Moving covers from Apple Music, Spotify and Tidal. The Kotlin app gets those with a token taken from their web players.
  Apple's own API doesn't list them, also for developers with a key.
- Songs from JioSaavn and Tidal. JioSaavn has only a private API whose links must be decrypted first. Tidal has one for other apps, but it plays
  30 seconds of a song, only in Tidal's own player, and [its rules](https://developer.tidal.com/documentation/guidelines/guidelines-developer-guidelines-2_0)
  forbid mixing its songs with another service's.
- Playing on an Apple Watch itself, or choosing from it where the phone's sound goes, which iOS leaves to its own list.
- Android TV on the many televisions and sticks that run 32-bit Android or have no Vulkan 1.1. Blood 0.0.26 compiles for
  Android only as 64-bit ARM (`docs/targets.md`), its Android host needs 64-bit addresses (`native_activity.c`), and Vulkan is
  the one way it draws there (`vulkan_android.c`). Android refuses to install the app on a 32-bit system. On a 64-bit one
  without Vulkan it says that it can't run there. The Kotlin app is for those.

## Backups to Google Drive

Google wants every program to have a client ID. The Kotlin app's belongs to it, so you make one of your own, once, for free,
in a browser where you are signed in to Google. The app has a button for each of these pages.

1. Open [Personal mode](https://console.cloud.google.com/auth/overview/personal), take any application type, agree and
   continue. The ID it shows is of the wrong type: leave it. This made a project, `personal-mode-app`. Choose that one at the
   top of the next two pages.
2. Open the [Google Drive API](https://console.cloud.google.com/apis/library/drive.googleapis.com) and choose *Enable*.
3. Open [Clients](https://console.cloud.google.com/auth/clients), choose *Create client* and the type *TVs and Limited Input
   devices*. Copy its client ID and its secret, and keep them: Google doesn't show the secret again.
4. In the app's settings, under *Google Drive*, type both. It shows a code. Open the page, type the code there and say yes.

On your other devices do only step 4, with the same ID and secret. Every project has a folder of its own, so with
another one you wouldn't see these backups. A project in personal mode is for the Google account that made it. In an older kind of
project, one whose status is *Testing*, Google ends the sign-in after a week.

The app asks for one thing only, `drive.appdata`: a hidden folder that nothing else sees, not your other files. The ID, the secret
and Google's keys are in a file of their own beside the settings, readable to nobody else, and in no backup. *Disconnect*
deletes them and has Google end the sign-in, which may end it on your other devices too. The app leaves the backups there; to
delete them, choose them in the app, or disconnect it in Drive's settings under *Manage apps*, which deletes them all.
A backup may have 5 MB. When a copy of the app has gone on with a device's backup, that one is left as it is, and
the device gets another.

### All your devices together

Beside the backups, each device keeps a file for every month in the same folder: its songs, artists, hours and days, and a list
of its months, which it writes last. Under *Your devices* in the settings you see them all. *Remove* deletes a device's
files after a question; one that is still in use sends them again. *Go on as this device* is for one that was reset or
replaced: this device takes over its name and its months, and if the old one still plays, that one becomes a device of its
own and sends only what it played since.

The files have the Kotlin app's names and contents, so both can read them, but normally neither gets to see the other's. Google
gives each project a hidden folder of its own, and the Kotlin app signs in with BitChord's project, this one with yours. They
would meet only if both used one project, for instance in a Kotlin app you built yourself with a client from yours. Google's
pages don't promise even that in so many words, and it wasn't tried. If you do: don't let the Kotlin app *restore as* one of this
app's devices when you want to keep its settings. It takes over the other device's, and there are none in these files.

What it can't do:

- Plays that came from another device's backup before this version was installed count as this device's own.
- Plays that you restore from a backup show on that device only. They are the other device's, and that one has to send them.
- A device sends its last 36 months, 600 songs and 400 artists each. It reads up to 32 other devices with 60 months each,
  and leaves out a file that is damaged or over 1 MB.
- Both apps count a play once half of the song or four minutes were heard. The minutes of one that was left earlier count
  in the Kotlin app only. This app sends no albums.
- When a file on two devices has the same title and artist it counts as one song.

## BitChord on a watch

The first time, from an Android phone, when its APK has the watch app in it (see [Build](#build)):

1. Connect the watch to the same Wi-Fi as the phone. Many guest networks keep devices apart, and then it can't work.
2. Turn on Developer options on the watch. Galaxy Watch: *Settings*, *About watch*, *Software information*, tap *Software version*
   five times. Pixel Watch: *Settings*, *System*, *About*, tap *Build number* seven times.
3. In Developer options turn on *ADB debugging* and *Wireless debugging*.
4. On the phone, open the settings and choose *Install on your watch*, under *BitChord for Wear OS*.
5. On the watch, tap *Pair new device* and type its six digits on the phone. The phone shows the address of the watch it
   found, which is also under the code; if several watches show a code, choose yours by it.

The phone pairs, installs and opens the app there. Leave BitChord open until it says so. Then turn Wireless debugging off again.

It only starts when you ask, only goes to a watch that took your code, and only sends the watch app this APK was built with,
after checking its SHA-256. The key the watch knows the phone by is made on the phone, stays in the app's private folder, and is
in no backup. To take it back, forget the device under Wireless debugging on the watch.

## Build

Install Blood 0.0.26, the version `workspace.blood` names, and run these in this folder.

```sh
blood check && blood test
blood lint   # exits 1 on its warnings, and there are a few
checks/cast/run.sh    # finds and plays on a Chromecast and a DLNA speaker that aren't there; needs Python, openssl and a home network
audio/checks/run.sh   # the ways to a DAC on a Mac and on Windows, against stand-ins; the second needs MinGW and Wine
```

**Desktop.** The window opens on `~/Music`, or on the folder you name.

```sh
desktop/build.sh
target/desktop/bitchord ~/some/folder
```

Blood's own TLS is new: it calls itself unaudited, speaks only TLS 1.3. `BITCHORD_RELAY` names
an HTTP address to put in front of every request instead, for testing: `http://127.0.0.1:8099`.

On GitHub, the *Blood desktop* workflow builds it for Windows and for Macs with an Apple chip, starts it there once without a window, runs the
tests and casts to speakers that aren't there. The apps are at the end of each run's page. A fork has to turn its workflows on once, under *Actions*.

`desktop/pack.sh target/desktop target/ship` makes it into `BitChord.app` on a Mac, and on Windows into a folder that also has Microsoft's
runtime. Neither is signed, so both systems warn the first time.

On Windows the app writes how it opened, and what went wrong, to `%LOCALAPPDATA%\BitChord\log.txt` (`log-before.txt` is the time before). If it
can't open its window with the graphics card it tries without, and so it does the next five times after it broke down within its first
seconds. When nothing helps it says so instead of just not being there. `desktop/opens.ps1` tries this on GitHub.

Keep the `fonts` folder beside the program, or in `Contents/Resources` of the Mac app. Without it, text is in the system's typeface.

Automix's models go into `models` beside it, and ONNX Runtime, which the build fetches from its makers and checks, next to the program.
The app does without them if they aren't there; `BITCHORD_NO_ONNXRUNTIME=1` builds it so. `BITCHORD_ONNXRUNTIME` and
`BITCHORD_MODELS` name another library and folder when it runs. `blood test` tries the real models only with both set.

Linux also needs [wgpu-native](https://github.com/gfx-rs/wgpu-native) where the C compiler finds it.

**Android** 9 or newer, 64-bit ARM, with Vulkan 1.1. Set `ANDROID_NDK_HOME` and `ANDROID_HOME`, and have a JDK, 17 or newer:

```sh
android/build.sh
adb install target/android/bitchord.apk
adb push song.mp3 /sdcard/Android/data/com.music.bitchord.blood/files/Music/   # after opening it once
```

It installs next to the Kotlin app. The first build fetches the libraries in `android/libraries.txt` from Google, and checks them.

### Discord on Android

Discord doesn't let anyone else pass its SDK on, so it isn't in this repository. Without it the switch isn't there.

1. Open [Discord's developer portal](https://discord.com/developers/applications), and choose an application of yours or make one. It is only
   for the download: the song is shown under BitChord's own entry.
2. Under *Discord Social SDK*, *Getting Started*, fill in the form. Then download the C++ one under *Downloads*, 1.10 or newer, and unpack it.
3. Build with it, and with its terms in mind if you give the APK to others:

```sh
DISCORD_SOCIAL_SDK=~/Downloads/discord_social_sdk android/build.sh
```

The switch is in the settings. The Discord app has to be on the phone and signed in.

### Wear OS

The watch app needs platform 36 as well, and has to be built after the phone's, because they share a key:

```sh
android/wear.sh
adb -s <watch> install target/android/bitchord-watch.apk
adb -s <phone> install -r target/android/bitchord.apk
```

The second one now has the watch app in it. Installed on the phone, it puts it on a watch in the settings, under "BitChord for
Wear OS", so the middle line isn't needed. It offers a newer build there as well, and the watch asks before it installs that.

**iOS** 17.4 or newer, on a Mac with Xcode and a checkout of Blood at the same version:

```sh
BLOOD_SRC=~/src/blood ios/build.sh sim
xcrun simctl install booted target/ios-sim-arm64/BitChord.app
```

`ONNXRUNTIME_XCFRAMEWORK`, set to the unpacked `onnxruntime.xcframework` of the NuGet package Microsoft.ML.OnnxRuntime 1.28.0, puts Automix's
models in, about 32 MB and the runtime. `ios/build.sh device` builds for a phone; the script says how to sign it. Copy songs into BitChord's folder
in the Files app.

**With Discord**, which needs its Social SDK, as [on Android](#discord-on-android), and an application of yours that people link their account to.
Discord shows that application's name, so call it BitChord or what you like.

1. In [Discord's developer portal](https://discord.com/developers/applications) make an application, and fill in the form under *Discord Social
   SDK*, *Getting Started*. Download the C++ SDK under *Downloads*, and unpack it.
2. Under *OAuth2*, add the redirect `discord-<its application ID>:/authorize/callback`, and turn *Public Client* on: there is no server here
   to keep a secret on.
3. Build with both:

```sh
DISCORD_SOCIAL_SDK=~/Downloads/discord_social_sdk DISCORD_APP_ID=<its application ID> BLOOD_SRC=~/src/blood ios/build.sh device
```

**With the Apple Watch app**, for watchOS 10 or newer, add `watch`. It needs watchOS in Xcode, under *Settings*, *Components*.

```sh
BLOOD_SRC=~/src/blood ios/build.sh sim watch
xcrun simctl list pairs                  # a phone and a watch that belong together; boot both
xcrun simctl install <phone> target/ios-sim-arm64/BitChord.app
xcrun simctl install <watch> target/ios-sim-arm64/BitChord.app/Watch/BitChordWatch.app
```

On real devices both apps have to be signed, each with a profile of its own that lists the device it is for. A bundle ID belongs
to one developer, so choose your own:

1. Have Xcode make the profiles. Create a throwaway project, *iOS*, *App*, and add a target to it, *watchOS*, *App*, for that
   existing app. Give the first the bundle ID `<yours>` and the second `<yours>.watchkitapp`, choose your team for both under *Signing &
   Capabilities*, and run it once on the phone and the watch. With a paid account you can make both on developer.apple.com instead.
2. Find them, in `~/Library/Developer/Xcode/UserData/Provisioning Profiles`. `security cms -D -i <file>` shows which is which.
   `security find-identity -v -p codesigning` shows the name of your certificate.
3. Delete the throwaway apps from the devices, build, and install the phone app. The watch app is in it.

```sh
BUNDLE_ID=<yours> CODESIGN_IDENTITY="Apple Development: ..." \
PROVISIONING_PROFILE=phone.mobileprovision WATCH_PROVISIONING_PROFILE=watch.mobileprovision \
BLOOD_SRC=~/src/blood ios/build.sh device watch
xcrun devicectl list devices
xcrun devicectl device install app --device <phone> target/ios-arm64/BitChord.app
```

The watch gets it by itself, or from the *Watch* app on the phone, at the bottom of *My Watch*. Both apps take their version from `ios/Info.plist`.
What this builds is for your own devices: the App Store wants more.

### Tests of the Apple Watch app

`watchos/tests/run.sh` runs on Linux and on a Mac, with Swift 5.9 or newer. On Linux it needs clang and GNUstep too
(`gobjc`, `libgnustep-base-dev`). It makes messages with the iPhone's own code (`ios/wire.m`), of what the app says of itself,
reads them with the watch's (`watchos/model/`), and the other way round. The screens (`watchos/ui/`) and the iPhone's side of the line
(`ios/apple_watch.m`) have only been checked against stand-ins for Apple's libraries that were written for it. Neither has been compiled with
Xcode or run, on a simulator or a watch, and nor has the part of `ios/build.sh` that builds them.

## Copied code

`android/android/`, `android/mac/` and the `android/ui_*.h` files are unchanged copies from Blood 0.0.26's
`pkg/ui` (MIT), but for lines marked BitChord in `image_store.h` and `vulkan_android.c` that let one picture change often. They are here because its build only reads C files inside the package. Copy them again when Blood is
updated. `ios/host.m` adds what Blood's iOS host leaves out; look at it again then too. `audio/vendor/miniaudio.h` is miniaudio 0.11.22 (public domain or MIT-0). `audio/vendor/stb_vorbis.c`
is stb_vorbis 1.22 (public domain or MIT), with a few lines, marked BitChord, that keep damaged files from crashing it.
`ink/vendor/stb_truetype.h` is stb_truetype 1.28 (public domain or MIT). `ink/codes.h` has the code tables of H.264 as rusty_h264-common 1.0.0
writes them (BSD 2-Clause), and those of AAC turned round from FAAD2's.
`audio/vendor/faad`
is FAAD2 2.11.1 without its DRM and SSR parts (GPL 2 or later). Code from FAAD2 is copyright (c) Nero AG, www.nero.com.
`audio/vendor/ac3` is the Dolby Digital decoder of FFmpeg 6.1.1 without the rest of FFmpeg (LGPL 2.1 or later); what it needed of that is
written anew in `around.h`.
`audio/vendor/dst` is a decoder for packed DSD, FFmpeg's by Peter Ross, as DSD-Nexus has it (LGPL 2.1 or later).
`audio/study.h`, `audio/hear.h` and `core/heard.blood` are Orchard's song analysis, in C and in Blood, and stay under the AGPL 3 or later.
The apps come with [ONNX Runtime](https://github.com/microsoft/onnxruntime) 1.28.0 (MIT, Microsoft), for Android a smaller cut of it, and
with the Kotlin app's two models, all in `assets/`. `../native/onnxruntime` says how that cut is made.
