#include "render_internal.h"

#include "core.h"
#include "rlgl.h"

#include <stddef.h>

/* Paper grain and vignette only depend on the pixel position, and their noise cost as much as the
 * rest of the post pass, so they are baked once per target size: grain in RG, vignette in BA. Two
 * 8-bit channels each, because a single one would show up as rounding steps in the grain. */
static const char k_grain_fragment[] =
    "#version 330\n"
    "in vec2 fragTexCoord;\n"
    "uniform vec2 resolution;\n"
    "out vec4 finalColor;\n"
    "float h(vec2 p){\n"
    "  vec3 q=fract(vec3(p.xyx)*.1031);\n"
    "  q+=dot(q,q.yzx+33.33);\n"
    "  return fract((q.x+q.y)*q.z);\n"
    "}\n"
    "float vn(vec2 p){\n"
    "  vec2 i=floor(p),f=fract(p);\n"
    "  f=f*f*(3.-2.*f);\n"
    "  return mix(mix(h(i),h(i+vec2(1.,0.)),f.x),mix(h(i+vec2(0.,1.)),h(i+1.),f.x),f.y);\n"
    "}\n"
    "vec2 split(float v){\n"
    "  float n=floor(clamp(v,0.,1.)*65535.+.5),hi=floor(n/256.);\n"
    "  return vec2(hi,n-hi*256.)/255.;\n"
    "}\n"
    "void main(){\n"
    "  vec2 uv=fragTexCoord;\n"
    "  vec2 px=uv*max(resolution,vec2(1.));\n"
    "  float g=(vn(px*.33)-.5)*.5+(vn(px*1.4+17.)-.5)*.35+(h(px)-.5)*.3;\n"
    "  vec2 d=(uv-.5)*vec2(1.2,.92);\n"
    "  float vig=smoothstep(.44,.98,length(d))*.30+smoothstep(.43,.5,abs(uv.x-.5))*.07;\n"
    "  finalColor=vec4(split(g/1.2+.5),split(vig));\n"
    "}\n";

/* Single concatenated GLSL string literal (<= 4095 bytes for -Woverlength-strings). Edge
 * darkening and the vignette back off on bright saturated pixels so fire, storm and gold stay lit.
 */
static const char k_post_fragment[] =
    "#version 330\n"
    "in vec2 fragTexCoord;\n"
    "uniform sampler2D texture0;\n"
    "uniform sampler2D texture1;\n"
    "uniform vec2 resolution;\n"
    "out vec4 finalColor;\n"
    "float join(vec2 c){return dot(floor(c*255.+.5),vec2(256.,1.))/65535.;}\n"
    "void main(){\n"
    "  vec2 uv=fragTexCoord;\n"
    "  vec2 t=1./max(resolution,vec2(1.));\n"
    "  vec4 baked=texelFetch(texture1,ivec2(gl_FragCoord.xy),0);\n"
    "  vec3 c=texture(texture0,uv).rgb;\n"
    "  vec3 avg=.25*(texture(texture0,uv+vec2(0.,t.y)).rgb+texture(texture0,uv-vec2(0.,t.y)).rgb"
    "+texture(texture0,uv+vec2(t.x,0.)).rgb+texture(texture0,uv-vec2(t.x,0.)).rgb);\n"
    "  float lum=dot(c,vec3(.299,.587,.114));\n"
    "  float sat=max(c.r,max(c.g,c.b))-min(c.r,min(c.g,c.b));\n"
    "  float glow=smoothstep(.12,.42,sat)*smoothstep(.45,.85,lum);\n"
    "  float edge=max(dot(avg-c,vec3(.3333)),0.);\n"
    "  c*=1.-min(edge*1.8,.1)*(1.-glow)*(1.-smoothstep(.4,.98,lum));\n"
    "  float g=(join(baked.rg)-.5)*1.2;\n"
    "  c+=vec3(1.,.97,.9)*g*.034*(.45+2.2*lum*(1.-lum));\n"
    "  float vig=join(baked.ba);\n"
    "  c=mix(c,c*vec3(.91,.86,.77),vig*(1.-.7*glow));\n"
    "  finalColor=vec4(clamp(c,0.,1.),1.);\n"
    "}\n";

static bool custom_shader_ok(Shader shader)
{
    return IsShaderValid(shader) && shader.id != rlGetShaderIdDefault();
}

static void set_resolution(Shader shader)
{
    const int loc = GetShaderLocation(shader, "resolution");
    if (loc >= 0) {
        const Vector2 res = {(float)INK_SCREEN_W, (float)INK_SCREEN_H};
        SetShaderValue(shader, loc, &res, SHADER_UNIFORM_VEC2);
    }
}

