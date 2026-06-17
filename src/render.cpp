#include "render.h"
#include "craft.h"
#include "glfn.h"
#include "textures.h"
#include "mesh.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>
#include <algorithm>

// ---------------------------------------------------------------- shaders

static GLuint compile(GLenum type, const char* src, const char* name) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        std::fprintf(stderr, "shader '%s' compile error:\n%s\n", name, log);
        return 0;
    }
    return s;
}
static GLuint link(const char* vs, const char* fs, const char* name) {
    GLuint v = compile(GL_VERTEX_SHADER, vs, name);
    GLuint f = compile(GL_FRAGMENT_SHADER, fs, name);
    if (!v || !f) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(p, sizeof log, nullptr, log);
        std::fprintf(stderr, "program '%s' link error:\n%s\n", name, log);
        return 0;
    }
    return p;
}

static const char* CHUNK_VS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec2 aUV;
layout(location=2) in vec2 aLight;
uniform mat4 uVP;
uniform vec3 uOffset; // chunk origin - camera
out vec2 vUV; out vec2 vLight; out float vDist;
void main(){
    vec3 p = aPos + uOffset;
    gl_Position = uVP * vec4(p, 1.0);
    vUV = aUV; vLight = aLight; vDist = length(p);
})";

static const char* CHUNK_FS = R"(#version 330 core
in vec2 vUV; in vec2 vLight; in float vDist;
uniform sampler2D uTex;
uniform float uDay;
uniform vec3 uFogCol;
uniform float uFogStart, uFogEnd;
uniform float uCutoff;
out vec4 frag;
void main(){
    vec4 c = texture(uTex, vUV);
    if (c.a < uCutoff) discard;
    float l = max(vLight.x * uDay, vLight.y);
    l = max(l, 0.045);
    vec3 col = c.rgb * l;
    float f = clamp((vDist - uFogStart) / (uFogEnd - uFogStart), 0.0, 1.0);
    frag = vec4(mix(col, uFogCol, f), c.a);
})";

static const char* SKY_VS = R"(#version 330 core
out vec2 vNdc;
void main(){
    vec2 v[3] = vec2[3](vec2(-1,-1), vec2(3,-1), vec2(-1,3));
    vNdc = v[gl_VertexID];
    gl_Position = vec4(vNdc, 0.99999, 1.0);
})";

static const char* SKY_FS = R"(#version 330 core
in vec2 vNdc;
uniform vec3 uRight, uUp, uFwd;
uniform float uTanHalf, uAspect;
uniform vec3 uZen, uHor;
uniform vec3 uSunDir;
uniform float uNight;
out vec4 frag;
float hash13(vec3 p){
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}
void main(){
    vec3 dir = normalize(uFwd + uRight * (vNdc.x * uTanHalf * uAspect) + uUp * (vNdc.y * uTanHalf));
    float y = dir.y;
    float h = pow(1.0 - clamp(y, 0.0, 1.0), 3.0);
    vec3 col = mix(uZen, uHor, h);
    if (y < 0.0) col = uHor * (1.0 + y * 0.7);
    float s = max(dot(dir, uSunDir), 0.0);
    vec3 sunCol = vec3(1.0, 0.85, 0.6);
    col += sunCol * (pow(s, 700.0) * 0.9 + pow(s, 20.0) * 0.14) * (1.0 - uNight);
    if (uNight > 0.05) {
        vec3 cell = floor(dir * 160.0);
        float star = step(0.9991, hash13(cell));
        float tw = 0.7 + 0.3 * hash13(cell + 7.0);
        col += vec3(star * tw) * uNight * 0.9;
    }
    frag = vec4(col, 1.0);
})";

static const char* OBJ_VS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec2 aUV;
uniform mat4 uVP;
out vec2 vUV;
void main(){ gl_Position = uVP * vec4(aPos, 1.0); vUV = aUV; })";

static const char* OBJ_FS = R"(#version 330 core
in vec2 vUV;
uniform sampler2D uTex;
uniform vec4 uTint;
out vec4 frag;
void main(){ frag = texture(uTex, vUV) * uTint; })";

static const char* CLOUD_VS = R"(#version 330 core
layout(location=0) in vec2 aXZ;
uniform mat4 uVP;
uniform float uY;       // cloud layer height relative to camera
uniform vec2 uCamXZ;    // camera world xz
uniform float uScroll;
out vec2 vUV; out vec2 vXZ;
void main(){
    vec3 p = vec3(aXZ.x, uY, aXZ.y);
    gl_Position = uVP * vec4(p, 1.0);
    vUV = (aXZ + uCamXZ + vec2(uScroll, 0.0)) / 1536.0;
    vXZ = aXZ;
})";

static const char* CLOUD_FS = R"(#version 330 core
in vec2 vUV; in vec2 vXZ;
uniform sampler2D uTex;
uniform float uLight;
out vec4 frag;
void main(){
    vec4 c = texture(uTex, vUV);
    float a = c.a * 0.55 * (1.0 - smoothstep(500.0, 1100.0, length(vXZ)));
    frag = vec4(vec3(uLight), a);
})";

static const char* LINE_VS = R"(#version 330 core
layout(location=0) in vec3 aPos;
uniform mat4 uVP;
uniform vec3 uOffset;
void main(){ gl_Position = uVP * vec4(aPos + uOffset, 1.0); })";

static const char* LINE_FS = R"(#version 330 core
uniform vec4 uColor;
out vec4 frag;
void main(){ frag = uColor; })";

static const char* CRACK_VS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec2 aUV;
uniform mat4 uVP;
uniform vec3 uOffset;
uniform vec2 uUVBase;
uniform float uTileUV;
out vec2 vUV;
void main(){
    gl_Position = uVP * vec4(aPos + uOffset, 1.0);
    // inset by half a texel (tile is 16px) so edges never sample the next atlas tile
    vUV = uUVBase + (aUV * 0.9375 + 0.03125) * uTileUV;
})";

static const char* CRACK_FS = R"(#version 330 core
in vec2 vUV;
uniform sampler2D uTex;
out vec4 frag;
void main(){
    vec4 c = texture(uTex, vUV);
    if (c.a < 0.02) discard;
    frag = c; // dark fractures with their own alpha, blended over the block
})";

static const char* MOB_VS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aCol;
uniform mat4 uVP;
out vec3 vCol;
void main(){ gl_Position = uVP * vec4(aPos, 1.0); vCol = aCol; })";

