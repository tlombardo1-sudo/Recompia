# Building the game for Xbox Dev Mode

Experimental: the game has never been run this way.

## Install on the PC (Windows 10 or 11, 64-bit)

- Visual Studio Build Tools, with "Desktop development with C++" (includes the Windows SDK and CMake)
- LLVM 23, in `C:\Program Files\LLVM`
- Ninja, on PATH
- Python 3.13, on PATH
- Git

## Get the files

1. `git clone -b xbox-probe https://github.com/tlombardo1-sudo/Recompia`
2. From GitHub's Actions tab, download `xbox-dozen` and unzip it to get `RecompiaProbe.appx`.
3. Have your own decrypted dump of game update 3.0.0 as folders (`exefs` and `romfs`).

## If your dump is a .nup

    python -m pip install zstandard
    python tools\xbox-game\unpack_nup.py C:\dump\game.nup C:\dump\game

It writes `exefs` and `romfs` under `C:\dump\game` and checks the game version.

## Build

In PowerShell, in the `Recompia` folder:

    powershell -ExecutionPolicy Bypass -File tools\xbox-game\build_xbox_game.ps1 -Exefs D:\recompia\exefs -DozenAppx C:\Downloads\RecompiaProbe.appx

The package is `out\RecompiaGame.appx`. It contains code from your dump: keep it to yourself and never upload it.

## The USB drive

    <USB>:\recompia\exefs\   main, sdk, subsdk0, rtld
    <USB>:\recompia\romfs\   the game data

With an update dumped apart from the base game, `romfs` must hold the base game's files with the update's copied over them.

## On the Xbox

Install through Device Portal (it replaces the test app), set the type to Game, run it. Send back `xbox.txt` and `pkp.log`
from the app's `LocalState` folder.
