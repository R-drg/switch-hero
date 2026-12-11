# Changelog
## Unreleased

### Performance
- Building a career's setlists no longer reads every chart in the library.
  Songs are ordered by the guitar difficulty in their song.ini, songs marked as
  having no guitar part are skipped unread, and on a library of more than 220
  songs only 165 charts spread over that order are read; the venues are dealt
  from those by how hard their charts really are. Smaller libraries, and those
  mostly without song.ini ratings, still read every chart.
- What a chart weighs, at every difficulty, is kept in `weights.cache` beside
  the song list, so a later career (at any difficulty) reads only charts that
  are new or changed.
- The "building the setlists" notice counts the charts read so far.

### Vocals *(hardware)*
- Sing PART VOCALS, or one of a song's three harmony parts, into a
  microphone: the notes scroll across a lane at the top of the screen with
  your pitch as an arrow, the words underneath, and every phrase rated
  Awesome, Strong, Good, OK, Messy or Awful as it ends. Pitch is judged
  without regard to the octave; talkies count the voice being there; slides,
  percussion taps, overdrive phrases and range and lyric shifts follow the
  chart. Difficulty sets how close a note must be and how much of each phrase
  to sing. The numbers are in the README.
- Harmonies: pick Harmony 1, 2 or 3 and the other two parts are drawn faded to
  sing against.
- Multiplayer has a microphone seat that any player sets up from their pad, so
  the singer needs no controller. The vocal lane goes across the top and the
  boards below it; the singer shares the band meter, the band rules, the
  band's stars and the standings.
- Options gain a Vocals page: a mic check (level, the note heard, claps), mic
  calibration by clapping along to clicks, mic delay, mic sensitivity, the
  microphone to use, and Original vocals, which turns a song's separate vocals
  stem down while you sing (songs with the voice mixed in are unaffected).
- USB microphones on the Switch, through the console's audio input service,
  as well as a headset on the headphone jack: Options > Vocals > Microphone
  is Auto (USB when one is plugged in), USB mic or Headset jack, and the mic
  check names the input in use. Tested with one wireless USB microphone.
- A boost for quiet microphones (0 to +36 dB, kept apart for USB and the
  headset), and Auto-level on the mic check, which sets it from three
  seconds of quiet and three of singing.
- Star power on the mic deploys with a sharp, loud clap or tap right at the
  mic (or a loud shout) between phrases; music leaking in from the speakers
  and the end of the last word do not count. While a clap would deploy it,
  the vocal lane shows CLAP! and the star power gauge lights up (the singer's
  corner too, in multiplayer).
- A chart with only vocals now loads, and the download screen lists vocals as
  a part to sing.

### Layout
- Lists that outgrow their plates now scroll instead of running into the text
  below them: the options pages and their categories (Back no longer covers the
  help line), and the instrument list of a song with many parts (guitars, keys,
  vocals and three harmonies). The cursor stays in view, an arrow with a count
  marks the rows above or below, and short lists look as they did.
- Lyrics: a syllable charted with its dash before a marker, as spoken words
  often are (`gui-#`), now joins the next one instead of showing the dash.

## 0.4.1

Smoother song starts, a lighter stage and a cleaner main menu. It passes the
desktop smoke test and the Switch cross-build; none of it has been timed on a
console yet.

### Performance
- Starting a song no longer freezes the screen: the chart and the audio stems
  open on a loader thread, with a loading notice if it takes a moment. This
  covers career gigs, battles, quickplay, practice, multiplayer and restarts.
