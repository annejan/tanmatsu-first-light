# First Light: notes

## The order (the human, 2026-12-23, 02:46)

"this is a nice start but we need a demo . . steal all you can from previous projects, code wise .. not asset
wise . . make it the best damn demo ever . . and have it done in like .. 8 hours or so". Then: "I'm not near
the computer . . and I think you have mostly controll of the tanmatsu", "homm2 might be doign things" (another
session may use the badge: claim it, short, and release it).

So the one-scene film of 60 s became a demo of 152 s. No commits were asked for in the night. The human
asked for the commit at about 13:15 ("commit all the things plz"), saw the film on the badge at 13:19
("also let's see it") and then asked for the release ("release time .. push to public repo and make PR at
app repo after test of CI build").

## The release (2026-12-23, 14:00)

- Version 1.0.0: the tag `v1.0.0` (commit 54f4a7d) at https://github.com/annejan/tanmatsu-first-light.
  GitHub Actions ran the REUSE check and the release build (`RELEASE=1`) and attached
  `firstlight-tanmatsu.bin` to the release: 667008 bytes, sha256 50f9312f94faeb03.
- That binary on the badge, 13:43, `0 152 0 shot`: the end card's picture, read back from the card, says
  30.0 pictures a second, 0 of 4557 late, the slowest second had 30.0. The app removed `autorun.txt` and
  left for the launcher by itself. A release build has no log, so the card's picture is the proof.
- Pull request 348 at Nicolai-Electronics/app-repository, "Add First Light 1.0.0", with that binary:
  `verify_metadata` and `license/cla` passed, and it was merged at 13:48, three minutes after it opened.
- For the release: `.github/workflows/build.yml`, `REUSE.toml`, `LICENSES/` (moved from
  `port-kit/LICENSES`), `tools/mklicense.sh` (writes `metadata/LICENSE`: MIT and BSD-2-Clause, the two
  licences in the binary), the category `demo` as the other demos in the store.
- The badge: another session had removed First Light from AppFS for room, and the release binary did not
  fit (11 pages needed, 6 free). The human chose that Master of Orion's AppFS copy goes (its copy in
  `/sd/apps` stays; that session was told). The badge now holds the v1.0.0 binary in AppFS and the
  whole package in `/sd/apps/com.annejan.firstlight`. AppFS: 12 pages free.
- The tag came before the badge test, against the skill's order, to test the published binary itself in
  one turn with the badge. The local release build of the same code had only run before the 07:30 fixes.

## The state before the release (2026-12-23, 08:35)

All six parts are at their last version (land v10, sky v7, space v3c, music v6, things v8, platform of
05:02) and their agents have stopped. The badge holds this tree's build (ELF 266fc3957, a debug build:
it has the console, which the unattended runs need). `first-light.mp4` in the project folder is the film
as the PC makes it (not in git). `.snap/` has a copy of the tree from before each merge.

Checked on the badge, with nobody at it: the whole film at 30 pictures a second with no picture late; the
panel's own buffer, read back at 20 times of the film in five runs (9 compared with the PC's pictures by
number, 11 by eye; the new PANO at 76 s is one of the 9: mean difference 2.2 of 255); the `ways` lines; the flight by
script; the film a second time in one start, as after F1 (`twice`); the loading picture and the card. The release
variant: the whole film once. Checked on the PC: the address and undefined-behaviour
sanitizers over the whole film after every merge; the film twice in one process; the flight with keys
held at random.

**Not checked by anybody:**
- **The sound, by a person.** Nobody has heard it. The host's microphone has (08:30, `96 106 60`, 10 s
  at volume 60): from 450 to 3000 Hz the room was 12 to 18 dB louder for the film's ten seconds and for
  no other second of the recording, and the recording's spectrogram matches the song's own from 96 s
  (r = 0.39 with the film's 96 s at 7.7 s of the recording; at every other place under 0.18, median
  -0.01). So the speaker plays the song, at the film's time. How it sounds there is not known: the song
  is measured as a file only (peak 0.991, no clipping, 0.25 s of silence before the drop at 96 s, little
  under 300 Hz that the speaker would lose). The runs at volume 25, 30 and 40 in the night were not
  heard by the microphone (the BSP's volume is in decibels: 60 is soft, 15 is silent).
- **The panel itself, the LEDs and the keyboard's light.** `badge_look` gives a black picture (the camera
  is not aimed at the badge). The pictures above are the panel's buffer, read back from the badge.
