// GLSL sources and the shader table.
//
// Every surface shader is compiled as its own program:
//     kFragCommon  (uniforms, lighting, noise, ray tracing helpers)
//   + ShaderDef::glsl  (defines `void surface(inout Surf s)`)
//   + kFragMain  (refraction, reflection, opacity)
//
// So transparency, refraction and reflection work with every shader. To add a
// shader, write a surface() function and add a row to kShaders.
#pragma once

static const char* kVertexSrc = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec3 aNormal; layout(location=2) in vec2 aTexCoord;
uniform mat4 uModel, uView, uProjection;
out vec3 vNormal; out vec3 vWorld; out vec3 vLocal; out vec2 vTexCoord;
void main(){
    vec4 w = uModel * vec4(aPos, 1.0);
    vWorld = w.xyz;
    vLocal = aPos;
    vNormal = normalize(mat3(uModel) * aNormal);
    vTexCoord = aTexCoord;
    gl_Position = uProjection * uView * w;
}
)";

static const char* kFragCommon = R"(#version 330 core
in vec3 vNormal; in vec3 vWorld; in vec3 vLocal; in vec2 vTexCoord;
out vec4 frag;

uniform mat4 uModel, uView, uProjection;
uniform vec3 uColor, uColor2, uCamPos, uBackground, uGroundColor;
uniform int uUseTexture, uIsGround, uGroundChecker;
uniform int uKind;              // 0 cube, 1 sphere, 2 cone, 3 cylinder, 4 pyramid
uniform sampler2D uTexture;
uniform float uTime;            // already multiplied by the material's speed
uniform float uEffectScale, uStrength;
uniform float uOpacity, uTransmission, uIor, uRoughness, uDispersion, uDensity, uReflectivity;
uniform sampler2D uSceneColor;  // everything drawn so far, with mips for blur
uniform sampler2D uSceneDepth;
uniform vec2 uResolution;
uniform vec2 uNearFar;

const int MAX_LIGHTS = 4;
uniform int uNumLights;
uniform vec3 uLightPos[MAX_LIGHTS];
uniform vec3 uLightColor[MAX_LIGHTS];
uniform float uLightIntensity[MAX_LIGHTS];
uniform int uLightEnabled[MAX_LIGHTS];

struct Surf {
    vec3 N, V;       // world-space normal and direction to the camera
    vec3 base;       // color * texture
    vec3 diffuse;    // summed diffuse light, without ambient
    vec3 body;       // opaque look; replaced by refraction as transmission rises
    vec3 spec;       // highlights, always on top
    vec3 glow;       // emitted light, always on top
    vec3 reflTint;   // tint of mirror reflections
    float alpha;     // multiplied by the material's opacity
};

void lighting(vec3 P, vec3 N, vec3 V, out vec3 diffuse, out vec3 spec){
    diffuse = vec3(0.0); spec = vec3(0.0);
    for(int i=0;i<MAX_LIGHTS;i++){
        if(i >= uNumLights || uLightEnabled[i] == 0) continue;
        vec3 toLight = uLightPos[i] - P;
        float dist = length(toLight);
        vec3 L = toLight / dist;
        vec3 radiance = uLightColor[i] * uLightIntensity[i] / (1.0 + 0.04 * dist * dist);
        diffuse += radiance * max(dot(N, L), 0.0);
        spec += radiance * pow(max(dot(V, reflect(-L, N)), 0.0), 32.0) * 0.35;
    }
}

// ---- noise ----
float hash(vec3 p){
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.x + p.y) * p.z);
}
float noise(vec3 p){
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(hash(i), hash(i+vec3(1,0,0)), f.x),
                   mix(hash(i+vec3(0,1,0)), hash(i+vec3(1,1,0)), f.x), f.y),
               mix(mix(hash(i+vec3(0,0,1)), hash(i+vec3(1,0,1)), f.x),
                   mix(hash(i+vec3(0,1,1)), hash(i+vec3(1,1,1)), f.x), f.y), f.z);
}
float fbm(vec3 p){
    float sum = 0.0, amp = 0.5;
    for(int i=0;i<5;i++){ sum += amp * noise(p); p = p * 2.03 + 17.1; amp *= 0.5; }
    return sum;
}

