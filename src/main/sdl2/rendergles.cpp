/***************************************************************************
    Open GL_ES Video Rendering.

    Copyright Manuel Alfayate.
    See license.txt for more details.
***************************************************************************/

#include <iostream>
#include <cstring>
#include <assert.h>
#include <algorithm>
#include <cmath>
#include <vector>

#include "rendergles.hpp"
#include "frontend/config.hpp"
#include "sdl2/touchcontrols.hpp"

// Touch controls overlay: textured quad in clip space, alpha blended.
static const char* overlay_vertex_shader =
   "attribute vec2 Position;\n"
   "attribute vec2 TexCoord;\n"
   "varying vec2 tex_coord;\n"
   "void main() {\n"
   "   gl_Position = vec4(Position, 0.0, 1.0);\n"
   "   tex_coord = TexCoord;\n"
   "}";

static const char* overlay_fragment_shader =
   "#ifdef GL_ES\n"
   "precision mediump float;\n"
   "#endif\n"
   "uniform sampler2D Texture;\n"
   "varying vec2 tex_coord;\n"
   "void main() {\n"
   "   gl_FragColor = texture2D(Texture, tex_coord);\n"
   "}";

// Uncomment only for debugging purposes.
void gles_show_error();
#define	SHOW_ERROR //gles_show_error();

const unsigned kVertexCount = 4;
const unsigned kIndexCount = 6;

static const char *vertex_shader =
   "attribute vec2 TexCoord;\n"
   "attribute vec2 VertexCoord;\n"
   "attribute vec4 Color;\n"
   "uniform mat4 MVPMatrix;\n"
   "varying vec2 tex_coord;\n"
   "void main() {\n"
   "   gl_Position = MVPMatrix * vec4(VertexCoord, 0.0, 1.0);\n"
   "   tex_coord = TexCoord;\n"
   "}";

static const char *fragment_shader =
   "#ifdef GL_ES\n"
   "precision mediump float;\n"
   "#endif\n"
   "uniform sampler2D Texture;\n"
   "varying vec2 tex_coord;\n"
   "void main() {\n"
   "   gl_FragColor = vec4(texture2D(Texture, tex_coord).rgb, 1.0);\n"
   "}";

const char* vertex_shader_scanlines =
	"uniform mat4 MVPMatrix;"
	"uniform mediump vec2 OutputSize;"
	"uniform mediump vec2 TextureSize;"
	"uniform mediump vec2 InputSize;"

	"attribute vec4 VertexCoord;"
	"attribute vec4 TexCoord;"
	"varying vec4 TEX0;"
	"varying vec4 TEX2;"
	"varying     vec2 _omega;"

	"struct sine_coord {"
	"    vec2 _omega;"
	"};"

	"vec4 _oPosition1;"
	"vec4 _r0006;"
	 
	"void main()"
	"{"
	"    vec2 _oTex;"
	"    sine_coord _coords;"
	"    _r0006 = VertexCoord.x*MVPMatrix[0];"
	"    _r0006 = _r0006 + VertexCoord.y*MVPMatrix[1];"
	"    _r0006 = _r0006 + VertexCoord.z*MVPMatrix[2];"
	"    _r0006 = _r0006 + VertexCoord.w*MVPMatrix[3];"
	"    _oPosition1 = _r0006;"
	"    _oTex = TexCoord.xy;"
	"    _coords._omega = vec2((3.14150000E+00*OutputSize.x*TextureSize.x)/InputSize.x, 6.28299999E+00*TextureSize.y);"
	"    gl_Position = _r0006;"
	"    TEX0.xy = TexCoord.xy;"
	"    TEX2.xy = _coords._omega;"
	"}";

const char* fragment_shader_scanlines =
	"precision mediump float;"

	"uniform mediump vec2 OutputSize;"
	"uniform mediump vec2 TextureSize;"
	"uniform mediump vec2 InputSize;"
	"uniform sampler2D Texture;"

	"varying vec2 _omega;"
	"varying vec4 TEX2;"
	"varying vec4 TEX0;"

	"struct sine_coord {"
	"    vec2 _omega;"
	"};"
	"vec4 _ret_0;"
	"float _TMP2;"
	"vec2 _TMP1;"
	"float _TMP4;"
	"float _TMP3;"
	"vec4 _TMP0;"
	"vec2 _x0009;"
	"vec2 _a0015;"

	"void main()"
	"{"
	"    vec3 _scanline;"
	"    _TMP0 = texture2D(Texture, TEX0.xy);"
	"    _x0009 = TEX0.xy*TEX2.xy;"
	"    _TMP3 = sin(_x0009.x);"
	"    _TMP4 = sin(_x0009.y);"
	"    _TMP1 = vec2(_TMP3, _TMP4);"
	"    _a0015 = vec2( 5.00000007E-02, 1.50000006E-01)*_TMP1;"
	"    _TMP2 = dot(_a0015, vec2( 1.00000000E+00, 1.00000000E+00));"
	"    _scanline = _TMP0.xyz*(9.49999988E-01 + _TMP2);"
	"    _ret_0 = vec4(_scanline.x, _scanline.y, _scanline.z, 1.00000000E+00);"
	"    gl_FragColor = _ret_0;"
	"    return;"
	"}"
;

// ------------------------------------------------------------------------------------------------
// Smoothing (config.video.filtering): 0 = off (nearest), 1 = bilinear, 2 = sharp bilinear, 3 = xBR.
// ------------------------------------------------------------------------------------------------

// Texture coordinates times the texture size need more than mediump's 10 bits at these sizes.
#define FRAG_PRECISION \
   "#ifdef GL_FRAGMENT_PRECISION_HIGH\n" \
   "precision highp float;\n" \
   "#else\n" \
   "precision mediump float;\n" \
   "#endif\n"

// Sharp bilinear: each source pixel becomes a solid block (Prescale times its size, a whole
// number), and only the one-output-pixel seam between blocks is blended. Crisp like nearest
// neighbour, but without its uneven pixel widths at non-integer scales. One texture read.
static const char* fragment_shader_sharp =
   FRAG_PRECISION
   "uniform sampler2D Texture;\n"
   "uniform vec2 TextureSize;\n"
   "uniform vec2 Prescale;\n"
   "varying vec2 tex_coord;\n"
   "void main() {\n"
   "   vec2 texel = tex_coord * TextureSize;\n"
   "   vec2 centre_dist = fract(texel) - 0.5;\n"
   "   vec2 region = 0.5 - 0.5 / Prescale;\n"
   "   vec2 f = (centre_dist - clamp(centre_dist, -region, region)) * Prescale + 0.5;\n"
   "   gl_FragColor = vec4(texture2D(Texture, (floor(texel) + f) / TextureSize).rgb, 1.0);\n"
   "}";

// xBR level 2 (Hyllian's "scale by rules" pixel-art scaler), written for GLSL ES 1.00.
// Finds diagonal and shallow/steep edges in the 5x5 neighbourhood of each source pixel and
// cuts its corners along them, so sloped edges come out smooth instead of stair-stepped,
// while flat areas and dithering stay sharp.
//
// Many TV-stick GPUs (Mali-400/450, for example) have no high-precision float in fragment
// shaders, so texture positions worked out there are only good to about a quarter of a source
// pixel - enough to read the wrong neighbours. So this is done in two passes that don't need it:
//
//   1. "Rules", at the source resolution (one fragment per source pixel, where a quarter-pixel
//      error still lands in the right pixel): decide which corners of each pixel to cut, and
//      how, and store that as four small numbers in an RGBA texture.
//   2. "Blend", into an off-screen texture a whole number of times larger: cut the corners.
//      Every texture position here comes straight from the vertex shader (sampled at full
//      precision even on those GPUs), including the position inside the source pixel, which is
//      looked up in a small repeating ramp texture instead of being calculated.
//
// The sharp bilinear shader then fits the result to the screen.
//
// Neighbourhood:      A1 B1 C1
//                  A0  A  B  C C4
//                  D0  D  E  F F4
//                  G0  G  H  I I4
//                     G5 H5 I5
//
// Each vec4 component handles one corner of E: x bottom-right, y top-right, z top-left,
// w bottom-left.

