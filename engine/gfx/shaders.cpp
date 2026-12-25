#include "shaders.h"

namespace mo::glsl {

const char* COMMON = R"GLSL(#version 300 es
precision highp float;
precision highp int;
precision highp sampler2D;
precision highp sampler3D;
precision highp usampler2D;
precision highp sampler2DShadow;
precision highp sampler2DArrayShadow;
#define PI 3.14159265
#define RIP 0.00153398079
#define K_CLOTH 1
#define K_SKIN 2
#define K_HAIR 3
#define K_LEATHER 4
#define K_STEEL 5
#define K_GOLD 6
#define K_GLOW 7
#define K_CHAIN 8
#define K_SILK 9
#define K_GLOSS 10
#define K_WOOD 11
#define K_STONE 12
#define K_GROUND 13
#define K_LEAF 14
#define K_BARK 15
#define K_SNOW 16
#define K_GLASS 17
#define K_WATER 18
#define K_CONCRETE 19
#define K_TILE 20
#define K_RUST 21
#define K_GRASS 22
#define K_SAND 23
layout(std140) uniform Frame {
  mat4 uViewProj;
  mat4 uInvViewProj;
  mat4 uView;
  mat4 uShadowMat[4];
  vec4 uCascade;
  vec4 uCascadeTexel;
  vec4 uShadowInfo;
  vec4 uCamPos;
  vec4 uScreen;
  vec4 uSunDir;
  vec4 uSunColor;
  vec4 uSkyZenith;
  vec4 uSkyHorizon;
  vec4 uGround;
  vec4 uFogColor;
  vec4 uFogParams;
  vec4 uWind;
  vec4 uProj;
  vec4 uGrid;
  vec4 uGi0;
  vec4 uGi1;
  vec4 uGiDim;
  vec4 uGiBase0;
  vec4 uGiBase1;
  vec4 uQuality;
  vec4 uMisc;
  vec4 uGrade;
  mat4 uPrevViewProj;
  vec4 uPrevCam;
  vec4 uMount;
  vec4 uMountColor;
};
struct Light { vec4 posRange; vec4 colorType; vec4 dirCone; vec4 extra; };
layout(std140) uniform Lights { Light uLights[96]; };

float ihash(ivec3 p) {
  uvec3 v = uvec3(p & 1023);
  uint n = v.x + (v.y << 10) + (v.z << 20);
  n = (n ^ (n >> 15)) * 2246822519u; n = (n ^ (n >> 13)) * 3266489917u; n ^= n >> 16;
  return float(n) * (1.0 / 4294967295.0);
}
float vnoise(vec3 p) {
  vec3 fl = floor(p), f = p - fl;
  f = f * f * (3.0 - 2.0 * f);
  ivec3 c = ivec3(fl);
  float a = ihash(c), b = ihash(c + ivec3(1, 0, 0)), d = ihash(c + ivec3(0, 1, 0)), e = ihash(c + ivec3(1, 1, 0));
  float g = ihash(c + ivec3(0, 0, 1)), h = ihash(c + ivec3(1, 0, 1)), m = ihash(c + ivec3(0, 1, 1)), n = ihash(c + ivec3(1, 1, 1));
  return mix(mix(mix(a, b, f.x), mix(d, e, f.x), f.y), mix(mix(g, h, f.x), mix(m, n, f.x), f.y), f.z);
}
float ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
float lum(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
vec3 safeN(vec3 v, vec3 fb) { float l = dot(v, v); return l > 1e-10 ? v * inversesqrt(l) : fb; }

vec3 skyColor(vec3 d, float blur) {
  float h = d.y;
  vec3 c = mix(uSkyHorizon.rgb, uSkyZenith.rgb, pow(clamp(h, 0.0, 1.0), mix(0.42, 1.0, blur)));
  c = mix(c, uGround.rgb, smoothstep(0.02, -0.18 - blur * 0.6, h));
  float sd = max(dot(d, uSunDir.xyz), 0.0);
  c += uSunColor.rgb * (pow(sd, mix(48.0, 3.0, blur)) * mix(0.10, 0.03, blur));
  return c * uSkyZenith.w;
}
vec3 hemiIrr(vec3 N) {
  vec3 skyAvg = mix(uSkyHorizon.rgb, uSkyZenith.rgb, 0.5) * uSkyZenith.w;
  return mix(uGround.rgb * uSkyZenith.w * 0.6, skyAvg, N.y * 0.5 + 0.5) * (PI * uGround.w);
}
vec3 fogColorAt(vec3 dir) {
  float sd = max(dot(dir, uSunDir.xyz), 0.0);
  return uFogColor.rgb + uSunColor.rgb * (pow(sd, 8.0) * uFogParams.z);
}
float fogAmount(vec3 rel) {
  float d = length(rel);
  float t = uFogParams.x * rel.y;
  float integ = abs(t) > 1e-3 ? (1.0 - exp(-t)) / t : 1.0 - 0.5 * t;
  float dens = uFogColor.w * exp(-uFogParams.x * uFogParams.y) * d * integ;
  return min(1.0 - exp(-dens), uFogParams.w);
}
vec3 aces(vec3 x) {
  x = mat3(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777) * x;
  vec3 a = x * (x + 0.0245786) - 0.000090537, b = x * (0.983729 * x + 0.4329510) + 0.238081;
  x = a / b;
  x = mat3(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602) * x;
  return clamp(x, 0.0, 1.0);
}
vec3 grade(vec3 c, vec2 uv, vec2 frag) {
  float l = lum(c);
  c = mix(vec3(l), c, uGrade.x);
  c = 0.18 * pow(max(c, 0.0) / 0.18, vec3(uGrade.y));      // contrast: power curve pivoting on mid grey, so shadows darken without clipping to black
  vec2 d = uv - 0.5;
  c *= 1.0 - uGrade.z * dot(d, d) * 1.6;
  c = pow(max(c, 0.0), vec3(1.0 / 2.2));
  return c + (ign(frag) - 0.5) / 255.0;
}
)GLSL";

const char* VS_MESH = R"GLSL(
layout(location=0) in vec3 aPos;
layout(location=1) in vec4 aNormal;
layout(location=2) in vec4 aColor;
layout(location=3) in vec4 aMat;
layout(location=4) in vec4 aJoints;
layout(location=5) in vec4 aWeights;
layout(location=6) in vec4 iRow0;
layout(location=7) in vec4 iRow1;
layout(location=8) in vec4 iRow2;
layout(location=9) in vec4 iTint;
layout(location=10) in vec4 iMisc;
uniform sampler2D uBones;
uniform mat4 uVP;
uniform vec4 uPass;
invariant gl_Position;
out vec3 vRel;
out vec3 vNormal;
out vec4 vColor;
flat out vec3 vMat;
out vec3 vObj;
out vec4 vTint;
out vec4 vMisc;
flat out int vKind;
void bone(int base, float j, float w, inout vec4 r0, inout vec4 r1, inout vec4 r2) {
  int t = base + int(j + 0.5) * 3;
  r0 += w * texelFetch(uBones, ivec2(t & 1023, t >> 10), 0);
  t++; r1 += w * texelFetch(uBones, ivec2(t & 1023, t >> 10), 0);
  t++; r2 += w * texelFetch(uBones, ivec2(t & 1023, t >> 10), 0);
}
void main() {
  vec3 p = aPos, n = aNormal.xyz;
  if (iMisc.x >= 0.0) {
    int base = int(iMisc.x + 0.5);
    vec4 r0 = vec4(0.0), r1 = vec4(0.0), r2 = vec4(0.0);
    bone(base, aJoints.x, aWeights.x, r0, r1, r2);
    if (aWeights.y > 0.0) bone(base, aJoints.y, aWeights.y, r0, r1, r2);
    if (aWeights.z > 0.0) bone(base, aJoints.z, aWeights.z, r0, r1, r2);
    if (aWeights.w > 0.0) bone(base, aJoints.w, aWeights.w, r0, r1, r2);
    vec4 q = vec4(p, 1.0);
    p = vec3(dot(r0, q), dot(r1, q), dot(r2, q));
    n = vec3(dot(r0.xyz, n), dot(r1.xyz, n), dot(r2.xyz, n));
  }
  vec4 q = vec4(p, 1.0);
  vec3 wp = vec3(dot(iRow0, q), dot(iRow1, q), dot(iRow2, q));
  vec3 wn = vec3(dot(iRow0.xyz, n), dot(iRow1.xyz, n), dot(iRow2.xyz, n));
  int kind = int(aMat.x * 255.0 + 0.5);
  if (kind == K_LEAF || kind == K_GRASS) {
    vec3 W = wp + uCamPos.xyz;
    float t = uCamPos.w * uWind.w;
    float g = sin(W.x * (RIP * 190.0) + W.z * (RIP * 85.0) + t * 1.7) * 0.6 + sin(W.x * (RIP * 850.0) - W.z * (RIP * 590.0) + t * 3.1 + iMisc.y * 6.0) * 0.4;
    wp.xz += uWind.xy * (g * aMat.w * uWind.z);
  }
  vRel = wp;
  vNormal = wn;
  vColor = aColor;
  vMat = aMat.yzw;
  vObj = aPos;
  vTint = iTint;
  vMisc = iMisc;
  vKind = kind;
  gl_Position = uVP * vec4(wp, 1.0);
  if (uPass.x > 0.5) gl_Position.z = max(gl_Position.z, -gl_Position.w);
}
)GLSL";