// ---- the world as seen by a refracted or reflected ray ----
vec3 groundBase(vec2 xz, float blur){
    if(uGroundChecker == 0) return uGroundColor;
    vec2 c = floor(xz);
    float k = mix(mod(c.x + c.y, 2.0), 0.5, clamp(blur, 0.0, 1.0));
    return uGroundColor * mix(0.55, 2.6, k);
}
vec3 studio(vec3 d){ // soft surroundings for reflections: sky gradient + light panels
    vec3 c = mix(uBackground, vec3(0.32, 0.38, 0.48), smoothstep(-0.2, 1.0, d.y));
    for(int i=0;i<MAX_LIGHTS;i++){
        if(i >= uNumLights || uLightEnabled[i] == 0) continue;
        float a = dot(d, normalize(uLightPos[i]));
        float edge = 0.02 + 0.3 * uRoughness;
        c += uLightColor[i] * uLightIntensity[i] * 0.8 * smoothstep(0.955 - edge, 0.955 + edge * 0.5, a);
    }
    return c;
}
float sceneDist(vec2 uv){
    float z = textureLod(uSceneDepth, uv, 0.0).r * 2.0 - 1.0;
    float n = uNearFar.x, f = uNearFar.y;
    return 2.0 * n * f / (f + n - z * (f - n));
}
vec3 sceneBlurred(vec2 uv, float dist, float viewDist){
    float px = uRoughness * uRoughness * 2.0 * dist / viewDist * uResolution.y;
    if(px < 0.5) return textureLod(uSceneColor, uv, 0.0).rgb;
    float lod = log2(1.0 + px * 0.5);
    vec2 o = 0.35 * px / uResolution;
    return (textureLod(uSceneColor, uv, lod).rgb * 2.0
          + textureLod(uSceneColor, uv + o * vec2( 0.9, 0.4), lod).rgb
          + textureLod(uSceneColor, uv + o * vec2(-0.4, 0.9), lod).rgb
          + textureLod(uSceneColor, uv + o * vec2(-0.9,-0.4), lod).rgb
          + textureLod(uSceneColor, uv + o * vec2( 0.4,-0.9), lod).rgb) / 6.0;
}
// March the depth buffer; rays that leave the screen fall back to the ground
// plane (shaded for real) and then to the background.
vec3 traceScene(vec3 P, vec3 D, bool reflection){
    mat4 vp = uProjection * uView;
    vec4 c0 = vp * vec4(P, 1.0), cd = vp * vec4(D, 0.0);
    float t = 0.0, stepLen = 0.06;
    for(int i=0;i<48;i++){
        float prev = t;
        t += stepLen;
        vec4 c = c0 + cd * t;
        if(c.w < uNearFar.x) break;
        vec2 uv = c.xy / c.w * 0.5 + 0.5;
        if(any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) break;
        float behind = c.w - sceneDist(uv);
        if(behind > 0.0 && behind < stepLen * 1.5 + 0.3){
            float lo = prev, hi = t;
            for(int j=0;j<6;j++){
                float mid = 0.5 * (lo + hi);
                c = c0 + cd * mid;
                if(c.w > sceneDist(c.xy / c.w * 0.5 + 0.5)) hi = mid; else lo = mid;
            }
            c = c0 + cd * hi;
            return sceneBlurred(c.xy / c.w * 0.5 + 0.5, hi, c.w);
        }
        stepLen *= 1.065;
    }
    if(D.y < -1e-4){
        float g = (-1.0 - P.y) / D.y;
        vec3 G = P + D * g;
        if(g > 0.0 && max(abs(G.x), abs(G.z)) < 9.0){
            vec3 diffuse, spec;
            lighting(G, vec3(0,1,0), -D, diffuse, spec);
            return groundBase(G.xz, uRoughness * uRoughness * g * 3.0) * (0.22 + diffuse);
        }
    }
    return reflection ? studio(D) : uBackground;
}

