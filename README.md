# Turok engine

> **Made with AI.** Almost all of the code, documentation and tests in this repo were written by AI agents
> (Claude), directed and play-tested by a person. None of it is offered to the upstream projects it builds on, which
> don't take AI-written code.

The code the static recompilations of the N64 Turok games share, written once. Acclaim's Turok 2 engine family
(Turok 2: Seeds of Evil, Turok: Rage Wars, Turok 3: Shadow of Oblivion) runs its code through the TLB rather than from
kseg0, has no decompilation, and drives the hardware in ways the runtime doesn't expect, so a recompilation of any of
them needs the same things done. What is here is written against a short list of each game's own names and addresses.
Each game has this repo as a submodule, `lib/turok-engine`, pinned at a commit:
[Turok 2: Recompiled](https://github.com/n64hub/turok-2-recomp), [Turok 3: Recompiled](https://github.com/n64hub/turok-3-recomp)
and [Turok: Recompiled](https://github.com/n64hub/turok-recomp) so far. Turok: Dinosaur Hunter came before the family's
TLB-mapped code and runs all of its code in kseg0, so it uses the finder, the Controller Pak, the FPU mode,
osClockRate and widescreen, and none of the TLB views or the VM server.

It holds no ROM and nothing made from one, and builds only as part of a game. Much of it began in
[PaxDino](https://github.com/wootbeer/PaxDino) (GPL-3.0), Turok: Rage Wars' recompilation; each file taken from it
says so.

## What is here

- `docs/rom_layout.md`: where the games' code is in the ROM, where it runs (the TLB mappings), and what that means for
  the symbols, the runtime and the web.
- `docs/render_to_ram.md`: why the games run without RT64's copy of each frame into RDRAM, and how that was checked.
- `docs/input_lag.md`: where the time from a press to the picture goes in the games' own frames, and what each
  game's order and pacing cost it.
- `tools/gen_syms.py`: the function finder. It writes a game's `syms/` (the symbols N64Recomp reads) from the ROM
  and the game's `syms/layout.toml`, with no decompilation: spimdisasm's functions, jal targets, code pointers made
  in code and in data, stack-frame setups, the gaps between, with jump tables' case labels and the data fragments the
  toolchain left in the text kept out, and libultra named by n64sym's signatures. Its header says how.
- `src/tlb_views.cpp`: the TLB-mapped code where the recompiled code reads and calls it. It opens the pages of every
  section below kseg0, fills them from the ROM and registers their functions there, and maps the ROM regions the
  game's own VM server hands out (`turok_vm_map_rom_region`). Also the FPU's FR mode the boot code leaves set, for
  every thread.
- `src/pi_dma.cpp`: the game's own DMA thread, which calls osPiRawStartDma itself and waits on OS_EVENT_PI
  (`turok_pi_raw_start_dma`, `turok_set_pi_event`), and osClockRate (`turok_set_clock_rate`).
- `src/audio.cpp`: the audio thread's pace, osAiGetStatus reporting a full FIFO once about two retraces of audio are
  queued (`turok_ai_get_status`). With RSPRecomp's audio microcode, which a game recompiles from its own ROM, that is
  the audio setup.
- `src/controller_pak.cpp`: which ports hold a Controller Pak (`turok::controller_pak_ports`, port 1), as osPfsIsPlug
  and the games' osMotorInit probe (`turok_motor_init`) answer it, and how big the pak is (`turok::controller_pak_banks`,
  room for a save in each of its 16 notes). The pak itself is the runtime's, saved to a file per port. The same port
  holds a Rumble Pak for the game's rumble code (`turok::set_rumble_pfs`), whose probe has an OSPfs of its own.
- `src/libultra.cpp`: the libultra functions the games link that N64Recomp leaves out and the runtime lacks (the
  thread queues, the pak's raw reads, osUnmapTLB).
- `src/widescreen.cpp`: what RT64's widescreen (Expand) needs from the game's display list: the HUD anchored to the
  window's sides, the border at the old 4:3 edges taken out and the camera's culling widened, and, while RT64
  interpolates, the camera's cuts and the player's weapon (`docs/widescreen.md`).
- `src/render_to_ram.cpp`: RT64's copy of each frame back into RDRAM turned off, which none of the games needs, and
  the Graphics tab's Copy Frames to RAM option that turns it back on (`docs/render_to_ram.md`).
- `src/mouse_look.cpp`: the mouse turning the player's view directly, as in a PC shooter, instead of being made into
  the stick, and a look up and down that stays where the stick leaves it, in place of one that springs back
  (`turok::add_mouse_motion`, `turok_spring_look`, `docs/mouse_look.md`), with the General tab's Look Spring to have
  the stick's look spring back as on the console (`turok::add_look_spring_option`), and the General tab's
  Stick Sensitivity, which scales how fast the stick turns the view (`turok::add_stick_sensitivity_option`,
  `turok_stick_sensitivity`), and the mouse pointing at a weapon wheel's slot as the stick does
  (`turok_wheel_pointer`).
- `src/frame_pacing.cpp`: a frame started a retrace before the one it is swapped in at, instead of right after the swap
  before it, so it reads the pad and moves the world a retrace (17 ms) later and is shown at the same retrace
  (`turok_start_frame_late`, `turok_frame_sent`, `turok_retrace`, `docs/input_lag.md`); a frame sent as more than one
  task (Turok 2's with its map open) is presented once, at its last task's end (`turok_frame_goes_on`), or, in a game
  that gives only the count of its tasks, with Skip Buffering and the next started at once (`turok_frame_tasks`).
- `src/turok_engine.h`: all of the above, as a game calls it.
- `tools/submodules.sh`: a game checkout's submodules, filled from a cache of mirrors every checkout on the machine
  shares, in place of `git submodule update --init --recursive`. The first checkout fills the cache; every one after
  it skips the download (most of it rt64's `contrib/dxc`) and fetches only what the cache lacks. Its header says how.
- `runtime-patches/`: changes to N64Recomp and RT64 every Turok game needs (`runtime-patches/README.md`).

Anything else the games share comes here when a change needs it in more than one of them.

## How a game uses it

- `CMakeLists.txt` compiles each of `lib/turok-engine/src/`'s `.cpp` files into the game (it lists them, so a new one
  is added there when the pin moves onto it), with `lib/turok-engine/src` on its include
  path, and its patch step applies `lib/turok-engine/runtime-patches/` after N64Recomp-browser's patches and before
  the game's own. It sets `RT64_DRAW_LINES` on before it adds `lib/rt64`, for the line microcodes' lines
  (`runtime-patches/README.md`, rt64-4).
- `syms/layout.toml` says where the game's code segments are in the ROM and where they run (`tools/gen_syms.py`'s
  header), and `syms/names.toml` names the functions the game knows, among them the natives below. Running
  `python3 lib/turok-engine/tools/gen_syms.py` from the game's root writes `syms/<game>.syms.toml`.
- The game's N64Recomp configuration lists each native it names in `ignored`, so the engine's takes its place:

  - `turok_vm_map_rom_region`: the game's VmMapRomRegion.
  - `turok_pi_raw_start_dma`: its osPiRawStartDma.
  - `turok_ai_get_status`: its osAiGetStatus.
  - `turok_motor_init`: its osMotorInit.

  It hooks its DMA thread's osSetEventMesg(OS_EVENT_PI, ...) with `turok_set_pi_event`, and the call to osInitialize
  with `turok_set_clock_rate`, at the game's own addresses.
- The game's GameEntry has `.entrypoint_address = turok::boot_load_address` and
  `.thread_create_callback = turok::on_thread_create`. Its on_init_callback calls `turok::set_fpu_mode`, then
  `turok::map_tlb_sections` with N64Recomp's section table and `turok::set_vm_base` with the first address its VM
  server hands out, and in a game with rumble (Turok 2, Turok 3) `turok::set_rumble_pfs` with where its rumble code
  keeps each port's OSPfs, so that code finds a Rumble Pak in port 1. Its audio callbacks call `turok::on_audio_frequency` and `turok::on_audio_queued`. It has
  `.controller_pak_ports = turok::controller_pak_ports`, for the runtime's pak (N64Recomp-browser v0.255.0 on), and
  `.controller_pak_banks = turok::controller_pak_banks<N>`, the banks 16 of its saves take (v0.259.0 on), and
  one that supports widescreen calls `turok::set_display_list_head` and hooks its frame, its HUD and its camera
  (`docs/widescreen.md`). A game that runs without RT64's copy of each frame into RDRAM passes its Graphics tab to
  `turok::add_copy_frames_option` (`docs/render_to_ram.md`). Its `get_input` hands the mouse's movement to `turok::add_mouse_motion`, and it hooks
  its look code with `turok_spring_look` (`docs/mouse_look.md`).
  It passes its General tab to `turok::add_look_spring_option`, whose Original gives back the stick's own look up
  and down, springing back level (`docs/mouse_look.md`).
  One with Stick Sensitivity passes its General tab to `turok::add_stick_sensitivity_option` and hooks where its look
  code reads the stick to multiply it by `turok_stick_sensitivity()` (`docs/mouse_look.md`).
  One with a weapon wheel chosen with the stick hooks where it reads the stick with `turok_wheel_pointer`
  (`docs/mouse_look.md`).
  A game whose frames are paced by the retraces hooks its frame's start with `turok_start_frame_late`, the end of its
  frame with `turok_frame_sent` and its retrace handler with `turok_retrace`, and presents early (`docs/input_lag.md`);
  where a frame can be sent as more than one task, it gives each task but the last to `turok_frame_goes_on` just before
  sending it.

## Changing it

A change is a pull request to `main`: the games pin its commits. A change reaches a game when the game's
`lib/turok-engine` moves onto it, by a pull request there.

This repo's CI builds each game with `lib/turok-engine` at the commit under test, by calling the game's own CI on the
game's `main` (Windows and Linux, everything but the code generated from the ROM, no link). A change that needs a
game's change too stays red here until the game's change is on its `main`.

To try a change in a game before it lands, build the game with `lib/turok-engine` at the change. From this checkout,
with the game checked out beside it:

```sh
bash tools/submodules.sh ../turok-recomp          # the game's submodules, from the cache
git -C ../turok-recomp/lib/turok-engine fetch "$PWD" HEAD
git -C ../turok-recomp/lib/turok-engine checkout -q --detach FETCH_HEAD
```

and build the game as its README says. Filling the submodules again puts `lib/turok-engine` back at the game's pin.

## License

GPL-3.0, as the recompilations it serves.
