// PORT-ONLY: CRT picture-tube filter (see crt_filter.hpp).
//
// Written for this port.
#include "game/post/crt_filter.hpp"

#include "game/present/present_config.hpp"
#include "platform/platform.hpp"

#include "raylib.h"
#include "rlgl.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace baroque::game::post {
namespace {

const char* kVs = R"(#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec4 vertexColor;
uniform mat4 mvp;
out vec2 uv;
void main() { uv = vertexTexCoord; gl_Position = mvp * vec4(vertexPosition, 1.0); }
)";

// Conventions: every target is a GL texture (row 0 = bottom) drawn with the same orthographic mapping, so a pass whose
// output has the size of its input reads texel ivec2(gl_FragCoord.xy). Line L of the raster (0 = top) is row H-1-L.

// 1. scene -> video raster (Ws x 448): exact area average (each raster sample covers its footprint of window pixels,
// weighted by overlap) in linear light, gamma-encoded output
const char* kFsDown = R"(#version 330
uniform sampler2D texture0;
uniform vec2 dstSize;
uniform vec2 srcSize;
out vec4 finalColor;
void main() {
    vec2 ratio = srcSize / dstSize;
    vec2 a = floor(gl_FragCoord.xy) * ratio, b = a + ratio;
    ivec2 p0 = ivec2(floor(a));
    vec3 acc = vec3(0.0);
    float wsum = 0.0;
    for (int j = 0; j < 8; ++j) {
        float y = float(p0.y + j);
        if (y >= b.y) break;
        float wy = min(y + 1.0, b.y) - max(y, a.y);
        for (int i = 0; i < 8; ++i) {
            float x = float(p0.x + i);
            if (x >= b.x) break;
            float w = (min(x + 1.0, b.x) - max(x, a.x)) * wy;
            ivec2 q = clamp(ivec2(int(x), int(y)), ivec2(0), ivec2(srcSize) - 1);
            acc += pow(max(texelFetch(texture0, q, 0).rgb, 0.0), vec3(2.2)) * w;
            wsum += w;
        }
    }
    finalColor = vec4(pow(acc / max(wsum, 1e-5), vec3(1.0 / 2.2)), 1.0);
}
)";

const char* kNtscCommon = R"(
const mat3 toYiq = mat3(0.299, 0.596, 0.211, 0.587, -0.274, -0.523, 0.114, -0.322, 0.312);
const mat3 toRgb = mat3(1.0, 1.0, 1.0, 0.956, -0.272, -1.106, 0.621, -0.647, 1.703);
uniform vec2 size;
uniform float field;   // field counter (the current field lights the lines of parity field mod 2)
// subcarrier phase (in cycles) of sample x on raster line L: 4 samples per cycle; 227.5 cycles per line (+1/2 per
// field line) and 262.5 lines per field (+3/4 per field): the 4-field NTSC colour sequence. A line of the other parity
// belongs to the previous field.
float phase(float x, float L) {
    float f = field - mod(L - field, 2.0);
    return 0.25 * x + 0.75 * f + 0.5 * floor(L * 0.5);
}
float hash(vec3 p) {
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.x + p.y) * p.z);
}
)";

// 2a. encode: band-limited YIQ -> composite (r = signal) or S-Video (g = luma, b = chroma)
const char* kFsEncode = R"(#version 330
uniform sampler2D texture0;
uniform int signalType;   // 1 S-Video, 2 composite
uniform float noiseAmt;
out vec4 finalColor;
%COMMON%
vec3 yiqAt(int x, int row) { return toYiq * texelFetch(texture0, ivec2(clamp(x, 0, int(size.x) - 1), row), 0).rgb; }
void main() {
    int x = int(gl_FragCoord.x), row = int(gl_FragCoord.y);
    float L = size.y - 1.0 - float(row);
    float y = 0.0, wy = 0.0, I = 0.0, wi = 0.0, Q = 0.0, wq = 0.0;
    for (int k = -12; k <= 12; ++k) {
        vec3 c = yiqAt(x + k, row);
        float f = float(k);
        float a = exp(-f * f / 0.72);     // luma ~4.2 MHz
        float bi = exp(-f * f / 4.5);     // I 1.3 MHz
        float bq = exp(-f * f / 24.5);    // Q 0.4 MHz
        y += c.x * a; wy += a;
        I += c.y * bi; wi += bi;
        Q += c.z * bq; wq += bq;
    }
    y /= wy; I /= wi; Q /= wq;
    float ph = 6.2831853 * phase(float(x), L);
    float C = I * cos(ph) + Q * sin(ph);
    float n = noiseAmt * (hash(vec3(float(x), float(row), field)) - 0.5);
    if (signalType == 2) finalColor = vec4(y + C + n, y, C, 1.0);
    else finalColor = vec4(y + C, y + n * 0.3, C, 1.0);
}
)";