// ---- exact exit point of a ray inside each (convex) primitive, local space ----
void exitPlane(vec3 o, vec3 d, vec3 n, float k, inout float t, inout vec3 N){
    float dn = dot(d, n);
    if(dn < 1e-5) return;
    float s = max((k - dot(o, n)) / dn, 0.0);
    if(s < t){ t = s; N = n; }
}
float exitQuadric(float A, float B, float C){ // A t^2 + 2 B t + C = 0, C <= 0 inside
    C = min(C, 0.0);
    float disc = B * B - A * C;
    if(disc < 0.0) return 1e9;
    float s = sqrt(disc);
    if(B > 0.0) return -C / (B + s);
    return A > 1e-6 ? (s - B) / A : 1e9;
}
float exitShape(vec3 o, vec3 d, out vec3 N){
    float t = 1e9; N = d;
    if(uKind == 0){
        exitPlane(o, d, vec3( 1,0,0), 0.5, t, N); exitPlane(o, d, vec3(-1,0,0), 0.5, t, N);
        exitPlane(o, d, vec3(0, 1,0), 0.5, t, N); exitPlane(o, d, vec3(0,-1,0), 0.5, t, N);
        exitPlane(o, d, vec3(0,0, 1), 0.5, t, N); exitPlane(o, d, vec3(0,0,-1), 0.5, t, N);
    } else if(uKind == 1){
        t = exitQuadric(1.0, dot(o, d), dot(o, o) - 0.36);
        N = normalize(o + d * t);
    } else if(uKind == 2){ // apex y=0.6, base y=-0.6, base radius 0.55
        exitPlane(o, d, vec3(0,-1,0), 0.6, t, N);
        float k2 = (0.55 / 1.2) * (0.55 / 1.2), q = 0.6 - o.y;
        float s = exitQuadric(dot(d.xz, d.xz) - k2 * d.y * d.y,
                              dot(o.xz, d.xz) + k2 * q * d.y,
                              dot(o.xz, o.xz) - k2 * q * q);
        if(s < t){ t = s; vec3 p = o + d * t; N = normalize(vec3(p.x, k2 * (0.6 - p.y) + 1e-5, p.z)); }
    } else if(uKind == 3){
        exitPlane(o, d, vec3(0,1,0), 0.5, t, N); exitPlane(o, d, vec3(0,-1,0), 0.5, t, N);
        float s = exitQuadric(dot(d.xz, d.xz), dot(o.xz, d.xz), dot(o.xz, o.xz) - 0.2025);
        if(s < t){ t = s; vec3 p = o + d * t; N = normalize(vec3(p.x, 0.0, p.z)); }
    } else {
        const float a = 0.894427, b = 0.447214, k = 0.223607;
        exitPlane(o, d, vec3(0,-1,0), 0.5, t, N);
        exitPlane(o, d, vec3( a,b,0), k, t, N); exitPlane(o, d, vec3(-a,b,0), k, t, N);
        exitPlane(o, d, vec3(0,b, a), k, t, N); exitPlane(o, d, vec3(0,b,-a), k, t, N);
    }
    return t;
}

// Enter, bounce on total internal reflection, leave, look up the scene.
vec3 refractThrough(vec3 I, vec3 N, float ior, vec3 base){
    mat3 M = mat3(uModel);
    float scale = length(M[0]);
    vec3 d = normalize(transpose(M) * refract(I, N, 1.0 / ior));
    vec3 o = vLocal, n;
    vec3 leave = d;
    float path = 0.0;
    for(int i=0;i<5;i++){
        float t = exitShape(o, d, n);
        if(t > 1e8) break;
        o += d * t; path += t;
        leave = refract(d, -n, ior);
        if(dot(leave, leave) > 0.0) break;
        d = reflect(d, -n);
        leave = d;
    }
    vec3 P = (uModel * vec4(o, 1.0)).xyz;
    vec3 col = traceScene(P, normalize(M * leave), false);
    return col * exp(-(1.0 - clamp(base, 0.0, 1.0)) * uDensity * path * scale); // Beer-Lambert
}
float fresnel(float cosI, float ior){ // unpolarised dielectric
    float s2 = (1.0 - cosI * cosI) / (ior * ior);
    float cosT = sqrt(max(1.0 - s2, 0.0));
    float rs = (cosI - ior * cosT) / (cosI + ior * cosT);
    float rp = (ior * cosI - cosT) / (ior * cosI + cosT);
    return clamp(0.5 * (rs * rs + rp * rp), 0.0, 1.0);
}
)";