static const char* vertex_shader_xbr_rules =
   "attribute vec2 VertexCoord;\n"
   "attribute vec2 TexCoord;\n"
   "uniform mat4 MVPMatrix;\n"
   "uniform vec2 TextureSize;\n"
   "varying vec4 t1, t2, t3, t4, t5, t6, t7;\n"
   "void main() {\n"
   "   gl_Position = MVPMatrix * vec4(VertexCoord, 0.0, 1.0);\n"
   "   vec2 tc = TexCoord;\n"
   "   float dx = 1.0 / TextureSize.x;\n"
   "   float dy = 1.0 / TextureSize.y;\n"
   "   t1 = tc.xxxy + vec4(-dx, 0.0, dx, -2.0 * dy);\n"   // A1 B1 C1
   "   t2 = tc.xxxy + vec4(-dx, 0.0, dx, -dy);\n"         // A  B  C
   "   t3 = tc.xxxy + vec4(-dx, 0.0, dx, 0.0);\n"         // D  E  F
   "   t4 = tc.xxxy + vec4(-dx, 0.0, dx, dy);\n"          // G  H  I
   "   t5 = tc.xxxy + vec4(-dx, 0.0, dx, 2.0 * dy);\n"    // G5 H5 I5
   "   t6 = tc.xyyy + vec4(-2.0 * dx, -dy, 0.0, dy);\n"   // A0 D0 G0
   "   t7 = tc.xyyy + vec4( 2.0 * dx, -dy, 0.0, dy);\n"   // C4 F4 I4
   "}";

// Output per corner: edge (1) + shallow edge (2) + steep edge (4) + blend towards F rather
// than H (8), divided by 255 so it survives the 8-bit texture exactly.
static const char* fragment_shader_xbr_rules =
   "precision mediump float;\n"
   "uniform sampler2D Texture;\n"
   "varying vec4 t1, t2, t3, t4, t5, t6, t7;\n"
   "const vec3 Y = vec3(0.2126, 0.7152, 0.0722) * 48.0;\n"
   "const float EQ_THRESHOLD = 15.0;\n"
   "const float LV2_COEFFICIENT = 2.0;\n"
   "float lum(vec2 p) { return dot(Y, texture2D(Texture, p).rgb); }\n"
   "vec4 df(vec4 a, vec4 b) { return abs(a - b); }\n"
   "vec4 eq(vec4 a, vec4 b) { return step(df(a, b), vec4(EQ_THRESHOLD - 0.001)); }\n"
   "vec4 ne(vec4 a, vec4 b) { return vec4(notEqual(a, b)); }\n"
   "vec4 wd(vec4 a, vec4 b, vec4 c, vec4 d, vec4 e, vec4 f, vec4 g, vec4 h) {\n"
   "   return df(a, b) + df(a, c) + df(d, e) + df(d, f) + 4.0 * df(g, h);\n"
   "}\n"
   "void main() {\n"
   "   float A1 = lum(t1.xw), B1 = lum(t1.yw), C1 = lum(t1.zw);\n"
   "   float A  = lum(t2.xw), B  = lum(t2.yw), C  = lum(t2.zw);\n"
   "   float D  = lum(t3.xw), E  = lum(t3.yw), F  = lum(t3.zw);\n"
   "   float G  = lum(t4.xw), H  = lum(t4.yw), I  = lum(t4.zw);\n"
   "   float G5 = lum(t5.xw), H5 = lum(t5.yw), I5 = lum(t5.zw);\n"
   "   float A0 = lum(t6.xy), D0 = lum(t6.xz), G0 = lum(t6.xw);\n"
   "   float C4 = lum(t7.xy), F4 = lum(t7.xz), I4 = lum(t7.xw);\n"
   "   vec4 b = vec4(B, D, H, F);\n"
   "   vec4 c = vec4(C, A, G, I);\n"
   "   vec4 e = vec4(E);\n"
   "   vec4 d = b.yzwx, f = b.wxyz, h = b.zwxy;\n"
   "   vec4 g = c.zwxy, i = c.wxyz;\n"
   "   vec4 i4 = vec4(I4, C1, A0, G5);\n"
   "   vec4 i5 = vec4(I5, C4, A1, G0);\n"
   "   vec4 h5 = vec4(H5, F4, B1, D0);\n"
   "   vec4 f4 = h5.yzwx;\n"
   "   vec4 lv0 = ne(e, f) * ne(e, h);\n"
   "   vec4 lv1 = lv0 * max(max((1.0 - eq(f, b)) * (1.0 - eq(f, c)), (1.0 - eq(h, d)) * (1.0 - eq(h, g))),\n"
   "                        max(eq(e, i) * max((1.0 - eq(f, f4)) * (1.0 - eq(f, i4)), (1.0 - eq(h, h5)) * (1.0 - eq(h, i5))),\n"
   "                            max(eq(e, g), eq(e, c))));\n"
   "   vec4 lv2_left = ne(e, g) * ne(d, g);\n"
   "   vec4 lv2_up   = ne(e, c) * ne(b, c);\n"
   "   vec4 edr      = vec4(lessThan(wd(e, c, g, i, h5, f4, h, f), wd(h, d, i5, f, i4, b, e, i))) * lv1;\n"
   "   vec4 edr_left = vec4(lessThanEqual(LV2_COEFFICIENT * df(f, g), df(h, c))) * lv2_left * edr;\n"
   "   vec4 edr_up   = vec4(lessThanEqual(LV2_COEFFICIENT * df(h, c), df(f, g))) * lv2_up * edr;\n"
   "   vec4 px = vec4(lessThanEqual(df(e, f), df(e, h)));\n"
   "   gl_FragColor = (edr + 2.0 * edr_left + 4.0 * edr_up + 8.0 * px) / 255.0;\n"
   "}";

static const char* vertex_shader_xbr_blend =
   "attribute vec2 VertexCoord;\n"
   "attribute vec2 TexCoord;\n"
   "uniform mat4 MVPMatrix;\n"
   "uniform vec2 TextureSize;\n"
   "varying vec2 tE, tB, tD, tF, tH, tRamp;\n"
   "void main() {\n"
   "   gl_Position = MVPMatrix * vec4(VertexCoord, 0.0, 1.0);\n"
   "   vec2 tc = TexCoord;\n"
   "   vec2 d = 1.0 / TextureSize;\n"
   "   tE = tc;\n"
   "   tB = tc - vec2(0.0, d.y);\n"
   "   tD = tc - vec2(d.x, 0.0);\n"
   "   tF = tc + vec2(d.x, 0.0);\n"
   "   tH = tc + vec2(0.0, d.y);\n"
   "   tRamp = tc * TextureSize;\n"           // one ramp repeat per source pixel
   "}";