- **The keys.** No key was ever pressed: F1, F, Esc, the volume keys and the flight's keys are code that
  was read. What F1 and F start ran by script (`twice`, `fly`); what Esc and the volume keys do did not.
- **A badge with no SD card** (the code goes on without the log).

**A second reader went through what no script can reach** (07:10, an agent that read `main/main.c`, the
port kit and the BSP's input: the keys, the modes, no card, no sound, the way out, the tasks' shared
words). It found no crash, no deadlock and no stuck key. What it found, and what was done:
- F before the whole song is made (the film's first 8 s), then F1: the song's task jumps to the flight's
  music and back, and the synth starts cold at each jump, so the song kept two cuts for the rest of the
  session (one where the task was, one at the day's first beat, 128 s). **Fixed**: the task notes a jump
  (`song_cut`), and the next start of the film has the whole song made once more (`song_again`), as at
  the first start. Run on the badge with `0 3 0 fly+twice`: see 07:37 under the measurements.
- A film that was stopped in the fjord (32 to 48 s) lost the white cut at 32 s the next time (`was` kept
  the fjord's number). **Fixed**: the first part forgets the shot. `aborts.c` in the scratchpad plays the
  film after a stop at nine moments and after two flights: the first film's pictures, but for one pixel
  of one picture (32.03 s, 1 of 63 in green; left).
- C changed the flight's world in every mode and it stayed so: a flight could start in the clouds.
  **Fixed**: a flight starts over the land.
- `leave()` paused the stall detector and then wrote the log's end with no limit: with a card that hangs
  the badge would stay in the app. **Fixed**: the detector stays on (it restarts the badge after 30 s).
- Left: a flight key that is down when F is pressed does nothing until it is pressed again. Headphones
  that go in or out while the app runs keep the other output's volume. `launcher_volume()` takes 75 when
  the launcher never stored a volume, as Nurd and New does; the launcher's own default is 50.

**Weak, and left so:** far cliffs are streaks and houses on slopes are sticks (the land is columns of a
height map); the roads in the dive are beads of points; a sail is two flat triangles; the day's far
boats are a few pixels.

## The film (src/demo.h has the cues; 120 beats a minute, a bar is 2 s)

| s | Cue | Picture | Made by |
|---|---|---|---|
| 0 | | stars, the dark edge of a planet | src/space.c |
| 16 | T_SUN | the sun comes over the planet's edge; the title | src/space.c, the words |
| 26 | T_DIVE | the dive to the night side, ends in white at 32 | src/space.c |
| 32 | T_NIGHT | out of the clouds, down a fjord with lighthouses and lantern boats to a lit town | shot FJORD |
| 48 | T_AURORA | the aurora over a lake with two lantern boats, then over a ridge | shots LAKE, RIDGE |
| 64 | T_RIVERS | rivers of light: down a river, then from high up under the aurora | shots VALLEY, PANO |
| 80 | T_CLOUDS | over a sea of clouds before dawn, balloons that burn on the beat | shot CLOUDS |
| 96 | T_DAWN | the sun comes up over the sea: rays, a sail in the sun's road, the flock | shot SUNRISE |
| 112 | T_BIRDS | along the coast in the first sun: villages, waterfalls, wind turbines, white sails | shot COAST |
| 128 | T_DAY | the day, the camera climbs, the names | shot DAY |
| 144 | T_FADE | the last chord, to black | |
| 152 | T_END | the card with the numbers; F flies | main/ |

## How the work is split (the night of 2026-12-23)

The producer session wrote the frame (`src/demo.h`: the contract between the parts), the director
(`src/demo.c`) and the glow (`src/glow.c`), and merges. Six agents each have a copy of the tree in the
session's scratchpad and one part; they put what works in `deliver/` there:

| Part | Files |
|---|---|
| land | `src/land.c`: speed, smooth near land, `land_hidden`, rivers of light and villages, the sea of clouds, water |
| sky | `src/sky.c`: no bands, the aurora, stars and the Milky Way, dawn, high clouds |
| space | `src/space.c`: stars, the planet, the sun over its edge, the dive |
| music | `src/synth.c`: the synthesizer and the song, `song_at()` for the pictures |
| things | `src/obj.c`: birds, hot-air balloons, lighthouses, wind turbines, sailing boats |
| platform | `main/`, `desktop/`, `tools/`, `metadata/`, `src/words.c`: the words (strokes made by code) on the panel's own 800x480, LEDs, the music rendered ahead, the card, F to fly |

## The director (src/demo.c)

- Nine shots over the land. Each has a way with one shape (`turn()`), and `place()` looks on the map for
  the start and first heading where that way sees what the shot is about (`good()`): water with high land
  beside it, a lake with mountains behind it away from the sun, open sea towards the sun. So another map
  still gives a film. The search works on a map of 128x128 (`small_`).
- VALLEY follows the longest river (`land_river()`), or goes down the steepest way when the land has none.
- The sun of SUNRISE: its height at the shot's start is the height of what stands on the horizon there
  (`sun0`), so it comes out exactly on the drop.
- White at two cuts (T_NIGHT, T_DAWN): `fade` over 1 in the palettes, no pass over the picture.
- At night the land's light is lifted (`amb` times up to 3.2 after `sky_set`): a panel in a lit room shows
  no black on black.
- FJORD (the first night shot) also counts the towns (`land_towns()`): a town that the way reaches when the
  shot ends scores most, so the fjord leads to its lamps and the shot ends low over a lit town.
- VALLEY flies 20 texels over the land and looks at where the river will be in 2.4 s (into the bend), not
  along its heading: low between the slopes the night picture was half dark hillside.
- No corners in a way: the heights are smoothed six times (never under the land), a shot's lowest height
  counts as land before the smoothing, and the nose's limit is a soft one (`nose()`). `trace.c` and
  `jerk.py` in the scratchpad printed each shot's largest change of speed in heading, height and horizon.
- Boats (`boats()`): on open water beside a shot's way where the eye passes them; each sails slowly on,
  over water only (its course is tested 6 s back and 9 s ahead). The eye never flies through one: the
  near sunrise boat crosses the sun's road at 5 texels a second while the eye comes (a sail as large as
  the picture is a flat black shape), the fjord's second boat lies .34 rad left of the way. Sizes: 1,
  sunrise 1.3 and 1.5, round the island 2 (the haze takes a small white sail).
- The credits write themselves one line at a time (1.6 s each): two lines at once were 123 blends and
  3.33 ms a picture on the badge (run of 05:49).
- PANO (72 to 80 s) looks north now, as LAKE and RIDGE do (it took the best of four headings by the land
  alone and looked away from the aurora: dark hills under a dark sky, the plainest eight seconds), and
  the horizon is at a third of the picture, not a fifth: the curtains stand over the rivers of light and
  the aurora lights the land. The same cost on the PC (0.49 to 0.54 ms a picture; before 0.48 to 0.53).
- A boat's course (`course()`): at every 1.5 s of each of its shots, when the boat is within 57 degrees of
  the eye's heading, the map must be sea at the boat, 6 texels to each side and 14 behind it (the wake).
  Before, a day boat sailed 40 s on a course tested for 15, and one crossed a point of the island with its
  wake on the land (the things agent saw it). `onland.c` in the scratchpad counts, for every picture of
  the film, the boats in the picture and those on land: 3158 and 0.
- The two cuts with white (32 s, 96 s): the first picture after the cut had no glow yet (the glow is the
  picture before, and a cut clears it), so it was darker than the second: one dim picture between the
  white and the flash. Now the glow starts full there (`glow_fill()`), the first picture is white, and
  the things are left out of it (they are drawn after the glow and were dark specks). Found by looking
  at nine pictures in a row round every cut, not at one a second.
- The film twice in one process, with a jump from 60 s back to 0 (what F1 does): the second pass has the
  first one's pictures, 1520 of 1520 (`twice.c` in the scratchpad, under the sanitizers).
- The flight with keys held at random (`flyfuzz.c` in the scratchpad, under the sanitizers): 200000
  pictures with four seeds, each key state held up to 20 s, climb, sink, the sun and the look held for
  50 s to reach their limits, steps of 1 ms to 0.1 s, and a picture of the film between flights: no
  report, no black picture. In time on the PC the flight's median picture costs less than the film's at
  100 to 108 s (0.39 against 0.47 ms), but 1 in 100 costs more than the film's slowest (0.65 against
  0.56 ms): in some places the flight will show a picture late on the badge. It has no cuts to keep.
- `demo_ways()` gives each shot's start, a number over the small map, the capes, mills and boats, and the
  land's own `land_sum()`: main prints them as `ways` lines, and a badge must print the PC's lines.
- `tools/map.sh out.png`: the map from above with every shot's way, the capes and the turbines. The boats are yellow.

## Measured on the badge

- 03:07, the first build with the new frame (the old land and sky, the director's first cut), 40 to 100 s:
  32.4 pictures a second; land 13 to 44 ms; `sky_set` 3.0 ms (4.6 with the aurora); glow 1.2 ms on one core
  (3.2 with the rays); ready in 3980 ms; internal RAM 191 KB free, largest block 106 KB; PSRAM 27.5 MB free.
- 03:24, land v1 (tiles of 8x8 bytes, a table of the largest heights to jump over hidden land) and sky v1
  (a table of 16 heights x 33 directions, only the part in view, with a dither), 32 to 152 s: 44 to 61
  pictures a second; land 11.6 to 24.2 ms; `sky_set` 0.2 to 0.5 ms (was 3 to 4.6); glow on both cores 0.7 ms,
  1.3 to 1.8 with the rays; ready in 4065 ms; internal RAM 88 KB free, largest block 63 KB.
- 03:36, all parts for the first time: "24644 bytes did not fit in internal RAM", "internal 21875 free,
  largest 8704", "tpk_audio: Could not start the audio task": the film left without sound. Static arrays are
  internal RAM too: the director had 66 KB of them (tables for the search of the ways), space 46 KB. Since
  then every part has a budget of internal RAM (space 14 KB, sky 20, things 10, land 41, glow 73) and the
  rest is in PSRAM.
- 03:40, land v3 (near land smooth, the sun's road on the water), things v2, 32 to 152 s: 31 to 48 pictures
  a second, land 18 to 29 ms, things 0.2 to 1.8 ms (18 lit balloons), glow 0.7 to 1.9 ms; internal RAM
  60995 free, largest 38912; ready in 4879 ms. Too slow at sunrise for a film locked at 30: land must come
  down to 24 ms at most.
- The laptop's camera shows black (`badge_look`, with and without a fixed exposure): nobody has seen the
  panel this night; all checks are the log's numbers and the PC's pictures.
- 03:50, the platform's new main (a picture at every second refresh, each made for the moment it will show;
  the song made ahead at 22050 Hz into PSRAM and doubled on play; words by the PPA), whole film: 4512
  pictures in 152.0 s, 29.7 a second, 94 late (all in 16 to 32 s: space took 33 to 42 ms; the land part
  held 30.0 in every second, but with 33.0 of 33.3 ms used at the sunrise), the words at most 3.35 ms a
  picture on the panel's task, music 0 gaps (the whole song is made in the film's first 8 s: it takes 94 % of a core for 13 s; an earlier note here said 45 s), internal RAM
  100 KB free after the start, 98.7 KB at the least.
- `HOT` code is internal RAM too (IRAM): 61 KB over all parts at 03:59 (`.iram1.*` in
  `build/tanmatsu/application.map`: space 13.5, synth 12.0, things 15.1, sky 8.5, land 6.7, glow 3.3).
- The microphone of this PC hears nothing of the badge at volume 25 and 40 (the level stays at -53 dBFS, no
  beat in any band): the sound was never heard by anybody this night. What is known: the audio task runs,
  the callback takes the samples in time, the same kit's sound works in other apps.
- The badge is one, and the six agents and the producer are one session for the MCP server's claim: at 04:02
  an agent installed its build over the producer's while the producer's film played. Since then:
  `scratchpad/badge.sh take NAME` (a lock made with mkdir) before any badge call, `give NAME` after.
- 04:16, land v4 in the whole film: 4519 pictures in 152.0 s, 78 late, all of them in 20 to 32 s (space);
  the land part 30.0 in every second, the worst second 26.0 of 33.3 ms (104 s); land 15 to 21.5 ms.
- 04:25, **the badge did not play the PC's film.** A line in both logs with where each shot begins
  (`demo_ways()`, "ways ...") showed the valley and the panorama at other places on the badge, another hash
  of the director's small map, and a river of 0 points. Cause: `rivers()` in land.c asked `plat_big` for
  5.5 MB of work room, got NULL and returned without a word; the new main had taken the song's 13.4 MB of
  PSRAM before `demo_init()`. With the old main (23.8 MB free) it had always fitted, so every badge run of
  the land agent was right and every run of the whole film since 03:50 had a land without rivers and lamps.
- 04:33, space v2 (the dive is a ride down to a night coast), 0 to 34 s: 30.0 pictures a second in every
  second, 1 late; space 8.4 to 11.2 ms before the sun, 16 to 19.7 ms with it, 18.2 to 21.9 ms in the dive
  (v1: 33 to 48 ms). With land v4 (04:16) every second of the film now fits in 33.3 ms: the largest is
  26.0 ms.
- 04:40, land v6 (its start takes 7.7 MB of PSRAM at the peak, was 18.1; a failed request makes it fail;
  the map is the same to the last bit on PC and badge: its making is compiled without fast-math and without
  joined multiply-adds) and space v2, **the whole film: 4558 pictures in 152.0 s, 30.0 a second in every
  second, 1 late, the slowest picture 26.9 ms, the worst second 26.4 ms (104 s)**; music 0 gaps; internal
  RAM 107 KB free, PSRAM 6.9 MB free; ready in 5.6 s. The land agent's run of the same tree gave the PC's
  `ways` line character for character and `land_sum()` b531a44a on both.
- 04:46, the same film with eight of the panel's pictures kept (`0 152 0 shot 20,41,50,76,94,100,120,140`):
  0 late. The pictures are the PC's pictures of the same moments (mean difference 0.8 to 4.5 of 255, from
  the 1/30 s between the two clocks): the badge shows what `tools/sheet.sh` shows.
