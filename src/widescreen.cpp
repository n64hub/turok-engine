// Widescreen: what RT64 needs from a Turok game's own display list and camera (docs/widescreen.md).
//
// RT64 widens the 3D by itself. What it can't know is the game's 2D: the HUD, which it keeps in the middle 4:3 unless
// the display list anchors it to the window's sides, and the border the games draw round the screen, whose fill
// rectangles at the old 4:3 edges show up as lines down the widened picture. A game tells the engine three places in
// its frame (frame_begin, frame_end, and the HUD between hud_begin and hud_end), and the engine writes RT64's extended
// GBI into the game's display list there: around the HUD, a scissor as wide as the window and automatic anchoring
// (runtime-patches/rt64-3-auto-anchor-hud.patch), and at the end of the frame, the border's side rectangles taken out.
// From its camera, the matrix its culling reads, which the engine widens. All only while the picture is wider than
// 4:3. And from the same matrix, at any width, a camera cut, whose frame RT64 is told not to interpolate the view into
// (Frame interpolation in docs/widescreen.md). After PaxDino's src/game/widescreen.cpp
// (https://github.com/wootbeer/PaxDino, GPL-3.0), made to work from the frame's own commands instead of Rage Wars'
// addresses.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "recomp.h"
#include "ultramodern/config.hpp"
#include "ultramodern/renderer_context.hpp"
#include "recompui/recompui.h"
#include "turok_engine.h"

namespace {
    uint32_t head_var = 0;      // the game's display list head, a pointer in RDRAM
    uint32_t hook_opcode = 0xE0; // the microcode's no-op, which RT64's extended GBI is switched on with
    uint32_t end_opcode = 0xDF;  // the microcode's G_ENDDL
    uint32_t dl_opcode = 0xDE;   // the microcode's G_DL
    uint32_t frame_start = 0;   // the head where this frame's display list starts
    bool hud_open = false;      // hud_begin wrote its commands, so hud_end closes them
    bool weapon_open = false;   // weapon_begin opened its matrix group, so weapon_end pops it
    uint32_t cut_slot = 0;      // where frame_begin left room in this frame's display list for a camera cut's commands

    constexpr uint32_t kOriginLeft = 0x0;   // G_EX_ORIGIN_LEFT
    constexpr uint32_t kOriginRight = 0x400; // G_EX_ORIGIN_RIGHT

    // The screen of a video mode wider than 4:3, or zeros in any other. Turok 2, Turok 3 and Rage Wars have one, their
    // Letter Box resolution: 480x240, which the VI shows across the TV's width and two thirds of its height. The VI's
    // registers say it, as the TV shows it: a 512x240 framebuffer fills the TV, and is 4:3.
    struct WideScreen {
        uint32_t rows;
        float aspect;
    };

    WideScreen wide_screen() {
        const ultramodern::renderer::ViRegs* vi = ultramodern::renderer::get_vi_regs();
        const uint32_t h = vi->VI_H_START_REG, v = vi->VI_V_START_REG;
        const int32_t columns = int32_t(h & 0x3FF) - int32_t((h >> 16) & 0x3FF);
        const int32_t half_lines = int32_t(v & 0x3FF) - int32_t((v >> 16) & 0x3FF);
        const uint32_t y_scale = vi->VI_Y_SCALE_REG & 0xFFF; // rows a line, 2.10
        if (columns <= 0 || half_lines <= 0 || y_scale == 0) {
            return {};
        }
        // The TV shows 640 columns by 480 half lines at 4:3, or 576 of PAL's.
        const float tv_lines = (vi->VI_V_SYNC_REG & 0x3FF) > 600 ? 576.0f : 480.0f;
        const float aspect = float(columns) / 640.0f * (4.0f / 3.0f) / (float(half_lines) / tv_lines);
        if (aspect < 1.2f * (4.0f / 3.0f)) {
            return {};
        }
        // The VI shows a row or two fewer than the framebuffer has, whose height is a multiple of 4: as RT64 takes it
        // (VI::fbSize), but for a framebuffer with a field's rows apart, which none of these games has.
        const uint32_t shown = uint32_t(std::lround(float(half_lines) * float(y_scale) / 2048.0f));
        return { (shown + 4) / 4 * 4, aspect };
    }

    WideScreen wide = {}; // this frame's, under Expand

    // Display list commands, as the game's own code writes them.
    struct Command {
        uint32_t w0, w1;
    };

    Command hud_cimg = {}; // in a view narrower than the screen, the colour image its HUD draws to; else w0 0
    Command hud_view = {}; // and that view's scissor, ulx and uly, lrx and lry, as gEXSetAutoAnchor takes a view

    Command read(uint8_t* rdram, uint32_t address) {
        return { (uint32_t)MEM_W(0, (gpr)(int32_t)address), (uint32_t)MEM_W(4, (gpr)(int32_t)address) };
    }

    // The command the RSP runs after the one at a, in a list read up to limit: a G_DL that doesn't push, forward and no
    // further than limit, goes on at its target, and what it branches over is never read as commands. Turok 2's weapon
    // puts a matrix there at a Field of View other than 100%, whose words read as a G_SETCIMG (0xFF) took a garbage
    // colour image into the HUD's, a new framebuffer for RT64 each frame, until video memory ran out.
    uint32_t next_command(uint8_t* rdram, uint32_t a, uint32_t limit) {
        Command c = read(rdram, a);
        if ((c.w0 >> 24) == dl_opcode && ((c.w0 >> 16) & 0xFF) == 1 && c.w1 > a && c.w1 <= limit && (c.w1 & 7) == 0) {
            return c.w1;
        }
        return a + 8;
    }