void render_post_init(RenderState *r, const RenderOptions *opt)
{
    if (r == NULL) {
        return;
    }
    r->post_shader = (Shader){0};
    r->post_grain_loc = -1;
    r->grain_shader = (Shader){0};
    r->grain = (RenderTexture2D){0};
    r->scene = (RenderTexture2D){0};
    r->post_enabled = false;

    const bool use_post = opt == NULL || opt->use_post;
    if (!use_post) {
        TraceLog(LOG_INFO, "INKSTORM: post shader disabled; drawing directly");
        return;
    }

    const bool force_shader_fault = opt != NULL && (opt->fault_mask & RENDER_FAULT_SHADER) != 0;
    Shader shader = {0};
    Shader grain_shader = {0};
    if (!force_shader_fault) {
        shader = LoadShaderFromMemory(NULL, k_post_fragment);
        grain_shader = LoadShaderFromMemory(NULL, k_grain_fragment);
    }
    if (force_shader_fault || !custom_shader_ok(shader) || !custom_shader_ok(grain_shader)) {
        if (!force_shader_fault) {
            render_discard_shader(shader);
            render_discard_shader(grain_shader);
        }
        TraceLog(LOG_WARNING, "INKSTORM: post shader unavailable; drawing directly");
        return;
    }

    RenderTexture2D scene = LoadRenderTexture(INK_SCREEN_W, INK_SCREEN_H);
    if (!render_texture_usable(scene)) {
        if (scene.id != 0) {
            UnloadRenderTexture(scene);
        }
        UnloadShader(shader);
        UnloadShader(grain_shader);
        TraceLog(LOG_WARNING, "INKSTORM: render texture unavailable; drawing directly");
        return;
    }

    SetTextureFilter(scene.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(scene.texture, TEXTURE_WRAP_CLAMP);
    r->post_shader = shader;
    r->post_grain_loc = GetShaderLocation(shader, "texture1");
    r->grain_shader = grain_shader;
    r->scene = scene;
    r->post_enabled = true;
    set_resolution(shader);
    set_resolution(grain_shader);
    TraceLog(LOG_INFO, "INKSTORM: post shader enabled");
}

static void draw_scene_quad(const RenderState *r, RenderViewport vp)
{
    const Texture2D tex = r->scene.texture;
    const Rectangle src = {0.0f, 0.0f, (float)tex.width, -(float)tex.height};
    const Rectangle dst = {vp.x, vp.y, vp.w, vp.h};
    DrawTexturePro(tex, src, dst, (Vector2){0.0f, 0.0f}, 0.0f, pal_white());
}

bool render_post_prepare(RenderState *r)
{
    if (!r->post_enabled || !render_post_available(r)) {
        return false;
    }
    const Texture2D have = r->grain.texture;
    if (have.width == r->target_w && have.height == r->target_h) {
        return r->grain.id != 0;
    }
    if (r->grain.id != 0) {
        UnloadRenderTexture(r->grain);
    }
    r->grain = LoadRenderTexture(r->target_w, r->target_h);
    if (!render_texture_usable(r->grain)) {
        if (r->grain.id != 0) {
            UnloadRenderTexture(r->grain);
        }
        /* Keep the size so an unsupported target is not retried every frame. */
        r->grain = (RenderTexture2D){.texture = {.width = r->target_w, .height = r->target_h}};
        TraceLog(LOG_WARNING, "INKSTORM: paper grain unavailable; drawing directly");
        return false;
    }
    BeginTextureMode(r->grain);
    /* Alpha carries the low byte of the vignette, so blending would corrupt it. */
    rlDisableColorBlend();
    BeginShaderMode(r->grain_shader);
    draw_scene_quad(r, r->viewport);
    EndShaderMode();
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
    EndTextureMode();
    return true;
}

void render_post_draw(const RenderState *r)
{
    BeginShaderMode(r->post_shader);
    if (r->post_grain_loc >= 0) {
        SetShaderValueTexture(r->post_shader, r->post_grain_loc, r->grain.texture);
    }
    draw_scene_quad(r, r->viewport);
    EndShaderMode();
}

bool render_post_available(const RenderState *r)
{
    return r != NULL && r->post_shader.id != 0 && r->scene.id != 0;
}

void render_set_post_enabled(RenderState *r, bool enabled)
{
    if (r == NULL) {
        return;
    }
    r->post_enabled = enabled && render_post_available(r);
}

void render_post_close(RenderState *r)
{
    if (r == NULL) {
        return;
    }
    if (r->scene.id != 0) {
        UnloadRenderTexture(r->scene);
        r->scene = (RenderTexture2D){0};
    }
    if (r->grain.id != 0) {
        UnloadRenderTexture(r->grain);
    }
    r->grain = (RenderTexture2D){0};
    if (r->post_shader.id != 0) {
        UnloadShader(r->post_shader);
        r->post_shader = (Shader){0};
    }
    if (r->grain_shader.id != 0) {
        UnloadShader(r->grain_shader);
        r->grain_shader = (Shader){0};
    }
    r->post_grain_loc = -1;
    r->post_enabled = false;
}
