# MyFolders 2.0

PS4-style folders on the PS5 home screen, inside the PS5's own interface. No browser page and no internet.

## Use
1. Jailbreak, load **kstuff-ng**, wait 10 seconds.
2. Send `MyFolders.elf` to the ELF loader (port 9021).
   On Linux Mint: `nc -q0 PS5-IP 9021 < MyFolders.elf`
3. Wait for "MyFolders is ready" (up to a minute; the home screen reloads once).
4. Press **Options** on a game > **Add to Folder**.
5. Press **Options** on a folder > **Edit**, **Rename** or **Delete Folder**. On the Edit page, L1/R1 moves a game.

Load it again after every reboot. Without it your games show normally, and your folders come back the next time it runs.
Limits: 16 folders, 64 games in each. Folder names can hold 32 Arabic or 64 English letters.

Do not run it together with nexHEN or with Home Screen Manager's folders.

## Files on the console
- `/data/myfolders/folders.json`: your folders
- `/data/myfolders/logs/loader.txt` and `shellui.txt`: logs
- Version 1 folders are moved over at the first start. Its hidden games are shown again and its browser tiles are removed.

## How it works
The loader puts a small module into the home screen program (`SceShellUI`). The module groups the games of a folder
into one tile, and the tile opens the PS5's Game Library showing only those games. Only memory is changed: system files
and the home screen database are left alone (the one exception is undoing version 1).

Safety: it does not start without kstuff, does not start next to nexHEN, removes its changes if this firmware's home
screen is not what it expects, stops if the home screen restarts within 90 seconds, and skips one start after a crash.

**Status:** builds cleanly and passes desktop tests. Not yet tested on a real PS5.

## Build
Needs clang/LLVM and the SDK from https://github.com/ps-payload-dev/sdk, with its libc++, in `/opt/ps-payload-sdk/ps5`.

    make          # MyFolders.elf
    make test     # desktop tests (Node.js)

- `loader/`: finds the home screen and adds the module
- `module/`: the folders (C++), `module/scripts/`: the part that runs in the home screen (JavaScript)
- `legacy/`: undoes version 1
- `common/`, `deps/`: shared code and libraries

## Credits and licence
GPL-3.0-or-later. The home screen folders are the work of **ItsJokerZz** and contributors (nexHEN 1.10), which builds on
etaHEN (LightningMods). MyFolders keeps only the folder part, changed in December 2026. `deps/` holds NineS, lib-ptrace,
elfldr, HDE (from MinHook), TinyXML-2 and JSON for Modern C++ under their own licences. `legacy/` comes from Home Hider
and Home Screen Manager; SQLite is public domain.