const char* FS_DEPTH = R"GLSL(
in vec4 vTint;
void main() {
  if (vTint.a < 0.999 && vTint.a <= ign(gl_FragCoord.xy)) discard;
}
)GLSL";

const char* FS_LIT = R"GLSL(
in vec3 vRel;
in vec3 vNormal;
in vec4 vColor;
flat in vec3 vMat;
in vec3 vObj;
in vec4 vTint;
in vec4 vMisc;
flat in int vKind;
layout(location=0) out vec4 oColor;
uniform sampler2DArrayShadow uShadowMap;
uniform sampler2DShadow uSpotMap;
uniform usampler2D uLightGrid;
uniform sampler3D uGiA0;
uniform sampler3D uGiB0;
uniform sampler3D uGiA1;
uniform sampler3D uGiB1;
uniform sampler2D uAoTex;
uniform sampler2D uHist;
uniform mat4 uSpotMat[4];

float tapSun(vec2 uv, float layer, float z) { return texture(uShadowMap, vec4(uv, layer, z)); }
float sunShadow(vec3 rel, vec3 N, float viewZ, float nl) {
  if (uShadowInfo.y < 0.5) return 1.0;
  int c = viewZ < uCascade.x ? 0 : viewZ < uCascade.y ? 1 : viewZ < uCascade.z ? 2 : 3;
  if (float(c) >= uShadowInfo.y) return 1.0;
  float tw = uCascadeTexel[c];
  vec3 p = rel + N * (tw * uShadowInfo.z * (1.0 + 2.0 * (1.0 - nl)));
  vec3 sc = (uShadowMat[c] * vec4(p, 1.0)).xyz;
  float res = 1.0 / uShadowInfo.x, layer = float(c);
  float s;
  if (uQuality.y < 0.5) {
    s = tapSun(sc.xy, layer, sc.z);
  } else {
    vec2 uv = sc.xy * res;
    vec2 base = floor(uv + 0.5);
    vec2 st = uv + 0.5 - base;
    base = (base - 0.5) * uShadowInfo.x;
    if (uQuality.y < 1.5) {
      vec2 uw = vec2(3.0 - 2.0 * st.x, 1.0 + 2.0 * st.x), vw = vec2(3.0 - 2.0 * st.y, 1.0 + 2.0 * st.y);
      vec2 u = vec2((2.0 - st.x) / uw.x - 1.0, st.x / uw.y + 1.0) * uShadowInfo.x;
      vec2 v = vec2((2.0 - st.y) / vw.x - 1.0, st.y / vw.y + 1.0) * uShadowInfo.x;
      s = uw.x * vw.x * tapSun(base + vec2(u.x, v.x), layer, sc.z) + uw.y * vw.x * tapSun(base + vec2(u.y, v.x), layer, sc.z)
        + uw.x * vw.y * tapSun(base + vec2(u.x, v.y), layer, sc.z) + uw.y * vw.y * tapSun(base + vec2(u.y, v.y), layer, sc.z);
      s *= 1.0 / 16.0;
    } else {
      vec3 uw = vec3(4.0 - 3.0 * st.x, 7.0, 1.0 + 3.0 * st.x), vw = vec3(4.0 - 3.0 * st.y, 7.0, 1.0 + 3.0 * st.y);
      vec3 u = vec3((3.0 - 2.0 * st.x) / uw.x - 2.0, (3.0 + st.x) / uw.y, st.x / uw.z + 2.0) * uShadowInfo.x;
      vec3 v = vec3((3.0 - 2.0 * st.y) / vw.x - 2.0, (3.0 + st.y) / vw.y, st.y / vw.z + 2.0) * uShadowInfo.x;
      s = 0.0;
      for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) s += uw[i] * vw[j] * tapSun(base + vec2(u[i], v[j]), layer, sc.z);
      s *= 1.0 / 144.0;
    }
  }
  return mix(s, 1.0, smoothstep(uShadowInfo.w * 0.85, uShadowInfo.w, viewZ));
}
float spotShadow(int idx, vec3 rel, vec3 N) {
  vec4 sc = uSpotMat[idx] * vec4(rel + N * 0.03, 1.0);
  if (sc.w <= 0.0) return 1.0;
  vec3 q = sc.xyz / sc.w;
  // four spot lights share one shadow atlas (2x2). Outside its own cell there is no data: treat as unshadowed and fade near the border
  vec2 tile = vec2(float(idx & 1), float(idx >> 1)) * 0.5;
  vec2 e2 = abs((q.xy - tile) * 4.0 - 1.0);
  float edge = max(e2.x, e2.y);
  if (edge >= 1.0) return 1.0;
  float t = 1.0 / 2048.0;
  float s = texture(uSpotMap, q) * 0.4;
  s += (texture(uSpotMap, q + vec3(t, t, 0.0)) + texture(uSpotMap, q + vec3(-t, t, 0.0)) + texture(uSpotMap, q + vec3(t, -t, 0.0)) + texture(uSpotMap, q + vec3(-t, -t, 0.0))) * 0.15;
  return mix(s, 1.0, smoothstep(0.84, 1.0, edge));
}
vec3 bumpN(vec3 N, vec3 dpx, vec3 dpy, float hx, float hy) {
  vec3 r1 = cross(dpy, N), r2 = cross(N, dpx);
  float det = dot(dpx, r1);
  vec3 g = sign(det) * (hx * r1 + hy * r2);
  vec3 n = abs(det) * N - g;
  float l = dot(n, n);
  return l > 1e-20 ? n * inversesqrt(l) : N;
}
vec3 envBRDF(vec3 f0, float rough, float nv) {
  vec4 r = rough * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
  float a004 = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
  vec2 ab = vec2(-1.04, 1.04) * a004 + r.zw;
  return f0 * ab.x + ab.y;
}
struct Surf { vec3 diff; vec3 f0; float rough; float sss; float sheen; float trans; };
vec3 shade(Surf s, vec3 N, vec3 V, vec3 L, vec3 E) {
  float nl = dot(N, L), nlc = clamp(nl, 0.0, 1.0);
  float nlw = clamp((nl + s.sss * 0.35) / (1.0 + s.sss * 0.35), 0.0, 1.0);
  vec3 H = safeN(L + V, N);
  float nh = max(dot(N, H), 0.0), nv = max(dot(N, V), 1e-3), vh = max(dot(V, H), 0.0);
  float a = max(s.rough, 0.11); a *= a; float a2 = a * a;
  float d = nh * nh * (a2 - 1.0) + 1.0;
  float D = a2 / (PI * d * d + 1e-7);
  float k = a * 0.5;
  float G = 0.25 / ((nlc * (1.0 - k) + k) * (nv * (1.0 - k) + k) + 1e-5);
  vec3 F = s.f0 + (1.0 - s.f0) * pow(1.0 - vh, 5.0);
  vec3 spec = F * (min(D * G, 14.0) * nlc);
  vec3 diff = s.diff * (nlw / PI);
  diff += s.diff * vec3(0.55, 0.12, 0.06) * ((nlw - nlc) * s.sss / PI);
  diff += s.diff * (s.trans * clamp(-nl, 0.0, 1.0) * 0.55 / PI);
  spec += s.diff * (s.sheen * pow(1.0 - nv, 3.0) * nlw * 0.35);
  return (diff + spec) * E;
}
vec4 giTap(sampler3D va, sampler3D vb, vec4 info, vec4 base, vec3 P, vec3 N, out vec4 b, out float edge) {
  vec3 g = (P + N * (0.5 / info.w) - info.xyz) * info.w;
  vec3 e = min(g, uGiDim.xyz - 1.0 - g);
  edge = clamp(min(e.x, min(e.y, e.z)), 0.0, 1.0);
  vec3 uvw = (g + base.xyz + 0.5) / uGiDim.xyz;
  b = texture(vb, uvw);
  return texture(va, uvw);
}
vec3 giIrr(vec3 P, vec3 N, out float skyVis) {
  vec3 hemi = hemiIrr(N);
  skyVis = 1.0;
  if (uGiDim.w <= 0.0) return hemi;
  vec4 b; float e0;
  vec4 a = giTap(uGiA0, uGiB0, uGi0, uGiBase0, P, N, b, e0);
  float w0 = a.a > 0.02 ? e0 : 0.0;
  vec4 A = vec4(0.0), B = vec4(0.0);
  float cover = 0.0;
  if (w0 > 0.0) { A = a * (w0 / a.a); B = b * (w0 / a.a); cover = w0; }
  if (w0 < 1.0) {
    vec4 b1; float e1;
    vec4 a1 = giTap(uGiA1, uGiB1, uGi1, uGiBase1, P, N, b1, e1);
    float w1 = a1.a > 0.02 ? e1 * (1.0 - w0) : 0.0;
    if (w1 > 0.0) { A += a1 * (w1 / a1.a); B += b1 * (w1 / a1.a); cover += w1; }
  }
  if (cover <= 0.0) return hemi;
  vec3 l0 = A.rgb / cover, l1 = B.xyz / cover;
  skyVis = mix(1.0, clamp(B.w / cover, 0.0, 1.0), cover);
  float r0 = max(lum(l0), 1e-5), r1 = length(l1);
  vec3 dir = l1 / max(r1, 1e-6);
  float r = min(r1 / r0, 0.95), q = 0.5 * (1.0 + dot(dir, N));
  float p = 1.0 + 2.0 * r, aa = (1.0 - r) / (1.0 + r);
  vec3 irr = l0 * (aa + (1.0 - aa) * (p + 1.0) * pow(q, p));
  return mix(hemi, irr * uGiDim.w, cover);
}
// screen-space reflection: march along the reflection ray, project each step into the previous frame and compare depth.
// uHist = previous frame at half resolution (rgb colour, a view depth). Returns rgb colour, a confidence
vec4 ssr(vec3 P, vec3 R, vec3 Ng, float rough) {
  if (uPrevCam.w < 0.5) return vec4(0.0);
  float maxT = mix(56.0, 12.0, clamp(rough * 2.2, 0.0, 1.0));
  vec3 O = P + Ng * (0.02 + 0.004 * length(P)) + uPrevCam.xyz;
  vec2 hs = vec2(textureSize(uHist, 0));
  float jit = ign(gl_FragCoord.xy + uMisc.x * 1.7);
  const int NS = 30;
  float t0 = 0.0, t1 = -1.0;
  for (int i = 0; i < NS; i++) {
    float f = (float(i) + jit) / float(NS);
    float t = maxT * f * (0.12 + 0.88 * f);
    vec4 c = uPrevViewProj * vec4(O + R * t, 1.0);
    if (c.w < 0.08) break;
    vec2 uv = c.xy / c.w * 0.5 + 0.5;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) break;
    float z = texelFetch(uHist, ivec2(uv * hs), 0).a, d = c.w - z;
    // behind something by less than its plausible thickness = hit; much further behind (e.g. passing behind
    // the first-person weapon) = occluded on screen, keep marching
    if (d > 0.0 && d < 0.35 + 0.05 * z + (t - t0)) { t1 = t; break; }
    t0 = t;
  }
  if (t1 < 0.0) return vec4(0.0);
  for (int i = 0; i < 5; i++) {
    float t = 0.5 * (t0 + t1);
    vec4 c = uPrevViewProj * vec4(O + R * t, 1.0);
    vec2 uv = c.xy / c.w * 0.5 + 0.5;
    if (c.w > texelFetch(uHist, ivec2(clamp(uv, 0.0, 0.9999) * hs), 0).a) t1 = t; else t0 = t;
  }
  vec4 c = uPrevViewProj * vec4(O + R * t1, 1.0);
  vec2 uv = c.xy / c.w * 0.5 + 0.5;
  // rougher surfaces blur the reflection: average a few taps
  vec2 br = (rough * 0.9 + 0.02) * vec2(0.03 * uScreen.y * uScreen.z, 0.03) * clamp(t1 / max(c.w, 0.5), 0.15, 1.0);
  vec3 col = (texture(uHist, uv + br * vec2(0.7, 0.3)).rgb + texture(uHist, uv + br * vec2(-0.3, 0.7)).rgb + texture(uHist, uv + br * vec2(-0.7, -0.3)).rgb + texture(uHist, uv + br * vec2(0.3, -0.7)).rgb) * 0.25;
  vec2 e = smoothstep(vec2(0.0), vec2(0.07), uv) * smoothstep(vec2(0.0), vec2(0.07), 1.0 - uv);
  float w = e.x * e.y * (1.0 - smoothstep(0.82, 1.0, t1 / maxT)) * (1.0 - smoothstep(0.32, 0.5, rough));
  return vec4(min(col, vec3(40.0)), w);
}
void main() {
  float alpha = vTint.a;
  if (alpha < 0.999 && alpha <= ign(gl_FragCoord.xy)) discard;
  vec3 albedo = pow(vColor.rgb, vec3(2.2)) * vTint.rgb;
  float ao = vColor.a;
  int kind = vKind;
  float rough = clamp(vMat.x, 0.045, 1.0), metal = vMat.y, param = vMat.z;
  vec3 Ng = safeN(vNormal, vec3(0.0, 1.0, 0.0));
  if (!gl_FrontFacing) Ng = -Ng;
  vec3 N = Ng;
  float dist = length(vRel);
  vec3 V = -vRel / max(dist, 1e-4);
  bool thin = kind == K_LEAF || kind == K_GRASS;
  vec3 W = vRel + uCamPos.xyz;
  float det = 1.0 - smoothstep(uQuality.x * 0.5, uQuality.x, dist);
  float sss = 0.0, sheen = 0.0, trans = 0.0, h = 0.0, bk = 0.0;
  vec3 emit = vec3(0.0);
  if (kind == K_GLOW) { emit = albedo * (param * 16.0); albedo = vec3(0.0); }
  else if (kind == K_SKIN) { sss = 1.0; if (det > 0.0) { h = vnoise(vObj * 260.0); bk = 0.0006 * det; rough = clamp(rough + (h - 0.5) * 0.12 * det, 0.2, 1.0); } }
  else if (kind == K_CLOTH || kind == K_SILK) {
    sheen = kind == K_SILK ? 0.9 : 0.5; trans = 0.12;
    if (det > 0.0) { vec3 q = vObj * (kind == K_SILK ? 520.0 : 300.0); h = sin(q.x + q.z) * sin(q.y) * 0.5 + 0.5 + vnoise(vObj * 60.0) * 0.6; bk = 0.0012 * det; albedo *= 1.0 - 0.10 * det * (1.0 - vnoise(vObj * 34.0)); }
  }
  else if (kind == K_HAIR) { sheen = 0.25; if (det > 0.0) { h = vnoise(vec3(vObj.x * 320.0, vObj.y * 22.0, vObj.z * 320.0)); albedo *= mix(1.0, 0.72 + 0.5 * h, det); bk = 0.002 * det; } }
  else if (kind == K_LEATHER) { if (det > 0.0) { h = vnoise(vObj * 95.0) + 0.5 * vnoise(vObj * 210.0); bk = 0.0018 * det; rough = clamp(rough + (h - 0.75) * 0.22 * det, 0.15, 1.0); albedo *= mix(1.0, 0.82 + 0.24 * h, det); } }
  else if (kind == K_STEEL || kind == K_GOLD || kind == K_CHAIN || kind == K_RUST) {
    if (det > 0.0) {
      float w1 = vnoise(vObj * 16.0), w2 = vnoise(vec3(vObj.x * 60.0, vObj.y * 420.0, vObj.z * 60.0));
      rough = clamp(rough + ((w1 - 0.5) * 0.30 + (w2 - 0.5) * 0.10) * det, 0.06, 1.0);
      albedo *= mix(1.0, 0.86 + 0.24 * w1, det);
      if (kind == K_CHAIN) { vec3 q = vObj * 170.0; h = abs(sin(q.x + sin(q.y * 2.0) * 0.5)) * abs(sin(q.y)) + abs(sin(q.z)) * 0.5; bk = 0.004 * det; albedo *= 0.7 + 0.5 * h; }
      if (kind == K_RUST) { float rr = smoothstep(0.50, 0.68, vnoise(vObj * 13.0) * 0.6 + vnoise(vObj * 41.0) * 0.4); albedo = mix(albedo, vec3(0.105, 0.052, 0.03) * (0.6 + 0.8 * w2), rr); metal *= 1.0 - rr; rough = mix(rough, 0.92, rr); h = rr + w2 * 0.3; bk = 0.002 * det; }
    }
  }
  else if (kind == K_WOOD || kind == K_BARK) {
    if (det > 0.0) {
      float wv = vnoise(vObj * vec3(7.0, 1.6, 7.0)) * 7.0;
      float g = kind == K_WOOD ? sin(length(vObj.xz) * 70.0 + wv + vObj.y * 3.0) * 0.5 + 0.5 : vnoise(vec3(vObj.x * 26.0, vObj.y * 3.0, vObj.z * 26.0));
      float fine = vnoise(vec3(vObj.x * 150.0, vObj.y * 12.0, vObj.z * 150.0));
      h = g * 0.7 + fine * 0.3;
      albedo *= mix(1.0, 0.70 + 0.42 * h, det);
      rough = clamp(rough + (fine - 0.5) * 0.2 * det, 0.2, 1.0);
      bk = (kind == K_BARK ? 0.03 : 0.0015) * det;
    }
  }
  else if (kind == K_STONE || kind == K_CONCRETE || kind == K_TILE) {
    if (det > 0.0) {
      float n1 = vnoise(W * 1.0 + 3.3), n2 = vnoise(W * 5.25), n3 = vnoise(W * 27.0);
      h = n1 * 0.45 + n2 * 0.35 + n3 * 0.20;
      albedo *= mix(1.0, 0.70 + 0.60 * (n1 * 0.55 + n2 * 0.45), det);
      rough = clamp(rough + (n3 - 0.5) * 0.28 * det, 0.08, 1.0);
      bk = (kind == K_STONE ? 0.05 : kind == K_CONCRETE ? 0.012 : 0.004) * det;
      if (kind == K_TILE) {
        float ts = 0.25 * exp2(floor(param * 3.99));
        vec3 an = abs(Ng);
        vec2 tp = an.y > 0.6 ? W.xz : (an.x > an.z ? W.zy : W.xy);
        vec2 f = abs(fract(tp / ts) - 0.5);
        float edge = smoothstep(0.47, 0.495, max(f.x, f.y));
        albedo = mix(albedo, albedo * 0.35, edge * det);
        rough = mix(rough, 0.9, edge);
        h -= edge * 0.6; bk = 0.006 * det;
        albedo *= 0.94 + 0.12 * ihash(ivec3(floor(tp / ts), 3));
      }
    }
  }
  else if (kind == K_GROUND || kind == K_SAND || kind == K_SNOW) {
    if (det > 0.0) {
      float n1 = vnoise(W * 0.5 + 1.7), n2 = vnoise(W * 2.25), n3 = vnoise(W * 13.0), n4 = vnoise(W * 61.0);
      h = n2 * 0.5 + n3 * 0.3 + n4 * 0.2;
      albedo *= mix(1.0, 0.72 + 0.56 * (n1 * 0.5 + n2 * 0.3 + n3 * 0.2), det);
      bk = (kind == K_GROUND ? 0.035 : 0.012) * det;
      if (kind == K_SAND) { h += sin(W.x * (RIP * 3259.0) + W.z * (RIP * 1500.0) + n1 * 9.0) * 0.25; rough = clamp(rough - step(0.985, n4) * 0.5, 0.2, 1.0); }
      if (kind == K_SNOW) { sss = 0.8; rough = clamp(rough - step(0.975, n4) * 0.55, 0.15, 1.0); }
    }
  }
  else if (thin) {
    trans = 0.9; sss = 0.5;
    albedo *= 0.80 + 0.40 * vnoise(W * 1.0 + 17.0);
    N = safeN(mix(N, vec3(0.0, 1.0, 0.0), kind == K_GRASS ? 0.55 : 0.2), N);
  }
  else if (kind == K_WATER) { rough = 0.06; float t = uCamPos.w; h = vnoise(vec3(W.xz * 1.75 + t * 0.4, t * 0.3)) + 0.5 * vnoise(vec3(W.xz * 5.0 - t * 0.7, t * 0.5)); bk = 0.03; }
  vec3 dpx = dFdx(vRel), dpy = dFdy(vRel);
  float hx = dFdx(h), hy = dFdy(h);
  if (bk > 0.0 && abs(hx) + abs(hy) < 4.0) N = bumpN(N, dpx, dpy, hx * bk, hy * bk);

  Surf s;
  s.diff = albedo * (1.0 - metal);
  s.f0 = mix(vec3(0.04), albedo, metal);
  s.rough = rough; s.sss = sss; s.sheen = sheen; s.trans = trans;

  float viewZ = -dot(vec3(uView[0].z, uView[1].z, uView[2].z), vRel);
  vec3 L = uSunDir.xyz;
  float nlSun = dot(N, L);
  vec3 col = vec3(0.0);
  if (uSunColor.r + uSunColor.g + uSunColor.b > 0.0 && (nlSun > -0.4 || trans > 0.0)) {
    float sh = sunShadow(vRel, Ng, viewZ, clamp(dot(Ng, L), 0.0, 1.0));
    col = shade(s, N, V, L, uSunColor.rgb * sh);
  }

  if (uGrid.w > 0.0) {
    vec2 gc = (vRel.xz - uGrid.xy) * uGrid.z;
    if (gc.x >= 0.0 && gc.y >= 0.0 && gc.x < uGrid.w && gc.y < uGrid.w) {
      ivec2 cell = ivec2(gc);
      for (int hf = 0; hf < 2; hf++) {
        uvec4 ids = texelFetch(uLightGrid, ivec2(cell.x * 2 + hf, cell.y), 0);
        for (int k = 0; k < 4; k++) {
          uint id = ids[k];
          if (id >= 255u) break;
          Light l = uLights[id];
          vec3 lv = l.posRange.xyz - vRel;
          float d2 = dot(lv, lv), r = l.posRange.w;
          if (d2 > r * r) continue;
          vec3 ld = lv * inversesqrt(d2 + 1e-8);
          float w = d2 / (r * r);
          w = 1.0 - w * w; w *= w;
          float att = w / (d2 + l.extra.z * l.extra.z + 0.01);
          if (l.colorType.w > 0.5) {
            att *= smoothstep(l.dirCone.w, l.extra.y, dot(-ld, l.dirCone.xyz));
            if (att <= 0.0) continue;
            if (l.extra.x >= 0.0) att *= spotShadow(int(l.extra.x + 0.5), vRel, Ng);
          }
          col += shade(s, N, V, ld, l.colorType.rgb * att);
        }
        if (ids.w >= 255u) break;
      }
    }
  }

  float skyVis;
  vec3 irr = giIrr(vRel, N, skyVis);
  float aoS = 1.0;
  if (uMisc.z > 0.0) aoS = mix(1.0, texture(uAoTex, gl_FragCoord.xy * uScreen.zw).r, uMisc.z);
  float aoAll = ao * aoS;
  col += s.diff * irr * (aoAll / PI);
  float nv = max(dot(N, V), 1e-3);
  vec3 R = reflect(-V, N);
  vec3 env = skyColor(R, rough) * skyVis + irr * ((1.0 - skyVis) / PI);
  float so = clamp(pow(nv + aoAll, exp2(-16.0 * rough - 1.0)) - 1.0 + aoAll, 0.0, 1.0);
  if (uQuality.z > 0.0 && rough < 0.5 && !thin) {
    vec4 hit = ssr(vRel, R, Ng, rough);
    env = mix(env, hit.rgb, hit.a * uQuality.z);
  }
  col += env * envBRDF(s.f0, rough, nv) * so;
  col += emit;
  col += vec3(1.0, 0.85, 0.7) * vMisc.z;
  col += (albedo * 0.7 + vec3(0.035)) * vMisc.w * (0.3 + 0.7 * pow(1.0 - nv, 2.0));      // self glow with a brighter rim (first-person weapon stays readable in the dark)

  float f = fogAmount(vRel);
  col = mix(col, fogColorAt(-V), f);
  col = clamp(col, vec3(0.0), vec3(64.0));
  if (!(col.r + col.g + col.b >= 0.0)) col = vec3(0.0);
  if (uMisc.y > 0.5) col = grade(aces(col * uQuality.w), gl_FragCoord.xy * uScreen.zw, gl_FragCoord.xy);
  oColor = vec4(col, 1.0);
}
)GLSL";