- 04:53, **a mistake with sound at night**: the land agent's helper started a second build without a new
  `autorun.txt` (the app removes the file when it reads it), so the film played with sound at volume 67
  for about 45 s until the helper stopped it with `badge_recover`. Rule since then: upload `autorun.txt`
  before every start, and look at it with `fs_stat`.
- 05:07, the new night shots (the fjord to a town, the valley from higher) and land v7 (houses with
  colours by day, steady far lamps): 4557 pictures, 30.0 a second in every second, 0 late, the worst second
  26.7 ms (104 s), land at most 22.9 ms (80 s). Four of the panel's pictures looked at: as on the PC.
- 05:16, space v3a (the dive's lamps are the film's own towns with roads between them) and land v8 (a
  shorter start), 0 to 40 s: 30.0 in every second, 0 late; space at most 24.4 ms (28 s, was 21.9).
- 05:32, land v10 (waterfalls; `land_sum()` is 09493431 now) and space v3b (the film's own coast under the
  dive, clouds with form), 0 to 40 s: **ready in 4850 ms** (5588 at 04:40); 30.0 in every second, 0 late;
  the dive 22.3 to 26.1 ms a second (30 s), the slowest picture 30.4 ms: at its limit.
- 05:49, boats (things v7), the whole film with 8 panel pictures (ELF 956319ef0): 4557 pictures, 30.0 a
  second, **0 late**; the worst second 27.4 ms (104 s; 26.7 before the boats); ready in 4894 ms; ways badge
  = PC; the badge's pictures at 30, 52, 104 and 116 s are the PC's. The boats cost `things` 0.6 to 1.6 ms a
  picture in every second of a shot that has one, also where a boat is 10 pixels (PC times 75 would be
  0.08): asked the things agent for a cheap small boat. One second at 29.9 (138 s: the credits, 3.33 ms of
  words; now one line at a time).