// 2b. decode as the set does. Composite: notch filter (zero at the subcarrier) for brightness, the rest demodulated as
// colour (cross-colour and dot crawl stay in); S-Video: separate luma, chroma demodulated; RGB: amplifier bandwidth.
const char* kFsDecode = R"(#version 330
uniform sampler2D texture0;
uniform int signalType;   // 0 RGB (texture0 = the raster), 1 S-Video, 2 composite (texture0 = the encoded signal)
uniform float sharp;      // the set's sharpness: peaking on brightness
uniform float chromaSigma;
uniform float sat;
out vec4 finalColor;
%COMMON%
vec4 E(int x, int row) { return texelFetch(texture0, ivec2(clamp(x, 0, int(size.x) - 1), row), 0); }
float notch(int x, int row) {   // [0.5 1 1 1 0.5] / 4: one subcarrier cycle, zero response at 3.58 MHz
    return (0.5 * E(x - 2, row).r + E(x - 1, row).r + E(x, row).r + E(x + 1, row).r + 0.5 * E(x + 2, row).r) * 0.25;
}
void main() {
    int x = int(gl_FragCoord.x), row = int(gl_FragCoord.y);
    float L = size.y - 1.0 - float(row);
    if (signalType == 0) {
        vec3 a = vec3(0.0); float w = 0.0;
        for (int k = -2; k <= 2; ++k) { float g = exp(-float(k * k) / 0.5); a += E(x + k, row).rgb * g; w += g; }
        finalColor = vec4(a / w, 1.0);
        return;
    }
    // brightness and its peaking
    float Y = 0.0, Yw = 0.0, ww = 0.0;
    for (int k = -4; k <= 4; ++k) {
        float yk = signalType == 2 ? notch(x + k, row) : E(x + k, row).g;
        if (k == 0) Y = yk;
        float g = exp(-float(k * k) / 4.5);
        Yw += yk * g; ww += g;
    }
    Y += sharp * (Y - Yw / ww);
    // colour: demodulate the chroma (composite: what the notch removed) with the set's low-pass
    float I = 0.0, Q = 0.0, w = 0.0;
    float s2 = 2.0 * chromaSigma * chromaSigma;
    for (int k = -9; k <= 9; ++k) {
        float c = signalType == 2 ? E(x + k, row).r - notch(x + k, row) : E(x + k, row).b;
        float ph = 6.2831853 * phase(float(x + k), L);
        float g = exp(-float(k * k) / s2);
        I += c * cos(ph) * g; Q += c * sin(ph) * g; w += g;
    }
    I = 2.0 * I / w; Q = 2.0 * Q / w;
    finalColor = vec4(toRgb * vec3(Y, I * sat, Q * sat), 1.0);
}
)";