static const char* kFragMain = R"(
void main(){
    Surf s;
    s.V = normalize(uCamPos - vWorld);
    s.N = normalize(vNormal);
    if(!gl_FrontFacing) s.N = -s.N;
    // Interpolated normals can tip away from the camera at a silhouette.
    float nv = dot(s.N, s.V);
    bool traced = gl_FrontFacing && (uTransmission > 0.0 || uReflectivity > 0.0);
    if(traced && nv < 0.01) s.N = normalize(s.N + s.V * (0.01 - nv));

    s.base = uColor;
    if(uUseTexture == 1) s.base *= texture(uTexture, vTexCoord).rgb;
    if(uIsGround == 1) s.base = groundBase(vWorld.xz, 0.0);
    lighting(vWorld, s.N, s.V, s.diffuse, s.spec);
    s.body = s.base * (0.22 + s.diffuse);
    s.glow = vec3(0.0);
    s.reflTint = vec3(1.0);
    s.alpha = 1.0;
    surface(s);

    vec3 col = s.body;
    if(traced){
        nv = clamp(dot(s.N, s.V), 0.001, 1.0);
        float mirror = 0.0;
        if(uTransmission > 0.0){
            vec3 through;
            if(uDispersion > 0.0){ // blue bends more than red
                float spread = 0.12 * uDispersion * (uIor - 1.0);
                through = vec3(refractThrough(-s.V, s.N, uIor - spread, s.base).r,
                               refractThrough(-s.V, s.N, uIor, s.base).g,
                               refractThrough(-s.V, s.N, uIor + spread, s.base).b);
            } else through = refractThrough(-s.V, s.N, uIor, s.base);
            col = mix(col, through, uTransmission);
            mirror = fresnel(nv, uIor) * uTransmission;
        }
        mirror = max(mirror, uReflectivity * mix(1.0, 2.0 - uReflectivity, pow(1.0 - nv, 5.0)));
        if(mirror > 0.002)
            col = mix(col, traceScene(vWorld + s.N * 0.01, reflect(-s.V, s.N), true) * s.reflTint, min(mirror, 1.0));
    }
    frag = vec4(col + s.spec + s.glow, clamp(s.alpha * uOpacity, 0.0, 1.0));
}
)";

// ---------------- surface shaders ----------------
struct ShaderDef {
    const char* name;
    const char* hint;
    const char* scaleLabel;     // nullptr = the shader does not use that knob
    const char* strengthLabel;
    bool usesColor2, animated;
    bool blended;               // writes alpha < 1 by itself
    bool cutout;                // discards fragments, so back faces show
    float scale, strength;      // defaults applied when the shader is chosen
    float color2[3];
    float reflectivity, roughness;
    const char* glsl;
};