static const char* MOB_FS = R"(#version 330 core
in vec3 vCol;
out vec4 frag;
void main(){ frag = vec4(vCol, 1.0); })";

static const char* UI_VS = R"(#version 330 core
layout(location=0) in vec2 aPos;
layout(location=1) in vec2 aUV;
layout(location=2) in vec4 aCol;
uniform vec2 uScreen;
out vec2 vUV; out vec4 vCol;
void main(){
    vec2 ndc = vec2(aPos.x / uScreen.x * 2.0 - 1.0, 1.0 - aPos.y / uScreen.y * 2.0);
    gl_Position = vec4(ndc, 0.0, 1.0);
    vUV = aUV; vCol = aCol;
})";

static const char* UI_FS = R"(#version 330 core
in vec2 vUV; in vec4 vCol;
uniform sampler2D uTex;
out vec4 frag;
void main(){ frag = texture(uTex, vUV) * vCol; })";

// ---------------------------------------------------------------- state

namespace {
GLuint progChunk, progSky, progObj, progCloud, progLine, progUI, progCrack, progMob;
GLuint atlasTex, cloudTex;
GLuint skyVAO;
GLuint objVAO, objVBO;
GLuint cloudVAO, cloudVBO;
GLuint lineVAO, lineVBO;
GLuint uiVAO, uiVBO;
GLuint crackVAO, crackVBO;
GLuint mobVAO, mobVBO;

struct ChunkLocs {
    GLint vp, offset, tex, day, fogCol, fogStart, fogEnd, cutoff;
} CL;
struct SkyLocs { GLint right, up, fwd, tanHalf, aspect, zen, hor, sunDir, night; } SL;
struct ObjLocs { GLint vp, tex, tint; } OL;
struct CloudLocs { GLint vp, y, camXZ, scroll, tex, light; } CDL;
struct LineLocs { GLint vp, offset, color; } LL;
struct UILocs { GLint screen, tex; } UL;
struct CrackLocs { GLint vp, offset, uvBase, tileUV, tex; } KL;
struct MobLocs { GLint vp; } MBL;

std::vector<float> uiVerts;
} // namespace

bool renderInit(unsigned seed) {
    progChunk = link(CHUNK_VS, CHUNK_FS, "chunk");
    progSky = link(SKY_VS, SKY_FS, "sky");
    progObj = link(OBJ_VS, OBJ_FS, "skyobj");
    progCloud = link(CLOUD_VS, CLOUD_FS, "cloud");
    progLine = link(LINE_VS, LINE_FS, "line");
    progUI = link(UI_VS, UI_FS, "ui");
    progCrack = link(CRACK_VS, CRACK_FS, "crack");
    progMob = link(MOB_VS, MOB_FS, "mob");
    if (!progChunk || !progSky || !progObj || !progCloud || !progLine || !progUI ||
        !progCrack || !progMob)
        return false;

    CL = {glGetUniformLocation(progChunk, "uVP"), glGetUniformLocation(progChunk, "uOffset"),
          glGetUniformLocation(progChunk, "uTex"), glGetUniformLocation(progChunk, "uDay"),
          glGetUniformLocation(progChunk, "uFogCol"), glGetUniformLocation(progChunk, "uFogStart"),
          glGetUniformLocation(progChunk, "uFogEnd"), glGetUniformLocation(progChunk, "uCutoff")};
    SL = {glGetUniformLocation(progSky, "uRight"), glGetUniformLocation(progSky, "uUp"),
          glGetUniformLocation(progSky, "uFwd"), glGetUniformLocation(progSky, "uTanHalf"),
          glGetUniformLocation(progSky, "uAspect"), glGetUniformLocation(progSky, "uZen"),
          glGetUniformLocation(progSky, "uHor"), glGetUniformLocation(progSky, "uSunDir"),
          glGetUniformLocation(progSky, "uNight")};
    OL = {glGetUniformLocation(progObj, "uVP"), glGetUniformLocation(progObj, "uTex"),
          glGetUniformLocation(progObj, "uTint")};
    CDL = {glGetUniformLocation(progCloud, "uVP"), glGetUniformLocation(progCloud, "uY"),
           glGetUniformLocation(progCloud, "uCamXZ"), glGetUniformLocation(progCloud, "uScroll"),
           glGetUniformLocation(progCloud, "uTex"), glGetUniformLocation(progCloud, "uLight")};
    LL = {glGetUniformLocation(progLine, "uVP"), glGetUniformLocation(progLine, "uOffset"),
          glGetUniformLocation(progLine, "uColor")};
    UL = {glGetUniformLocation(progUI, "uScreen"), glGetUniformLocation(progUI, "uTex")};
    KL = {glGetUniformLocation(progCrack, "uVP"), glGetUniformLocation(progCrack, "uOffset"),
          glGetUniformLocation(progCrack, "uUVBase"), glGetUniformLocation(progCrack, "uTileUV"),
          glGetUniformLocation(progCrack, "uTex")};
    MBL = {glGetUniformLocation(progMob, "uVP")};

    atlasTex = createAtlasTexture(seed);
    cloudTex = createCloudTexture(seed);
    meshInitGL();

    glGenVertexArrays(1, &skyVAO);

    glGenVertexArrays(1, &objVAO);
    glGenBuffers(1, &objVBO);
    glBindVertexArray(objVAO);
    glBindBuffer(GL_ARRAY_BUFFER, objVBO);
    glBufferData(GL_ARRAY_BUFFER, 12 * 5 * 4, nullptr, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 20, (void*)0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 20, (void*)12);

    float ext = 1200.f;
    float cq[12] = {-ext, -ext, ext, -ext, ext, ext, -ext, -ext, ext, ext, -ext, ext};
    glGenVertexArrays(1, &cloudVAO);
    glGenBuffers(1, &cloudVBO);
    glBindVertexArray(cloudVAO);
    glBindBuffer(GL_ARRAY_BUFFER, cloudVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof cq, cq, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, (void*)0);

    // inflated unit cube edges
    float a = -0.004f, b = 1.004f;
    float corners[8][3] = {{a,a,a},{b,a,a},{b,a,b},{a,a,b},{a,b,a},{b,b,a},{b,b,b},{a,b,b}};
    int edges[12][2] = {{0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}};
    std::vector<float> lv;
    for (auto& e : edges)
        for (int k = 0; k < 2; k++)
            lv.insert(lv.end(), {corners[e[k]][0], corners[e[k]][1], corners[e[k]][2]});
    glGenVertexArrays(1, &lineVAO);
    glGenBuffers(1, &lineVBO);
    glBindVertexArray(lineVAO);
    glBindBuffer(GL_ARRAY_BUFFER, lineVBO);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(lv.size() * 4), lv.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, (void*)0);

    // Crack overlay: a unit cube (pos + per-face uv), slightly inflated so it sits
    // just in front of the block surface. CCW-outward winding matches chunk culling.
    {
        const int F[6][4][3] = {
            {{1,0,0},{1,1,0},{1,1,1},{1,0,1}}, {{0,0,1},{0,1,1},{0,1,0},{0,0,0}},
            {{0,1,0},{0,1,1},{1,1,1},{1,1,0}}, {{0,0,0},{1,0,0},{1,0,1},{0,0,1}},
            {{0,0,1},{1,0,1},{1,1,1},{0,1,1}}, {{1,0,0},{0,0,0},{0,1,0},{1,1,0}},
        };
        const float UVc[4][2] = {{0,0},{1,0},{1,1},{0,1}};
        const int tri[6] = {0, 1, 2, 0, 2, 3};
        std::vector<float> cv;
        for (int f = 0; f < 6; f++)
            for (int k = 0; k < 6; k++) {
                int c = tri[k];
                float px = 0.5f + (F[f][c][0] - 0.5f) * 1.006f;
                float py = 0.5f + (F[f][c][1] - 0.5f) * 1.006f;
                float pz = 0.5f + (F[f][c][2] - 0.5f) * 1.006f;
                cv.insert(cv.end(), {px, py, pz, UVc[c][0], UVc[c][1]});
            }
        glGenVertexArrays(1, &crackVAO);
        glGenBuffers(1, &crackVBO);
        glBindVertexArray(crackVAO);
        glBindBuffer(GL_ARRAY_BUFFER, crackVBO);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(cv.size() * 4), cv.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 20, (void*)0);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 20, (void*)12);
    }

    // mob geometry: dynamic pos(3) + color(3)
    glGenVertexArrays(1, &mobVAO);
    glGenBuffers(1, &mobVBO);
    glBindVertexArray(mobVAO);
    glBindBuffer(GL_ARRAY_BUFFER, mobVBO);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void*)0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, (void*)12);

    glGenVertexArrays(1, &uiVAO);
    glGenBuffers(1, &uiVBO);
    glBindVertexArray(uiVAO);
    glBindBuffer(GL_ARRAY_BUFFER, uiVBO);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 32, (void*)0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 32, (void*)8);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 32, (void*)16);
    glBindVertexArray(0);

    glEnable(GL_MULTISAMPLE);
    return true;
}

