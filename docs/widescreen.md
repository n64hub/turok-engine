# Widescreen

RT64 widens the picture by itself when its aspect ratio is Expand: it renders the frame wider and scales each 3D
projection that covers the whole screen to fit. What it can't know is the game's 2D, which needs the engine's help.

## What a game needs first

RT64 shows its own render only when it finds the framebuffer the VI shows. It takes that from the VI's origin less one
row, the convention of libultra's own video modes. A game that builds a mode with a field origin of 0 (Turok 2's hi-res
modes do, and Turok 3's own mode) points the VI at the framebuffer itself, and RT64 on N64Recomp-browser v0.186.0 and
later takes the framebuffer at the origin then, on the desktop and the web (rt64-web f5afe59), so a game needs nothing
for it. On an older pin the desktop's present looks a row before the origin, finds nothing there and shows the image
read back from RDRAM instead, at 1x, a row off, and never wider than 4:3, whatever the settings.

## The HUD and the border

`src/widescreen.cpp` writes RT64's extended GBI into the game's display list, only while Expand is on:

- Around the HUD (`turok_hud_begin`, `turok_hud_end`): the scissor pushed and opened to the whole window, and automatic
  anchoring on (`runtime-patches/rt64-3-auto-anchor-hud.patch`). For each 2D rectangle with no alignment of its own:
  - As wide as the screen (Turok 2's underwater tint, a menu's dimming, a cutscene's black bars): left unanchored.
    RT64 stretches any rectangle that covers the screen across the whole window, as it does the 3D. Anchoring it to
    the sides would take it only as far as the HUD may widen, which RT64's extended aspect ratio can hold narrower
    than the window (16:9, say, in a 1.92:1 window), and the tint would stop short of the picture's sides.
  - Half the screen wide or more: stretched across the HUD's width.
  - Smaller ones go to the nearest side by where they sit: the top quarter's to their own side, the bottom quarter's
    to the left (or to the right, past 60% of the width), and what's in between (the crosshair, messages) stays in the
    middle. A line of text is one rectangle a letter, each anchored by where it sits, so a message line that reaches
    the bottom quarter comes apart: Turok 1's first-level hint "TO OPEN LEVEL PORTALS", just below three quarters of
    the screen, had its first words at the window's left edge and "PORTALS" at the right, and a line in the top
    quarter does too: Turok 3's "New Objective" in the Breach, "New O" at the left and "bjective" at the right. A game
    whose messages are drawn apart from its counters draws them after `turok_hud_end` (Turok 1's us.toml); one that
    draws them among its counters closes the HUD around each, `turok_hud_end` where it starts and `turok_hud_begin`
    where it returns (Turok 3's us.toml). Either way they are centred as at 4:3. Turok 2's weapon menu is the same:
    pictures of the weapons in a ring round the middle of the screen, a few rectangles each, drawn in its HUD, so in a
    wide window each rectangle went to a side by where it sat and the ring came apart, the claw's blades a weapon's
    width from its hand. Its HUD is closed before the call that draws the menu and the health counter after it, and
    opened again between the two, and where the paths that skip the menu meet, after the call: `turok_hud_begin` does
    nothing while the HUD is open, as `turok_hud_end` does while it is closed.
- At the end of the frame (`turok_frame_end`): the border the games draw round the screen, whose fill rectangles at the
  old 4:3 edges would be lines down the widened picture. Each vertical G_FILLRECT at most 4 pixels wide and a quarter
  of the screen high or more, at the left or right edge, becomes a no-op. So does each horizontal one at most 4 pixels
  high and a quarter of the screen wide or more, at the top or bottom edge: Turok 2 fills its rows 0 and 359 after the
  HUD, and with no black bars above and below a widened picture they are black strips along the window's top and
  bottom edges (2-3 rows each in a 1000-high window). The frame's display list is read from where
  `turok_frame_begin` found the head to its G_ENDDL, not to the head: a game may write a second list somewhere else
  before the frame is done, and the head is then in that one. Turok 2's map does, drawn over the frame as lines. The
  G_ENDDL is the first one the list reaches as the RSP runs it: a G_DL that doesn't push, forward inside the frame's
  list, is followed, and a G_ENDDL it branches past is never reached. Turok 3's split screen ends each view but the
  last with such a branch, to the command right after a G_ENDDL, so a list read to that G_ENDDL held only the first
  view, and the others kept their border. Turok 3 also writes its list in pieces, each a branch
  past the piece and its G_ENDDL, then a G_DL that pushes, back to the piece, and its cutscenes draw their letterbox
  after them, with a 1-2 pixel border down each side of the picture between its bars (x 0-2 and 282-283 of 284) that
  stays as two black lines inside the widened picture unless it is taken out. In the opening scene each piece before
  the letterbox is empty; in the Breach's first in-level cutscene (the tentacles at the window) the first holds
  commands of its own, so the G_ENDDL ending it doesn't follow its branch, and only following the branch gets past it.
  Every walk of the frame's list (the scissors, the colour image, the border's rectangles) follows such a branch too,
  so what a list branches over is never read as commands: Turok 2's weapon, at a Field of View other than 100%, puts a
  matrix there, and a word of it read as a G_SETCIMG gave the HUD a garbage colour image, a new framebuffer for RT64
  each frame, until video memory ran out and the game crashed.
- Also at the end of the frame, and before the HUD: the screen's last column and row. Turok 2's full-screen scissor is
  (0,0)-(479,359) on a 480x360 screen (its last pixel, where the RDP wants its size), so it never draws column 479 or
  row 359. At 4:3 they are black beside the window's black bars, but RT64 scales the scissor with the widened screen,
  and they become black strips along the window's right edge (8 pixels wide in a 3840-wide window) and bottom edge
  (3 rows in a 1000-high one). Each G_SETSCISSOR to one pixel short of the colour image's width is opened to the
  image's edge, and one from the screen's top left corner a row lower too: the colour image doesn't say its height,
  and a full-screen scissor a column short is a row short too. A split screen's views at the right edge stop a column
  short as well (Split screen, below), and only their column is opened. The HUD's scissor reaches the window's right edge and the screen's bottom.
  This walk goes into Turok 3's pieces as well, as the RSP runs them: a G_DL that pushes, to an address in the frame's
  list, is followed there and back at the piece's G_ENDDL (one to a model's list in the game's data is passed over).
  The screens on the Breach's walls are drawn in a piece, to a 128x128 image of their own, and the piece sets the
  full-screen scissor (0,0)-(283,221) again after them; the world and the weapon after it are drawn under that one.
  RT64 widens a projection only if its scissor spans the framebuffer's, which the HUD's makes 284 wide, so in each
  frame that draws a wall screen, with that scissor left a column short, the weapon stays at 4:3, cut off at the old
  right edge, and the world drawn after the screen ends there in black.
  RT64 then widens a rectangle that ends a pixel short of the scissor to it, as it does with "Fix LR with Scissor".
  It sizes a framebuffer by the rows drawn to it and writes back that many, so it now reads and writes all 360 rows
  of Turok 2's 480x360 framebuffers, which is their size: nothing past them is touched.

The screen's size is as far right and as far down as the frame's G_SETSCISSORs reach, which the games set before they
draw: one full-screen scissor in a frame of one view, one for each view in a split screen (Split screen, below). So the
engine needs from a game only its display list head (`turok::set_display_list_head`, the address of the pointer its code writes commands
through) and hooks at four places: after it starts the frame's display list (`turok_frame_begin`), before it's done
with it (`turok_frame_end`), and before and after the HUD.

The head comes with the microcode the display list is for, since RT64's extended GBI is switched on with that
microcode's no-op: an F3DEX2's (0xE0) for Turok 2's engine family, the default, and an F3DEX's (0x00) for Turok 1. A
game whose head isn't at one address (Turok 1's is in the graphics struct its code is handed) gives it from its frame's
hook, before `turok_frame_begin`, once the frame's display list buffer is the one it writes.

Where those are in each game is the game's own: its N64Recomp configuration's hooks say.

## A screen wider than 4:3

Turok 2, Turok 3 and Rage Wars have a Letter Box resolution, 480x240, which the VI shows across the TV's width and two
thirds of its height, so the picture is 2:1. The games shape the world's projection for it, but lay their 2D out for a
4:3 screen (Turok 3's is 284x222) and scale that to the mode's width and height, and their menus' models have the same
projection as at 480x360: both come out half as wide again as they should, on the N64 too. The world, in a window of any
width, was right.

Under Expand `turok_frame_begin` gives RT64 the rows of such a screen (gEXSetLayoutRows,
`runtime-patches/rt64-7-2d-of-a-screen-wider-than-4-3.patch`), and RT64 draws the 2D at its own shape in the 2:1
picture: the rectangles, but those that cover the screen, and each projection shaped for 4:3, are narrowed by 4:3 over
the screen's shape (two thirds). The HUD then goes to HUD Placement's edges as at 480x360. What a rectangle is anchored to is
judged by the screen's own rows, and so is the HUD's scissor and what counts as a split screen's view: by 4:3's, a full
480x240 screen was taken for a view. The mode is read from the VI's registers, as the shape of what the TV shows, since
a 512x240 framebuffer can fill the TV and be 4:3. In every other mode nothing is sent and nothing changes, nor outside
Expand, where the picture is as on the N64.

The command is in the frame's first display list and holds for the whole frame. Turok 2's map is a list of its own after
it, and RT64 sets a frame of several lists up from the last one, so it looks for the command in all of them: by the
map's alone, the HUD was wide again while the map was open.

`turok::picture_aspect()` is the picture's shape, for a game that sizes something to cover it (Turok 3's menu backdrop):
the window's, but 2:1 in a narrower window at that resolution.

## Split screen

Turok 2's and Turok 3's multiplayer draw each view in turn, each under its own G_SETSCISSOR, with its own Z clear (a
G_SETCIMG to the Z buffer and a fill), its own HUD between the HUD hooks, and its own border. Turok 2's two players are
halves one above the other, (0,0)-(480,179) and (0,178)-(480,357); three and four players are quarters, as are Turok
3's views, which end at row 219 of its 284x222 screen. The rows below the views stay black at 4:3 too.

Each view's G_SETCIMG makes it a framebuffer pair of its own, and RT64 narrows a pair to 4:3 for a wide window, which
is what lets it widen the pair's view and place its HUD, only if the scissors the pair drew under are 4:3-shaped. A
view's own are not, so what makes them so is the HUD's: `turok_hud_begin` opens the scissor to the whole window from
the screen's top down to at least a 4:3 screen's bottom, or a wider mode's own (so a top view's pair is judged by the
screen too, before the frame has set any scissor below it), and the view's pair draws its HUD under it. Each view is
then widened to the window's edges, and the window beside the narrower ones holds the view, not an old frame.

