# Switch Hero 0.4

A five-fret rhythm game for Nintendo Switch homebrew, written in C++17 and SDL2.
It plays Clone Hero-style song folders, downloads charts from
[Chorus Encore](https://www.enchor.us/) in-game, works with Joy-Cons, a Pro
Controller or a Wii guitar, and seats up to four players in split screen. It
speaks English, Brazilian Portuguese and Spanish. It is an independent implementation, not a port of
Clone Hero's proprietary source.

![The stage behind the highway](docs/stage.jpg)

| Star power at the stadium | The garage |
|---|---|
| ![Star power](docs/stage-power.jpg) | ![The garage](docs/venue-garage.jpg) |
| **New career** | **The road** |
| ![New career](docs/career-new.jpg) | ![Career](docs/career.jpg) |
| **The shop** | **A rival duel** |
| ![Shop](docs/shop.jpg) | ![Duel](docs/duel.jpg) |
| **Duel won** | **Band career: the Inferno** |
| ![Duel won](docs/duel-won.jpg) | ![The Inferno](docs/band-career.jpg) |
| **Lived, the final boss** | **Lived beaten** |
| ![Lived](docs/lived.jpg) | ![Lived beaten](docs/lived-beaten.jpg) |
| **Out: a bandmate's star power saves you** | **Band result: everyone's average** |
| ![Out](docs/band-out.jpg) | ![Band result](docs/band-result.jpg) |
| **Battle menu** | **Player vs player** |
| ![Battle](docs/battle.jpg) | ![Battle attack](docs/battle-attack.jpg) |
| **Harder careers go further** | **Capitã Maré, the harbour boss** |
| ![Expert career](docs/career-expert.jpg) | ![Capitã Maré](docs/boss-captain.jpg) |
| **Grizzlo, the glacier boss** | **Zorg Nebula, the orbital boss** |
| ![Grizzlo](docs/boss-grizzlo.jpg) | ![Zorg Nebula](docs/boss-zorg.jpg) |

## Stage, career, band career and battles

The 3D stage, the career, rival duels, the band career and battles come from
[RBonaldi's fork](https://github.com/RBonaldi/switch-hero), merged in 0.4
with its history kept. Every character, venue and rival is original to this game; none of them
is, or is meant to suggest, a real musician or another game's cast.

**The stage.** A low-poly 3D scene generated every frame: an original band
(Nina on vocals, Caio on guitar, Luna on bass and Bento on drums), truss lights,
an LED wall and a crowd. It plays along with you: everyone moves to the beat and
harder as the multiplier climbs, the guitarist strums on your hits and follows the
frets you hold, flinches on a miss, and star power turns the lights blue, raises
the guitar and sends sparks up. The room goes red when the crowd turns on you.
The camera cuts between shots every eight bars, mostly from above the crowd.
Customize > Stage turns it off for the plain wall.

**Career.** From a garage to a stadium in eight venues, with setlists built from
your own library, easiest charts first: four songs and an encore each. Clear three
songs to unlock the encore; play the encore to unlock the next venue. Each venue
dresses the stage its own way (brick and bare bulbs, a sunset sky, side screens),
and the crowd grows with it. New stars earn cash for a shop of guitar finishes,
jackets and fire columns, previewed live on stage. Career stars come from the
same records as Quickplay, so nothing you have already played is lost.

**How the setlists are dealt.** Songs are weighed by the guitar chart they will
be played on at the career's difficulty (notes per second, the densest run and
how many chords), not by the charter's rating, and the places are spread from the
lightest chart to the heaviest, each venue closing on its heaviest. Reading
every chart takes long on a big library, so a library of more than 220 songs has
only 165 charts read: the songs are ordered by the guitar difficulty in their
`song.ini` (`diff_guitar`), songs marked as having no guitar part (`-1`) are left
out unread, and three songs for each place of the longest career are taken evenly
along that order (the same ones at every difficulty); the venues are then dealt
from those by their real weights. Smaller libraries, and libraries where most
songs have no `diff_guitar`, have every chart read. What was read is kept in
`weights.cache` beside the song-list cache (`sd:/switch/switch-hero/`), so a later
career, at any difficulty, only reads charts that are new or changed (another
size or modification time, or files added to or removed from the folder). The
loading notice counts the charts as they are read. Deleting the file is safe: the
charts are read again.

**Rival duels.** After the encore of the club, the festival and the stadium, a
rival waits: Dona Rubi (a blues queen with a resonator), Viktor Kade (a shredder
with a double-neck) and MK-77 (a robot). It is one on one: the band clears the
stage. Star phrases arm attacks instead of star power, and both sides throw them:
lefty flip, overdrive, blackout and a broken string you mash to mend. Run the
rival's meter dry, or finish the song ahead, to win a prize and the next venue.
The winner celebrates on stage; the loser hangs their head.

**Harder careers go further.** Each step of difficulty adds one more venue past
the stadium, with a boss of its own: Medium adds the Harbour Barge and
Capitã Maré (a pirate captain with a tricorn and an anchor guitar), Hard adds the
Glacier Festival and Grizzlo (a yeti with a flying V of ice), and Expert adds
the Orbital Arena and Zorg Nebula (a three-eyed alien with a flying-saucer
guitar), then the Inferno, where Lived is the final boss of an Expert career
too. Each boss is a little sharper than the last. Careers saved before this
are dealt again on Medium and up, keeping the band, cash, shop and rivals beaten.

**Band career (2 to 4 players).** The same road, played by a band on one docked
console: each player picks a part (guitar, bass, rhythm, keys) and difficulty in
the lobby. The band shares one meter, the average of everyone's. A player whose
own meter runs dry drops out and their board goes dark until a bandmate deploys
star power; the band is booed off when its average runs dry. The band earns the
average of everyone's stars, rounded down, so nobody gets carried. The club,
festival and stadium rivals face the whole band (everyone throws attacks; the
rival hits one board at a time), and after the stadium comes a ninth venue, the
Inferno, home of the final boss: **Lived**, a cartoon eighties album-cover devil
whose name is the word spelled backwards. He plays *Shout at the Devil* when
your library has it (the Neversoft chart on Chorus Encore covers all four
difficulties plus bass and drums), and otherwise the heaviest chart you have.
The band career is saved apart from the solo one, in `band.cfg`.

**Battle menu.** Rematch any rival a career has reached, alone or as a band
(Lived is band-only), or play player vs player on any song: star phrases arm
attacks, star power throws one at the leader, an empty meter knocks you out,
and the last one standing wins. Battles pay nothing and unlock nothing.

**Status of these additions:** built and played on the desktop build, with
automated tests for the career, duel and band rules (`tests/career_tests.cpp`,
`tests/duel_tests.cpp`, `tests/multiplayer_tests.cpp`), and cross-compiled for the Switch. Frame pacing of the
3D stage on a console still needs checking with the timing overlay.

What changed in this release is in [CHANGELOG.md](CHANGELOG.md).

**Status:** the desktop build and all automated tests pass, and the Switch build
cross-compiles with devkitPro into `build-switch/switch-hero.nro`. Split-screen
multiplayer was played start to finish on a docked console with two and four
players. New in 0.3 and still untested on a console: rumble, the draw batching
and split-screen frame pacing (turn on the timing overlay to check), start-up
from the song-list cache, and practice loops on MP3 songs. Don't treat the
desktop tests as a Switch performance benchmark.

## Install on a Switch

The ready-to-copy build is in [`release/`](release/). Copy `release/switch-hero`
into the `switch` folder at the root of the SD card. The zip on the GitHub
release is laid out from the SD card root, so its `switch` folder goes straight
onto the card:

```text
sd:/switch/switch-hero/
  switch-hero.nro
  songs/First-Light/     (demo song)
```

Launch it from the Homebrew Menu. Hold R while starting any game to open the
Homebrew Menu with full memory. That's recommended for big songs and needed if
the download keyboard won't open. Settings are saved to
`sd:/switch/switch-hero/settings.cfg` and high scores to
`sd:/switch/switch-hero/scores.cfg`. [`release/INSTALL.txt`](release/INSTALL.txt)
has the same steps for the SD card.

Coming from the prototype when it was called Fretboard? Move your songs and
`settings.cfg` from `sd:/switch/fretboard/` to `sd:/switch/switch-hero/`, then
delete the old folder so the Homebrew Menu only lists Switch Hero.

## Features

- **Smooth, steady scrolling.** The song clock runs on the real-time timer and
  slowly leans towards the audio's average position, changing speed by at most
  1% (the approach YARG uses). Notes don't wobble with the audio backend's
  buffer steps. Each note sits exactly where the highway's perspective puts it,
  and notes fade in from the far end of the board.
- **Hit windows and timing grades.** How far off a note can be and still
  count depends on the difficulty: on the Normal setting, +-85 ms on Expert,
  92 on Hard, 100 on Medium and 110 on Easy. Options -> Gameplay -> Hit window
  makes that Strict (about the old fixed 70 ms on Expert) or Lenient. Inside the
  window, **perfect** is the closest ~36% of it, **great** the closest ~64%,
  and the rest is **good**, worth 1.35x, 1.15x and 1x. Presses are judged at
  their input timestamps (SDL events on desktop, the input thread on Switch)
  rather than at the frame that reads them.
- **Timing tips.** If a song's hits were consistently early or late (the
  median of at least 12 hits is 6 ms or more off), the results screen says so
  and offers **Fix timing**, which moves the audio offset by that amount.