DayState computeDay(float t) {
    DayState d;
    float ang = t * 6.2831853f;
    float sinE = std::sin(ang);
    d.sunDir = Vec3(std::cos(ang), sinE, 0.28f).norm();
    float df = smoothstepf(-0.07f, 0.14f, sinE);
    d.dayFactor = 0.22f + 0.78f * df;
    d.nightFactor = 1.f - df;
    float w = clampf(1.f - std::fabs(sinE) * 5.f, 0.f, 1.f);
    w *= w;
    Vec3 dayZen(0.42f, 0.66f, 0.98f), dayHor(0.70f, 0.82f, 0.98f);
    Vec3 nightZen(0.012f, 0.02f, 0.055f), nightHor(0.04f, 0.055f, 0.10f);
    d.skyTop = vlerp(nightZen, dayZen, df);
    d.skyHorizon = vlerp(nightHor, dayHor, df);
    d.skyHorizon = vlerp(d.skyHorizon, Vec3(0.96f, 0.49f, 0.26f), w * 0.55f);
    d.skyTop = vlerp(d.skyTop, Vec3(0.30f, 0.22f, 0.30f), w * 0.22f);
    d.fogColor = d.skyHorizon;
    return d;
}

static void tileUVRange(int tile, float& u0, float& v0, float& u1, float& v1) {
    u0 = (tile % ATLAS_TILES) * TILE_UV;
    v0 = (tile / ATLAS_TILES) * TILE_UV;
    u1 = u0 + TILE_UV;
    v1 = v0 + TILE_UV;
}

