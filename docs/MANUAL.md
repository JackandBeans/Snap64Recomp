# The manual

Everything the port does, in the detail the front page leaves out: where
its files live, every control and how to change it, the pages it adds to
the game's Options screen, the hotkeys, the photo export, mods and texture
packs, and every key of the settings file. The short version is the
[README](../README.md); the Snap Station has [its own page](SNAP-STATION.md),
and so do [Linux and the Steam Deck](STEAM-DECK.md).

**Contents:** [Running](#running) · [Where things live](#where-things-live) ·
[What you need, in detail](#what-you-need-in-detail) · [Controls](#controls) ·
[In-game pages](#in-game-pages) · [Hotkeys](#hotkeys) · [Photos](#photos) ·
[Mods and texture packs](#mods-and-texture-packs) ·
[Faithful by default](#faithful-by-default) ·
[Settings file](#settings-file) · [Every course open](#every-course-open)

## Running


Start `Snap64Recomp.exe`; a shortcut works from anywhere, because the port
reads and writes the folder the executable is in, whatever the working
directory (`src/paths.cpp`). It opens a 1280x960 window titled
`Snap64 Recomp 1.1.2`; `SNAP_WINDOW=WxH` in the environment opens it at
an exact size instead (at least 320x240). A window left maximized opens
maximized again. The in-game Graphics page and F11 switch fullscreen, and F11
is the way out of fullscreen from anywhere. **A tap of Esc opens the port's
Options** on any screen (in a course it pauses the ride and opens them at
once); Enter is the game's Start. **Holding
Esc for a second and letting go asks whether to quit**; Keep playing is
the answer to Enter and to Esc, and Quit takes a click or Tab and Enter.
**Exit Game**, the last row of the Game page on the game's Options screen,
closes the program from a pad: A turns its help into the question, a
second A closes, B stays. The window's close button and Alt+F4 quit at once, as
any window's do. On a pad, Select opens the port's Options anywhere and the
right stick pressed in saves the photo on screen (until 1.0.9 that was
Select, as on the Wii Virtual Console release).

Saves go to `saves/` and settings to `snapsettings.json`, both next to the
executable. No console opens: the log is `snap64.log` next to the
executable, and the previous run's log is kept as `snap64.prev.log`.
`snap64.log` is the first thing to include in a bug report. Started from a
terminal, or with its output redirected, the port writes the log there
instead and the file is not touched.

A second copy started while the first is running, from any folder, waits up
to 25 seconds for it to exit (the Snap Station relaunches itself that way)
and otherwise tells you the port is already running.

On a Mac the program is `Snap64Recomp.app`, one app for Apple Silicon and
Intel, macOS 14 or newer. It is signed by nobody: the first start is a
right-click and Open, or on macOS 15 a double-click, then System Settings >
Privacy & Security > Open Anyway. Everything it writes goes to
`~/Library/Application Support/Snap64 Recomp/`, and `snap64.log` is there
(a Terminal gets a copy of every line, as on Linux). Metal draws; the
settings file's `graphics_api` is ignored.

On Linux the program comes as a tarball for x86_64 or for ARM64, or as a
Flatpak for x86_64 (`flatpak install --user <the file>`, then it is in the
application menu); the Flatpak keeps everything it writes under
`~/.var/app/io.github.jackandbeans.Snap64Recomp/config/Snap64Recomp/`.
[STEAM-DECK.md](STEAM-DECK.md) has each route.

### If Windows or your antivirus objects

The executable is not signed, so
the first start may bring up SmartScreen's "Windows protected your PC";
"More info", then "Run anyway", is the route, once. The Snap Station's Print
starts a fresh copy of the port twice in a row, which some antivirus
heuristics dislike; allow it if asked. Nothing here phones home: the port
opens no network connection at all.

### Back up your save

`saves/pokemonsnap.bin` is the whole of your progress
in one file, with one earlier generation kept as `.bak`. Copy `saves/`
somewhere else before updating the port or trying a Snap Station print.

### Reporting a bug

Open an issue at
[github.com/JackandBeans/Snap64Recomp/issues](https://github.com/JackandBeans/Snap64Recomp/issues)
and attach `snap64.log` from the run
that went wrong, `Snap64Recomp.map` if the log has `[SNAP-AV]` lines, your
`snapsettings.json`, and what you were doing. Say which GPU and driver you
have, and which operating system; the port has run on my PC, on a Steam
Deck, and on the machines of the players who have reported, and each new
one has taught it something. The issue form asks for
these; [CONTRIBUTING.md](../CONTRIBUTING.md) says what a pull request needs.

## Where things live


Everything is in the folder with the executable. `SNAP_DATA_DIR=<absolute
path>` in the environment moves that folder, on every platform, for a
launcher that keeps profiles apart: the ROM is looked for there and the
files below are written there, while the files the port ships beside the
executable stay beside it. The log's first line names the folder in use.
On a Mac the folder is always `~/Library/Application Support/Snap64
Recomp/`, since an app's contents are sealed by its signature, and the
shipped files are read from inside the app.

| File or folder | What it is |
| --- | --- |
| `pokemonsnap.z64` | your ROM (you provide it) |
| `snapsettings.json`, `snapsettings.json.bak` | settings, written by the in-game Graphics and Sound pages and by the hotkeys |
| `saves/pokemonsnap.bin`, `saves/pokemonsnap.bin.bak` | the game's save data, one file (a raw image of the cartridge's save memory) |
| `photos/` | the photos you save with P or the pad's right stick pressed in (see "Photos"); created on the first save |
| `cache/` | RT64's compiled shaders and the driver's pipeline cache, built on your machine, and `rt64-seen-shaders.bin`, the list of every shader the game is known to ask for -- shipped with 623 entries from a full playthrough, so the first start compiles them all during the boot logos rather than the first time each appears in play; the game adds any it meets that are not on it. Safe to delete; the next start is slower |
| `snap64.log`, `snap64.prev.log` | the log of this run and of the one before it; on Windows written when the port was not started from a terminal, on Linux on every launch |
| `mods/`, `mod_config/`, `mods.json` | the runtime's mod folders and its list of the mods that are on; the loader runs at every start, no mod ships with this release, and the game's Options screen has a Mods page for them (see "Mods and texture packs") |
| `texture_packs/` | HD texture packs you install yourself, scanned once at start-up; created empty, none ships with this port (see "Mods and texture packs") |
| `stickers/` | the sticker sheets the Snap Station prints (see [SNAP-STATION.md](SNAP-STATION.md)); created on the first print |
| `menu_text/recomp_logo.png`, `menu_text/pointer.png`, `menu_text/pointer_flash.png` | the "Recomp" wordmark on the title screen, the mouse pointer's four frames (the lens open to closed), and the four of the flash it leaves and returns with |
| `SDL2.dll`, `dxcompiler.dll`, `dxil.dll` | the window, input and audio library, and the shader compiler and validator the renderer needs; leave them beside the executable |
| `Snap64Recomp.map` | the linker map; include it with crash reports (the `[SNAP-AV]` lines in the log are decoded against it) |
| `LICENSE`, `NOTICE.md`, `licenses/` | licenses |

Coming from an earlier build: settings, saves and the ROM were already next to
the executable and carry over as they are. Earlier builds kept the shader cache
in `%LOCALAPPDATA%\pokemonsnap`; that folder is no longer read and can be
deleted. The first start after the change rebuilds the cache once.

## What you need, in detail


* A 64-bit Windows 10 or 11 PC; Windows 10 must be version 1809 or later,
  the first with the Shader Model the renderer needs (below). The executable
  imports `d3d12.dll`, `dxgi.dll` and `d3dcompiler_47.dll` from Windows, so
  the GPU driver must provide Direct3D 12; `vulkan-1.dll` is loaded only if
  you switch the renderer to Vulkan (`graphics_api` in the settings file,
  "Settings file" below). The Visual C++ runtime is linked into the
  executable; nothing else has to be installed. The renderer creates its
  Direct3D 12 device at feature level 11_0 and needs Shader Model 6.3, the
  one its shaders are compiled for (its Vulkan path needs Vulkan 1.2). A
  driver from before late 2018 does not have it: the port writes each
  adapter, its driver and its highest Shader Model to `snap64.log`
  (`[SNAP-D3D12]`) and refuses one that falls short with a message that
  names it. No slowest card has been measured. It has run on an AMD Radeon RX 9060 XT
  (mine), an NVIDIA GeForce RTX 4070 Ti Super (a reporter,
  issue #13), the Steam Deck's own GPU under Linux, and Mesa's software
  Vulkan, which draws the game slowly but correctly.
* **Your own dump of the US cartridge**, whose SHA-1 checksum (a fingerprint
  of the file's contents) is `edc7c49cc568c045fe48be0d18011c30f393cbaf`, the
  value the [decompilation project](https://github.com/ethteck/pokemonsnap)
  publishes. Put it next to `Snap64Recomp.exe` named `pokemonsnap.z64`
  (the port reads its own folder, not the working directory; see "Where
  things live"), or start the program without it: it asks for the file,
  checks it, and copies it there under that name in big-endian order,
  whatever order the dump was saved in (`.z64`, `.v64` and `.n64` all
  serve). A dump placed by hand in `.v64` or `.n64` order works too: the
  order is read from the file's header and corrected in memory without
  touching the file, though the name must still be `pokemonsnap.z64`. A file
  that cannot be read or is another revision of the game is refused with
  both the expected and the actual hash (a 64-bit hash of the whole file,
  not the SHA-1 above), so you need not compute anything yourself. The ROM
  is never included with this project.
* Beside `Snap64Recomp.exe`: `SDL2.dll`, `dxcompiler.dll` and `dxil.dll`,
  and optionally `menu_text/recomp_logo.png` for the "Recomp" badge under the
  title logo (no file, no badge) and `menu_text/pointer.png` for the port's
  own mouse pointer (no file, the system's pointer). The release ZIP already
  holds all of them;
  if you build the port yourself, the build places them there
  (`BUILDING.md`, step 12).

## Controls


Keyboard and mouse (`src/input.cpp`), as the port ships them:

| N64 | Key | Mouse | In a course |
| --- | --- | --- | --- |
| Control stick | W A S D | moving the mouse | aims the camera |
| A | X | left button | the photo when zoomed, an apple when not |
| B | Z | middle button | the pester ball |
| Z | Left Shift | right button | zoom (hold or switch, the game's own option) |
| R | E | | dash |
| L | Q | | |
| C-Down | K | wheel down | the Poké Flute |
| C-Up | I | wheel up | turn to face behind |
| C-Left / C-Right | J / L | side buttons (back / forward) | turn left / right |
| Start | Enter | | pause |
| D-pad | Arrow keys | | |

The mouse points on the menus: the title's list, the lab's panel and the
course list, the pause menu, every Options page, the album, the PKMN
Report, Oak's photo check, the Gallery, the name card, the question
New Game asks over a saved game, and every question the game asks with
an A line and a B line (Oak's "Shall I repeat this information?", the
save question, the photo check's). Moving the
pointer over an item or a photo selects it; on a question, the answer
under the pointer, its A or B icon and the words after it, is underlined,
and a click on it presses that button. On a photo screen showing one picture, the header's arrows
and the wheel step to the previous and the next picture, and a click on
the picture is A on it. On the album's enlarged photo the header's arrows
step to the previous and the next photo too, and on its comment grid a
click enters the letter under the pointer, the right button takes a
letter back and the wheel moves up and down the rows. A click chooses the item under the pointer, and
a click anywhere else does nothing. The right button goes back, as B
does, and the wheel steps up and down. On an Options page, a click on a
setting's left arrow steps it back, and a click on its right arrow steps it
forward. A click between the arrows only selects the row. The
header's A and B are buttons too: moving onto one sounds as a row does and
underlines it in orange, and a click presses it. So are the arrows that
scroll a long page. In fullscreen the pointer shows on a menu while the
mouse is the hand in use, that is, while you moved, clicked or turned it
after the last key or pad button you pressed. Then it stays while you hold
still, rides through the fades between menus and stays through Prof.
Oak's talk in the lab and at his photo check; it goes a second and a half
after the last screen that took the mouse, for a cutscene. Once you press
a key or a pad button, it also hides three seconds after the mouse's last
move, click or turn of the wheel. On a Steam Deck with its own controls
attached, that is always the rule. The pointer goes out in a flash and
comes back in one; a course takes the mouse after that flash too. On a
menu, a click while the pointer is hidden only brings it back, so it never
chooses what you could not see. The pointer itself is the
port's own, an arrow carrying a camera lens: the lens's shutter closes
and opens again on a click. The Controls page's Pointer row, Camera or
System, picks the system's arrow instead (`custom_pointer` in the
settings file is the same switch). The Pointer Shows row below it picks
when the pointer shows. Auto is the rule above. Always keeps it on every
screen that takes the mouse, whatever you pressed last and however long it
sits still; it still goes for a ride or a cutscene (`pointer_always` in
the settings file).

The keyboard types on the name card, where a new game's name is entered,
and on the album's comment grid, where an enlarged photo gets its words:
a letter, a digit or one of the grid's own marks is entered as if the
cursor had been moved onto it and A pressed, Space is a space, Backspace
takes a letter back and Enter is End. The arrow keys move on the grid.
While a grid is up, only the keys that type are its own; Esc and the
port's own keys keep their jobs.

The port's help lines that name a button name the one in your hand:
whatever was pressed last, a controller, the keyboard or the mouse. On a
controller they say A and B, and the pad's own name for the rest ("L
Bumper clears it" on an Xbox-style pad, Z on an N64-shaped one); on a
keyboard, the keys the bindings name ("Press X again to close the game, Z
to stay", "Q and E move it up or down the load order", as shipped); with a
mouse, clicks ("Click again to close the game. Right click to stay.",
"Drag it to move it in the load order."). A line changes as soon as
another device is pressed, even while it is on screen. The game's own
screens keep the cartridge's words and its A and B icons.

Everywhere else the mouse's buttons are the buttons above: a click is A,
so it advances Oak's text. Outside a course the right button is B, so it
answers "No" to a question, unless you have bound it to something other
than Z. The click that gives the window focus does not
count. The mouse's motion aims only while a course runs: then the cursor
is captured and hidden and moving the mouse turns the view, the way a
mouse does in any first-person game, each pixel an angle added to the
game's own view. The pause menu frees the cursor again, so you can point
at it. Zoomed in, the same motion turns half as far, since the
view is narrower. The view moves no faster than you move the mouse and
stops when your hand does; the stick's own turning speed does not apply. The Controls page on the
game's Options screen holds the mouse dials: Mouse Aim, Mouse Speed, Zoom Speed
and Camera Tilt (they are `mouse_aim`, `mouse_sensitivity`,
`mouse_zoom_speed` and `mouse_invert_y` in the settings file), and its
Button Setup row opens the page where each key, mouse button and pad
button is set, described below.

A pad with a gyro can aim the same way: turn the pad and the view turns
with it, at natural scale, so a ten-degree turn of the pad is a
ten-degree turn of the view, whatever the zoom, the way a real camera
follows your hands. **Gyro Aim** on the Controls page turns it on (On:
whenever a course runs; Zoomed: only while zoomed in, the way a
photographer raises the camera to aim), **Gyro Speed** scales it, and
Camera Tilt flips the vertical for the gyro as it does for the mouse. It
is off as shipped. Looking around by mouse or gyro also counts as the
Control Stick for the Beach tutorial's one check of it, so the game no
longer asks for the stick from a player who is already looking around;
with both off that check is the game's own. The pads whose gyro reaches
the port are the ones SDL
reads it from: DualSense, DualShock 4, Switch Pro and Joy-Cons, over USB
or Bluetooth, and the Steam Deck's own controls when Steam's controller
layer is not in between; under that layer the port reads the Deck's sensor
itself (see [STEAM-DECK.md](STEAM-DECK.md)). An Xbox pad has no
gyro. On Android, with no such pad, the phone's own gyroscope is read
instead ([ANDROID.md](ANDROID.md#gyro-aim)). The log says at start-up whether the pad it opened has one
(`[SNAP-Input] Opened game controller: ... (gyro: yes)`), and once the gyro
is on, whether its readings carry any turning. On a Steam Deck the port
also switches the controller's motion sensor on itself: Steam's client
turns it off whenever the active controller layout has Gyro set to None
(the desktop layout does) and the controller stays that way, while SDL's
Deck driver never turns it back on, so a pad that says "gyro: yes" reads
zero forever. The port sends the sensor's on-setting when Gyro Aim is
turned on and again whenever the readings stay at zero for half a second
(`[SNAP-Input] gyro: the Deck's IMU-on setting ...`); on a Deck the
readings came alive within a dozen of the setting, and when something
switched the sensor off again a minute later (Steam's client, when it is
running) the port switched it back.

Every keyboard, mouse and controller binding can be changed in the game.
The Button Setup row of the Controls page (named as the game names such
screens: "Z Button Setup") opens a page with a row for each of the game's
inputs, each row named by its button and what it does ("Z Button: Zoom",
"C-Up: Look Back", "A Button: Photo"), then a row for each of the port's
own three, Save Photo, Fast Forward and Slow Motion (since 1.1.7; before,
their buttons could move only in the file), showing what presses it on the
device picked at the top ("Device: Keyboard", Mouse or Controller; Left
and Right switch), and the help line says more about what that input does
in the game. A on a row makes the port listen: the next key, mouse button,
wheel tick or pad button pressed on that device becomes the row's
binding, in place of what the device had there (the other devices' stay).
Esc leaves the row as it was, and so does waiting eight seconds; a key the
port answers to itself (the function keys, the brackets, Home, End,
Esc) and the pad's Back and Guide are refused, and so is a key or button
that Save Photo, Fast Forward or Slow Motion has, on any other row; on
those three rows, one that a game input has is refused too, so no press
does two things. To give a button to another row, clear it first where it
is. The pad's stick clicks are named L3 and R3, since "R Stick" names the
stick itself. Delete clears the row on
that device, as Backspace (a Mac's delete key) and Z do, unless nothing
else would press the input; with a mouse, point at the row and press
Delete. Delete and Backspace clear only while no binding uses them. Restore Defaults, the
last row (Up from the top row wraps to it), asks for a second A and then
puts the shipped bindings of the device shown back. What no table changes
is named on the rows too:
under Controller the stick that aims and the one that works the C
buttons (on a pad shaped like the N64's, its Stick and its C buttons by
name: "C-Up" rather than "R Stick"), under Mouse the motion that aims
while Mouse Aim is on, and Esc beside Start on the keyboard. On the Switch
Online N64 controller a button that is one of its C buttons is not named on
another row, so its B row says "B", not "B or X"; its Save Photo row says
"Capture", and its Slow Motion row "None" until one is set, since it has no
stick to press in. Every change is in force at once and saved.

The same bindings are in the settings file, where a text editor changes
them too. Its `keys` table names each input (`a`, `b`, `z`, `start`, `l`, `r`, `c_up`,
`c_down`, `c_left`, `c_right`, `d_up`, `d_down`, `d_left`, `d_right`,
`stick_up`, `stick_down`, `stick_left`, `stick_right`, and the port's own
`photo`, `fast_forward` and `slow_motion`) and lists what presses it: SDL key names such as `"X"`, `"Left Shift"`, `"Return"`,
`"Space"`, or the mouse names `"Mouse Left"`, `"Mouse Right"`,
`"Mouse Middle"`, `"Mouse X1"`, `"Mouse X2"`, `"Wheel Up"`, `"Wheel Down"`,
or a controller's, written as `"Pad "` and SDL's own name for the button or
axis: `"Pad A"`, `"Pad B"`, `"Pad X"`, `"Pad Y"`, `"Pad Start"`, `"Pad Back"`,
`"Pad LeftShoulder"`, `"Pad RightShoulder"`, `"Pad LeftStick"`,
`"Pad RightStick"`, `"Pad DPUp"`, `"Pad DPDown"`, `"Pad DPLeft"`,
`"Pad DPRight"`, `"Pad LeftTrigger"`, `"Pad RightTrigger"`. So a player who
wants Z on the left trigger rather than the left shoulder writes
`"z": ["Left Shift", "Mouse Right", "Pad LeftTrigger"]`.
The file is written with the whole table in it after the first start, so
editing is a matter of changing a name; a name the port cannot resolve is
reported in the log and skipped, and an input left with nothing usable
keeps its default. The keys are positional scancodes: on a non-QWERTY
layout `"X"` is the key in X's place, not the letter printed on it.

### Fast forward

Hold Tab, or the pad's right shoulder button, and the game
runs at the speed the Controls page's Fast Forward row says: Off as shipped,
so the key does nothing until a speed is chosen there: 2x, 3x or 4x. It is the console run faster, not the game changed: every
clock the game reads runs that many times faster, so it steps through exactly
the frames it would have stepped through anyway, with the same scores and the
same saves; the picture shows the latest frame at the display's rate, with
frame interpolation off for the duration, and the sound plays quicker and
higher, as a tape does. Release the key and everything is back at once. The
key is the `fast_forward` entry of the `keys` table, and the Fast Forward row
of the Button Setup page moves it (until 1.1.7 only the file could). On a
pad shaped like the N64's it is the pad's ZR where it has one, the Switch
Online N64 controller's included.

### Slow motion

Slow motion is the same thing run the other way. Hold Space, or press the
left stick in on a pad, and the game runs at half or a quarter of its speed,
the Controls page's Slow Motion row (Off as shipped, since a shot lined up at
half speed is an easier shot than the cartridge offered). The picture stays
smooth: frame interpolation keeps running, each game frame stretched over the
longer time it stands for. The sound plays slower and lower. The key is the
`slow_motion` entry of the `keys` table, on the left hand on purpose, so the
right thumb stays free for A, and the Slow Motion row of the Button Setup
page moves it; when both keys are down, slow motion wins. The Switch Online
N64 controller has no stick to press in, so on it slow motion has a button
only once that row sets one.

Any SDL game controller overrides the keyboard while attached: left stick is
the control stick, A is A, B or X is B, the left shoulder button is Z, Start
is Start, the D-pad is the D-pad, the triggers are L and R, and the right stick
is the C buttons. **Stick Swap** on the Controls page swaps the two sticks,
so the right one aims and the left works the C buttons (`pad_sticks_swapped`
in the settings file); a pad whose mapping has no right stick, such as the
Switch Online N64 controller through SDL's driver, keeps its one stick as
the stick, and the log says so. **Dead Zone** is how far the aiming stick moves
before the game sees it, 15 percent as shipped and up to 40 for a pad whose
stick drifts at rest (`pad_deadzone`); it is radial, and the travel past it
is rescaled so the first movement the game sees is the smallest. The Back button (Select, View or Share on most pads) is not
an N64 button: it opens the port's Options on any screen, as Esc does on
the keyboard, and the right stick pressed in saves the photo on screen, as
P does (see "Photos"; until 1.0.9 that was the Back button), or on a pad with
no right stick to press in, its Capture or Share button. The eight buttons -- A, B, Z, Start, the D-pad's four, L and R --
are each a row of the Button Setup page and of the settings file's `keys`
table and can be moved, and since 1.1.7 so can the photo's button, the fast
forward's and the slow motion's (their rows are Save Photo, Fast Forward
and Slow Motion): a pad that sends its C buttons as the stick clicks, as
some N64-style pads do when they pose as an Xbox pad, can have them as C
buttons once Save Photo and Slow Motion let go of the clicks. The two
sticks can only be swapped, and the Back button keeps its job.

### Which controllers work

Anything SDL2 has a mapping for, which is most of
what is sold: Xbox pads (360, One, Series) over USB or Bluetooth, PlayStation
(DualShock 3 and 4, DualSense), Switch Pro and Joy-Con, the Steam Deck's own
controls, the Steam Controller, and a long tail of third-party pads. No pad
rumbles, because the cartridge never asks: the only motor calls in the ROM
are in its reset handler, and the port reports port one as a controller with
nothing in its pak slot, as a console without a Rumble Pak does. Gyro aim
needs a pad with a motion sensor: DualShock 4,
DualSense, Switch Pro, and the Steam Deck. A pad shaped like the N64's -- the
Switch Online N64 controller, over Bluetooth or USB -- is recognized by its
ids or its name, and its L, R and Z are L, R and Z, its C buttons the C buttons (SDL's
driver sends those as Y, X, Back and the right trigger, and the port reads
them as C-up, C-left, C-right and C-down whatever the `keys` table says; the
Options are on the pause menu there, since Back is C-right; through the
shipped list instead of SDL's driver they come as a right stick, which is
the C buttons anyway). As shipped its ZR is the fast forward, and its Capture button
saves the photo, since it has no right stick to press in. So is any pad
whose name says N64, and the 8BitDo 64 and the M64 Pro by their ids: the
mapping list the port ships maps those two as it maps the N64 pads, though
neither name says N64 (read from the list; neither pad has been tried
here). On those the right trigger, where the pad has one, is the fast
forward, and a pad whose mapping has a right trigger but no right shoulder
has its R read from the trigger (the Mayflash N64 Adapter 0079:1879 in the
list). The Controls page's **Pad Preset** row sets the layout by hand, in
force at once: Auto, as shipped, is the recognition above, and the row
names what it picked for the pad in use ("Auto: N64" or "Auto: Standard");
Standard reads the left shoulder as Z and the triggers as L and R; N64
reads the shoulders as L and R and the left trigger as Z. The preset is
kept for each pad, by its ids, so giving one pad N64 leaves the others as
they were: the row sets the pad in use's (`pad_presets` in the settings
file), and with no pad attached it sets the one every pad not yet given
its own starts from (`pad_layout`).
With Steam Input on for the game (a Steam shortcut, or Game Mode on a
Deck), the pad the game sees is Steam's own virtual pad, with Steam's
layout for the real pad already applied, though SDL gives it the real
pad's name and ids. Auto reads it as a standard pad, so Steam's layout is
the one in force, and the log says so (`the pad is Steam's virtual pad`);
the Pad Preset still sets it by hand.
The D-pad walks every menu as the
stick does, since the cartridge never reads it. `pad_enabled: false` in the
settings file makes the port ignore every pad without unplugging one.

Every pad SDL recognizes is opened, and the one pressed last is the one
read: press a button on another pad, or push its stick or a trigger well
over, and the game follows that pad from that press on, the press included
(the log says `[SNAP-Input] now reading ...`). Until 1.1.7 the first pad
opened was the only one read until it was unplugged. SDL uses only a pad
it has a mapping for. Its own list holds a few thousand; for the rest the port
ships `gamecontrollerdb.txt`, the community's list
([SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB)),
beside the executable, and reads it at start-up, saying in the log how many
mappings it added (shipped since 1.0.3; before that a player had to put it
there). A pad neither list knows is named
in the log (`[SNAP-Input] joystick ... has no game controller mapping`) and
does nothing until it is taught: a newer copy of the file from that
project, dropped over the shipped one, is the first thing to try; a single
mapping string in SDL's `SDL_GAMECONTROLLERCONFIG` environment variable,
which SDL itself documents, is the second.

One pad that neither list maps on Windows is the clear red N64-style pad
with the USB ids 0079:0006, sold with no brand name. Other pads share those
ids with different layouts, so no list can map it by its ids alone. A player
with that pad can teach it to SDL: close the game, add this line at the end
of `gamecontrollerdb.txt` beside the executable, and start the game again.

```
03000000790000000600000000000000,Generic Chinese N64 USB Controller,a:b5,b:b4,start:b9,leftshoulder:b6,rightshoulder:b7,lefttrigger:b8,leftx:a0,lefty:a1,+rightx:b1,-rightx:b3,+righty:b2,-righty:b0,dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8,crc:8630,platform:Windows,
```

The name says N64, so Auto gives the pad the N64 layout, and the Pad Preset
row shows "Auto: N64". Its L, R and Z are L, R and Z, and its C buttons are
the C buttons. It has no Back button: Esc opens the Options, and so does the
Options pill on the pause menu in a course. Fast forward, slow motion and
saving a photo stay on Tab, Space and P. An update replaces
`gamecontrollerdb.txt`, so the line has to be added again after updating.
The line comes from MatyMeatBoy's capture of the pad (pull request 37). The
pad has not been tried here.

## In-game pages


Options > **Graphics** opens on **Preset**. Original keeps every row as
shipped. Enhanced turns on Widescreen, Wide HUD, Cutscene Fix, Photo Detail
and Pokemon Detail, sets Anti-Aliasing to 8x (the port lowers it when the
graphics card cannot carry it) and runs at the display's own frame rate.
Render Scale stays Auto and Super Sampling Off in both, and the other rows
stay as they are. The row says Custom once a row it sets is changed. The
rows follow in three groups, in the order the page shows them.
The display: Render Scale, Super Sampling, Anti-Aliasing, Frame Rate,
Fullscreen, Buffering, Color Depth. The picture: Widescreen, Wide HUD, HUD,
Overscan Crop, 2D Detail, Filter, Texture Filter, Dither. The fixes:
Cutscene Fix, Photo Detail, Pokemon Detail, Jynx Recolor. Color Depth and Buffering take
effect after a restart; everything else applies while the page is open. The
page's Frame Rate row runs Original, Display, then 60, 90, 120, 144, 165
and 240: a number is the Manual mode (`fps_mode` 2) held at that rate by
interpolation, and F8 still cycles the three modes.

When the card cannot make a render target at the settings chosen, the port
lowers one setting, says which, and asks for a restart: Super Sampling
first, then Anti-Aliasing, then Color Depth, then Render Scale. When the
port closed before it drew a picture two
starts in a row (a crash, or the game ended from outside) and Super
Sampling, Anti-Aliasing, Color Depth or Buffering is raised, the next start
asks whether to put those four back to their defaults, so they can be
lowered without editing `snapsettings.json`.

Options > **Sound**: Master Volume, Music Volume, Sound Effects, Shutter
Volume, Speaker Output (Stereo/Mono), Background Mute.

Options > **Controls**: Z Button (Hold/Switch) and Control Stick
(Normal/Reverse), the game's own two settings, moved here from the Options
list so the list keeps the stock rhythm (Normal, the cartridge's default,
tilts the camera down when the stick is pushed up; Reverse tilts it up; both
are kept in the save, as on the cartridge, not in `snapsettings.json`); then
Button Setup, the row that opens the Button Setup page (its value column
says what opens it, in the words of the device in hand: "Press X" on the
keyboard as shipped, "Click" with the mouse, "Press A" on a pad); Pad
Preset (above); Stick Swap; Dead
Zone; Fast Forward (Off, 2x, 3x or 4x: the speed the held key runs the game
at); Slow Motion (Off, 2x or 4x slower, the same way); Mouse Aim, Mouse
Speed (percent of the shipped speed: 5 to 200 in steps of five, then 250,
300 and 400), Zoom Speed (the share of
that speed used while zoomed in), Camera Tilt (Normal/Reverse, for the mouse
and the gyro alike), Gyro Aim (Off, On, or Zoomed for only while zoomed in)
Gyro Speed (percent of natural, in the same steps), Pointer (Camera, the port's
own arrow with a lens, or System, the system's arrow, for the mouse pointer
the menus show) and Pointer Shows (Auto, or Always to keep the pointer on
every screen that takes the mouse). Sixteen rows, six on screen; the page
scrolls for the last ten, as the Graphics page does. Every change
applies as it is made; B puts the page back as it was opened. On Android
six more rows follow Pointer Shows, for the touch controls
([ANDROID.md](ANDROID.md#touch-controls)).

**From anywhere**: Esc on a keyboard, or Select (View, Back, Minus: the
small left button) on a pad, opens the same list on any screen -- the
title, Oak's lab, the map, a course, the Report, the Gallery -- over the
screen as it stands, held still and dimmed, in the Options screen's own
dress: the rules above and below the heading, A OK and B Cancel, the help
box, under the list and under every page. Five rows: Graphics, Sound,
Controls (with Button Setup), Mods and Game, each the row the title's
screen has (Screen, the cartridge's picture-position page, is main menu code
and stays on the title's screen). **Esc, Select or Start on the list or on
any page closes everything and the screen goes on** exactly where it was,
keeping what is on screen (not on Button Setup, where Start is a button to
bind); B leaves a page for the list and the list for the screen. In a course
the same key pauses the ride first, as Start does, and closing resumes it.
Enter is the game's Start: in a course, the pause menu, which has a fourth
pill under Retry, **Options**, green, in the pause menu's own artwork and
letters, opening the same list; from there B brings the pause menu back.
The HUD's item icons step aside while the pause is up; the film counter goes
only behind the pages. Every change applies as it does from the title
screen, with one difference: the Controls page's Z Button and Control Stick
rows, which the title's Options screen applies when it closes, take effect
the moment they are changed here. The key waits out a fade and a screen's
first two seconds, and does not open the pages at all where they would
break something: the attract demo and the credits, which are scripted to
their music, and the photo check after a ride, whose screen fills its
display list on its own and has no room for them (`snap64.log` says so
when it happens). The music is held with the screen: the pages open in
silence, and when they close the music comes back where it was, so a
screen that moves to its music, the title's opening or the lab, is still
in step. In a course the key follows the game's own rule for Start, and
the game's own pause leaves the music playing, as the cartridge does.
Holding Esc for a second still asks whether to quit.

Options > **Mods**: the list's fifth row, where the stock Return row was
(B returns from the screen, as Return's own help line said, and the list
has no seventh slot above the help box). One row per mod in the `mods/`
folder, its name, six on screen, the page scrolling for the rest; each
row's value is On or Off (New for a mod installed during play, Error in
red for a file that will not load), laid out as on the Graphics page. The
page works as the other pages
do, and its header says what A and B do on the selected row: A Details
and B Back on a mod, A OK and B Back on the rows under the mods.
Left or Right turns
the selected mod on or off (a press, not a hold, so a held stick does not
flip it back): the change is written to `mods.json` at once and takes
effect the next time the game starts; until then the mod's help line says
"Turns on after a restart" (or off), and the last row reads
"Restart Game to Apply". B goes back to the list of Options, keeping
every change, since each is written as it is made. **L and R move the selected mod up or down the load
order**, which is the order the runtime runs mods' hooks in. A mod that
another mod needs is on while that mod is on, whatever its own switch
says: its value shows On without its arrows, its help line names the mod
that needs it, and Left or Right leaves it on.

**A on a mod opens its details** (so does Z). The facts come first: its
name and version, who made it, and a sentence on whether it is on ("This
mod is on.", or "On: Test User needs it."), with the mod's picture beside
them when its file carries one (`thumb.png` or `thumb.dds`, as in the other
recompilations). A dark panel under the page keeps its text readable over
any screen. Under a rule come a line of the mod's own when it has one
(what it is doing now; Island Skies says the hour, the weather and the
sun's hours there, with the clock kept live), its whole description,
what it needs and what needs it, four lines at a time, with a scroll bar
beside them when there is more (Up and Down, the wheel, or a click on the
bar show the rest). The help box says what A does there. Left and Right,
or a click on the status line, turn the mod on or off, as its row in the
list does, and the status says what that does ("Off after a restart.").
A mod installed
during play has the same page, read from its file: its options wait for
the restart that loads it. When the mod has
options, A there opens them on the same panel, under the same picture,
name, author and status: one row per option, three on screen with a
scroll bar for the rest, Left and Right changing it (an enum to
its next choice, a yes-or-no on or off, a number a step at a time within
its range; on a text option the header says "A Type": A, or a click on
it, lets you type a new text with the keyboard, Enter or A keeping it and
Esc or B leaving it as it was), each written to
the mod's own settings file at once, and a last row, **Restore
Defaults**, that puts every option back to its default; A keeps them, B
puts them back. B goes back from the details to the list.

The help box shows the mod's short description and, when there are two
mods or more, what moves it in the load order (L and R, or a drag with the
mouse); a line too long for the box ends in "...". With the
mouse, a click on a mod's name opens its details, a click on its On or
Off switches it, and a mod dragged up or down the list moves in the load
order.

Under the mods, three rows the other recompilations' mod menus have as
buttons: **Install Mods...**, which opens a file picker for mods, texture
packs and the zips they come in (several at once), installed as a drop on
the window is; **Open Mods Folder**, which shows it in the file
browser; and **Restart Game**, which closes the game and starts it
again with the mods as set. A carries each out. These three stand at the
foot of the list under a rule, the mods above them; with no mod in the
folder the room above them says "No mods yet" and, under it, "Mods change
or add to the game."
Restart asks first, as Exit Game does ("Press A again to restart, B to
stay" on a controller): the pages open over a course, and a restart loses it and anything
not saved at the lab. A mod dropped onto the window, the `.nrm` or the zip
it came in (as Thunderstore packages one), is checked and installed, a box
says so, and it loads at the next start; a zip left in `mods/` is unpacked
at the next start. A mod installed during play is listed at once, after
the others, with the value NEW, in the title's rainbow until its details
are opened; an update to a listed mod says on its help
line which version waits for the restart. A mod file this release will not
load (one made for another game, or one that needs a newer release) is
listed with the value Error and the reason. With an empty folder the page
says that instead ([Mods](MODS.md)).

When the last session did not close normally (a crash, or the game ended
from outside) and mods are on, the next start asks whether to turn the
mods off, so a mod that stops the game can be turned off without
editing `mods.json`; Options > Mods turns them back on.

Options > **Game**: the list's sixth row, under Mods, in the screen's own
font and rhythm, and the fifth row of the list the pause menu opens in a
course. Four rows. **Save File**: which of four save files the game
plays, File 1 (the file the port always had) to File 4, each a file of
its own under `saves/` that starts empty, so a family can share the
program; it takes effect at the next start, since the game reads its
save as it boots. The value says what each file holds: "File 1,
playing" for the one the game is playing, "File 2, empty" for one that has
never been saved to, and the day it was last saved for the others ("File
4, Oct 9", with the year when it is not this one); the help box names the
file in play for the whole session. When another file than the first is
in play, the title screen's bottom line says so ("Save 2"). **Autosave**:
Off or On, Off by default. The cartridge saves only when asked, at the
lab's Save. On, the game saves itself each time the lab opens with
anything the last save does not hold: after Oak's check, and back from the
Album, the Report or the title. It is the game's own save, the one the
lab's Save makes, with no text and no pause. After a new game started over
a saved one, it waits for the first save made by hand, so the old save is
not written over unasked. Off, the game saves only when asked, as on the
cartridge. **Restart
Game**: restarts the program, as the Mods page's row does, so a chosen file
is played at once; it asks first, and anything not saved at the lab is
lost. **Exit Game**: A turns the
help box into a question, and the second A closes the program the way
the window's close button does. B, or moving off the row, withdraws the
question, which names the buttons in your hand: "Press A again to close
the game, B to stay" on a controller, "Click again to close the game.
Right click to stay." with a mouse, "Press X again to close the game, Z
to stay" on a keyboard as shipped. It is the way to quit from a pad, on a
Steam Deck in particular.

## Hotkeys


The hotkeys are handled in `handle_settings_hotkey` in `src/settings.cpp`
(Esc in `src/main.cpp`). A hotkey that changes a setting also
marks `snapsettings.json` for writing. Keys marked *diagnostic* exist for
investigating the renderer and are not features.

| Key | Effect |
| --- | --- |
| F11 | Fullscreen on/off |
| F10 | Widescreen on/off |
| F9 | Anti-aliasing: off, 2x, 4x, 8x, off |
| F8 | Frame Rate mode: Original, Display, Manual |
| F7 | Speaker output: stereo/mono |
| F5 | Write `snapsettings.json` now |
| F4 | Camera interpolation on/off (see `src/settings.h` for why it is on) |
| F3 | *diagnostic* Ubershaders only |
| F2 | Overscan Crop on/off |
| F1 | *diagnostic* Frame holds inside a course |
| F6 | *diagnostic* Render-to-RAM on/off; inert unless started with `SNAP_STATS=1`, never saved |
| F12 | *diagnostic* Mark the moment in the statistics log (needs `SNAP_STATS=1`) |
| Home | *diagnostic* 2D rectangle interpolation on/off |
| End | *diagnostic* Effect-sprite naming on/off |
| [ / ] | Mouse Speed down / up, through the Controls page's steps; in a course the new speed fades in at the top of the picture, on a gray panel, and fades out two seconds after the last press |
| P | Save the photo on screen as a PNG in `photos/` (see "Photos"); the `photo` entry of `keys`, or the Save Photo row of Button Setup, moves it |
| Esc | Tap: the port's Options, on any screen (Esc, Select or Start closes them). Held a second and released: the quit question |
| Tab (held) | Fast forward, at the Controls page's Fast Forward speed; the `fast_forward` entry of `keys`, or the Fast Forward row of Button Setup, moves it, and names a pad button too (the right shoulder as shipped; ZR on a pad shaped like the N64's) |
| Space (held) | Slow motion, at the Controls page's Slow Motion speed, Off as shipped; the `slow_motion` entry of `keys`, or the Slow Motion row of Button Setup, moves it (the left stick pressed in, on a pad) |

## Photos


**P**, or the pad's **right stick pressed in** (its Capture or Share button, on a
pad with no right stick to press in), saves the photo on screen as a PNG
(the Save Photo row of the Button Setup page moves either, or puts the
photo on a mouse button):
the photo at the game's own resolution, pixel for pixel, with no scaling, no
frame and no text over it. Files go to `photos/` next to the executable, named
`snap_YYYYMMDD_HHMMSS_<course>_NN.png` (the course is left out if the game's
own record of it cannot be read), and the log prints `[SNAP] photo saved:
<path>` or the reason it was not: no photo has been rendered yet, no photo is
on screen, or render-to-RAM is off.

What is saved is the game's own buffer. Every photo the game shows you (the
picks after a course, Oak's check, the album, the report) is drawn the same
way: the game rebuilds the photo's saved state as objects and renders them
once into a 320x210 buffer in memory (the size it asks for varies by screen,
up to that), then shows that buffer as a sprite. With render-to-RAM on, which
it always is in ordinary play (only the F6 diagnostic under `SNAP_STATS=1`
turns it off), the rendered pixels are written back into that buffer, which is
what lets the game score photos at all, and the export writes that buffer's
rendered region out. Nintendo's 2007 Wii Virtual Console release added the
same thing (Select in the album posted the photo on screen to the Wii Message
Board), so this is an enhancement with a precedent, and one that draws nothing
on screen. The code is `src/photo_export.cpp`.

## Mods and texture packs

Writing a mod, and what the port does with one, has [its own page](MODS.md).


Two loaders are compiled in, and both run on every start; neither has any
content attached. The runtime this port is built on scans `mods/` for `.nrm`
mod containers, the format the other N64 recompilation projects use, and
loads the ones enabled in `mods.json` beside the executable; a mod must
target the game id `pokemonsnap`, and the game's Options screen has a Mods
page that turns each one on or off, orders them and opens their options
([MODS.md](MODS.md)). The renderer scans `texture_packs/` for RT64
replacement packs, a `.rtz` archive or a folder carrying an `rt64.json`,
loads them in alphabetical order with later packs winning, and does it once
at start-up, so the folder's contents are the switch. `README` files in both
folders say the same.

Nothing is bundled and nothing is curated. Mods are listed on
[Thunderstore](https://thunderstore.io/c/pokemon-snap-recompiled/), on the
port's page there; [MODS.md](MODS.md) says how to install one. No texture
pack exists for this game in RT64's format today, so for packs the port
links the format's specification rather than a list: RT64's
`TEXTURE-PACKS.md`, and the `texture_hasher` and `texture_packer` tools in
`lib/rt64/src/tools/`. Making a pack needs RT64's developer mode to dump
the textures a pack is keyed on; `SNAP_DEV=1` in the environment turns it
on for a launch. RT64 then takes F1 to F4 for its own panels, so Overscan
Crop's F2 and camera interpolation's F4 belong to it until the next launch.

The one-ROM rule: this port transforms the one cartridge you supply, and
that is the whole of it. Assets taken from another game's data, models from
another title, or a pack made from them are not something this project will
host, link, or help install.

## Faithful by default

The port behaves like the console by default, and every enhancement is
something you turn on, on the in-game **Graphics** page or with the
[hotkeys](#hotkeys). Three defaults are not literally the console's. Each is
one setting away from the original; the name in parentheses is its key in
the [settings file](#settings-file).

* The 3D picture is drawn at the window's resolution (`resolution_scale` 0;
  set 1 for 320x240).
* 2D content that would be scaled anyway is drawn sharp (`upscale_2d` 1;
  set 0 for the original pixels).
* The finished frame is put on screen with RT64's anti-aliased pixel
  scaling, not raw nearest pixels (`present_filter` 2; set 0 for the
  blocks).

### Higher frame rates and photo scoring

Two parts of the game read back the frame it has just drawn. Photo scoring
draws the photographed Pokémon again and counts its pixels. The
viewfinder's red focus dot is found by copying tiles of the color buffer.

Frame interpolation (Frame Rate set to Display or Manual) shows frames the
game never drew. While it is on, the window title says
`interpolation ON (F8)`. Colors the game steps once per frame are blended
too. The fade to black between screens is one: it is a full-screen
rectangle whose transparency the game moves once per tick. When the
interpolation matches that draw to the same draw in the frame before, it
blends the color between the two, so the fade moves at the display's rate
like everything behind it.

Photo scoring was measured with interpolation on: five photos, and the
game's own pixel counts came out exactly the same. The readback uses the
frames the game draws, not the ones made in between. The focus dot has not
been measured again under interpolation, so it is still unverified.
Original, the Frame Rate row's first choice, is the default because it is
the console's rate.

### Anti-aliasing, Widescreen and photo scoring

RT64 draws every frame twice: once for the picture, and once at the
console's own resolution into memory, where the game reads it back. Since
1.1.7 that second copy is drawn at one sample whatever the Anti-Aliasing
row says, and the picture keeps its MSAA. Before, the samples reached the
photo check: MSAA 8x moved its pixel counts at the edges of things and, on
the Beach tape, the points of 14 photos of 21. The focus dot's tiles and
the photos the game makes come from the same copy, so with Photo Detail off
the album's photos are now as without MSAA (read from the code). On Nov 10
the Beach tape gave the photo check the same bytes with MSAA 8x as without
it, and the same points, on Direct3D 12 and on Vulkan.

Widescreen widens what is drawn, not what a photo lists. Each frame, the
cartridge decides which Pokémon a photo taken then may list, twelve at
most, with a test made for the 4:3 picture. Since 1.1.7 that test stays the
cartridge's in a wide window too; only the drawing takes the wider bound.
Before, a wide window could list a Pokémon from the edges with no pixel in
the photo.

## Settings file


`snapsettings.json` is written about 750 ms after the last change (so a slider
costs one write), and on exit if anything is unsaved; the previous file is
kept as `snapsettings.json.bak` and read if the main file is missing or does
not parse. Keys are the field names of `struct Settings` in `src/settings.h`;
the defaults below are that file's.

| Key | Default | Meaning |
| --- | --- | --- |
| `fullscreen` | `false` | saved as set; the window opens windowed and goes fullscreen a moment later when the file says so (a window created fullscreen comes up with broken chrome), and the Snap Station's own relaunches return in the state the print started in |
| `window_maximized` | `false` | the window was maximized when the port last saw it, and opens maximized; `SNAP_WINDOW=WxH` wins over it |
| `widescreen` | `false` | RT64 Expand: a true wider field of view in a course, as wide as the window's own shape (16:9, 16:10, 21:9 or wider), not a stretch; the film counter sits against the picture's right edge and the R and Z icons slide out to it; the title, the lab and the other 4:3 screens sit in black bars. Pokémon and effect sprites at the edges are kept ([Known issues](KNOWN-ISSUES.md)); a photo lists only the Pokémon the cartridge would ([photo scoring](#anti-aliasing-widescreen-and-photo-scoring)) |
| `msaa` | `0` | 0, 2, 4 or 8: the picture's samples; the copy the game reads back is drawn at one ([photo scoring](#anti-aliasing-widescreen-and-photo-scoring)); held to the highest level the card offers, and the file rewritten when held; a level that failed with Super Sampling at 1x is marked in `snap64.gpu_failed`, and the next start holds below it |
| `fps_mode` | `0` | 0 Original, 1 Display refresh, 2 Manual (`fps_manual_target`) |
| `fps_manual_target` | `120` | the rate a number on the Frame Rate row holds; a value not on the row shows as the nearest of its eight and becomes it once the page is edited |
| `stereo` | `true` | the game's own Stereo/Mono flag (`hq_sound` is read as a legacy name) |
| `master_volume`, `music_volume`, `sfx_volume`, `shutter_volume` | `100` | percent, in steps of ten |
| `mute_unfocused` | `false` | silence while another window has focus |
| `three_point_filtering` | `true` | the console's texture filter (Texture Filter: Authentic) |
| `crop_enabled` | `false` | Overscan Crop |
| `crop_left`, `crop_right`, `crop_top`, `crop_bottom` | `16`, `16`, `12`, `12` | pixels hidden per side when the crop is on |
| `intro_fix` | `false` | Cutscene Fix: skips the one frame the console drew from inside the player model at the end of the Beach and River intros; lets Pikachu and the Zero-One go fully off the title screen, where the cartridge hides each one at once while part of it still shows at the left edge; keeps the river's water flowing through the opening movie, where the cartridge's stops after about 3.3 seconds; and keeps effect particles, such as a sleeping Vileplume's smoke, until all of each has left the picture, where the cartridge drops each one as its center reaches the edge |
| `photo_detail` | `false` | Photo Detail: Off draws Oak's photos and the album at native pixels as the console did; On serves them from the renderer's full-resolution render |
| `pokemon_detail` | `false` | Pokemon Detail: every Pokémon in a course has a near model and a simpler far one, and the cartridge picks by distance. Off draws them as the cartridge does; On draws the near model wherever the far one would be. A Pokémon still appears and disappears at the cartridge's distance, and scores and photos do not change |
| `jynx_vc` | `false` | Jynx Recolor, Jynx's face and hands: Off: the cartridge's black; On: the purple of the re-releases, matched to a published Virtual Console screenshot |
| `save_file` | `1` | Save File on the Game page: 1 plays `saves/pokemonsnap.bin`, 2 to 4 play `saves/pokemonsnap-2.bin` and on, each its own file starting empty (the file appears when the game first saves); read at the next start |
| `autosave` | `false` | Autosave on the Game page: On, the game's own save runs each time the lab opens with anything the last save does not hold; Off, the game saves only when asked, as the cartridge does |
| `wide_hud` | `false` | Wide HUD: On puts the film counter against the wide picture's right edge and slides the R and Z icons out to it; Off leaves both at the 4:3 picture's edge, as the cartridge has them |
| `hud` | `0` | HUD: 0 Original, the cartridge's; 1 Film Only, the button and item icons hidden in a course; 2 Off, the film counter too. With the camera down and raised; the viewfinder, its reticle and a Pokémon's name always show |
| `interpolate_camera` | `true` | interpolate the view as well as objects (F4; no row on the Graphics page) |
| `snap_station` | `false` | keep the Snap Station on port 4 from the title menu on, every start (see [SNAP-STATION.md](SNAP-STATION.md)) |
| `pad_enabled` | `true` | `false` makes the port ignore every pad: none is opened, and the keyboard and mouse carry on |
| `pad_layout` | `0` | how a pad's shoulders and triggers are read (Pad Preset) on a pad `pad_presets` has no entry for: `0` Auto, by the pad's ids and then its name, `1` Standard, the Xbox-style layout the defaults describe, `2` N64, a pad shaped like the N64's (the Switch Online N64 controller), whose L, R and Z are L, R and Z |
| `pad_presets` | `{}` | each pad's own Pad Preset, by its vendor and product ids: `{"057E:2019": 2}`; Steam's virtual pad standing for a pad is that pad's ids and ` Steam` (`"057E:2019 Steam"`), since its buttons arrive laid out by Steam already |
| `pad_sticks_swapped` | `false` | the right stick aims and the left works the C buttons (Stick Swap) |
| `pad_deadzone` | `15` | the aiming stick's dead zone in percent of full travel, 0 to 40 in steps of five (Dead Zone) |
| `fast_forward_speed` | `1` | the speed the held fast-forward key runs the game at: 1 Off, 2, 3 or 4 (Fast Forward). Off as shipped; a file that held 3, the old default, is set to 1 once |
| `fast_forward_reset` | `true` | written to every file: the one change of a stored 3 to Off has been made, so a 3 chosen afterwards is kept |
| `slow_motion_speed` | `1` | how much slower the held slow-motion key runs the game: 1 Off, 2 half speed, 4 a quarter (Slow Motion) |
| `mouse_aim` | `true` | the mouse aims while a course runs and the window has focus ("Controls"), but not during the title's attract demo, which only A or Start ends, as on the cartridge (a click is A); its buttons work whenever the window has focus, through `keys` |
| `custom_pointer` | `true` | the pointer on the menus is the port's own, an arrow carrying a camera lens whose shutter closes on a click; `false` keeps the system's. The Controls page's Pointer row (Camera or System) sets it |
| `pointer_always` | `false` | `true` keeps the pointer on every screen that takes the mouse, whatever was pressed last and however long it sits still; `false` hides it after a key or pad press, as "Controls" says. It still goes for a ride or a cutscene. The Controls page's Pointer Shows row (Auto or Always) sets it |
| `mouse_sensitivity` | `1.0` | angle per pixel of mouse: 1 is a full turn in about 2500 pixels, 2 twice as quick, 0.5 half; 0.05 to 10 |
| `mouse_invert_y` | `false` | mouse forward, or the pad's front rising, tilts the view down (Camera Tilt: Reverse) |
| `mouse_zoom_speed` | `0.5` | the mouse's speed while zoomed in, as a share of `mouse_sensitivity`; 0.25 to 1 (Zoom Speed) |
| `gyro_aim` | `0` | the pad's gyro aims the camera: 0 off, 1 in a course, 2 only while zoomed in (Gyro Aim) |
| `gyro_sensitivity` | `1.0` | multiplies the gyro's natural scale; 0.05 to 4 (Gyro Speed) |
| `keys` | the table under "Controls" | what presses each input: SDL key names, the mouse names, and `"Pad "` plus SDL's controller button or axis name; one or a list |
| `graphics_api` | `0` | 0 Direct3D 12, 1 Vulkan (RT64's other backend and the one the Linux build uses; run here on an AMD card through the replays, and an escape hatch if D3D12 fails); restart |
| `downsample` | `1` | Super Sampling factor, 1 to 8; held to what the card's memory carries at the screen's size with the anti-aliasing chosen, and the file rewritten when held; a target the card still cannot make ends the run with a message, marks the setting in `snap64.gpu_failed` in the data folder, and the next start holds the factor below it; at 1x the anti-aliasing is lowered one level instead, then Color Depth is set to Standard, then Render Scale is halved, one setting at each failed start; deleting `snap64.gpu_failed` forgets the mark |
| `resolution_scale` | `0` | 0 follows the window; 1-8 caps the render scale in multiples of 320x240 |
| `present_filter` | `2` | 0 nearest, 1 linear, 2 RT64's anti-aliased pixel scaling |
| `upscale_2d` | `1` | 0 original pixels, 1 only content that scales anyway, 2 everything sharp, which can put a line under a logo and a fringe around a keyed sprite (seen on a Steam Deck) |
| `dither_noise` | `true` | the console's post-blend dither |
| `color_depth` | `0` | 0 RT64 decides, 1 console-accurate 8-bit, 2 high precision; restart |
| `triple_buffering` | `false` | restart |
| `ubershaders_only` | `false` | diagnostic |

`render_to_ram` is never read from or written to the file.

Environment variables the executable reads: `SNAP_WINDOW` (window size),
`SNAP_SKY_DRUM=original` (draws every course's sky as the cartridge does,
with the lines at its drum's joins, instead of the port's finer drum;
`=mark` paints the sky picture's two edge columns red, to see the joins),
`SNAP_CLOCK=HH:MM` (holds the clock a mod reads at that time of day;
`HH:MMxN` starts there and runs N times as fast),
`SNAP_STATS` (statistics and the diagnostic keys), `SNAP_MUTE`, `SNAP_RECORD`
and `SNAP_REPLAY` (input recording and replay), the `SNAP_PCAP_*` family
(presented-frame capture; `SNAP_PCAP_ATFRAME` keys captures to game frames,
which do not drift between runs the way input readings do),
`SNAP_PHOTO_AUTOEXPORT` (with `SNAP_STATS`: every photo the game renders is
saved to `photos/` without a key press, so a replay can prove the export),
`SNAP_ZDUMP_EVERY` and `SNAP_ZDUMP_START` (with `SNAP_STATS`: the game's
z-buffer dumped from memory on a reading schedule), `SNAP_FX_TAGS=0` (the
effect system's rectangles left unnamed), `SNAP_DEV` (RT64's developer
mode, "Mods and texture packs") and `SNAP_MENU_FONT_DUMP` (the harvested
menu font written out). They are development switches; the source is their
documentation.

## Every course open


The game opens its courses in its own order, and that order is the game;
the port does not change it and has no switch that does. But a save with
every course already open has real uses -- checking a later course on a new
machine, a stream that wants the Volcano without an hour of Beach first, a
save that was lost -- so the repository carries the tool that makes one,
`tools/unlock_save.py`. It reads a copy of your `saves/pokemonsnap.bin`,
sets the highest-unlocked course to Rainbow Cloud, gives the Apple, the
Pester Ball, the Poké Flute and the Dash Engine, marks the tutorial done,
and writes the result with the game's own checksum; your Pokémon Report,
your album and the ending flags are left exactly as they were, so the report
still fills as you earn it. It needs only Python 3:

    python tools/unlock_save.py saves/pokemonsnap.bin unlocked.bin

Then, with the game closed, keep your original somewhere safe and put
`unlocked.bin` in `saves/` as `pokemonsnap.bin`. The tool refuses a file
whose checksum it cannot reproduce, so it cannot be run on anything but a
real save, and it never touches the file it reads.