// glow source: 4 x 4 box in linear light, then separable Gaussian
const char* kFsGlowDown = R"(#version 330
uniform sampler2D texture0;
uniform vec2 srcSize;
out vec4 finalColor;
void main() {
    ivec2 o = ivec2(floor(gl_FragCoord.xy)) * 4;
    vec3 a = vec3(0.0);
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i)
            a += pow(clamp(texelFetch(texture0, min(o + ivec2(i, j), ivec2(srcSize) - 1), 0).rgb, 0.0, 1.0), vec3(2.2));
    finalColor = vec4(a / 16.0, 1.0);
}
)";
const char* kFsBlur = R"(#version 330
uniform sampler2D texture0;
uniform vec2 dir;
uniform vec2 size;
out vec4 finalColor;
void main() {
    ivec2 p = ivec2(floor(gl_FragCoord.xy));
    vec3 a = vec3(0.0); float w = 0.0;
    for (int k = -6; k <= 6; ++k) {
        float g = exp(-float(k * k) / 8.0);
        ivec2 q = clamp(p + ivec2(dir) * k, ivec2(0), ivec2(size) - 1);
        a += texelFetch(texture0, q, 0).rgb * g; w += g;
    }
    finalColor = vec4(a / w, 1.0);
}
)";
// average picture brightness (for the raster breathing), eased like the high-voltage regulation
const char* kFsAvg = R"(#version 330
uniform sampler2D texture0;   // glow (linear)
uniform sampler2D prevTex;
uniform vec2 srcSize;
uniform float ease;
out vec4 finalColor;
void main() {
    float s = 0.0;
    for (int j = 0; j < 8; ++j)
        for (int i = 0; i < 16; ++i)
            s += dot(texelFetch(texture0, ivec2((vec2(i, j) + 0.5) / vec2(16.0, 8.0) * srcSize), 0).rgb, vec3(0.299, 0.587, 0.114));
    s /= 128.0;
    float prev = texelFetch(prevTex, ivec2(0), 0).r;
    finalColor = vec4(mix(prev, s, ease), 0.0, 0.0, 1.0);
}
)";

// 3. the tube
const char* kFsTube = R"(#version 330
in vec2 uv;
uniform sampler2D texture0;   // decoded signal (gamma-encoded, float)
uniform sampler2D glowTex;    // linear
uniform sampler2D avgTex;
uniform vec2 srcSize;
uniform vec2 outSize;
uniform float curve;
uniform float field;          // parity of the field being drawn
uniform float otherField;     // weight share of the other field (0 = rolling scan: it has faded)
uniform vec2 beam;            // vertical spot sigma in raster lines, dark / bright
uniform float beamX;          // horizontal spot sigma in samples
uniform float conv;           // convergence error (samples)
uniform float focus;          // spot growth toward the corners
uniform float maskAmt;
uniform int maskType;         // 0 aperture grille, 1 slot mask
uniform float tvl;            // phosphor triads across a 4:3 picture width
uniform float glow;
uniform float vignette;
uniform float breathe;
uniform int linearOut;
out vec4 finalColor;