void renderScene(World& w, const Player& p, const DayState& day, int renderDist,
                 float fovDeg, int width, int height, const RayHit& target,
                 double timeSec, bool eyeInWater, int breakStage) {
    glViewport(0, 0, width, height);
    glClearColor(day.skyHorizon.x, day.skyHorizon.y, day.skyHorizon.z, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    float aspect = (float)width / (float)height;
    float fovRad = fovDeg * 0.01745329f;
    Vec3 fwd = p.forward();
    Vec3 right = vcross(fwd, Vec3(0, 1, 0)).norm();
    Vec3 up = vcross(right, fwd);
    Mat4 proj = Mat4::perspective(fovRad, aspect, 0.08f, 1400.f);
    Mat4 view = Mat4::viewRot(right, up, fwd);
    Mat4 vp = proj * view;
    Frustum fr;
    fr.fromVP(vp);
    Vec3d eye = p.eyePos();

    // ---- sky
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glUseProgram(progSky);
    glUniform3f(SL.right, right.x, right.y, right.z);
    glUniform3f(SL.up, up.x, up.y, up.z);
    glUniform3f(SL.fwd, fwd.x, fwd.y, fwd.z);
    glUniform1f(SL.tanHalf, std::tan(fovRad * 0.5f));
    glUniform1f(SL.aspect, aspect);
    glUniform3f(SL.zen, day.skyTop.x, day.skyTop.y, day.skyTop.z);
    glUniform3f(SL.hor, day.skyHorizon.x, day.skyHorizon.y, day.skyHorizon.z);
    glUniform3f(SL.sunDir, day.sunDir.x, day.sunDir.y, day.sunDir.z);
    glUniform1f(SL.night, day.nightFactor);
    glBindVertexArray(skyVAO);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // ---- sun & moon billboards
    {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(progObj);
        glUniformMatrix4fv(OL.vp, 1, GL_FALSE, vp.m);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, atlasTex);
        glUniform1i(OL.tex, 0);

        float verts[12 * 5];
        auto putQuad = [&](float* dst, const Vec3& dir, float size, int tile) {
            Vec3 r = vcross(dir, Vec3(0, 0, 1));
            if (r.len() < 0.01f) r = Vec3(1, 0, 0);
            r = r.norm();
            Vec3 u2 = vcross(r, dir).norm();
            Vec3 c = dir * 420.f;
            float u0, v0, u1, v1;
            tileUVRange(tile, u0, v0, u1, v1);
            Vec3 q[4] = {c - r * size - u2 * size, c + r * size - u2 * size,
                         c + r * size + u2 * size, c - r * size + u2 * size};
            float uv[4][2] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
            int order[6] = {0, 1, 2, 0, 2, 3};
            for (int i = 0; i < 6; i++) {
                float* o = dst + i * 5;
                o[0] = q[order[i]].x; o[1] = q[order[i]].y; o[2] = q[order[i]].z;
                o[3] = uv[order[i]][0]; o[4] = uv[order[i]][1];
            }
        };
        putQuad(verts, day.sunDir, 34.f, T_SUN);
        putQuad(verts + 30, day.sunDir * -1.f, 26.f, T_MOON);
        glBindVertexArray(objVAO);
        glBindBuffer(GL_ARRAY_BUFFER, objVBO);
        glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STREAM_DRAW);
        glUniform4f(OL.tint, 1, 1, 1, 1);
        glDrawArrays(GL_TRIANGLES, 0, 12);
        glDisable(GL_BLEND);
    }

    // ---- chunks
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    glUseProgram(progChunk);
    glUniformMatrix4fv(CL.vp, 1, GL_FALSE, vp.m);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, atlasTex);
    glUniform1i(CL.tex, 0);
    glUniform1f(CL.day, day.dayFactor);
    float fogEnd = eyeInWater ? 24.f : (float)(renderDist * 16 - 12);
    float fogStart = eyeInWater ? 2.f : fogEnd * 0.55f;
    Vec3 fogC = eyeInWater ? Vec3(0.05f, 0.16f, 0.42f) * day.dayFactor : day.fogColor;
    glUniform3f(CL.fogCol, fogC.x, fogC.y, fogC.z);
    glUniform1f(CL.fogStart, fogStart);
    glUniform1f(CL.fogEnd, fogEnd);

    struct Vis { Chunk* c; float dist; };
    static std::vector<Vis> vis;
    vis.clear();
    int pcx = (int)std::floor(p.pos.x) >> 4, pcz = (int)std::floor(p.pos.z) >> 4;
    for (auto& [dx, dz] : spiralOffsets()) {
        if (dx * dx + dz * dz > renderDist * renderDist) break;
        Chunk* c = w.getChunk(pcx + dx, pcz + dz);
        if (!c || c->state != ChunkState::MESHED) continue;
        if (!c->mesh.quads && !c->mesh.wquads) continue;
        Vec3 mn((float)(c->cx * 16 - eye.x), (float)(0 - eye.y), (float)(c->cz * 16 - eye.z));
        Vec3 mx = mn + Vec3(16, CHUNK_Y, 16);
        if (!fr.boxVisible(mn, mx)) continue;
        vis.push_back({c, mn.x * mn.x + mn.z * mn.z});
    }
    std::sort(vis.begin(), vis.end(), [](const Vis& a, const Vis& b) { return a.dist < b.dist; });

    glUniform1f(CL.cutoff, 0.5f);
    for (auto& v : vis) {
        if (!v.c->mesh.quads) continue;
        glUniform3f(CL.offset, (float)(v.c->cx * 16 - eye.x), (float)(0 - eye.y),
                    (float)(v.c->cz * 16 - eye.z));
        glBindVertexArray(v.c->mesh.vao);
        glDrawElements(GL_TRIANGLES, v.c->mesh.quads * 6, GL_UNSIGNED_INT, nullptr);
    }

    // ---- selection outline
    if (target.hit) {
        glUseProgram(progLine);
        glUniformMatrix4fv(LL.vp, 1, GL_FALSE, vp.m);
        glUniform3f(LL.offset, (float)(target.x - eye.x), (float)(target.y - eye.y),
                    (float)(target.z - eye.z));
        glUniform4f(LL.color, 0.05f, 0.05f, 0.05f, 0.65f);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glBindVertexArray(lineVAO);
        glDrawArrays(GL_LINES, 0, 24);
        glDisable(GL_BLEND);
    }

    // ---- breaking crack overlay on the targeted block
    if (target.hit && breakStage >= 0) {
        int tile = T_CRACK_0 + (breakStage > 9 ? 9 : breakStage);
        glUseProgram(progCrack);
        glUniformMatrix4fv(KL.vp, 1, GL_FALSE, vp.m);
        glUniform3f(KL.offset, (float)(target.x - eye.x), (float)(target.y - eye.y),
                    (float)(target.z - eye.z));
        glUniform2f(KL.uvBase, (tile % ATLAS_TILES) * TILE_UV, (tile / ATLAS_TILES) * TILE_UV);
        glUniform1f(KL.tileUV, TILE_UV);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, atlasTex);
        glUniform1i(KL.tex, 0);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE); // sit on the surface without disturbing depth
        glBindVertexArray(crackVAO);
        glDrawArrays(GL_TRIANGLES, 0, 36);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // ---- water (translucent), far to near
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(progChunk);
    glUniform1f(CL.cutoff, 0.02f);
    glDisable(GL_CULL_FACE); // see surfaces from inside the water
    for (auto it = vis.rbegin(); it != vis.rend(); ++it) {
        if (!it->c->mesh.wquads) continue;
        glUniform3f(CL.offset, (float)(it->c->cx * 16 - eye.x), (float)(0 - eye.y),
                    (float)(it->c->cz * 16 - eye.z));
        glBindVertexArray(it->c->mesh.wvao);
        glDrawElements(GL_TRIANGLES, it->c->mesh.wquads * 6, GL_UNSIGNED_INT, nullptr);
    }
    glEnable(GL_CULL_FACE);

    // ---- clouds
    glUseProgram(progCloud);
    glUniformMatrix4fv(CDL.vp, 1, GL_FALSE, vp.m);
    glUniform1f(CDL.y, (float)(118.0 - eye.y));
    glUniform2f(CDL.camXZ, (float)eye.x, (float)eye.z);
    glUniform1f(CDL.scroll, (float)std::fmod(timeSec * 6.0, 1536.0));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, cloudTex);
    glUniform1i(CDL.tex, 0);
    glUniform1f(CDL.light, 0.25f + 0.75f * day.dayFactor);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(cloudVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
}

