// 3D Shapes — spawn primitives, rotate them with the mouse.
// Build:  make        (macOS, needs: brew install glfw)
//         cmake -B build && cmake --build build --config Release   (any platform)
// Run:    ./shapes
//
// Controls
//   1 / 2 / 3 / 4 / 5   spawn Cube / Sphere / Cone / Cylinder / Pyramid
//   Left-click a shape  select it
//   Left-drag           rotate the selected shape (drag empty space = orbit camera)
//   Right-drag          orbit camera
//   Mouse wheel         zoom
//   Delete              remove selected shape
//   C                   clear all shapes
//   R                   reset camera
//   Esc                 quit
#include "gl_api.h"
#include "shaders.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include <algorithm>
#include <fstream>
#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"

static const double PI = 3.14159265358979323846;

// ---------------- minimal math ----------------
struct Vec3 {
    float x=0, y=0, z=0;
    Vec3() = default; Vec3(float x_,float y_,float z_):x(x_),y(y_),z(z_){}
    Vec3 operator+(const Vec3& o) const { return {x+o.x, y+o.y, z+o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x-o.x, y-o.y, z-o.z}; }
    Vec3 operator*(float s) const { return {x*s, y*s, z*s}; }
};
static float dot(const Vec3& a, const Vec3& b){ return a.x*b.x+a.y*b.y+a.z*b.z; }
static Vec3 cross(const Vec3& a, const Vec3& b){
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
static Vec3 normalize(Vec3 v){ float l=std::sqrt(dot(v,v)); return l>0? v*(1/l): v; }

struct Vec4 { float x=0,y=0,z=0,w=0; };

struct Mat4 {
    float m[16]{}; // column-major, like OpenGL
    static Mat4 identity(){ Mat4 r; for(int i=0;i<4;i++) r.m[i*4+i]=1; return r; }
    static Mat4 multiply(const Mat4& a, const Mat4& b){ // a * b
        Mat4 r;
        for(int col=0; col<4; col++) for(int row=0; row<4; row++){
            float s=0;
            for(int k=0;k<4;k++) s += a.m[k*4+row]*b.m[col*4+k];
            r.m[col*4+row]=s;
        }
        return r;
    }
    static Mat4 translation(Vec3 t){
        Mat4 r=identity(); r.m[12]=t.x; r.m[13]=t.y; r.m[14]=t.z; return r;
    }
    static Mat4 scaling(float s){ Mat4 r=identity(); r.m[0]=r.m[5]=r.m[10]=s; return r; }
    static Mat4 rotationX(float a){
        Mat4 r=identity(); float c=std::cos(a), s=std::sin(a);
        r.m[5]=c; r.m[6]=s; r.m[9]=-s; r.m[10]=c; return r;
    }
    static Mat4 rotationY(float a){
        Mat4 r=identity(); float c=std::cos(a), s=std::sin(a);
        r.m[0]=c; r.m[2]=-s; r.m[8]=s; r.m[10]=c; return r;
    }
    static Mat4 rotationZ(float a){
        Mat4 r=identity(); float c=std::cos(a), s=std::sin(a);
        r.m[0]=c; r.m[1]=s; r.m[4]=-s; r.m[5]=c; return r;
    }
    static Mat4 perspective(float fovDeg, float aspect, float nearP, float farP){
        Mat4 r; float f=1.0f/std::tan(fovDeg*PI/360.0f);
        r.m[0]=f/aspect; r.m[5]=f;
        r.m[10]=(farP+nearP)/(nearP-farP); r.m[11]=-1;
        r.m[14]=2*farP*nearP/(nearP-farP);
        return r;
    }
    static Mat4 lookAt(Vec3 eye, Vec3 center, Vec3 up){
        Vec3 f=normalize(center-eye), s=normalize(cross(f,up)), u=cross(s,f);
        Mat4 r=identity();
        r.m[0]=s.x; r.m[4]=s.y; r.m[8]=s.z;
        r.m[1]=u.x; r.m[5]=u.y; r.m[9]=u.z;
        r.m[2]=-f.x; r.m[6]=-f.y; r.m[10]=-f.z;
        r.m[12]=-dot(s,eye); r.m[13]=-dot(u,eye); r.m[14]=dot(f,eye);
        return r;
    }
    Vec4 transform(Vec4 v) const {
        return { m[0]*v.x+m[4]*v.y+m[8]*v.z+m[12]*v.w,
                 m[1]*v.x+m[5]*v.y+m[9]*v.z+m[13]*v.w,
                 m[2]*v.x+m[6]*v.y+m[10]*v.z+m[14]*v.w,
                 m[3]*v.x+m[7]*v.y+m[11]*v.z+m[15]*v.w };
    }
    Vec3 transformPoint(Vec3 p) const { auto v=transform({p.x,p.y,p.z,1}); return {v.x,v.y,v.z}; }
    Vec3 transformDir(Vec3 d) const { auto v=transform({d.x,d.y,d.z,0}); return normalize({v.x,v.y,v.z}); }
};
struct Vec2 { float u=0, v=0; };

// ---------------- lights & textures (shared globals) ----------------
struct Light {
    Vec3 pos{4, 7, 3}, color{1, 1, 1};
    float intensity = 1.0f;
    bool enabled = true;
};
static std::vector<Light> lights;
static int selectedLight = 0;
static const int MAX_LIGHTS = 4;
static const char* kTextureNames[6] = {"None", "Checkerboard", "Brick", "Wood", "Stone", "Neon Stripes"};
static GLuint textures[6] = {}; // [0] unused; 1..5 procedural textures

// ---------------- materials ----------------
// Optical properties work with every surface shader in shaders.h.
struct Material {
    int shader = 0;             // index into kShaders
    float opacity = 1.0f;       // plain see-through blending, no bending
    float transmission = 0.0f;  // 0 = solid body, 1 = light refracts through it
    float ior = 1.5f;           // index of refraction
    float roughness = 0.0f;     // blurs refraction and reflection
    float dispersion = 0.0f;    // rainbow split
    float density = 0.0f;       // how strongly the color tints light passing through
    float reflectivity = 0.0f;  // mirror amount
    float effectScale = 1.0f, strength = 1.0f, speed = 1.0f;
    Vec3 color2{1, 1, 1};
    // Needs a copy of the scene behind it.
    bool tracesScene() const { return transmission > 0 || reflectivity > 0; }
    bool blended() const { return opacity < 1 || kShaders[shader].blended; }
};
static Material withShader(Material m, int shader){ // switch shader, load its defaults, keep the optics
    const ShaderDef& d = kShaders[shader];
    m.shader = shader;
    m.effectScale = d.scale; m.strength = d.strength; m.speed = 1.0f;
    m.color2 = {d.color2[0], d.color2[1], d.color2[2]};
    m.reflectivity = d.reflectivity;
    if(d.roughness > 0) m.roughness = d.roughness;
    return m;
}
static int shaderByName(const char* name){
    for(int i=0;i<kNumShaders;i++) if(!std::strcmp(kShaders[i].name, name)) return i;
    return 0;
}
static Material glass(float ior, float roughness=0, float dispersion=0, float density=0, const char* shader="Phong"){
    Material m = withShader(Material{}, shaderByName(shader));
    m.transmission = 1; m.ior = ior; m.roughness = roughness;
    m.dispersion = dispersion; m.density = density;
    return m;
}
static Material metal(float reflectivity, float roughness){
    Material m = withShader(Material{}, shaderByName("Metal (GGX)"));
    m.reflectivity = reflectivity; m.roughness = roughness;
    return m;
}
struct Preset { const char* name; Material mat; bool setsColor; Vec3 color; }; // setsColor also drops the texture
static const std::vector<Preset>& presets(){
    static const std::vector<Preset> list = [](){
        Material ghost; ghost.opacity = 0.35f;
        return std::vector<Preset>{
            {"Solid",         Material{},                       false, {}},
            {"Ghost",         ghost,                            false, {}},
            {"Clear Glass",   glass(1.5f),                      false, {}},
            {"Tinted Glass",  glass(1.5f, 0, 0, 2.0f),          false, {}},
            {"Frosted Glass", glass(1.45f, 0.6f, 0, 0.5f),     false, {}},
            {"Water",         glass(1.33f, 0, 0, 0.6f),         true,  {0.45f, 0.85f, 1.0f}},
            {"Diamond",       glass(2.42f, 0, 0.6f),            false, {}},
            {"Soap Bubble",   glass(1.02f, 0, 0, 0, "Oil Film"), false, {}},
            {"Chrome",        metal(0.95f, 0.03f),              true,  {0.92f, 0.94f, 0.96f}},
            {"Gold",          metal(0.90f, 0.22f),              true,  {1.0f, 0.74f, 0.30f}},
        };
    }();
    return list;
}

// Values shared by every draw call in a frame.
struct Frame {
    Mat4 view, proj;
    Vec3 eye;
    int w = 1, h = 1;
    float time = 0;
};
static const float NEAR_Z = 0.1f, FAR_Z = 100.f;
static const Vec3 kBackground{0.09f, 0.10f, 0.13f}, kGroundColor{0.18f, 0.20f, 0.24f};
static bool groundChecker = false, showWireframe = true, animate = true, showLightMarkers = true;
static bool supersample = true; // render at 2x and scale down: smooth edges
static std::vector<GLuint> programs;              // one per kShaders entry
static GLuint grabColor = 0, grabDepth = 0;       // copy of the scene, read by refraction

// ---------------- meshes ----------------
struct Mesh {
    std::vector<Vec3> pos, norm;
    std::vector<Vec2> uv;
    std::vector<int> idx;
    GLuint vao=0, vbo=0, ebo=0;
    void upload(){
        glGenVertexArrays(1,&vao); glBindVertexArray(vao);
        glGenBuffers(1,&vbo); glBindBuffer(GL_ARRAY_BUFFER,vbo);
        std::vector<float> interleaved;
        for(size_t i=0;i<pos.size();i++){
            interleaved.insert(interleaved.end(),{pos[i].x,pos[i].y,pos[i].z,
                                                  norm[i].x,norm[i].y,norm[i].z,
                                                  uv[i].u, uv[i].v});
        }
        glBufferData(GL_ARRAY_BUFFER, interleaved.size()*sizeof(float), interleaved.data(), GL_STATIC_DRAW);
        glGenBuffers(1,&ebo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size()*sizeof(int), idx.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,8*sizeof(float),(void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,8*sizeof(float),(void*)(3*sizeof(float)));
        glEnableVertexAttribArray(2); glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,8*sizeof(float),(void*)(6*sizeof(float)));
        glBindVertexArray(0);
    }
    void draw(const Frame& f, const Mat4& model, Vec3 color, int textureId=0,
              const Material& mat=Material{}, int kind=0, bool isGround=false) const {
        GLuint p = programs[mat.shader];
        glUseProgram(p);
        auto U = [p](const char* name){ return glGetUniformLocation(p, name); };
        auto setVec = [&](const char* name, Vec3 v){ glUniform3f(U(name), v.x, v.y, v.z); };
        glUniformMatrix4fv(U("uModel"),1,GL_FALSE,model.m);
        glUniformMatrix4fv(U("uView"),1,GL_FALSE,f.view.m);
        glUniformMatrix4fv(U("uProjection"),1,GL_FALSE,f.proj.m);
        setVec("uColor", color);
        setVec("uColor2", mat.color2);
        setVec("uCamPos", f.eye);
        setVec("uBackground", kBackground);
        setVec("uGroundColor", kGroundColor);
        glUniform1i(U("uKind"), kind);
        glUniform1i(U("uIsGround"), isGround);
        glUniform1i(U("uGroundChecker"), groundChecker);
        glUniform1f(U("uTime"), f.time * mat.speed);
        glUniform1f(U("uEffectScale"), mat.effectScale);
        glUniform1f(U("uStrength"), mat.strength);
        glUniform1f(U("uOpacity"), mat.opacity);
        glUniform1f(U("uTransmission"), mat.transmission);
        glUniform1f(U("uIor"), mat.ior);
        glUniform1f(U("uRoughness"), mat.roughness);
        glUniform1f(U("uDispersion"), mat.dispersion);
        glUniform1f(U("uDensity"), mat.density);
        glUniform1f(U("uReflectivity"), mat.reflectivity);
        glUniform2f(U("uResolution"), (float)f.w, (float)f.h);
        glUniform2f(U("uNearFar"), NEAR_Z, FAR_Z);
        glUniform1i(U("uUseTexture"), textureId>0 ? 1 : 0);
        glActiveTexture(GL_TEXTURE0+1); glBindTexture(GL_TEXTURE_2D, grabColor); glUniform1i(U("uSceneColor"), 1);
        glActiveTexture(GL_TEXTURE0+2); glBindTexture(GL_TEXTURE_2D, grabDepth); glUniform1i(U("uSceneDepth"), 2);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, textures[textureId]); // [0] is a valid 1x1 dummy, so the sampler is never bound to the unloadable default texture
        glUniform1i(U("uTexture"), 0);
        int n = std::min<int>((int)lights.size(), MAX_LIGHTS);
        glUniform1i(U("uNumLights"), n);
        for(int i=0;i<n;i++){
            char loc[32];
            std::snprintf(loc,sizeof(loc),"uLightPos[%d]",i);
            setVec(loc, lights[i].pos);
            std::snprintf(loc,sizeof(loc),"uLightColor[%d]",i);
            setVec(loc, lights[i].color);
            std::snprintf(loc,sizeof(loc),"uLightIntensity[%d]",i);
            glUniform1f(U(loc), lights[i].intensity);
            std::snprintf(loc,sizeof(loc),"uLightEnabled[%d]",i);
            glUniform1i(U(loc), lights[i].enabled ? 1 : 0);
        }
        glBindVertexArray(vao);
        glDrawElements(GL_TRIANGLES, (GLsizei)idx.size(), GL_UNSIGNED_INT, nullptr);
        glBindVertexArray(0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
};

// Make every triangle CCW seen from outside and every normal point outwards.
// Valid because all primitives are convex and contain the origin. Refraction
// and back-face culling depend on it.
static void orientOutward(Mesh& m){
    for(size_t i=0;i+2<m.idx.size();i+=3){
        Vec3 a=m.pos[m.idx[i]], b=m.pos[m.idx[i+1]], c=m.pos[m.idx[i+2]];
        if(dot(cross(b-a, c-a), a+b+c) < 0) std::swap(m.idx[i+1], m.idx[i+2]);
    }
    for(size_t i=0;i<m.pos.size();i++)
        if(dot(m.norm[i], m.pos[i]) < 0) m.norm[i] = m.norm[i]*-1.f;
}

static void quad(Mesh& m, Vec3 a, Vec3 b, Vec3 c, Vec3 d){ // a-b-c-d, CCW
    Vec3 n=normalize(cross(b-a, c-a));
    int base=(int)m.pos.size();
    for(Vec3 p:{a,b,c,d}){ m.pos.push_back(p); m.norm.push_back(n); }
    m.uv.insert(m.uv.end(),{{0,0},{1,0},{1,1},{0,1}});
    m.idx.insert(m.idx.end(),{base,base+1,base+2, base,base+2,base+3});
}
static Mesh makeCube(){
    Mesh m; float h=0.5f;
    // +Z, -Z, +X, -X, +Y, -Y  (CCW seen from outside)
    quad(m,{-h,-h, h},{ h,-h, h},{ h, h, h},{-h, h, h});
    quad(m,{ h,-h,-h},{-h,-h,-h},{-h, h,-h},{ h, h,-h});
    quad(m,{ h,-h, h},{ h,-h,-h},{ h, h,-h},{ h, h, h});
    quad(m,{-h,-h,-h},{-h,-h, h},{-h, h, h},{-h, h,-h});
    quad(m,{-h, h, h},{ h, h, h},{ h, h,-h},{-h, h,-h});
    quad(m,{-h,-h,-h},{ h,-h,-h},{ h,-h, h},{-h,-h, h});
    return m;
}
static Mesh makePyramid(){
    Mesh m; float h=0.5f;
    Vec3 apex{0,h,0};
    Vec3 corners[4]={{-h,-h,-h},{h,-h,-h},{h,-h,h},{-h,-h,h}};
    for(int i=0;i<4;i++){ // sides
        Vec3 a=corners[i], b=corners[(i+1)%4];
        Vec3 n=normalize(cross(b-a, apex-a));
        int base=(int)m.pos.size();
        for(Vec3 p:{a,b,apex}){ m.pos.push_back(p); m.norm.push_back(n); }
        m.uv.insert(m.uv.end(),{{0,0},{1,0},{0.5f,1}});
        m.idx.insert(m.idx.end(),{base,base+1,base+2});
    }
    int base=(int)m.pos.size(); // base, facing down
    for(Vec3 p:{corners[0],corners[1],corners[2],corners[3]}){ m.pos.push_back(p); m.norm.push_back({0,-1,0}); }
    m.uv.insert(m.uv.end(),{{0,0},{1,0},{1,1},{0,1}});
    m.idx.insert(m.idx.end(),{base,base+1,base+2, base,base+2,base+3});
    return m;
}
static Mesh makeSphere(int lat=32, int lon=48){
    Mesh m; float r=0.6f;
    for(int i=0;i<=lat;i++){
        float phi=PI*float(i)/lat; // 0=top, PI=bottom
        for(int j=0;j<=lon;j++){
            float theta=2*PI*float(j)/lon;
            Vec3 p{r*std::sin(phi)*std::cos(theta), r*std::cos(phi), r*std::sin(phi)*std::sin(theta)};
            m.pos.push_back(p); m.norm.push_back(normalize(p));
            m.uv.push_back({float(j)/lon, float(i)/lat});
        }
    }
    for(int i=0;i<lat;i++) for(int j=0;j<lon;j++){
        int a=i*(lon+1)+j, b=a+lon+1;
        m.idx.insert(m.idx.end(),{a,b,a+1, b,b+1,a+1});
    }
    return m;
}
static Mesh makeCylinder(int seg=48){
    Mesh m; float r=0.45f, h=0.5f;
    for(int j=0;j<=seg;j++){ // side ring, bottom then top (separate rows for normals)
        float t=2*PI*float(j)/seg;
        Vec3 n{std::cos(t),0,std::sin(t)};
        m.pos.push_back({r*std::cos(t),-h,r*std::sin(t)}); m.norm.push_back(n);
        m.uv.push_back({float(j)/seg, 0});
        m.pos.push_back({r*std::cos(t), h,r*std::sin(t)}); m.norm.push_back(n);
        m.uv.push_back({float(j)/seg, 1});
    }
    for(int j=0;j<seg;j++){
        int a=j*2, b=a+2;
        m.idx.insert(m.idx.end(),{a,b,a+1, b,b+1,a+1});
    }
    int topBase=(int)m.pos.size(); // top cap
    m.pos.push_back({0,h,0}); m.norm.push_back({0,1,0}); m.uv.push_back({0.5f,0.5f});
    for(int j=0;j<=seg;j++){ float t=2*PI*float(j)/seg;
        m.pos.push_back({r*std::cos(t),h,r*std::sin(t)}); m.norm.push_back({0,1,0});
        m.uv.push_back({0.5f+0.5f*std::cos(t), 0.5f+0.5f*std::sin(t)}); }
    for(int j=0;j<seg;j++) m.idx.insert(m.idx.end(),{topBase, topBase+1+j, topBase+2+j});
    int botBase=(int)m.pos.size(); // bottom cap
    m.pos.push_back({0,-h,0}); m.norm.push_back({0,-1,0}); m.uv.push_back({0.5f,0.5f});
    for(int j=0;j<=seg;j++){ float t=2*PI*float(j)/seg;
        m.pos.push_back({r*std::cos(t),-h,r*std::sin(t)}); m.norm.push_back({0,-1,0});
        m.uv.push_back({0.5f+0.5f*std::cos(t), 0.5f+0.5f*std::sin(t)}); }
    for(int j=0;j<seg;j++) m.idx.insert(m.idx.end(),{botBase, botBase+2+j, botBase+1+j});
    return m;
}
static Mesh makeCone(int seg=48){
    Mesh m; float r=0.55f, h=0.6f; Vec3 apex{0,h,0};
    for(int j=0;j<=seg;j++){ // side: base ring + apex, smooth slope normals
        float t=2*PI*float(j)/seg, mid=t+PI/seg;
        m.pos.push_back({r*std::cos(t),-h,r*std::sin(t)});
        m.norm.push_back(normalize({2*h*std::cos(t), r, 2*h*std::sin(t)}));
        m.uv.push_back({float(j)/seg, 0});
        m.pos.push_back(apex);
        m.norm.push_back(normalize({2*h*std::cos(mid), r, 2*h*std::sin(mid)}));
        m.uv.push_back({float(j)/seg, 1});
    }
    for(int j=0;j<seg;j++){
        int a=j*2, b=a+2;
        m.idx.insert(m.idx.end(),{a,b,a+1});
    }
    int base=(int)m.pos.size(); // bottom cap
    m.pos.push_back({0,-h,0}); m.norm.push_back({0,-1,0}); m.uv.push_back({0.5f,0.5f});
    for(int j=0;j<=seg;j++){ float t=2*PI*float(j)/seg;
        m.pos.push_back({r*std::cos(t),-h,r*std::sin(t)}); m.norm.push_back({0,-1,0});
        m.uv.push_back({0.5f+0.5f*std::cos(t), 0.5f+0.5f*std::sin(t)}); }
    for(int j=0;j<seg;j++) m.idx.insert(m.idx.end(),{base, base+2+j, base+1+j});
    return m;
}
static Mesh makeGround(){
    Mesh m; float s=9.f;
    quad(m,{-s,-1,s},{s,-1,s},{s,-1,-s},{-s,-1,-s}); // faces +Y
    return m;
}

// ---------------- procedural textures (256x256 RGBA, generated in code) ----------------
static void setPx(std::vector<unsigned char>& px, int x, int y, int r, int g, int b){
    int i=(y*256+x)*4; px[i]=r; px[i+1]=g; px[i+2]=b; px[i+3]=255;
}
static GLuint uploadTexture(const std::vector<unsigned char>& px, int size=256){
    GLuint tex; glGenTextures(1,&tex); glBindTexture(GL_TEXTURE_2D,tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}
static void createTextures(){
    // 0: 1x1 white dummy so texture unit 0 is always bound to a complete texture
    { unsigned char px[4] = {255,255,255,255}; textures[0] = uploadTexture(std::vector<unsigned char>(px, px+4), 1); }
    // 1 Checkerboard
    { std::vector<unsigned char> px(256*256*4);
      for(int y=0;y<256;y++) for(int x=0;x<256;x++)
        { bool dark = (((x/32)+(y/32))%2)==0; setPx(px,x,y, dark?45:235, dark?45:235, dark?55:235); }
      textures[1]=uploadTexture(px); }
    // 2 Brick (offset rows, mortar + per-brick shade)
    { std::vector<unsigned char> px(256*256*4);
      for(int y=0;y<256;y++) for(int x=0;x<256;x++){
        int row=y/32, offset=(row%2)?32:0;
        int localX=(x+offset)%64;
        if(y%32<3 || localX<3) setPx(px,x,y,190,185,175); // mortar
        else { int shade=((row*37 + (x/64)*17)%40)-20;
               setPx(px,x,y, 175+shade, 62+shade/2, 48); }
      }
      textures[2]=uploadTexture(px); }
    // 3 Wood (horizontal planks + grain)
    { std::vector<unsigned char> px(256*256*4);
      for(int y=0;y<256;y++) for(int x=0;x<256;x++){
        int plank=y/42, shade=((plank*29)%30)-15;
        float grain=std::sin(y*0.6f + std::sin(x*0.05f)*3.0f)*8.0f;
        if(y%42<2) setPx(px,x,y,70,45,25);
        else setPx(px,x,y, 165+shade+grain, 115+shade*0.7f+grain*0.6f, 62+shade*0.4f);
      }
      textures[3]=uploadTexture(px); }
    // 4 Stone tiles
    { std::vector<unsigned char> px(256*256*4);
      for(int y=0;y<256;y++) for(int x=0;x<256;x++){
        if(x%64<3 || y%64<3) setPx(px,x,y,55,55,60);
        else { int tile=(x/64)*4 + y/64; int shade=110 + ((tile*53)%50);
               int noise=((x*7 + y*13)%7)-3; setPx(px,x,y, shade+noise, shade+noise, shade+5+noise); }
      }
      textures[4]=uploadTexture(px); }
    // 5 Neon stripes (diagonal, hue cycles with (x+y))
    { std::vector<unsigned char> px(256*256*4);
      for(int y=0;y<256;y++) for(int x=0;x<256;x++){
        float h=std::fmod((x+y)/48.0f, 1.0f);
        float xx=1.f-std::fabs(std::fmod(h*6,2)-1);
        int sector=(int)(h*6)%6; int r,g,b;
        switch(sector){ case 0: r=255;g=(int)(xx*255);b=0; break; case 1: r=(int)(xx*255);g=255;b=0; break;
          case 2: r=0;g=255;b=(int)(xx*255); break; case 3: r=0;g=(int)(xx*255);b=255; break;
          case 4: r=(int)(xx*255);g=0;b=255; break; default: r=255;g=0;b=(int)(xx*255); break; }
        setPx(px,x,y,r,g,b);
      }
      textures[5]=uploadTexture(px); }
}
static void resetLights(){
    lights.clear();
    lights.push_back(Light{{4,7,3}, {1,1,1}, 1.0f, true});   // key light
    lights.push_back(Light{{-5,3,-4}, {0.6f,0.75f,1.0f}, 0.45f, true}); // cool fill
    selectedLight = 0;
}

// ---------------- app state ----------------
struct Shape {
    Mesh* mesh; const char* name; int kind=0; // 0 Cube, 1 Sphere, 2 Cone, 3 Cylinder, 4 Pyramid
    int texture=0; // index into kTextureNames (0 = None)
    Vec3 pos, color;
    float rotX=0, rotY=0, scale=1;
    Material mat;
    Mat4 model() const {
        return Mat4::multiply(Mat4::translation(pos),
               Mat4::multiply(Mat4::rotationY(rotY),
               Mat4::multiply(Mat4::rotationX(rotX), Mat4::scaling(scale))));
    }
};
static const char* kNames[5] = {"Cube","Sphere","Cone","Cylinder","Pyramid"};
static std::vector<Shape> shapes;
static int selected = -1;
static double camYaw = 0.8, camPitch = 0.45, camDist = 8.0;
static bool draggingShape=false, draggingCamera=false;
static double lastX=0, lastY=0;
static GLFWwindow* window=nullptr;
static Mesh* meshes[5];
static std::mt19937 rng{std::random_device{}()};

static GLuint compileShader(GLenum type, const char* name, std::vector<const char*> parts){
    GLuint s=glCreateShader(type); glShaderSource(s,(GLsizei)parts.size(),parts.data(),nullptr); glCompileShader(s);
    GLint ok; glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if(!ok){ char log[4096]; glGetShaderInfoLog(s,sizeof(log),nullptr,log);
        std::fprintf(stderr,"Shader error in %s:\n%s\n",name,log); std::exit(1); }
    return s;
}
static void createPrograms(){
    for(const ShaderDef& d : kShaders){
        GLuint vs=compileShader(GL_VERTEX_SHADER, d.name, {kVertexSrc});
        GLuint fs=compileShader(GL_FRAGMENT_SHADER, d.name, {kFragCommon, d.glsl, kFragMain});
        GLuint p=glCreateProgram();
        glAttachShader(p,vs); glAttachShader(p,fs); glLinkProgram(p);
        glDeleteShader(vs); glDeleteShader(fs);
        GLint ok; glGetProgramiv(p,GL_LINK_STATUS,&ok);
        if(!ok){ char log[4096]; glGetProgramInfoLog(p,sizeof(log),nullptr,log);
            std::fprintf(stderr,"Link error in %s:\n%s\n",d.name,log); std::exit(1); }
        programs.push_back(p);
    }
}

// ---------------- scene rendering ----------------
static Mesh* groundMesh=nullptr;
static GLuint sceneFbo=0, sceneColor=0, sceneDepth=0;

// The scene is drawn off-screen so refractive shapes can read what is behind
// them; grabColor/grabDepth hold the copy they read.
static void ensureTargets(int w, int h){
    static int curW=0, curH=0;
    if(w==curW && h==curH) return;
    curW=w; curH=h;
    if(!sceneFbo){
        glGenFramebuffers(1,&sceneFbo);
        for(GLuint* t : {&sceneColor,&sceneDepth,&grabColor,&grabDepth}) glGenTextures(1,t);
    }
    for(GLuint t : {sceneColor,sceneDepth,grabColor,grabDepth}){
        bool depth = t==sceneDepth || t==grabDepth;
        glBindTexture(GL_TEXTURE_2D,t);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER, depth ? GL_NEAREST : GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,
                        depth ? GL_NEAREST : (t==grabColor ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR));
        if(depth) glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,w,h,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
        else      glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        if(t==grabColor) glGenerateMipmap(GL_TEXTURE_2D);
    }
    glBindTexture(GL_TEXTURE_2D,0);
    glBindFramebuffer(GL_FRAMEBUFFER,sceneFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,sceneColor,0);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,sceneDepth,0);
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){
        std::fprintf(stderr,"Off-screen framebuffer is incomplete\n"); std::exit(1); }
}
static void grabScene(const Frame& f, bool needMips){
    glBindTexture(GL_TEXTURE_2D,grabDepth); glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,0,0,f.w,f.h);
    glBindTexture(GL_TEXTURE_2D,grabColor); glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,0,0,f.w,f.h);
    if(needMips) glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D,0);
}
static void drawShape(const Frame& f, const Shape& s){
    s.mesh->draw(f, s.model(), s.color, s.texture, s.mat, s.kind);
}
// Draws the whole scene into the window's framebuffer (w x h pixels).
static void renderScene(int w, int h, float time, int highlighted){
    w=std::max(w,1); h=std::max(h,1); // minimised window
    const int outW=w, outH=h;
    if(supersample){ w*=2; h*=2; }
    Frame f; f.w=w; f.h=h; f.time=time;
    f.eye={ (float)(std::cos(camPitch)*std::cos(camYaw)*camDist), (float)(std::sin(camPitch)*camDist),
            (float)(std::cos(camPitch)*std::sin(camYaw)*camDist) };
    f.view=Mat4::lookAt(f.eye, {0,0,0}, {0,1,0});
    f.proj=Mat4::perspective(45, (float)w/h, NEAR_Z, FAR_Z);

    ensureTargets(w,h);
    glBindFramebuffer(GL_FRAMEBUFFER,sceneFbo);
    glViewport(0,0,w,h);
    glEnable(GL_DEPTH_TEST);
    glClearColor(kBackground.x,kBackground.y,kBackground.z,1.f);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);

    // 1. Opaque things.
    groundMesh->draw(f, Mat4::identity(), kGroundColor, 0, Material{}, 0, true);
    for(auto& l : lights) // visible marker at each enabled light's position
        if(l.enabled && showLightMarkers) meshes[1]->draw(f, Mat4::multiply(Mat4::translation(l.pos), Mat4::scaling(0.22f)), l.color);
    std::vector<const Shape*> later;
    for(auto& s : shapes){
        if(s.mat.tracesScene() || s.mat.blended()) later.push_back(&s);
        else drawShape(f,s);
    }

    // 2. See-through and mirror shapes, far to near, so each one shows those behind it.
    auto dist2=[&](const Shape* s){ Vec3 d=s->pos-f.eye; return dot(d,d); };
    std::stable_sort(later.begin(), later.end(), [&](const Shape* a, const Shape* b){ return dist2(a)>dist2(b); });
    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    for(const Shape* s : later){
        if(s->mat.blended()){ glEnable(GL_BLEND); glDepthMask(GL_FALSE); }
        if(s->mat.tracesScene()){
            // The shader follows the ray through the far side itself.
            grabScene(f, s->mat.roughness>0);
            if(!kShaders[s->mat.shader].cutout){ glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
            drawShape(f,*s);
        } else {
            glEnable(GL_CULL_FACE);
            glCullFace(GL_FRONT); drawShape(f,*s); // inside first
            glCullFace(GL_BACK);  drawShape(f,*s);
        }
        glDisable(GL_CULL_FACE); glDisable(GL_BLEND); glDepthMask(GL_TRUE);
    }

    // 3. Selection wireframe, last so refraction never picks it up.
    if(showWireframe && highlighted>=0 && highlighted<(int)shapes.size()){
        const Shape& s=shapes[highlighted];
        glDepthFunc(GL_LEQUAL);
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        s.mesh->draw(f, s.model(), {1,1,1});
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glDepthFunc(GL_LESS);
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER,sceneFbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
    glBlitFramebuffer(0,0,w,h,0,0,outW,outH,GL_COLOR_BUFFER_BIT, supersample ? GL_LINEAR : GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glViewport(0,0,outW,outH);
}

static void switchPrimitive(int kind){
    if(selected < 0 || selected >= (int)shapes.size()) return;
    if(shapes[selected].kind == kind) return;
    shapes[selected].kind = kind;
    shapes[selected].mesh = meshes[kind];
    shapes[selected].name = kNames[kind];
    std::printf("Switched selected shape to %s (position/rotation/color kept)\n", kNames[kind]);
}
static void deleteSelected(){
    if(selected < 0 || selected >= (int)shapes.size()) return;
    std::printf("Removed %s\n", shapes[selected].name);
    shapes.erase(shapes.begin()+selected); selected = -1;
}
static void duplicateSelected(){
    if(selected < 0 || selected >= (int)shapes.size()) return;
    Shape copy = shapes[selected];
    copy.pos.x += 1.2f; copy.pos.z += 1.2f;
    shapes.push_back(copy); selected = (int)shapes.size()-1;
    std::printf("Duplicated %s\n", copy.name);
}
static void setTexture(int textureId){
    if(selected < 0 || selected >= (int)shapes.size()) return;
    shapes[selected].texture = textureId;
    std::printf("Selected shape texture: %s\n", kTextureNames[textureId]);
}
static void applyTextureToAll(int textureId){
    for(auto& s : shapes) s.texture = textureId;
    std::printf("Applied %s to all %d shapes\n", kTextureNames[textureId], (int)shapes.size());
}
static void applyPreset(Shape& s, const Preset& p){
    s.mat = p.mat;
    if(p.setsColor){ s.color = p.color; s.texture = 0; }
}
static void spawn(int kind){
    std::uniform_real_distribution<float> xy(-3.2f, 3.2f), hue(0.f, 1.f);
    float h=hue(rng);
    // HSV -> RGB
    float c=1.f, x=1.f-std::fabs(std::fmod(h*6,2)-1), m=0;
    Vec3 col;
    int sector=(int)(h*6)%6;
    switch(sector){ case 0: col={c,x,m}; break; case 1: col={x,c,m}; break;
      case 2: col={m,c,x}; break; case 3: col={m,x,c}; break;
      case 4: col={x,m,c}; break; default: col={c,m,x}; break; }
    std::uniform_int_distribution<int> texDist(1, 5); // spawn with a random real texture
    Shape s{ meshes[kind], kNames[kind], kind, texDist(rng), {xy(rng), 0.f, xy(rng)}, col, 0, 0, 1.f, {} };
    shapes.push_back(s); selected=(int)shapes.size()-1;
    std::printf("Spawned %s at (%.1f, %.1f) — selected. Drag it to rotate.\n",
                s.name, s.pos.x, s.pos.z);
}
static void pick(double mx, double my){
    // Project each shape center; select nearest to the cursor (within 70px).
    int w,h; glfwGetWindowSize(window,&w,&h);
    float aspect=(float)w/h;
    Mat4 proj=Mat4::perspective(45, aspect, 0.1f, 100.f);
    float yaw=camYaw, pitch=camPitch;
    Vec3 eye{ (float)(std::cos(pitch)*std::cos(yaw)*camDist), (float)(std::sin(pitch)*camDist),
              (float)(std::cos(pitch)*std::sin(yaw)*camDist) };
    Mat4 view=Mat4::lookAt(eye, {0,0,0}, {0,1,0});
    Mat4 pv=Mat4::multiply(proj, view);
    selected=-1; float best=70.f;
    for(int i=0;i<(int)shapes.size();i++){
        auto v=pv.transform({shapes[i].pos.x, shapes[i].pos.y, shapes[i].pos.z, 1.f});
        if(v.w<=0) continue;
        float sx=(v.x/v.w*0.5f+0.5f)*w, sy=(1.f-(v.y/v.w*0.5f+0.5f))*h;
        float d=std::hypot(sx-mx, sy-my);
        if(d<best){ best=d; selected=i; }
    }
}
static void keyCallback(GLFWwindow* w, int key, int scancode, int action, int mods){
    ImGui_ImplGlfw_KeyCallback(w, key, scancode, action, mods);
    if(action!=GLFW_PRESS || ImGui::GetIO().WantCaptureKeyboard) return;
    if(key>=GLFW_KEY_1 && key<=GLFW_KEY_5) spawn(key-GLFW_KEY_1);
    else if(key==GLFW_KEY_DELETE || key==GLFW_KEY_BACKSPACE) deleteSelected();
    else if(key==GLFW_KEY_C){ shapes.clear(); selected=-1; std::printf("Cleared all shapes.\n"); }
    else if(key==GLFW_KEY_R){ camYaw=0.8; camPitch=0.45; camDist=8.0; }
    else if(key==GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(w, true);
}
static void mouseButtonCallback(GLFWwindow* w, int button, int action, int mods){
    ImGui_ImplGlfw_MouseButtonCallback(w, button, action, mods);
    if(ImGui::GetIO().WantCaptureMouse) return;
    if(button==GLFW_MOUSE_BUTTON_LEFT && action==GLFW_PRESS){
        glfwGetCursorPos(w,&lastX,&lastY);
        pick(lastX,lastY);
        draggingShape = selected>=0;
        draggingCamera = !draggingShape;
    } else if(button==GLFW_MOUSE_BUTTON_LEFT && action==GLFW_RELEASE){
        draggingShape=draggingCamera=false;
    } else if(button==GLFW_MOUSE_BUTTON_RIGHT){
        if(action==GLFW_PRESS){ glfwGetCursorPos(w,&lastX,&lastY); draggingCamera=true; }
        else draggingCamera=false;
    }
}
static void cursorCallback(GLFWwindow* w, double x, double y){
    ImGui_ImplGlfw_CursorPosCallback(w, x, y);
    if(ImGui::GetIO().WantCaptureMouse){ lastX=x; lastY=y; return; }
    double dx=x-lastX, dy=y-lastY; lastX=x; lastY=y;
    if(draggingShape && selected>=0){
        shapes[selected].rotY += dx*0.012f;
        shapes[selected].rotX += dy*0.012f;
        shapes[selected].rotX = std::clamp(shapes[selected].rotX, -1.4f, 1.4f);
    } else if(draggingCamera){
        camYaw += dx*0.01; camPitch = std::clamp(camPitch + dy*0.01, 0.05, 1.45);
    }
}
static void scrollCallback(GLFWwindow* w, double xoff, double yoff){
    ImGui_ImplGlfw_ScrollCallback(w, xoff, yoff);
    if(ImGui::GetIO().WantCaptureMouse) return;
    camDist = std::clamp(camDist - yoff*0.7, 3.0, 20.0);
}

// ---------------- ImGui panel ----------------
static void drawMaterialUI(Shape& s){
    Material& m = s.mat;
    if(ImGui::BeginCombo("Preset", "Choose...")){
        for(auto& p : presets()) if(ImGui::Selectable(p.name)) applyPreset(s, p);
        ImGui::EndCombo();
    }
    if(ImGui::BeginCombo("Shader", kShaders[m.shader].name)){
        for(int i=0;i<kNumShaders;i++){
            if(ImGui::Selectable(kShaders[i].name, i==m.shader)) m = withShader(m, i);
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kShaders[i].hint);
            if(i==m.shader) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    const ShaderDef& d = kShaders[m.shader];
    ImGui::TextDisabled("%s", d.hint);
    if(d.scaleLabel) ImGui::SliderFloat(d.scaleLabel, &m.effectScale, 0.2f, 6.f, "%.2f");
    if(d.strengthLabel) ImGui::SliderFloat(d.strengthLabel, &m.strength, 0.f, d.cutout ? 1.f : 3.f, "%.2f");
    if(d.animated) ImGui::SliderFloat("Speed", &m.speed, 0.f, 4.f, "%.2f");
    if(d.usesColor2) ImGui::ColorEdit3("Second color", &m.color2.x);

    ImGui::SeparatorText("Transparency & refraction");
    ImGui::SliderFloat("Opacity", &m.opacity, 0.f, 1.f, "%.2f");
    ImGui::SliderFloat("Transmission", &m.transmission, 0.f, 1.f, "%.2f");
    if(ImGui::IsItemHovered()) ImGui::SetTooltip("How much light refracts through the body (glass = 1)");
    ImGui::BeginDisabled(m.transmission <= 0);
    ImGui::SliderFloat("Refraction", &m.ior, 1.f, 2.5f, "%.2f");
    if(ImGui::IsItemHovered()) ImGui::SetTooltip("Index of refraction: air 1.0, water 1.33, glass 1.5, diamond 2.42");
    ImGui::SliderFloat("Dispersion", &m.dispersion, 0.f, 1.f, "%.2f");
    ImGui::SliderFloat("Tint depth", &m.density, 0.f, 6.f, "%.2f");
    ImGui::EndDisabled();
    ImGui::SliderFloat("Reflectivity", &m.reflectivity, 0.f, 1.f, "%.2f");
    ImGui::BeginDisabled(!m.tracesScene());
    ImGui::SliderFloat("Roughness", &m.roughness, 0.f, 1.f, "%.2f");
    ImGui::EndDisabled();
    if(ImGui::Button("Apply this material to all")){
        Material copy = m;
        for(auto& o : shapes) o.mat = copy;
    }
}
static void drawUI(){
    static bool first = true;
    if(first){ first = false;
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(340, 0), ImGuiCond_FirstUseEver);
    }
    ImGui::Begin("3D Shapes");
    ImGui::Text("Spawn a primitive:");
    float bw = (ImGui::GetContentRegionAvail().x - 4*8) / 5; // 8px = default ItemSpacing.x between SameLine buttons
    for(int i=0;i<5;i++){
        ImGui::PushID(i);
        if(ImGui::Button(kNames[i], ImVec2(bw, 0))) spawn(i);
        ImGui::PopID();
        if(i<4) ImGui::SameLine();
    }
    ImGui::Separator();

    if(selected>=0 && selected<(int)shapes.size()){
        Shape& s = shapes[selected];
        ImGui::Text("Selected: %s  (#%d)", s.name, selected);
        ImGui::Text("Switch primitive (keeps position / rotation / color):");
        // Dropdown — changing it swaps the mesh in place.
        if(ImGui::BeginCombo("Primitive", kNames[s.kind])){
            for(int i=0;i<5;i++){
                bool isCurrent = (s.kind==i);
                if(ImGui::Selectable(kNames[i], isCurrent))
                    switchPrimitive(i);
                if(isCurrent) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        // Same switch as buttons, current one highlighted.
        bw = (ImGui::GetContentRegionAvail().x - 4*8) / 5;
        for(int i=0;i<5;i++){
            if(i==s.kind) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f,0.55f,0.95f,1.f));
            ImGui::PushID(100+i);
            if(ImGui::Button(kNames[i], ImVec2(bw, 0))) switchPrimitive(i);
            ImGui::PopID();
            if(i==s.kind) ImGui::PopStyleColor();
            if(i<4) ImGui::SameLine();
        }
        ImGui::Separator();
        ImGui::Text("Texture (tints the shape's color):");
        if(ImGui::BeginCombo("Texture", kTextureNames[s.texture])){
            for(int i=0;i<6;i++){
                bool isCurrent = (s.texture==i);
                if(ImGui::Selectable(kTextureNames[i], isCurrent)) setTexture(i);
                if(isCurrent) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        if(ImGui::Button("Apply this texture to all")) applyTextureToAll(s.texture);
        if(ImGui::CollapsingHeader("Material", ImGuiTreeNodeFlags_DefaultOpen)) drawMaterialUI(s);
        ImGui::Separator();
        ImGui::SliderFloat("Position X", &s.pos.x, -4.f, 4.f, "%.2f");
        ImGui::SliderFloat("Position Y", &s.pos.y, -2.f, 3.f, "%.2f");
        ImGui::SliderFloat("Position Z", &s.pos.z, -4.f, 4.f, "%.2f");
        ImGui::SliderFloat("Rotation X", &s.rotX, -1.4f, 1.4f, "%.2f rad");
        ImGui::SliderFloat("Rotation Y", &s.rotY, -3.14159f, 3.14159f, "%.2f rad");
        ImGui::SliderFloat("Scale", &s.scale, 0.3f, 2.5f, "%.2f");
        float col[3] = {s.color.x, s.color.y, s.color.z};
        if(ImGui::ColorEdit3("Color", col)) s.color = {col[0], col[1], col[2]};
        if(ImGui::Button("Duplicate")) duplicateSelected();
        ImGui::SameLine();
        if(ImGui::Button("Delete selected")) deleteSelected();
    } else {
        ImGui::TextDisabled("No shape selected.");
        ImGui::TextWrapped("Press 1-5 / a button above, or click a shape in the 3D view.");
    }
    ImGui::Separator();

    ImGui::Text("All shapes (%d):", (int)shapes.size());
    if(ImGui::BeginListBox("##shapes", ImVec2(-1, 120))){
        for(int i=0;i<(int)shapes.size();i++){
            char label[64];
            std::snprintf(label, sizeof(label), "%d: %s", i, shapes[i].name);
            if(ImGui::Selectable(label, i==selected)) selected = i;
        }
        ImGui::EndListBox();
    }
    if(ImGui::Button("Clear all")){ shapes.clear(); selected=-1; }
    ImGui::Separator();
    ImGui::Text("Lights (%d / %d):", (int)lights.size(), MAX_LIGHTS);
    if(ImGui::BeginListBox("##lights", ImVec2(-1, 80))){
        for(int i=0;i<(int)lights.size();i++){
            char label[80];
            std::snprintf(label, sizeof(label), "%d: %s (%s)", i,
                          lights[i].enabled ? "On" : "Off",
                          lights[i].intensity>=0.99f && lights[i].intensity<1.01f ? "key" : "fill");
            if(ImGui::Selectable(label, i==selectedLight)) selectedLight = i;
        }
        ImGui::EndListBox();
    }
    if(ImGui::Button("Add light") && (int)lights.size() < MAX_LIGHTS){
        Light l; l.pos = { (float)(lights.size()*2.5 - 2.5), 4.f, -3.f };
        l.color = {1, 0.85f, 0.6f}; l.intensity = 0.8f;
        lights.push_back(l); selectedLight = (int)lights.size()-1;
    }
    ImGui::SameLine();
    if(ImGui::Button("Remove selected light") && !lights.empty()
       && selectedLight>=0 && selectedLight<(int)lights.size()){
        lights.erase(lights.begin()+selectedLight);
        selectedLight = std::clamp(selectedLight, 0, (int)lights.size()-1);
    }
    ImGui::SameLine();
    if(ImGui::Button("Reset lights")) resetLights();
    if(!lights.empty() && selectedLight>=0 && selectedLight<(int)lights.size()){
        Light& l = lights[selectedLight];
        ImGui::PushID("light"); // labels below repeat the shape sliders'
        ImGui::Text("Light #%d", selectedLight);
        ImGui::Checkbox("Enabled", &l.enabled);
        ImGui::SliderFloat("Intensity", &l.intensity, 0.f, 3.f, "%.2f");
        ImGui::SliderFloat("Position X", &l.pos.x, -8.f, 8.f, "%.2f");
        ImGui::SliderFloat("Position Y", &l.pos.y, -2.f, 8.f, "%.2f");
        ImGui::SliderFloat("Position Z", &l.pos.z, -8.f, 8.f, "%.2f");
        float lc[3] = {l.color.x, l.color.y, l.color.z};
        if(ImGui::ColorEdit3("Light color", lc)) l.color = {lc[0], lc[1], lc[2]};
        ImGui::PopID();
    } else {
        ImGui::TextDisabled("No lights. Add one or reset.");
    }
    ImGui::Separator();

    ImGui::Text("View");
    ImGui::Checkbox("Animate", &animate); ImGui::SameLine();
    ImGui::Checkbox("Checker floor", &groundChecker); ImGui::SameLine();
    ImGui::Checkbox("Wireframe", &showWireframe);
    ImGui::Checkbox("Smooth edges (2x)", &supersample); ImGui::SameLine();
    ImGui::Checkbox("Light markers", &showLightMarkers);
    ImGui::Separator();

    ImGui::Text("Camera");
    if(ImGui::Button("Reset camera")){ camYaw=0.8; camPitch=0.45; camDist=8.0; }
    double dmin=3.0, dmax=20.0;
    ImGui::SliderScalar("Distance", ImGuiDataType_Double, &camDist, &dmin, &dmax, "%.1f");
    double pmin=0.05, pmax=1.45;
    ImGui::SliderScalar("Pitch", ImGuiDataType_Double, &camPitch, &pmin, &pmax, "%.2f");
    double ymin=-3.14159, ymax=3.14159;
    ImGui::SliderScalar("Yaw", ImGuiDataType_Double, &camYaw, &ymin, &ymax, "%.2f");
    ImGui::Separator();
    ImGui::TextDisabled("Drag a shape to rotate it.\nDrag empty space / right-drag to orbit.\nWheel: zoom  |  Del: delete  |  C: clear  |  R: reset");
    ImGui::End();
}

// ---------------- demo screenshot scene ----------------
// ./shapes --screenshot screenshot.bmp
// Spawns a curated scene (all primitives, all textures, 3 lights),
// renders one frame and writes it as a 24-bit BMP (convert with `sips`).
static void buildDemoScene(){
    lights.clear();
    lights.push_back(Light{{5, 6, 4},   {1, 1, 1},          2.0f, true}); // white key
    lights.push_back(Light{{-6, 3.5f, -3}, {1.0f, 0.6f, 0.25f}, 1.6f, true}); // warm orange
    lights.push_back(Light{{-3, 3, 5},  {0.3f, 0.6f, 1.0f},  1.4f, true}); // blue fill
    selectedLight = 0;
    shapes.clear(); selected = -1;
    static const Vec3 colors[5] = {{1,0.35f,0.3f},{0.35f,0.8f,1.0f},{1.0f,0.85f,0.3f},{0.5f,1.0f,0.45f},{0.85f,0.45f,1.0f}};
    int n = 0;
    for(int row=0; row<3; row++){
        for(int col=0; col<5; col++){
            Shape s;
            s.kind = (row*5+col) % 5;
            s.mesh = meshes[s.kind]; s.name = kNames[s.kind];
            s.texture = 1 + ((row*5+col) % 5); // cycle all 5 real textures
            s.pos = { -4.2f + col*2.1f, 0.15f, -2.6f + row*2.6f };
            s.color = colors[n % 5];
            s.rotX = 0.25f * ((n % 3) - 1);
            s.rotY = 0.5f * (n % 4) - 0.75f;
            s.scale = 1.0f + 0.15f * (n % 2);
            shapes.push_back(s); n++;
        }
    }
    selected = 0;
}
// ./shapes --materials-screenshot materials.bmp
// Every shader (two back rows) and every preset (two front rows).
static void buildMaterialScene(){
    buildDemoScene();
    shapes.clear(); selected = -1;
    groundChecker = true;
    static const Vec3 colors[5] = {{1,0.35f,0.3f},{0.35f,0.8f,1.0f},{1.0f,0.85f,0.3f},{0.5f,1.0f,0.45f},{0.85f,0.45f,1.0f}};
    auto add = [&](int kind, float x, float y, float z, Vec3 color){
        Shape s{ meshes[kind], kNames[kind], kind, 0, {x, y, z}, color, 0.2f, 0.5f, 1.15f, {} };
        shapes.push_back(s);
        return &shapes.back();
    };
    for(int i=0;i<kNumShaders;i++){
        int row = i/6, col = i%6;
        static const int kinds[12] = {1,4,1,0,2,3, 3,1,1,0,0,1};
        add(kinds[i%12], -4.5f + col*1.8f, 0.6f - row*0.35f, -4.6f + row*2.3f, colors[i%5])->mat = withShader(Material{}, i);
    }
    int n = (int)presets().size();
    for(int i=0;i<n;i++){
        int row = i/5, col = i%5;
        static const int kinds[10] = {0,3,1,4,0, 2,0,1,1,3};
        applyPreset(*add(kinds[i%10], -3.8f + col*1.9f, -0.2f, 0.6f + row*2.2f, colors[i%5]), presets()[i]);
    }
}
// ./shapes --showcase <glass|originals|metals|mixed> out.bmp
// Composed scenes for the README. Also sets the camera.
static bool buildShowcase(const std::string& name){
    shapes.clear(); selected = -1; lights.clear(); selectedLight = 0;
    groundChecker = true; showLightMarkers = false;
    // Rests a shape on the floor (y = -1), or `lift` above it.
    auto put = [](int kind, float x, float z, float scale, Vec3 color, Material m,
                  float rotY=0, int texture=0, float lift=0, float rotX=0){
        float halfHeight = (kind==1 || kind==2) ? 0.6f : 0.5f;
        shapes.push_back(Shape{ meshes[kind], kNames[kind], kind, texture,
            {x, -1.f + halfHeight*scale + lift, z}, color, rotX, rotY, scale, m });
    };
    auto shader = [](const char* n){ return withShader(Material{}, shaderByName(n)); };
    enum { CUBE, SPHERE, CONE, CYLINDER, PYRAMID };
    camYaw = PI/2 + 0.2; // slightly off-axis so the floor pattern runs diagonally
    if(name == "glass"){
        lights = { {{4,6,5},{1,0.96f,0.9f},2.2f,true}, {{-6,4,1},{0.45f,0.65f,1},1.8f,true}, {{2,4,-6},{1,0.5f,0.35f},1.8f,true} };
        camPitch = 0.38; camDist = 7.6;
        put(CUBE,    -3.4f,-3.2f, 1.7f, {1,0.45f,0.35f},   Material{}, 0.5f, 2);
        put(CONE,    -1.2f,-3.6f, 1.7f, {1.0f,0.75f,0.2f}, Material{});
        put(SPHERE,   1.1f,-3.4f, 1.6f, {0.25f,0.75f,1},   Material{});
        put(CYLINDER, 3.4f,-3.3f, 1.8f, {1,0.35f,0.75f},   Material{});
        put(SPHERE,   0.0f, 0.5f, 2.1f, {1,1,1},           glass(1.5f));
        put(CUBE,    -2.4f, 0.5f, 1.4f, {1,1,1},           glass(2.42f,0,0.7f), 0.55f);
        put(PYRAMID,  2.3f, 0.4f, 1.7f, {0.25f,0.95f,0.6f}, glass(1.5f,0,0,0.9f), 0.5f);
        put(CYLINDER,-1.1f, 2.1f, 0.9f, {0.45f,0.85f,1},   glass(1.33f,0,0,0.8f));
        put(CUBE,     1.55f,2.2f, 0.85f,{1,0.7f,0.85f},    glass(1.45f,0.6f,0,0.5f), 0.4f);
        put(SPHERE,  -1.5f,-0.8f, 0.9f, {1,1,1},           glass(1.02f,0,0,0,"Oil Film"), 0, 0, 2.1f);
        put(SPHERE,   1.6f,-0.6f, 0.65f,{1,1,1},           glass(1.02f,0,0,0,"Oil Film"), 0, 0, 2.3f);
    } else if(name == "originals"){
        lights = { {{4,6,5},{1,0.95f,0.9f},1.4f,true}, {{-6,4,2},{0.4f,0.6f,1},1.6f,true}, {{0,5,-6},{0.8f,0.4f,1},1.8f,true} };
        camPitch = 0.40; camDist = 6.9; camYaw = PI/2 + 0.06;
        Material neb = shader("Nebula"); neb.strength = 1.1f;
        Material emb = shader("Ember Dissolve"); emb.strength = 0.42f;
        Material holo = shader("Hologram"); holo.strength = 1.3f;
        Material circ = shader("Circuit"); circ.effectScale = 0.7f; circ.strength = 1.4f;
        put(CYLINDER,-1.9f,-1.9f, 1.8f, {0.3f,0.9f,1},     holo);
        put(CUBE,     0.9f,-1.9f, 1.8f, {1,0.35f,0.6f},    neb, 0.65f);
        put(CUBE,     3.7f,-1.7f, 1.7f, {0.2f,0.35f,0.45f}, circ, 0.45f);
        put(SPHERE,  -2.7f, 0.9f, 1.4f, {1,0.5f,0.3f},     shader("Lava"));
        put(SPHERE,  -0.3f, 1.2f, 1.3f, {0.6f,0.6f,0.8f},  shader("Oil Film"));
        put(SPHERE,   2.0f, 1.0f, 1.4f, {0.3f,0.6f,0.8f},  emb);
    } else if(name == "metals"){
        lights = { {{4,6,5},{1,0.96f,0.9f},2.4f,true}, {{-6,5,3},{0.5f,0.7f,1},2.0f,true}, {{-2,5,-6},{1,0.55f,0.3f},2.0f,true} };
        camPitch = 0.38; camDist = 7.4;
        put(CUBE,    -3.1f,-2.4f, 1.6f, {0.9f,0.9f,0.88f}, shader("Marble"), 0.5f);
        put(CONE,     3.1f,-2.4f, 1.7f, {1,0.3f,0.25f},    Material{});
        put(PYRAMID, -1.2f,-3.0f, 1.8f, {0.3f,0.8f,1},     shader("Toon"), 0.6f);
        put(CYLINDER, 1.2f,-3.0f, 1.7f, {0.5f,0.9f,0.4f},  Material{});
        put(SPHERE,   0.0f, 0.0f, 2.2f, {0.92f,0.94f,0.96f}, metal(0.95f,0.02f));
        put(SPHERE,  -2.3f, 0.6f, 1.4f, {1,0.74f,0.3f},    metal(0.92f,0.12f));
        put(SPHERE,   2.3f, 0.6f, 1.4f, {0.98f,0.52f,0.38f}, metal(0.9f,0.3f));
        put(CUBE,    -1.1f, 1.9f, 0.8f, {1,0.74f,0.3f},    metal(0.9f,0.05f), 0.6f);
        put(CONE,     1.3f, 2.1f, 0.8f, {0.6f,0.75f,1},    metal(0.9f,0.1f));
    } else if(name == "mixed"){ // surface shaders combined with refraction
        lights = { {{4,6,5},{1,0.96f,0.9f},1.8f,true}, {{-6,4,2},{0.45f,0.6f,1},1.8f,true}, {{1,4,-6},{1,0.45f,0.6f},1.8f,true} };
        camPitch = 0.38; camDist = 7.3;
        auto clear = [&](const char* n, float ior, float density, float amount=1){
            Material m = shader(n); m.transmission = amount; m.ior = ior; m.density = density; return m; };
        Material circ = clear("Circuit",1.5f,0.35f); circ.effectScale = 0.7f; circ.strength = 1.4f;
        Material rim = clear("Rim Glow",1.5f,0.9f); rim.color2 = {0.7f,0.35f,1};
        Material emb = clear("Ember Dissolve",1.2f,0.8f); emb.strength = 0.4f;
        put(CONE,    -2.9f,-2.8f, 1.6f, {1,0.7f,0.2f},     Material{});
        put(CUBE,     0.0f,-3.2f, 1.6f, {0.3f,0.7f,1},     Material{}, 0.5f);
        put(CYLINDER, 2.9f,-2.8f, 1.6f, {1,0.35f,0.45f},   Material{});
        put(SPHERE,   0.0f, 0.4f, 2.0f, {0.4f,1,0.8f},     circ);
        put(SPHERE,  -2.4f, 0.5f, 1.5f, {1,0.6f,0.35f},    clear("Lava",1.4f,0.6f));
        put(CUBE,     2.4f, 0.4f, 1.4f, {0.75f,0.5f,1},    rim, 0.25f);
        put(PYRAMID, -1.0f, 1.9f, 0.95f,{1,1,1},           clear("Oil Film",1.4f,0), 0.4f);
        put(SPHERE,   1.4f, 2.2f, 0.8f, {0.4f,0.7f,1},     emb);
    } else return false;
    return true;
}
static bool writeBMP(const char* path, int w, int h, const unsigned char* rgb){
    // rgb is glReadPixels output: rows bottom-to-top, RGB triplets.
    std::ofstream out(path, std::ios::binary);
    if(!out) return false;
    int rowSize = (w*3 + 3) & ~3;
    uint32_t dataSize = (uint32_t)rowSize * h;
    uint32_t fileSize = 54 + dataSize;
    unsigned char hdr[54] = {};
    hdr[0]='B'; hdr[1]='M';
    std::memcpy(hdr+2, &fileSize, 4);
    uint32_t off = 54; std::memcpy(hdr+10, &off, 4);
    uint32_t dib = 40; std::memcpy(hdr+14, &dib, 4);
    std::memcpy(hdr+18, &w, 4);
    std::memcpy(hdr+22, &h, 4);
    uint16_t planes=1, bpp=24; std::memcpy(hdr+26,&planes,2); std::memcpy(hdr+28,&bpp,2);
    std::memcpy(hdr+34, &dataSize, 4);
    out.write((const char*)hdr, 54);
    std::vector<unsigned char> row(rowSize, 0);
    for(int y=0; y<h; y++){
        const unsigned char* src = rgb + (size_t)y*w*3;
        for(int x=0; x<w; x++){ row[x*3]=src[x*3+2]; row[x*3+1]=src[x*3+1]; row[x*3+2]=src[x*3]; } // BMP is BGR
        out.write((const char*)row.data(), rowSize);
    }
    return out.good();
}

int main(int argc, char** argv){
    bool demoGui = argc >= 3 && std::string(argv[1]) == "--gui-screenshot";
    bool demoMaterials = argc >= 3 && std::string(argv[1]) == "--materials-screenshot";
    bool demo = (argc >= 3 && std::string(argv[1]) == "--screenshot") || demoGui || demoMaterials;
    bool showcase = argc >= 4 && std::string(argv[1]) == "--showcase";
    demo = demo || showcase;
    const char* demoPath = demo ? argv[showcase ? 3 : 2] : "";
    if(!glfwInit()){ std::fprintf(stderr,"GLFW init failed\n"); return 1; }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE); // macOS gives no core profile without it
#endif
    window=glfwCreateWindow(showcase ? 1600 : (demo ? 1280 : 1100), showcase ? 900 : demoGui ? 1000 : (demo ? 800 : 700),
        "3D Shapes - keys 1-5 spawn, drag to rotate",nullptr,nullptr);
    if(!window){ std::fprintf(stderr,"Window creation failed (no display?)\n"); glfwTerminate(); return 1; }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    if(!loadGL()){ glfwTerminate(); return 1; }
    glfwSetKeyCallback(window,keyCallback);
    glfwSetMouseButtonCallback(window,mouseButtonCallback);
    glfwSetCursorPosCallback(window,cursorCallback);
    glfwSetScrollCallback(window,scrollCallback);
    // ImGui init AFTER our GLFW callbacks so it chains onto them.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui_ImplGlfw_InitForOpenGL(window, false); // we forward events from our own callbacks
    ImGui_ImplOpenGL3_Init("#version 330");
    createPrograms();
    { int winW, winH, fbW, fbH; // HiDPI screens are already dense enough
      glfwGetWindowSize(window,&winW,&winH); glfwGetFramebufferSize(window,&fbW,&fbH);
      if(fbW > winW) supersample = false; }

    Mesh cube=makeCube(), sphere=makeSphere(), cone=makeCone(),
         cylinder=makeCylinder(), pyramid=makePyramid(), ground=makeGround();
    Mesh* owned[5]={&cube,&sphere,&cone,&cylinder,&pyramid};
    for(int i=0;i<5;i++){ orientOutward(*owned[i]); owned[i]->upload(); }
    meshes[0]=&cube; meshes[1]=&sphere; meshes[2]=&cone; meshes[3]=&cylinder; meshes[4]=&pyramid;
    ground.upload(); groundMesh=&ground;
    createTextures();
    resetLights();

    if(demo){
        buildDemoScene();
        camYaw = 0.6; camPitch = 0.60; camDist = 14.0;
        if(showcase && !buildShowcase(argv[2])){
            std::fprintf(stderr,"Unknown showcase '%s' (use glass, originals, metals or mixed)\n", argv[2]);
            glfwTerminate(); return 1;
        }
        if(demoMaterials){ buildMaterialScene(); camYaw = PI/2; camPitch = 0.62; camDist = 12.5; }
        if(demoGui){
            // Warmup frames: the panel auto-sizes on the 2nd frame, so a
            // single NewFrame leaves it at title-bar height (35px).
            for(int warm=0; warm<3; warm++){
                ImGui_ImplOpenGL3_NewFrame();
                ImGui_ImplGlfw_NewFrame();
                ImGui::NewFrame();
                drawUI();
                ImGui::Render();
                ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                glfwSwapBuffers(window);
            }
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            drawUI();
        }
        int w, h; glfwGetFramebufferSize(window, &w, &h);
        renderScene(w, h, 2.5f, -1);
        if(demoGui){
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        }
        std::vector<unsigned char> pixels((size_t)w * h * 3);
        glPixelStorei(GL_PACK_ALIGNMENT, 1); // rows are tightly packed
        glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, pixels.data()); // must be before swap
        glfwSwapBuffers(window);
        bool ok = writeBMP(demoPath, w, h, pixels.data());
        std::printf("Demo screenshot %s -> %s (%dx%d, %d shapes, %d lights)\n",
                    ok ? "written" : "FAILED", demoPath, w, h, (int)shapes.size(), (int)lights.size());
        ImGui_ImplOpenGL3_Shutdown(); ImGui_ImplGlfw_Shutdown(); ImGui::DestroyContext();
        glfwTerminate();
        return ok ? 0 : 1;
    }

    spawn(0); // one cube so the window isn't empty
    std::printf("Keys 1-5: spawn  |  Left-drag shape: rotate  |  Drag background / right-drag: orbit  |  Wheel: zoom  |  Del: delete  |  C: clear  |  R: reset camera\n");

    float sceneTime=0; double lastTime=glfwGetTime();
    while(!glfwWindowShouldClose(window)){
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        drawUI();
        double now=glfwGetTime();
        if(animate) sceneTime += (float)(now-lastTime);
        lastTime=now;
        int w,h; glfwGetFramebufferSize(window,&w,&h);
        renderScene(w, h, sceneTime, selected);
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwTerminate();
    return 0;
}
