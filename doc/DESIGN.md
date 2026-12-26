# Design

How the plugin window and DawCam Editor look. `Source/Theme.h` is the only place with colours,
fonts and shapes: a component asks it and never makes its own. Sibling product: Loudnalyzer, which
has the same structure with its own accents.

## Colours

Sampled from `doc/logo.jpg`, except the last one.

| Name | Hex | Where it is in the logo | Use |
|---|---|---|---|
| `background` | `#080B10` | Behind everything | Window, wells of sliders and text boxes |
| `panel` | `#11151C` | - | Cards |
| `raised` | `#1B212B` | - | Buttons and menus |
| `lineColour` | `#262D38` | - | Card borders and dividers |
| `faint` | `#5F6975` | - | Borders under the mouse, scroll bars, camera not ready |
| `dim` | `#A1ABB5` | Outer frame | Card titles, captions, what is off |
| `text` | `#EDEEF2` | "Cam" | Text |
| `cyan` | `#81E9F6` | Left wave, inner marks | On, ready or selected |
| `red` | `#FD444C` | The LIVE dot, "DAW" | Writing: a take being recorded, a file being rendered, and the button that starts it |
| `amber` | `#FFB454` | Not in it, taken from Loudnalyzer | A problem |

Red never means an error. In a recorder, a red light has to mean one thing only. On a red or
cyan fill the text is `background`, which reads better than white.

## Type

Inter in three weights, embedded from `resources/fonts` (Latin characters, SIL Open Font License,
`OFL.txt` next to it). Other scripts fall back to a system font. Sizes in pixels per em:

| Size | Weight | Use |
|---|---|---|
| 17 | Bold | Titles of dialogs |
| 15 to 16 | Bold | Rec and Render |
| 13.5 | SemiBold | Tabs |
| 12.5 to 13 | Regular, SemiBold | Text, buttons, values |
| 10.5 | SemiBold, capitals, wide | Titles of cards |

The titles drawn into a rendered video do not use Inter. They take the system font through JUCE's
default look, so `ui::Look` must not call `setDefaultSansSerifTypeface`: it would change the
videos people make.

## Shapes

- Cards: corner 8, border 1. Controls: corner 6. Margin 12, gap 8.
- One large button per window, 44 high: Rec, Render. Everything else is 26 to 32 high and quiet.
- One line says what happens or what to do now: under the picture, or next to Render.

## Motif: the viewfinder

`drawViewfinder` draws the frame of the logo: round silver corners with sharp marks inside. It goes
around the live picture. The marks are cyan when the camera is ready, amber when it has a problem,
grey while it opens and red while a take is recorded. Then the top right mark gives way to a
blinking dot and REC, where the logo has LIVE.

The time line of DawCam Editor uses the logo's play head: a white line with a play mark, cyan
behind it.

`resources/dawcam_icon.svg` is the logo's icon redrawn with fewer, thicker lines for small sizes.
The name next to it is text in Inter. The About panel shows the real logo.

## Window sizes

The plugin opens at 600x468, where a 16:9 picture fills its card. Under 340 high the status line
lies over the picture. Under 540 wide Folder and Edit take show only their icons.
DawCam Editor opens at 1280x790 and fits everything down to 900x640.

## Looking at a change

```
cmake --build build --config Release --target DawCamSnapshot
DawCamSnapshot <output folder> [name]
```

It draws every state to PNG files with a made-up picture. It opens no camera and no window, so it
can run while a DAW is open. The files are twice the size of the window.
