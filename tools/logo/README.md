# The animated IMPURE logo

How the animated logo in `art/logo/` is made: a vector construction says what every part is and
how it moves, Nano Banana paints the parts as one sprite sheet, and a rig drives them on a canvas
page. The art is in `art/logo/`; everything that makes it is here.

| what | where |
|---|---|
| the vector construction (every part's shape and metadata) | `construction/c18_parts.json`, built by `construct.py` |
| construction units → logo pixels (1376 × 768) | `construction/xform.json`: px = unit × `a` + (`bx`, `by`) |
| the style reference | `art/logo/reference/cyberpunk_render.jpg` |
| the sprite sheet layout, the painted sheet and its map | `art/logo/sheet/` |
| the animation page and its rig | `art/logo/page/` |
| the prompts sent | `prompts/` |

Run the Python with the shared venv (`.venv-undither/bin/python`); it needs shapely, numpy, OpenCV,
Pillow and scipy. Paintings are made with `pixel-forge` in its own session (`-s impure-logo`); the
repository's `pixel-forge.md` defaults (Pro, 4K) are for the HUD kit, so the commands below name the
model and size they need.

## 1. The construction

`construct.py <out>` builds the logo as named parts (`<out>_parts.json`): the six letters and the
PATCH plate; the machine (boiler, gauge, steam hose, cylinder, piston rod, crosshead, conrod, crank
pin, crank rod, flywheel and seven gears); the organism (heart, knot, tendrils, veins, pustules). Each
part carries its geometry, z-order and the metadata the animation runs on: gear centres, tooth counts
and speed ratios, the crank pin, the rod ends, the cylinder axis, tendril paths and widths. With its
default seed it rebuilds `construction/c18_parts.json` byte for byte. `mech.py`, `styles.py`,
`wordmark.py` and `layouts.py` are its building blocks.

**The construction is the source of truth.** Every painted sprite is placed and cut by its vector
shape, and every motion comes from the metadata, so a repainted sheet drops straight into the rig.

## 2. The sprite sheet layout

```
python tools/logo/sprite_sheet.py tools/logo/construction/c18_parts.json art/logo/sheet 2048
```

Packs the 29 sprites' vector shapes, white on black, at **one shared scale** (4 px per unit, the
largest that fits) into a 2048 × 2048 sheet, so every sprite has the same detail density. Writes
`sheet.png` (sent to the model), `sheet_labelled.png` (for review only: the model copies labels into
its painting) and `sheet.json` (each sprite's cell, scale and construction origin).

## 3. Painting the sheet

```
pixel-forge gen -s impure-logo -f tools/logo/prompts/sprite_sheet.txt \
    --ref art/logo/reference/cyberpunk_render.jpg:style --ref art/logo/sheet/sheet.png:layout --size 2K
```

`prompts/sprite_sheet.txt` names what each group of shapes is and its material, and says to keep
every edge. **Nano Banana 2.1, not Pro:** both kept every sprite in its cell, but Pro filled the
sheet's empty band with copies of sprites that were never in the layout (13 % of its paint fell
outside the shapes, against 0.9 % for 2.1). Both straighten small notches; cutting by the vector puts
them back.

One sprite came out the wrong material (the tendril beside the E painted as a steel hose); a masked
edit repaints just that one, and a masked edit keeps everything outside its mask:

```
pixel-forge edit -s impure-logo <sheet node> -f tools/logo/prompts/sheet_fix_tendril.txt \
    --mask art/logo/sheet/mask_tendril_over_e.png --feather 3 --size 2K
```

The result is `art/logo/sheet/sprite_sheet_2k.png`.

## 4. Adding sprites: the gauge needle and the eye

```
python tools/logo/sheet_add.py tools/logo/construction/c18_parts.json art/logo/sheet/sheet.json \
    art/logo/sheet/sprite_sheet_2k.png art/logo/sheet
```

Lays new sprites into the sheet's empty band at 2.5 × the sheet scale: the gauge face without its
needle, the needle alone (pointing up), and the badge's eye in three frames (open, half, closed) that
share one outline. Writes `layout_new.png`, `edit_source.png` (the sheet with the new silhouettes
pasted in), `mask_new.png` and `sheet_v2.json`. One masked edit paints the band only:

```
pixel-forge import -s impure-logo art/logo/sheet/edit_source.png
pixel-forge edit -s impure-logo <imported node> -f tools/logo/prompts/sheet_add_new.txt \
    --mask art/logo/sheet/mask_new.png --feather 3 --ref art/logo/reference/eye_crop.png:style --size 2K
```

The result is `art/logo/sheet/sprite_sheet_2k_v2.png` (outside the band it matches the first sheet to
compression noise). **The model paints past the outlines of shapes it reads as objects**: the gauge's
chrome bezel outside the disc, flesh around the eye's almond. So these sprites are cut by their
painted silhouette, not the vector, and fitted to the logo:

```
python tools/logo/sheet_cut_new.py art/logo/sheet/sprite_sheet_2k_v2.png art/logo/sheet/sheet_v2.json \
    tools/logo/construction/c18_parts.json tools/logo/construction/xform.json art/logo/page/bg.png art/logo/sheet
```