A view clears its Z buffer twice, before its world and again before its weapon, so its weapon and its HUD would share a
pair, judged by the HUD's scissor as the whole screen. RT64 widens a projection with its pair only if its viewport spans
the pair's scissor, and the weapon's, the view's, doesn't: it was narrowed to 4:3 around the window's centre, and a
right-hand quarter's weapon at 21:9 ended at the 4:3 picture's edge, a quarter of the view short of the window's (the
left-hand quarters' happened to land right, their edge being the window's centre). So in a view `turok_hud_begin`
makes the HUD a pair of its own, and `turok_hud_end` makes what follows it, the view's border, another: the colour
image set to another address and straight back, nothing drawn between, which RT64 takes as a new pair at the next draw
(a G_SETCIMG that changes nothing it takes as no change). The weapon's pair is then judged by the view's scissor, as the
world's is, and widened with it; the border's fills as wide as the view are widened with the view, where in the HUD's
pair the line between a top and a bottom quarter stopped at the 4:3 picture's edges. A frame of one view is left as it
was: its weapon's viewport spans the screen. Turok 2's two players draw no weapon in either half.

A view as wide as the screen, a half of Turok 2's two players, goes on in its HUD's pair instead. Turok 2 draws text
over a view after its HUD (a deathmatch player's set-up before play: Load, Edit Name, Handicap, the Rumble Pak notice),
and in a pair of its own the upper half's was judged by the half's scissor, 480x179, far from 4:3, so RT64 stretched the
text with the view, half as wide again at 1280x661. The lower half's was in shape, since the frame ends there under a
full-screen scissor. The HUD's pair is 4:3-shaped for both.

A quarter's text is in shape in its own pair, but with no anchoring RT64 keeps its shape around the window's centre,
and at 1280x661 the left-hand quarters' stood right of their middle and the right-hand ones' left of theirs. So
`turok_hud_end` in a view narrower than the screen sets gEXSetAutoAnchor's mode 3 with the view
(`runtime-patches/rt64-8-text-after-a-views-hud.patch`): what is drawn under the view's scissor from there to the next
view's HUD keeps its place around the view's centre, a fraction of the whole window as the crosshair's is. Mode 2 would
send the lines near the view's top and bottom to its sides. The border's fills are drawn there too, and reach the
view's sides, so those are left to be widened with the view.

The set-up's figure of the player is a 3D model, drawn after the HUD as well. The frame ends under a full-screen
scissor, and in one pair with what is drawn under that, the last view's figure (the bottom right quarter's with four
players, the bottom left's with three) was judged by the whole screen, as the weapon in the HUD's pair is above, and
stood toward the window's middle where the other views' stood in theirs. So in mode 3 RT64 also starts a new pair where
the drawing leaves the view's scissor, or comes back to it.

On the web page, RT64 is built with N64Recomp-browser's `RT64_PARTIAL_SCREEN_PAIRS` (always on with Emscripten), which
judges a pair that draws into the shown framebuffer under scissors narrower than nine tenths of its width by the whole
screen, unless it drew under an extended scissor: a game that sends a view in an RSP task of its own (Mario Party 3)
gets it kept at 4:3 beside the rest of the screen. A view's world and weapon are such pairs (only its HUD's scissor is
extended), so on the page the views stayed in the 4:3 picture, black beside them, while their HUDs went out to the
widened views' edges and the right-hand views' counters off the window. `runtime-patches/rt64-6-split-screen-views-judged-by-their-own-scissors.patch`
leaves every pair of a task that drew a HUD in a view (gEXSetAutoAnchor's mode 2) to be judged by its own scissor, as
the desktop does. The engine can't mark the world and weapon pairs themselves: they are drawn before a view's first
hook (its HUD), and an extended scissor with origins would follow HUD Placement, cutting the outer views at 21:9.

In a view the HUD's rectangles are anchored by where they sit in the view, not on the screen: `turok_hud_begin` gives
RT64 the view's scissor (gEXSetAutoAnchor's mode 2), and the view's counters go to its edges and its crosshair stays at
its centre. A view's edges follow HUD Placement, as one view's HUD does, so at 21:9 the outer counters stop at 16:9's
edges by default; a view's centre is the same fraction of the window as of the N64's screen, whatever HUD Placement is,
since the views are widened to the window's edges.