const char* VS_SCREEN = R"GLSL(
out vec2 vUv;
void main() {
  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
  vUv = p;
  gl_Position = vec4(p * 2.0 - 1.0, 1.0, 1.0);
}
)GLSL";

const char* FS_SKY = R"GLSL(
in vec2 vUv;
layout(location=0) out vec4 oColor;
void main() {
  vec4 p = uInvViewProj * vec4(vUv * 2.0 - 1.0, 1.0, 1.0);
  vec3 d = normalize(p.xyz / p.w);
  vec3 c = skyColor(d, 0.0);
  float sd = dot(d, uSunDir.xyz);
  c += uSunColor.rgb * (smoothstep(uSunColor.w, uSunColor.w + 0.0012, sd) * 6.0);
  float cover = uSkyHorizon.w;
  if (cover > 0.0 && d.y > 0.01) {
    vec2 q = d.xz / (d.y + 0.08) * 1.6 + uWind.xy * (uCamPos.w * 0.01);
    float n = vnoise(vec3(q, 1.0)) * 0.5 + vnoise(vec3(q * 2.3, 5.0)) * 0.3 + vnoise(vec3(q * 5.9, 9.0)) * 0.2;
    float cl = smoothstep(1.0 - cover, 1.0 - cover + 0.28, n) * smoothstep(0.01, 0.18, d.y);
    float lit = 0.55 + 0.45 * smoothstep(1.0 - cover + 0.30, 1.0 - cover, n);
    vec3 cc = (uSkyHorizon.rgb * 0.8 + uSunColor.rgb * 0.10) * uSkyZenith.w * lit + uSunColor.rgb * pow(max(sd, 0.0), 12.0) * 0.25;
    c = mix(c, cc, cl * 0.9);
  }
  float f = uFogParams.w * (1.0 - smoothstep(0.0, 0.20, d.y)) * clamp(uFogColor.w * 60.0, 0.0, 1.0);
  vec3 fogc = fogColorAt(d);
  c = mix(c, fogc, f);
  // distant mountains: three ridgelines painted on the sky (far = tall and hazy, near = low and dark)
  float el = d.y / max(length(d.xz), 1e-4);
  if (uMount.x > 0.0 && el < 0.30 * uMount.x) {
    float az = atan(d.x, d.z);
    vec3 lit = uSkyHorizon.rgb * uSkyZenith.w * 0.75 + uSunColor.rgb * 0.07;
    for (int L = 0; L < 3; L++) {
      float fl = float(L), k = 3.0 + fl * 2.0, ph = fl * 2.4 + 0.7;
      // integer frequencies of |sin(n az / 2)| are seamless around the horizon
      float ridge = 0.42 + 0.30 * abs(sin(az * k * 0.5 + ph)) + 0.20 * abs(sin(az * (k * 2.0 + 1.0) * 0.5 + ph * 2.0)) + 0.10 * abs(sin(az * (k * 5.0 + 2.0) * 0.5 + ph * 3.0));
      vec3 rp = vec3(d.x, 0.0, d.z) / max(length(d.xz), 1e-4);
      ridge += (vnoise(rp * (9.0 + fl * 6.0) + fl * 13.0) - 0.5) * 0.16 + (vnoise(rp * (31.0 + fl * 17.0) + fl * 29.0) - 0.5) * 0.07;
      float top = ridge * (0.26 - fl * 0.045) * uMount.x;
      float m = smoothstep(top, top - 0.003, el);
      vec3 mc = uMountColor.rgb * lit * (1.0 - 0.10 * clamp(1.0 - el / max(top, 1e-3), 0.0, 1.0));
      float haze = (0.70 - fl * 0.19) * clamp(uFogColor.w * 220.0, 0.25, 1.0);
      c = mix(c, mix(mc, fogc, haze), m);
    }
  }
  if (uMisc.y > 0.5) c = grade(aces(c * uQuality.w), vUv, gl_FragCoord.xy);
  oColor = vec4(c, 1.0);
}
)GLSL";