static const char* fragment_shader_xbr_blend =
   "precision mediump float;\n"
   "uniform sampler2D Texture;\n"             // game image
   "uniform sampler2D Rules;\n"               // pass 1 output
   "uniform sampler2D Ramp;\n"                // r, g = position inside the pixel, 0 to 1
   "uniform float Delta;\n"                   // width of the blended edge, in source pixels
   "varying vec2 tE, tB, tD, tF, tH, tRamp;\n"
   "const vec4 Ao = vec4( 1.0, -1.0, -1.0,  1.0);\n"
   "const vec4 Bo = vec4( 1.0,  1.0, -1.0, -1.0);\n"
   "const vec4 Co = vec4( 1.5,  0.5, -0.5,  0.5);\n"
   "const vec4 Bx = vec4( 0.5,  2.0, -0.5, -2.0);\n"
   "const vec4 Cx = vec4( 1.0,  1.0, -0.5,  0.0);\n"
   "const vec4 By = vec4( 2.0,  0.5, -2.0, -0.5);\n"
   "const vec4 Cy = vec4( 2.0,  0.0, -1.0,  0.5);\n"
   "float cdf(vec3 a, vec3 b) { vec3 d = abs(a - b); return d.r + d.g + d.b; }\n"
   "void main() {\n"
   "   vec3 E = texture2D(Texture, tE).rgb;\n"
   "   vec3 B = texture2D(Texture, tB).rgb;\n"
   "   vec3 D = texture2D(Texture, tD).rgb;\n"
   "   vec3 F = texture2D(Texture, tF).rgb;\n"
   "   vec3 H = texture2D(Texture, tH).rgb;\n"
   "   vec2 fp = texture2D(Ramp, tRamp).rg;\n"
   // Unpack the four flags per corner (whole numbers 0-15).
   "   vec4 r = floor(texture2D(Rules, tE) * 255.0 + 0.5);\n"
   "   vec4 px = step(8.0, r);       r -= 8.0 * px;\n"
   "   vec4 edr_up = step(4.0, r);   r -= 4.0 * edr_up;\n"
   "   vec4 edr_left = step(2.0, r); r -= 2.0 * edr_left;\n"
   "   vec4 edr = r;\n"
   "   vec4 fx      = Ao * fp.y + Bo * fp.x;\n"
   "   vec4 fx_left = Ao * fp.y + Bx * fp.x;\n"
   "   vec4 fx_up   = Ao * fp.y + By * fp.x;\n"
   "   vec4 deltaL = Delta * vec4(0.5, 1.0, 0.5, 1.0);\n"
   "   vec4 fx45 = edr      * clamp(0.5 + (fx      - Co) / Delta,       0.0, 1.0);\n"
   "   vec4 fx30 = edr_left * clamp(0.5 + (fx_left - Cx) / deltaL,      0.0, 1.0);\n"
   "   vec4 fx60 = edr_up   * clamp(0.5 + (fx_up   - Cy) / deltaL.yxwz, 0.0, 1.0);\n"
   "   vec4 m = max(max(fx30, fx60), fx45);\n"
   "   vec3 res1 = mix(E, mix(H, F, px.x), m.x);\n"
   "   vec3 res2 = mix(E, mix(F, B, px.y), m.y);\n"
   "   vec3 res3 = mix(E, mix(B, D, px.z), m.z);\n"
   "   vec3 res4 = mix(E, mix(D, H, px.w), m.w);\n"
   "   vec3 r12 = mix(res1, res2, step(cdf(E, res1), cdf(E, res2)));\n"
   "   vec3 r34 = mix(res3, res4, step(cdf(E, res3), cdf(E, res4)));\n"
   "   gl_FragColor = vec4(mix(r12, r34, step(cdf(E, r12), cdf(E, r34))), 1.0);\n"
   "}";

// Soft: the game image enlarged 2x with plain square pixels, then a mild Gaussian blur over
// that enlarged grid, so the pixels keep flat centres but their edges blend into their
// neighbours. The result is then fitted to the screen with bilinear filtering.
//
// The blur is 5 taps (the outer two unused by SOFT 1-3), done as two passes (across, then
// down), each drawing into an off-screen texture. Every texture position is an unmodified
// varying, which keeps it exact even on GPUs without high-precision fragment shaders.
static const char* vertex_shader_soft =
   "attribute vec2 VertexCoord;\n"
   "attribute vec2 TexCoord;\n"
   "uniform mat4 MVPMatrix;\n"
   "uniform vec2 Step;\n"                     // one enlarged pixel, across or down
   "varying vec2 t0, t1, t2, t3, t4;\n"
   "void main() {\n"
   "   gl_Position = MVPMatrix * vec4(VertexCoord, 0.0, 1.0);\n"
   "   t0 = TexCoord - 2.0 * Step;\n"
   "   t1 = TexCoord - Step;\n"
   "   t2 = TexCoord;\n"
   "   t3 = TexCoord + Step;\n"
   "   t4 = TexCoord + 2.0 * Step;\n"
   "}";

static const char* fragment_shader_soft =
   "precision mediump float;\n"
   "uniform sampler2D Texture;\n"
   "uniform vec2 Weight;\n"                   // of the near and far neighbours, relative to the centre
   "varying vec2 t0, t1, t2, t3, t4;\n"
   "void main() {\n"
   "   vec3 c = texture2D(Texture, t2).rgb\n"
   "          + Weight.x * (texture2D(Texture, t1).rgb + texture2D(Texture, t3).rgb);\n"
   "   if (Weight.y > 0.0)\n"
   "      c += Weight.y * (texture2D(Texture, t0).rgb + texture2D(Texture, t4).rgb);\n"
   "   gl_FragColor = vec4(c / (1.0 + 2.0 * (Weight.x + Weight.y)), 1.0);\n"
   "}";

// Palette lookup. The game draws colour indices (13 bits: 4096 palette entries, then their
// shadow versions). Converting them to colours on the CPU and uploading 4 bytes per pixel was
// a large part of each frame's cost on slow devices. Instead the indices are uploaded as they
// are, 2 bytes per pixel (low byte as luminance, high byte as alpha), and this pass looks each
// one up in the palette texture: the low byte picks the column, the high byte the row.
// It draws at the game's resolution into 'texture', so every pass after it is unchanged.
static const char* vertex_shader_palette =
   "attribute vec2 VertexCoord;\n"
   "attribute vec2 TexCoord;\n"
   "uniform mat4 MVPMatrix;\n"
   "varying vec2 t;\n"
   "void main() {\n"
   "   gl_Position = MVPMatrix * vec4(VertexCoord, 0.0, 1.0);\n"
   "   t = TexCoord;\n"
   "}";

static const char* fragment_shader_palette =
   "precision mediump float;\n"
   "uniform sampler2D Indices;\n"
   "uniform sampler2D Palette;\n"
   "varying vec2 t;\n"
   "void main() {\n"
   "   vec2 i = texture2D(Indices, t).ra;\n"   // (low byte, high byte), each 0..1
   "   gl_FragColor = texture2D(Palette, i * vec2(255.0 / 256.0, 255.0 / 32.0)\n"
   "                                     + vec2(0.5 / 256.0, 0.5 / 32.0));\n"
   "}";

const GLfloat vertices[] =
{
	-0.5f, -0.5f, 0.0f,
	+0.5f, -0.5f, 0.0f,
	+0.5f, +0.5f, 0.0f,
	-0.5f, +0.5f, 0.0f,
};

//Values defined in gles2_create()
GLfloat uvs[8];

const GLushort indices[] =
{
	0, 1, 2,
	0, 2, 3,
};