float erfA(float x) {
    float s = sign(x); x = abs(x);
    float t = 1.0 / (1.0 + 0.3275911 * x);
    return s * (1.0 - (((((1.061405429 * t - 1.453152027) * t) + 1.421413741) * t - 0.284496736) * t + 0.254829592) * t * exp(-x * x));
}
vec3 sig(float x, float L) {
    ivec2 p = ivec2(clamp(int(x), 0, int(srcSize.x) - 1), int(srcSize.y) - 1 - int(L));
    return pow(clamp(texelFetch(texture0, p, 0).rgb, 0.0, 1.25), vec3(2.2));
}
float chan(float px, float L, float sx, int ch) {
    float x0 = floor(px - 0.5);
    float a = 0.0, w = 0.0;
    for (int i = -2; i <= 2; ++i) {
        float xi = x0 + float(i);
        float d = px - (xi + 0.5);
        float g = exp(-d * d / (2.0 * sx * sx));
        a += sig(xi, L)[ch] * g; w += g;
    }
    return a / w;
}
vec2 warp(vec2 p) {
    vec2 c = p * 2.0 - 1.0;
    c /= vec2(1.0 + 0.5 * 0.031 * curve, 1.0 + 0.5 * 0.041 * curve);
    c *= vec2(1.0 + c.y * c.y * 0.031 * curve, 1.0 + c.x * c.x * 0.041 * curve);
    return c * 0.5 + 0.5;
}
// fraction of [u0, u1] (in periods) covered by the periodic interval [a, b) of each unit period
float cover(float u0, float u1, float a, float b) {
    float F1 = floor(u1) * (b - a) + clamp(fract(u1), a, b) - a;
    float F0 = floor(u0) * (b - a) + clamp(fract(u0), a, b) - a;
    return (F1 - F0) / max(u1 - u0, 1e-5);
}
vec3 phosphors(vec2 fc, float pitch) {
    float u0 = (fc.x - 0.5) / pitch, u1 = (fc.x + 0.5) / pitch;
    const float gap = 0.12;   // dark gap around each stripe (fraction of the triad)
    vec3 m;
    for (int c = 0; c < 3; ++c) {
        float a = float(c) / 3.0 + gap * 0.5, b = float(c + 1) / 3.0 - gap * 0.5;
        m[c] = cover(u0, u1, a, b) / (b - a);
    }
    if (maskType == 1) {   // slots: each triad column broken into slots, neighbouring columns offset by half a slot
        float slot = pitch * 1.6;
        float off = mod(floor((fc.x) / pitch), 2.0) * 0.5;
        float v0 = (fc.y - 0.5) / slot + off, v1 = (fc.y + 0.5) / slot + off;
        m *= cover(v0, v1, 0.0, 0.85) / 0.85;
    }
    return m;
}
void main() {
    float avg = texelFetch(avgTex, ivec2(0), 0).r;
    vec2 p0 = (uv - 0.5) / (1.0 + breathe * avg) + 0.5;   // the raster grows with the beam current
    vec2 q = warp(p0);
    if (q.x < 0.0 || q.x > 1.0 || q.y < 0.0 || q.y > 1.0) { finalColor = vec4(0.0, 0.0, 0.0, 1.0); return; }
    vec2 c = q * 2.0 - 1.0;
    float r2 = dot(c * c, vec2(0.5));
    float rc = 0.05 * curve;
    vec2 dc = max(abs(c) - (1.0 - rc), 0.0);
    float inside = curve > 0.0 ? 1.0 - smoothstep(rc - 2.5 / outSize.y, rc, length(dc)) : 1.0;

    vec2 p = q * srcSize;
    float py = p.y - 0.5;
    float h = 0.5 * srcSize.y / outSize.y;   // half a window pixel, in lines
    float sx = beamX * (1.0 + focus * r2);
    vec3 offs = vec3(conv * (0.35 + c.x * abs(c.x)), 0.0, -conv * (0.35 + c.x * abs(c.x)));
    vec3 col = vec3(0.0);
    float y0 = floor(py);
    for (int n = -2; n <= 3; ++n) {
        float L = y0 + float(n);
        if (L < 0.0 || L >= srcSize.y) continue;
        bool cur = mod(L, 2.0) == field;
        float wf = 2.0 * (cur ? 1.0 - otherField : otherField);
        if (wf <= 0.0) continue;
        vec3 lc = vec3(chan(p.x + offs.r, L, sx, 0), chan(p.x, L, sx, 1), chan(p.x + offs.b, L, sx, 2));
        float lum = dot(lc, vec3(0.299, 0.587, 0.114));
        float sigma = mix(beam.x, beam.y, pow(clamp(lum, 0.0, 1.0), 0.6)) * (1.0 + focus * 0.5 * r2);
        float d = py - L;
        float k = 0.70710678 / sigma;
        col += lc * wf * 0.5 * (erfA((d + h) * k) - erfA((d - h) * k)) / (2.0 * h);
    }
    // phosphor mask, sized from the tube's TVL; fades out where it cannot be drawn
    float pitch = outSize.y * (4.0 / 3.0) / tvl;
    float lumc = dot(col, vec3(0.299, 0.587, 0.114));
    float amt = maskAmt * smoothstep(2.2, 4.2, pitch) * (1.0 - 0.5 * clamp(lumc, 0.0, 1.0));
    col *= mix(vec3(1.0), phosphors(gl_FragCoord.xy, pitch), amt);
    // halation: light scattered inside the glass
    vec3 g = texture(glowTex, vec2(q.x, 1.0 - q.y)).rgb;
    col = col * (1.0 - glow) + g * glow;   // redistributes light, adds none
    col *= 1.0 - vignette * r2;
    col = max(col, 0.0) * inside;
    finalColor = linearOut != 0 ? vec4(col, 1.0) : vec4(pow(min(col, 1.0), vec3(1.0 / 2.2)), 1.0);
}
)";

