# Runtime patches

Changes to the submodules a Turok game builds with, which every game of the family needs. A game's patch step applies
N64Recomp-browser's own patches first, then these, then the game's own `runtime-patches/`, each
`<project>-<n>-*.patch` in order of name. `<project>` is a name in N64Recomp-browser's `patches/patches.txt`, which says
the folder under the game's `lib/` it applies in. Applying them again changes nothing. The step keeps a copy of each
patch as it applied it, in the git dir of the checkout it patched, and takes that copy out first, so a checkout that
applied a patch since edited, renamed or removed takes the new one without being cleaned.

- `N64Recomp-1-jump-table-index-from-register.patch`: N64Recomp's C output indexes a jump table by the register the
  code jumps through, less the table's address, as its live generator does, rather than by the offset it saved at the
  addu. The games step a loaded entry's address in a loop instead of redoing the addu, and with the saved offset
  every pass took the first entry. From PaxDino.
- `rt64-1-acclaim-f3dex2-variant.patch`: RT64 takes Acclaim's F3DEX2 variant ("F3DEX2.NoN.fifo 2.05 (Acclaim)"),
  which the games draw with, as F3DEX2 rather than unknown. From PaxDino.
- `rt64-2-msaa-resolve-needs-a-colour-target.patch`: with MSAA on and frame interpolation's target override active,
  RT64 resolves the shown framebuffer pair's colour target into the override, and read a null one when that pair has
  only a depth target, which these games' frames have: the game crashed a few seconds into its boot at MSAA 2x,
  RecompFrontend's default. The resolve now needs a colour target.
- `rt64-3-auto-anchor-hud.patch`: an extended GBI command, gEXSetAutoAnchor (G_EX_SETAUTOANCHOR_V1, 0x34), that has
  RT64 anchor each 2D rectangle with no alignment of its own to the side it's nearest by where it sits, or stretch it
  across the window when it is half the screen wide or more, for the HUD in widescreen (`src/widescreen.cpp`,
  `docs/widescreen.md`). From PaxDino. Its mode 2, a word pair longer, gives a view of a split screen (its scissor,
  ulx, uly, lrx, lry in 10.2): then a rectangle is placed by where it sits in that view, and every one but one as wide
  as the view is anchored to the view's left edge, centre or right edge. The edges follow HUD Placement, as a single
  view's HUD does. RT64 widens a split screen's views to the window's edges, so a view's centre, and a centred
  rectangle's scissor, are fractions of the whole window rather than of the width HUD Placement gives the HUD (a draw
  call's `rectWindowOrigins`): a quarter's crosshair stays at the quarter's centre at 21:9.