const char* FS_AO = R"GLSL(
in vec2 vUv;
layout(location=0) out vec4 oColor;
uniform sampler2D uDepth;
uniform vec4 uAoParam;
float viewZ(vec2 uv) {
  float z = texture(uDepth, uv).r * 2.0 - 1.0;
  return 2.0 * uProj.x * uProj.y / (uProj.y + uProj.x - z * (uProj.y - uProj.x));
}
vec3 viewPos(vec2 uv) {
  float z = viewZ(uv);
  return vec3((uv * 2.0 - 1.0) * uProj.zw * z, -z);
}
void main() {
  vec3 p = viewPos(vUv);
  if (p.z < -uProj.y * 0.98) { oColor = vec4(1.0); return; }
  vec2 px = uAoParam.zw;
  vec3 pr = viewPos(vUv + vec2(px.x, 0.0)), pl = viewPos(vUv - vec2(px.x, 0.0));
  vec3 pu = viewPos(vUv + vec2(0.0, px.y)), pd = viewPos(vUv - vec2(0.0, px.y));
  vec3 dx = abs(pr.z - p.z) < abs(p.z - pl.z) ? pr - p : p - pl;
  vec3 dy = abs(pu.z - p.z) < abs(p.z - pd.z) ? pu - p : p - pd;
  vec3 n = normalize(cross(dx, dy));
  float rad = uAoParam.x;
  float rpx = rad / (-p.z * uProj.w) * 0.5 / px.y;
  float maxPx = 72.0;
  if (rpx > maxPx) { rad *= maxPx / rpx; rpx = maxPx; }
  if (rpx < 1.0) { oColor = vec4(1.0); return; }
  float ang = ign(gl_FragCoord.xy + uMisc.x * 3.7) * 6.2831853;
  float occ = 0.0;
  const int NS = 10;
  for (int i = 0; i < NS; i++) {
    float t = (float(i) + 0.5) / float(NS);
    float a = ang + float(i) * 2.39996;
    vec2 o = vec2(cos(a), sin(a)) * (sqrt(t) * rpx) * px;
    vec3 q = viewPos(vUv + o) - p;
    float d2 = dot(q, q);
    float nd = dot(q, n) - 0.02 * -p.z * 0.02;
    float w = clamp(1.0 - d2 / (rad * rad), 0.0, 1.0);
    occ += clamp(nd, 0.0, 1.0) * inversesqrt(d2 + 1e-4) * w;
  }
  float aoV = clamp(1.0 - occ * (uAoParam.y / float(NS)), 0.0, 1.0);
  oColor = vec4(aoV, -p.z, 0.0, 1.0);
}
)GLSL";