A view's border is fills along its edges: those at the screen's edges are taken out with the screen's
(`turok_frame_end`), and those where views meet stay, the line between them that the game draws at 4:3 too. A view at
the screen's right edge stops a column short of it, as the full-screen scissor does, and is opened the same way.

## Frame interpolation

RT64 interpolates the frames between the game's own (Framerate above Original) by matching each frame's matrices to
the last's by itself. The engine leaves that alone: a matrix group at the base of the frame's display list that forces
position, rotation and the rest to interpolate tears the level's geometry while the camera turns, where RT64's own
matching shows none.

What RT64 can't tell from the matrices is a camera cut: it matches the new shot's view to the old one's and draws its
frames between the two with the camera partway from one to the other. At Turok 1's Campaigner death scene, which cuts
from a shot across the rooftop to one of the hall, that was a flat tan field with one pillar, for one frame of the
display's between two of the game's own. The engine sees the cut in the camera's float view-projection matrix, which
a game hooks for the culling (`turok_widen_culling`, below), at any width: where the eye is (the one point whose clip
x, y and w are 0) and which way it looks (the w column), held up to the frame before's. An eye that moved further than
160 units, or a view that turned more than 45 degrees, is a cut. A game draws a view for each camera, so the n-th
camera of a frame is held up to the n-th of the last. While RT64 interpolates (Framerate above Original),
`turok_frame_begin` leaves room for three commands at the start of the frame's display list, no-ops, and on a frame
whose camera cut `turok_frame_end` writes RT64's extended GBI and a matrix group for the projections there that
ignores them (`gEXMatrixGroupNoInterpolate`, `G_MTX_PROJECTION`): RT64 matches that frame's view to none of the last's,
and its frames between the two show the new shot.