Render::Render()
{
    overlay_program = 0;
    overlay_texture = 0;
    overlay_a_position = overlay_a_texcoord = -1;
    overlay_tex_w = overlay_tex_h = 0;
    smoothing = SMOOTH_OFF;
    frag_highp = true;
    xbr_program = fbo = fbo_texture = 0;
    rules_program = rules_fbo = rules_texture = ramp_texture = 0;
    soft_program = soft_fbo = soft_texture = 0;
    soft_a_position = soft_a_texcoord = soft_u_step = -1;
    xbr_a_position = xbr_a_texcoord = rules_a_position = rules_a_texcoord = -1;
    fbo_width = fbo_height = 0;
    screen_fbo = 0;
    index_texture = palette_texture = pal_program = pal_fbo = 0;
    pal_a_position = pal_a_texcoord = -1;
}

Render::~Render()
{
}

void Render::disable()
{
    if (overlay_program) glDeleteProgram(overlay_program);
    if (overlay_texture) glDeleteTextures(1, &overlay_texture);
    overlay_program = overlay_texture = 0;

    free_xbr();
    free_soft();
    free_gpu_palette();
    glDeleteProgram(shader.program);
    glDeleteBuffers(3, buffers); SHOW_ERROR
    glDeleteTextures(1, &texture); SHOW_ERROR

    // Deinit SDL2 EGL context
    SDL_DestroyWindow(window);
    SDL_GL_DeleteContext(glcontext);   
}

bool Render::init(int src_width, int src_height,
                    int scale,
                    int video_mode,
                    int scanlines)
{
	this->src_width = src_width;
	this->src_height = src_height;
	this->video_mode = video_mode;
	this->scanlines = scanlines;

	// Setup SDL Screen size
	if (!RenderBase::sdl_screen_size())
		return false;

#ifdef __EMSCRIPTEN__
	// Browser: draw into a fixed-size canvas, which the web page scales to fit its window (and
	// to full screen). A fullscreen window can't be opened without a click, and the page size
	// changes all the time. 1920x1080 is sharp at the usual sizes; the smoothing modes still
	// work at this resolution.
	scn_width  = 1920;
	scn_height = 1080;
	int flags = SDL_WINDOW_OPENGL;
#else
	int flags = SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN_DESKTOP;
#endif

    const int bpp = 32;

    // We init the SDL2 EGL context here
    SDL_ShowCursor(SDL_DISABLE);

	SDL_SetHint(SDL_HINT_OPENGL_ES_DRIVER, "1");
	SDL_SetHint(SDL_HINT_VIDEO_WIN_D3DCOMPILER, "none");
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);

#ifdef __EMSCRIPTEN__
	window = SDL_CreateWindow("Cannonball", 0, 0, scn_width, scn_height, flags);
#else
	window = SDL_CreateWindow("Cannonball", 0, 0, 0, 0, flags);
#endif

    glcontext = SDL_GL_CreateContext(window);

    // Frees (Deletes) existing surface
    if (surface)
        SDL_FreeSurface(surface);

    surface = SDL_CreateRGBSurface(0, 0, 0, 32, 0, 0, 0, 0);
    
    if (!surface) {
	    std::cerr << "Can't create rendering memory surface: " << SDL_GetError() << std::endl;
	    return false;
    }


	// GL_ES only supports full screen mode
	// Calculate how much to scale screen from its original resolution
	
	// Full Screen Mode
	if (video_mode == video_settings_t::MODE_FULL)
	{
		// Calculate how much to scale screen from its original resolution
		uint32_t w = (scn_width << 16) / src_width;
		uint32_t h = (scn_height << 16) / src_height;
		dst_width = (src_width * std::min(w, h)) >> 16;
		dst_height = (src_height * std::min(w, h)) >> 16;
	}
	// Stretch screen. Lose original proportions
	else
	{
		dst_width = scn_width;
		dst_height = scn_height;
	}

	// If we're not stretching the screen, centre the image
	if (video_mode != video_settings_t::MODE_STRETCH)
	{
		screen_xoff = scn_width - dst_width;
		if (screen_xoff)
			screen_xoff = (screen_xoff / 2);

		screen_yoff = scn_height - dst_height;
		if (screen_yoff)
			screen_yoff = (screen_yoff / 2);
	}
	// Otherwise set to the top-left corner
	else
	{
		screen_xoff = 0;
		screen_yoff = 0;
	}
   
    // Smoothing mode. xBR draws into an off-screen texture at a whole-number scale first.
    smoothing = std::max(0, std::min(config.video.filtering, (int) SMOOTH_SOFT4));

    // Some GPUs (Mali-400/450, in many TV sticks) have no high-precision float in fragment
    // shaders, which the sharp bilinear shader's position maths needs at large sizes.
    GLint range[2] = { 0, 0 }, precision = 0;
    glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER, GL_HIGH_FLOAT, range, &precision);
    frag_highp = precision > 0;

    if (smoothing == SMOOTH_XBR && !init_xbr())
        smoothing = SMOOTH_SHARP;
    if (smoothing >= SMOOTH_SOFT && !init_soft())
        smoothing = SMOOTH_BILINEAR;

    // The src and scn dimensions are only needed for the scanlines shaders
    gles2_init_shaders(src_width, src_height, scn_width, scn_height, scanlines);

    if (screen_pixels)
        delete[] screen_pixels;
    screen_pixels = new uint32_t[src_width * src_height];

    // SDL Pixel Format Information
    Rshift = surface->format->Rshift;
    Gshift = surface->format->Gshift;
    Bshift = surface->format->Bshift;

    // --------------------------------------------------------------------------------------------
    // Initalize Open GL
    // --------------------------------------------------------------------------------------------

    glDisable(GL_DITHER);		// Disable Dithering
    glDisable(GL_DEPTH_TEST);	// Disable Depth Buffer

    glClearColor(0, 0, 0, 0);	// Black background

    glViewport(screen_xoff, screen_yoff, dst_width, dst_height);

    // ---------- Screen texture setup  ------------------
    // xBR and soft need the exact source pixels; bilinear and sharp bilinear blend them.
    const GLint param = (smoothing == SMOOTH_BILINEAR || smoothing == SMOOTH_SHARP) ? GL_LINEAR : GL_NEAREST;

    // Normally the GPU fills 'texture' from the colour indices (see the palette shaders). If it
    // can't, the CPU converts each frame to colours and uploads them into it instead.
    if (!init_gpu_palette(param))
    {
        SDL_Log("Palette lookup on the CPU");
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, param);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, param);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_BGRA_EXT,
            src_width, src_height, 0,
            GL_BGRA_EXT, GL_UNSIGNED_BYTE,
            NULL); SHOW_ERROR
    }
  
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); // clear screen and depth buffer
    
    glActiveTexture(GL_TEXTURE0); SHOW_ERROR
    
    // Leave screen texture binded so it's like that when we arrive to draw_frame so we save this call.
    glBindTexture(GL_TEXTURE_2D, texture); SHOW_ERROR

    // ---------- GL geometry setup  ------------------

    GLfloat uvs[8];   
    GLfloat proj[4][4];

    // Setup texture coordinates
    float min_u=0;
    float max_u=1.0f;
    float min_v=0;
    float max_v=1.0f;

    uvs[0] = min_u;
    uvs[1] = min_v;
    uvs[2] = max_u;
    uvs[3] = min_v;
    uvs[4] = max_u;
    uvs[5] = max_v;
    uvs[6] = min_u;
    uvs[7] = max_v;
    //

    // Init buffer data
    glGenBuffers(3, buffers); SHOW_ERROR
    glBindBuffer(GL_ARRAY_BUFFER, buffers[0]); SHOW_ERROR
    glBufferData(GL_ARRAY_BUFFER, kVertexCount * sizeof(GLfloat) * 3, vertices, GL_STATIC_DRAW); SHOW_ERROR
    glBindBuffer(GL_ARRAY_BUFFER, buffers[1]); SHOW_ERROR
    glBufferData(GL_ARRAY_BUFFER, kVertexCount * sizeof(GLfloat) * 2, uvs, GL_STATIC_DRAW); SHOW_ERROR
    glBindBuffer(GL_ARRAY_BUFFER, 0); SHOW_ERROR
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers[2]); SHOW_ERROR
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, kIndexCount * sizeof(GL_UNSIGNED_SHORT), indices, GL_STATIC_DRAW); SHOW_ERROR
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); SHOW_ERROR
    //

    // Activate the vertex position and texture coordinate attributes for the vertices
    glBindBuffer(GL_ARRAY_BUFFER, buffers[0]); SHOW_ERROR
    glVertexAttribPointer(shader.a_position, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(GLfloat), NULL); SHOW_ERROR
    glEnableVertexAttribArray(shader.a_position); SHOW_ERROR

    glBindBuffer(GL_ARRAY_BUFFER, buffers[1]); SHOW_ERROR
    glVertexAttribPointer(shader.a_texcoord, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(GLfloat), NULL); SHOW_ERROR
    glEnableVertexAttribArray(shader.a_texcoord); SHOW_ERROR

    // Set the projection matrix
    SetOrtho(proj, -0.5f, +0.5f, +0.5f, -0.5f, -1.0f, 1.0f, 1, 1);
    
    // Upload the projection matrix to the shader (selected first: setting up the other passes
    // leaves their own program in use)
    glUseProgram(shader.program);
    glUniformMatrix4fv(shader.u_vp_matrix, 1, GL_FALSE, &proj[0][0]); SHOW_ERROR

    if (xbr_program)
    {
        // Same quad, but not flipped: the image's top row lands in the off-screen textures'
        // first row, which is where the next pass reads it from.
        SetOrtho(proj, -0.5f, +0.5f, -0.5f, +0.5f, -1.0f, 1.0f, 1, 1);
        glUseProgram(rules_program);
        glUniformMatrix4fv(glGetUniformLocation(rules_program, "MVPMatrix"), 1, GL_FALSE, &proj[0][0]); SHOW_ERROR
        glUseProgram(xbr_program);
        glUniformMatrix4fv(glGetUniformLocation(xbr_program, "MVPMatrix"), 1, GL_FALSE, &proj[0][0]); SHOW_ERROR
        glUseProgram(shader.program);
    }
    if (pal_program)
    {
        SetOrtho(proj, -0.5f, +0.5f, -0.5f, +0.5f, -1.0f, 1.0f, 1, 1); // not flipped, as for xBR
        glUseProgram(pal_program);
        glUniformMatrix4fv(glGetUniformLocation(pal_program, "MVPMatrix"), 1, GL_FALSE, &proj[0][0]); SHOW_ERROR
        glUseProgram(shader.program);
    }
    if (soft_program)
    {
        SetOrtho(proj, -0.5f, +0.5f, -0.5f, +0.5f, -1.0f, 1.0f, 1, 1); // not flipped, as for xBR
        glUseProgram(soft_program);
        glUniformMatrix4fv(glGetUniformLocation(soft_program, "MVPMatrix"), 1, GL_FALSE, &proj[0][0]); SHOW_ERROR
        glUseProgram(shader.program);
    }
   
    // We leave the element array buffer binded so it's binded when we arrive to gles2_draw() on each frame.
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers[2]); SHOW_ERROR

    // ---------- Touch controls overlay ------------------
    touch_controls.set_screen_size(scn_width, scn_height);
    overlay_program = CreateProgram(overlay_vertex_shader, overlay_fragment_shader);
    overlay_texture = 0;
    overlay_tex_w = overlay_tex_h = 0;
    if (overlay_program)
    {
        overlay_a_position = glGetAttribLocation(overlay_program, "Position");
        overlay_a_texcoord = glGetAttribLocation(overlay_program, "TexCoord");
        glUseProgram(overlay_program);
        glUniform1i(glGetUniformLocation(overlay_program, "Texture"), 0);
        glUseProgram(shader.program); SHOW_ERROR
    }

    return true;
}

