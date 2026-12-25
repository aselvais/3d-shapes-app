// 3D Shapes — spawn primitives, rotate them with the mouse.
// Build:  make        (needs: brew install glfw)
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
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl3.h>
#include <GLFW/glfw3.h>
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
    void draw(GLuint shader, const Mat4& model, const Mat4& view, const Mat4& proj,
              Vec3 color, int textureId=0, bool useTexture=false, Vec3 camPos={0,0,0}){
        glUseProgram(shader);
        glUniformMatrix4fv(glGetUniformLocation(shader,"uModel"),1,GL_FALSE,model.m);
        glUniformMatrix4fv(glGetUniformLocation(shader,"uView"),1,GL_FALSE,view.m);
        glUniformMatrix4fv(glGetUniformLocation(shader,"uProjection"),1,GL_FALSE,proj.m);
        glUniform3f(glGetUniformLocation(shader,"uColor"),color.x,color.y,color.z);
        glUniform3f(glGetUniformLocation(shader,"uCamPos"),camPos.x,camPos.y,camPos.z);
        glUniform1i(glGetUniformLocation(shader,"uUseTexture"), useTexture && textureId>0 ? 1 : 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, textures[textureId]); // [0] is a valid 1x1 dummy, so the sampler is never bound to the unloadable default texture
        glUniform1i(glGetUniformLocation(shader,"uTexture"), 0);
        int n = std::min<int>((int)lights.size(), MAX_LIGHTS);
        glUniform1i(glGetUniformLocation(shader,"uNumLights"), n);
        for(int i=0;i<n;i++){
            char loc[32];
            std::snprintf(loc,sizeof(loc),"uLightPos[%d]",i);
            glUniform3f(glGetUniformLocation(shader,loc),lights[i].pos.x,lights[i].pos.y,lights[i].pos.z);
            std::snprintf(loc,sizeof(loc),"uLightColor[%d]",i);
            glUniform3f(glGetUniformLocation(shader,loc),lights[i].color.x,lights[i].color.y,lights[i].color.z);
            std::snprintf(loc,sizeof(loc),"uLightIntensity[%d]",i);
            glUniform1f(glGetUniformLocation(shader,loc), lights[i].intensity);
            std::snprintf(loc,sizeof(loc),"uLightEnabled[%d]",i);
            glUniform1i(glGetUniformLocation(shader,loc), lights[i].enabled ? 1 : 0);
        }
        glBindVertexArray(vao);
        glDrawElements(GL_TRIANGLES, (GLsizei)idx.size(), GL_UNSIGNED_INT, nullptr);
        glBindVertexArray(0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
};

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
    for(Vec3 p:{corners[0],corners[2],corners[1],corners[3]}){ m.pos.push_back(p); m.norm.push_back({0,-1,0}); }
    m.uv.insert(m.uv.end(),{{0,0},{1,1},{1,0},{0,1}});
    m.idx.insert(m.idx.end(),{base,base+1,base+2, base,base+2,base+3});
    return m;
}
static Mesh makeSphere(int lat=20, int lon=28){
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
static Mesh makeCylinder(int seg=28){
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
static Mesh makeCone(int seg=28){
    Mesh m; float r=0.55f, h=0.6f; Vec3 apex{0,h,0};
    for(int j=0;j<=seg;j++){ // side: base ring + apex, flat-ish normals via cross per tri below
        float t=2*PI*float(j)/seg;
        m.pos.push_back({r*std::cos(t),-h,r*std::sin(t)}); m.norm.push_back({0,0,0});
        m.uv.push_back({float(j)/seg, 0});
        m.pos.push_back(apex); m.norm.push_back({0,0,0});
        m.uv.push_back({float(j)/seg, 1});
    }
    for(int j=0;j<seg;j++){
        int a=j*2, b=a+2;
        Vec3 n=normalize(cross(m.pos[b]-m.pos[a], apex-m.pos[a]));
        m.norm[a]=m.norm[a+1]=m.norm[b]=m.norm[b+1]=n;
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
    quad(m,{-s,-1,-s},{s,-1,-s},{s,-1,s},{-s,-1,s}); // normal gets recomputed as +Y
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

static GLuint compileShader(GLenum type, const char* src){
    GLuint s=glCreateShader(type); glShaderSource(s,1,&src,nullptr); glCompileShader(s);
    GLint ok; glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if(!ok){ char log[4096]; glGetShaderInfoLog(s,sizeof(log),nullptr,log);
        std::fprintf(stderr,"Shader error:\n%s\n",log); std::exit(1); }
    return s;
}
static GLuint makeProgram(){
    const char* vs = R"(
        #version 330 core
        layout(location=0) in vec3 aPos; layout(location=1) in vec3 aNormal; layout(location=2) in vec2 aTexCoord;
        uniform mat4 uModel, uView, uProjection;
        out vec3 vNormal; out vec3 vWorld; out vec2 vTexCoord;
        void main(){
            vec4 w = uModel * vec4(aPos,1.0);
            vWorld = w.xyz;
            vNormal = normalize(mat3(uModel) * aNormal);
            vTexCoord = aTexCoord;
            gl_Position = uProjection * uView * w;
        })";
    const char* fs = R"(
        #version 330 core
        in vec3 vNormal; in vec3 vWorld; in vec2 vTexCoord;
        uniform vec3 uColor;
        uniform vec3 uCamPos;
        uniform int uUseTexture;
        uniform sampler2D uTexture;
        const int MAX_LIGHTS = 4;
        uniform int uNumLights;
        uniform vec3 uLightPos[MAX_LIGHTS];
        uniform vec3 uLightColor[MAX_LIGHTS];
        uniform float uLightIntensity[MAX_LIGHTS];
        uniform int uLightEnabled[MAX_LIGHTS];
        out vec4 frag;
        void main(){
            vec3 base = uColor;
            if(uUseTexture == 1) base *= texture(uTexture, vTexCoord).rgb;
            vec3 N = normalize(vNormal);
            vec3 viewDir = normalize(uCamPos - vWorld);
            vec3 col = base * 0.22; // ambient
            for(int i=0;i<MAX_LIGHTS;i++){
                if(i >= uNumLights || uLightEnabled[i] == 0) continue;
                vec3 toLight = uLightPos[i] - vWorld;
                float dist = length(toLight);
                vec3 L = toLight / dist;
                float atten = 1.0 / (1.0 + 0.04 * dist * dist);
                float diff = max(dot(N, L), 0.0);
                vec3 refl = reflect(-L, N);
                float spec = pow(max(dot(viewDir, refl), 0.0), 32.0) * 0.35;
                col += base * uLightColor[i] * (diff * uLightIntensity[i] * atten)
                     + vec3(spec) * uLightColor[i] * uLightIntensity[i] * atten;
            }
            frag = vec4(col, 1.0);
        })";
    GLuint p=glCreateProgram();
    glAttachShader(p, compileShader(GL_VERTEX_SHADER, vs));
    glAttachShader(p, compileShader(GL_FRAGMENT_SHADER, fs));
    glLinkProgram(p); return p;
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
    Shape s{ meshes[kind], kNames[kind], kind, texDist(rng), {xy(rng), 0.f, xy(rng)}, col, 0, 0, 1.f };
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
static void framebufferCallback(GLFWwindow* w, int width, int height){
    glViewport(0,0,width,height);
}

// ---------------- ImGui panel ----------------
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
        ImGui::Text("Light #%d", selectedLight);
        ImGui::Checkbox("Enabled", &l.enabled);
        ImGui::SliderFloat("Intensity", &l.intensity, 0.f, 3.f, "%.2f");
        ImGui::SliderFloat("Position X", &l.pos.x, -8.f, 8.f, "%.2f");
        ImGui::SliderFloat("Position Y", &l.pos.y, -2.f, 8.f, "%.2f");
        ImGui::SliderFloat("Position Z", &l.pos.z, -8.f, 8.f, "%.2f");
        float lc[3] = {l.color.x, l.color.y, l.color.z};
        if(ImGui::ColorEdit3("Light color", lc)) l.color = {lc[0], lc[1], lc[2]};
    } else {
        ImGui::TextDisabled("No lights. Add one or reset.");
    }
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
    std::vector<unsigned char> pad(rowSize - w*3, 0);
    for(int y=0; y<h; y++){
        out.write((const char*)rgb + (size_t)y*w*3, w*3);
        if(!pad.empty()) out.write((const char*)pad.data(), pad.size());
    }
    return out.good();
}

int main(int argc, char** argv){
    bool demoGui = argc >= 3 && std::string(argv[1]) == "--gui-screenshot";
    bool demo = (argc >= 3 && std::string(argv[1]) == "--screenshot") || demoGui;
    const char* demoPath = demo ? argv[2] : "";
    if(!glfwInit()){ std::fprintf(stderr,"GLFW init failed\n"); return 1; }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    window=glfwCreateWindow(demo ? 1280 : 1100, demoGui ? 1000 : (demo ? 800 : 700),
        "3D Shapes - keys 1-5 spawn, drag to rotate",nullptr,nullptr);
    if(!window){ std::fprintf(stderr,"Window creation failed (no display?)\n"); glfwTerminate(); return 1; }
    glfwMakeContextCurrent(window);
    glfwSetKeyCallback(window,keyCallback);
    glfwSetMouseButtonCallback(window,mouseButtonCallback);
    glfwSetCursorPosCallback(window,cursorCallback);
    glfwSetScrollCallback(window,scrollCallback);
    glfwSetFramebufferSizeCallback(window,framebufferCallback);
    // ImGui init AFTER our GLFW callbacks so it chains onto them.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui_ImplGlfw_InitForOpenGL(window, false); // we forward events from our own callbacks
    ImGui_ImplOpenGL3_Init("#version 330");
    glEnable(GL_DEPTH_TEST);
    GLuint shader=makeProgram();

    Mesh cube=makeCube(), sphere=makeSphere(), cone=makeCone(),
         cylinder=makeCylinder(), pyramid=makePyramid(), ground=makeGround();
    // fix ground normal to +Y
    for(auto& n: ground.norm) n={0,1,0};
    Mesh* owned[5]={&cube,&sphere,&cone,&cylinder,&pyramid};
    for(int i=0;i<5;i++){ owned[i]->upload(); }
    meshes[0]=&cube; meshes[1]=&sphere; meshes[2]=&cone; meshes[3]=&cylinder; meshes[4]=&pyramid;
    ground.upload();
    createTextures();
    resetLights();

    if(demo){
        buildDemoScene();
        camYaw = 0.6; camPitch = 0.60; camDist = 14.0;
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
        int w, h; glfwGetWindowSize(window, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(0.09f, 0.10f, 0.13f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        Vec3 eye{ (float)(std::cos(camPitch)*std::cos(camYaw)*camDist),
                  (float)(std::sin(camPitch)*camDist),
                  (float)(std::cos(camPitch)*std::sin(camYaw)*camDist) };
        Mat4 view = Mat4::lookAt(eye, {0,0,0}, {0,1,0});
        Mat4 proj = Mat4::perspective(45, (float)w/h, 0.1f, 100.f);
        ground.draw(shader, Mat4::identity(), view, proj, {0.18f,0.20f,0.24f}, 0, false, eye);
        for(auto& s : shapes){
            Mat4 model = Mat4::multiply(Mat4::translation(s.pos),
                Mat4::multiply(Mat4::rotationY(s.rotY),
                Mat4::multiply(Mat4::rotationX(s.rotX), Mat4::scaling(s.scale))));
            s.mesh->draw(shader, model, view, proj, s.color, s.texture, s.texture>0, eye);
        }
        for(auto& l : lights){
            if(!l.enabled) continue;
            Mat4 model = Mat4::multiply(Mat4::translation(l.pos), Mat4::scaling(0.22f));
            meshes[1]->draw(shader, model, view, proj, l.color, 0, false, eye);
        }
        if(demoGui){
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        }
        std::vector<unsigned char> pixels((size_t)w * h * 3);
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

    while(!glfwWindowShouldClose(window)){
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        drawUI();
        int w,h; glfwGetWindowSize(window,&w,&h);
        glViewport(0,0,w,h);
        glClearColor(0.09f,0.10f,0.13f,1.f);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);

        Vec3 eye{ (float)(std::cos(camPitch)*std::cos(camYaw)*camDist), (float)(std::sin(camPitch)*camDist),
                  (float)(std::cos(camPitch)*std::sin(camYaw)*camDist) };
        Mat4 view=Mat4::lookAt(eye, {0,0,0}, {0,1,0});
        Mat4 proj=Mat4::perspective(45, (float)w/h, 0.1f, 100.f);

        ground.draw(shader, Mat4::identity(), view, proj, {0.18f,0.20f,0.24f}, 0, false, eye);

        for(int i=0;i<(int)shapes.size();i++){
            auto& s=shapes[i];
            Mat4 model=Mat4::multiply(Mat4::translation(s.pos),
                Mat4::multiply(Mat4::rotationY(s.rotY),
                Mat4::multiply(Mat4::rotationX(s.rotX), Mat4::scaling(s.scale))));
            glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
            s.mesh->draw(shader, model, view, proj, s.color, s.texture, s.texture>0, eye);
            if(i==selected){ // wireframe highlight
                glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
                s.mesh->draw(shader, model, view, proj, {1,1,1}, 0, false, eye);
                glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
            }
        }
        // Visible markers at each enabled light's position
        for(auto& l : lights){
            if(!l.enabled) continue;
            Mat4 model=Mat4::multiply(Mat4::translation(l.pos), Mat4::scaling(0.22f));
            meshes[1]->draw(shader, model, view, proj, l.color, 0, false, eye);
        }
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