- Starting a new career (or rebuilding an old one's setlists) reads every
  chart in the library; that now happens behind a notice instead of a frozen
  screen.
- The 3D stage costs about a quarter less CPU a frame: flat triangles are lit
  once, and the depth sort no longer moves whole triangles around.
- The background check of the card waits for the song to end before swapping
  the list in, so it never writes the cache to the card mid-song.

### Layout
- The main menu has a smaller logo, its entries in three spaced groups, and
  the description of the entry under the cursor on the right.
- The in-song HUD is regrouped: a smaller score panel on the left and the
  multiplier, star power and rock meter together on the right, all in one
  band beside the near half of the board, so the stage above stays clear.
  The song label is smaller and the controls reminder fades after the first
  bars.
- Songs that ship their own video.webm carry a VIDEO tag in the song list.
- The shop shows ten items at a time and scrolls, instead of running off its
  plate into the button hints.
- The signature is gone from the main menu.

## 0.4

The 0.4 release brings in the career, the 3D stage, rival duels, the band
career, battles and bosses from RBonaldi's fork (RBonaldi/switch-hero), fixes
the open issues and adds what landed since 0.3.1: songs missing from the
list, swapped guitar frets, rebindable star power and open notes, the SSL
error on downloads, lyrics, previews before downloading, FTP song uploads,
background video and Wii guitars in multiplayer. It passes the
desktop tests and the Switch cross-build. The items marked *(hardware)* still
need a run on a console.

### Stage *(from RBonaldi's fork)*
- A low-poly 3D stage behind the highway with an original band that plays
  along: moves to the beat, flinches on misses, lights up in star power.
  Options > Customize > Stage turns it off. A song's background video, when
  turned on, plays in the stage's place.

### Career *(from RBonaldi's fork)*
- From a garage to a stadium, with setlists built from your own library as a
  difficulty ladder (lightest charts first). Clear three songs for the
  encore; the encore opens the next venue. Stars earn cash for a shop of
  guitars, jackets and fire columns.
- Each step of difficulty adds a venue past the stadium with its own boss:
  Capitã Maré (Medium), Grizzlo (Hard), Zorg Nebula (Expert), and then the
  Inferno, where Lived is the final boss.

### Duels and battles
- Rival duels: star phrases arm attacks (lefty flip, overdrive, blackout,
  broken string) and the rival throws them back. Attacks fire on the star
  power button, whatever it is bound to.
- Battle menu: rematch any rival a career has reached, alone or as a band,
  or player vs player on any song.

### Band career *(hardware)*
- Two to four players on one docked console share one band meter; a player
  who runs dry is out until a bandmate's star power saves them, and the band
  earns the average of everyone's stars.

### Saves
- Career saves move to `career.cfg` version 3 (older careers are dealt again,
  keeping band, cash, shop and rivals beaten); the band career is saved in
  `band.cfg`. Progress in `scores.cfg` is untouched.

### Song list *(hardware)*
- One folder the console couldn't read stopped the whole scan, so every song
  after it went missing (#8, #12, #15). Folders are now listed one at a time,
  and a bad one is skipped on its own.
- A folder the console reports as a file (its FAT archive bit is set, common
  after copying from a computer) is listed as an unsupported song, and
  selecting it explains the fix: Hekate's *Fix Archive Bit*, or copying over FTP.
- Hidden folders (names starting with a dot) are no longer scanned.

### Controls
- Options → Controls rebinds **star power** and the **open-note** button as well
  as the frets (#23). A, X and d-pad left/right can now be frets, so layouts
  such as d-pad left, d-pad right, Y, X, A work (#24). Minus can be bound to
  star power. A button that already had a job swaps with the one it replaces.
- Wii guitar frets can be rebound too, for guitars whose buttons arrive
  swapped (#9). The pad and the guitar keep separate layouts, and the guitar's
  menu shortcuts and lobby join/leave follow its layout.
- The in-song hint names the star power button actually bound.

### Downloads *(hardware)*
- **Preview before downloading** (#21): ZR (orange on a guitar) fetches the
  highlighted chart into a hidden folder and plays it from its preview point.
  Downloading it afterwards moves that copy into the library rather than
  fetching it again.
- Let's Encrypt (ISRG Root X1, X2, YE, YR) and Google Trust Services (GTS R1,
  R4) roots are added to the console's own for each connection: Chorus
  Encore's API now chains to ISRG Root X2, which older firmware doesn't carry
  (#13). Certificate failures now say to check the console's date and time
  instead of showing curl's message.

### Lyrics
- Songs with lyrics (`.chart` lyric events or the MIDI PART VOCALS track) show
  the sung line over the highway, lit a syllable at a time (#14). Options →
  Customize → Lyrics turns it off.

### FTP mode *(hardware)*
- **+** on the download screen starts an FTP server and shows its address
  (`ftp://<console IP>:5000`), so songs can be copied from a computer without
  taking the SD card out. **+** or **B** stops it.
- Anonymous login (any user and password) for now. Only the songs folder is
  shared: clients see it as `/` and `..` stops there, so nothing outside it can
  be reached. On desktop builds, symlinks leading out are refused too.
- Passive mode, up to four clients, uploads, downloads, listings, new folders,
  renames and deletes. The console is kept awake while it runs, and songs
  added or removed join the list when it stops.
- Tested with Python's ftplib and curl against the server, and through the
  game on desktop; not yet run on a console.

### Background video *(hardware)*
- **Options -> Customize -> Background video** (off by default) plays a song
  folder's `video.webm` full screen behind the highway, dimmed so the notes stay
  readable, in single player and behind every board in multiplayer.
- The video follows the song clock rather than running on its own, so pause,
  restart, practice loops and the visual offset all keep it in step; a jump the
  decoder can't reach by playing forward becomes a seek. `song.ini`'s
  `video_start_time` shifts it as in Clone Hero.
- VP8, VP9 and AV1 decode in software (FFmpeg, from devkitPro's portlibs) on
  one thread on a spare core, below the input and audio threads. Late frames
  are dropped and, if it keeps falling behind, the loop filter is switched off;
  the notes are never held up. 720p should be comfortable; 1080p is the thing
  to check on a console. The NRO grows from about 15 MB to 28 MB.
- A desktop build without FFmpeg's development files still builds, with the
  option shown as unavailable. `--smoke-video` runs the smoke test with video on.

### Wii guitars in multiplayer *(hardware)*
- The strum bar now strums in multiplayer. Seats only took A as a strum, and
  MissionControl sends the strum bar as d-pad up/down, so no guitar could hit
  a strummed note.
- In guitar mode every seat uses the fixed guitar frets, so two to four guitars
  can play at once, not just player one's.
- In the lobby a guitar joins with green and leaves with red; the orange fret
  (B) no longer drops the seat.
- Multiplayer reads each seat's whammy, and player one's presses keep their
  timestamp instead of being judged at frame time.

## 0.3.1

A small release on top of 0.3: a Spanish translation and classic Guitar Hero
fret handling for gamepads. It passes the desktop tests and the Switch
cross-build. The items marked *(hardware)* still need a run on a console.

### Spanish
- Spanish joins English and Brazilian Portuguese in the language picker
  (first launch and Options), shown as **Español**. Every string the game
  translates has a Spanish line, hit ratings included. Contributed by
  CHSDev360.
- The "you can change it later in options" line on the language screen moved
  down so it clears a third menu row.

### Classic gamepad frets *(hardware)*
- Single notes accept lower frets held under the target, like anchoring on a
  guitar controller. Pressing the note's own fret hits it as before.
- With the target fret held, pressing any lower fret re-strikes the same
  single note, so fast repeated notes can be played by alternating lower
  frets.
- HOPO and tap notes can be completed by any fret change that leaves the
  target as the highest held fret, so releasing a higher fret works as a
  pull-off. HOPOs still need an active combo; taps do not.
- Higher frets never count, and chords keep the exact-shape rule. A lower-fret
  re-strike consumes that press, so one press still hits one note.
  Contributed by aloumamae.

### Other
- The title screen and the download user agent show the full version
  (`v0.3.1`, `switch-hero/0.3.1`) rather than major.minor only.

## 0.3

The 0.3 release adds split-screen multiplayer, practice mode, solos, a
Portuguese translation and a customization menu with 13 highways and 24 note
palettes, and makes start-up, the song list and split screen much faster.
Everything below passes the desktop tests and the Switch cross-build. The
items marked *(hardware)* still need a run on a console.

### Split-screen multiplayer
- Two to four players on one console, each on their own board, all playing the
  same song. Two players get side-by-side halves; three or four get quadrants,
  with the fourth left empty when three are playing. Contributed by RonyAbreu.
- **Docked only.** The Multiplayer entry refuses to open in handheld mode and
  says why before it refuses, and undocking mid-song pauses rather than playing
  on for three players who can no longer see a board.
- A lobby where every seat is driven by its own controller at once: A joins, B
  leaves, up/down (or the strum bar) picks a row and left/right changes it, and
  Plus starts. The rows are **part, difficulty, highway and note colours**, so
  every player plays on their own board style, and the choices are kept between
  songs. Difficulty stepping skips tiers the chart does not carry. Each player
  gets the hit window their own difficulty earns, so an expert and a beginner
  can share a song.
- Songs count in 3-2-1 before the first note and again after a pause.
- Pause is a menu: resume, restart, quit to song list.
- Every board calls its own timing and shouts its own streak milestones and
  star power. The dropped-note screech keeps one shared rate limit.
- The song is named once for the room across the top of the screen.
- Results are a comparative table: rank, score, accuracy, best streak and full
  combo per player, with ties sharing a rank. A replays the same line-up.
- Multiplayer forces no-fail, never ducks the (shared) guitar stem and never
  writes a high score; `scores.cfg` has no player dimension.
- The Switch input thread samples four pads, each with its own press
  timestamp, so one player's press time is never judged against another's.
  Player one keeps the default pad and the Wii guitar. Audio and video offsets
  stay shared: they describe the console and the television.
- `look::setViewport` places each pane on top of the logical-size letterbox;
  `highway()` takes its board shape, so split screen gets a wider, taller board.

### Practice, solos and sections
- **Practice mode** (title menu -> Practice): pick a song, part and
  difficulty, then the section the loop starts at and the one it ends at. The
  loop plays with a count-in, restarts instantly (the open audio streams are
  seeked rather than reopened), and shows each loop's accuracy. Practice
  cannot fail and records no scores. Charts without named sections are split
  into eight-measure parts.
- **Sections** are read from `.chart` `[Events]` and MIDI EVENTS text,
  including Rock Band `prc_` names. The results screen has a **Sections**
  view (Y) with an accuracy bar per section and the weakest one marked.
- **Solos** are read from `E solo`/`soloend` and MIDI note 103 (when 116 carries
  star power). A running solo shows a live counter and turns the rails blue,
  and its end calls out "SOLO 94%" or "PERFECT SOLO!" with a bonus of 100 per
  note hit.

### Customization
- Options -> Customize, with a live preview that plays a short chart by itself.
  - **13 highways**: Grip tape (the original), Rosewood (nickel frets,
    strings, pearl inlays, bone binding), Synthwave (neon grid, striped sun),
    Pastel dream, Hellfire (lava veins, rising embers), Diamond plate
    (hazard-stripe rails), Carbon fiber, Thunderstorm (lightning), Toxic
    waste, Zebra, Checkerboard, Nebula and Frostbite.
  - **24 note colour palettes**, which need not follow the fret colours:
    Classic, Pastel, Neon and Colorblind; one colour on every fret (Blood,
    Bone, Obsidian, Gold record, Platinum, Radioactive, Ghost); two colours
    alternating (Bumblebee, Candy cane, Vaporwave, Royalty, Cyberpunk); and
    gradients and sets (Inferno, Glacier, Sunset, Deep sea, Rasta, Arcade,
    Camo, Sakura). Star power stays blue.

### Language
- Portuguese (Brazilian) translation. The first start asks for English or
  Português, preselecting the console's language, and Options -> Language
  changes it. Fonts now carry Latin-1, so accented letters (and accented chart
  titles) draw as themselves.

### Gameplay
- **Whammy.** Moving the Wii guitar's whammy bar, or either stick on a
  controller (W on a keyboard), while holding a star-phrase sustain fills star
  power and stretches an active one. Only movement counts. The audio is not
  bent. The MissionControl patch sends the whammy bar as right stick X.
- **Rumble** *(hardware)*: a buzz on a missed note, a pulse when star power
  kicks in and a tap after a solo. Options -> Gameplay -> Rumble.
- **Hit ratings** can be turned off: Options -> Gameplay -> Hit ratings hides
  the PERFECT/GREAT/GOOD pop-up and its early/late marker.
- Holding a direction (or the strum bar) in a menu repeats the move, speeding
  up the longer it is held.

### Downloads
- The highlighted chart has a detail panel: cover art, album, year, genre,
  length, charter, every five-fret part with its intensity and note counts per
  difficulty, the guitar's peak notes per second, solos/open notes/taps, and
  parts the game cannot play.
- **A download queue.** A queues or unqueues a chart, X cancels everything, and
  B leaves while the queue keeps downloading; finished songs join the list in
  the background.

### Performance and loading *(hardware)*
- Draws are batched: consecutive draws with the same texture go out as one
  call. Measured on desktop, four players went from 554-786 draw calls a frame
  to 140-146 and single player from 204-262 to 46-49.
- Background work (chart loads, covers, preview stems, downloads, scans) runs
  on the spare cores at a lower priority, instead of waiting on the render
  core; the input thread and mixer run above the main thread.
- The jewel gems ship pre-rendered in `assets/gems.bin`; rendering them at
  every launch cost several seconds of both spare cores and could freeze the
  menu's input. A `gems` test keeps the file in step with the renderer.
- The song list is cached in `library.cache`, so the title menu opens with the
  last library at once and the card is checked in the background. Each song
  folder is listed once: on 165 folders the scan went from 2,499 file system
  calls to 841, and a chart load from about 297 calls to 11.
- Start-up textures paint on three cores; highway surfaces are painted when
  first shown; Film grain (Options -> Audio / video sync) can be turned off.

## 0.2

The 0.2 release reworks the menus around a Guitar Hero-style flow, replaces
the gems with rendered jewels, and adds high scores, song previews and a lot of
smoothing. Everything below passes the desktop tests and the Switch cross-build.
The items marked *(hardware)* still need a run on a console.

### Menus and flow
- A title menu: Quickplay, Download songs, Options, Quit.
- Picking a song asks for the instrument (skipped when there's only one), then
  the difficulty. All four difficulties are listed, and the ones the chart
  lacks are greyed out. The game remembers the last part and difficulty.
- Options are split into Gameplay, Audio, Audio / video sync and Controls
  pages. Every row explains itself, adjustable rows show `< >`, and
  calibration has its own rows.
- Pause is a menu: resume, restart, change difficulty, quit. Resuming counts
  3-2-1 over the frozen highway.
- Results offer continue, retry and change difficulty.
- B backs out of every menu, and Minus still works everywhere. B is ignored
  where it's a fret or being tested: during play, the count-in, calibration
  taps, fret rebinding, the controller test and Wii guitar mode.
- Wii guitar mode shows coloured fret buttons in the hints instead of labels.

### Look
- Gems are cut jewels in a gunmetal bezel, ray-marched in 3D once at startup
  on background threads, with soft shadows, ambient occlusion and reflections.
  Star notes are cut stars. Hammer-ons light the flat top white, which reads
  at play size where the old small mark didn't.
- Gems flatten slightly toward the far end of the highway.
- Hits throw orange fire with a shockwave, spark streaks and embers. Perfect
  hits burn bigger with a star glint, and star power burns blue-white. The
  fret buttons flash on a hit, and the strike line pulses with the beat.
- Missing a note of a star phrase turns the rest of it into regular gems.
- Lefty flip mirrors the highway.

### Gameplay and timing
- Hit windows scale with difficulty (+-85 ms on Expert to +-110 ms on Easy),
  and Options -> Gameplay -> Hit window adds Strict and Lenient. The
  perfect/great/good grades scale with the window.
- If a song's hits were consistently early or late, results offer **Fix
  timing**, which moves the audio offset by the median error.
- High scores: best score, stars and full combo per song, part and difficulty
  (`scores.cfg`), shown on the song list, the difficulty screen and results.
- Music and sound-effect volume.
- A timing overlay (Options -> Audio / video sync) shows average and worst
  frame times and audio clock drift.

### Library
- Song previews fade in on the song list from `preview_start_time`, then loop.
- Sort by title, artist or best stars (ZR), and jump between letters with
  left/right. The list opens on the last song played.
- Delete songs from the song list (X), with a confirmation that starts on
  "Keep it" and a guard that only ever deletes inside the songs folder.

### Performance
- Charts, covers and preview audio load on background threads once the cursor
  rests. The main-thread cost of a cursor step fell from 8.2 ms to 0.003 ms,
  and starting a preview from 2-8 ms to under 0.01 ms (desktop measurements).
- A cover texture is no longer destroyed mid-frame, which had stalled the
  renderer for a frame on every step.
- Outlined text draws in one pass instead of up to fourteen, and the highway no
  longer allocates memory every frame.
- On the Switch, buttons are sampled on their own thread about once a
  millisecond, so presses are judged when they arrived, not rounded to the
  frame *(hardware)*.
- MP3s with a Xing/Info header open without reading the whole file
  *(hardware)*.

### Fixes
- MP3s decoded as half-length noise on the Switch: float output was requested
  after libmpg123 had already fixed 16-bit output *(hardware; confirmed with
  desktop libmpg123)*.
- A B press as a song ends or fails no longer skips the results screen; it
  ignores input for its first second.
- Rescanning the library (after a download) no longer leaves it unsorted.
- A damaged `settings.cfg` can no longer trigger undefined integer conversion,
  and `last_song` survives Windows line endings.
- In Wii guitar mode, the guitar's Minus (which arrives as X) no longer opens
  the delete dialog or toggles no-fail.
- Reset all options keeps the remembered song and sort order.
- Success messages show in green rather than error red.

## 0.1

First release: a five-fret highway with Clone Hero song folders, press-to-hit,
strum and Wii guitar modes, star power, rock meter, offset calibration, chart
downloads from Chorus Encore, and the game's own 2000s rock look.