- `rt64-4-l3dex-reads-as-f3dex.patch`: RT64 reads display lists for L3DEX 1.x, F3DEX's line microcode, with F3DEX's
  commands, and draws its G_LINE3D (0xB5, F3DEX's G_QUAD; gSPLineW3D, the ends and width in the second word) as
  N64Recomp-browser's `RT64_DRAW_LINES` draws L3DEX2's, or not at all without it. It knew L3DEX 1.x by its hash, but as
  an unknown microcode, which gave it only the RDP's commands: a list that loaded it never reached its end, a branch or
  the load back to F3DEX, and the interpreter ran on through RDRAM until it faulted. Turok 1 draws its map with L3DEX
  1.00, and crashed a few seconds after L opened the map. Each game turns `RT64_DRAW_LINES` on (its CMakeLists.txt):
  a line is a quad along it on the screen, 1.5 pixels wide and half a pixel wider for each step of its width, moved
  off the line on the GPU after the transform, so it moves with the camera, frame interpolation and widescreen as
  triangles do. Turok 1 draws its map (L) with L3DEX 1.00; Turok 2, 3 and Rage Wars carry L3DEX2. Until
  N64Recomp-browser v0.266.0 the lines were this repo's own patch, rt64-5, which `RT64_DRAW_LINES` replaces.
- `rt64-6-split-screen-views-judged-by-their-own-scissors.patch`: on the web page (N64Recomp-browser's
  `RT64_PARTIAL_SCREEN_PAIRS`, always on with Emscripten) a split screen's views are judged by their own scissors, as
  on the desktop, in a task that drew a HUD in a view (gEXSetAutoAnchor's mode 2, a draw call's `rectInView`). By the
  whole screen, Turok 2's and 3's views' world and weapon stayed in the 4:3 picture at 16:9 and 21:9 while their HUDs
  went out to the widened views' edges (`docs/widescreen.md`, Split screen). Other games' pairs are judged as before.
- `rt64-7-2d-of-a-screen-wider-than-4-3.patch`: an extended GBI command, gEXSetLayoutRows (G_EX_SETLAYOUTROWS_V1, 0x35),
  that says a frame's screen is wider than 4:3, how many rows it has, and that its 2D is laid out for a 4:3 one, as in
  these games' 480x240 Letter Box resolution. RT64 then narrows the frame's rectangles that don't cover the screen, and
  each projection shaped for a 4:3 view in a wider viewport, to their own shape, and places the 2D (automatic anchoring,
  HUD Placement) by that screen's rows (`docs/widescreen.md`, A screen wider than 4:3). It holds for the frame, with any
  other display list the frame has; a frame without it is drawn as before.
- `rt64-8-text-after-a-views-hud.patch`: gEXSetAutoAnchor's mode 3, which takes a view of a split screen as mode 2 does,
  for what the view draws after its HUD: each 2D rectangle drawn under the view's own scissor is anchored to the view's
  centre and keeps its shape and its place around it, and one that reaches a side of the view, its border's, is left as
  it was. The view's scissor is as wide as RT64 widens the view for them, so they aren't cut off at the 4:3 picture's
  side. Without it a quarter's text in Turok 2's deathmatch set-up stood toward the window's middle in a wide window.
  What is drawn past the view after it gets a framebuffer pair of its own, so the last view's 3D is judged by the view
  alone: with the full-screen scissor the frame ends under, that view's figure stood toward the window's middle too.
- `rt64-9-far-clip-at-the-viewports-far-plane.patch`: RT64 clips a triangle at its viewport's far plane, the depth its
  scale and offset add up to, where the RSP does. It clipped every triangle at 1022 of the 1024 steps of depth, the far
  plane of the usual viewport (a scale and an offset of 511). These games set a scale of 1023 and no offset, so the last
  stretch of their draw distance wasn't drawn, 13% of it in Turok 2's first level. The fog is full only at the far plane
  and at 90% where that stretch began, so scenery came in at a visible edge where the console fades it in. No triangle
  is clipped nearer than before, and rectangles and draws with the depth of G_ZS_PRIM are as they were.
- `rt64-10-a-frame-that-goes-on-is-not-presented-early.patch`: with Present Early, RT64 presents a frame at the end of
  each display list that drew to a framebuffer the screen shows. `State::setFrameGoesOn(true)`, given before a list that
  isn't its frame's last, leaves the present to the list that ends the frame, so a frame sent as two lists goes out once
  and whole (`docs/input_lag.md`, The map). It is a function, not a member to write: RecompFrontend compiles RT64's
  `State` without the defines that give it some of its members, so what it writes past those lands in another place.
- `rt64-11-a-held-weapon-is-interpolated-as-the-camera-sees-it.patch`: a bit of gEXMatrixGroup's third word that RT64
  leaves unused, `G_EX_GROUP_FOLLOWS_VIEW` (0x04000000), for a model group the camera carries: between two of the
  game's frames its matrices are moved from their place against the camera in the one to their place against it in the
  other, and put back into the world by the camera the frame is drawn with. `turok_weapon_begin` (`src/widescreen.cpp`)
  sets it for the weapon in the player's hands, which moved in the world came nearer and lower between two of the
  game's frames, its parts sliding against each other, while the view turned fast (`docs/widescreen.md`, The weapon).
  With a camera that isn't moved between the two (a turn of more than 20 degrees from rest is taken for a cut), they are
  drawn where the game's frame has them.
  Groups without the bit are moved as before.
- `RecompFrontend-1-msaa-8x.patch`: the Graphics tab's MS Anti-Aliasing offers 8X beside None, 2X and 4X, greyed out
  where the GPU can't take 8 samples, as 4X already is where it can't take 4. RT64 draws 8X with its own sample
  positions, as it does 2X and 4X; upstream RecompFrontend leaves the choice out. 2X stays the default. On a web page
  WebGPU offers no MSAA RT64 can use, so the option stays greyed out there.
- `RecompFrontend-2-presentation-mode-at-run-time.patch`: `recompui::renderer::set_presentation_mode()` changes the
  presentation mode RT64 presents with (Console, Skip Buffering, Present Early) while the game runs, where upstream
  takes it once, when the render context is made, and offers only `enable_instant_present()`, with no way back. The
  render context takes the mode at its next display list, on the thread that hands RT64 its lists, as RT64 reads it
  there. Turok 2 presents early only while it runs a frame per two retraces (`src/frame_pacing.cpp`).
- `RecompFrontend-3-a-task-its-frame-goes-on-after.patch`: the render context reads `TASK_FRAME_GOES_ON` in a graphics
  task's flags, a bit libultra leaves alone, and tells RT64 before it reads the task's list (`rt64-10`). The mark is in
  the task, so it reaches RT64 with it, however many are queued; `turok_frame_goes_on` (`src/frame_pacing.cpp`) sets it.

A patch is made on the commit the game's submodule pins, which is the upstream commit N64Recomp-browser's patches are
on, after those patches: these are made for N64Recomp-browser v0.266.0 on, and `RecompFrontend-2` for the one that
adds the Graphics tab's Texture LOD (RecompFrontend 08b3685) on, which changes the lines beside it. `RecompFrontend-2`'s
hunks stand on lines v0.322.0's Texture Filtering and newest-frame-first presents leave as they were, so it applies
both before that tag and on it, and a game can move onto the tag after the engine's CI has built its main. `rt64-7` is
made with two lines of context (`git diff -U2`), so it applies both before and after RT64's console grain, which adds
lines beside its own. `rt64-9` is too, with one line in `rt64_framebuffer_renderer_call.h`, where RT64's
`RT64_EXACT_PRIM_DEPTH` adds lines beside it. When N64Recomp-browser moves, check each still applies
(`git apply --check` in that folder after its own patches).