Turok 2 and 3 cut the same way, and the same thresholds hold for them. At Framerate Manual 60, captured back to back:
without the fix, 11 of the 16 cuts of Turok 2's Port of Adia opening that change the picture showed frames between the
two shots, and 24 of the 26 of Turok 3's opening room scene; with it, none did. Their ordinary movement stays well
under the thresholds: Turok 2's walking, turning and swimming in the Port of Adia and running and turning in a
deathmatch at most 35 units and 8 degrees a frame, Turok 3's turning in the Breach 3 degrees. The number of cameras a
frame draws changes with what is on screen: Turok 2 draws two in a level, one in its menus and four on some frames at
a shot change, Turok 3 one or two and up to ten while a scene loads. On a frame whose count differs from the last's, a
camera is held up to another's view and may read as a cut, which only leaves that frame's movement unsmoothed. A
picture changes on the display about 160 ms after the frame that drew it, so a captured cut comes that long after the
frame the engine saw it in.

One cut is black for a frame, and that is the game's: in Turok 2's Port of Adia opening, from the hero in front of the
portal to the wide shot of him and Adon, the cut's first frame draws the scene and then, after it, a rectangle over the
whole screen in opaque black (1-cycle, alpha-blended, the primitive colour 0x000000FF), the rectangle its fades are
drawn with. The frames either side draw none, and neither do the opening's other cuts. The cinematic runs at 15 frames
a second, so the screen is black for about 67 ms there at any Framerate setting, and back-to-back captures show 2-7
black ones. The framebuffer it is drawn in is the one the VI shows and the one RT64 presents, as for every other frame.