    // Commands written at the game's head, which then moves past them.
    struct Writer {
        uint8_t* rdram;
        uint32_t head;
        void cmd(uint32_t w0, uint32_t w1) {
            MEM_W(0, (gpr)(int32_t)head) = (int32_t)w0;
            MEM_W(4, (gpr)(int32_t)head) = (int32_t)w1;
            head += 8;
        }
        void enable() {
            cmd((hook_opcode << 24) | 0x525464, 0x10000064); // gEXEnable: the extended GBI on opcode 0x64 (a G_SPNOOP
                                                              // with RT64's magic)
        }
        void finish() {
            MEM_W(0, (gpr)(int32_t)head_var) = (int32_t)head;
        }
        // The colour image set to another address and back, nothing drawn between: RT64 starts a framebuffer pair at
        // the next draw (Split screen in docs/widescreen.md). It takes a G_SETCIMG that changes nothing as no change.
        void new_pair(Command cimg) {
            cmd(cimg.w0, 0);
            cmd(cimg.w0, cimg.w1);
        }
    };

    bool interpolating() {
        return ultramodern::renderer::get_graphics_config().rr_option != ultramodern::renderer::RefreshRate::Original;
    }

    // Camera cuts. A camera's view is where its eye is and which way it looks, both from its float view-projection
    // matrix (a row vector times it is the clip position): the eye is the one point whose clip x, y and w are all 0,
    // and w, the depth along the view, grows along the direction it looks. The games draw a view for each camera
    // (Turok 2's split screen has up to four), so the n-th camera of a frame is held up to the n-th of the frame before.
    struct View {
        float eye[3];
        float look[3];
        bool known;
    };
    constexpr uint32_t kMaxCameras = 4;
    View views[kMaxCameras];
    uint32_t camera_count = 0; // cameras seen since the last frame was sent
    bool camera_cut = false;   // one of them cut to another shot

    // Further than a camera goes in a frame of the game's own, or turned further: a cut. In Turok 1 the player's eye
    // moves up to about 12 units a frame and turns about 6 degrees, and the first level's fly-over flies about 100;
    // the cuts of its intro and of the fly-over's start and end jump 240 to 7700 units, some turning 67 to 169
    // degrees. A turn past 45 degrees in a frame of the game's own is also a cut.
    constexpr float kCutDistance = 160.0f;
    constexpr float kCutCosine = 0.70710678f; // cos(45 degrees)

    bool read_view(uint8_t* rdram, uint32_t matrix, View* view) {
        float m[4][4];
        for (uint32_t i = 0; i < 16; i++) {
            uint32_t bits = (uint32_t)MEM_W(0, (gpr)(int32_t)(matrix + i * 4));
            std::memcpy(&m[i / 4][i % 4], &bits, sizeof(float));
        }
        // The eye: sum over i of eye[i] * m[i][c] = -m[3][c], for clip x, y and w (Cramer's rule).
        const uint32_t cols[3] = { 0, 1, 3 };
        auto det = [&](int replaced) {
            float a[3][3];
            for (int r = 0; r < 3; r++) {
                for (int i = 0; i < 3; i++) {
                    a[r][i] = i == replaced ? -m[3][cols[r]] : m[i][cols[r]];
                }
            }
            return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
                   a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
        };
        float d = det(-1);
        float length = std::sqrt(m[0][3] * m[0][3] + m[1][3] * m[1][3] + m[2][3] * m[2][3]);
        if (d == 0.0f || length == 0.0f) { // not a perspective view: an orthographic one has no eye
            return false;
        }
        for (int i = 0; i < 3; i++) {
            view->eye[i] = det(i) / d;
            view->look[i] = m[i][3] / length;
        }
        return std::isfinite(view->eye[0]) && std::isfinite(view->eye[1]) && std::isfinite(view->eye[2]);
    }

    void note_camera(uint8_t* rdram, uint32_t matrix) {
        uint32_t index = camera_count++;
        if (index >= kMaxCameras) {
            return;
        }
        View view;
        View& last = views[index];
        if (!read_view(rdram, matrix, &view)) {
            last.known = false;
            return;
        }
        if (last.known) {
            float dx = view.eye[0] - last.eye[0], dy = view.eye[1] - last.eye[1], dz = view.eye[2] - last.eye[2];
            float moved = std::sqrt(dx * dx + dy * dy + dz * dz);
            float turned = view.look[0] * last.look[0] + view.look[1] * last.look[1] + view.look[2] * last.look[2];
            if (moved > kCutDistance || turned < kCutCosine) {
                camera_cut = true;
            }
        }
        view.known = true;
        last = view;
    }

    // A frame's display list is no longer than this: a head that moved further, or backwards, isn't this frame's.
    constexpr uint32_t kMaxFrameBytes = 0x40000;

    bool head_valid(uint8_t* rdram, uint32_t* head) {
        if (head_var == 0 || frame_start == 0) {
            return false;
        }
        *head = (uint32_t)MEM_W(0, (gpr)(int32_t)head_var);
        return *head >= frame_start && *head - frame_start <= kMaxFrameBytes && (*head & 7) == 0;
    }

