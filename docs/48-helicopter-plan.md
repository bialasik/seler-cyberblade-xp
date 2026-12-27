# 3DMark 2000 Helicopter High: where the time goes and what is worth doing

27 December 2026 · Tecra 8200 · 1023:9910 rev. 63h · Windows 98 SE · `new` HAL v0.2.6 + original 6.50.6046 · [Polish version](../docs-pl/48-plan-helicopter.md)

**Status:** stage 1 (`dropempty`, section 3a) is written and tested outside games, but not yet installed on the Tecra. Stages 2 and 3 are rejected: the image must stay unchanged (the user's decision, 27 December 2026). All gains come from frames recorded in games and replayed in `FRAMEBENCH`, not from the games themselves.

**Conclusion.** Helicopter High is the slowest 3DMark game test: 99.2 ms per frame, 10.1 fps. The chip is the limit, and about half of its time goes to the pixels of the trees.

- **Worth doing:** skip triangles that cover no pixel. This saves the chip 1.7–3.7% in this test and 8.5% in the GTA III city, without changing the image.
- **Rejected because it changes the image:** drawing the trees with an alpha test instead of blending. It would give 20–24%, but leaf edges become jagged.
- **Nothing larger was found that keeps the image unchanged.** The other ideas tested give at most about 1.5%, slow things down or break the image (section 5).

## 1. What limits this test

A normal `m2kgames.py` run (`ef-c`), 1024×768×16, with the options used on the Tecra:

| Part of the frame | Time |
| --- | --- |
| `Flip` waiting for the chip | 53.4 ms |
| Game (vertex transform, scene) | 34.0 ms |
| `DrawPrimitives2` | 11.8 ms |
| **Total** | **99.2 ms** |

- **The chip is the limit in every second of the test (certain):** `Flip` always waits, from 28 to 78 ms.
- **The CPU is the next limit (certain):** its work averages 45 ms, but reaches 66–75 ms in seconds 3–6. The frame cannot get shorter than that there, however fast the chip is.

## 2. Where the chip time goes

Six recordings of 3–5 consecutive complete frames each. A frame has 24–47 thousand triangles, 430–830 thousand list words and 5–6 screens of pixels. Three frames were replayed in variants, one each from recordings `hh-4`, `hh-5` and `hh-7`.

| Part (frame `hh-5`, 98.2 ms) | Time | How it was measured |
| --- | --- | --- |
| Tree pixels | 53 ms (54%) | trees with a 1×1 scissor: 45.2 ms |
| List fetch and setup of all triangles | 13.5 ms (14%) | whole frame with a 1×1 scissor |
| Terrain, helicopter, smoke, text, Clear | about 32 ms | the rest |

Tree pixels take 66 of 106 ms in `hh-4` and 44 of 92 ms in `hh-7`.

The trees are flat 4444 textures, usually 128×256, drawn with blending, a Z test and fog, but no Z write. After the Z test they cover 2.6–4 screens of pixels, about 40% of them fully transparent. A tree pixel costs about 17 ns, while the chip at its best draws a pixel in 3.8 ns. Turning things off one at a time in `hh-5` shows why:

| Trees | Frame | Difference |
| --- | --- | --- |
| no blending | 80.9 ms | −17.3 |
| no Z test | 85.4 ms | −12.8 |
| no colour write | 87.1 ms | −11.1 |
| no texture | 93.9 ms | −4.3 |
| no fog | 98.3 ms | 0 |

The differences do not add up, because the parts work in parallel. The probable cause of the rest is short spans: about 250 thousand per frame, 12 pixels long on average.

**Correction to [33](33-d3d-plan.md), D0.5.** That recording holds the first 100 KB of lists from every 10 s, and the conclusion was that triangles take 2–3% of chip time. In Helicopter High it is about 14%. That is why empty triangles matter.

## 3. Plan

| Stage | Change | Chip gain | Image | On by default |
| --- | --- | --- | --- | --- |
| 1 | Skip empty triangles (`dropempty`) | −1.7 to −3.4 ms (1.7–3.7%) | unchanged beyond chip noise | yes, puts itself to sleep |
| 2, rejected | Trees with an alpha test instead of blending | −19 to −24 ms (20–24%) | jagged edges | – |
| 3, rejected | Smaller mipmaps (LOD +0.5 or +1) | −5.6 ms at +0.5, −4 to −10 ms at +1 | less sharp | – |

| Frame | Full | Stage 1 | Stage 2 | Stages 1 and 2 | LOD +1 |
| --- | --- | --- | --- | --- | --- |
| `hh-5` | 98.2 | 95.6 | 78.1 | not measured | 90.6 |
| `hh-7` | 92.0 | 88.6 | 73.1 | 69.6 | 87.7 |
| `hh-4` | 106.0 (102.5 with `alphazero`) | 104.2 | 78.4 | 76.6 | 96.4 |

The `alphazero` option happened to be asleep in `hh-4`, so the stage 2 gain there is counted from 102.5 ms.

## 3a. Results of stage 1 (27 December 2026)

Option `[new] dropempty` (`hal/empty.c`). It removes from indexed lists the triangles whose three vertices all lie beyond the same side of the drawing surface, or all lie between two neighbouring pixel centres. In Helicopter almost all of them are off the screen (24–40% of triangles, against 1–3% between pixels). In GTA III and Need for Speed III the second kind prevails.

**Is it safe**

| Check | Result |
| --- | --- |
| `EMPTYTST` u: 690 thousand random triangles that the filter calls empty, sent to the chip; 6 states, 16 and 32 bpp | **0 colour pixels, 0 changes in the Z buffer** |
| Control: triangles just past the filter's limit | they draw, so the test does detect an error |
| Eight replays of the same Helicopter frame, alternating with and without empties (`hh-4`, `hh-5`, `hh-7` twice) | the split by option does not stand out from 34 other splits of the same images |
| Random streams on the Mac (`make -C hal test`) | 200 thousand streams, only empty triangles disappear, all other commands unchanged |

- **The chip never draws two identical frames (certain):** two runs of the same list differ by 150–380 pixels out of 786 thousand, also without blending. That is why the comparison is statistical.
- **Margin:** a vertex closer to a pixel centre than 1/128 counts as lying on it. This costs at most 0.7% of the triangles.
- **The filter does nothing** with wireframe, points, edge antialiasing or scene antialiasing, after a change of target or a state block in the middle of the stream, and in calls that `guard` clips.

**Gain and cost**

| Frame | Triangles, share of empties | Chip | CPU (`TRIBENCH`) |
| --- | --- | --- | --- |
| GTA III, city | 19,513, 27% | 34.1 → **31.2 ms** (−8.5%) | +0.9 ms |
| GTA III, `klatka1` | 10,102, 26% | 45.5 → 44.4 ms (−2.5%) | not measured |
| Helicopter High `hh-5` | 29,404, 26% | 98.2 → 95.6 ms (−2.6%) | +1.2 ms |
| Helicopter High `hh-4` | 26,144, 36% | 106.0 → 104.2 ms (−1.7%) | +0.7 ms |
| Adventure `cap0-6` | 9,459, 17% | 17.6 → 16.9 ms (−4.0%) | +0.4 ms |
| Need for Speed III | 5,181, 18% | 60.6 → 60.1 ms (−0.8%) | +0.3 ms |

GTA III, Adventure and Need for Speed III are replayed with white textures, so the percentages are approximate. The CPU cost in Helicopter was measured on another frame from the same recording.

- **The cost exceeded the plan's threshold of 0.3 ms.** Checking a triangle takes 70–90 ns, and the shorter list pays back only about half. Most of it is reading vertices from memory; a cheaper sieve made the filter at most 20% faster.
- **That is why the option puts itself to sleep**, separately from `opaque` and `alphazero`, with the same gate: it works only when the chip is the limit in most frames and more than about 6% of the triangles are empty. While asleep, it checks again after 128 frames.

**Remaining:** install the driver (Windows restart) and compare the six 3DMark tests, GTA III, Need for Speed III, Carmageddon 2 and Half-Life with and without the option, and the image also in `EMPTYTST k`. **Estimate for Helicopter High:** 10.1 → about 10.3 fps.

## 4. Why stages 2 and 3 were dropped

- **Stage 2:** in `hh-5` it changes 26% of the pixels, and 1.8% of all pixels by more than 32 levels out of 255. Leaf edges are jagged, and thin branches against the sky are sparser.
- **Stage 3:** it blurs every texture.

## 5. What is not worth doing

Frame `hh-5` unless stated otherwise. Differences are relative to 98.2 ms.

| Idea | Result | Why not |
| --- | --- | --- |
| Clipping triangles to the screen | −0.4 ms; combined with stage 1 worse than stage 1 alone (96.7 instead of 95.6) | the new triangles cost as much as they save |
| Z of the opaque parts of the trees first | +29.6 ms | the trees are drawn twice |
| Trees with an alpha test (stage 2) and Z write | 80.7 instead of 78.1 ms | writing Z costs more than it hides |
| Turning off the Z test where nothing is in front | at most about 1–1.5 ms (calculated) | 3–15% of blended pixels qualify, and finding them takes CPU time |
| Higher alpha threshold (3/15) with blending kept | −1.1 ms | small gain for a changed image |
| Nearest-texel filter, no fog for the trees | −0.9 and 0 ms | small gain for a changed image |
| Shared triangle edges | 0 ms | the list is shorter, but the chip gains nothing |
| Dropping the second texture | −0.9 ms | breaks the image |
| Skipping the colour Clear | 0 ms | no gain |
| Z buffer elsewhere in memory | −1.4 ms at addresses like those in the game | textures occupy the space, and memory allocation would have to change |
| A faster triangle loop of our own | already rejected in [46](46-direct3d-plan.md), section 3i | the chip is the limit here, not the CPU |

Two hypotheses from this analysis turned out to be wrong:

- **"80–92% of tree triangles have vertex alpha 0, so they can be skipped".** The frame dropped to 56 ms, but visible trees disappeared. Alpha here comes from the texture alone, and the chip ignores vertex alpha.
- **"`alphazero` sleeps through the first half of the test".** This was caused by the pauses for recording. In a normal run it never sleeps in Helicopter.

## 6. What was not measured

- Any gain in a running game.
- The buffer placement in `FRAMEBENCH`: the start address is taken from [34](34-zplace.md).

## 7. Data

`work/results/3dm/heli-1227/` (outside git): recordings `hh-2.cap`…`hh-7.cap`, card memory `hh.fb`, results `hh-*.txt`, images `hh-5f-00.png` (original), `-04.png` (stage 2) and `-03.png` (LOD +1), and in `skrypty/` the recording script (`helicap.py`) and the variants. The variants are measured by `tools/tecra/nfs3/framerun.py` under the `GPUWD.EXE` watchdog. The three measurements of a variant differ by at most 0.3 ms, and the images of two identical runs by about 200 pixels. The eight replays for the image comparison are in `noise/`, and the frames from other games in `work/results/3dm/empty/`.
