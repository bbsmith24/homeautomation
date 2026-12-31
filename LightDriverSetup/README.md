# LightDriverSetup

Windows Forms app (.NET 10) that makes the pattern files for `LightDriverCode`. Each controller is
one LightDriverCode board with 16 lights (SX1509 ports 1-16). You draw when each light is on, and the
app exports one pattern file per controller to upload on that board's setup page.

## Building

Open `LightDriverSetup.slnx` in Visual Studio and run it, or run `dotnet run --project LightDriverSetup`
from this folder.

## Editing a sequence

Each controller is a group of 16 rows (one per light) under a header row, with time running across in
100 ms steps. Every controller's pattern is as long as the sequence (the **Sequence length** box on
the toolbar, up to one hour) and starts over at the end.

- Drag along an empty part of a light's row to add an on-time.
- Drag a bar to move it, up or down onto another light too, on any controller. Drag either end to change its length.
- Click a bar, then type how long it's on in seconds (like `2.5`) and press Enter; Esc cancels. Left, Right or
  Backspace edits the present time instead of replacing it, and while the time is open Delete deletes a digit,
  not the bar. The bar keeps its start and can't run into the light's next on-time.
- Click a bar and press Delete, or right-click it, to remove it.
- Ctrl+click bars to select several: right-click one of them, press Delete or type a time to change them all.
- Drag a light's name up or down to reorder the rows of its controller. Each light keeps its port, so
  only the order on screen changes, not which output it drives.
- Double-click a light's or controller's name to rename it.
- Ctrl+wheel zooms, Shift+wheel scrolls sideways; **Fit** (Ctrl+0) shows the whole sequence.
- Play (F5) previews the sequence: lit lights are highlighted on the left.
- The Controllers menu adds, renames (F2), removes and reorders controllers.

### Default lights

The checkbox in front of each light's name puts that light in the controller's **default** pattern:
the lights that are on whenever the pattern isn't playing. LightDriverCode plays the pattern on the
schedule set on its setup page (every X minutes for Y minutes, inside the display hours), shows the
default lights the rest of the display hours, and turns everything off outside them.

## Files

- **File > Save / Open**: the sequence (`.ldseq`, JSON), with every controller, light name and default.
- **File > Export pattern files** (Ctrl+E): pick a folder, and the app writes for each controller:
  - `<controller name>.txt`, the pattern file, checked against LightDriverCode's limits
    (2000 steps, 64 KB). Upload it on the controller's setup page: join its `LightDriverCode-XXXX`
    WiFi and go to `http://192.168.42.99/`.
  - `<controller name> lights.txt`, a plain list of the light names by port, for wiring.
- **File > Import pattern file into the current controller** (Ctrl+I): reads a pattern file back in,
  replacing that controller's on-times. Light names come back from the file's comments.

A pattern file has one step per line: 16 characters of `0`/`1` (first = port 1, last = port 16) and
then the step's time in ms. The `[default]` section is one line of 16 characters with no time:

```
# port 1 = Porch
[pattern]
1000000000000000 500
0100000000000000 500
[default]
1111000000000000
```

Lines starting with `#` are comments; the controller ignores them.