    // Where the frame's own display list ends: at its G_ENDDL, before the head if the head is still in it. A game can go
    // on to write a second list somewhere else before the frame is done, and the head is then in that one: Turok 2's
    // map, drawn over the frame as lines in a list of its own. The list is read as the RSP runs it, so a G_ENDDL it
    // branches past isn't its end: Turok 3 writes its list in pieces, each a G_DL that doesn't push, past the piece and
    // its G_ENDDL, then a G_DL that pushes, back to the piece. Its cutscenes draw their letterbox's border after such
    // pieces, and in the Breach's first in-level cutscene the first piece holds commands of its own, between the branch
    // and its G_ENDDL. Its split screen ends each view but the last with a G_DL that doesn't push, straight to the
    // command after the G_ENDDL that follows it, and the rest of the frame's views are past it. So a G_DL that doesn't
    // push, forward inside the frame's list, is followed: the list goes on at its target.
    bool frame_list_end(uint8_t* rdram, uint32_t* end) {
        uint32_t head;
        bool in_frame = head_valid(rdram, &head);
        if (frame_start == 0) {
            return false;
        }
        uint32_t limit = in_frame ? head : frame_start + kMaxFrameBytes;
        for (uint32_t a = frame_start; a < limit; a = next_command(rdram, a, limit)) {
            if ((read(rdram, a).w0 >> 24) == end_opcode) {
                *end = a + 8;
                return true;
            }
        }
        *end = limit;
        return in_frame;
    }

    // The frame's own list read as the RSP runs it, up to end, each command handed to visit: as next_command, and also
    // into its pieces. Turok 3 writes its list in pieces, each reached by a G_DL that pushes, back into the list it is
    // writing (frame_list_end), and what it draws in a piece sets its own scissor: the screens on the Breach's walls,
    // drawn to a 128x128 image of their own, set the full-screen scissor again after it, in the piece, and the weapon is
    // drawn under that one. A G_DL that pushes, to an address in the frame's list before end, goes on there and comes
    // back after it at the piece's G_ENDDL; one anywhere else (a model's list in the game's data) is passed over, as
    // before. The RSP's own stack is as deep as kMaxDepth, and a list that goes round in a loop stops at kMaxSteps.
    template <typename Visit>
    void walk_run_order(uint8_t* rdram, uint32_t end, Visit visit) {
        constexpr uint32_t kMaxDepth = 10;
        constexpr uint32_t kMaxSteps = kMaxFrameBytes / 8 * 4;
        uint32_t stack[kMaxDepth];
        uint32_t depth = 0;
        uint32_t a = frame_start;
        for (uint32_t steps = 0; steps < kMaxSteps; steps++) {
            if (a >= end) {
                if (depth == 0) {
                    return;
                }
                a = stack[--depth];
                continue;
            }
            Command c = read(rdram, a);
            uint32_t op = c.w0 >> 24;
            if (op == dl_opcode && ((c.w0 >> 16) & 0xFF) == 0 && c.w1 >= frame_start && c.w1 < end && (c.w1 & 7) == 0 &&
                depth < kMaxDepth) {
                stack[depth++] = a + 8;
                a = c.w1;
                continue;
            }
            if (op == end_opcode && depth > 0) {
                a = stack[--depth];
                continue;
            }
            visit(a, c);
            a = next_command(rdram, a, end);
        }
    }

    // The screen, from the G_SETSCISSORs the frame has set so far: the furthest right and the furthest down any of them
    // reaches, in 10.2 fixed point, are the screen's last column and row. A frame of one view sets a full-screen
    // scissor; a split screen sets one for each view, none of them the whole screen. Turok 2's two players are the top
    // and bottom halves, and the widest scissor alone, the top half's, put the screen's bottom at the middle: the HUD's
    // scissor stopped there, and player 2 had none.
    bool screen_scissor(uint8_t* rdram, uint32_t end, uint32_t* lrx, uint32_t* lry) {
        *lrx = 0;
        *lry = 0;
        for (uint32_t a = frame_start; a < end; a = next_command(rdram, a, end)) {
            Command c = read(rdram, a);
            if ((c.w0 >> 24) != 0xED) {
                continue;
            }
            uint32_t x = (c.w1 >> 12) & 0xFFF, y = c.w1 & 0xFFF;
            *lrx = x > *lrx ? x : *lrx;
            *lry = y > *lry ? y : *lry;
        }
        return *lrx > 0 && *lry > 0;
    }

