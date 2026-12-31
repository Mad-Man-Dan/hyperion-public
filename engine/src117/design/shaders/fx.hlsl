// fx.hlsl -- what the design engine draws over the game's frame (design_draw.cpp): the units' paths and
// the effects' shapes, each one quad the vertex shader builds from a list of primitives in a
// storage buffer, its shape worked out at each pixel from its distance to it. One draw for each
// run of the list in one blend, added light or laid over.
//
// Built by tools/build_design_x64.py with dxc, to DXIL for Direct3D 12 and to SPIR-V for Vulkan. The
// registers follow SDL_GPU's layout: a vertex shader's storage buffers in space 0 (set 0) and its
// uniforms in space 1 (set 1), a fragment shader's textures in space 2 (set 2) and its uniforms in
// space 3 (set 3).

struct FxPrim
{
  float4 head;  // kind, blend (0 added, 1 over), dashes; a line's round caps (1 its start, 2 its end)
  float4 at;    // the centre x, y; a line's ends, a triangle's first two corners
  float4 axes;  // a circle's x axis and y axis in pixels, its radius long; a line's widths (its
                // own, its core's, its edge's); a triangle's third corner
  float4 ring;  // the inner radius over the outer, the arc's first and last angle, its turn
  float4 c0;    // straight r, g, b, a
  float4 c1;
  float4 c2;
  float4 clip;  // x0, y0, x1, y1 in the target
};

// The kinds (design_engine.h, DesignPrimKind).
static const int KIND_GLOW = 0;
static const int KIND_DOT = 1;
static const int KIND_RING = 2;
static const int KIND_LINE = 3;
static const int KIND_STAR = 4;
static const int KIND_TRI = 5;
static const int KIND_WASH = 6;
static const int KIND_RIBBON = 7;
static const int KIND_DECAL = 8;
static const int KIND_PUFF = 9;
static const int KIND_SPRITE = 10;
static const int KIND_OUTLINE = 11;
static const int KIND_GHOST = 12;

// An emitter's sprite looks (design_emit.cpp, kMaterials).
static const int MAT_SOFT = 0;
static const int MAT_SQUARE = 1;
static const int MAT_FLAME = 2;
static const int MAT_CLUMP = 3;
static const int MAT_TONGUE = 4;
static const int MAT_MIST = 5;
static const int MAT_SMOKE = 6;
static const int MAT_ARC = 7;

[[vk::binding(0, 0)]] StructuredBuffer<FxPrim> gPrims : register(t0, space0);

[[vk::binding(0, 1)]] cbuffer FxTarget : register(b0, space1)
{
  float2 gTarget;  // the target's size in pixels
  float2 gUnused;
};

// The classic console's mask at the game's pixels, 1 where the console is drawn, so nothing is
// drawn over it; where the game's frame is in the target; and whether an effect is drawn in the
// game's pixels: each cell of them one colour, worked out at its middle, with hard edges, its light
// and cover in steps with a 4x4 ordered dither, and few levels of each colour.
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] Texture2D<float4> gMask : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] SamplerState gMaskSampler : register(s0, space2);

// The units' outlines as fields of distance in game pixels, a tile a unit (design_emit.cpp,
// DrawOutlines): 128 on the edge, a step of 1/127 of FIELD_REACH outward, less inside.
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]] Texture2D<float4> gField : register(t1, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]] SamplerState gFieldSampler : register(s1, space2);
static const float FIELD_REACH = 24.0;
static const float FIELD_PAD = 26.0;  // a tile's room round the unit's box

[[vk::binding(0, 3)]] cbuffer FxMask : register(b0, space3)
{
  float4 gBox;   // the game's frame: x, y, and target pixels a game pixel across and down
  float2 gGame;  // its size in game pixels
  float gMaskOn;
  float gHdr;    // 1 drawing the emitters' light into their HDR target, shown later (post.hlsl)
  float4 gPixel;    // on, a cell in game pixels (1 to 4, or a half, a third or a quarter of one), the steps of
                    // light and cover, the levels of each colour (0 any)
  float4 gPixelAt;  // the dither's offset in cells, so it stays on the map as it scrolls
};

static const float BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

struct FxOut
{
  float4 pos : SV_Position;
  nointerpolation float4 head : TEXCOORD0;
  nointerpolation float4 at : TEXCOORD1;
  nointerpolation float4 axes : TEXCOORD2;
  nointerpolation float4 ring : TEXCOORD3;
  nointerpolation float4 c0 : TEXCOORD4;
  nointerpolation float4 c1 : TEXCOORD5;
  nointerpolation float4 c2 : TEXCOORD6;
  nointerpolation float4 clip : TEXCOORD7;
};