const char* FS_BLUR = R"GLSL(
in vec2 vUv;
layout(location=0) out vec4 oColor;
uniform sampler2D uTex;
uniform vec4 uDir;
void main() {
  vec2 c = texture(uTex, vUv).rg;
  float sum = c.r * 0.30, w = 0.30;
  float tol = 0.06 * c.g + 0.02;
  for (int i = 1; i <= 3; i++) {
    float k = i == 1 ? 0.22 : i == 2 ? 0.10 : 0.03;
    for (int s = -1; s <= 1; s += 2) {
      vec2 t = texture(uTex, vUv + uDir.xy * (float(i) * float(s))).rg;
      float ww = k * step(abs(t.g - c.g), tol);
      sum += t.r * ww; w += ww;
    }
  }
  oColor = vec4(sum / w, c.g, 0.0, 1.0);
}
)GLSL";

const char* FS_DOWN = R"GLSL(
in vec2 vUv;
layout(location=0) out vec4 oColor;
uniform sampler2D uTex;
uniform vec4 uDir;
void main() {
  vec2 t = uDir.xy;
  vec3 a = texture(uTex, vUv + t * vec2(-2.0, -2.0)).rgb, b = texture(uTex, vUv + t * vec2(0.0, -2.0)).rgb, c = texture(uTex, vUv + t * vec2(2.0, -2.0)).rgb;
  vec3 d = texture(uTex, vUv + t * vec2(-2.0, 0.0)).rgb, e = texture(uTex, vUv).rgb, f = texture(uTex, vUv + t * vec2(2.0, 0.0)).rgb;
  vec3 g = texture(uTex, vUv + t * vec2(-2.0, 2.0)).rgb, h = texture(uTex, vUv + t * vec2(0.0, 2.0)).rgb, i = texture(uTex, vUv + t * vec2(2.0, 2.0)).rgb;
  vec3 j = texture(uTex, vUv + t * vec2(-1.0, -1.0)).rgb, k = texture(uTex, vUv + t * vec2(1.0, -1.0)).rgb;
  vec3 l = texture(uTex, vUv + t * vec2(-1.0, 1.0)).rgb, m = texture(uTex, vUv + t * vec2(1.0, 1.0)).rgb;
  vec3 col;
  if (uDir.z > 0.5) {
    vec3 g0 = (a + b + d + e) * 0.25, g1 = (b + c + e + f) * 0.25, g2 = (d + e + g + h) * 0.25, g3 = (e + f + h + i) * 0.25, g4 = (j + k + l + m) * 0.25;
    float w0 = 1.0 / (1.0 + lum(g0)), w1 = 1.0 / (1.0 + lum(g1)), w2 = 1.0 / (1.0 + lum(g2)), w3 = 1.0 / (1.0 + lum(g3)), w4 = 1.0 / (1.0 + lum(g4));
    col = (g0 * w0 * 0.125 + g1 * w1 * 0.125 + g2 * w2 * 0.125 + g3 * w3 * 0.125 + g4 * w4 * 0.5) / (w0 * 0.125 + w1 * 0.125 + w2 * 0.125 + w3 * 0.125 + w4 * 0.5);
    col = min(col, vec3(64.0));
  } else {
    col = e * 0.125 + (a + c + g + i) * 0.03125 + (b + d + f + h) * 0.0625 + (j + k + l + m) * 0.125;
  }
  oColor = vec4(col, 1.0);
}
)GLSL";