    // The screen's last column and row, which a game's full-screen scissor can stop short of: Turok 2's is
    // (0,0)-(479,359) on a 480x360 screen, its last pixel where the RDP wants its size, so it never draws column 479 or
    // row 359. At 4:3 they are black beside the window's black bars; in a widened picture RT64 scales the scissor with
    // the screen, and they become black strips along the window's right and bottom edges. Each G_SETSCISSOR to one
    // pixel short of the colour image's width is opened a column, and one from the top left corner a row too: the
    // colour image doesn't say its height, and a full-screen scissor a column short is a row short too. RT64 then
    // draws, and writes back, the screen's whole height, which is the framebuffer's. A scissor set before the frame's first G_SETCIMG (Turok 2 sets
    // it first) goes with that one. Opened once, a scissor no longer matches, so a second pass leaves it alone.
    void open_scissor_last_pixel(uint8_t* rdram, uint32_t end) {
        uint32_t width = 0; // the colour image's, in 10.2
        for (uint32_t a = frame_start; a < end && width == 0; a = next_command(rdram, a, end)) {
            Command c = read(rdram, a);
            if ((c.w0 >> 24) == 0xFF) {
                width = ((c.w0 & 0xFFF) + 1) * 4;
            }
        }
        walk_run_order(rdram, end, [&](uint32_t a, Command c) {
            uint32_t op = c.w0 >> 24;
            if (op == 0xFF) { // G_SETCIMG
                width = ((c.w0 & 0xFFF) + 1) * 4;
                return;
            }
            if (op != 0xED) {
                return;
            }
            uint32_t ulx = (c.w0 >> 12) & 0xFFF, uly = c.w0 & 0xFFF;
            uint32_t lrx = (c.w1 >> 12) & 0xFFF, lry = c.w1 & 0xFFF;
            if (width <= 4 || lrx != width - 4 || lry == 0 || lry + 4 > 0xFFF) {
                return;
            }
            // A split screen's views at the screen's right edge stop a column short too, and only the column is
            // opened: their bottom is the view's, or where the game's split screen ends, a few rows above the screen's
            // (Turok 2's at row 357 of 360, Turok 3's at 219 of 222), as on the console.
            bool corner = ulx == 0 && uly == 0;
            MEM_W(4, (gpr)(int32_t)a) = (int32_t)((c.w1 & ~0xFFFFFFu) | (width << 12) | (corner ? lry + 4 : lry));
        });
    }
}

bool turok::widescreen_active() {
    return ultramodern::renderer::get_graphics_config().ar_option == ultramodern::renderer::AspectRatio::Expand;
}

// The picture is the window's shape, but never narrower than the screen's own: RT64 leaves bars above and below a screen
// wider than the window.
float turok::picture_aspect() {
    int width = 0, height = 0;
    recompui::get_window_size(width, height);
    const float window = width > 0 && height > 0 ? float(width) / float(height) : 0.0f;
    return std::max(window, wide.rows != 0 ? wide.aspect : 4.0f / 3.0f);
}

// How far the culling reaches past the picture's sides, as an angle off the camera's heading, and how far it reaches at
// most. The margin is for the frames RT64 draws between the game's: they are drawn from the newer frame's display
// lists with the camera partway back to the older one's view, up to a whole frame's turn back at a high refresh rate,
// so while the player turns their trailing edge shows what the newer frame culled past its own sides. Turok 2's stick
// turns 7.6 degrees a frame of the game's own (about 28 a second), and its rooms are chosen more coarsely than the
// pyramid they are tested against: on the Port of Adia's dock, at a Field of View of 115%, a room whose nearest wall
// lay 43.6 degrees off the camera's heading wasn't drawn with the pyramid's sides at 49 degrees, and the frames between
// showed the fog colour down the trailing edge for a frame, two to four times a turn. A margin of a tenth of the
// picture's width (5-7 degrees) left that; 20 degrees doesn't.
constexpr float kCullingMarginDegrees = 20.0f;
constexpr float kCullingMaxDegrees = 80.0f;

// How far past the picture's sides the sky reaches (turok_narrow_frustum): a frame of the game's own turn of the stick,
// for the frames RT64 draws between the game's. And how far its far corners reach to each side, in the world's units,
// past which the margin goes and then the whole pyramid is drawn in towards the eye: Turok 2's sky took corners 5490
// and 6460 to each side (a Field of View of 150% at the game's own width; 100% at the culling's), and showed no
// streaks; at 10040 (150% at 16:9 and the margin) its texture wrapped on 5 frames of 606.
constexpr float kSkyMarginDegrees = 8.0f;
constexpr float kSkyReach = 7680.0f;

// How many times wider than its own a view's culling is let through: own is the tangent of half its own width (the
// 4:3 view the game culls to), and it is widened to the picture, which RT64 widens to the window's aspect ratio with
// Expand (never narrower than 4:3), and the margin past each side. With Expand off it is widened by the margin alone
// while frames are drawn between the game's, and not at all at the game's own rate. The culling was a fixed 21:9
// before, whatever the window: a 4:3 window drew the world out past its sides where nobody sees it, and a 32:9 one
// stopped drawing it a good way short of its edges. margin is the angle past each side, kCullingMarginDegrees for the
// culling.
static float culling_scale(float own, float margin = kCullingMarginDegrees) {
    const bool wide = turok::widescreen_active();
    if (!(own > 0.0f) || (!wide && !interpolating())) {
        return 1.0f;
    }
    float picture = 1.0f;
    if (wide) {
        int width = 0, height = 0;
        recompui::get_window_size(width, height);
        if (width > 0 && height > 0) {
            picture = std::max(1.0f, (float(width) / float(height)) / (4.0f / 3.0f));
        }
    }
    constexpr float kRadians = 3.14159265f / 180.0f;
    const float half = std::min(std::atan(own * picture) + margin * kRadians, kCullingMaxDegrees * kRadians);
    return std::max(1.0f, std::tan(half) / own);
}

void turok::set_display_list_head(uint32_t address, Microcode microcode) {
    head_var = address;
    hook_opcode = microcode == Microcode::F3DEX ? 0x00 : 0xE0; // G_SPNOOP in each
    end_opcode = microcode == Microcode::F3DEX ? 0xB8 : 0xDF;  // G_ENDDL in each
    dl_opcode = microcode == Microcode::F3DEX ? 0x06 : 0xDE;   // G_DL in each
}

