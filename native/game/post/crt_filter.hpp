#pragma once
// PORT-ONLY (not original): CRT picture-tube filter over the whole presented frame (PC SETTINGS > EFFECTS, baroque_port.ini
// crt / crt_signal / crt_curve). Off by default; never touches the game logic.
//
// Model (all passes in float, linear light where light adds up):
//   1. the frame -> the PS2 video raster: 448 lines (the 480i picture of the original) by 754 samples per 4:3 line
//      (4 x the NTSC colour subcarrier, 14.3 MHz), box-averaged in linear light, gamma-encoded like the PS2's output;
//   2. the video signal, per line, as a set receives it:
//      RGB        the three colours on their own wires (a little amplifier bandwidth only);
//      S-Video    brightness and colour on separate wires; colour is QAM on the 3.58 MHz subcarrier, band-limited
//                 (I 1.3 MHz, Q 0.4 MHz) and demodulated by the set: colour bleeds, brightness stays sharp;
//      Composite  brightness + modulated colour summed on one wire, separated again by the set's notch filter: soft
//                 brightness, colour bleed, rainbow fringes on fine detail, and the dot crawl along colour edges,
//                 moving with the subcarrier phase of each field (4-field NTSC sequence); a little signal noise and
//                 the set's sharpness (peaking) on brightness;
//   3. the tube, at the window resolution: interlace (each 1/59.94 s field lights only its own lines), a Gaussian
//      beam spot per line whose height grows with brightness (dark areas show the line gaps, bright ones bloom them
//      shut), integrated over each window pixel (no moire or banding at non-integer scales), horizontal spot, TV
//      convergence error and focus loss toward the edges, the phosphor mask sized from the tube's TVL and integrated
//      per pixel (it fades out where the window has too few pixels to draw it, as it is invisible from a sofa),
//      halation (light scattered in the glass), the edge falloff, curved glass with rounded corners, and the raster
//      breathing slightly larger on bright scenes (high-voltage sag);
//   4. interlace shimmer: both fields are shown together, the current one a little brighter (59.94 Hz).
// Written for this port (no third-party shader code).
namespace baroque::game::post {

bool crtActive();   // portSettings().crt != 0 (and the shaders compiled)
// Starts a presented frame of w x h: binds an offscreen target (colour + depth, the 2-D projection of that size) the
// caller draws the frame into. Returns true (kept for the call site).
bool crtBegin(int w, int h);
// Rebinds the framebuffer that was active at crtBegin and draws the tube over it.
void crtEnd();

}  // namespace baroque::game::post
