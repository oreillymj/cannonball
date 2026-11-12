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
// while flat areas and dithering stay sharp. Drawn into an off-screen texture at a whole-number
// scale, which the sharp bilinear shader then fits to the screen.
//
// Neighbourhood:      A1 B1 C1
//                  A0  A  B  C C4
//                  D0  D  E  F F4
//                  G0  G  H  I I4
//                     G5 H5 I5
static const char* vertex_shader_xbr =
   "attribute vec2 VertexCoord;\n"
   "attribute vec2 TexCoord;\n"
   "uniform mat4 MVPMatrix;\n"
   "uniform vec2 TextureSize;\n"
   "varying vec2 pix;\n"
   "varying vec4 t1, t2, t3, t4, t5, t6, t7;\n"
   "void main() {\n"
   "   gl_Position = MVPMatrix * vec4(VertexCoord, 0.0, 1.0);\n"
   "   vec2 tc = TexCoord;\n"
   "   pix = tc * TextureSize;\n"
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

static const char* fragment_shader_xbr =
   FRAG_PRECISION
   "uniform sampler2D Texture;\n"
   "uniform float Delta;\n"   // width of the blended edge, in source pixels (1 / scale)
   "varying vec2 pix;\n"
   "varying vec4 t1, t2, t3, t4, t5, t6, t7;\n"
   "const vec3 Y = vec3(0.2126, 0.7152, 0.0722) * 48.0;\n"
   "const float EQ_THRESHOLD = 15.0;\n"
   "const float LV2_COEFFICIENT = 2.0;\n"
   "const vec4 Ao = vec4( 1.0, -1.0, -1.0,  1.0);\n"
   "const vec4 Bo = vec4( 1.0,  1.0, -1.0, -1.0);\n"
   "const vec4 Co = vec4( 1.5,  0.5, -0.5,  0.5);\n"
   "const vec4 Bx = vec4( 0.5,  2.0, -0.5, -2.0);\n"
   "const vec4 Cx = vec4( 1.0,  1.0, -0.5,  0.0);\n"
   "const vec4 By = vec4( 2.0,  0.5, -2.0, -0.5);\n"
   "const vec4 Cy = vec4( 2.0,  0.0, -1.0,  0.5);\n"
   "vec4 luma(vec3 a, vec3 b, vec3 c, vec3 d) { return vec4(dot(Y, a), dot(Y, b), dot(Y, c), dot(Y, d)); }\n"
   "vec4 df(vec4 a, vec4 b) { return abs(a - b); }\n"
   "vec4 eq(vec4 a, vec4 b) { return step(df(a, b), vec4(EQ_THRESHOLD - 0.001)); }\n"
   "vec4 ne(vec4 a, vec4 b) { return vec4(notEqual(a, b)); }\n"
   "float cdf(vec3 a, vec3 b) { vec3 d = abs(a - b); return d.r + d.g + d.b; }\n"
   "vec4 wd(vec4 a, vec4 b, vec4 c, vec4 d, vec4 e, vec4 f, vec4 g, vec4 h) {\n"
   "   return df(a, b) + df(a, c) + df(d, e) + df(d, f) + 4.0 * df(g, h);\n"
   "}\n"
   "void main() {\n"
   "   vec2 fp = fract(pix);\n"
   "   vec3 A1 = texture2D(Texture, t1.xw).rgb, B1 = texture2D(Texture, t1.yw).rgb, C1 = texture2D(Texture, t1.zw).rgb;\n"
   "   vec3 A  = texture2D(Texture, t2.xw).rgb, B  = texture2D(Texture, t2.yw).rgb, C  = texture2D(Texture, t2.zw).rgb;\n"
   "   vec3 D  = texture2D(Texture, t3.xw).rgb, E  = texture2D(Texture, t3.yw).rgb, F  = texture2D(Texture, t3.zw).rgb;\n"
   "   vec3 G  = texture2D(Texture, t4.xw).rgb, H  = texture2D(Texture, t4.yw).rgb, I  = texture2D(Texture, t4.zw).rgb;\n"
   "   vec3 G5 = texture2D(Texture, t5.xw).rgb, H5 = texture2D(Texture, t5.yw).rgb, I5 = texture2D(Texture, t5.zw).rgb;\n"
   "   vec3 A0 = texture2D(Texture, t6.xy).rgb, D0 = texture2D(Texture, t6.xz).rgb, G0 = texture2D(Texture, t6.xw).rgb;\n"
   "   vec3 C4 = texture2D(Texture, t7.xy).rgb, F4 = texture2D(Texture, t7.xz).rgb, I4 = texture2D(Texture, t7.xw).rgb;\n"
   // Each vec4 component handles one corner of E: x bottom-right, y top-right, z top-left, w bottom-left.
   "   vec4 b = luma(B, D, H, F);\n"
   "   vec4 c = luma(C, A, G, I);\n"
   "   vec4 e = vec4(dot(Y, E));\n"
   "   vec4 d = b.yzwx, f = b.wxyz, h = b.zwxy;\n"
   "   vec4 g = c.zwxy, i = c.wxyz;\n"
   "   vec4 i4 = luma(I4, C1, A0, G5);\n"
   "   vec4 i5 = luma(I5, C4, A1, G0);\n"
   "   vec4 h5 = luma(H5, F4, B1, D0);\n"
   "   vec4 f4 = h5.yzwx;\n"
   "   vec4 fx      = Ao * fp.y + Bo * fp.x;\n"
   "   vec4 fx_left = Ao * fp.y + Bx * fp.x;\n"
   "   vec4 fx_up   = Ao * fp.y + By * fp.x;\n"
   "   vec4 lv0 = ne(e, f) * ne(e, h);\n"
   "   vec4 lv1 = lv0 * max(max((1.0 - eq(f, b)) * (1.0 - eq(f, c)), (1.0 - eq(h, d)) * (1.0 - eq(h, g))),\n"
   "                        max(eq(e, i) * max((1.0 - eq(f, f4)) * (1.0 - eq(f, i4)), (1.0 - eq(h, h5)) * (1.0 - eq(h, i5))),\n"
   "                            max(eq(e, g), eq(e, c))));\n"
   "   vec4 lv2_left = ne(e, g) * ne(d, g);\n"
   "   vec4 lv2_up   = ne(e, c) * ne(b, c);\n"
   "   vec4 edr      = vec4(lessThan(wd(e, c, g, i, h5, f4, h, f), wd(h, d, i5, f, i4, b, e, i))) * lv1;\n"
   "   vec4 edr_left = vec4(lessThanEqual(LV2_COEFFICIENT * df(f, g), df(h, c))) * lv2_left * edr;\n"
   "   vec4 edr_up   = vec4(lessThanEqual(LV2_COEFFICIENT * df(h, c), df(f, g))) * lv2_up * edr;\n"
   "   vec4 deltaL = Delta * vec4(0.5, 1.0, 0.5, 1.0);\n"
   "   vec4 fx45 = edr      * clamp(0.5 + (fx      - Co) / Delta,       0.0, 1.0);\n"
   "   vec4 fx30 = edr_left * clamp(0.5 + (fx_left - Cx) / deltaL,      0.0, 1.0);\n"
   "   vec4 fx60 = edr_up   * clamp(0.5 + (fx_up   - Cy) / deltaL.yxwz, 0.0, 1.0);\n"
   "   vec4 px = vec4(lessThanEqual(df(e, f), df(e, h)));\n"
   "   vec4 m = max(max(fx30, fx60), fx45);\n"
   "   vec3 res1 = mix(E, mix(H, F, px.x), m.x);\n"
   "   vec3 res2 = mix(E, mix(F, B, px.y), m.y);\n"
   "   vec3 res3 = mix(E, mix(B, D, px.z), m.z);\n"
   "   vec3 res4 = mix(E, mix(D, H, px.w), m.w);\n"
   "   vec3 r12 = mix(res1, res2, step(cdf(E, res1), cdf(E, res2)));\n"
   "   vec3 r34 = mix(res3, res4, step(cdf(E, res3), cdf(E, res4)));\n"
   "   gl_FragColor = vec4(mix(r12, r34, step(cdf(E, r12), cdf(E, r34))), 1.0);\n"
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
    xbr_program = fbo = fbo_texture = 0;
    xbr_a_position = xbr_a_texcoord = -1;
    fbo_width = fbo_height = 0;
    screen_fbo = 0;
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

	int flags = SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN_DESKTOP;

    const int bpp = 32;

    // We init the SDL2 EGL context here
    SDL_ShowCursor(SDL_DISABLE);

	SDL_SetHint(SDL_HINT_OPENGL_ES_DRIVER, "1");
	SDL_SetHint(SDL_HINT_VIDEO_WIN_D3DCOMPILER, "none");
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);

	window = SDL_CreateWindow("Cannonball", 0, 0, 0, 0, flags);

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
    smoothing = std::max(0, std::min(config.video.filtering, (int) SMOOTH_XBR));
    if (smoothing == SMOOTH_XBR && !init_xbr())
        smoothing = SMOOTH_SHARP;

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

    // Initalize Texture ID
    glGenTextures(1, &texture);

    // ---------- Screen texture setup  ------------------
    // xBR needs the exact source pixels; bilinear and sharp bilinear blend them.
    const GLint param = (smoothing == SMOOTH_BILINEAR || smoothing == SMOOTH_SHARP) ? GL_LINEAR : GL_NEAREST;
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, param);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, param);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_BGRA_EXT,
		src_width, src_height, 0,
		GL_BGRA_EXT, GL_UNSIGNED_BYTE,
		NULL); SHOW_ERROR
  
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
    
    // Upload the projection matrix to the shader
    glUniformMatrix4fv(shader.u_vp_matrix, 1, GL_FALSE, &proj[0][0]); SHOW_ERROR

    if (xbr_program)
    {
        // Same quad, but not flipped: the image's top row lands in the off-screen texture's
        // first row, which is where the final pass reads it from.
        SetOrtho(proj, -0.5f, +0.5f, -0.5f, +0.5f, -1.0f, 1.0f, 1, 1);
        glUseProgram(xbr_program);
        glUniformMatrix4fv(glGetUniformLocation(xbr_program, "MVPMatrix"), 1, GL_FALSE, &proj[0][0]); SHOW_ERROR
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

// Set up the xBR pass: its shader, and an off-screen texture a whole number of times the game
// image's size for it to draw into. Returns false (and leaves nothing behind) if the GPU
// can't do it, in which case the caller falls back to sharp bilinear.
bool Render::init_xbr()
{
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

    xbr_program = CreateProgram(vertex_shader_xbr, fragment_shader_xbr);
    if (!xbr_program)
    {
        SDL_Log("xBR shader unavailable, using sharp bilinear");
        return false;
    }
    xbr_a_position = glGetAttribLocation(xbr_program, "VertexCoord");
    xbr_a_texcoord = glGetAttribLocation(xbr_program, "TexCoord");
    glUseProgram(xbr_program);
    glUniform1i(glGetUniformLocation(xbr_program, "Texture"), 0);
    const float tex_size[2] = { (float) src_width, (float) src_height };
    glUniform2fv(glGetUniformLocation(xbr_program, "TextureSize"), 1, tex_size);
    glUniform1f(glGetUniformLocation(xbr_program, "Delta"), 1.0f / k);

    // The window's own framebuffer isn't always 0 (iOS, for one), so remember it.
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &screen_fbo);

    glGenTextures(1, &fbo_texture);
    glBindTexture(GL_TEXTURE_2D, fbo_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, fbo_width, fbo_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fbo_texture, 0);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, screen_fbo);

    if (status != GL_FRAMEBUFFER_COMPLETE)
    {
        SDL_Log("xBR off-screen buffer unavailable (0x%x), using sharp bilinear", status);
        free_xbr();
        return false;
    }

    SDL_Log("xBR smoothing at %dx (%dx%d)", k, fbo_width, fbo_height);
    return true;
}