### The weapon

Turok 1 draws the weapon in the player's hands with modelview matrices in the world's space: each is built from the
camera's camera-to-world matrix and the weapon's offset in front of the eye (func_80018A84), and drawn with the view's
projection, so on screen it stays where it is while both move as far as the camera does. RT64's matching takes a
matrix that moves from rest, or turns back, for a jump, and draws it at once where the game's frame puts it, where one
already moving it moves smoothly. A turn of the mouse from still is such a start: the frames between the game's own
drew the weapon a whole frame of the turn ahead of a camera turned half of it, a jolt sideways at each flick (20 to 48
pixels of a 480-wide picture at Framerate Manual 60). While the screen shakes, the matrices turn back every frame, some
of the weapon's parts were snapped and some moved, and they came apart. The camera itself is always interpolated, so
the stick, which starts a turn slowly, showed it far less.

So a game hooks the weapon's draw: `turok_weapon_begin` before it and `turok_weapon_end` after, every way out of
it. While RT64 interpolates, the first writes a matrix group for the modelview whose position and rotation always
interpolate (`gEXMatrixGroup`, `G_EX_ID_AUTO`, `G_EX_COMPONENT_INTERPOLATE`; the rest as RT64 does without one),
and the second pops it. With the id left to RT64, its matrices are still matched to the last frame's by their calls,
as without the group: only the snap is gone, so the weapon moves with the camera that draws it. Unlike the frame's
base, where such a group tore the level, this group holds only the weapon's few matrices, which all move with the
camera.

Measured in Turok 1's first level at Framerate Manual 60, a scripted mouse turning the view in flicks from rest and
in reversals every frame of the game's, with the weapon's place found in each presented frame by matching a patch of
the hand: without the group, 13 of 301 frames between the game's own had the hand more than 8 pixels (of 480) off
the midpoint of the frames either side, up to 45; with it, none more than 1, while the scene behind it turned 26 to 48
pixels and more from where it started.