static const ShaderDef kShaders[] = {
// ---- common ----
{"Phong", "Classic lit surface (the default)", nullptr, nullptr, false, false, false, false,
 1, 1, {1,1,1}, 0, 0, R"(
void surface(inout Surf s){}
)"},
{"Toon", "Cel shading: flat light bands and an ink edge", "Bands", "Ink edge", false, false, false, false,
 3, 0.5f, {1,1,1}, 0, 0, R"(
void surface(inout Surf s){
    float light = max(s.diffuse.r, max(s.diffuse.g, s.diffuse.b));
    vec3 hue = light > 1e-4 ? s.diffuse / light : vec3(1.0);
    float bands = max(floor(uEffectScale + 0.5), 1.0);
    float level = min(floor(light * bands * 1.4 + 0.35) / bands, 1.0);
    s.body = s.base * (0.25 + 0.85 * level * hue);
    s.spec = vec3(0.45) * smoothstep(0.10, 0.12, max(s.spec.r, max(s.spec.g, s.spec.b)));
    float w = 0.5 * uStrength, nv = dot(s.N, s.V);
    float ink = smoothstep(w, w + 0.03, nv);
    s.body *= mix(0.06, 1.0, ink); s.spec *= ink;
}
)"},
{"Metal (GGX)", "Physically based metal; roughness blurs its reflections", nullptr, nullptr, false, false, false, false,
 1, 1, {1,1,1}, 0.85f, 0.25f, R"(
void surface(inout Surf s){
    float a = max(uRoughness * uRoughness, 0.01), a2 = a * a;
    float nv = max(dot(s.N, s.V), 0.001);
    vec3 sum = vec3(0.0);
    for(int i=0;i<MAX_LIGHTS;i++){
        if(i >= uNumLights || uLightEnabled[i] == 0) continue;
        vec3 toLight = uLightPos[i] - vWorld;
        float dist = length(toLight);
        vec3 L = toLight / dist, H = normalize(L + s.V);
        float nl = max(dot(s.N, L), 0.0), nh = max(dot(s.N, H), 0.0);
        float q = nh * nh * (a2 - 1.0) + 1.0;
        float D = a2 / (3.14159 * q * q);
        float k = a * 0.5;
        float G = 1.0 / ((nl * (1.0 - k) + k) * (nv * (1.0 - k) + k) * 4.0);
        vec3 F = s.base + (1.0 - s.base) * pow(1.0 - max(dot(H, s.V), 0.0), 5.0);
        sum += F * min(D * G, 40.0) * nl * uLightColor[i] * uLightIntensity[i] / (1.0 + 0.04 * dist * dist);
    }
    s.body = s.base * (0.12 + 0.25 * s.diffuse);
    s.spec = sum;
    s.reflTint = s.base;
}
)"},
{"Normals", "Debug view: surface direction as color", nullptr, nullptr, false, false, false, false,
 1, 1, {1,1,1}, 0, 0, R"(
void surface(inout Surf s){ s.body = s.N * 0.5 + 0.5; s.spec = vec3(0.0); }
)"},
{"Rim Glow", "Dark body with a glowing fresnel edge", "Falloff", "Glow", true, false, false, false,
 2.5f, 1.5f, {0.2f,0.8f,1.0f}, 0, 0, R"(
void surface(inout Surf s){
    s.body *= 0.35;
    s.glow = uColor2 * uStrength * pow(1.0 - max(dot(s.N, s.V), 0.0), uEffectScale);
}
)"},
{"Marble", "Veined stone, solid through the object", "Vein scale", "Turbulence", true, false, false, false,
 1, 1, {0.12f,0.12f,0.16f}, 0, 0, R"(
void surface(inout Surf s){
    vec3 p = vLocal * 3.0 * uEffectScale;
    float turb = fbm(p * 1.3);
    float broad = abs(sin(p.x * 1.6 + p.y * 1.1 + p.z * 0.7 + turb * 7.0 * uStrength));
    float fine = abs(sin(p.z * 3.1 - p.y * 2.3 + fbm(p * 2.7 + 9.0) * 9.0 * uStrength));
    float vein = max(pow(1.0 - broad, 3.0), 0.5 * pow(1.0 - fine, 6.0));
    vec3 stone = mix(mix(s.base, vec3(0.95), 0.65) * (0.8 + 0.3 * turb), uColor2, clamp(vein, 0.0, 1.0));
    s.body = stone * (0.22 + s.diffuse);
    s.spec *= 1.4;
}
)"},
// ---- originals ----
{"Hologram", "Projected ghost: scanlines, sweep and glitch flicker", "Scanlines", "Brightness", false, true, true, false,
 1, 1, {1,1,1}, 0, 0, R"(
void surface(inout Surf s){
    float y = vWorld.y;
    float rim = pow(1.0 - max(dot(s.N, s.V), 0.0), 2.0);
    float line = 0.55 + 0.45 * sin(y * 90.0 * uEffectScale - uTime * 6.0);
    float sweep = pow(fract(y * 0.35 - uTime * 0.25), 12.0);
    float slice = hash(vec3(floor(y * 14.0), floor(uTime * 9.0), 3.0));
    float glitch = slice > 0.93 ? 1.6 : 1.0;
    vec3 tint = mix(s.base, vec3(0.3, 0.9, 1.0), 0.45);
    s.body = vec3(0.0); s.spec *= 0.4;
    s.glow = tint * uStrength * glitch * (0.35 + 0.9 * rim + 0.8 * sweep);
    s.alpha = clamp((0.15 + 0.75 * rim + 0.6 * sweep) * line * glitch, 0.0, 1.0);
}
)"},
{"Lava", "Cooling crust drifting over molten rock", "Crust scale", "Heat", true, true, false, false,
 1, 1, {1.0f,0.32f,0.04f}, 0, 0, R"(
void surface(inout Surf s){
    vec3 p = vLocal * 3.2 * uEffectScale;
    vec3 warp = vec3(fbm(p + uTime * 0.10), fbm(p + 5.2 - uTime * 0.07), fbm(p + 9.7));
    float f = fbm(p + warp * 2.2 - vec3(0.0, uTime * 0.12, 0.0));
    float crack = 1.0 - smoothstep(0.0, 0.10, abs(f - 0.5));
    float pool = smoothstep(0.55, 0.72, f);
    float heat = clamp(crack + pool, 0.0, 1.0);
    vec3 crust = mix(vec3(0.05, 0.04, 0.04), s.base * 0.16, 0.35) * (0.6 + 0.8 * noise(p * 9.0));
    s.body = crust * (0.3 + s.diffuse) * (1.0 - 0.8 * heat);
    s.spec *= 0.3 * (1.0 - heat);
    float pulse = 0.85 + 0.15 * sin(uTime * 1.7 + f * 20.0);
    s.glow = (uColor2 * heat + vec3(1.0, 0.75, 0.25) * pow(heat, 5.0) * 0.6) * uStrength * pulse;
}
)"},
{"Oil Film", "Thin-film interference: soap bubbles, petrol, beetles", "Swirl", "Film", false, true, false, false,
 1, 1, {1,1,1}, 0, 0, R"(
void surface(inout Surf s){
    float nv = max(dot(s.N, s.V), 0.0);
    vec3 p = vLocal * 2.0 * uEffectScale;
    float swirl = fbm(p + 1.5 * vec3(fbm(p + uTime * 0.12), fbm(p + 4.0 - uTime * 0.09), 0.0));
    float nm = 180.0 + 620.0 * swirl + 120.0 * (0.5 - vLocal.y);         // film thickness
    float path = 2.0 * 1.33 * nm * sqrt(1.0 - (1.0 - nv * nv) / 1.7689); // optical path
    vec3 film = 0.5 - 0.5 * cos(6.28318 * path / vec3(650.0, 532.0, 450.0));
    float edge = 0.25 + 0.75 * pow(1.0 - nv, 1.5);
    s.body = mix(s.base * 0.12, film, 0.75) * (0.3 + s.diffuse);
    s.glow = film * edge * 0.45 * uStrength;
    s.reflTint = mix(vec3(1.0), film * 1.6, 0.7);
    s.spec *= 2.0;
}
)"},
{"Nebula", "A galaxy sealed inside the shape, with real depth", "Zoom", "Brightness", true, true, false, false,
 1, 1, {0.15f,0.35f,1.0f}, 0, 0, R"(
void surface(inout Surf s){
    // March the inside of the shape: gas and stars shift with the camera.
    vec3 d = normalize(transpose(mat3(uModel)) * refract(-s.V, s.N, 1.0 / 1.3));
    vec3 n; float span = min(exitShape(vLocal, d, n), 1.5);
    vec3 sum = vec3(0.0); float clear = 1.0;
    const int STEPS = 14;
    float dt = span / float(STEPS);
    for(int i=0;i<STEPS;i++){
        vec3 p = (vLocal + d * dt * (float(i) + 0.5)) * uEffectScale;
        float a = uTime * 0.15 + 1.5 * length(p.xz);
        p.xz = mat2(cos(a), -sin(a), sin(a), cos(a)) * p.xz;
        float gas = smoothstep(0.42, 0.85, fbm(p * 3.5));
        vec3 tint = mix(uColor2, s.base, smoothstep(0.35, 0.65, noise(p * 2.5 + 7.0)));
        sum += clear * tint * gas * dt * 9.0;
        clear *= exp(-gas * dt * 2.5);
    }
    for(int layer=1; layer<=3; layer++){
        vec3 p = (vLocal + d * span * float(layer) * 0.28) * uEffectScale * 11.0;
        vec3 cell = floor(p);
        float r = hash(cell + float(layer) * 31.0);
        if(r > 0.86){
            float dist = length(fract(p) - 0.5);
            float twinkle = 0.6 + 0.4 * sin(uTime * 3.0 + r * 400.0);
            sum += clear * vec3(1.0, 0.95, 0.85) * smoothstep(0.28, 0.0, dist) * twinkle * 1.5;
        }
    }
    s.body = vec3(0.01, 0.01, 0.03);
    s.glow = sum * uStrength;
}
)"},
{"Circuit", "Etched traces with pulses of data running along them", "Density", "Pulse", true, true, false, false,
 1, 1, {0.1f,1.0f,0.65f}, 0, 0, R"(
void surface(inout Surf s){
    vec2 p = vTexCoord * 9.0 * uEffectScale;
    if(uKind == 1 || uKind == 3) p.x *= 2.0; // these wrap around, so U is stretched
    vec2 cell = floor(p), f = fract(p) - 0.5;
    float r = hash(vec3(cell, 1.0));
    if(r < 0.5) f.x = -f.x;                  // Truchet tile: two 45-degree traces
    vec2 g = abs(vec2(f.x + f.y, 0.0));
    float d = abs(g.x - 0.5) * 0.7071;
    float aa = fwidth(p.x) + fwidth(p.y);
    float trace = 1.0 - smoothstep(0.05, 0.05 + aa, d);
    float pad = 0.0;
    if(hash(vec3(cell, 2.0)) > 0.8){
        float q = length(f);
        pad = 1.0 - smoothstep(0.02, 0.02 + aa, abs(q - 0.16));
    }
    float wire = max(trace, pad);
    float flow = fract((p.x + p.y) * 0.12 - uTime * 0.35 + 0.9 * noise(vec3(p * 0.3, 5.0)));
    float pulse = pow(flow, 10.0);
    s.body *= mix(0.22, 0.45, wire);
    s.glow = uColor2 * wire * (0.22 + 2.2 * pulse * uStrength);
}
)"},
{"Ember Dissolve", "Burns away along a glowing edge; the gaps are real holes", "Burn scale", "Amount", true, true, false, true,
 1, 0.45f, {1.0f,0.45f,0.08f}, 0, 0, R"(
void surface(inout Surf s){
    float n = clamp((fbm(vLocal * 4.5 * uEffectScale + 3.0) - 0.22) / 0.5, 0.0, 1.0);
    float cut = uStrength + 0.10 * sin(uTime * 0.9) * step(0.001, uStrength);
    if(n < cut) discard;
    float edge = (1.0 - smoothstep(0.0, 0.10, n - cut)) * step(0.001, uStrength);
    s.body *= 1.0 - 0.85 * smoothstep(0.0, 1.0, edge * 1.5);
    s.glow = (uColor2 + vec3(1.0, 0.8, 0.4) * pow(edge, 4.0)) * edge * edge * 1.6;
}
)"},
};
static const int kNumShaders = (int)(sizeof(kShaders) / sizeof(kShaders[0]));