void Render::free_xbr()
{
    if (fbo)         glDeleteFramebuffers(1, &fbo);
    if (fbo_texture) glDeleteTextures(1, &fbo_texture);
    if (xbr_program) glDeleteProgram(xbr_program);
    fbo = fbo_texture = xbr_program = 0;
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
	
	const bool sharp = !scanlines && (smoothing == SMOOTH_SHARP || smoothing == SMOOTH_XBR);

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
		const float tw = (float) (xbr_program ? fbo_width  : texture_width);
		const float th = (float) (xbr_program ? fbo_height : texture_height);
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
    uint32_t* spix = screen_pixels;

    // Lookup real RGB value from rgb array for backbuffer
    for (int i = 0; i < (src_width * src_height); i++)
        *(spix++) = rgb[*(pixels++)];

    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,	       // target, LOD, xoff, yoff
            src_width, src_height,                     // texture width, texture height
            GL_BGRA_EXT,                               // format of pixel data
            GL_UNSIGNED_BYTE,               	       // data type of pixel data
            screen_pixels);                            // pointer in image memory

#ifdef __ANDROID__
    // Android does not preserve the back buffer between frames, so clear the whole screen
    // (including any borders around the game image) every frame.
    glViewport(0, 0, scn_width, scn_height);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport(screen_xoff, screen_yoff, dst_width, dst_height);
#endif

    if (xbr_program)
    {
        // Pass 1: xBR from the game image into the off-screen texture.
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, fbo_width, fbo_height);
        glUseProgram(xbr_program);
        bind_quad(xbr_a_position, xbr_a_texcoord);
        glDrawElements(GL_TRIANGLES, kIndexCount, GL_UNSIGNED_SHORT, 0); SHOW_ERROR

        // Pass 2: fit that to the screen.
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