// Dropped items as camera-facing billboards, lit by the world light at their cell.
void renderDroppedItems(const std::vector<DroppedItem>& items, World& w, const Player& p,
                        const DayState& day, float fovDeg, int width, int height, double timeSec) {
    if (items.empty()) return;
    float aspect = (float)width / (float)height;
    float fovRad = fovDeg * 0.01745329f;
    Vec3 fwd = p.forward();
    Vec3 right = vcross(fwd, Vec3(0, 1, 0)).norm();
    Vec3 up = vcross(right, fwd);
    Mat4 vp = Mat4::perspective(fovRad, aspect, 0.08f, 1400.f) * Mat4::viewRot(right, up, fwd);
    Vec3d eye = p.eyePos();

    glUseProgram(progObj);
    glUniformMatrix4fv(OL.vp, 1, GL_FALSE, vp.m);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, atlasTex);
    glUniform1i(OL.tex, 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(objVAO);
    glBindBuffer(GL_ARRAY_BUFFER, objVBO);

    const float hsz = 0.14f; // matches the item's physics half-extent
    for (const auto& it : items) {
        if (it.dead) continue;
        int cx = (int)std::floor(it.pos.x), cy = (int)std::floor(it.pos.y), cz = (int)std::floor(it.pos.z);
        int sky = w.getSkyLight(cx, cy, cz);
        int blk = w.getBlockLight(cx, cy, cz);
        if (sky < 0) sky = 15;
        if (blk < 0) blk = 0;
        float bright = std::max(sky / 15.f * day.dayFactor, blk / 15.f);
        bright = std::max(bright, 0.06f);
        // upward-only bob so the sprite's base never dips below the block it rests on
        float bob = (std::sin((it.age + (float)timeSec) * 2.4f) * 0.5f + 0.5f) * 0.04f;
        Vec3 c((float)(it.pos.x - eye.x), (float)(it.pos.y - eye.y) + bob,
               (float)(it.pos.z - eye.z));
        float u0, v0, u1, v1;
        tileUVRange(itemTile(it.id), u0, v0, u1, v1);
        Vec3 q0 = c - right * hsz - up * hsz, q1 = c + right * hsz - up * hsz;
        Vec3 q2 = c + right * hsz + up * hsz, q3 = c - right * hsz + up * hsz;
        float verts[6][5] = {
            {q0.x, q0.y, q0.z, u0, v1}, {q1.x, q1.y, q1.z, u1, v1}, {q2.x, q2.y, q2.z, u1, v0},
            {q0.x, q0.y, q0.z, u0, v1}, {q2.x, q2.y, q2.z, u1, v0}, {q3.x, q3.y, q3.z, u0, v0}};
        glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STREAM_DRAW);
        glUniform4f(OL.tint, bright, bright, bright, 1.f);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
}

// Emit one cuboid (camera-relative, yaw-rotated, optional leg swing) as colored tris.
static void addMobBox(std::vector<float>& out, const Vec3d& eye, const Vec3d& mob, float yaw,
                      float cx, float cy, float cz, float sx, float sy, float sz,
                      float legAngle, float pivotY, float r, float g, float b) {
    float cyaw = std::cos(yaw), syaw = std::sin(yaw);
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    float px[8], py[8], pz[8];
    for (int i = 0; i < 8; i++) {
        float lx = cx + ((i & 1) ? hx : -hx);
        float ly = cy + ((i & 2) ? hy : -hy);
        float lz = cz + ((i & 4) ? hz : -hz);
        if (legAngle != 0.f) {                 // swing around the leg's top hinge (X-Y plane)
            float dx = lx - cx, dy = ly - pivotY, ca = std::cos(legAngle), sa = std::sin(legAngle);
            lx = cx + dx * ca - dy * sa;
            ly = pivotY + dx * sa + dy * ca;
        }
        float wx = lx * cyaw - lz * syaw;      // yaw about the mob's vertical axis
        float wz = lx * syaw + lz * cyaw;
        px[i] = (float)(mob.x + wx - eye.x);
        py[i] = (float)(mob.y + ly - eye.y);
        pz[i] = (float)(mob.z + wz - eye.z);
    }
    static const int F[6][4] = {{2,3,7,6},{0,1,5,4},{1,3,7,5},{0,2,6,4},{4,5,7,6},{0,1,3,2}};
    static const float SH[6] = {1.0f, 0.5f, 0.82f, 0.82f, 0.62f, 0.62f};
    static const int tri[6] = {0, 1, 2, 0, 2, 3};
    for (int f = 0; f < 6; f++) {
        float cr = r * SH[f], cg = g * SH[f], cb = b * SH[f];
        for (int k = 0; k < 6; k++) {
            int idx = F[f][tri[k]];
            out.insert(out.end(), {px[idx], py[idx], pz[idx], cr, cg, cb});
        }
    }
}

