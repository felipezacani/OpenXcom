# OpenXcom [![Workflow Status][workflow-badge]][actions-url]

[workflow-badge]: https://github.com/fzacani/OpenXcom/actions/workflows/build.yml/badge.svg
[actions-url]: https://github.com/fzacani/OpenXcom/actions

OpenXcom is an open-source clone of the popular "UFO: Enemy Unknown" ("X-COM:
UFO Defense" in the USA release) and "X-COM: Terror From the Deep" videogames
by Microprose, licensed under the GPL and written in C++ / SDL.

See more info at the [website](https://openxcom.org)
and the [wiki](https://www.ufopaedia.org/index.php/OpenXcom).

Uses modified code from SDL\_gfx (LGPL) with permission from author.

## About this fork

This is a personal fork of [OpenXcom Extended](https://github.com/MeridianOXC/OpenXcom)
(OXCE). It ports the game to SDL3 and adds full controller support, so the
game can be played from the couch, almost entirely without a mouse or keyboard.
Savegames and `options.cfg` stay compatible with other OXCE builds.

### SDL3 port

- The game runs on [SDL3](https://www.libsdl.org), SDL3\_image and
  SDL3\_mixer instead of SDL 1.2, which is long unmaintained.
- SDL\_gfx, which has no SDL3 version, is no longer needed: the few lines,
  circles and polygons it drew are drawn by the game itself, pixel for pixel
  the same.
- The Pixellate OpenGL shader compiles on macOS, where it showed a black
  screen.
- The `deps` folder holds the official SDL3 packages for Visual C++, and a
  GitHub Actions workflow builds the game on Windows, Linux and macOS.

### Controller support

Any controller SDL3 recognizes as a gamepad works. It was tested with a
PlayStation 5 DualSense, so the buttons are named the PlayStation way below
and in the game. Pick up the controller at any time to use it, and move the
mouse to go back.

**L3 shows a help window with the controls of the current screen**, so the
tables below are only an overview.

On menus and other screens:

| Button | Action |
| --- | --- |
| D-pad / left stick | Move between buttons and lists |
| Left stick up / down | Scroll a long list |
| L1 / R1 | Previous / next button, skipping lists |
| Square / Triangle | A list row's down / up arrow (amounts, order) |
| Right stick | Move the cursor |
| Cross | Click |
| Circle | Back |

On the geoscape:

| Button | Action |
| --- | --- |
| Left stick | Spin the globe |
| Right stick | Move the cursor |
| L2 / R2 | Zoom out / in |
| L1 / R1 | Previous / next button on the top bar |
| Square / Triangle | Slower / faster time |
| Cross / Circle | Click / back |
| Options | Options menu |

On the base screen, the focus moves facility by facility. Cross opens a
facility's screen, Square dismantles it, Triangle opens its Ufopaedia entry,
and L2 / R2 switch between bases.

In battle:

| Button | Action |
| --- | --- |
| Left stick | Scroll the map |
| Right stick | Move the destination marker (with a path preview), or aim |
| Cross | Select, walk or fire |
| Circle | Cancel, or turn to face |
| L1 / R1 | Previous / next soldier |
| L2 / R2 | Left / right hand item |
| D-pad up / down | View the level above / below |
| D-pad left / right | Toolbar buttons |
| Square | Kneel / stand up |
| Triangle | Inventory |
| R3 | Deselect the soldier for a free cursor |
| Share / touchpad | End the turn |
| Options | Options menu |

Aimed actions open a list of the visible targets, with free aiming as a
fallback, and the area a soldier can reach is outlined on the map. After a
shot, Cross fires at the same target again; the list opens again once it's
down, and Circle cancels the aim to pick another. The list names aliens by
race only, as their rank takes a mind probe to learn. Cross also continues
past the next turn's screen.

In the inventory, the D-pad moves item by item. Cross picks an item up; while
it's held, left / right cycle through the places it can go, the weapons it
loads and the Unload button, and Cross puts it down. Circle puts it back,
or closes the inventory, as does Triangle, and L1 / R1 switch soldiers.

### Other changes

- **New geoscape layout**, for mouse players too: the right sidebar is gone,
  its buttons are a bar across the top, and the globe uses the whole screen.
  The time, date, funds and time speed are shown in the top right corner.
  Funds are always shown, so the Show Funds option is gone.
- New bases suggest their region as a name, and new saves suggest the game's
  date and time, so they can be confirmed without typing.
- Unloading a weapon with the other hand full puts the ammo in the belt or
  backpack before the ground.

### Not done yet

- Text that has to be typed, like renaming soldiers, still needs a keyboard.
- MIDI music is silent on macOS, as SDL3\_mixer has no native MIDI there; use
  Adlib music instead.

## Installation

OpenXcom requires a vanilla copy of the X-COM resources -- from either or both
of the original games.  If you own the games on Steam, the Windows installer
will automatically detect it and copy the resources over for you.

If you want to copy things over manually, you can find the Steam game folders
at:

    UFO: "Steam\SteamApps\common\XCom UFO Defense\XCOM"
    TFTD: "Steam\SteamApps\common\X-COM Terror from the Deep\TFD"

Do not use modded versions (e.g. with XcomUtil) as they may cause bugs and
crashes.  Copy the UFO subfolders to the UFO subdirectory in OpenXcom's data
or user folder and/or the TFTD subfolders to the TFTD subdirectory in OpenXcom's
data or user folder (see below for folder locations).

## Mods

Mods are an important and exciting part of the game.  OpenXcom comes with a set
of standard mods based on traditional XcomUtil and UFOExtender functionality.
There is also a [mod portal website](https://openxcom.mod.io/) with a thriving
mod community with hundreds of innovative mods to choose from.

To install a mod, go to the mods subdirectory in your user directory (see below
for folder locations).  Extract the mod into a new subdirectory.  WinZip has an
"Extract to" option that creates a directory whose name is based on the archive
name.  It doesn't really matter what the directory name is as long as it is
unique.  Some mods are packed with extra directories at the top, so you may
need to move files around inside the new mod directory to get things straighted
out.  For example, if you extract a mod to mods/LulzMod and you see something
like:

    mods/LulzMod/data/TERRAIN/
    mods/LulzMod/data/Rulesets/

and so on, just move everything up a level so it looks like:

    mods/LulzMod/TERRAIN/
    mods/LulzMod/Rulesets/

and you're good to go!  Enable your new mod on the Options -> Mods page in-game.

## Directory Locations

OpenXcom has three directory locations that it searches for user and game files:

<table>
  <tr>
    <th>Folder Type</th>
    <th>Folder Contents</th>
  </tr>
  <tr>
    <td>user</td>
    <td>mods, savegames, screenshots</td>
  </tr>
  <tr>
    <td>config</td>
    <td>game configuration</td>
  </tr>
  <tr>
    <td>data</td>
    <td>UFO and TFTD data files, standard mods, common resources</td>
  </tr>
</table>

Each of these default to different paths on different operating systems (shown
below).  For the user and config directories, OpenXcom will search a list of
directories and use the first one that already exists.  If none exist, it will
create a directory and use that.  When searching for files in the data
directory, OpenXcom will search through all of the named directories, so some
files can be installed in one directory and others in another.  This gives
you some flexibility in case you can't copy UFO or TFTD resource files to some
system locations.  You can also specify your own path for each of these by
passing a commandline argument when running OpenXcom.  For example:

    openxcom -data "$HOME/bin/OpenXcom/usr/share/openxcom"

or, if you have a fully self-contained installation:

    openxcom -data "$HOME/games/openxcom/data" -user "$HOME/games/openxcom/user" -config "$HOME/games/openxcom/config"

### Windows

User and Config folder:
- C:\Documents and Settings\\\<user\>\My Documents\OpenXcom (Windows 2000/XP)
- C:\Users\\\<user\>\Documents\OpenXcom (Windows Vista/7)
- \<game directory\>\user
- .\user

Data folders:
- C:\Documents and Settings\\\<user\>\My Documents\OpenXcom\data (Windows 2000/XP)
- DATADIR build flag
- C:\Users\\\<user\>\Documents\OpenXcom\data (Windows Vista/7/8)
- \<game directory\>
- . (the current directory)

### Mac OS X

User and Config folder:
- $XDG\_DATA\_HOME/openxcom (if $XDG\_DATA\_HOME is defined)
- $HOME/Library/Application Support/OpenXcom
- $HOME/.openxcom
- ./user

Data folders:
- $XDG\_DATA\_HOME/openxcom (if $XDG\_DATA\_HOME is defined)
- $HOME/Library/Application Support/OpenXcom (if $XDG\_DATA\_HOME is not defined)
- DATADIR build flag
- $XDG\_DATA\_DIRS/openxcom (for each directory in $XDG\_DATA\_DIRS if $XDG\_DATA\_DIRS is defined)
- /Users/Shared/OpenXcom (if $XDG\_DATA\_DIRS is not defined or is empty)
- . (the current directory)

### Linux

User folder:
- $XDG\_DATA\_HOME/openxcom (if $XDG\_DATA\_HOME is defined)
- $HOME/.local/share/openxcom (if $XDG\_DATA\_HOME is not defined)
- $HOME/.openxcom
- ./user

Config folder:
- $XDG\_CONFIG\_HOME/openxcom (if $XDG\_CONFIG\_HOME is defined)
- $HOME/.config/openxcom (if $XDG\_CONFIG\_HOME is not defined)

Data folders:
- $XDG\_DATA\_HOME/openxcom (if $XDG\_DATA\_HOME is defined)
- $HOME/.local/share/openxcom (if $XDG\_DATA\_HOME is not defined)
- DATADIR build flag
- $XDG\_DATA\_DIRS/openxcom (for each directory in $XDG\_DATA\_DIRS if $XDG\_DATA\_DIRS is defined)
- /usr/local/share/openxcom (if $XDG\_DATA\_DIRS is not defined or is empty)
- /usr/share/openxcom (if $XDG\_DATA\_DIRS is not defined or is empty)
- the directory data files were installed to
- . (the current directory)

## Configuration

OpenXcom has a variety of game settings and extras that can be customized, both
in-game and out-game. These options are global and affect any old or new
savegame.

For more details please check the [wiki](https://ufopaedia.org/index.php/Options_(OpenXcom)).

## Development

OpenXcom requires the following developer libraries:

- [SDL](https://www.libsdl.org) 3.4 or newer (libsdl3)
- [SDL\_mixer](https://github.com/libsdl-org/SDL_mixer) 3 (libsdl3-mixer)
- [SDL\_image](https://github.com/libsdl-org/SDL_image) 3 (libsdl3-image)

Builds of these for Visual C++ are included in the `deps` folder.

The source code includes files for the following build tools:

- Microsoft Visual C++ 2010 or newer
- Xcode
- Make (see Makefile.simple)
- CMake

It's also been tested on a variety of other tools on Windows/Mac/Linux. More
detailed compiling instructions are available at the
[wiki](https://ufopaedia.org/index.php/Compiling_(OpenXcom)), along with
pre-compiled dependency packages.
