// Laterne als HLSL-Shader (Direct3D 11, Shader-Modell 5), übertragen aus LaterneShader.swift (Metal).
// Alles in Punkten (Pixel / Skalierung), vormultipliziertes Alpha: Ausgabe-Alpha 0 = addieren, sonst darüber malen.
#pragma once
static const char* laterneHLSL = R"HLSL(
cbuffer Bild : register(b0) {
  float2 groesse; float dpr; float mitteY;
  float4 fleckPos[3];
  float4 fleckFarbe[3];
  float4 rauch[3];
  float zeitKurz; float einblend; float hell; float frei;
  float4 grundA; float4 grundM; float4 grundE;
};
static const float2 QUAD[6] = { float2(-1,-1), float2(1,-1), float2(1,1), float2(-1,-1), float2(1,1), float2(-1,1) };
static const float2 VOLL[3] = { float2(-1,-1), float2(3,-1), float2(-1,3) };
float4 ndc(float2 p) { return float4(p.x / groesse.x * 2. - 1., 1. - p.y / groesse.y * 2., 0, 1); }
float h2(float2 p) { p = frac(p * float2(.1031, .1030)); p += dot(p, p.yx + 33.33); return frac((p.x + p.y) * p.x); }

SamplerState sm : register(s0);

// ---- Grund: Verlauf, gemalte Flecken, Rauch ----
struct VollOut { float4 pos : SV_Position; float2 p : TEXCOORD0; };
VollOut vollV(uint vid : SV_VertexID) {
  VollOut o; float2 v = VOLL[vid]; o.pos = float4(v, 0, 1); o.p = float2((v.x * .5 + .5) * groesse.x, (.5 - v.y * .5) * groesse.y); return o; }
float3 grund(float t) {
  float3 a = grundA.rgb, m = grundM.rgb, e = grundE.rgb;
  return t < .6 ? lerp(a, m, t / .6) : lerp(m, e, min(1., (t - .6) / .4)); }
Texture2D rauch0 : register(t0); Texture2D rauch1 : register(t1); Texture2D rauch2 : register(t2);
float4 rauchProbe(int k, float2 uv) { return k == 0 ? rauch0.SampleLevel(sm, uv, 0) : k == 1 ? rauch1.SampleLevel(sm, uv, 0) : rauch2.SampleLevel(sm, uv, 0); }
float4 grundF(VollOut i) : SV_Target {
  float W = groesse.x, H = groesse.y, M = max(W, H);
  float3 c = grund(length(i.p - float2(W * .5, H * mitteY)) / (M * .85));
  [unroll] for (int k = 0; k < 3; k++) {
    float4 fp = fleckPos[k]; if (fp.z <= 0.) continue;
    float t = length(i.p - fp.xy) / fp.z;
    float a = t < .5 ? lerp(fp.w, fp.w * .38, t / .5) : lerp(fp.w * .38, 0., min(1., (t - .5) / .5));
    c = lerp(c, fleckFarbe[k].rgb, a);
  }
  [unroll] for (int k2 = 0; k2 < 3; k2++) {
    float4 r = rauch[k2]; if (r.z <= 0.) continue;
    float2 d = i.p - r.xy; float s = sin(-r.w), co = cos(-r.w);
    float2 l = float2(co * d.x - s * d.y, s * d.x + co * d.y);
    float2 uv = float2(l.x / r.z + .5, l.y / (r.z * .5) + .5);
    if (any(uv < 0.) || any(uv > 1.)) continue;
    float4 q = rauchProbe(k2, uv);
    float3 src = q.rgb * .16;
    c = src + c - src * c;
  }
  return float4(c, 1);
}
Texture2D grundT : register(t0);
float4 grundKopieF(VollOut i) : SV_Target { return float4(grundT.SampleLevel(sm, i.p / groesse, 0).rgb, 1); }