// Where the frame's display list starts, which the border and the HUD look back to. Frame interpolation is RT64's own
// matching: forcing interpolation on with a matrix group at the frame's base tears the level's geometry while the
// camera turns (docs/widescreen.md). What the engine adds is the camera cut, which RT64 can't tell from a turn: while
// RT64 interpolates (Framerate above Original), the frame's list starts with room for three commands, no-ops unless
// turok_frame_end finds that a camera cut.
//
// In a video mode wider than 4:3 (wide_screen) the list then says how many rows its screen has (gEXSetLayoutRows,
// runtime-patches/rt64-7-2d-of-a-screen-wider-than-4-3.patch). The games lay their 2D and their menus' models out for a
// 4:3 screen and scale them to whatever the mode's is, so there they come out half as wide again as they should; the
// world they shape for the screen. RT64 then draws the 2D at its own shape in the picture.
extern "C" void turok_frame_begin(uint8_t* rdram) {
    frame_start = head_var != 0 ? (uint32_t)MEM_W(0, (gpr)(int32_t)head_var) : 0;
    hud_open = false;
    weapon_open = false;
    cut_slot = 0;
    if (frame_start != 0 && (frame_start & 7) == 0 && interpolating()) {
        Writer dl{ rdram, frame_start };
        for (int i = 0; i < 3; i++) {
            dl.cmd(hook_opcode << 24, 0); // G_SPNOOP
        }
        dl.finish();
        cut_slot = frame_start;
    }
    wide = turok::widescreen_active() ? wide_screen() : WideScreen{};
    if (wide.rows != 0 && frame_start != 0 && (frame_start & 7) == 0) {
        Writer dl{ rdram, (uint32_t)MEM_W(0, (gpr)(int32_t)head_var) };
        dl.enable();
        dl.cmd(0x64000035, wide.rows); // gEXSetLayoutRows
        dl.finish();
    }
}

// The camera's culling. The games test what to draw against their own view-projection matrix (a float one, the
// camera's, which it also converts for the display list), so whatever is outside the 4:3 view isn't drawn, and the
// sides of a widened picture are missing it. Once the display list's copy is made, the float matrix's x column is
// scaled so its view is as wide as the window and a margin (culling_scale()): the picture is unchanged and the culling
// lets through what the window shows. The view's own half width is its w column's length over its x column's (clip x
// equals w at its side), rows 0-2. First, at any width, the matrix's view is held up to the last frame's for a camera
// cut (note_camera).
extern "C" void turok_widen_culling(uint8_t* rdram, uint32_t matrix) {
    if (matrix == 0) {
        return;
    }
    note_camera(rdram, matrix);
    float x = 0.0f, w = 0.0f;
    for (uint32_t row = 0; row < 3; row++) {
        float m[4];
        for (uint32_t column = 0; column < 4; column++) {
            uint32_t bits = (uint32_t)MEM_W(0, (gpr)(int32_t)(matrix + row * 16 + column * 4));
            std::memcpy(&m[column], &bits, sizeof(float));
        }
        x += m[0] * m[0];
        w += m[3] * m[3];
    }
    const float scale = x > 0.0f ? culling_scale(std::sqrt(w / x)) : 1.0f;
    if (scale == 1.0f) {
        return;
    }
    const float kScale = 1.0f / scale;
    for (uint32_t row = 0; row < 4; row++) {
        uint32_t a = matrix + row * 16; // [row][0]: clip x = sum of v[row] * m[row][0]
        float f;
        uint32_t bits = (uint32_t)MEM_W(0, (gpr)(int32_t)a);
        std::memcpy(&f, &bits, sizeof(f));
        f *= kScale;
        std::memcpy(&bits, &f, sizeof(f));
        MEM_W(0, (gpr)(int32_t)a) = (int32_t)bits;
    }
}

// The level's own culling. Apart from the matrix, the camera makes a view pyramid in its own space, its apex at the eye
// and its far corners from the field of view, which it then moves into the world and takes its side planes and bounding
// box from: the level's rooms are chosen against that. Turok 2's is 4:3 and a little wider than its view (its far
// corners' x over their depth 0.598 at the game's own field of view, where the view's half width is 0.570), so a
// widened picture had the level missing at its sides, whatever the matrix let through. Each point's x (a float, every
// 12 bytes from points, the eye's 0) is scaled as turok_widen_culling scales the matrix, from the pyramid's own half
// width, a far corner's x over its depth, so the pyramid takes in what the window shows.
static uint32_t frustum_points = 0; // the pyramid turok_widen_frustum last widened, for turok_narrow_frustum
static float frustum_own = 0.0f;    // its own half width, a far corner's x over its depth
static float frustum_scale = 1.0f;  // and what its x was scaled by
static float frustum_depth = 0.0f;  // and a far corner's depth

// Each point's x scaled by x_scale, then all three of its coordinates by scale.
static void scale_frustum(uint8_t* rdram, uint32_t points, uint32_t count, float x_scale, float scale = 1.0f) {
    for (uint32_t i = 0; i < count; i++) {
        for (uint32_t k = 0; k < 3; k++) {
            const uint32_t a = points + i * 12 + k * 4;
            float f;
            uint32_t bits = (uint32_t)MEM_W(0, (gpr)(int32_t)a);
            std::memcpy(&f, &bits, sizeof(f));
            f *= (k == 0 ? x_scale : 1.0f) * scale;
            std::memcpy(&bits, &f, sizeof(f));
            MEM_W(0, (gpr)(int32_t)a) = (int32_t)bits;
        }
    }
}