// Restore the GL state draw_frame() relies on (set up once in init).
void Render::bind_game_state()
{
    glViewport(screen_xoff, screen_yoff, dst_width, dst_height);
    glUseProgram(shader.program);
    glBindTexture(GL_TEXTURE_2D, texture);
    bind_quad(shader.a_position, shader.a_texcoord);
}

// Point a program's position and texture coordinate attributes at the screen quad.
void Render::bind_quad(GLint a_position, GLint a_texcoord)
{
    glBindBuffer(GL_ARRAY_BUFFER, buffers[0]);
    glVertexAttribPointer(a_position, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(GLfloat), NULL);
    glEnableVertexAttribArray(a_position);
    glBindBuffer(GL_ARRAY_BUFFER, buffers[1]);
    glVertexAttribPointer(a_texcoord, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(GLfloat), NULL);
    glEnableVertexAttribArray(a_texcoord);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers[2]); SHOW_ERROR
}

// Make a texture for one of the xBR passes to draw into, with a framebuffer around it.
// Returns false if the GPU can't draw into it.
static bool make_target(int w, int h, GLint filter, GLuint* tex, GLuint* fb)
{
    glGenTextures(1, tex);
    glBindTexture(GL_TEXTURE_2D, *tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

    GLint previous = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
    glGenFramebuffers(1, fb);
    glBindFramebuffer(GL_FRAMEBUFFER, *fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, previous);

    if (status != GL_FRAMEBUFFER_COMPLETE)
        SDL_Log("xBR off-screen buffer %dx%d unavailable (0x%x)", w, h, status);
    return status == GL_FRAMEBUFFER_COMPLETE;
}

// Set up xBR (see the shaders above): both passes' shaders, the textures they draw into, and
// the ramp texture. Returns false (and leaves nothing behind) if the GPU can't do it, in which
// case the caller falls back to sharp bilinear.
bool Render::init_xbr()
{
    // Worth knowing when a GPU misbehaves (adb logcat).
    SDL_Log("GPU: %s / %s; fragment highp: %s", (const char*) glGetString(GL_VENDOR),
            (const char*) glGetString(GL_RENDERER), frag_highp ? "yes" : "no");

    // As large a whole-number scale as fits the screen, but at least 2 (or there is nothing to
    // smooth) and at most 3, which keeps the cost reasonable on slower GPUs such as TV sticks.
    const int fit = std::min(dst_width / src_width, dst_height / src_height);
    const int k = std::max(2, std::min(fit, 3));
    fbo_width  = src_width  * k;
    fbo_height = src_height * k;

    GLint max_size = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_size);
    if (fbo_width > max_size || fbo_height > max_size)
        return false;

    rules_program = CreateProgram(vertex_shader_xbr_rules, fragment_shader_xbr_rules);
    xbr_program   = CreateProgram(vertex_shader_xbr_blend, fragment_shader_xbr_blend);
    if (!rules_program || !xbr_program)
    {
        SDL_Log("xBR shaders unavailable, using sharp bilinear");
        free_xbr();
        return false;
    }

    const float tex_size[2] = { (float) src_width, (float) src_height };

    rules_a_position = glGetAttribLocation(rules_program, "VertexCoord");
    rules_a_texcoord = glGetAttribLocation(rules_program, "TexCoord");
    glUseProgram(rules_program);
    glUniform1i(glGetUniformLocation(rules_program, "Texture"), 0);
    glUniform2fv(glGetUniformLocation(rules_program, "TextureSize"), 1, tex_size);

    xbr_a_position = glGetAttribLocation(xbr_program, "VertexCoord");
    xbr_a_texcoord = glGetAttribLocation(xbr_program, "TexCoord");
    glUseProgram(xbr_program);
    glUniform1i(glGetUniformLocation(xbr_program, "Texture"), 0);
    glUniform1i(glGetUniformLocation(xbr_program, "Rules"), 1);
    glUniform1i(glGetUniformLocation(xbr_program, "Ramp"), 2);
    glUniform2fv(glGetUniformLocation(xbr_program, "TextureSize"), 1, tex_size);
    glUniform1f(glGetUniformLocation(xbr_program, "Delta"), 1.0f / k);

    // The window's own framebuffer isn't always 0 (iOS, for one), so remember it.
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &screen_fbo);

    if (!make_target(src_width, src_height, GL_NEAREST, &rules_texture, &rules_fbo) ||
        !make_target(fbo_width, fbo_height, GL_LINEAR, &fbo_texture, &fbo))
    {
        free_xbr();
        return false;
    }

    // Ramp: a RAMP x RAMP tile whose red and green rise from 0 to 1 across it, repeated once
    // per source pixel, so the sampler works out the position inside each pixel.
    // (RAMP is a power of two: GLES 2 only repeats power-of-two textures.)
    const int RAMP = 64;
    std::vector<uint8_t> ramp(RAMP * RAMP * 4);
    for (int y = 0; y < RAMP; y++)
    {
        for (int x = 0; x < RAMP; x++)
        {
            uint8_t* p = &ramp[(y * RAMP + x) * 4];
            p[0] = (uint8_t) ((x + 0.5f) * 255.0f / RAMP + 0.5f);
            p[1] = (uint8_t) ((y + 0.5f) * 255.0f / RAMP + 0.5f);
            p[2] = 0;
            p[3] = 255;
        }
    }
    glGenTextures(1, &ramp_texture);
    glBindTexture(GL_TEXTURE_2D, ramp_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, RAMP, RAMP, 0, GL_RGBA, GL_UNSIGNED_BYTE, &ramp[0]);

    // The blend pass reads the rules on unit 1 and the ramp on unit 2. Nothing else uses those
    // units, so they stay bound.
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, rules_texture);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, ramp_texture);
    glActiveTexture(GL_TEXTURE0);

    SDL_Log("xBR smoothing at %dx (%dx%d)", k, fbo_width, fbo_height);
    return true;
}