- 06:08, space v3c (the lamps' list on both cores, cloud shadows and the sun on the water at the day's edge;
  ELF 331b03b02), 0 to 40 s: 30.0 in every second, 0 late; the dive 20.3 to 22.7 ms a second (v3b: 22.3 to
  26.1), the slowest picture 24.5 ms (30.4); ready in 4924 ms; internal RAM 101 KB free; ways badge = PC.
- 06:14, things v8 (a small boat takes a short way; the boat's code is 9.5 KB and not 17.3) with space v3c,
  the whole film with 8 panel pictures (ELF 8600aaa53): 4557 pictures, 30.0 in every second, **0 late**; the
  worst second 27.4 ms (104 s: land 21.7, things 2.0); `things` in shots with boats: v6 without boats / v7 /
  v8: sunrise 96 to 101 s 0.3 / 1.0 / 0.5, day 1.3 / 1.9 to 2.5 / 1.4 to 2.2, coast at 115 s 1.9 / 3.5 /
  2.9; ready in 4943 ms; internal RAM 101 KB free; ways badge = PC; the badge's pictures at 21, 44 and 142 s
  are right. One picture took 37.0 ms (not late: the panel has pictures ahead); main now logs at which
  second. `badge_look` during this run: the camera gives a black picture (not aimed at the badge).
- 06:26, things v8s (the other kinds' code built for size; all pictures the same): no gain (`things` +0.007
  ms in the mean), so v8 stays. Without the test's screenshots the film's slowest picture is 27.6 ms (the 37
  ms pictures of 05:49 and 06:14 were the copy of the panel's picture for `shot`).
- 06:33, the boats' courses tested (ELF 2b386775d), the whole film: 4557 pictures, 30.0 in every second, 0
  late, the worst second 27.4 ms (104 s), the slowest picture 27.6 ms at 104.54 s, ready in 4923 ms, music 0
  gaps, internal RAM 101 KB free (99 at the least), PSRAM 8.0 MB free, the app 786 KB; ways badge = PC.
- 06:37, `140 152 0 fly+shot`: the flight by script on the badge: 589 pictures in 20 s, 30.0 in every second
  but the one in which `fly.raw` went to the card (18.7), 0 late, 19 to 25 ms a picture; the picture is right
  (the coast, two sails, the keys' help).
- 06:42, the white cuts with a full glow (ELF 59d355adc), the whole film: 4557 pictures, 30.0 in every
  second, 0 late, the worst second 27.4 ms, the slowest picture 28.4 ms at 104.55 s; ways badge = PC.
- 06:50, **the last build** (ELF 57112d834: PANO under the aurora), the whole film: 4558 pictures, 30.0 in
  every second, 0 late, the worst second 27.4 ms (104 s), the slowest picture 27.7 ms at 103.54 s; the new
  PANO 23.4 to 24.5 ms (the old one 18.8 to 23.8); ready in 4899 ms; music 0 gaps; internal RAM 101 KB
  free (99 at the least); PSRAM 8.0 MB free; the app 787 KB; ways badge = PC.
- 06:57, **the build on the badge** (ELF 5cd18982b: the same film, and the word `twice` in autorun.txt),
  `140 152 0 twice`: 12 s of film, then the whole film in the same start, as after F1: 4557 pictures,
  30.0 in every second, 0 late, the worst second 27.4 ms, the slowest picture 27.5 ms at 104.04 s, music
  0 gaps; no second differs more than 0.6 ms from the run before. The replay was never run on the badge
  before this.
- 07:02, the release variant (`make build DEVICE=tanmatsu RELEASE=1`: no log, no console; ELF 2f72e022d,
  651 KB), built and run for the first time, `0 152 0 shot`: it has no log, so the card's picture
  (`card.raw`) is the proof: 30.0 pictures a second, 0 of 4557 late, the slowest second 30.0; it read and
  removed autorun.txt and left for the launcher. The debug build went back on the badge after it.
  The release variant was built again after the fixes of 07:30 (it is the tree's), and not run again.
- 07:33, the fixes after the second reader (ELF 266fc3957), `0 10 0 fly+twice`: the flight at 10 s came
  after the song was whole (143 s ahead at 8 s), so no jump: film, flight and film with 0 late.
- 07:37, **the build on the badge** (ELF 266fc3957), `0 3 0 fly+twice`: 3 s of film, the flight (the
  song's task jumps: 2.0 s ahead at its start), then the film: `The song has a cut (its task had to
  jump): it is made once more`, the song 8 s ahead a second later and whole after 10 s, while the film
  plays: 4557 pictures, 30.0 in every second, 0 late, music 0 gaps and 0 hurries, the slowest picture
  28.3 ms at 104.55 s. Flight: 601 pictures in 20 s, 0 late, the slowest 26.5 ms. ways badge = PC.
- 08:30, the one run with sound, `96 106 60`: 300 pictures, 0 late, music 0 gaps; the microphone's
  recording against the song: see "The sound, by a person" above. `badge_listen` gives a level and one
  frequency a second, which was not enough (the level stayed at the room's, -60 dBFS: the room's hum at
  100 Hz is louder than the badge); the proof is the band from 450 Hz and the spectrogram's match.
- The old synth (8 saws, sines, an echo, 44100 Hz): 10.9 % of a core. Its 152 s take 0.08 s on the PC: 200
  times. So the music is rendered ahead at 22050 Hz into PSRAM (13.4 MB) while the first part leaves the
  cores free, and doubled when it plays.

## Decisions

- The land stays a height map drawn in columns. Triangles are back for the things in the air (from Fold and
  Shatter's `city.c`): the human asked to take all the code that helps.
- No data files: the letters are strokes made by code too.
- The names on the screen are the producer's guess ("MADE BY ANNE JAN BROUWER WITH CLAUDE", greetings to
  badge.team, Nicolai Electronics, NURDspace and deFEEST): for the human to change, `words()` in `src/demo.c`.

## Lessons for the skill

- A speaker check with nobody there: `badge_listen`'s level per second can stay at the room's while the
  badge plays (a hum at 100 Hz was louder than the badge at volume 60). Take its WAV, compare the energy
  from 450 to 3000 Hz with a recording of the room alone, and match its spectrogram against the app's
  own sound over all lags: one sharp peak at the right time is the proof (here r = 0.39 against 0.18 for
  every other lag). Source: this project, 2026-12-23 08:30. Badge: yes. Belongs in: tanmatsu
  `references/unattended.md`.

- An app that removes its trigger file (`autorun.txt`) when it reads it plays as for a human at the next
  start: with sound. In a run with two starts, upload the file before each one and check it with
  `fs_stat`. Source: this project, 04:53, the film played 45 s at volume 67 at night. Badge: yes.
  Belongs in `tanmatsu` `references/unattended.md`.
- A map made with `-ffast-math` is not the same on the PC and on the badge: the compiler reorders sums,
  and the P4 joins a multiplication and an addition into one instruction. For code whose result must be
  the same everywhere: `#pragma GCC optimize("no-fast-math", "no-math-errno", "fp-contract=off")` over
  that part. GCC 15.2 for the P4 stops with an internal error when an `always_inline` function compiled
  with fast-math is put into a function under that pragma: give that part its own copy. Source: land.c of
  this project (v6). Badge: yes. Belongs in `port-game` `references/performance.md`.

- To forecast the badge's time of code that runs on both cores, count instructions on the PC in a build
  where the "both cores" call runs its two halves one after the other on one thread: the forecast is
  (work outside that call) + (work inside it) / 2, times 3.6 to 4.2 ms for a million instructions here.
  It was right to within 0.5 ms for six seconds of the dive (v3c). callgrind with
  `--toggle-collect=<function>` counts only the thread that entered the function, so with worker threads
  it gives one core's share and looks like a gain that is not there (the v3b forecast was 24.5 ms, the
  badge said 26.1 with a picture of 30.4). Source: space.c v3b and v3c, runs of 05:32 and 06:08. Badge:
  yes. Belongs in `port-game` `references/performance.md`.
- PC time times a fixed number (75 here for pixel code) is wrong for small drawing jobs: a boat of 10
  pixels cost 0.001 ms on the PC and 0.15 to 0.3 ms on the badge (calls into the land's tables in PSRAM
  for each boat and picture). Measure a new thing on the badge before the film is planned round it.
  Source: obj.c v7, run of 05:49. Badge: yes. Belongs in `port-game` `references/performance.md`.
- A voxel-space landscape (a 1024x1024 map of 16 bits in PSRAM with two smaller levels, 400 columns of up to 400 steps, strips of 16 columns made in internal RAM by both cores) draws 400x240 at 20 to 47 pictures a second. Source: src/land.c of the first film, its run of 02:34. Badge: yes. Belongs: display.md.
- `console_read` in the same message as `app_start` sees nothing: the P4's tty goes away when the app starts and comes back a few seconds later. Call it a few seconds after, and with a window under 60 s (a call of 80 s was stopped by the tool, and the text it had read came back in the error). tpk_sdlog writes each line to the card and to the console (debug build; `sdkconfigs/release` has no console). My first note here ("nothing on the USB console") was wrong: I had called it too early. Source: runs of 03:07 and 03:50. Badge: yes. Belongs: tanmatsu references/unattended.md.
- DSP code (floats, a sample at a time) runs about 200 times slower on the badge than on a 2025 laptop: 0.08 s for 152 s of a small synth on the PC, 10.9 % of a core on the badge. Pixel code is 70 to 75 times. Source: src/synth.c of the first film, log of 03:07. Badge: yes. Belongs: port-game audio.md.
- Static arrays of an app are internal RAM on the badge, like `MALLOC_CAP_INTERNAL` heap: 130 KB of tables in `static` arrays (six files, each "only a few KB") left 21 KB of internal RAM and the audio task could not be made. Count them with `riscv32-esp-elf-nm -S --size-sort -l app.elf` (types b, B, d, D) and give each part a budget. Source: the run of 03:36, log in this file's "Measured" section. Badge: yes. Belongs: port-game storage-memory.md.
- A badge claim of the MCP server belongs to the session: sub-agents of one session share it, so one agent's `badge_release` frees the claim another agent of that session works under, and `badge_claim` does not keep them apart. Seen at 03:39: the producer's claim was gone between its install and its upload. Agents of one session must look at `badge_status` and take turns by the holder's name. Badge: yes. Belongs: port-game shared-badge.md.
- A voxel-space landscape gets smooth near the eye (height and colour between four texels for the first 100 texels) for about 35 % more land time; with a table of the largest heights in tiles of 8x8 to jump over hidden land, 400x240 costs 18 to 29 ms on both cores. Source: src/land.c, runs of 03:24 and 03:40. Badge: yes. Belongs: display.md.
- Log on the badge what the PC logs, and compare the two lines as text: a line with the result of every search or generator at the start (where each camera way begins, a hash of the map, how many rivers). Numbers of speed say nothing about whether the badge shows the same picture as the PC: at 04:25 that line showed that the badge's land had had no rivers for 35 minutes (an allocation of work room in PSRAM failed and the code went on without). Source: log of 04:25 in this file. Badge: yes. Belongs: tanmatsu references/unattended.md.
- A part that takes work room at the start must fail loudly when it gets NULL, and the app's allocator must log each NULL with the size asked and what was free: "if (!p) return;" in a generator gives a wrong picture and no message. Count the peak of PSRAM during the start, not only what is free after it: the peak here was 5.5 MB over the end state. Source: land.c `rivers()`, 04:25. Badge: yes. Belongs: port-game storage-memory.md.