const char* FS_UP = R"GLSL(
in vec2 vUv;
layout(location=0) out vec4 oColor;
uniform sampler2D uTex;
uniform vec4 uDir;
void main() {
  vec2 t = uDir.xy;
  vec3 c = texture(uTex, vUv).rgb * 4.0;
  c += (texture(uTex, vUv + vec2(t.x, 0.0)).rgb + texture(uTex, vUv - vec2(t.x, 0.0)).rgb + texture(uTex, vUv + vec2(0.0, t.y)).rgb + texture(uTex, vUv - vec2(0.0, t.y)).rgb) * 2.0;
  c += texture(uTex, vUv + t).rgb + texture(uTex, vUv - t).rgb + texture(uTex, vUv + vec2(t.x, -t.y)).rgb + texture(uTex, vUv + vec2(-t.x, t.y)).rgb;
  oColor = vec4(c * (uDir.w / 16.0), 1.0);
}
)GLSL";

const char* FS_SHAFT = R"GLSL(
in vec2 vUv;
layout(location=0) out vec4 oColor;
uniform sampler2D uDepth;
uniform sampler2DArrayShadow uShadowMap;
uniform sampler2DShadow uSpotMap;
uniform mat4 uSpotMat[4];
uniform vec4 uShaft;
void main() {
  float z = texture(uDepth, vUv).r;
  vec4 p = uInvViewProj * vec4(vUv * 2.0 - 1.0, z * 2.0 - 1.0, 1.0);
  vec3 rel = p.xyz / p.w;
  float full = length(rel);
  vec3 dir = rel / max(full, 1e-4);
  float dist = min(full, uShaft.x);
  float jit = ign(gl_FragCoord.xy + uMisc.x * 5.3);
  vec3 fwd = -vec3(uView[0].z, uView[1].z, uView[2].z);
  float sun = 0.0, wsum = 0.0;
  if (uShadowInfo.y > 0.5) {
    const int NS = 16;
    float stp = dist / float(NS);
    for (int i = 0; i < NS; i++) {
      vec3 q = dir * ((float(i) + jit) * stp);
      float w = exp(-uFogParams.x * (q.y + uFogParams.y)) + 1e-4;
      float vz = dot(fwd, q);
      int c = vz < uCascade.x ? 0 : vz < uCascade.y ? 1 : vz < uCascade.z ? 2 : 3;
      float sh = 1.0;
      if (float(c) < uShadowInfo.y) { vec3 sc = (uShadowMat[c] * vec4(q, 1.0)).xyz; sh = texture(uShadowMap, vec4(sc.xy, float(c), sc.z)); }
      sun += sh * w; wsum += w;
    }
  }
  vec3 spot = vec3(0.0);
  int nl = int(uShaft.z + 0.5);
  for (int j = 0; j < 4; j++) {
    if (j >= nl) break;
    Light l = uLights[j];
    float b = dot(dir, l.posRange.xyz);
    float disc = b * b - dot(l.posRange.xyz, l.posRange.xyz) + l.posRange.w * l.posRange.w;
    if (disc <= 0.0) continue;
    float sq = sqrt(disc);
    float t0 = max(b - sq, 0.0), t1 = min(b + sq, full);
    if (t1 <= t0) continue;
    float stp = (t1 - t0) / 8.0;
    for (int i = 0; i < 8; i++) {
      vec3 q = dir * (t0 + (float(i) + jit) * stp);
      vec3 lv = l.posRange.xyz - q;
      float d2 = dot(lv, lv), r = l.posRange.w;
      vec3 ld = lv * inversesqrt(d2 + 1e-6);
      float ww = d2 / (r * r); ww = max(1.0 - ww * ww, 0.0); ww *= ww;
      float att = ww / (d2 + 0.25);
      if (l.colorType.w > 0.5) {
        att *= smoothstep(l.dirCone.w, l.extra.y, dot(-ld, l.dirCone.xyz));
        if (att > 0.0 && l.extra.x >= 0.0) { vec4 sc = uSpotMat[int(l.extra.x + 0.5)] * vec4(q, 1.0); if (sc.w > 0.0) att *= texture(uSpotMap, sc.xyz / sc.w); }
      }
      float dens = uFogColor.w * exp(-uFogParams.x * (q.y + uFogParams.y));
      spot += l.colorType.rgb * (att * stp * uShaft.y * (0.004 + dens * 2.0));
    }
  }
  oColor = vec4(spot, wsum > 0.0 ? sun / wsum : 1.0);
}
)GLSL";