// Set up soft (see its shaders above). Returns false (and leaves nothing behind) if the GPU
// can't do it, in which case the caller falls back to bilinear.
bool Render::init_soft()
{
    const int k = 2;
    fbo_width  = src_width  * k;
    fbo_height = src_height * k;

    soft_program = CreateProgram(vertex_shader_soft, fragment_shader_soft);
    if (!soft_program)
    {
        SDL_Log("Soft shader unavailable, using bilinear");
        return false;
    }
    soft_a_position = glGetAttribLocation(soft_program, "VertexCoord");
    soft_a_texcoord = glGetAttribLocation(soft_program, "TexCoord");
    soft_u_step     = glGetUniformLocation(soft_program, "Step");
    glUseProgram(soft_program);
    glUniform1i(glGetUniformLocation(soft_program, "Texture"), 0);
    // Strength: the weights of the near and far neighbours (one and two enlarged pixels away).
    // SOFT 1-3 blend each edge over half a game pixel, 17%, 25% and 33% of the way towards the
    // neighbouring colour. SOFT 4 is a Gaussian of 1.2 enlarged pixels (0.6 game pixels), so
    // edges blend over a whole game pixel and the colour reaches 1 pixel into the neighbour.
    static const float WEIGHTS[][2] = { { 0.25f, 0.0f }, { 0.5f, 0.0f }, { 1.0f, 0.0f }, { 0.71f, 0.25f } };
    const float* weight = WEIGHTS[std::max(0, std::min(smoothing - (int) SMOOTH_SOFT, 3))];
    glUniform2f(glGetUniformLocation(soft_program, "Weight"), weight[0], weight[1]);

    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &screen_fbo);

    // The across pass reads the game image, which is the right size for NEAREST to give
    // square enlarged pixels; the down pass reads soft_texture the same way.
    if (!make_target(fbo_width, src_height, GL_NEAREST, &soft_texture, &soft_fbo) ||
        !make_target(fbo_width, fbo_height, GL_LINEAR, &fbo_texture, &fbo))
    {
        free_soft();
        return false;
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    SDL_Log("Soft %d smoothing (%dx%d)", smoothing - (int) SMOOTH_SOFT + 1, fbo_width, fbo_height);
    return true;
}

void Render::free_soft()
{
    if (soft_fbo)      glDeleteFramebuffers(1, &soft_fbo);
    if (soft_texture)  glDeleteTextures(1, &soft_texture);
    if (soft_program)  glDeleteProgram(soft_program);
    soft_fbo = soft_texture = soft_program = 0;
    // fbo / fbo_texture are shared with xBR; whichever mode is active owns them.
    if (!xbr_program)
    {
        if (fbo)         glDeleteFramebuffers(1, &fbo);
        if (fbo_texture) glDeleteTextures(1, &fbo_texture);
        fbo = fbo_texture = 0;
    }
}

// Set up the palette lookup (see its shaders above): the index and palette textures, and
// 'texture' as the target it draws into, filtered with 'filter' for the passes that read it.
// Returns false (and leaves nothing behind) if the GPU can't do it.
bool Render::init_gpu_palette(GLint filter)
{
    pal_program = CreateProgram(vertex_shader_palette, fragment_shader_palette);
    if (!pal_program)
        return false;

    pal_a_position = glGetAttribLocation(pal_program, "VertexCoord");
    pal_a_texcoord = glGetAttribLocation(pal_program, "TexCoord");
    glUseProgram(pal_program);
    glUniform1i(glGetUniformLocation(pal_program, "Indices"), 0);
    glUniform1i(glGetUniformLocation(pal_program, "Palette"), 3);   // xBR uses units 1 and 2

    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &screen_fbo);
    texture = 0;
    if (!make_target(src_width, src_height, filter, &texture, &pal_fbo))
    {
        if (texture) glDeleteTextures(1, &texture);
        texture = 0;
        free_gpu_palette();
        return false;
    }

    // Rows of 2-byte pixels needn't start on a 4-byte boundary.
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);

    glGenTextures(1, &index_texture);
    glBindTexture(GL_TEXTURE_2D, index_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE_ALPHA, src_width, src_height, 0,
                 GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, NULL); SHOW_ERROR

    // The palette stays bound to unit 3; nothing else uses it.
    glActiveTexture(GL_TEXTURE3);
    glGenTextures(1, &palette_texture);
    glBindTexture(GL_TEXTURE_2D, palette_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 32, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL); SHOW_ERROR
    glActiveTexture(GL_TEXTURE0);

    palette_dirty_rows = 0xFFFFFFFF;   // send all of it on the first frame
    SDL_Log("Palette lookup on the GPU");
    return true;
}

// Send the palette rows that changed since the last frame to the palette texture.
void Render::upload_palette()
{
    if (!palette_dirty_rows)
        return;

    glActiveTexture(GL_TEXTURE3);
    int row = 0;
    while (row < 32)
    {
        if (!(palette_dirty_rows & (1u << row))) { row++; continue; }

        // A run of changed rows: convert them to RGBA bytes and send them together.
        const int first = row;
        while (row < 32 && (palette_dirty_rows & (1u << row)))
            row++;

        for (int i = first * 256; i < row * 256; i++)
        {
            const uint32_t c = rgb[i];
            uint8_t* p = &palette_rgba[i * 4];
            p[0] = (uint8_t) (c >> Rshift);
            p[1] = (uint8_t) (c >> Gshift);
            p[2] = (uint8_t) (c >> Bshift);
            p[3] = 255;
        }
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, first, 256, row - first, GL_RGBA, GL_UNSIGNED_BYTE,
                        &palette_rgba[first * 256 * 4]); SHOW_ERROR
    }
    glActiveTexture(GL_TEXTURE0);
    palette_dirty_rows = 0;
}