struct Tgt {
    unsigned fbo = 0, tex = 0;
    int w = 0, h = 0;
};

struct Crt {
    bool tried = false, ok = false;
    Shader down{}, enc{}, dec{}, glowDown{}, blur{}, avg{}, tube{};
    RenderTexture2D scene{};
    Tgt raster, signal, decoded, g1, g2, g3, avgT[2];
    int avgCur = 0;
    unsigned prev = 0;
    int w = 0, h = 0;
    bool drew = false;
} gCrt;

std::string withCommon(const char* src) {
    std::string s = src;
    const size_t i = s.find("%COMMON%");
    if (i != std::string::npos) s.replace(i, 8, kNtscCommon);
    return s;
}
bool load(Shader& s, const char* fs) {
    const std::string f = withCommon(fs);
    s = LoadShaderFromMemory(kVs, f.c_str());
    return s.id != rlGetShaderIdDefault();
}
bool init() {
    if (gCrt.tried) return gCrt.ok;
    gCrt.tried = true;
    gCrt.ok = load(gCrt.down, kFsDown) && load(gCrt.enc, kFsEncode) && load(gCrt.dec, kFsDecode) &&
              load(gCrt.glowDown, kFsGlowDown) && load(gCrt.blur, kFsBlur) && load(gCrt.avg, kFsAvg) &&
              load(gCrt.tube, kFsTube);
    if (!gCrt.ok) platform::log("crt: shader compile failed, filter off");
    return gCrt.ok;
}

