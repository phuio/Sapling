# Sapling

An emulator for Acorn's 8-bit computers, written for the Mac as a native Cocoa app.
It covers the BBC Micro Model B (8271 or 1770 disc controller), Model B+, Master 128,
Acorn Electron, and Electron with Plus 3.

## Build and run

You need Xcode or Apple's Command Line Tools (`xcode-select --install`). In Terminal:

    cd path/to/Sapling
    bash build.sh
    open Sapling.app

`bash build.sh universal` builds for Intel and Apple silicon together. macOS 11 or later.

## ROM images

The operating systems and BASIC are still copyright, so they aren't included. On first run,
choose a folder containing ROM images, such as the `roms` folder of another emulator. Files
are recognised by their contents, whatever their names.

| Machine | Needs |
| --- | --- |
| Model B | OS 1.20, BASIC II, Acorn DFS 0.9 or 1.2 |
| Model B with 1770 | OS 1.20, BASIC II, Acorn 1770 DFS (ADFS 1.30 optional) |
| Model B+ | OS 2.00, BASIC II, Acorn 1770 DFS (ADFS 1.30 optional) |
| Master 128 | MOS 3.20 or 3.50 as one 128K file |
| Electron | OS 1.00, BASIC II |
| Electron with Plus 3 | the same, and the Plus 3's ADFS 1.00 |

They are copied to `~/Library/Application Support/Sapling/ROMs`.

## Discs and tapes

- Discs: SSD, DSD, ADF, ADS, ADM, ADL. Tapes: UEF.
- **Changes to a disc are saved to its file.** Use File > Drive > Write-Protect to prevent that.
- File > Open and Start inserts a disc or tape and runs it. Dropping a file on the window only inserts it.

## Keys

| BBC | Mac |
| --- | --- |
| BREAK | F12 or Command-B |
| SHIFT-BREAK (start disc) | Shift-Command-B |
| f0, f1 to f9 | F10, F1 to F9 (hold fn on a laptop) |
| COPY | F11 or End (fn-right arrow) |

View > Show Keyboard (Command-K) shows the emulated machine's own keyboard, which you can click.
SHIFT, CTRL and the Electron's FUNC stay down until the next key. SHIFT then BREAK starts a disc.
On the Electron, click SHIFT then CAPS LK to turn caps lock on or off.

## Software from the web

File > Get Software Online opens the BBC Micro Games Archive (Command-G) or Stairway to Hell
(Shift-Command-G) in a small browser window. Click a disc, tape or play link and Sapling fetches that
file and starts it. Files are kept in `~/Library/Application Support/Sapling/Games` (File > Show
Downloaded Games). ZIP files work too, there and anywhere else you open files.

Names containing `_RUN` mark tapes started with `*RUN`; `-E00` marks discs that need a Master.

## Music 500 and Music 5000

Machine > Music Synthesiser plugs in either one (the Music 500 on a Model B only) and restarts the
machine. The Music 5000's software also needs the AMPLE Nucleus ROM, imported like the others; the
Music 500's comes on its own disc or tape. Their sound is in stereo.
The fitted one appears under the tape deck, with level lights.

## Machine states

File > Save Machine State (Shift-Command-S) stores the whole machine at that moment in a `.sapling` file,
and Open Machine State (Shift-Command-O) brings it back. Dropping or double-clicking one works too.

The file holds the machine, not the discs, tape or ROMs: it notes where those files are and expects to
find them there. The Master's `*CONFIGURE` settings aren't part of it.

## Drives and tape deck

The drives and keyboard are panels attached to the main window, and move with it.

View > Show Drives and Tape (Command-J) shows the disc drives and cassette recorder, with the name of
the image in each. Click a drive or the cassette to insert an image, or drop a file on it.

## Border

View > Border sets how much of the black surround shows: Full (as on a television), Narrow or None.
Use Full for programs with oversized screens, which spread into it.

## Speed

Machine > Speed offers 100%, 200%, 500%, 1000% and Full Speed (Command-T, and again for normal).
Sound plays at a higher pitch at 200%, and is silent when faster. Sapling always starts at 100%.

## Keyboard layouts

Machine > Keyboard switches between matching characters (for typing) and matching key
positions (for games, where Option is CAPS LOCK).

## Not emulated

Second processors (Tube), Econet, speech, printer, Music 2000/3000/4000, Master Compact, and
copy-protected disc formats (HFE, FSD).

## Source

- `core/`: the machines, in portable C++17. `music` is the Music 500/5000. `cpu6502`, `via`, `bbcvideo` (6845 and Video ULA),
  `saa5050` (Mode 7), `disc` (8271 and 1770), `tape`, `bbc`, `electron`.
- `mac/`: the app. `emu` runs a machine on its own thread; `main.mm` is the interface.
- `tools/headless.cpp`, `tests/cputest.cpp`: command-line test tools. Build them with `make`.