void Render::free_gpu_palette()
{
    if (pal_fbo)         glDeleteFramebuffers(1, &pal_fbo);
    if (index_texture)   glDeleteTextures(1, &index_texture);
    if (palette_texture) glDeleteTextures(1, &palette_texture);
    if (pal_program)     glDeleteProgram(pal_program);
    pal_fbo = index_texture = palette_texture = pal_program = 0;
    // 'texture' (which the lookup draws into) is deleted with the rest of the renderer.
}

void Render::free_xbr()
{
    if (fbo)           glDeleteFramebuffers(1, &fbo);
    if (fbo_texture)   glDeleteTextures(1, &fbo_texture);
    if (rules_fbo)     glDeleteFramebuffers(1, &rules_fbo);
    if (rules_texture) glDeleteTextures(1, &rules_texture);
    if (ramp_texture)  glDeleteTextures(1, &ramp_texture);
    if (rules_program) glDeleteProgram(rules_program);
    if (xbr_program)   glDeleteProgram(xbr_program);
    fbo = fbo_texture = rules_fbo = rules_texture = ramp_texture = 0;
    rules_program = xbr_program = 0;
}

// Draw the on-screen touch controls over the whole screen, then restore the game state.
void Render::draw_touch_overlay()
{
    if (!overlay_program)
        return;

    const uint8_t* rgba;
    int w, h;
    const bool changed = touch_controls.get_overlay(&rgba, &w, &h);

    if (!overlay_texture)
    {
        glGenTextures(1, &overlay_texture);
        glBindTexture(GL_TEXTURE_2D, overlay_texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }
    else
    {
        glBindTexture(GL_TEXTURE_2D, overlay_texture);
    }

    if (w != overlay_tex_w || h != overlay_tex_h)
    {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba); SHOW_ERROR
        overlay_tex_w = w;
        overlay_tex_h = h;
    }
    else if (changed)
    {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba); SHOW_ERROR
    }

    // Full screen quad (clip space). Overlay row 0 is the top of the screen.
    static const GLfloat pos[8] = { -1.0f,  1.0f,   1.0f,  1.0f,  -1.0f, -1.0f,   1.0f, -1.0f };
    static const GLfloat uv[8]  = {  0.0f,  0.0f,   1.0f,  0.0f,   0.0f,  1.0f,   1.0f,  1.0f };

    glViewport(0, 0, scn_width, scn_height);
    glUseProgram(overlay_program);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(overlay_a_position, 2, GL_FLOAT, GL_FALSE, 0, pos);
    glEnableVertexAttribArray(overlay_a_position);
    glVertexAttribPointer(overlay_a_texcoord, 2, GL_FLOAT, GL_FALSE, 0, uv);
    glEnableVertexAttribArray(overlay_a_texcoord);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); SHOW_ERROR
    glDisable(GL_BLEND);

    bind_game_state();
}

void gles_show_error()
{
	GLenum error = GL_NO_ERROR;
	error = glGetError();
	if (GL_NO_ERROR != error) {
		SDL_Log("GL Error %x encountered!\n", error);
	}
}

void Render::gles2_init_shaders (unsigned texture_width, unsigned texture_height,
	unsigned output_width, unsigned output_height, int scanlines) {
	
	memset(&shader, 0, sizeof(__ShaderInfo));

	// Load custom shaders
   	float input_size[2], output_size[2], texture_size[2];
	
	// After xBR, the image is already 2-3x; without high precision, a plain bilinear fit to
	// the screen is the safer choice there.
	// Soft always uses it: plain bilinear would smear its flat pixel centres, and the image is
	// already soft-edged, so the sharp shader's imprecision without highp can't be seen.
	const bool sharp = !scanlines && (smoothing == SMOOTH_SHARP || smoothing >= SMOOTH_SOFT ||
	                                  (smoothing == SMOOTH_XBR && frag_highp));

	if (scanlines)
		shader.program = CreateProgram(vertex_shader_scanlines, fragment_shader_scanlines);
	else if (sharp)
	{
		shader.program = CreateProgram(vertex_shader, fragment_shader_sharp);
		if (!shader.program) // fall back to plain bilinear rather than giving up
			shader.program = CreateProgram(vertex_shader, fragment_shader);
	}
	else
		shader.program = CreateProgram(vertex_shader, fragment_shader);

	if (sharp && shader.program)
	{
		// The final pass reads the xBR texture if there is one, otherwise the game image.
		const float tw = (float) (fbo ? fbo_width  : texture_width);
		const float th = (float) (fbo ? fbo_height : texture_height);
		const float tex_size[2] = { tw, th };
		const float prescale[2] = { std::max(1.0f, std::floor(dst_width / tw)),
		                            std::max(1.0f, std::floor(dst_height / th)) };
		glUseProgram(shader.program);
		glUniform2fv(glGetUniformLocation(shader.program, "TextureSize"), 1, tex_size);
		glUniform2fv(glGetUniformLocation(shader.program, "Prescale"), 1, prescale);
	}

	if(shader.program)
	{
		shader.u_vp_matrix   = glGetUniformLocation(shader.program, "MVPMatrix");
  	 	shader.a_texcoord    = glGetAttribLocation(shader.program, "TexCoord");
		shader.a_position    = glGetAttribLocation(shader.program, "VertexCoord");
		
		if (scanlines) {
			shader.input_size    = glGetUniformLocation(shader.program, "InputSize");
			shader.output_size   = glGetUniformLocation(shader.program, "OutputSize");
			shader.texture_size  = glGetUniformLocation(shader.program, "TextureSize");
			input_size [0]  = (float) texture_width;
			input_size [1]  = (float) texture_height;
			output_size[0]  = (float) output_width;
			output_size[1]  = (float) output_height;
			texture_size[0] = (float) texture_width;
			texture_size[1] = (float) texture_height;
		}
	}
	else	
		exit(0);

	glUseProgram(shader.program); SHOW_ERROR

	if (scanlines) 
	{
		glUniform2fv(shader.input_size, 1, input_size);
		glUniform2fv(shader.output_size, 1, output_size);
		glUniform2fv(shader.texture_size, 1, texture_size);
	}
}

GLuint Render::CreateShader(GLenum type, const char *shader_src)
{
	GLuint shader = glCreateShader(type);
	if(!shader)
		return 0;

	// Load and compile the shader source
	glShaderSource(shader, 1, &shader_src, NULL);
	glCompileShader(shader);

	// Check the compile status
	GLint compiled = 0;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
	if(!compiled)
	{
		GLint info_len = 0;
		glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &info_len);
		if(info_len > 1)
		{
			char* info_log = (char *)malloc(sizeof(char) * info_len);
			glGetShaderInfoLog(shader, info_len, NULL, info_log);
			SDL_Log("Error compiling shader:\n%s\n", info_log);
			free(info_log);
		}
		glDeleteShader(shader);
		return 0;
	}
	return shader;
}