void ensure(Tgt& t, int w, int h) {
    if (t.fbo != 0 && t.w == w && t.h == h) return;
    if (t.fbo != 0) { rlUnloadFramebuffer(t.fbo); rlUnloadTexture(t.tex); }
    t.tex = rlLoadTexture(nullptr, w, h, RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 1);
    rlTextureParameters(t.tex, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_LINEAR);
    rlTextureParameters(t.tex, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_LINEAR);
    rlTextureParameters(t.tex, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
    rlTextureParameters(t.tex, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
    t.fbo = rlLoadFramebuffer();
    rlFramebufferAttach(t.fbo, t.tex, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    if (!rlFramebufferComplete(t.fbo)) platform::log("crt: incomplete framebuffer");
    t.w = w;
    t.h = h;
}

void target(unsigned fbo, int w, int h) {
    rlDrawRenderBatchActive();
    if (fbo != 0) rlEnableFramebuffer(fbo);
    else rlDisableFramebuffer();
    rlViewport(0, 0, w, h);
    rlMatrixMode(RL_PROJECTION);
    rlLoadIdentity();
    rlOrtho(0.0, double(w), double(h), 0.0, 0.0, 1.0);
    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();
}
void quad(unsigned tex, int w, int h) {
    rlSetTexture(tex);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, 255);
    rlTexCoord2f(0.0f, 0.0f); rlVertex2f(0.0f, 0.0f);
    rlTexCoord2f(0.0f, 1.0f); rlVertex2f(0.0f, float(h));
    rlTexCoord2f(1.0f, 1.0f); rlVertex2f(float(w), float(h));
    rlTexCoord2f(1.0f, 0.0f); rlVertex2f(float(w), 0.0f);
    rlEnd();
    rlSetTexture(0);
}
int loc(const Shader& s, const char* n) { return GetShaderLocation(s, n); }
void u1(const Shader& s, const char* n, float x) { SetShaderValue(s, loc(s, n), &x, SHADER_UNIFORM_FLOAT); }
void u2(const Shader& s, const char* n, float x, float y) { const float v[2] = {x, y}; SetShaderValue(s, loc(s, n), v, SHADER_UNIFORM_VEC2); }
void u3(const Shader& s, const char* n, float x, float y, float z) { const float v[3] = {x, y, z}; SetShaderValue(s, loc(s, n), v, SHADER_UNIFORM_VEC3); }
void ui(const Shader& s, const char* n, int x) { SetShaderValue(s, loc(s, n), &x, SHADER_UNIFORM_INT); }
void utex(const Shader& s, const char* n, unsigned tex) {
    Texture2D t{};
    t.id = tex;
    SetShaderValueTexture(s, loc(s, n), t);
}
// one pass: shader s reads `tex` as texture0 and writes the whole target
template <class F> void pass(const Shader& s, unsigned fbo, int w, int h, unsigned tex, F uniforms) {
    target(fbo, w, h);
    BeginShaderMode(s);
    uniforms();
    quad(tex, w, h);
    EndShaderMode();
}

// The tube parameters of the two sets
struct Tube {
    float beamDark, beamBright, beamX, conv, focus, maskAmt, tvl, glow, vignette, breathe;
    int maskType;
};
constexpr Tube kTv{0.30f, 0.78f, 0.58f, 0.45f, 0.35f, 0.70f, 480.0f, 0.10f, 0.14f, 0.012f, 1};       // consumer TV
constexpr Tube kMonitor{0.26f, 0.66f, 0.42f, 0.0f, 0.10f, 0.75f, 800.0f, 0.05f, 0.06f, 0.004f, 0};   // studio monitor

void render(int w, int h, float fieldNo, unsigned outFbo, bool linearOut) {
    const present::PortSettings& ps = present::portSettings();
    const Tube& tb = ps.crt == 2 ? kMonitor : kTv;
    const int signalType = std::clamp(ps.crtSignal, 0, 2);
    const int sh = 448;
    const int sw = std::max(64, int(std::lround(754.0 * (double(w) / double(h)) / (4.0 / 3.0))));
    ensure(gCrt.raster, sw, sh);
    ensure(gCrt.signal, sw, sh);
    ensure(gCrt.decoded, sw, sh);
    const int gw = std::max(1, sw / 4), gh = sh / 4;
    ensure(gCrt.g1, gw, gh);
    ensure(gCrt.g2, gw, gh);
    ensure(gCrt.g3, gw, gh);
    ensure(gCrt.avgT[0], 1, 1);
    ensure(gCrt.avgT[1], 1, 1);
    rlDisableColorBlend();
    rlDisableDepthTest();
    const float parity = std::fmod(fieldNo, 2.0f);
    // 1. raster
    pass(gCrt.down, gCrt.raster.fbo, sw, sh, gCrt.scene.texture.id, [&] {
        u2(gCrt.down, "dstSize", float(sw), float(sh));
        u2(gCrt.down, "srcSize", float(w), float(h));
    });
    // 2. signal
    unsigned decIn = gCrt.raster.tex;
    if (signalType != 0) {
        pass(gCrt.enc, gCrt.signal.fbo, sw, sh, gCrt.raster.tex, [&] {
            u2(gCrt.enc, "size", float(sw), float(sh));
            u1(gCrt.enc, "field", fieldNo);
            ui(gCrt.enc, "signalType", signalType);
            u1(gCrt.enc, "noiseAmt", signalType == 2 ? 0.018f : 0.006f);
        });
        decIn = gCrt.signal.tex;
    }
    pass(gCrt.dec, gCrt.decoded.fbo, sw, sh, decIn, [&] {
        u2(gCrt.dec, "size", float(sw), float(sh));
        u1(gCrt.dec, "field", fieldNo);
        ui(gCrt.dec, "signalType", signalType);
        u1(gCrt.dec, "sharp", signalType == 2 ? 0.55f : (signalType == 1 ? 0.30f : 0.0f));
        u1(gCrt.dec, "chromaSigma", signalType == 2 ? 2.6f : 1.9f);
        u1(gCrt.dec, "sat", 1.0f);
    });
    // glow + average brightness
    pass(gCrt.glowDown, gCrt.g1.fbo, gw, gh, gCrt.decoded.tex, [&] { u2(gCrt.glowDown, "srcSize", float(sw), float(sh)); });
    pass(gCrt.blur, gCrt.g2.fbo, gw, gh, gCrt.g1.tex, [&] { u2(gCrt.blur, "dir", 1.0f, 0.0f); u2(gCrt.blur, "size", float(gw), float(gh)); });
    pass(gCrt.blur, gCrt.g3.fbo, gw, gh, gCrt.g2.tex, [&] { u2(gCrt.blur, "dir", 0.0f, 1.0f); u2(gCrt.blur, "size", float(gw), float(gh)); });
    const int prevAvg = gCrt.avgCur;
    gCrt.avgCur ^= 1;
    pass(gCrt.avg, gCrt.avgT[gCrt.avgCur].fbo, 1, 1, gCrt.g3.tex, [&] {
        u2(gCrt.avg, "srcSize", float(gw), float(gh));
        u1(gCrt.avg, "ease", 0.25f);
        utex(gCrt.avg, "prevTex", gCrt.avgT[prevAvg].tex);
    });
    // 3. tube
    pass(gCrt.tube, outFbo, w, h, gCrt.decoded.tex, [&] {
        const Shader& s = gCrt.tube;
        utex(s, "glowTex", gCrt.g3.tex);
        utex(s, "avgTex", gCrt.avgT[gCrt.avgCur].tex);
        u2(s, "srcSize", float(sw), float(sh));
        u2(s, "outSize", float(w), float(h));
        u1(s, "curve", ps.crtCurve ? 1.0f : 0.0f);
        u1(s, "field", parity);
        // both fields at once: lighting only one field per 1/60 s makes each line flash at 30 Hz, far harsher on a
        // sample-and-hold display than on a tube; a faint alternation stays as the interlace shimmer
        u1(s, "otherField", 0.47f);
        u2(s, "beam", tb.beamDark, tb.beamBright);
        u1(s, "beamX", tb.beamX);
        u1(s, "conv", tb.conv);
        u1(s, "focus", tb.focus);
        u1(s, "maskAmt", tb.maskAmt);
        ui(s, "maskType", tb.maskType);
        u1(s, "tvl", tb.tvl);
        u1(s, "glow", tb.glow);
        u1(s, "vignette", tb.vignette);
        u1(s, "breathe", tb.breathe);
        ui(s, "linearOut", linearOut ? 1 : 0);
    });
}

}  // namespace

bool crtActive() { return present::portSettings().crt != 0 && (!gCrt.tried || gCrt.ok); }

bool crtBegin(int w, int h) {
    gCrt.prev = rlGetActiveFramebuffer();
    gCrt.w = w;
    gCrt.h = h;
    gCrt.drew = false;
    if (!init()) return true;
    rlDrawRenderBatchActive();
    if (gCrt.scene.id == 0 || gCrt.scene.texture.width != w || gCrt.scene.texture.height != h) {
        if (gCrt.scene.id != 0) UnloadRenderTexture(gCrt.scene);
        gCrt.scene = LoadRenderTexture(w, h);   // colour + depth (the 3-D pass needs the depth buffer)
        SetTextureFilter(gCrt.scene.texture, TEXTURE_FILTER_BILINEAR);
    }
    target(gCrt.scene.id, w, h);
    gCrt.drew = true;
    return true;
}

void crtEnd() {
    const int w = gCrt.w, h = gCrt.h;
    if (!gCrt.ok) return;
    // both fields at once, the current one a little brighter; the field follows the wall clock (59.94 Hz)
    const double t = GetTime();
    const float fieldNo = float(std::fmod(std::floor(t * 59.94), 4096.0));
    if (gCrt.drew) render(w, h, fieldNo, gCrt.prev, false);
    rlEnableColorBlend();
    target(gCrt.prev, w, h);
}

}  // namespace baroque::game::post