void renderMobs(const std::vector<Mob>& mobs, World& w, const Player& p, const DayState& day,
                float fovDeg, int width, int height) {
    if (mobs.empty()) return;
    float aspect = (float)width / (float)height, fovRad = fovDeg * 0.01745329f;
    Vec3 fwd = p.forward();
    Vec3 right = vcross(fwd, Vec3(0, 1, 0)).norm();
    Vec3 up = vcross(right, fwd);
    Mat4 vp = Mat4::perspective(fovRad, aspect, 0.08f, 1400.f) * Mat4::viewRot(right, up, fwd);
    Vec3d eye = p.eyePos();

    static std::vector<float> buf;
    buf.clear();
    for (const auto& m : mobs) {
        if (m.dead) continue;
        int lx = (int)std::floor(m.pos.x), ly = (int)std::floor(m.pos.y + 0.6), lz = (int)std::floor(m.pos.z);
        int sky = w.getSkyLight(lx, ly, lz), blk = w.getBlockLight(lx, ly, lz);
        if (sky < 0) sky = 15;
        if (blk < 0) blk = 0;
        float light = std::max(sky / 15.f * day.dayFactor, blk / 15.f);
        light = std::max(light, 0.10f);
        float flash = std::min(1.f, m.hurtFlash / 0.30f) * 0.7f;
        float hsp = std::sqrt(m.vel.x * m.vel.x + m.vel.z * m.vel.z);
        float amp = std::min(1.f, hsp / 1.3f) * 0.55f;
        auto put = [&](float cx, float cy, float cz, float sx, float sy, float sz, int legSel,
                       float br, float bg, float bb) {
            float r = br * light, g = bg * light, b = bb * light;
            r = r * (1.f - flash) + 1.0f * flash;  // tint toward red when hurt
            g = g * (1.f - flash) + 0.2f * flash;
            b = b * (1.f - flash) + 0.2f * flash;
            float legAngle = 0.f, pivotY = 0.f;
            if (legSel >= 0) {
                pivotY = cy + sy * 0.5f;
                legAngle = std::sin(m.legPhase + (legSel ? 3.14159f : 0.f)) * amp;
            }
            addMobBox(buf, eye, m.pos, m.yaw, cx, cy, cz, sx, sy, sz, legAngle, pivotY, r, g, b);
        };
        if (m.type == MOB_COW) {
            put(0, 0.95f, 0, 0.85f, 0.62f, 0.50f, -1, 0.42f, 0.30f, 0.20f);   // body
            put(0, 1.25f, 0, 0.52f, 0.08f, 0.46f, -1, 0.82f, 0.80f, 0.74f);   // white back patch
            put(0.62f, 1.05f, 0, 0.40f, 0.42f, 0.42f, -1, 0.38f, 0.27f, 0.17f); // head
            put(0.86f, 0.97f, 0, 0.16f, 0.20f, 0.28f, -1, 0.82f, 0.58f, 0.58f); // snout
            put(0.60f, 1.34f, -0.17f, 0.07f, 0.16f, 0.07f, -1, 0.90f, 0.88f, 0.80f); // horns
            put(0.60f, 1.34f, 0.17f, 0.07f, 0.16f, 0.07f, -1, 0.90f, 0.88f, 0.80f);
            put(0.28f, 0.30f, 0.18f, 0.18f, 0.60f, 0.18f, 0, 0.31f, 0.22f, 0.15f); // legs
            put(0.28f, 0.30f, -0.18f, 0.18f, 0.60f, 0.18f, 1, 0.31f, 0.22f, 0.15f);
            put(-0.30f, 0.30f, 0.18f, 0.18f, 0.60f, 0.18f, 1, 0.31f, 0.22f, 0.15f);
            put(-0.30f, 0.30f, -0.18f, 0.18f, 0.60f, 0.18f, 0, 0.31f, 0.22f, 0.15f);
        } else {
            put(0, 0.60f, 0, 0.75f, 0.50f, 0.45f, -1, 0.93f, 0.56f, 0.61f);   // body
            put(0.50f, 0.62f, 0, 0.36f, 0.38f, 0.40f, -1, 0.96f, 0.61f, 0.65f); // head
            put(0.70f, 0.58f, 0, 0.10f, 0.16f, 0.22f, -1, 0.80f, 0.42f, 0.48f); // snout
            put(0.46f, 0.84f, -0.12f, 0.08f, 0.10f, 0.06f, -1, 0.90f, 0.55f, 0.60f); // ears
            put(0.46f, 0.84f, 0.12f, 0.08f, 0.10f, 0.06f, -1, 0.90f, 0.55f, 0.60f);
            put(0.26f, 0.16f, 0.16f, 0.16f, 0.32f, 0.16f, 0, 0.85f, 0.50f, 0.55f); // legs
            put(0.26f, 0.16f, -0.16f, 0.16f, 0.32f, 0.16f, 1, 0.85f, 0.50f, 0.55f);
            put(-0.26f, 0.16f, 0.16f, 0.16f, 0.32f, 0.16f, 1, 0.85f, 0.50f, 0.55f);
            put(-0.26f, 0.16f, -0.16f, 0.16f, 0.32f, 0.16f, 0, 0.85f, 0.50f, 0.55f);
        }
    }
    if (buf.empty()) return;

    glUseProgram(progMob);
    glUniformMatrix4fv(MBL.vp, 1, GL_FALSE, vp.m);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE); // boxes drawn double-sided to dodge winding concerns
    glDisable(GL_BLEND);
    glBindVertexArray(mobVAO);
    glBindBuffer(GL_ARRAY_BUFFER, mobVBO);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(buf.size() * 4), buf.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(buf.size() / 6));
    glEnable(GL_CULL_FACE);
    glBindVertexArray(0);
}

// ---------------------------------------------------------------- UI

static void uiQuad(float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                   float r, float g, float b, float a) {
    float q[6][8] = {
        {x, y, u0, v1, r, g, b, a},         {x + w, y, u1, v1, r, g, b, a},
        {x + w, y + h, u1, v0, r, g, b, a}, {x, y, u0, v1, r, g, b, a},
        {x + w, y + h, u1, v0, r, g, b, a}, {x, y + h, u0, v0, r, g, b, a}};
    for (auto& v : q) uiVerts.insert(uiVerts.end(), v, v + 8);
}
static void uiRect(float x, float y, float w, float h, float r, float g, float b, float a) {
    float u0, v0, u1, v1;
    tileUVRange(T_WHITE, u0, v0, u1, v1);
    float cu = (u0 + u1) * 0.5f, cv = (v0 + v1) * 0.5f;
    uiQuad(x, y, w, h, cu, cv, cu, cv, r, g, b, a);
}
static void uiTile(int tile, float x, float y, float w, float h) {
    float u0, v0, u1, v1;
    tileUVRange(tile, u0, v0, u1, v1);
    uiQuad(x, y, w, h, u0, v0, u1, v1, 1, 1, 1, 1);
}

// minimal 3x5 pixel font for stack counts
static const unsigned char DIGIT3x5[10][5] = {
    {0b111, 0b101, 0b101, 0b101, 0b111}, {0b010, 0b110, 0b010, 0b010, 0b111},
    {0b111, 0b001, 0b111, 0b100, 0b111}, {0b111, 0b001, 0b111, 0b001, 0b111},
    {0b101, 0b101, 0b111, 0b001, 0b001}, {0b111, 0b100, 0b111, 0b001, 0b111},
    {0b111, 0b100, 0b111, 0b101, 0b111}, {0b111, 0b001, 0b001, 0b010, 0b010},
    {0b111, 0b101, 0b111, 0b101, 0b111}, {0b111, 0b101, 0b111, 0b001, 0b111},
};
static void uiNumber(float xRight, float y, float px, int value) {
    char buf[8];
    int n = std::snprintf(buf, sizeof buf, "%d", value);
    float step = 4 * px; // 3px glyph + 1px gap
    float x = xRight - n * step;
    for (int i = 0; i < n; i++) {
        int d = buf[i] - '0';
        for (int row = 0; row < 5; row++)
            for (int col = 0; col < 3; col++)
                if (DIGIT3x5[d][row] & (1 << (2 - col))) {
                    uiRect(x + col * px + px, y + row * px + px, px, px, 0, 0, 0, 0.75f);
                    uiRect(x + col * px, y + row * px, px, px, 1, 1, 1, 1);
                }
        x += step;
    }
}