// The box a primitive can draw in, a pixel and a half wider for its soft edge.
float4 Bounds(FxPrim p)
{
  int kind = (int)p.head.x;
  float2 lo, hi;
  if (kind == KIND_RIBBON) {
    float h = max(p.axes.x, p.axes.w) * 0.5 + 1.5;
    lo = min(p.at.xy, p.at.zw) - h;
    hi = max(p.at.xy, p.at.zw) + h;
  } else if (kind == KIND_LINE) {
    float h = max(p.axes.x, p.axes.z) * 0.5 + 1.5;
    lo = min(p.at.xy, p.at.zw) - h;
    hi = max(p.at.xy, p.at.zw) + h;
  } else if (kind == KIND_TRI) {
    lo = min(min(p.at.xy, p.at.zw), p.axes.xy) - 1.5;
    hi = max(max(p.at.xy, p.at.zw), p.axes.xy) + 1.5;
  } else if (kind == KIND_STAR) {
    lo = p.at.xy - p.axes.x - 2.0;
    hi = p.at.xy + p.axes.x + 2.0;
  } else if (kind == KIND_WASH) {
    lo = float2(0, 0);
    hi = gTarget;
  } else {
    float2 e = abs(p.axes.xy) + abs(p.axes.zw) + 1.5;
    lo = p.at.xy - e;
    hi = p.at.xy + e;
  }
  return float4(max(lo, p.clip.xy), min(hi, p.clip.zw));
}

// Six vertices a primitive, two triangles over its box.
FxOut VSFx(uint id : SV_VertexID)
{
  static const float2 kCorner[6] = { float2(0, 0), float2(1, 0), float2(0, 1),
                                     float2(1, 0), float2(1, 1), float2(0, 1) };
  FxPrim p = gPrims[id / 6u];
  float4 b = Bounds(p);
  // a primitive wholly clipped away collapses to a point
  if (b.z <= b.x || b.w <= b.y)
    b = float4(0, 0, 0, 0);
  float2 at = lerp(b.xy, b.zw, kCorner[id % 6u]);
  FxOut o;
  o.pos = float4(at / gTarget * float2(2, -2) + float2(-1, 1), 0, 1);
  o.head = p.head;
  o.at = p.at;
  o.axes = p.axes;
  o.ring = p.ring;
  o.c0 = p.c0;
  o.c1 = p.c1;
  o.c2 = p.c2;
  o.clip = p.clip;
  return o;
}

// A pixel in a circle's own units: 1 at its radius along either axis.
float2 Local(FxOut i, float2 q)
{
  float2 u = i.axes.xy, v = i.axes.zw, d = q - i.at.xy;
  float det = u.x * v.y - v.x * u.y;
  return float2(v.y * d.x - v.x * d.y, -u.y * d.x + u.x * d.y) / det;
}

// A pixel's distance to a segment; past an end without a round cap, none of it is drawn, so the
// lines of a chain meet without doubling where they join.
float SegmentDistance(float2 q, float2 a, float2 b, int caps)
{
  float2 ab = b - a;
  float t = dot(q - a, ab) / max(dot(ab, ab), 1e-6);
  if ((t < 0.0 && (caps & 1) == 0) || (t > 1.0 && (caps & 2) == 0))
    return 1e6;
  return length(q - a - ab * saturate(t));
}

// The same number every time for the same point and seed, 0 to 1, and smooth noise made from it.
float Hash(float2 p)
{
  p = frac(p * float2(0.1031, 0.1030));
  p += dot(p, p.yx + 33.33);
  return frac((p.x + p.y) * p.x);
}

