# The animated IMPURE logo

- `reference/`: the Cyberpunk render the sprites are painted after, and a crop of its eye.
- `sheet/`: the sprite sheet's vector layout, the painted 2K sheets (`sprite_sheet_2k.png`, and
  `sprite_sheet_2k_v2.png` with the gauge needle and eye frames added), the sheet maps, the sprites cut
  by their painted silhouette, and the plate patch that merges the eye.
- `page/`: the animation page (`anim.html`) with its rig: `rig.json`, the static plate `bg.png` and the
  moving `layers/`. Serve the folder (`python3 -m http.server`) and open `anim.html`.

How every file here is made, and how to remake it: `tools/logo/README.md`.
