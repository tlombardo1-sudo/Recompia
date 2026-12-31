# Xbox Dev Mode: where the port stands (31 December 2026)

Tested on a Series X with game 3.0.0, app type Game (5120 MiB), game files and settings on USB (`<drive>:\recompia`).

## Works
- Patched Dozen (Vulkan on D3D12), the window, the fixed guest address layout.
- The recompiled game boots, reads its files, creates its save on the USB and presents about 200 frames (about 4 seconds).

## Blockers
1. **Memory.** About 9 s after start a lazy heap commit fails (error 1455, the app's limit), about 2.1 GiB into the heap. Lower
   graphics memory settings (texture cap, shadow scale, smaller pool copies and upload buffers) did not move it in any useful way.
   Not yet known: what holds the rest of the 5120 MiB. Next step: log the process footprint and video memory once a second
   (memguard only logs every 30 s, so a PC rebuild is needed).
2. **Shaders.** No shader cache: draws are skipped ("no translated shader"). The cache has to be made from your own game
   on a PC (`[nvn] dump_missing` + `spirv_harness`, or the desktop setup), then `[nvn] shader_cache` can point at a copy on
   the USB. No rebuild needed for that part.

## To continue (needs a PC)
`git pull`, then `tools/xbox-game/build_xbox_game.ps1` (see README.md). Settings can be changed without a PC by the
"Recompia Settings" app (`runtime/apps/xbox_demo.cpp`, built by the "Xbox app build" workflow).