extern "C" void turok_widen_frustum(uint8_t* rdram, uint32_t points, uint32_t count) {
    frustum_points = 0;
    if (points == 0) {
        return;
    }
    float own = 0.0f, depth = 0.0f;
    for (uint32_t i = 0; i < count && own == 0.0f; i++) {
        float p[3];
        for (uint32_t k = 0; k < 3; k++) {
            uint32_t bits = (uint32_t)MEM_W(0, (gpr)(int32_t)(points + i * 12 + k * 4));
            std::memcpy(&p[k], &bits, sizeof(float));
        }
        if (p[2] != 0.0f) {
            own = std::fabs(p[0] / p[2]);
            depth = std::fabs(p[2]);
        }
    }
    const float kScale = culling_scale(own);
    if (kScale == 1.0f) {
        return;
    }
    scale_frustum(rdram, points, count, kScale);
    frustum_points = points;
    frustum_own = own;
    frustum_scale = kScale;
    frustum_depth = depth;
}

// The sky. Turok 2's and Turok 3's camera draws its sky from the same pyramid, moved into the world: the eye and the
// four far corners are laid flat at the sky's height and drawn as four triangles, eye to corner to corner, whose
// vertices and texture coordinates the game stores in 16 bits, the texture's from the vertices' world x and z
// (Turok 2's func_00282340, 3.2 units a world unit, a vertex's tile taken off only once a triangle is a whole tile,
// 10240, from the origin). The culling's width, its margin and all, took the corners as far as tan(80 degrees), 5.7
// times their depth, at a Field of View of 150%, and a triangle's texture coordinates wrapped past 16 bits: the sky
// showed streaks of its texture stretched across it, jumping from one look to another at a few headings of a full
// turn. Once the planes and box are taken from the widened pyramid, its points (still at points, in the camera's own
// space) are scaled back to the picture's width and kSkyMarginDegrees past it, the corners reaching kSkyReach to each
// side at most: a narrower margin, then, where the picture alone reaches further (a wide window at a wide field of
// view), the pyramid drawn in towards the eye, its shape the picture's, so the sky still covers the picture but stops
// nearer than the far distance. The game's hook moves them into the world again for the sky. Nonzero when it changed
// them, so the game moves them; zero when points isn't the pyramid turok_widen_frustum widened this frame.
extern "C" uint32_t turok_narrow_frustum(uint8_t* rdram, uint32_t points, uint32_t count) {
    if (points == 0 || points != frustum_points) {
        return 0;
    }
    frustum_points = 0;
    const float own = frustum_own;
    const float picture = own * culling_scale(own, 0.0f);
    const float reach = frustum_depth > 0.0f ? kSkyReach / frustum_depth : picture;
    const float sky = std::min(own * culling_scale(own, kSkyMarginDegrees), std::max(picture, reach));
    scale_frustum(rdram, points, count, sky / own / frustum_scale, sky > reach ? reach / sky : 1.0f);
    return 1;
}

// The border: a vertical G_FILLRECT at most 4 pixels wide, a quarter of the screen high or more, at its left or right
// edge, or a horizontal one at most 4 pixels high, a quarter of the screen wide or more, at its top or bottom edge,
// becomes a no-op, in the frame's own display list. Turok 2's are a pixel each, its rows 0 and 359 drawn after the HUD,
// and in a widened picture, with no black bars above and below it, they are black strips along the window's top and
// bottom edges. Then the screen's last column and row, which the games' scissor can leave out: open_scissor_last_pixel.
//
// First, the camera cut: if a camera cut since the last frame was sent, the room frame_begin left at the list's start
// gets RT64's extended GBI and a matrix group for the projections that ignores them (gEXMatrixGroupNoInterpolate,
// G_MTX_PROJECTION), so RT64 matches this frame's view to none of the last's. Its frames between the two then show the
// new shot, where they drew the camera partway between the two: Turok 1's Campaigner death scene showed, between a
// rooftop and a hall, a flat tan field with one pillar.
extern "C" void turok_frame_end(uint8_t* rdram) {
    if (camera_cut && cut_slot != 0) {
        Writer dl{ rdram, cut_slot };
        dl.enable();
        dl.cmd(0x6400000C, 0); // gEXMatrixGroupNoInterpolate(G_EX_NOPUSH, G_MTX_PROJECTION, G_EX_EDIT_NONE): the id
        dl.cmd(1 << 1, 0);     //   G_EX_ID_IGNORE, proj, every component skipped
    }
    camera_cut = false;
    camera_count = 0;
    cut_slot = 0;

    uint32_t end;
    if (!turok::widescreen_active() || !frame_list_end(rdram, &end)) {
        return;
    }
    uint32_t lrx, lry;
    if (!screen_scissor(rdram, end, &lrx, &lry)) {
        return;
    }
    constexpr uint32_t kEdge = 4 * 4; // 10.2
    for (uint32_t a = frame_start; a < end; a = next_command(rdram, a, end)) {
        Command c = read(rdram, a);
        if ((c.w0 >> 24) != 0xF6) { // G_FILLRECT
            continue;
        }
        uint32_t r_lrx = (c.w0 >> 12) & 0xFFF, r_lry = c.w0 & 0xFFF;
        uint32_t r_ulx = (c.w1 >> 12) & 0xFFF, r_uly = c.w1 & 0xFFF;
        if (r_lrx < r_ulx || r_lry < r_uly) {
            continue;
        }
        bool vertical = (r_lrx - r_ulx) <= kEdge && (r_lry - r_uly) * 4 >= lry;
        bool at_side = r_ulx <= kEdge || r_lrx + kEdge >= lrx;
        bool horizontal = (r_lry - r_uly) <= kEdge && (r_lrx - r_ulx) * 4 >= lrx;
        bool at_end = r_uly <= kEdge || r_lry + kEdge >= lry;
        if ((vertical && at_side) || (horizontal && at_end)) {
            MEM_W(0, (gpr)(int32_t)a) = 0; // G_SPNOOP
            MEM_W(4, (gpr)(int32_t)a) = 0;
        }
    }
    open_scissor_last_pixel(rdram, end);
}