float ValueNoise(float2 p)
{
  float2 i = floor(p), f = frac(p);
  f = f * f * (3.0 - 2.0 * f);
  float a = Hash(i), b = Hash(i + float2(1, 0)), c = Hash(i + float2(0, 1)), d = Hash(i + float2(1, 1));
  return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float Fbm(float2 p)
{
  return ValueNoise(p) * 0.55 + ValueNoise(p * 2.1 + 17.0) * 0.3 + ValueNoise(p * 4.3 + 41.0) * 0.15;
}

// A circle's edge broken by noise round it, 1 - rough at its lowest: the radius at an angle.
float Edge(float2 l, float rough, float seed)
{
  float2 n = normalize(l + float2(1e-5, 0));
  return 1.0 - rough * Fbm(n * 1.6 + seed * float2(7.13, 3.71));
}

// One colour laid over another, both premultiplied.
float4 Over(float4 top, float4 under)
{
  return top + under * (1.0 - top.a);
}

float4 Pre(float3 rgb, float a)
{
  return float4(rgb * a, a);
}

// How much of a band w wide covers a pixel d from its middle: a soft edge a pixel wide, or in the
// game's pixels all or nothing, never thinner than least.
float Band(float w, float d, bool px, float least)
{
  if (!px)
    return saturate(w * 0.5 - d + 0.5);
  return d <= max(w, least) * 0.5 ? 1.0 : 0.0;
}

// HDR light as the screen shows it: the ACES fit games commonly use (Stephen Hill's), then sRGB.
float3 Display(float3 c)
{
  c = float3(dot(c, float3(0.59719, 0.35458, 0.04823)), dot(c, float3(0.07600, 0.90834, 0.01566)),
             dot(c, float3(0.02840, 0.13383, 0.83777)));
  c = (c * (c + 0.0245786) - 0.000090537) / (c * (0.983729 * c + 0.4329510) + 0.238081);
  c = float3(dot(c, float3(1.60475, -0.53108, -0.07367)), dot(c, float3(-0.10208, 1.10813, -0.00605)),
             dot(c, float3(-0.00327, -0.07276, 1.07602)));
  return pow(saturate(c), 1.0 / 2.2);
}

// The distance from a unit's edge at window pixel q, in game pixels, below 0 inside it.
float OutlineField(FxOut i, float2 q)
{
  float2 hs = float2(i.axes.x, i.axes.w);
  float2 f = (q - (i.at.xy - hs)) / max(2.0 * hs, 1e-3);
  // past its tile, the next tile's or nothing: far from any edge
  if (any(f < 0.0) || any(f > 1.0))
    return FIELD_REACH;
  // never past its tile's outer texels, whose neighbours may be another tile or never sent
  float2 inset = 0.5 / 1024.0;
  float2 uv = clamp(lerp(i.ring.xy, i.ring.zw, f), i.ring.xy + inset, i.ring.zw - inset);
  float s = gField.SampleLevel(gFieldSampler, uv, 0).r;
  return (s * 255.0 - 128.0) * FIELD_REACH / 127.0;
}

float4 PSFx(FxOut i) : SV_Target
{
  float2 q = i.pos.xy;
  if (q.x < i.clip.x || q.y < i.clip.y || q.x > i.clip.z || q.y > i.clip.w)
    discard;
  if (gMaskOn > 0.5) {
    int2 g = int2(floor((q - gBox.xy) / gBox.zw));
    if (all(g >= 0) && all(g < int2(gGame)) && gMask.Load(int3(g, 0)).r > 0.5)
      discard;
  }
  // in the game's pixels, each cell drawn as its middle is
  bool px = gPixel.x > 0.5;
  float2 cell = gBox.zw * max(gPixel.y, 0.25);
  float steps = max(gPixel.z, 1.0);
  float bayer = 0.5;
  if (px) {
    float2 k = floor((q - gBox.xy) / cell);
    q = gBox.xy + (k + 0.5) * cell;
    uint2 b = uint2(int2(k) + int2(gPixelAt.xy)) & 3u;
    bayer = (BAYER[b.x + b.y * 4u] + 0.5) / 16.0;
  }
  int kind = (int)i.head.x;
  bool bAdd = i.head.y < 0.5;
  float4 o = float4(0, 0, 0, 0);
  if (kind == KIND_GLOW) {
    float d = length(Local(i, q));
    // in bands, their edges dithered
    if (px)
      d = floor(d * steps * 2.0 + bayer) / (steps * 2.0);
    if (d >= 1.0)
      discard;
    // canvas's radial gradient as the studio draws it: hot, then 0.62, then 0.22, then nothing
    float4 c;
    if (d < 0.22)
      c = lerp(i.c0, i.c1, d / 0.22);
    else if (d < 0.55)
      c = lerp(i.c1, i.c2, (d - 0.22) / 0.33);
    else
      c = lerp(i.c2, float4(i.c2.rgb, 0), (d - 0.55) / 0.45);
    o = Pre(c.rgb, c.a);
  } else if (kind == KIND_DOT || kind == KIND_RING) {
    float2 l = Local(i, q);
    float d = length(l);
    float aa = px ? 1e-4 : max(fwidth(d), 1e-4);
    float cover = saturate((1.0 - d) / aa + 0.5);
    if (i.ring.x > 0.0)
      cover *= saturate((d - i.ring.x) / aa + 0.5);
    float a0 = i.ring.y, a1 = i.ring.z;
    float ang = atan2(l.y, l.x) - i.ring.w;
    if (a1 > a0 + 1e-4 || i.head.z > 0.0) {
      float span = a1 > a0 + 1e-4 ? a1 - a0 : 6.2831853;
      float x = ang - a0;
      x -= floor(x / 6.2831853) * 6.2831853;
      if (x > span)
        discard;
      if (i.head.z > 0.0 && frac(x / span * i.head.z) > 0.5)
        discard;
    }
    o = Pre(i.c0.rgb, i.c0.a * cover);
  } else if (kind == KIND_LINE) {
    float d = SegmentDistance(q, i.at.xy, i.at.zw, (int)i.head.w);
    float edge = i.axes.z > 0.0 ? Band(i.axes.z, d, px, 0.0) * i.c2.a : 0.0;
    float body = Band(i.axes.x, d, px, cell.x) * i.c1.a;
    float core = i.axes.y > 0.0 ? Band(i.axes.y, d, px, cell.x) * i.c0.a : 0.0;
    if (bAdd)
      o = Pre(i.c2.rgb, edge) + Pre(i.c1.rgb, body) + Pre(i.c0.rgb, core);
    else
      o = Over(Pre(i.c0.rgb, core), Over(Pre(i.c1.rgb, body), Pre(i.c2.rgb, edge)));
  } else if (kind == KIND_RIBBON) {
    float2 ab = i.at.zw - i.at.xy;
    float t = saturate(dot(q - i.at.xy, ab) / max(dot(ab, ab), 1e-6));
    float d = SegmentDistance(q, i.at.xy, i.at.zw, (int)i.head.w);
    float w = lerp(i.axes.x, i.axes.w, t);
    float4 c = lerp(i.c0, i.c1, t);
    float cover = 1.0;
    if (i.head.z > 0.5) {
      // a fire's material in the ribbon's own u (0 to 1 along it) and v (0 to 1 across), noise
      // standing in for its textures. Colour: a hot colour times one noise, blended toward a flare
      // colour times another by that noise to the fourth. Cover: a flame noise times the band, eaten
      // near u's start, to the power 0.4, faded along u and by the point's alpha, cut at a third
      float2 dir = normalize(ab + float2(1e-6, 0.0));
      float v = 0.5 + dot(q - i.at.xy, float2(-dir.y, dir.x)) / max(w, 1e-3);
      float u = lerp(i.axes.y, i.axes.z, t);
      float tm = i.ring.y, s = i.ring.z * 3.7;
      // the textures' grain in pixels along the ribbon (ring.x to ring.w) and across it, drawn out
      // along it and flowing down it: the smoke a soft cloud, the flame tile and the second noise
      // fine
      float2 g = float2(lerp(i.ring.x, i.ring.w, t), (v - 0.5) * w);
      float2 gs = g / float2(56.0, 22.0), gf = g / float2(7.0, 3.0);
      // the smoke noise's spread, set by eye against the game's own picture
      float nA = 0.58 + (Fbm(gs + float2(-tm * 3.0, 0.0) + s) - 0.5) * 1.2;
      float nB = 0.68 + (Fbm(gs * float2(0.5, 1.0) + float2(-tm * 4.0, 0.0) + s + 7.0) - 0.5) * 2.0;
      float flame = saturate((Fbm(gf + float2(-tm * 9.0, 0.0) + s + 13.0) - 0.5) * 2.5 + 0.31);
      float erode = Fbm(gf.yx * float2(1.0, -1.0) + 0.05 + s + 29.0) + 0.05;
      float beam = saturate((0.34 + 0.12 * (Fbm(float2(g.x / 20.0, v * 4.0) + s + 41.0) - 0.5) - abs(v - 0.5)) * 14.0);
      float shape = beam * (1.0 - 20.0 * erode * (0.45 - 3.0 * u));
      float m = pow(max(flame * shape, 0.0), 0.4) * (1.5 - 2.0 * u) * c.a;
      float3 hot = i.c0.rgb * nA, flare = i.c2.rgb * nB;
      float3 rgb = hot + (flare - hot) * pow(saturate(nB), 4.0);
      if (gHdr < 0.5)
        rgb = Display(rgb);
      o = Pre(rgb, (m >= 0.333 ? 1.0 : 0.0) * Band(w, d, px, w > 0.3 ? cell.x : 0.0));
    } else {
    if (i.ring.x > 0.0) {
      // torn: noise in game pixels, drawn out along the ribbon by ring.w and flowing along it, times
      // how near the middle a point is, cut hard; whole in the middle with streaks of holes, specks
      // at the edges. The torn colour where the second noise runs high and toward the edges
      float2 dir = normalize(ab + float2(1e-6, 0.0));
      float2 gp = (q - gBox.xy) / gBox.zw;
      float2 l = float2(dot(gp, dir) / max(i.ring.w, 1.0), dot(gp, float2(-dir.y, dir.x))) * 0.5;
      float n = Fbm(l + float2(-i.ring.y, i.ring.z * 3.1));
      float n2 = Fbm(l * float2(0.5, 1.0) + float2(-i.ring.y * 1.3 + 19.0, i.ring.z * 5.3));
      float mid = saturate(1.0 - d / max(w * 0.5, 1e-3));
      cover = n * sqrt(mid) + 0.05 * mid > i.ring.x * 0.42 ? 1.0 : 0.0;
      if (i.c2.a > 0.0)
        c.rgb = lerp(c.rgb, i.c2.rgb, max(saturate((n2 - 0.5) * 3.0), saturate(1.0 - mid * 2.2)));
    }
    o = Pre(c.rgb, c.a * cover * Band(w, d, px, w > 0.3 ? cell.x : 0.0));
    }
  } else if (kind == KIND_DECAL) {
    float2 l = Local(i, q);
    float d = length(l);
    float e = Edge(l, i.head.w, i.ring.x);
    if (d >= e)
      discard;
    float m = 1.0 - d / e;
    float n = Fbm(l * 3.0 + i.ring.x * 1.7);
    int k = (int)i.head.z;
    if (k == 1) {
      // scorch: dark, broken by noise, embers left near its middle
      float a = saturate(m * 2.2) * (0.55 + 0.45 * n);
      float3 rgb = (m > 0.72 && n > 0.6) ? i.c2.rgb : lerp(i.c1.rgb, i.c0.rgb, n * m);
      o = Pre(rgb, a * i.c0.a);
    } else if (k == 2) {
      o = Pre(i.c0.rgb, saturate(m * 2.0) * 0.6 * i.c0.a);
    } else {
      // splash: wet, darker where it pooled, a firm edge
      float3 rgb = lerp(i.c0.rgb, i.c1.rgb, saturate(m * 1.4) * (0.5 + 0.5 * n));
      o = Pre(rgb, saturate(m * 5.0) * i.c0.a);
    }
  } else if (kind == KIND_PUFF) {
    float2 l = Local(i, q);
    float d = length(l);
    float e = Edge(l, i.head.w, i.ring.x);
    if (d >= e)
      discard;
    // its soft edge; the game's pixels step it with the rest of its cover below
    float cover = i.ring.y > 0.0 ? saturate((e - d) / (i.ring.y * e)) : (px ? 1.0 : saturate((e - d) / max(fwidth(d), 1e-4)));
    // a ball's face toward the light, its billows from noise
    float r = d / e;
    float3 nrm = float3(l / e, sqrt(saturate(1.0 - r * r)));
    float lit = saturate(dot(nrm, normalize(float3(-0.55, 0.65, 0.55))) * 0.7 + 0.3 + (Fbm(l * 2.4 + i.ring.x * 1.3) - 0.5) * 0.6);
    float t = lerp(1.0, lit, saturate(i.head.z));
    if (px)
      t = floor(t * steps + bayer) / steps;
    float4 c = lerp(i.c1, i.c0, saturate(t));
    if (i.ring.z > 0.0) {
      // the crust creeps in from the rim and between the lumps; its cracks glow in the lit colour
      float n2 = Fbm(l * 3.3 + i.ring.x * 2.9);
      float reach = r + (n2 - 0.5) * 0.5;
      float k = px ? (reach > 1.0 - i.ring.z ? 1.0 : 0.0) : smoothstep(1.0 - i.ring.z - 0.08, 1.0 - i.ring.z + 0.08, reach);
      float crack = (n2 > 0.66 && i.ring.z < 0.95) ? 0.8 * (1.0 - i.ring.z) : 0.0;
      c.rgb = lerp(c.rgb, lerp(i.c2.rgb, i.c0.rgb, crack), k);
    }
    o = Pre(c.rgb, c.a * cover);
  } else if (kind == KIND_SPRITE) {
    // l is -1 to 1 across the sprite and up it; its look, its alpha, and a masked look's cut: drawn
    // where the look times the alpha reaches the cut, whole there, as alpha erosion draws it
    float2 l = Local(i, q);
    if (abs(l.x) > 1.0 || abs(l.y) > 1.0)
      discard;
    int mat = (int)i.head.z;
    float seed = i.ring.x * 97.0, life = i.ring.y, tm = i.ring.w;
    float d = length(l);
    float look = 0.0;
    if (mat == MAT_SQUARE) {
      look = 1.0;
    } else if (mat == MAT_SOFT) {
      look = saturate(1.0 - d);
      look *= look;
    } else if (mat == MAT_MIST) {
      look = saturate(1.0 - d);
      look = look * look * (0.55 + 0.9 * (Fbm(l * 1.3 + seed + float2(0.0, -tm * 0.4)) - 0.5));
    } else if (mat == MAT_SMOKE) {
      float e = Edge(l, 0.35, seed);
      look = saturate((e - d) / max(0.25 * e, 1e-3)) * (0.6 + 0.6 * Fbm(l * 2.2 + seed));
    } else if (mat == MAT_ARC) {
      // a lightning arc up the sprite's length, its ends pinned: bent at six points and jittered
      // finer between them, the same all the particle's life, a thin hot line with a glow round it
      // and a bright pulse running along it
      float y = l.y * 0.5 + 0.5;
      float s6 = y * 6.0, k6 = floor(s6);
      float bend = lerp(Hash(float2(k6, seed)), Hash(float2(k6 + 1.0, seed)), s6 - k6) * 2.0 - 1.0;
      float s18 = y * 18.0, k18 = floor(s18);
      float fine = lerp(Hash(float2(k18, seed + 3.1)), Hash(float2(k18 + 1.0, seed + 3.1)), s18 - k18) - 0.5;
      float j = (bend * 0.55 + fine * 0.3) * sin(3.14159265 * y);
      float dx = abs(l.x - j) * length(i.axes.xy);  // window pixels from the line
      float pulse = 0.6 + 0.9 * smoothstep(0.7, 1.0, frac(y * 1.5 - tm * 4.0 + seed));
      look = (saturate(1.0 - dx / 2.4) + 0.5 * exp(-(dx * dx) / 30.0)) * pulse;
    } else {
      // a sheet of flame: a tongue from its foot (l.y -1) to its tip, swaying, broken by noise that
      // rises through it; clumps are rounder, tongues thinner. A sheet's frame is mostly empty, so
      // its shape keeps to the middle of the sprite
      l *= mat == MAT_TONGUE ? 1.6 : 1.0;
      if (abs(l.x) > 1.0 || abs(l.y) > 1.0)
        discard;
      d = length(l);
      float y = l.y * 0.5 + 0.5;
      float sway = (Fbm(float2(y * 1.7 - tm * 1.3, seed)) - 0.5) * 0.7 * y;
      float wide = mat == MAT_CLUMP ? 0.95 : mat == MAT_TONGUE ? 0.5 : 0.75;
      // a teardrop: round at its foot, drawn to a curling point, its edge ragged
      float rad = mat == MAT_CLUMP ? wide * (1.0 - y * 0.35)
                                   : wide * pow(saturate(1.0 - y), 0.75) * saturate(y * 3.0 + 0.35);
      rad *= 0.8 + 0.45 * Fbm(float2(y * 3.0 - tm * 2.0, seed + l.x));
      float body = saturate(1.0 - abs(l.x + sway) / max(rad, 1e-3));
      float n = Fbm(float2(l.x * 2.4, y * 2.0 - tm * 2.6 - life * 1.5) * 1.8 + seed);
      look = body * (0.35 + 1.1 * n) * saturate((1.0 - y) * 1.5 + 0.25);
      if (mat == MAT_CLUMP)
        look *= saturate(1.25 - d);
    }
    float a = i.c0.a;
    float cover = i.ring.z > 0.0 ? (look * a >= i.ring.z ? 1.0 : 0.0) : saturate(look * a);
    // a flame sheet is white in its middle and grey at its edges, and its colour is the sheet's
    // times the particle's
    float shade = (mat == MAT_TONGUE || mat == MAT_CLUMP || mat == MAT_FLAME) ? saturate(0.35 + look) : 1.0;
    o = Pre(i.c0.rgb * shade, cover);
  } else if (kind == KIND_OUTLINE) {
    // a masked overlay over a unit's sprite, in game pixels (a texel of its art):
    // - a wave S runs across the unit's box from its bottom right to its top left;
    // - the line: the pixels outside the edge within its width, always drawn;
    // - the blocks: in a band past the edge, a grid fixed on the screen sliding up and left, each
    //   block's value of four (none, two greys, white) lighting it as the wave's crest passes;
    // - the streaks: short slanted streaks on the faces that lean up and to the right, lit in the
    //   wave's trough;
    // drawn where the line, the blocks and twice the streaks reach the cut, all in one emissive
    // colour that follows the wave
    float per = i.at.z;
    float d = OutlineField(i, q);
    float band = i.c2.x;
    if (d > max(band, i.c1.z) + 0.5)
      discard;
    float tm = i.head.z, seed = i.head.w;
    float2 hs = float2(i.axes.x, i.axes.w);
    float2 g = (q - (i.at.xy - hs)) / per - FIELD_PAD;
    float2 uv = g / max(2.0 * hs / per - 2.0 * FIELD_PAD, 1.0);
    float S = sin(6.2831853 * (i.c1.y * (uv.x + uv.y) + i.c1.x * tm));
    // the line, and inside the edge what the source's line term leaves: none on the edge's own
    // pixels, less than none deeper in
    float lineTerm = d > 0.0 ? (d <= i.c1.z + 0.2 ? 1.0 : 0.0) : (d > -1.0 ? 0.0 : -1.0);
    // the blocks
    float2 cellAt = floor((q / per) / i.c2.y + i.c2.z * tm);
    float h = Hash(cellAt + seed * 0.37);
    float pn = h < 0.56 ? 0.03 : h < 0.66 ? 0.35 : h < 0.76 ? 0.65 : 0.97;
    float gate = 1.0 - saturate((1.0 - S) / pn);
    float blocks = d > 0.0 && d <= band ? gate : 0.0;
    // the streaks: the faces' lean from the field's slope near the edge, fading inward
    float e = per * 0.75;
    float2 n = float2(OutlineField(i, q + float2(e, 0)) - OutlineField(i, q - float2(e, 0)),
                      OutlineField(i, q + float2(0, e)) - OutlineField(i, q - float2(0, e)));
    n = dot(n, n) > 1e-8 ? normalize(n) : float2(0, 0);
    float lean = d < 0.0 ? exp(d / 3.0) : 0.0;
    float m = (clamp(n.x * lean, 0.0, 0.2) + clamp(-n.y * lean, 0.0, 0.2));
    // light rain: short streaks slanting up to the right at 50 degrees, sparse, scrolling up
    float2 rain = float2(0.6428, -0.7660);
    float2 r = g + float2(0.0, 0.1 * tm * (2.0 * hs.y / per - 2.0 * FIELD_PAD));
    float2 sc = float2(dot(r, rain) / 5.0, dot(r, float2(-rain.y, rain.x)) / 1.0);
    float sv = Hash(floor(sc) + seed * 0.61);
    float sp = 0.133 * pow(sv, 9.0) * smoothstep(0.0, 0.3, frac(sc.x)) * smoothstep(1.0, 0.7, frac(sc.x));
    float arcs = min((1.0 - S) * saturate(sp * m * i.c2.w), 1.0);
    float mask = 2.0 * arcs + blocks + lineTerm;
    if (mask < i.c1.w)
      discard;
    float3 lit = max(i.c0.rgb * i.c0.a + S, 0.0);
    o = float4(lit, 1.0);
  } else if (kind == KIND_GHOST) {
    // a unit's glowing copy, worked out a game pixel at a time so it keeps to the unit's own pixels:
    // - X: blotches rising up it crossed with fine upright streaks, none on a fifth of the pixels;
    // - the body: the unit's pixels, and a halo in the ring of pixels just past its edge that
    //   flickers with a slow rippling pattern;
    // - the body holed where X is bright, 1 - X^fade, more of it as the fade falls toward 0, whole
    //   where X is none;
    // - its light: the colour times the glow over a still pattern of eddies, brighter where X is,
    //   translucent by how much of the body is left
    float per = i.at.z;
    float2 hs = float2(i.axes.x, i.axes.w);
    float2 g = floor((q - (i.at.xy - hs)) / per) + 0.5;  // the game pixel's middle in the tile
    float d = OutlineField(i, (i.at.xy - hs) + g * per);
    if (d > 1.0)
      discard;
    float tm = i.head.z, seed = i.head.w;
    g -= FIELD_PAD;
    float2 size = max(2.0 * hs / per - 2.0 * FIELD_PAD, 1.0);
    float cell = i.c1.y, fade = i.c1.x;
    float el = saturate((Fbm(float2(g.x / (cell * 1.6), (g.y + 1.5 * size.y * tm) / (cell * 3.2)) + seed) - 0.28) * 2.6);
    float vr = saturate(ValueNoise(float2(g.x / 0.75, (g.y + 0.02 * size.y * tm) / 6.0) + seed * 1.7) * 1.15 - 0.3);
    float X = el * vr;
    float A = d < 0.0 ? 1.0 : 0.0;
    float band = d > 0.0 && d <= 1.0 ? 1.0 : 0.0;
    float L = Fbm(float2((g.x + g.y) / 5.0, (g.y - g.x + 0.5 * size.y * tm) / 5.0) + seed * 2.3) * 0.92;
    float halo = 10.0 * L * L * L * L * max(A, 0.84) * saturate(A + band) * i.c1.z;
    float body = saturate(A + halo);
    float D = fade >= 2.0 ? 1.0 : fade <= 0.001 ? 0.0 : X <= 0.0 ? 1.0 : 1.0 - pow(X, fade);
    float K = body * D;
    if (K <= 0.002)
      discard;
    float W = 0.3 + 0.2 * (Fbm(g / 9.0 + seed * 0.7) - 0.5);
    float B = clamp(X * X, 0.1, 0.9);
    o = Pre(W * i.c0.rgb * B * K * i.c0.a, saturate(K));
  } else if (kind == KIND_STAR) {
    float2 d = abs(q - i.at.xy);
    float r = max(i.axes.x, 1.0);
    float across = (px ? (d.y < cell.y * 0.5 ? 1.0 : 0.0) : saturate(1.1 - d.y)) * saturate(1.0 - d.x / r);
    float down = (px ? (d.x < cell.x * 0.5 ? 1.0 : 0.0) : saturate(1.1 - d.x)) * saturate(1.0 - d.y / r);
    o = Pre(i.c0.rgb, i.c0.a * max(across, down));
  } else if (kind == KIND_TRI) {
    float2 a = i.at.xy, b = i.at.zw, c = i.axes.xy;
    float s = sign((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x));
    float2 e0 = b - a, e1 = c - b, e2 = a - c;
    float d0 = s * (e0.x * (q.y - a.y) - e0.y * (q.x - a.x)) / max(length(e0), 1e-4);
    float d1 = s * (e1.x * (q.y - b.y) - e1.y * (q.x - b.x)) / max(length(e1), 1e-4);
    float d2 = s * (e2.x * (q.y - c.y) - e2.y * (q.x - c.x)) / max(length(e2), 1e-4);
    float cover = px ? (min(d0, min(d1, d2)) >= 0.0 ? 1.0 : 0.0) : saturate(min(d0, min(d1, d2)) + 0.5);
    o = Pre(i.c0.rgb, i.c0.a * cover);
  } else {
    o = Pre(i.c0.rgb, i.c0.a);
  }
  if (px) {
    // light and cover in steps, the dither between them; then few levels of each colour
    if (bAdd) {
      float m = max(o.r, max(o.g, o.b));
      o.rgb *= m > 0.0 ? (floor(m * steps + bayer) / steps) / m : 0.0;
    } else if (o.a > 0.0) {
      o *= saturate(floor(o.a * steps + bayer) / steps) / o.a;
    }
    if (gPixel.w >= 2.0) {
      float levels = gPixel.w - 1.0;
      float a = max(o.a, 1e-4);
      float3 rgb = saturate(bAdd ? o.rgb : o.rgb / a);
      rgb = min(floor(rgb * levels + bayer), levels) / levels;
      o.rgb = bAdd ? rgb : rgb * o.a;
    }
  }
  if (o.a <= 0.0 && dot(o.rgb, float3(1, 1, 1)) <= 0.0)
    discard;
  return o;
}