// Function to load both vertex and fragment shaders, and create the program
GLuint Render::CreateProgram(const char *vertex_shader_src, const char *fragment_shader_src)
{
	GLuint vertex_shader = CreateShader(GL_VERTEX_SHADER, vertex_shader_src);
	if(!vertex_shader)
		return 0;
	GLuint fragment_shader = CreateShader(GL_FRAGMENT_SHADER, fragment_shader_src);
	if(!fragment_shader)
	{
		glDeleteShader(vertex_shader);
		return 0;
	}

	GLuint program_object = glCreateProgram();
	if(!program_object)
		return 0;
	glAttachShader(program_object, vertex_shader);
	glAttachShader(program_object, fragment_shader);

	// Link the program
	glLinkProgram(program_object);

	// Check the link status
	GLint linked = 0;
	glGetProgramiv(program_object, GL_LINK_STATUS, &linked);
	if(!linked)
	{
		GLint info_len = 0;
		glGetProgramiv(program_object, GL_INFO_LOG_LENGTH, &info_len);
		if(info_len > 1)
		{
			char* info_log = (char *)malloc(info_len);
			glGetProgramInfoLog(program_object, info_len, NULL, info_log);
			printf("Error linking program:\n%s\n", info_log);
			free(info_log);
		}
		glDeleteProgram(program_object);
		return 0;
	}
	// Delete these here because they are attached to the program object.
	glDeleteShader(vertex_shader);
	glDeleteShader(fragment_shader);
	return program_object;
}

// Builds an orthographic projection matrix and stores it in the matrix on the first parameter.
void Render::SetOrtho(float m[4][4], float left, float right, float bottom, float top, float near, float far, float scale_x, float scale_y)
{
	memset(m, 0, 4*4*sizeof(float));
	m[0][0] = 2.0f/(right - left)*scale_x;
	m[1][1] = 2.0f/(top - bottom)*scale_y;
	m[2][2] = -2.0f/(far - near);
	m[3][0] = -(right + left)/(right - left);
	m[3][1] = -(top + bottom)/(top - bottom);
	m[3][2] = -(far + near)/(far - near);
	m[3][3] = 1;
}

bool Render::start_frame()
{
    return true;
}

bool Render::finalize_frame()
{
    return true;
}

void Render::draw_frame(uint16_t* pixels)
{
    if (pal_program)
    {
        // Upload the colour indices as they are, then look up their colours into 'texture'.
        upload_palette();
        glBindTexture(GL_TEXTURE_2D, index_texture);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, src_width, src_height,
                        GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, pixels); SHOW_ERROR

        glBindFramebuffer(GL_FRAMEBUFFER, pal_fbo);
        glViewport(0, 0, src_width, src_height);
        glClear(GL_COLOR_BUFFER_BIT); // tiled GPUs then skip reloading the old contents
        glUseProgram(pal_program);
        bind_quad(pal_a_position, pal_a_texcoord);
        glDrawElements(GL_TRIANGLES, kIndexCount, GL_UNSIGNED_SHORT, 0); SHOW_ERROR

        // Back to the state the passes below start from.
        glBindFramebuffer(GL_FRAMEBUFFER, screen_fbo);
        glViewport(screen_xoff, screen_yoff, dst_width, dst_height);
        glUseProgram(shader.program);
        bind_quad(shader.a_position, shader.a_texcoord);
        glBindTexture(GL_TEXTURE_2D, texture);
    }
    else
    {
        uint32_t* spix = screen_pixels;

        // Lookup real RGB value from rgb array for backbuffer
        for (int i = 0; i < (src_width * src_height); i++)
            *(spix++) = rgb[*(pixels++)];

        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,	       // target, LOD, xoff, yoff
                src_width, src_height,                     // texture width, texture height
                GL_BGRA_EXT,                               // format of pixel data
                GL_UNSIGNED_BYTE,               	       // data type of pixel data
                screen_pixels);                            // pointer in image memory
    }

#ifdef __ANDROID__
    // Android does not preserve the back buffer between frames, so clear the whole screen
    // (including any borders around the game image) every frame.
    glViewport(0, 0, scn_width, scn_height);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport(screen_xoff, screen_yoff, dst_width, dst_height);
#endif

    if (xbr_program)
    {
        // Pass 1: decide the corners, at the game's resolution.
        glBindFramebuffer(GL_FRAMEBUFFER, rules_fbo);
        glViewport(0, 0, src_width, src_height);
        glClear(GL_COLOR_BUFFER_BIT); // tiled GPUs then skip reloading the old contents
        glUseProgram(rules_program);
        bind_quad(rules_a_position, rules_a_texcoord);
        glDrawElements(GL_TRIANGLES, kIndexCount, GL_UNSIGNED_SHORT, 0); SHOW_ERROR

        // Pass 2: draw them, scaled up, into the off-screen texture.
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, fbo_width, fbo_height);
        glClear(GL_COLOR_BUFFER_BIT); // tiled GPUs then skip reloading the old contents
        glUseProgram(xbr_program);
        bind_quad(xbr_a_position, xbr_a_texcoord);
        glDrawElements(GL_TRIANGLES, kIndexCount, GL_UNSIGNED_SHORT, 0); SHOW_ERROR

        // Pass 3: fit that to the screen.
        glBindFramebuffer(GL_FRAMEBUFFER, screen_fbo);
        glViewport(screen_xoff, screen_yoff, dst_width, dst_height);
        glUseProgram(shader.program);
        bind_quad(shader.a_position, shader.a_texcoord);
        glBindTexture(GL_TEXTURE_2D, fbo_texture);
        glDrawElements(GL_TRIANGLES, kIndexCount, GL_UNSIGNED_SHORT, 0); SHOW_ERROR
        glBindTexture(GL_TEXTURE_2D, texture); // the next frame's upload goes to the game image
    }
    else if (soft_program)
    {
        glUseProgram(soft_program);
        bind_quad(soft_a_position, soft_a_texcoord);

        // Pass 1: blur across, from the game image into a 2x-wide texture.
        glBindFramebuffer(GL_FRAMEBUFFER, soft_fbo);
        glViewport(0, 0, fbo_width, src_height);
        glClear(GL_COLOR_BUFFER_BIT); // tiled GPUs then skip reloading the old contents
        glUniform2f(soft_u_step, 1.0f / fbo_width, 0.0f);
        glDrawElements(GL_TRIANGLES, kIndexCount, GL_UNSIGNED_SHORT, 0); SHOW_ERROR

        // Pass 2: blur down, from that into the 2x texture.
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, fbo_width, fbo_height);
        glClear(GL_COLOR_BUFFER_BIT); // tiled GPUs then skip reloading the old contents
        glUniform2f(soft_u_step, 0.0f, 1.0f / fbo_height);
        glBindTexture(GL_TEXTURE_2D, soft_texture);
        glDrawElements(GL_TRIANGLES, kIndexCount, GL_UNSIGNED_SHORT, 0); SHOW_ERROR

        // Pass 3: fit that to the screen.
        glBindFramebuffer(GL_FRAMEBUFFER, screen_fbo);
        glViewport(screen_xoff, screen_yoff, dst_width, dst_height);
        glUseProgram(shader.program);
        bind_quad(shader.a_position, shader.a_texcoord);
        glBindTexture(GL_TEXTURE_2D, fbo_texture);
        glDrawElements(GL_TRIANGLES, kIndexCount, GL_UNSIGNED_SHORT, 0); SHOW_ERROR
        glBindTexture(GL_TEXTURE_2D, texture); // the next frame's upload goes to the game image
    }
    else
    {
        glDrawElements(GL_TRIANGLES, kIndexCount, GL_UNSIGNED_SHORT, 0); SHOW_ERROR
    }

    if (touch_controls.visible())
        draw_touch_overlay();

    // We pageflip the SDL2 EGL context here
    SDL_GL_SwapWindow(window);
}

bool Render::supports_vsync()
{
    return SDL_GL_SetSwapInterval(1) == 0;
}