// Before the HUD: the frame's scissors so far opened to the screen's last column and row (open_scissor_last_pixel),
// then the scissor pushed and set to the whole window (down to the screen's bottom: RT64 writes back as many rows as
// were drawn to), and automatic anchoring on, which puts each HUD rectangle at the side it's nearest by where it sits
// on the screen. In a split screen each view draws its own HUD, under the view's scissor, the last the frame set:
// there it is by where the rectangle sits in the view, and the side is the view's (rt64-3-auto-anchor-hud.patch).
// While the HUD is open it does nothing, as turok_hud_end does while it is closed: a game that closes the HUD around
// something drawn in it only on some paths (Turok 2's weapon menu) opens it again where the paths meet.
extern "C" void turok_hud_begin(uint8_t* rdram) {
    if (hud_open) {
        return;
    }
    uint32_t head;
    if (!turok::widescreen_active() || !head_valid(rdram, &head)) {
        return;
    }
    open_scissor_last_pixel(rdram, head);
    uint32_t lrx, lry;
    if (!screen_scissor(rdram, head, &lrx, &lry)) {
        return;
    }
    uint32_t view_w0 = 0, view_w1 = 0, width = 0; // the last G_SETSCISSOR, and the colour image's width, in 10.2
    Command cimg = {};                             // the last G_SETCIMG
    for (uint32_t a = frame_start; a < head; a = next_command(rdram, a, head)) {
        Command c = read(rdram, a);
        if ((c.w0 >> 24) == 0xED) {
            view_w0 = c.w0;
            view_w1 = c.w1;
        } else if ((c.w0 >> 24) == 0xFF) {
            cimg = c;
            width = ((c.w0 & 0xFFF) + 1) * 4;
        }
    }
    // The HUD's scissor reaches at least a 4:3 screen's bottom. RT64 narrows a framebuffer pair to 4:3, and so widens
    // its view and HUD, only if the scissors it drew under are 4:3-shaped, and a top view's HUD comes before the frame
    // sets any scissor below it: Turok 2's two players' top half (0,0)-(480,179) and its HUD's scissor to row 179 made
    // a pair 480x179, drawn stretched across the window, its HUD and 3D both. In a video mode wider than 4:3 the pair is
    // held up to that shape, so it reaches that screen's bottom and no further.
    const uint32_t screen_lry = wide.rows != 0 ? wide.rows * 4 : width * 3 / 4;
    lry = lry > screen_lry ? lry : screen_lry;
    uint32_t v_ulx = (view_w0 >> 12) & 0xFFF, v_uly = view_w0 & 0xFFF;
    uint32_t v_lrx = (view_w1 >> 12) & 0xFFF, v_lry = view_w1 & 0xFFF;
    // A view of a split screen: narrower than the screen, or less than nine tenths of the screen high (Turok 3's
    // screen is 284x222, a little taller than 4:3; Turok 2's two players are halves 480 wide and 178 high).
    bool view = width > 0 && v_lrx > v_ulx && v_lry > v_uly &&
                (v_ulx > 4 || v_lrx + 4 < width || (v_lry - v_uly) * 10 < screen_lry * 9);
    Writer dl{ rdram, head };
    dl.enable();
    // In a view, the HUD is a framebuffer pair of its own, apart from the weapon drawn before it, which follows the
    // view's second Z clear: in the HUD's pair, the weapon's viewport doesn't span the pair's scissor, and RT64 narrowed
    // it to 4:3 around the window's centre (a right-hand quarter's at 21:9 ended at the 4:3 picture's edge, a quarter of
    // the view short of the window's). Judged by the view's own scissor, as the view's world is, it is widened with it.
    const bool own_pair = view && cimg.w1 != 0;
    if (own_pair) {
        dl.new_pair(cimg);
    }
    // What follows the HUD gets a pair of its own only in a view narrower than the screen (turok_hud_end).
    const bool full_width = v_ulx <= 4 && v_lrx + 4 >= width;
    hud_cimg = own_pair && !full_width ? cimg : Command{};
    hud_view = { (v_ulx << 16) | v_uly, (v_lrx << 16) | v_lry };
    dl.cmd(0x64000017, 0); // gEXPushScissor
    dl.cmd(0x64000005, (kOriginLeft << 2) | (kOriginRight << 14)); // gEXSetScissor(G_SC_NON_INTERLACE, LEFT, RIGHT,
    dl.cmd(0, lry & 0xFFFF);                                         //   0, 0, 0, lry)
    if (view) {
        dl.cmd(0x64000034, 2);                       // gEXSetAutoAnchor(in a view,
        dl.cmd(hud_view.w0, hud_view.w1);            //   ulx, uly, lrx, lry)
    } else {
        dl.cmd(0x64000034, 1); // gEXSetAutoAnchor(on)
    }
    dl.finish();
    hud_open = true;
}