// 把這一格的畫面縮成一半存起來，下一格的倒影要用：rgb 顏色、a 離鏡頭多遠（四個點裡最近的那個，細的東西才不會漏掉）
const char* FS_HIST = R"GLSL(
in vec2 vUv;
layout(location=0) out vec4 oColor;
uniform sampler2D uScene;
uniform sampler2D uDepth;
void main() {
  vec2 px = uScreen.zw * 0.5;
  float d = min(min(texture(uDepth, vUv + vec2(-px.x, -px.y)).r, texture(uDepth, vUv + vec2(px.x, -px.y)).r), min(texture(uDepth, vUv + vec2(-px.x, px.y)).r, texture(uDepth, vUv + vec2(px.x, px.y)).r));
  float z = d * 2.0 - 1.0;
  float vz = 2.0 * uProj.x * uProj.y / (uProj.y + uProj.x - z * (uProj.y - uProj.x));
  vec3 c = texture(uScene, vUv).rgb;
  if (!(c.r + c.g + c.b >= 0.0)) c = vec3(0.0);
  oColor = vec4(min(c, vec3(48.0)), vz);
}
)GLSL";

const char* FS_LUMA = R"GLSL(
in vec2 vUv;
layout(location=0) out vec4 oColor;
uniform sampler2D uTex;
uniform vec4 uDir;
void main() {
  float s = 0.0, w = 0.0;
  for (int j = 0; j < 6; j++) for (int i = 0; i < 6; i++) {
    vec2 uv = (vec2(float(i), float(j)) + 0.5) / 6.0;
    vec2 d = uv - 0.5;
    float ww = 1.0 - 0.6 * dot(d, d) * 2.0;
    s += log(max(lum(texture(uTex, uv).rgb), 1e-4)) * ww; w += ww;
  }
  oColor = vec4(s / w, 0.0, 0.0, uDir.x);
}
)GLSL";

const char* FS_POST = R"GLSL(
in vec2 vUv;
layout(location=0) out vec4 oColor;
uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform sampler2D uShaftTex;
uniform sampler2D uDepth;
uniform sampler2D uLumaTex;
uniform vec4 uPost;
uniform vec4 uPost2;
void main() {
  vec3 c = texture(uScene, vUv).rgb;
  if (uPost.z > 0.0) {
    vec2 t = uScreen.zw;
    vec3 n = texture(uScene, vUv + vec2(0.0, t.y)).rgb + texture(uScene, vUv - vec2(0.0, t.y)).rgb + texture(uScene, vUv + vec2(t.x, 0.0)).rgb + texture(uScene, vUv - vec2(t.x, 0.0)).rgb;
    c = max(c + (c - n * 0.25) * uPost.z, 0.0);
  }
  if (uPost.y > 0.0) {
    vec2 st = uScreen.zw * 1.5;
    vec4 sh = (texture(uShaftTex, vUv + st) + texture(uShaftTex, vUv - st) + texture(uShaftTex, vUv + vec2(st.x, -st.y)) + texture(uShaftTex, vUv + vec2(-st.x, st.y))) * 0.25;
    float z = texture(uDepth, vUv).r;
    vec4 p = uInvViewProj * vec4(vUv * 2.0 - 1.0, z * 2.0 - 1.0, 1.0);
    vec3 rel = p.xyz / p.w;
    vec3 dir = normalize(rel);
    float f = z >= 1.0 ? uFogParams.w * (1.0 - smoothstep(0.0, 0.20, dir.y)) * clamp(uFogColor.w * 60.0, 0.0, 1.0) : fogAmount(rel);
    float sd = max(dot(dir, uSunDir.xyz), 0.0);
    vec3 sunIn = uSunColor.rgb * (pow(sd, 8.0) * uFogParams.z);
    c = max(c + sunIn * (f * (sh.a - 1.0) * uPost.y), 0.0);
    c += sh.rgb;
  }
  if (uPost.x > 0.0) c += texture(uBloom, vUv).rgb * uPost.x;
  float ev = uPost2.x;
  if (uPost2.y > 0.0) ev *= clamp(uPost2.y / max(exp(texture(uLumaTex, vec2(0.5)).r), 1e-3), uPost2.z, uPost2.w);
  oColor = vec4(grade(aces(c * ev), vUv, gl_FragCoord.xy), 1.0);
}
)GLSL";