- **Offset calibration.** Tap along to set the audio and visual offsets (see
  [Calibration](#calibration)).
- **In-game chart downloads** from Chorus Encore (see
  [Downloading charts](#downloading-charts)), and an **FTP mode** for copying
  songs from a computer (see [Copying songs over FTP](#copying-songs-over-ftp)).
- **Cut-jewel gems and classic fire.** Gems are rendered in 3D ahead of time
  and ship in `assets/gems.bin`. A ray marcher lights each sprite pixel of a
  cut jewel in a gunmetal bezel: eight crown facets rise to a flat table, and
  each facet catches the room and the stage light up the highway differently.
  The result is saved as textures, so a gem costs one sprite per frame. Gems
  flatten slightly toward the far end of the board, as the view angle there is
  shallower. Hammer-ons light the table up white, which stays readable at play
  size, and star notes are cut stars. Hits throw orange fire, a shockwave, and spark streaks. Perfect hits burn
  bigger with a star glint, and star power burns blue-white. The strike line
  pulses with the beat. It's all baked into textures at startup, so it costs
  little per frame.
- **High scores.** Your best score, stars and full combos are saved for each
  song, part and difficulty. They show on the song list and difficulty screen,
  and the results screen calls out a new best.
- **Smooth browsing.** Charts and covers load on a background thread once the
  cursor rests, and previews open their audio off the main thread too, so
  scrolling a big library never hitches. The song list sorts by title, artist
  or best stars (ZR), and left/right jump between letters, or between star
  counts when sorted by stars.
- **Song previews.** Rest on a song and it fades in from its
  `preview_start_time` (or 30% of the way in), then loops.
- **Rock meter, star power and no-fail mode.** A miss drains the meter three
  times as fast as a hit refills it. Star power pulls it back twice as hard.
- **Three controller modes:** press-to-hit for Joy-Cons and Pro Controllers,
  strum, and Wii guitar over Bluetooth.
- **Its own look.** A 2000s bedroom full of burned CD-Rs, duct tape and grip
  tape, with every texture generated in code (see [Look](#look)).
- **Split-screen multiplayer**, two to four players, docked only, each with
  their own highway and note colours (see [Multiplayer](#multiplayer)).
- **Vocals and harmonies.** Sing a song's PART VOCALS, or one of its three
  harmony parts, into a microphone, scored on pitch phrase by phrase, alone
  or as the band's singer (see [Vocals](#vocals)).
- **Practice mode.** Loop any run of sections with a count-in and see each
  loop's accuracy (see [Practice](#practice)).
- **Solos and section breakdown.** Solos get a live counter and a
  "SOLO 94%" call-out with a bonus, and the results screen breaks a run down by
  section (see [Solos and sections](#solos-and-sections)).
- **Customization.** 13 highways and 24 note colour palettes (see
  [Customization](#customization)).
- **Whammy, rumble and hit ratings.** Whammy fills star power on star
  sustains; controllers buzz on misses and pulse for star power; the
  PERFECT/GREAT/GOOD pop-up can be turned off.
- **English and Portuguese.** The first start asks which; Options -> Language
  changes it.

## Multiplayer

Two to four players share one console and one song, each on their own board.
Pick **Multiplayer** on the title menu, choose a song, and the lobby opens.

**Docked only.** Four boards on the handheld screen would be unreadable, and
players two to four have no way to hold a Joy-Con that is attached to the
console. The menu entry says so before it refuses, and undocking during a song
pauses it rather than playing on.

In the lobby every seat is driven by its own controller, all at once:

| Action | Button |
| --- | --- |
| Join / leave | A / B |
| Pick a row (part, difficulty, highway, note colours, hand) | Up / Down or strum |
| Change it | Left / Right |
| Start | Plus |

Each player picks their own instrument, difficulty, highway and note colours,
and gets the hit window their difficulty earns, so an expert and a beginner can
share a song. Difficulty stepping skips tiers the chart does not carry. The
**hand** row (Default / Lefty) mirrors only that player's board, so one lefty
player no longer flips everyone's; player one starts from the Lefty flip
option and the others start on Default. The highway, colours and hand are kept
for the next song.

The screen splits side by side for two players and into quadrants for three or
four; with three, the fourth quadrant is left empty. Each board keeps its own
score, streak, multiplier, star power and rock meter — nothing is shared but the
clock and the audio.

Three rules differ from single player, all for the same reason: four people are
sharing one screen and one speaker.

- **No-fail is forced.** Dropping a failed player would leave a dead quarter of
  the screen for the rest of the song. The rock meter still moves and still
  reads red; it just stops ejecting anyone.
- **The guitar stem is never ducked.** There is one shared audio stream, so
  muting it because one player is in the red would punish the other three.
- **No high scores are written.** `scores.cfg` is keyed by song, part and
  difficulty with no room for a player, so four runs would fight over one
  record. The final standings are shown instead: rank, score, accuracy, best
  streak and full combo, with ties sharing a rank.

If frames drop with four boards on screen, turn off **Options -> Audio / video
sync -> Film grain** first — it is the most expensive effect and the cheapest to
lose.

**A singer.** When the song has vocals, the lobby has a **microphone** seat
beside the four pads. A singer may well not hold a controller, so the seat has
no pad of its own: any player sets it up from theirs, **Y** choosing what it
sings (off, Vocals, or Harmony 1 to 3) and **X** how hard. The singer counts as
a player, so a guitarist and a singer are enough to start. Their lane runs
across the top of the screen and the boards move down under it (side by side
for two guitarists, quadrants for three or four). The singer is a band member
like the rest: in the band meter, out when their own meter runs dry and saved
by a bandmate's star power (their overdrive saves others the same way), in the
band's average stars and in the final standings, which show their share of
phrases sung and their phrase streak. Against a rival, the singer's overdrive
stays star power (there is no pad to throw attacks with) and the rival's
attacks only hit boards. Player versus player has no microphone seat.

## Vocals

Pick **Vocals** as the instrument, or **Harmony 1**, **2** or **3** on songs
that chart harmonies, then a difficulty. Every difficulty is open: one chart,
judged more or less strictly. The notes scroll right to left across a lane at
the top of the screen towards a line near its left end, placed by pitch; your
voice is the arrow on that line, with a short trail behind it. The words run
under the lane, lit a syllable at a time, with the next line smaller beneath.
Spoken words (talkies) are hollow bars, slides glide from one note to the
next, drums on the lane are percussion to tap on the mic, and overdrive phrases
glow blue. With a harmony part, the other two parts are drawn thinner and faded
to sing against; when your part rests, the lead's words show faded. The phrase
meter fills on the lane's left edge, and each phrase is rated as it ends.

**Scoring** works like Rock Band 3's, with numbers of this game's own:

- **Pitch, not octave.** Each 10 ms of singing inside a note counts in full
  when it is close enough to the note, in any octave, fading to nothing further
  out. A tritone off (as far as a pitch can be) never counts:

  | | Easy | Medium | Hard | Expert |
  |---|---|---|---|---|
  | Counts in full within | 3 semitones | 2 | 1.3 | 0.8 |
  | Counts nothing from | 4.5 semitones | 3.5 | 2.5 | 1.6 |
  | Share of each phrase to sing for a full meter | 50% | 60% | 70% | 80% |

- **Ratings.** A phrase's meter is what was sung over what the difficulty asks:
  **Awesome** when full, **Strong** from 80%, **Good** from 60%, **OK** from
  40%, **Messy** from 20%, **Awful** below.
- **Points:** 50 per syllable (a percussion note counts as one) times the
  rating's weight (Awesome 1, Strong 0.8, Good 0.6, OK 0.4, Messy 0.2, Awful 0)
  times the multiplier.
- **Multiplier:** one more for each phrase in a row rated Good or better, up to
  x4; star power doubles it.
- **Rock meter:** Awesome +8%, Strong +6%, Good +3%, OK nothing, Messy -5%,
  Awful -10% (gains double during star power). No fail works as it does on
  guitar.
- **Talkies** (`#`) count your voice being there, not its pitch; lenient ones
  (`^`) count double. **Slides** (`+`) glide from the note before, across the
  gap between them or over the first tenth of a second of the note.
- **Percussion:** a tap or clap on the mic within 150 ms of a percussion note
  hits it, worth a quarter second of singing in its phrase.
- **Timing:** each note also takes the 60 ms either side of it (up to halfway
  to its neighbours), so a singer a hair early or late still scores. Set
  **Mic delay** for anything more.
- **Star power (overdrive):** an overdrive phrase rated Good or better adds a
  quarter of the bar. With half a bar, clap, tap the mic or shout between
  phrases to deploy it (or press the star power button, for a singer holding a
  pad). It lasts 32 beats from full, as on guitar. While a clap would deploy
  it, the lane's edges light up, **CLAP!** pulses behind the now-line and the
  star power gauge glows (in the singer's corner too, in multiplayer): from
  0.4 s after a phrase (so the end of its last word cannot deploy it) to
  0.1 s before the next, but not in the second before a percussion note or
  the 150 ms after one, where a clap is a tap.
- **Claps** that deploy star power are sharp and loud, right at the mic: a
  clap, a tap on the mic or a loud shout. Over 10 ms the sound must reach
  -20 dBFS (measured on the full sound: much of a clap is hiss above the band
  a voice is measured in) and jump at least 15 dB over the moment before it.
  Music from the speakers does not count: with a song leaking into the mic
  as loud as the singing, or even 5 dB louder, nothing deployed in testing
  (one song, one microphone), while real claps always did. Much louder than
  that and the drums start to count, so keep the mic away from the speakers
  (in handheld mode, away from the console), or play the music through
  headphones. Percussion notes are more forgiving: any attack over -40 dBFS
  hits them.
- **Stars** come from the share of each phrase's meter filled, weighted by
  phrase length, on the same thresholds as the instruments; the results screen
  adds the phrases by rating, the time on pitch, the best phrase streak and the
  percussion hit. A "full combo" is no phrase under Good.

**Microphones.** On a Switch the game listens through the console's own audio
input service, which takes both a USB microphone and a headset with a mic on
the headphone jack. **Options -> Vocals -> Microphone** picks which:

- **Auto** (the default): a USB microphone when one is plugged in, otherwise
  the headset jack. If a USB microphone is found but will not open, the
  headset jack is used and the mic check says so.
- **USB mic**: only a USB microphone. Without one (or if it will not open) a
  song with vocals does not start, and the error says why, rather than
  quietly listening to the headset jack.
- **Headset jack**: only the headset, even with a USB microphone plugged in.

USB microphones are opened through the console's audio input service like any
input; their sample buffers are queued with AppendUacInBuffer, each with the
transfer memory that holds it. The console offers them as 48 kHz 16-bit audio,
which is what the game accepts. One wireless USB microphone was tested; others
the console lists the same way should work too. On desktop the game uses the
system's default recording device, or the one picked under Microphone. The mic
check and the calibration name the input in use.

USB microphones can be much quieter than a headset (the tested one by about
25 dB), so each kind of input has a **boost** of its own: a gain of 0 to
+36 dB, in 3 dB steps, applied to the sound before anything listens to it, so
the voice gate, the level meter and claps all hear the louder signal.
**Auto-level** on the mic check sets it: stay quiet for three seconds while it
listens to the room, then sing a long note for three. It aims for singing at
about -32 dBFS (where a voice sings on a console's headset jack) while keeping
the room's louder moments at least 6 dB under the voice gate, and says when
the room is nearly as loud as the singing (less than 12 dB apart), when it is
still quiet at the most boost the room allows, or when it heard no singing at
all (the boost is then left alone). The boost can be set by hand afterwards,
on the mic check or in Options. Run it once for each microphone.

**Options -> Vocals** also has:

- **Mic check:** a live level meter against the voice gate, the note it hears
  (name and Hz), the last few seconds of pitch, a clap indicator (lit by
  claps that would deploy star power) and Auto-level. Left/right change the
  boost, up/down the sensitivity, and Y runs Auto-level. Try it before singing; **Y** opens it from the difficulty
  screen too.
- **Boost** (USB mic boost and Headset boost on a Switch, Mic boost on
  desktop): see above.
- **Calibrate mic:** calibrate audio first, then clap or tap the mic on every
  click; the median delay becomes the **Mic delay**, which can also be set by
  hand in 5 ms steps.
- **Mic sensitivity:** how quiet a voice still counts, after the boost. The
  voice gate sits at -55 dBFS on Normal (a console headset input measured
  about -67 dBFS of noise and -47 to -30 dBFS for singing), -48 on Low and -62
  on High.
- **Original vocals:** Full (the default: you sing over the original singer,
  as in Rock Band), Quiet or Off. It turns down the song's separate vocals
  stem (`vocals.ogg` and the like) while someone sings. Songs whose voice is
  mixed into the backing track have no stem to turn down, so it changes nothing
  for them.

Pitch is found with YIN on the microphone's own thread (40 ms windows every
10 ms, after a low-pass and decimation to about 16 kHz, 65 to 1100 Hz). It
costs about 3.5 ms per second of audio on a desktop Intel i7-8665U; it has not
been timed on a console yet. Vocals come from MIDI charts (`notes.mid`) only:
a `.chart`'s lyric events show as lyrics on guitar but have no pitches to
sing. For testing on desktop, `SWITCH_HERO_MIC_WAV=file.wav` feeds a recording
through the same pipeline in real time instead of a microphone, and
`SWITCH_HERO_MIC_WAV_GAIN=-25` plays it 25 dB quieter, like a quiet microphone.

## Controls

The default Switch layout uses the shoulders and triggers, so chords don't need
several face buttons under one thumb.

| Action | Switch | Desktop keyboard |
|---|---|---|
| Green / red / yellow / blue / orange | L / ZL / R / ZR / B | A / S / D / F / G |
| Open note (press-to-hit) | Any fret, or A | Any fret, or Space |
| Strum, if enabled | D-pad up/down | Up/down or Space |
| Star power | X | Left Shift |
| Whammy | Wiggle either stick | Hold W |
| Pause / resume | Plus | P |
| Move through menus | D-pad up/down | Up/down |
| Jump to the next/previous letter in the song list | D-pad left/right | Left/right |
| Change the song list order (title, artist, stars) | ZR | Z |
| Select / confirm | A | Enter |
| Back (menus) | B or Minus | Escape |
| Options from the song list | Y | Tab |
| Download charts from the song list | Plus | O |
| Delete a song from the song list | X | Delete or X |
| Toggle no-fail on the difficulty screen | X | N |
| Deploy star power while singing | Clap or tap the mic between phrases, or X | The same, or Left Shift |
| Mic check from the difficulty screen (vocals) | Y | Tab |
| Microphone seat in the lobby: part / difficulty | Y / X on any pad | M / N |

Holding Minus for two seconds returns to the song list from any screen.

**Rebinding.** Options → Controls rebinds the five frets, **star power** and
the **open-note** button (which also strums in strum mode). Press A on a row,
then the button. Face buttons (A, B, X and Y), the shoulders, the triggers,
d-pad left/right and the stick clicks can all go anywhere, so a layout like
d-pad left, d-pad right, Y, X, A works. Minus is offered only for star power,
and during a song it then fires star power instead of pausing (Plus still
pauses). D-pad up/down stay the strum bar. A button that already had a job
swaps with the one it replaces, so no button ever does two things. The pad and
the Wii guitar keep separate layouts; the page edits the one the controller
mode uses.

B backs out of every menu. It's ignored wherever B is being pressed as a
button rather than to leave: during a song and the resume count-in (it's the
orange fret), while calibration is taking taps, while rebinding a fret, in the
controller test, and in Wii guitar mode (the red fret is back there). Minus
always works as back.

### Menus

The game follows the Guitar Hero flow. The first start asks for a language.
The title menu offers **Quickplay**, **Practice**, **Multiplayer**,
**Download songs**, **Options** and **Quit**. Quickplay opens the song list.
Picking a song asks for an **instrument** (skipped when the chart only has
one part), then a **difficulty**. All four difficulties are always listed,
and the ones the chart doesn't have are greyed out and skipped. The song list
shows each part's charted difficulties as E/M/H/X badges. The game remembers
the last part and difficulty you played and opens the next song on them.

**Pause** (Plus) offers resume, restart, change difficulty and quit to the song
list. B, Minus or Plus resumes, so backing out of a pause never throws the song
away. Resuming counts 3-2-1 over the frozen highway first, and Plus or Minus
during the count goes back to the pause menu. The results screen offers
continue, retry and change difficulty. It ignores buttons for its first
second, so frets still being played as a song ends or fails (B is the orange
fret) can't skip past it; the button hints appear once it's listening. The song list opens on the last song
you played.

**Options** has seven pages, and each row explains itself at the bottom of the
panel:

- **Gameplay:** controller mode, no fail, hit window, note speed, lefty flip
  (mirrors the highway so green is on the right), hit ratings (the
  PERFECT/GREAT/GOOD pop-up) and rumble.
- **Audio:** music volume (songs and previews) and sound effects volume.
- **Audio / video sync:** calibrate audio, audio offset, calibrate video,
  visual offset, a timing overlay that shows average and worst frame times
  over each second (plus audio clock drift during a song), and film grain.
- **Controls:** fret, star power and open-note buttons, controller test,
  reset all options (press A twice to confirm).
- **Customize:** highway and note colours, with a live preview, the
  background video and lyrics.
- **Vocals:** mic check, calibrate mic, mic delay, mic sensitivity, original
  vocals (karaoke) and the microphone (see [Vocals](#vocals)).
- **Language:** English or Português.

On the results screen, **Y** switches to a section-by-section view.

Options are saved when you leave the options screen.

On desktop gamepads, directions refer to physical button positions:
south = Switch B / Xbox A; east = Switch A / Xbox B; west = Switch Y / Xbox X;
north = Switch X / Xbox Y. Analog triggers count as pressed at about half travel.

On the Switch, buttons are sampled on their own thread about once a
millisecond, so a press is judged when it arrived rather than rounded to the
next frame. That removes up to 16.7 ms of rounding, but not the controller's
own report interval.

### Practice

**Practice** on the title menu picks a song, part and difficulty like
Quickplay, then asks where the loop starts and where it ends: A marks the
first section, A again the last (B steps back). The loop plays with a
count-in and starts over by itself, showing the loop number and the last
loop's accuracy where the rock meter would be. Practice can't fail and records
no scores. Pause offers restart loop and change sections. Charts that name no
sections are split into eight-measure parts.

### Solos and sections

Section names come from the chart (`.chart` `[Events]`, or MIDI EVENTS text,
including Rock Band's `prc_` names). Solos come from `E solo`/`soloend` or MIDI
note 103 where 116 carries star power. During a solo the rails turn blue and a
counter shows notes hit so far; at its end the game calls out the percentage
("SOLO 94%", or "PERFECT SOLO!") and pays 100 points per note hit, outside the
multiplier.

### Press-to-hit mode

The default mode needs a fresh press for each note. Notes never play
themselves while a button is held.

- **Single notes** are forgiving: the note's fret has to go down, and a fret
  still held from the previous note in a fast run doesn't spoil the hit.
- **Chords** must be fretted exactly. An extra fret makes a wrong chord, not a
  sloppy right one. Any change that lands on the exact shape counts, so a
  repeated chord can be re-struck by re-pressing one fret while the others stay
  down, and a stray finger can be lifted to fix the chord.
- **Open notes** take any fret, or the dedicated open button.
- Frets held down by an ongoing extended sustain aren't part of the shape and
  never count against a chord.
- Two notes pressed within the same frame both count.
- A press takes the note it fits that is **nearest in time**, not the earliest
  one still inside the window. Otherwise, in a fast run, a dropped note would
  swallow the next press, and every press after it would land a note behind.

### Strum mode

Strum mode, which Wii guitars use, supports HOPO and tap transitions, and lower-fret
anchoring for single notes. It has the leniency real guitar games have:
- A strum just before its note still counts.
- A stray strum only costs you once it has had its chance to land.
- Strumming a hammer-on you already played is ignored rather than punished.

Hammer-ons show a white-hot core. Star-power notes are star-shaped, with the
same core when they're hammer-ons. Miss any note of a star phrase and the
phrase is broken: the rest of its notes turn back into regular gems and it
earns no star power. Whammying a held star-phrase sustain (moving the whammy
bar, or either stick on a controller) fills star power while it rings, and
stretches an active star power. Holding the bar still earns nothing. The
song's pitch doesn't bend; only the sustain wobbles, and it glows blue while
it's filling the meter. Judgement and scoring are this game's own
rules, not a promise of exact Clone Hero score parity.

### Customization

Options -> Customize picks the **highway** and the **note colors**, and turns
the **background video** and **lyrics** on or off.

- **Lyrics (on by default):** for songs that chart them (`lyric` events in a
  `.chart`, or the PART VOCALS track of a `notes.mid`), the line being sung
  shows over the far end of the highway and lights up a syllable at a time.
  Between phrases the next one shows dimmed just before it starts. Single
  player only.

- **Background video (off by default):** when a song folder has a
  `video.webm`, it plays full screen behind the highway, dimmed so the notes
  stay readable, in single player and behind every board in multiplayer. It
  follows the song clock, so pausing, restarting and practice loops keep it in
  step, and `song.ini`'s `video_start_time` (milliseconds) shifts it as in Clone
  Hero. VP8, VP9 and AV1 are decoded in software on a core of their own; a
  video the console can't keep up with drops frames, then turns off the loop
  filter for a softer but cheaper picture, and never holds up the notes. 720p
  is the safe size; 1080p may stutter. Before the video starts and after it
  ends, the usual room shows.

- **Highways (13):** Grip tape, Rosewood, Synthwave, Pastel dream, Hellfire,
  Diamond plate, Carbon fiber, Thunderstorm, Toxic waste, Zebra,
  Checkerboard, Nebula and Frostbite. Some have their own effects: lightning,
  embers, hazard-stripe rails, neon grid lines or a retro sun.
- **Note colors (24):** from the four-color sets (Classic, Pastel, Neon,
  Colorblind) to single-color ones like Blood or Gold record, alternating
  ones like Bumblebee or Candy cane, and gradients like Inferno or Sunset.

A small preview beside the options plays a chart by itself, so each choice
can be seen moving before a song. Highways and colors mix freely.

### Wii guitar over Bluetooth

Select **WII GUITAR** in Options → Gameplay → Controller mode. This uses the
guitar's own five-fret layout, strum judgement, guitar menu shortcuts, Minus
for star power and the whammy bar. If the frets come out swapped (a different
MissionControl build sends them on other buttons), rebind them in Options →
Controls: in guitar mode that page edits the guitar's layout, and the menu
shortcuts (green confirm, red back) follow it.
Bluetooth needs the supplied **MissionControl guitar-extension patch** from
[`integrations/missioncontrol/`](integrations/missioncontrol/README.md).
Installing the game alone, or using stock MissionControl, isn't enough.

In multiplayer, any seat can hold a Wii guitar: guitar mode gives every seat
the guitar fret layout and strum bar, green joins the lobby and red leaves it.
In single player, guitar mode only takes over player one while a controller is
connected there.
Plus and Minus always respond from the normal controller, so guitar mode can't
lock you out of the game. **Options → Controls → Controller test** shows live input for
diagnosing a guitar. Tilt, whammy effects and touch-strip inputs aren't
implemented.

## Calibration

Options → Audio / video sync has an **audio / input offset** and a **visual
offset**. Select **Calibrate audio** or **Calibrate video** and press A (green
on a Wii guitar) to calibrate by tapping along:

1. **Audio / input offset:** a click track plays through the song channel, so
   it has the same latency as the music. Tap any fret or strum on every click
   for 12 taps. Nothing on screen moves with the beat, so only your ears set
   the timing.
2. **Visual offset:** do the audio offset first. The clicks go silent and notes
   scroll down the highway. Tap as each note crosses the line.

Each tap is scored against the nearest beat, and the median error becomes the
offset. The median means one fumbled tap can't throw it off. The result screen
shows the old and new values and warns you when your taps were uneven. A keeps
the new value, Y retries, and B or Minus cancels. Left/right on either offset row
fine-tunes it in 5 ms steps. A positive audio offset judges notes later.

## Song library

Switch Hero reads songs from `sd:/switch/switch-hero/songs` (on desktop,
`./songs` or `--songs FOLDER`). At startup a loading screen counts the songs as
it finds them. The scan reads only each song's title and artist; the chart is
parsed when you select the song, and any problems are reported then.

### Downloading charts

Choose **Download songs** on the title menu, or press **Plus** on the song list
(**O** on a keyboard), to browse Chorus Encore, the community Clone Hero chart index. The screen opens on the newest
charts. Only charts with a lead guitar part are listed.

- **Y** searches by song, artist or charter. The Switch opens its system
  keyboard. On desktop, type the search and press Enter.
- **Up/down** or strum moves through the results. More results load as you
  near the end of the list.
- **A** queues the selected chart for download (or takes it off the queue)
  into the songs folder, as `Artist - Name (Charter)`. Charts download one after
  another.
- **ZR** (orange on a Wii guitar, V on a keyboard) previews the selected chart
  before you download it: the chart is fetched into a hidden folder and plays
  from its preview point. Press it again, or move on, to stop. Downloading a
  chart you just previewed moves that copy into the library instead of
  fetching it again.
- **X** cancels everything: the download running and the queue.
- **B** (or Minus) goes back. A running queue keeps downloading behind the
  menus, and its songs join the song list as they finish. If the queue is done,
  going back opens the song list on the newest download.

Each row shows the guitar intensity rating (six pips, or `?` when the chart
has no rating) and **in library**, **downloading** or **queued #n**. The panel
beside the list shows the highlighted chart: cover, album, year, genre,
length and charter, each five-fret part with its intensity and note count per
difficulty, the guitar's peak notes per second, solos, open notes and taps,
and any parts the game can't play.

Charts arrive as `.sng` packages. The game unpacks them in a staging folder and
moves them into place only when complete, so a failed or cancelled download
never leaves half a song behind. Background videos are skipped to keep
downloads small (copy a `video.webm` into the song folder yourself to see
one). The package's metadata becomes `song.ini`.

The Switch needs an internet connection. Networking only starts the first time
you open the download screen. HTTPS uses the console's own SSL service, with
the Let's Encrypt and Google Trust Services roots added on top, as older
firmware lacks the newer ones Chorus Encore uses. "Secure connection refused"
almost always means the console's date and time are wrong.
Requests identify the game as `switch-hero/0.4.0`.

### Copying songs over FTP

Press **+** on the download screen to start FTP mode. The screen shows an
address such as `ftp://192.168.1.23:5000`; connect to it from any FTP client
(FileZilla, WinSCP, a file manager or `curl`) on the same network. Press
**+** or **B** to stop.

- **Log in anonymously:** user `anonymous`, any password. There is no other
  account yet.
- **Only the songs folder is shared.** The client sees
  `sd:/switch/switch-hero/songs` as `/`, and nothing outside it can be named,
  listed, read or written: `..` stops at that root.
- Copy each song as its own folder (`Artist - Song/notes.chart`, `song.ogg`,
  and so on). Uploads, downloads, new folders, renames and deletes all work;
  a folder must be empty before it can be removed, which clients handle for you.
- **Passive mode only**, the default in every current client. Up to four
  clients at once, on port 5000.
- The console stays awake while FTP mode is on. New songs join the list when
  you stop it.

### Deleting songs

Press **X** on the song list (the blue fret on a Wii guitar, Delete on a
keyboard) to delete the selected song. The game asks first, starting on
**Keep it**, and names the folder it will remove. Deleting removes that song's
folder and everything in it from the SD card, along with its high scores. It
can't be undone. The game only ever deletes a folder inside the songs folder,
never the songs folder itself.

### Copying songs yourself

Copy an **extracted song folder** without editing the chart:

```text
songs/
  Artist - Song/
    song.ini
    notes.chart          (or notes.mid)
    song.ogg             (or song.opus / song.mp3 / guitar.ogg, etc.)
    guitar.ogg           (optional separate stem)
    drums_1.ogg          (optional separate stem)
    video.webm           (optional background video)
```

Subfolders are scanned recursively, up to 16 levels deep; hidden folders
(names starting with a dot) are skipped, and a folder that can't be read is
skipped without hiding the songs after it. Standard file names
are recognized case-insensitively.

**Songs missing after copying from a computer?** The Switch reads a folder
with the FAT *archive bit* set as a single file, so the song inside vanishes.
The song list shows such folders as **unsupported song** with the fix: run
Hekate's *Tools → Arch bit → Fix Archive Bit*, or copy the songs over FTP
instead. When both `notes.mid` and `notes.chart`
exist, **MIDI takes precedence**. Other chart file names must be renamed to
`notes.chart`.

Check a library's parsing and detected stems:

```bash
./build/switch-hero --songs /path/to/song-library --inspect
```

This reports metadata, tracks, note counts, offsets and parsing warnings, and
fails if any song fails to parse. It doesn't decode audio; launching a song
checks its audio.

### Compatibility

| Feature | Status |
|---|---|
| `notes.chart`, `song.ini` | Implemented; UTF-8 BOM and UTF-16 BOM supported |
| `notes.mid` | PPQN format 0/1, running status, tempo map, note-on/off |
| Five-fret Guitar/Bass/Rhythm/Co-op/Keys | Implemented, Easy through Expert when charted |
| Tempo changes, offsets | Implemented; `song.ini delay` takes precedence over `.chart Offset` |
| Chords, open notes, disjoint/extended sustains | Implemented |
| Natural and forced HOPOs, tap notes | Parsed; used by strum mode |
| MIDI enhanced opens and Phase Shift open/tap SysEx | Implemented, including inclusive tap-end behavior |
| Star-power phrases | Implemented, including MIDI 103/116 selection |
| OGG Vorbis, Opus, MP3 | Desktop tested; Switch decoders built in, awaiting a full hardware run |
| Separate stems | Synchronized streaming mix; numbered drums/vocals replace corresponding combined stems; a vocals stem can be turned down while singing |
| WAV | Desktop tested; Switch supports mono/stereo PCM16 and float32 |
| FLAC | Desktop only; convert to OGG before Switch use |
| `.sng` packages | Unpacked by the in-game downloader; copied `.sng` files aren't opened directly |
| ZIP, RAR archives | Not opened; extract to a song folder first |
| `video.webm` background video | VP8/VP9/AV1, optional (Options -> Customize); `video_start_time` honoured; other video file names aren't played |
| Accented titles | Shown without accents (the fonts are ASCII); other scripts show as `?` |
| Video/background art, lyrics, solos/BRE special scoring | Not implemented; gameplay still reads regular notes |
| Vocals (MIDI PART VOCALS) and harmonies (HARM1-3) | Sung into a microphone, solo or as a band's singer; pitch, talkies, slides, percussion, overdrive, range and lyric shifts |
| Six-fret guitars, drums, pro instruments | Not playable in this version |
| Multiplayer, practice speed, saved high scores | Not implemented |
| Exact Clone Hero engine/score parity | Not claimed |

## Sound

Audio is mixed at 48 kHz stereo on a worker thread, with a bounded queue and
small per-stem decode buffers. Mono and stereo stems at 8–192 kHz are
resampled, and streams are never loaded in full. The desktop decoder is
libsndfile. The Switch uses libvorbisfile, libopusfile, mpg123 and a small WAV
reader. Minor damage in a stem, such as an Ogg page with bad timestamps, is
skipped rather than stopping the song.

The game ships no sound-effect files: every interface sound is synthesised in
code when the mixer starts (`buildSfx` in `src/audio.cpp`):
- a pick scrape for moving through the list
- a distorted power chord for confirming
- drumstick clicks counting the song in
- a dead-string screech when a note is dropped
- a riser into star power
- a shimmer for streak milestones
- chords for finishing or failing a set

One mixer runs for the whole session. The song plays on its own pausable
channel, and effects play on a second channel that is always live, so menus and
the pause screen still make noise. If a second output can't be opened, the song
still plays, just without effects.

## Rock meter

A song is scored against a rock meter that works like a tug of war. Every note
hit pulls the needle one step toward green, while a missed note or a strum at
nothing drags it three steps toward red. Star power pulls twice as hard per
note. Deep in the red the meter flashes, the screen pulses red, and the guitar
stem drops out of the mix while the rest of the band keeps playing. The stem
comes back when you recover. If the meter empties, the song ends in failure.
Songs with a single mixed audio file keep playing normally in the red, since
there's no separate guitar to mute.

Turn the meter off with **No fail** in Options → Gameplay, or with X (N on a
keyboard, blue fret on a Wii guitar) on the difficulty screen, which shows
whether it's on.

## Look

Switch Hero has its own art direction: a 2000s older-brother bedroom, all burned
CD-Rs and Sharpie, duct tape, skate grip tape, spray-paint stencil lettering,
chrome and a CRT glow. Every texture is generated in code at startup: grip
tape, tape strips, brushed metal, the wall, gems, fret buttons and fire. The
only art files are three fonts in `assets/fonts`. They're embedded in the
Switch NRO's RomFS, and loaded from the working directory on desktop. A song's
own `album.jpg`/`album.png` (or `cover.*`) is shown beside the disc in the song
list, decoded with the vendored public-domain `stb_image.h`.

| Font | Use | License |
|---|---|---|
| Black Ops One | stencil headings, score | SIL Open Font License 1.1 |
| Permanent Marker | Sharpie handwriting | Apache License 2.0 |
| Russo One | body text | SIL Open Font License 1.1 |

The frame is finished with a single grade pass (vignette, CRT scanlines and a
tiling film grain), drawn by `look::grade()` **after everything else**, once,
just before the frame is presented. That way the highway, gems and HUD share one
light instead of each carrying its own, and the image reads as one photograph
rather than pasted-together parts. Anything added to a screen has to draw before
the grade to sit under it.

Gems cast a contact shadow on the board, a held fret spills its colour back up
the lane, and the far end of the highway is hazed over, with notes fading in as
they leave it. The gameplay read-outs are bolted to a brushed-metal faceplate
with engraved rules, and a long score shrinks to fit it.

The board is only lightly foreshortened, and the default lookahead is 1.2
seconds. A harder taper or a longer lookahead crushes most of the chart into the
top of the highway. If fast runs are hard to read, raise **Note speed**
in Options → Gameplay.

`tools/make_fonts.py` re-bakes the `.font` atlases from the TTFs (needs Pillow).

## Icon

`icon.jpg` (256x256) is the NRO icon shown in the Homebrew Menu, supplied by the
project owner.

## Building

### Desktop (Ubuntu)

```bash
sudo apt update
sudo apt install build-essential cmake libsdl2-dev libsndfile1-dev libcurl4-openssl-dev python3 ffmpeg
# Optional, for background videos; without them the option shows as unavailable.
sudo apt install pkg-config libavformat-dev libavcodec-dev libswscale-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
./build/switch-hero --songs ./songs
```

Use libsndfile 1.1 or newer for MP3 support. The included `First Light` song is
an original generated exercise, with a tempo change from 120 to 150 BPM. To
regenerate it:

```bash
python3 tools/make_demo.py songs/First-Light
```

`--timing` shows frame time, how far the song clock sits from the audio
(drift), and the clock's running speed (rate) while playing. Healthy playback
keeps drift within a few ms and rate within 1 ± 0.01.

### Switch

Install the official devkitPro toolchain following
<https://devkitpro.org/wiki/Getting_Started>. With `dkp-pacman` configured:

```bash
sudo dkp-pacman -S --needed switch-dev switch-sdl2 switch-libvorbis switch-opusfile switch-mpg123 switch-curl switch-ffmpeg
bash tools/build-switch.sh
```

If your devkitPro setup uses `pacman` directly, use that in place of
`dkp-pacman`. The build script expects CMake on PATH and defaults `DEVKITPRO` to
`/opt/devkitpro`. The `switch-dev` group supplies `switch-cmake`. Without a local
toolchain, build in Docker:

```bash
docker run --rm -v "$PWD:/work" -w /work devkitpro/devkita64:latest \
  bash -lc 'bash tools/build-switch.sh'
```

The output is `build-switch/switch-hero.nro`. Copy it over
`release/switch-hero/switch-hero.nro` to refresh the release.

First hardware check:
1. Boot the game and play the demo song with both triggers.
2. Pause, resume and finish the song.
3. Play a downloaded song with several audio stems.
4. Calibrate both offsets.
5. Play a dense chart with steady scrolling.

## Tests

`ctest` runs:

- **core**: tempo changes, chart/MIDI equivalence, offset precedence, note
  modifiers, SysEx boundaries, malformed input, stem selection, hit rules,
  extended sustains, star power and the rock meter. Its fixtures are generated
  by `tests/make_fixtures.py`, which needs ffmpeg built with libvorbis.
- **audio**: WAV, OGG, Opus, MP3 and FLAC decoding, plus playback, pause and restart.
- **timing**: the song clock against a stepped audio clock (speed, settling,
  jumps, never running backwards), press timestamps, and tap calibration.
- **enchor**: search requests and responses, folder names, and `.sng`
  unpacking, including path traversal, truncated and bogus packages.
- **guitar**: Wii guitar input routing.
- **video**: background video timing: where the picture belongs against the
  song clock, when the decoder must seek, and which queued frame to show.
- **ftp**: FTP mode over real loopback sockets: login, uploads, listings,
  downloads, renames and deletes, and every way out of the songs folder
  (`..`, `/..`, backslashes, symlinks) refused.
- **vocals**: PART VOCALS and HARM1-3 read from a synthetic MIDI (phrases,
  talkies, slides, percussion, overdrive, range and lyric shifts, lines); the
  pitch detector on sines (within a tenth of a semitone), noise, silence and
  claps; and the scoring end to end, with a synthetic singer fed through the
  detector: on pitch is Awesome on every difficulty, an octave down still
  scores, a tritone off and silence are Awful, the difficulty sets the
  tolerance, and a late singer scores less.

A real SDL virtual-controller test plays the demo through the normal input path:

```bash
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy \
  ./build/switch-hero --songs ./songs --smoke --screenshot preview.bmp
```

`--smoke-video` does the same with the background video on, so a song folder
with a `video.webm` exercises the decoder and the drawing behind the highway.

It fails if fewer than two notes are hit or playback is interrupted. It uses
default bindings and doesn't save its settings. The dummy audio driver proves
the software works together, not physical sound or output latency.

## Source map

- `src/song.cpp`: chart/MIDI parsing, metadata, tempo conversions, stem discovery.
- `include/vocals.hpp`, `src/vocals.cpp`: vocal parts read from the MIDI, and their scoring.
- `include/pitch.hpp`, `src/pitch.cpp`: the pitch and onset detector.
- `include/mic.hpp`, `src/mic.cpp`: microphone capture on its own thread (SDL on desktop, libnx audin on Switch).
- `include/vocal_lane.hpp`, `src/vocal_lane.cpp`: the vocal lane and its lyrics.
- `include/game.hpp`: timing judgement, sustains, combo, star power and rock meter.
- `include/clock.hpp`: the song clock.
- `include/calibration.hpp`: tap-along offset calibration.
- `src/audio.cpp`: streaming decoders, mixing, sound effects and the calibration click track.
- `src/video.cpp`, `include/video.hpp`: background video decoding on its own thread, kept on the song clock.
- `src/enchor.cpp`: Chorus Encore requests and responses, and `.sng` unpacking.
- `src/downloader.cpp`: the background download thread (curl; libnx sockets on Switch).
- `src/ftp.cpp`, `include/ftp.hpp`: FTP mode's server, confined to the songs folder.
- `src/main.cpp`: screens, highway layout, menus, controller mapping, Switch libnx input.
- `src/look.cpp`: fonts, procedural textures, gems, fret buttons, fire, UI pieces.
- `include/guitar_input.hpp`, `integrations/missioncontrol/`: Wii guitar support.
- `tools/make_fonts.py`: bakes `assets/fonts/*.font` atlases from the bundled TTFs.
- `switch-hero --bake-gems assets/gems.bin` (desktop build): re-renders the
  jewel gem sprites the game loads at start-up. Rerun it after changing the gem
  renderer; the `gems` test checks the file still matches.
- `tools/build-switch.sh`: devkitPro CMake/NRO build.
- `tests/`: fixtures and parser, gameplay, audio, timing and download tests.
- `release/`: the ready-to-copy Switch build and install instructions.

## References and licenses

The implementation follows publicly documented formats. No Clone Hero or Guitar
Hero game code, graphics or music is included.

- Chart formats: <https://github.com/TheNathannator/GuitarGame_ChartFormats>
- `.sng` format: <https://github.com/mdsitton/SngFileFormat>
- Chorus Encore: <https://www.enchor.us/>. The download endpoints match its
  official client, [Bridge](https://github.com/Geomitron/Bridge). No Bridge code
  is used.
- Timing model inspired by [YARG](https://github.com/YARC-Official/YARG)
- SDL: <https://github.com/libsdl-org/SDL>
- libnx: <https://github.com/switchbrew/libnx>
- devkitPro portlibs/build definitions: <https://github.com/devkitPro/pacman-packages>
- libsndfile: <https://github.com/libsndfile/libsndfile>
- curl: <https://curl.se/> (curl license)
- nlohmann/json 3.11.3, vendored as `vendor/json.hpp`: MIT
- stb_image, vendored as `vendor/stb_image.h`: public domain / MIT

Project source: MIT. Dependencies keep their own licenses. Fonts are covered
by the licenses in `assets/fonts`.
