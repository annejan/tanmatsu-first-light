# First Light, on the Tanmatsu

A demo of two and a half minutes for the Tanmatsu badge (ESP32-P4: two cores at 360 MHz, no GPU). It
begins in orbit over the dark side of a planet, where the sun comes over the edge. Then it falls
through the clouds into the night: down a fjord to a town with a lighthouse, an aurora over a lake
with lantern boats, rivers of light that run down the valleys. Before dawn hot-air balloons burn over
a sea of clouds, on the beat. Then the sun comes up over the sea with a sail in its road of light, a
flock of birds crosses it, and the day begins.

| | |
|---|---|
| ![The title: the sun comes over the planet's edge](docs/title.png) | ![The dive: the towns of the night side](docs/dive.png) |
| ![A town at the end of a fjord, a lighthouse](docs/town.png) | ![The aurora over a lake, two lantern boats](docs/aurora.png) |
| ![Balloons over a sea of clouds before dawn](docs/balloons.png) | ![Sunrise: a sail in the sun's road](docs/sunrise.png) |
| ![The coast in the first sun](docs/coast.png) | ![The day, with the names](docs/day.png) |

Pictures made on a PC by the same code, as the panel shows them (`tools/stills.sh`).

The app has no data files. The badge makes all of it from code when it starts: the land and its
rivers from noise, the sky from the sun's height, the letters from strokes, the music from a small
synthesizer.

| Seconds | Picture |
|---|---|
| 0 | stars, the Milky Way, the dark edge of a planet with the lamps of its towns |
| 16 | the sun comes over the edge; the title |
| 26 | the dive to the night side: the same coast and towns that the film then flies over |
| 32 | down a fjord at night to a lit town: lighthouses, lantern boats |
| 48 | the aurora over a lake, then over a ridge |
| 64 | rivers of light: down a river to the sea, then from high up, under the aurora |
| 80 | over a sea of clouds before dawn, balloons |
| 96 | sunrise over the sea, the sun's road on the water, a sail, birds |
| 112 | along the coast in the first sun: villages, waterfalls, wind turbines, sails |
| 128 | the day, from high up; the names |
| 152 | the end; after it one can fly over the land oneself |

## Install

Version 1.0.0 is `firstlight-tanmatsu.bin` on the
[releases page](https://github.com/annejan/tanmatsu-first-light/releases): the build that GitHub
Actions made from the tag `v1.0.0`. Put it on the badge with
`badgelink.sh appfs upload com.annejan.firstlight "First Light" 1 firstlight-tanmatsu.bin`. It is also
in the badge's app store
([pull request 348](https://github.com/Nicolai-Electronics/app-repository/pull/348), merged).

## Build and run

- `make install DEVICE=tanmatsu`, then `make run DEVICE=tanmatsu`: build it (ESP-IDF v6.0.2) and put
  it on the badge over BadgeLink. With `RELEASE=1` the build has no log and no console.
- `make -C desktop`: the same drawing and music code on a PC.
  - `desktop/light 30 out.raw [FROM TO]` writes the pictures (raw RGB565, 400x240).
  - `desktop/light large 30 out.raw [FROM TO]` writes them as the panel shows them (800x480, with the words).
  - `desktop/light wav out.wav` writes the music.
- `tools/video.sh out.mp4`: the whole film as a video with its music.
- `tools/sheet.sh FROM TO COUNT out.png [COLUMNS]`: a sheet of pictures from the film.
- `tools/map.sh out.png`: the map from above with the camera's ways.

A run with nobody at the badge: put a line `FROM TO VOLUME` in `/sd/firstlight/autorun.txt`, for
example `0 152 0`. The app plays that part of the film at that volume, writes its numbers to the log
and leaves for the launcher. It removes the file when it reads it, so the next start is a normal one.
A fourth word asks for more: `shot 30,52,104` copies the panel's picture at those seconds to the card
(`tools/shot.sh IN.raw OUT.png` makes a PNG of one), `fly` flies by itself after the film, `twice`
plays the whole film after that part, as F1 does (`fly+twice`: the part, the flight, then the film).

## Keys

| Key | What it does |
|---|---|
| F1 (the red cross) | play the film again |
| F | fly over the land oneself, at any time; F or Esc goes back to the card |
| the volume keys | louder and softer |
| Space | on the card: play the film again |
| Esc | back to the launcher (from the flight: to the card) |

In flight: the arrows turn, climb and sink; W and S change the speed; E and Q look up and down; N and
M move the sun; C changes between the land and the sea of clouds.

After the film a card shows how fast it ran. The same numbers go to `/sd/firstlight/log.txt`.

## Measured on the badge

The app counts while it plays and writes the numbers to `/sd/firstlight/log.txt`; the card at the end
shows them. A run of the whole film (2026-12-23, a debug build, volume 0):

| What | Number |
|---|---|
| Pictures | 4557 in 152 s: 30.0 in every second, none late |
| The slowest second | 27.4 ms a picture of the 33.3 there are (the sunrise, at 104 s); the slowest picture 28.3 ms |
| From the start to the first picture | 4.9 s: the map, its rivers and towns, the tables, the first of the song |
| Music | rendered ahead into PSRAM while the film plays; 0 times no sound was ready |
| Played again (F1) | the same: none late, no second more than 0.6 ms slower or faster |
| Internal RAM free | 101 KB |
| The app | 787 KB, no other files; 651 KB as a release build |
| Release 1.0.0, the binary from GitHub Actions | the whole film at 30.0 pictures a second, none of 4557 late |

The badge's own pictures (`shot` in `autorun.txt` writes the panel's buffer to the card) are the PC's.
The log also has a line for every search at the start (`ways`): where each shot begins, a number over
the map. A badge must print the PC's lines; that is how a badge that had made another map was found.

## How it is made

A picture is 400x240 and the badge's PPA scales it to the panel's 800x480; the words are drawn at the
panel's own size over it. Every file in `src/` is one part, and `src/demo.h` is what they share.

- `src/land.c`: the map (1024x1024: heights, the kind of ground, how each place faces the sun) with
  its rivers, waterfalls and villages, and its drawing: each column of the picture goes away from the eye over
  the map (a "voxel space" landscape). Both cores make strips of 16 columns in internal RAM. A table of
  the largest heights lets a column jump over land it cannot see; near the eye heights and colours are
  taken between the map's points. Water mirrors the sky and the far shore. A second map is the sea of
  clouds.
- `src/sky.c`: the sky's colours for each picture from the sun's height, with a dither, and in it
  stars, the Milky Way, shooting stars, the aurora's curtains, high clouds, the sun.
- `src/space.c`: the first part: stars, the planet with its air, the sun's glare, and the dive: under it
  lies the film's own land, with its towns as points of light and roads between them.
- `src/obj.c`: things in the air, on the land and on the water: birds, balloons, lighthouses, wind
  turbines, sailing boats with their picture in the water. No models: each is a few shapes with soft edges.
- `src/glow.c`: the bright parts of one picture are blurred at a quarter of its size and added to the
  next, with rays away from the sun.
- `src/words.c`: a typeface of strokes and its drawing.
- `src/synth.c`: the synthesizer and the song.
- `src/demo.c`: the director: nine shots over the land. Each shot's way has a shape, and at the start
  the code looks on the map for the place where that way sees what the shot is about (a lake with
  mountains behind it away from the sun, open sea towards the sun, the longest river, a fjord that
  leads to a town). It also places the lighthouses, the boats, the balloons and the flock, and sets the
  sun, the lights and the words.
- `main/`: the badge's side: the panel, the sound, the keys, the LEDs.
- `desktop/`: the PC's side.

Some of the code comes from earlier demos for this badge: the glow and the way both cores share the
work from Fold and Shatter, the words on the panel's own size from Nurd and New.

`NOTES.md` has the state of the work, what was measured on the badge and what was decided.

## Licence

| Part | Licence |
|---|---|
| The demo: `src/`, `main/`, `desktop/`, the stills in `docs/`, the icons | MIT |
| The build files and the tools | CC0-1.0 |
| `port-kit/`, a copy of [tanmatsu-port-kit](https://github.com/annejan/tanmatsu-port-kit) | MIT, BSD-2-Clause, or Unlicense OR CC0-1.0, as each file's header says |

The app as it is built holds MIT and BSD-2-Clause code; `metadata/LICENSE` has both texts and goes
with the binary (`tools/mklicense.sh` writes it). `reuse lint` checks that every file names its
licence.
