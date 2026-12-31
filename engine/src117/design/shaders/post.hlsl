// post.hlsl -- the emitters' HDR light once it is drawn (design_draw.cpp): halved down a chain of
// targets and added back up, a bloom as a game's post-processing makes it, then laid over the
// window's picture through the ACES fit. Built as fx.hlsl is, with SDL_GPU's registers: a fragment
// shader's textures in space 2 (set 2) and its uniforms in space 3 (set 3).

struct PostOut
{
  float4 pos : SV_Position;
  float2 uv : TEXCOORD0;
};

[[vk::binding(0, 3)]] cbuffer PostParams : register(b0, space3)
{
  float4 gTexel;   // the source's texel across and down, the reach of a pass up, the bloom's strength
  float4 gBox;     // the game's frame: x, y, and target pixels a game pixel across and down
  float4 gMap;     // the map's part of the target, x0, y0, x1, y1
  float4 gGame;    // the game's size in its pixels, whether the console's mask is on, the exposure
  float4 gTarget;  // the target's size in pixels
};

[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] Texture2D<float4> gSrc : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] SamplerState gSrcSampler : register(s0, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]] Texture2D<float4> gBloom : register(t1, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]] SamplerState gBloomSampler : register(s1, space2);
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]] Texture2D<float4> gMask : register(t2, space2);
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]] SamplerState gMaskSampler : register(s2, space2);

// One triangle over the whole target.
PostOut VSPost(uint id : SV_VertexID)
{
  float2 uv = float2((id << 1) & 2, id & 2);
  PostOut o;
  o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
  o.uv = uv;
  return o;
}

float3 Tap(float2 uv)
{
  return gSrc.SampleLevel(gSrcSampler, uv, 0).rgb;
}

// Down: four filtered taps a texel out on each diagonal, sixteen texels of the level above.
float4 PSEmitDown(PostOut i) : SV_Target
{
  float2 t = gTexel.xy;
  float3 c = Tap(i.uv + t * float2(-1, -1)) + Tap(i.uv + t * float2(1, -1)) + Tap(i.uv + t * float2(-1, 1)) +
             Tap(i.uv + t * float2(1, 1));
  return float4(c * 0.25, 1);
}

// Up: a tent of nine taps from the level below, added to this one.
float4 PSEmitUp(PostOut i) : SV_Target
{
  float2 t = gTexel.xy * gTexel.z;
  float3 c = Tap(i.uv) * 4.0;
  c += (Tap(i.uv + float2(t.x, 0)) + Tap(i.uv - float2(t.x, 0)) + Tap(i.uv + float2(0, t.y)) + Tap(i.uv - float2(0, t.y))) * 2.0;
  c += Tap(i.uv + t) + Tap(i.uv - t) + Tap(i.uv + float2(t.x, -t.y)) + Tap(i.uv + float2(-t.x, t.y));
  return float4(c / 16.0, 1);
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

// The light and its bloom laid over the picture, never over the classic console or off the map;
// what was laid over (its alpha) covers what is under it, what was added only adds.
float4 PSComposite(PostOut i) : SV_Target
{
  float2 q = i.pos.xy;
  if (q.x < gMap.x || q.y < gMap.y || q.x > gMap.z || q.y > gMap.w)
    discard;
  if (gGame.z > 0.5) {
    int2 g = int2(floor((q - gBox.xy) / gBox.zw));
    if (all(g >= 0) && all(g < int2(gGame.xy)) && gMask.Load(int3(g, 0)).r > 0.5)
      discard;
  }
  float4 h = gSrc.Load(int3(int2(q), 0));
  float3 b = gBloom.SampleLevel(gBloomSampler, q / gTarget.xy, 0).rgb;
  float3 c = Display((h.rgb + b * gTexel.w) * gGame.w);
  if (h.a <= 0.0 && max(c.r, max(c.g, c.b)) < 1.0 / 512.0)
    discard;
  return float4(c, saturate(h.a));
}
