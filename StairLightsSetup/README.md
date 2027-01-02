# StairLightsSetup

Windows Forms app (.NET 10) that makes the pattern setup file for `StairLights_V5`. Each pattern
gives the 14 stair lights their colour, brightness and on-times. openHAB picks a pattern by its
number over MQTT (see [openHAB/README.md](../openHAB/README.md#stair-lights-stairlights_v5)).

## Building

Open `StairLightsSetup.slnx` in Visual Studio and run it, or run `dotnet run --project StairLightsSetup`
from this folder.

## Editing patterns

Each pattern is a group of 14 rows (one per light) under a header row, with time running across in
100 ms steps. The list order is the number openHAB uses: the first pattern is 1, and 0 is always off.
The first pattern is also the controller's default.

- Pick a colour and brightness in the toolbar, then drag along an empty part of a light's row to add an on-time.
- Drag a bar to move it (up or down onto another light too), or drag either end to change its length.
- Click a bar to select it: the toolbar shows its colour, and changing the toolbar colour or brightness changes it.
- With a bar selected, type how long it's on in seconds (like `2.5`), then Enter; Esc cancels. Left, Right or Backspace edits the present time instead of replacing it, and while the time is open Delete deletes a digit, not the bar. The bar keeps its start and can't run into the light's next on-time.
- Ctrl+click bars to select several: right-click one of them, or use the toolbar, Delete or a typed time, to change them all.
- Drag along a pattern's header row to select columns in it, or along the time ruler for the current pattern (Shift+click stretches them), then right-click them to copy and insert them to the left or right. Everything after them moves later and the pattern gets longer. The same menu inserts blank columns, with every light off, as wide as the selection.
- To insert columns somewhere else, copy them (Ctrl+C), select columns there - in another pattern too - and insert to the right (Ctrl+V) or left (Ctrl+Shift+V).
- On-times on the same light that touch and have the same colour and brightness become one. After a brightness change that happens when you leave the Brightness box.
- Double-click a bar to pick its colour; press Delete or right-click it to remove it.
- Double-click a light's or pattern's name to rename it. Light names are shared by all patterns.
- Ctrl+wheel zooms, Shift+wheel scrolls sideways. **Fit** (Ctrl+0) shows the longest pattern from start to end.
- Play (F5) previews the current pattern: the names on the left show each light's colour.
- The Patterns menu adds, duplicates (Ctrl+D), renames (F2), removes and reorders patterns.

### Static patterns

Each pattern's header row has a **Static** checkbox at its left:

- **Unchecked** (the default): the pattern plays for its length and repeats.
- **Checked**: the colours at 0.0 s stay on until openHAB picks another pattern. Nothing plays, and
  anything after 0.0 s is ignored, so the length box is greyed out. The header shows "colours at 0.0 s"
  instead of the length.

Clicking the box or its label changes that pattern, even if it isn't the current one, and Undo puts it
back. The **Static** button on the toolbar does the same for the current pattern.

A static pattern is exported as one step with time 0. The controller only accepts time 0 on every step
of a pattern or on none, and holds the first step until another pattern is picked.

## Files

- **File > Save / Open**: the project (`.slseq`, JSON), with every pattern and the light names.
- **File > Export setup file** (Ctrl+E): the controller's setup file (`stairlights.txt`), checked against its limits
  (32 patterns, 1000 steps each). Upload it on the controller's Lights and patterns page
  (`http://<controller>/lights`).
- **File > Import setup file** (Ctrl+I): reads a setup file back in, including one downloaded from the controller.
  It replaces all patterns and light names.

Each step line in the setup file has the 14 colours, light 1 first, then the time in ms. A colour is
`RRGGBBLL` (hex red, green, blue and brightness), `RRGGBB` for full brightness, or `-` for off:

```
[pattern] Chase up
FF500080 FF500080 - - - - - - - - - - - - 100

[pattern] Hold amber
- - FFA0004D - - - - - - - - - - - 0
```