// ---- Leuchtpunkte ----
struct Sprite { float4 a; float4 b; };
StructuredBuffer<Sprite> sprites : register(t0);
struct SpriteOut { float4 pos : SV_Position; float2 v : TEXCOORD0; float4 farbe : COLOR0; float art : TEXCOORD1; };
SpriteOut spriteV(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
  SpriteOut o; Sprite q = sprites[iid]; float2 c = QUAD[vid];
  float2 p = q.b.w < .5 ? q.a.xy + c * q.a.z : q.a.xy + (c * .5 + .5) * q.a.z;
  o.pos = ndc(p); o.v = c; o.farbe = float4(q.b.rgb, q.a.w); o.art = q.b.w; return o; }
float4 spriteF(SpriteOut i) : SV_Target {
  if (i.art > .5) return float4(i.farbe.rgb * i.farbe.a, i.farbe.a);
  float r = length(i.v); if (r >= 1.) discard;
  float a = r < .12 ? lerp(1., .55, r / .12) : r < .35 ? lerp(.55, .14, (r - .12) / .23) : lerp(.14, 0., (r - .35) / .65);
  return float4(i.farbe.rgb * a * i.farbe.a, 0.);
}

// ---- Linien: leichte Bögen, 8 Stücke je Linie ----
struct Linie { float4 ab; float4 p; float4 farbe; };
StructuredBuffer<Linie> linien : register(t0);
struct LinieOut { float4 pos : SV_Position; float quer : TEXCOORD0; float halb : TEXCOORD1; float4 farbe : COLOR0; float addieren : TEXCOORD2; };
LinieOut linieV(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
  LinieOut o; Linie L = linien[iid];
  float2 qa = L.ab.xy, qb = L.ab.zw; float seite = L.p.x, breite = L.p.y;
  uint seg = vid / 6, ecke = vid % 6;
  float2 d = qb - qa; float2 k = (qa + qb) * .5 + float2(-d.y, d.x) * .12 * seite;
  float t0 = float(seg) / 8., t1 = float(seg + 1) / 8.;
  float u0 = 1. - t0, u1 = 1. - t1;
  float2 p0 = u0*u0*qa + 2.*u0*t0*k + t0*t0*qb, p1 = u1*u1*qa + 2.*u1*t1*k + t1*t1*qb;
  float2 r = p1 - p0; float lr = length(r); r = lr > 1e-4 ? r / lr : float2(1, 0);
  float2 n = float2(-r.y, r.x);
  float halb = max(breite, 1. / dpr) * .5 + .75 / dpr;
  bool ende = (ecke == 1 || ecke == 2 || ecke == 4); float s = (ecke == 2 || ecke == 4 || ecke == 5) ? 1. : -1.;
  float2 p = (ende ? p1 : p0) + n * s * halb;
  o.pos = ndc(p); o.quer = s * halb; o.halb = max(breite, 1. / dpr) * .5; o.farbe = float4(L.farbe.rgb, L.p.z); o.addieren = L.p.w;
  return o; }
float4 linieF(LinieOut i) : SV_Target {
  float deckung = saturate((i.halb - abs(i.quer)) * dpr + .5);
  float a = i.farbe.a * deckung;
  return float4(i.farbe.rgb * a, i.addieren > .5 ? 0. : a); }

// ---- Abschluss: Körnung (überlagern), Rand, Einblenden ----
Texture2D szeneT : register(t0);
float4 abschlussF(VollOut i) : SV_Target {
  float W = groesse.x, H = groesse.y;
  float3 d = szeneT.Load(int3(int2(i.pos.xy), 0)).rgb;
  float n = h2(floor(fmod(i.p * dpr, 440.)));
  float3 ov = float3(d.x < .5 ? 2. * d.x * n : 1. - 2. * (1. - d.x) * (1. - n),
                     d.y < .5 ? 2. * d.y * n : 1. - 2. * (1. - d.y) * (1. - n),
                     d.z < .5 ? 2. * d.z * n : 1. - 2. * (1. - d.z) * (1. - n));
  d = lerp(d, ov, .05);
  float t = saturate((length(i.p - float2(W, H) * .5) - min(W, H) * .35) / (max(W, H) * .75 - min(W, H) * .35));
  d *= 1. - .7 * t;
  return float4(d * einblend * hell, 1); }
)HLSL";