Moved in the world, the weapon still didn't keep its place while the view turned. The camera's matrix is moved an
element at a time, and the weapon's parts each along a straight line from where they were to where they will be, with
their rotation turned at a constant rate: a turn takes both around a circle, and midway each has cut its corner in its
own way. So in the frames between the game's own the weapon came nearer and lower and its parts slid against each other,
by the square of the turn in one of the game's frames, and each of the game's own put it back: a shake at the game's
rate, nothing to see in a slow turn and plain in a fast one. So the group has `G_EX_GROUP_FOLLOWS_VIEW` too
(`runtime-patches/`, `rt64-11`): RT64 moves each of its matrices as the camera sees them, from the place against the
camera of the last frame to this one's, and puts the result into the world with the camera it draws that frame with,
whatever way that camera was moved. What the game moves the weapon by itself, its bob, its sway and a shot's kick,
is still moved smoothly between two frames.

And where RT64 draws a frame with a camera it didn't move, the weapon isn't moved either. A turn on the spot of more than
20 degrees in one of the game's frames, which a flick of the mouse makes, RT64 takes for a cut to another shot
(`isCameraCut()`), and the frames between draw the room as the game's next frame has it. The weapon's matrices could be
paired with the last frame's all the same, and moved in the world they put it a part of that turn off to the side, or
took it apart, for a frame. The same goes for a turn of more than 45 degrees, a cut to the engine itself (above): its
frame has the weapon's group like any other. Left out of it there, the weapon was still matched to the last frame's by
RT64 and turned on the spot between the two.

Measured in Turok 3's first level at Framerate Manual 60 and 165, a scripted mouse and stick turning the view, from each
part's matrix as RT64 draws it against where the game's two frames put it before the camera (pixels of a 720-high
picture): moved in the world, the weapon's parts were up to 1.3 pixels off in turns under 5 degrees a frame of the
game's, 4.6 at 5 to 10 and 8.1 at 10 to 15; as the camera sees them, 0.01 in every turn. And with the weapon found in the
pictures: at 60, moved in the world, a flick threw it 48 to 170 pixels aside for a frame, four times in one play; with
the group as it is now, in flicks of up to and past 45 degrees a frame, no frame of 265 between the game's own had it
more than 15 pixels from its place in both of the game's frames either side.

RT64 interpolates a frame only when the framebuffer the VI shows is one the frame drew, so it needs to find it at the
VI's origin (What a game needs first) as much as widescreen does. Turok 3's page presented the game's own 30 a second
until it did; now its desktop build presents 57-60 a second at Framerate Display on a 59 Hz display (30 at Original),
and its page 315-340 uncapped.

## The culling

