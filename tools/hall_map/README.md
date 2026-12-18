# The Ranked Room map

The walk view of the Ranked Room (ZL / M in the room): a pixel-art copy of the club's own room.

- `make_map.py` writes `hall_map.tmj` (Tiled JSON): the floor/wall tiles, the props (whole objects from the pack's
  `Theme_Sorter_Singles`), the solid tiles, the 15 stations, the places (shop, ranking, tourney, replays, youtube, mirror), the entry.
- `bake.py` turns it into the 4 files the game loads from beside its exe:
  `hall_map.map` (text), `hall_map_lo.rgba` (under the players), `hall_map_hi.rgba` (over them), `hall_chars.rgba` (the looks).
  It also draws the room's light (the LED strip green -> cyan -> purple). `--preview x.png` saves a picture.
- The art pack lives only on the owner's PC (`C:\Projects\hall_art_src`): **never commit pack files or the baked files**
  (`out/` is ignored). The baked files go to the server media dir; `run.py` downloads them.

Pixel art: "Modern Interiors" and "Modern User Interface" (the tournament panel's frame, `hall_ui.rgba`, from
`<art root>/ui`) by LimeZu (limezu.itch.io), credited in the game's first-time map pop-up. The packs are never
committed or redistributed: only the baked files are served.

    python make_map.py
    python bake.py --out out --preview out/preview.png