static void uiFlush(float W, float H) {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(progUI);
    glUniform2f(UL.screen, W, H);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, atlasTex);
    glUniform1i(UL.tex, 0);
    glBindVertexArray(uiVAO);
    glBindBuffer(GL_ARRAY_BUFFER, uiVBO);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(uiVerts.size() * 4), uiVerts.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(uiVerts.size() / 8));
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
}

void renderUI(const Player& p, int width, int height, bool paused, bool eyeInWater) {
    uiVerts.clear();
    float W = (float)width, H = (float)height;
    bool surv = (p.mode == MODE_SURVIVAL);

    if (eyeInWater) uiRect(0, 0, W, H, 0.10f, 0.22f, 0.55f, 0.28f);

    // crosshair
    uiRect(W / 2 - 1, H / 2 - 9, 2, 18, 1, 1, 1, 0.8f);
    uiRect(W / 2 - 9, H / 2 - 1, 18, 2, 1, 1, 1, 0.8f);

    // hotbar
    float slot = 48, gap = 4;
    float total = 9 * slot + 8 * gap;
    float x0 = (W - total) / 2, y0 = H - slot - 10;
    for (int i = 0; i < 9; i++) {
        float x = x0 + i * (slot + gap);
        if (i == p.slot) uiRect(x - 3, y0 - 3, slot + 6, slot + 6, 1, 1, 1, 0.85f);
        uiRect(x, y0, slot, slot, 0.08f, 0.08f, 0.08f, 0.62f);
        uint8_t id = p.inv[i].id;
        if (id != B_AIR) {
            uiTile(itemTile(id), x + 8, y0 + 8, slot - 16, slot - 16);
            if (surv && p.inv[i].count > 1) uiNumber(x + slot - 4, y0 + slot - 16, 2.4f, p.inv[i].count);
        }
    }

    // survival status bars
    if (surv) {
        const float ic = 18, step = 17;
        float rowY = y0 - 26;
        for (int i = 0; i < 10; i++) {                 // hearts (left, deplete from center)
            float x = x0 + i * step;
            uiTile(T_HEART_BG, x, rowY, ic, ic);
            float fill = clampf(p.health - i * 2.f, 0.f, 2.f);
            if (fill >= 1.5f) uiTile(T_HEART_FULL, x, rowY, ic, ic);
            else if (fill >= 0.5f) uiTile(T_HEART_HALF, x, rowY, ic, ic);
        }
        for (int i = 0; i < 10; i++) {                 // hunger (right, deplete from center)
            float x = x0 + total - ic - i * step;
            uiTile(T_FOOD_BG, x, rowY, ic, ic);
            float fill = clampf(p.hunger - i * 2.f, 0.f, 2.f);
            if (fill >= 1.5f) uiTile(T_FOOD_FULL, x, rowY, ic, ic);
            else if (fill >= 0.5f) uiTile(T_FOOD_HALF, x, rowY, ic, ic);
        }
        if (p.air < 0.999f) {                          // air bubbles when submerged
            int bubbles = (int)std::ceil(p.air * 10.f);
            for (int i = 0; i < bubbles; i++) uiTile(T_BUBBLE, x0 + i * step, rowY - 20, ic, ic);
        }
        if (p.hurtFlash > 0.f)
            uiRect(0, 0, W, H, 0.72f, 0.05f, 0.05f, std::min(0.45f, p.hurtFlash) * 0.7f);
    }

    if (paused) uiRect(0, 0, W, H, 0, 0, 0, 0.35f);
    uiFlush(W, H);
}

// Shared geometry so click hit-testing in main matches what we draw.
CraftLayout craftLayout(int width, int height) {
    CraftLayout cl;
    float W = (float)width, H = (float)height, s = 52, g = 6;
    float gx0 = W / 2 - 170, gy0 = H / 2 - 120;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            cl.grid[r * 3 + c] = {gx0 + c * (s + g), gy0 + r * (s + g), s, s};
    cl.out = {gx0 + 3 * (s + g) + 56, gy0 + (s + g), s, s};
    float total = 9 * (s + g) - g;
    float ix0 = W / 2 - total / 2, iy = H / 2 + 86;
    for (int i = 0; i < 9; i++) cl.inv[i] = {ix0 + i * (s + g), iy, s, s};
    return cl;
}

void renderCraft(const ItemStack grid[9], const ItemStack inv[9], const ItemStack& cursor,
                 int mouseX, int mouseY, int width, int height) {
    uiVerts.clear();
    float W = (float)width, H = (float)height;
    CraftLayout cl = craftLayout(width, height);

    uiRect(0, 0, W, H, 0, 0, 0, 0.55f);                      // dim the world
    uiRect(W / 2 - 260, H / 2 - 170, 520, 360, 0.16f, 0.16f, 0.18f, 0.95f); // panel
    uiRect(W / 2 - 260, H / 2 - 170, 520, 34, 0.10f, 0.10f, 0.12f, 0.97f);  // title bar

    auto drawSlot = [&](const SlotRect& s, const ItemStack& it) {
        uiRect(s.x, s.y, s.w, s.h, 0.06f, 0.06f, 0.07f, 0.92f);
        uiRect(s.x, s.y, s.w, 2, 0.28f, 0.28f, 0.30f, 1);    // bevel
        uiRect(s.x, s.y, 2, s.h, 0.28f, 0.28f, 0.30f, 1);
        if (!it.empty()) {
            uiTile(itemTile(it.id), s.x + 8, s.y + 8, s.w - 16, s.h - 16);
            if (it.count > 1) uiNumber(s.x + s.w - 4, s.y + s.h - 16, 2.6f, it.count);
        }
    };
    for (int i = 0; i < 9; i++) drawSlot(cl.grid[i], grid[i]);
    for (int i = 0; i < 9; i++) drawSlot(cl.inv[i], inv[i]);

    uint8_t oid, oc;                                         // result preview
    ItemStack result;
    if (craftMatch(grid, oid, oc)) result = {oid, oc};
    drawSlot(cl.out, result);

    // arrow from grid to result
    float ay = cl.out.y + cl.out.h / 2, ax = cl.out.x - 40;
    uiRect(ax, ay - 3, 28, 6, 0.85f, 0.85f, 0.85f, 1);
    uiRect(ax + 24, ay - 9, 6, 6, 0.85f, 0.85f, 0.85f, 1);
    uiRect(ax + 24, ay + 3, 6, 6, 0.85f, 0.85f, 0.85f, 1);

    if (!cursor.empty()) {                                   // stack on the cursor
        uiTile(itemTile(cursor.id), mouseX - 20, mouseY - 20, 40, 40);
        if (cursor.count > 1) uiNumber(mouseX + 18, mouseY + 4, 2.6f, cursor.count);
    }
    uiFlush(W, H);
}

