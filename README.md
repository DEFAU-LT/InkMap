# Ink Map

A little Skyrim mod inspired by the Marauder's Map: a magic map you carry as a note. Write a phrase on
the blank page, an ink blot spreads, and a pen draws everywhere you have walked, with everyone nearby
moving across the page as footprints with their names on little ribbons.

- **The note**: made in each save by Dynamic Book Framework and put in your inventory (no plugin).
  Press **M** (the game's map key) to read it; **M** again for the game's own map, **Esc** to put it away.
- **The phrase**: asked once per character (kept in the save), then the note writes it itself.
- **Remembers where you have been**: the places around you are read once as you travel and kept with
  your save. Places you have not visited stay blank parchment.
- **On the map**: drag to move it, the wheel to zoom (close in, the walls turn into writing), right click
  to centre on you again. Houses and shops named from their doors, their walls found by raycasts; roads
  dashed, water, stairs and trees sketched in.
- **Footprints**: people in brown ink, guards in blue, anyone hostile in red, you in dark red. Animals
  leave paw prints; sneaking leaves faint prints.
- `Data/SKSE/Plugins/InkMap.ini` (made on the first start) or SKSE Menu Framework: keys, zoom, fonts,
  the phrases and the subtitle.

## Requirements

SKSE64, Address Library for SKSE Plugins, Dynamic Book Framework 2. Optional: SKSE Menu Framework.

## Build

`build.cmd` (the plugin, CommonLibSSE-NG from `../Shared/CommonLibSSE-NG`), `build-swf.cmd` (MTASC:
InkMap.swf and InkMapCursor.swf), `package.cmd` (the release zip). InkCover.swf and InkRibbons.swf are
kept built in `dist`; `tools/cover` and `tools/ribbons` make them again (Python).

## License

GPL-3.0-or-later. Built with CommonLibSSE-NG.