// 探針重新打光：每個像素是一條預先算好的射線（打到的位置、法線、顏色），這裡算那一點現在有多亮
const char* FS_GI_LIGHT = R"GLSL(
in vec2 vUv;
layout(location=0) out vec4 oColor;
uniform sampler2D uHitA;
uniform sampler2D uHitB;
uniform sampler2DArrayShadow uShadowMap;
uniform usampler2D uLightGrid;
uniform sampler3D uGiSelf;
uniform vec4 uGiSrc;
uniform vec4 uGiBaseSel;
uniform vec4 uGiLay;
vec3 octDecode(vec2 e) {
  vec3 v = vec3(e.x, 1.0 - abs(e.x) - abs(e.y), e.y);
  float t = max(-v.y, 0.0);
  v.x += v.x >= 0.0 ? -t : t; v.z += v.z >= 0.0 ? -t : t;
  return normalize(v);
}
void main() {
  ivec2 px = ivec2(gl_FragCoord.xy);
  vec4 ha = texelFetch(uHitA, px, 0);
  vec4 hb = texelFetch(uHitB, px, 0);
  int rays = int(uGiLay.x + 0.5), perRow = int(uGiLay.y + 0.5);
  int probe = px.y * perRow + px.x / rays;
  int ray = px.x - (px.x / rays) * rays;
  int nx = int(uGiDim.x + 0.5), ny = int(uGiDim.y + 0.5);
  ivec3 n3 = ivec3(uGiDim.xyz + 0.5);
  ivec3 slot = ivec3(probe % nx, (probe / nx) % ny, probe / (nx * ny));
  ivec3 pc = (slot - ivec3(uGiBaseSel.xyz + 0.5) + n3) % n3;
  vec3 origin = uGiSrc.xyz + vec3(pc) / uGiSrc.w;
  float fi = float(ray) + 0.5;
  float cy = 1.0 - 2.0 * fi / float(rays), sy = sqrt(max(1.0 - cy * cy, 0.0));
  vec3 dir = vec3(cos(2.39996323 * fi) * sy, cy, sin(2.39996323 * fi) * sy);
  float t = hb.a;
  if (t < 0.0) { oColor = vec4(skyColor(dir, 0.25), 1.0); return; }
  if (ha.a < 0.004) { oColor = vec4(0.0, 0.0, 0.0, -1.0); return; }
  vec3 rel = origin + dir * t;
  vec3 N = octDecode(hb.rg);
  vec3 alb = pow(ha.rgb, vec3(2.2));
  vec3 col = alb * hb.b;
  float nl = max(dot(N, uSunDir.xyz), 0.0);
  if (nl > 0.0 && uSunColor.r + uSunColor.g + uSunColor.b > 0.0) {
    float sh = ha.a > 0.75 ? 1.0 : 0.0;
    for (int c = 0; c < 4; c++) {
      if (float(c) >= uShadowInfo.y) break;
      vec3 sc = (uShadowMat[c] * vec4(rel + N * (uCascadeTexel[c] * 2.0), 1.0)).xyz;
      if (all(greaterThan(sc.xy, vec2(0.02))) && all(lessThan(sc.xy, vec2(0.98))) && sc.z < 1.0) { sh = texture(uShadowMap, vec4(sc.xy, float(c), sc.z)); break; }
    }
    col += alb * uSunColor.rgb * (nl * sh / PI);
  }
  if (uGrid.w > 0.0) {
    vec2 gc = (rel.xz - uGrid.xy) * uGrid.z;
    if (gc.x >= 0.0 && gc.y >= 0.0 && gc.x < uGrid.w && gc.y < uGrid.w) {
      ivec2 cell = ivec2(gc);
      for (int hf = 0; hf < 2; hf++) {
        uvec4 ids = texelFetch(uLightGrid, ivec2(cell.x * 2 + hf, cell.y), 0);
        for (int k = 0; k < 4; k++) {
          uint id = ids[k];
          if (id >= 255u) break;
          Light l = uLights[id];
          vec3 lv = l.posRange.xyz - rel;
          float d2 = dot(lv, lv), r = l.posRange.w;
          if (d2 > r * r) continue;
          vec3 ld = lv * inversesqrt(d2 + 1e-6);
          float w = d2 / (r * r); w = 1.0 - w * w; w *= w;
          float att = w / (d2 + l.extra.z * l.extra.z + 0.01);
          if (l.colorType.w > 0.5) att *= smoothstep(l.dirCone.w, l.extra.y, dot(-ld, l.dirCone.xyz));
          col += alb * l.colorType.rgb * (att * max(dot(N, ld), 0.0) / PI);
        }
        if (ids.w >= 255u) break;
      }
    }
  }
  vec3 g = (rel + N * (0.5 / uGiSrc.w) - uGiSrc.xyz) * uGiSrc.w;
  vec3 bounce = hemiIrr(N) * 0.5;
  if (all(greaterThan(g, vec3(0.0))) && all(lessThan(g, uGiDim.xyz - 1.0))) {
    vec4 a = texture(uGiSelf, (g + uGiBaseSel.xyz + 0.5) / uGiDim.xyz);
    if (a.a > 0.02) bounce = a.rgb / a.a;
  }
  col += alb * bounce * (uGiLay.z / PI);
  oColor = vec4(col, 0.0);
}
)GLSL";

const char* FS_GI_SUM = R"GLSL(
in vec2 vUv;
layout(location=0) out vec4 oA;
layout(location=1) out vec4 oB;
uniform sampler2D uRadiance;
uniform vec4 uGiLay;
uniform vec4 uGiSum;
void main() {
  ivec2 px = ivec2(gl_FragCoord.xy);
  int nx = int(uGiDim.x + 0.5), ny = int(uGiDim.y + 0.5);
  int probe = px.x + px.y * nx + int(uGiSum.x + 0.5) * nx * ny;
  int rays = int(uGiLay.x + 0.5), perRow = int(uGiLay.y + 0.5);
  ivec2 base = ivec2((probe % perRow) * rays, probe / perRow);
  vec3 l0 = vec3(0.0), l1 = vec3(0.0);
  float sky = 0.0, back = 0.0;
  for (int i = 0; i < 64; i++) {
    if (i >= rays) break;
    vec4 r = texelFetch(uRadiance, base + ivec2(i, 0), 0);
    if (r.a < -0.5) { back += 1.0; continue; }
    float fi = float(i) + 0.5;
    float cy = 1.0 - 2.0 * fi / float(rays), sy = sqrt(max(1.0 - cy * cy, 0.0));
    vec3 dir = vec3(cos(2.39996323 * fi) * sy, cy, sin(2.39996323 * fi) * sy);
    l0 += r.rgb;
    l1 += dir * lum(r.rgb);
    sky += r.a;
  }
  float n = float(rays);
  float valid = back > n * 0.25 ? 0.0 : 1.0;
  float live = max(n - back, 1.0);
  oA = vec4(l0 * (PI / live) * valid, valid);
  oB = vec4(l1 * (PI / live), sky / live) * valid;
}
)GLSL";

const char* VS_FX = R"GLSL(
layout(location=0) in vec3 aPos;
layout(location=1) in vec4 aColor;
layout(location=2) in vec3 aUv;
out vec4 vColor;
out vec3 vUv;
out vec3 vRel;
void main() {
  vColor = aColor;
  vUv = aUv;
  vRel = aPos;
  gl_Position = uViewProj * vec4(aPos, 1.0);
}
)GLSL";

const char* FS_FX = R"GLSL(
in vec4 vColor;
in vec3 vUv;
in vec3 vRel;
layout(location=0) out vec4 oColor;
void main() {
  vec2 d = vUv.xy * 2.0 - 1.0;
  float a;
  if (vUv.z < 0.5) { a = max(1.0 - dot(d, d), 0.0); a *= a; }
  else if (vUv.z < 1.5) { a = 1.0 - abs(d.y); a *= a * (1.0 - vUv.x); }
  else if (vUv.z < 2.5) { float r = length(d); a = smoothstep(1.0, 0.86, r) * smoothstep(0.55, 0.86, r); }
  else { float e = 1.0 - abs(d.y), t = 1.0 - vUv.x; a = (e * e * e * e * 0.92 + e * 0.05) * t * t; }
  vec3 c = vColor.rgb * (a * vColor.a) * (1.0 - fogAmount(vRel));
  if (uMisc.y > 0.5) c = c * uQuality.w / (1.0 + c * uQuality.w);
  oColor = vec4(c, 0.0);
}
)GLSL";

}  // namespace mo::glsl