void renderHeldItem(uint8_t heldId, bool eating, float eatTime, float swing,
                    float bobPhase, float bobAmp, double timeSec, int width, int height) {
    if (heldId == B_AIR) return;
    uiVerts.clear();
    float W = (float)width, H = (float)height;
    float size = H * 0.27f;
    float bx = W - size - W * 0.05f;     // anchored bottom-right, partly off-screen
    float by = H - size * 0.78f;
    bx += std::sin(bobPhase) * 10.f * bobAmp;            // idle walk bob
    by += std::fabs(std::cos(bobPhase)) * 8.f * bobAmp;
    if (swing >= 0.f) {                                  // quick arc when mining/placing
        float s = std::sin(swing * 3.14159f);
        by += s * 46.f;
        bx += s * 18.f;
    }
    float crumb = 0.f;
    if (eating) {
        float ph = eatTime * 3.0f;
        ph -= std::floor(ph);                            // 0..1, ~3 bites/second
        float push = std::sin(ph * 3.14159f);            // jab toward the mouth and back
        bx -= push * 72.f;
        by -= push * 56.f;
        bx += std::sin((float)timeSec * 46.f) * 6.f;     // shake
        by += std::sin((float)timeSec * 39.f) * 5.f;
        crumb = push;
    }
    uiTile(itemTile(heldId), bx, by, size, size);

    if (crumb > 0.25f) {                                 // crumbs spat out while chewing
        float cr = 0.72f, cg = 0.46f, cb = 0.30f;
        if (heldId == I_APPLE) { cr = 0.80f; cg = 0.20f; cb = 0.20f; }
        float mouthX = W * 0.5f, mouthY = H * 0.60f;
        int bite = (int)(eatTime * 3.0f);
        for (int i = 0; i < 6; i++) {
            uint32_t h = hashU32((uint32_t)bite * 977u + (uint32_t)i * 131u);
            float ox = ((h & 255) / 255.f - 0.5f) * 70.f;
            float oy = ((h >> 8 & 255) / 255.f) * 34.f;
            uiRect(mouthX + ox, mouthY + oy, 5, 5, cr, cg, cb, crumb * 0.9f);
        }
    }
    uiFlush(W, H);
}

// ---------------------------------------------------------------- PNG writer

static uint32_t crcTable[256];
static void crcInit() {
    static bool done = false;
    if (done) return;
    done = true;
    for (uint32_t n = 0; n < 256; n++) {
        uint32_t c = n;
        for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crcTable[n] = c;
    }
}
static uint32_t crc32buf(const uint8_t* buf, size_t len, uint32_t crc = 0xFFFFFFFFu) {
    for (size_t i = 0; i < len; i++) crc = crcTable[(crc ^ buf[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}

bool savePNG(const char* path, int width, int height) {
    crcInit();
    std::vector<uint8_t> pixels((size_t)width * height * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());

    // raw scanlines, top-down, each prefixed with filter byte 0
    std::vector<uint8_t> raw;
    raw.reserve((size_t)height * (width * 3 + 1));
    for (int y = height - 1; y >= 0; y--) {
        raw.push_back(0);
        const uint8_t* row = &pixels[(size_t)y * width * 3];
        raw.insert(raw.end(), row, row + width * 3);
    }

    // zlib stream with stored deflate blocks
    std::vector<uint8_t> z;
    z.push_back(0x78); z.push_back(0x01);
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t n = std::min<size_t>(65535, raw.size() - pos);
        bool final = pos + n == raw.size();
        z.push_back(final ? 1 : 0);
        z.push_back((uint8_t)(n & 0xFF));
        z.push_back((uint8_t)(n >> 8));
        z.push_back((uint8_t)(~n & 0xFF));
        z.push_back((uint8_t)((~n >> 8) & 0xFF));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
        pos += n;
    }
    uint32_t a = 1, b = 0;
    for (uint8_t c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    uint32_t adler = (b << 16) | a;
    for (int i = 3; i >= 0; i--) z.push_back((uint8_t)(adler >> (i * 8)));

    std::FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    auto be32 = [&](uint32_t v) {
        uint8_t b4[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
        std::fwrite(b4, 1, 4, f);
    };
    auto chunk = [&](const char* type, const uint8_t* data, size_t len) {
        be32((uint32_t)len);
        std::fwrite(type, 1, 4, f);
        if (len) std::fwrite(data, 1, len, f);
        uint32_t crc = crc32buf((const uint8_t*)type, 4);
        crc = crc32buf(data, len, crc);
        be32(crc ^ 0xFFFFFFFFu);
    };
    const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    std::fwrite(sig, 1, 8, f);
    uint8_t ihdr[13];
    ihdr[0] = (uint8_t)(width >> 24); ihdr[1] = (uint8_t)(width >> 16);
    ihdr[2] = (uint8_t)(width >> 8); ihdr[3] = (uint8_t)width;
    ihdr[4] = (uint8_t)(height >> 24); ihdr[5] = (uint8_t)(height >> 16);
    ihdr[6] = (uint8_t)(height >> 8); ihdr[7] = (uint8_t)height;
    ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    chunk("IHDR", ihdr, 13);
    chunk("IDAT", z.data(), z.size());
    chunk("IEND", nullptr, 0);
    std::fclose(f);
    return true;
}