The games leave out whatever lies outside their own 4:3 view, so a widened picture would be missing it at its sides,
walls stopping short of the window's edge while the camera turns. They test it against the camera's float
view-projection matrix, from which they also make the display list's. A game hooks its camera after that copy is made
and calls `turok_widen_culling` with the float matrix's address: its x column is scaled to a view as wide as the window
(RT64 widens the picture to the window's aspect ratio with Expand, never narrower than 4:3) and 20 degrees past each
side, at most 80 degrees from the view's heading, so the picture is as before and the culling lets through what the
window shows. The margin is for the frames RT64 draws between the game's, from the newer frame's display lists with the
camera partway back to the older one's view: while the player turns, their trailing edge shows what lay outside the
newer frame's view. Turok 2's stick turns its camera 7.6 degrees a game frame, so at 28 a second on a 59 Hz display the
frame between is 3.8 degrees back, and on a faster display it can be nearly a whole step. A margin of a tenth of the
picture's width, 5 to 7 degrees, left the fog colour down the trailing edge for a frame, two to four times in a full
turn at Turok 2's Field of View 115% on Port of Adia's dock: a room's edge 43.6 degrees from the newer heading, with the
pyramid's sides (below) at 49, chosen rooms being coarser than the planes they are chosen against. The angle is worked
out from each view's own width, so a wider field of view gets the same margin. It applies with Expand on, and with
it off while RT64 draws frames between the game's (Framerate not Original), which have the same trailing edge at 4:3. It was a fixed 21:9 until the games' 2a sides were checked against a 4:3 window: a 4:3 window then
drew the world out past its sides where nobody sees it, as much as a 32:9 one, whose picture went on a good way past
where the world stopped being drawn (a check of the frames by machine, Turok 1's first level x1.00).

The level is culled a second way, apart from that matrix. The camera makes a view pyramid in its own space, five points
(the eye, then four far corners from the field of view, 4:3), moves it into the world and takes from it the side
planes and bounding box the level's rooms are chosen against. Turok 2's is only a little wider than its view (its far
corners' x over their depth is 0.598 at the game's own field of view, where the view's is 0.570), so the matrix
alone left a 21:9 picture missing the level past about 16:9: walls and water stopping on one vertical line, the room
past a corner not drawn at all, the fog colour showing instead. A game hooks its camera once the points are made and
before they are moved, and calls `turok_widen_frustum` with their address and count: each point's x is scaled as the
matrix's x column is, from the pyramid's own width. Turok 2's camera (us.toml) makes them at its stack's 0x3F8 and moves them with `func_0020F908`;
Turok 3's makes them in `func_0028E8B8`, at its stack's 0x18, and moves them with `func_002628E8`. Turok 1's camera
(`func_80037E3C`) makes them at its stack's 0xC0 and moves them a point a turn of a loop (`func_800156A4`), whose head
is the first place after they are made, so its hook widens them on the loop's first turn only. Without it Turok 1's
first level at 21:9 had its cliff walls stop on a vertical line a little past the 4:3 picture's sides. The same code,
at its stack's 0x18, is in Rage Wars' `func_00234DC0`, which needs no hook: its far corners' angle is the
vertical one times the aspect, in degrees, so at the game's field of view they reach about 67 degrees to each side,
wider than a 21:9 picture, and with them narrowed to a quarter of that its arenas were drawn the same out to a 21:9
window's sides while turning.

The sky is drawn from the same pyramid. Once the planes and box are taken from it, Turok 2's camera moves it into the
world (its camera's 0x24C) and draws the sky from it (`func_00282340`): the eye and the four far corners laid flat at
the sky's height, four triangles from the eye, whose vertices and texture coordinates it stores in 16 bits, the
texture's 3.2 to a world unit. The culling's width took the corners as far as 80 degrees to each side, five or six times
their depth, at a Field of View past about 130%, and the triangles' texture coordinates wrapped: the sky showed its
texture in streaks stretched across it, which jumped from one look to another at a few headings while the player turned
looking above the horizon. So the game hooks its camera once the planes and box are taken and calls
`turok_narrow_frustum` with the points' address and count, as for `turok_widen_frustum`: the points are scaled back to
the picture's width and 8 degrees past it (a game frame's turn of the stick, for RT64's frames between), the corners
reaching 7680 units to each side at most; past that the margin goes first, and then the whole pyramid is drawn in
towards the eye in the picture's shape, so the sky still covers the picture, ending nearer. Where it changed them it
returns nonzero, and the hook moves them into the world again as the game did (`func_0020F908`). Turok 2's sky drew
without a streak with its corners 5490 and 6460 units to each side; at 10040 it wrapped on 5 frames of 606. At a
Field of View of 150% on Port of Adia's dock, turning a full circle looking up, the culling's width had the sky streaked
on its texture's jumps 20 times in 634 frames at 16:9; narrowed, none in about 600 at 16:9 or 21:9.

Turok 3 draws its sky from the same pyramid (`func_00294738`, after the camera's `func_0028E8B8` has moved it into the
world) and doesn't hook `turok_narrow_frustum`: its texture is 1.6 to a world unit, half Turok 2's, and its sky doesn't
streak at the culling's width. In the Breach the camera's far distance (its 0x528) is 768, and the corners reach about
1700 units to each side at 16:9 and 4440 at 32:9, the 80 degrees. With the far distance held at 2000, 4000 and 8000
units, the corners more than 20000 units out at 32:9, the sky through the roof stayed smooth, without a streak or a
jump, while the player turned looking up.