extern "C" void turok_hud_end(uint8_t* rdram) {
    if (!hud_open) {
        return;
    }
    hud_open = false;
    uint32_t head;
    if (!head_valid(rdram, &head)) {
        return;
    }
    Writer dl{ rdram, head };
    dl.enable();
    // What a view narrower than the screen draws after its HUD, Turok 2's text of a deathmatch player's set-up, stays
    // at the view's centre: with no anchoring RT64 keeps its shape around the window's centre, which put a quarter's text
    // toward the middle of the window. The border's fills, which reach the view's sides, are left where they are. It
    // holds until the next view's HUD, for what is drawn under this view's scissor (rt64-8-text-after-a-views-hud.patch).
    if (hud_cimg.w0 != 0) {
        dl.cmd(0x64000034, 3);            // gEXSetAutoAnchor(centred in a view,
        dl.cmd(hud_view.w0, hud_view.w1); //   ulx, uly, lrx, lry)
    } else {
        dl.cmd(0x64000034, 0); // gEXSetAutoAnchor(off)
    }
    dl.cmd(0x64000018, 0); // gEXPopScissor
    // And what a view narrower than the screen draws after its HUD, its border, a pair of its own: in the HUD's, the
    // line between a top and a bottom quarter, a fill as wide as the quarter, stopped at the 4:3 picture's edges. A
    // view as wide as the screen (Turok 2's two players' halves) goes on in the HUD's pair, whose scissor is 4:3-shaped:
    // the text the game draws there after the HUD, in a pair judged by the upper half's own scissor (480x179), was
    // stretched with the view.
    if (hud_cimg.w0 != 0) {
        dl.new_pair(hud_cimg);
    }
    dl.finish();
}

// The player's weapon, while RT64 interpolates. Turok 1 draws the weapon in its hands with matrices in the world's
// space, so they move as far as the camera does, and RT64 tells a matrix's movement from a jump by its speed: one that
// starts from rest, or turns back, it draws at once where it ends, where it moves on smoothly from another. A flick of
// the mouse from still is such a start, and the weapon was drawn a whole frame of the turn ahead while the camera
// turned half of it, a jolt sideways; while the screen shakes the matrices turn back every frame, some snapped and some
// moved, and the weapon's parts came apart. Around it, a matrix group for the modelview whose position and rotation are
// always moved smoothly (G_EX_COMPONENT_INTERPOLATE, the rest RT64's own), and as the camera sees them
// (G_EX_GROUP_FOLLOWS_VIEW, runtime-patches' rt64-11): moved in the world, the weapon came nearer and lower between two
// of the game's frames, and its parts slid against each other, the more the faster the view turned. A camera cut's
// frame has it too: with a view matched to none of the last's (turok_frame_end), the group's weapon is drawn where the
// game has it, at the new shot at once. Without the group RT64 still matched the weapon's matrices to the last frame's
// and turned it on the spot between the two, at a flick of the mouse past the 45 degrees that count as a cut.
// weapon_end does nothing unless weapon_begin wrote its group.
extern "C" void turok_weapon_begin(uint8_t* rdram) {
    if (weapon_open) {
        return;
    }
    uint32_t head;
    if (!interpolating() || !head_valid(rdram, &head)) {
        return;
    }
    constexpr uint32_t kSkip = 0, kInterpolate = 1, kAuto = 2; // G_EX_COMPONENT_*
    constexpr uint32_t kParams = 1 |                                           // G_EX_PUSH, G_MTX_MODELVIEW
                                 (1 << 2) |                                    // G_EX_COMPONENT_DECOMPOSE
                                 (kInterpolate << 3) | (kInterpolate << 5) |   // position, rotation
                                 (kAuto << 7) | (kAuto << 9) | (kAuto << 11) | // scale, skew, perspective
                                 (kSkip << 13) |                               // vertices
                                 (kAuto << 15) |                               // tiles
                                 (1 << 17) |                                   // G_EX_ORDER_AUTO
                                 (kAuto << 20) |                               // aspect
                                 (kSkip << 22) |                               // texture coordinates
                                 (kAuto << 24) |                               // look-at
                                 (1 << 26);                                    // G_EX_GROUP_FOLLOWS_VIEW (rt64-11)
    Writer dl{ rdram, head };
    dl.enable();
    dl.cmd(0x6400000C, 0xFFFFFFFF); // gEXMatrixGroup(G_EX_ID_AUTO, ...): RT64 matches its matrices to the last frame's
    dl.cmd(kParams, 0);             //   by their calls, as it does outside a group
    dl.finish();
    weapon_open = true;
}

extern "C" void turok_weapon_end(uint8_t* rdram) {
    if (!weapon_open) {
        return;
    }
    weapon_open = false;
    uint32_t head;
    if (!head_valid(rdram, &head)) {
        return;
    }
    Writer dl{ rdram, head };
    dl.enable();
    dl.cmd(0x6400000D, 1); // gEXPopMatrixGroup(G_MTX_MODELVIEW)
    dl.finish();
}
