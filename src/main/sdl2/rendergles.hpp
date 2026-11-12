/***************************************************************************
    Open GL Video Rendering.  
    
    Useful References:
    http://www.sdltutorials.com/sdl-opengl-tutorial-basics
    http://www.opengl.org/wiki/Common_Mistakes
    http://open.gl/textures

    Copyright Chris White.
    See license.txt for more details.
***************************************************************************/

#pragma once

#include <SDL_opengles2.h>
#include "renderbase.hpp"

struct __ShaderInfo
{
   GLuint program;
   GLint u_vp_matrix;
   GLint u_texture;
   GLint a_position; // vertex_coord;
   GLint a_texcoord; //	tex_coord;
   GLint a_color;    // color
   
   GLint lut_tex_coord;

   GLint input_size;
   GLint output_size;
   GLint texture_size;
   GLfloat scanline_bright;
};

class Render : public RenderBase
{
public:
    Render();
    ~Render();
    bool init(int src_width, int src_height, 
              int scale,
              int video_mode,
              int scanlines);
    void disable();
    bool start_frame();
    bool finalize_frame();
    void draw_frame(uint16_t* pixels);
    bool supports_window() { return false; }
	bool supports_vsync();


private:
    // Texture IDs
    const static int SCREEN = 0;

    GLuint buffers[3];
    GLuint texture;

    struct __ShaderInfo shader; 
   
    void gles2_init_shaders (unsigned texture_width, unsigned texture_height, 
	unsigned output_width, unsigned output_height, int scanlines);

    GLuint CreateProgram(const char *vertex_shader_src, const char *fragment_shader_src);
    GLuint CreateShader(GLenum type, const char *shader_src);
    void SetOrtho(float m[4][4], float left, float right, float bottom, float top, float near, float far, float scale_x, float scale_y);

   SDL_GLContext glcontext;
   SDL_Window *window;

   // On-screen touch controls overlay (sdl2/touchcontrols.hpp)
   GLuint overlay_program;
   GLuint overlay_texture;
   GLint  overlay_a_position;
   GLint  overlay_a_texcoord;
   int    overlay_tex_w, overlay_tex_h;
   void   draw_touch_overlay();
   void   bind_game_state();
   void   bind_quad(GLint a_position, GLint a_texcoord);

   // Smoothing (config.video.filtering)
   enum { SMOOTH_OFF, SMOOTH_BILINEAR, SMOOTH_SHARP, SMOOTH_XBR, SMOOTH_SOFT, SMOOTH_SOFT2, SMOOTH_SOFT3, SMOOTH_SOFT4 };
   int    smoothing;
   bool   frag_highp;               // fragment shaders support highp float
   GLuint rules_program;            // xBR pass 1, drawn into rules_texture (game resolution)
   GLint  rules_a_position, rules_a_texcoord;
   GLuint rules_fbo, rules_texture;
   GLuint ramp_texture;             // position inside a source pixel, for pass 2
   GLuint xbr_program;              // xBR pass 2, drawn into fbo_texture
   GLint  xbr_a_position, xbr_a_texcoord;
   GLuint fbo, fbo_texture;
   int    fbo_width, fbo_height;
   GLint  screen_fbo;               // the window's framebuffer
   bool   init_xbr();
   void   free_xbr();
   GLuint soft_program;             // soft blur, run across into soft_texture, then down into fbo_texture
   GLint  soft_a_position, soft_a_texcoord, soft_u_step;
   GLuint soft_fbo, soft_texture;
   bool   init_soft();
   void   free_soft();

   // Palette lookup on the GPU: the game's 16-bit colour indices are uploaded as they are and a
   // first pass turns them into colours in 'texture', which the passes above then read.
   GLuint index_texture;            // the game image: colour indices, 2 bytes per pixel
   GLuint palette_texture;          // 256 x 32 colours (the palette, then its shadow colours)
   GLuint pal_program, pal_fbo;
   GLint  pal_a_position, pal_a_texcoord;
   uint8_t palette_rgba[S16_PALETTE_ENTRIES * 2 * 4];
   bool   init_gpu_palette(GLint filter);
   void   free_gpu_palette();
   void   upload_palette();
};