It keys each sprite off the flat black (largest component, holes filled so the pupil stays) into
`cut_<name>.png` and writes its fit into `sheet_v2.json` (which `sheet_add.py` rewrites without the
fits, so run this after it every time): the gauge face's bezel sized to the gauge
radius, the needle's hub on the gauge centre with its tip on the tick ring, the eye frames placed by
their cell (one placement for all three, so a blink is a frame swap).

## 5. The rig

```
python tools/logo/sheet_rig.py art/logo/sheet/sprite_sheet_2k_v2.png art/logo/sheet/sheet_v2.json \
    tools/logo/construction/c18_parts.json tools/logo/construction/xform.json art/logo/page 2
```

Builds the rig at twice the logo frame, 2752 × 1536. Each sheet sprite is warped from the sheet to
its place and cut by its own vector silhouette, with a thin dark rim baked around it (the outline the
construction draws between parts). The static sprites (letters, plate, boiler, gauge, hose, cylinder)
are composited into `bg.png`, transparent wherever no sprite covers; the moving ones become `layers/*.png`, each with the
driver that moves it, in `rig.json`:

- **Gears and flywheel** turn at their tooth ratios from the crank gear.
- **Piston train**: a crank pin on the crank gear drives the conrod, crosshead and piston rod as an
  exact slider-crank. The animation's crank radius is 7 units, not the construction's 10.5, which
  would run the crosshead into the gear. The piston rod is tiled out under the cylinder for the stroke.
- **Crank rod**: pinned to the flywheel's rim; the pin half telescopes through the knuckle, the half
  under the heart swings about its hidden end and carries its tendril.
- **Gauge needle and steam** follow one boiler pressure curve per crank turn: it builds over the first
  three quarters (the needle climbs into the red) and falls back over the rest. The chimney smokes
  constantly, each puff denser and bigger with the pressure it left at; a wind of slowly varying
  strength carries all steam to the right. The puffs are drawn procedurally: the sheet has none.
- **Eye**: three layers, one per frame; a blink (half, closed, half) at fixed times in each 8 s.
- **Heart and knot** breathe; veins and pustules glow additively.
- **Tendrils** (the knot's four, and the thorny one beside the R) are strip meshes skinned on their
  construction paths (`strands.py`): each is cut out of its sprite as 14 segments, and its centreline
  is bent each frame and the strip redrawn through it. The knot's sway a little and curl gently, all
  in one phase so they never touch; the branch rides on its parent. The one beside the R is drawn under
  the heart, rigid along its first half, and its outer half curls in and unrolls.

`check_strands.py <rigdir>` tests the whole loop every 0.05 s and fails if two of the knot's tendrils
touch anywhere they are apart at rest. Run it after changing their amplitudes.

### Merging the eye into the plate

The eye is set into the plate by repainting the plate around it. With the rig built once:

```
python tools/logo/eye_patch.py art/logo/page art/logo/sheet/sheet_v2.json tools/logo/construction/xform.json art/logo/sheet
pixel-forge import -s impure-logo art/logo/sheet/eye_patch_source.png
pixel-forge edit -s impure-logo <imported node> -f tools/logo/prompts/eye_merge.txt \
    --mask art/logo/sheet/eye_patch_mask.png --feather 6 --ref art/logo/reference/eye_crop.png:style
```

`eye_patch.py` crops the plate with the open eye on it, enlarges it to 1376 px wide and writes a ring
mask: the eye's silhouette grown by 7 units, minus its opening. The model tears the metal open
around the eye and leaves the opening alone. Save the result as `art/logo/sheet/eye_patch_1k.png`
and run `sheet_rig.py` again: it lays the patch onto the plate through the ring and trims the blink
frames to the opening, so the blink happens inside the torn rim.

## 6. The page and the video

`art/logo/page/anim.html` runs the same drivers on a canvas: play and pause, speed, plate only,
re-rendered parts only, pivots, real size or fit to the page width, and the backdrop. The canvas stays
transparent and the backdrop is the CSS background of the element behind it: `rig.json`'s `backdrop` colour (the logo's own
black), any other colour, a chosen image, or the images an optional `backdrops.json` beside the page
lists (`[{"name", "file"}]`). It fetches `rig.json`, so
serve the folder (`python3 -m http.server` in `art/logo/page/`) rather than opening the file.

`animate.py <rigdir> <out.mp4 | frames dir> [seconds] [fps] [--frames t,...] [--backdrop #rrggbb]` is
the page's twin in Python, for video and checks; a render is flattened on one colour. `LOOP_TURNS=2` renders one seamless 8 s loop: two crank turns put every
gear tooth back in place, the flywheel turns once, every other period divides the loop, and the last
0.6 s crossfade into the first. Encode a GIF from the frames with ffmpeg's palette filters.

## What does not work

- **Painting each letter from its vector with Pro** thickens the strokes and invents serifs, however
  the prompt is worded.
- **Cutting the parts out of one finished render** leaves the model's shadows and shapes behind
  where moving parts are removed; inpainting them away reads as smudges.
