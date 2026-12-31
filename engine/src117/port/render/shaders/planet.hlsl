// planet.hlsl -- the realistic planet behind the menus (port_gpu_planet.cpp): the design's
// planet.js in HLSL. Two small tables of the air, the scene in HDR, bloom, and the exposure and
// curve into the planet's texture, which ui.hlsl draws and blurs. Lengths are in km from the
// planet's centre. Presentation only.

struct VSOut {
  float4 pos : SV_Position;
};

// port_world.h, PlanetAir.
[[vk::binding(0, 3)]] cbuffer PlanetAir : register(b0, space3)
{
  float4 gAtm;       // ground radius, top radius, Rayleigh scale height, Mie scale height
  float4 gRay;       // Rayleigh scattering rgb per km, Mie g
  float4 gMie;       // Mie scattering, Mie absorption, ozone centre height, ozone half width
  float4 gOzone;     // ozone absorption rgb
  float4 gGroundAlb; // the ground's mean colour, for the light the air has from it
};

// port_world.h, PlanetScene.
[[vk::binding(1, 3)]] cbuffer PlanetScene : register(b1, space3)
{
  float4 gRes;       // width, height, time, 1 / the pixel's angular size
  float4 gCamR;      // camera right, tan(fov x / 2)
  float4 gCamU;      // camera up, tan(fov y / 2)
  float4 gCamF;      // camera forward, dim
  float4 gCamP;      // camera position
  float4 gSpin0;     // the ground's turn, model to world, as three columns
  float4 gSpin1;
  float4 gSpin2;
  float4 gCloudSpin0;
  float4 gCloudSpin1;
  float4 gCloudSpin2;
  float4 gSun;       // direction to the sun, its strength
  float4 gSunCol;    // its colour, the normals' gain
  float4 gSun2;      // the second sun's direction, its strength (0: none)
  float4 gSun2Col;
  float4 gGround;    // the height map's reach (km), how much its still water shines, the heat's gain, the maps' size
  float4 gHeat;      // the heat's colour where it is middling
  float4 gCloud;     // height of the deck's foot, how deep it can be (km), density, how much it shades itself
  float4 gCloudCol;  // colour, the high veil's strength
  float4 gCloud2;    // light from below
  float4 gNeb;       // nebula colour, radiance
  float4 gStars;     // the stars' gain
  float4 gNight;     // the faint light the night side keeps
  float4 gEdge;      // the bright edge: its colour, strength
  float4 gEdge2;     // how far it reaches out and in (km)
  float4 gLight;     // the cities' light: colour, strength (0: none)
  float4 gMoon0;     // centre, radius (0: none)
  float4 gMoon1;
  float4 gMoon2;
  float4 gMoonCol0;  // colour, 1 for a gas giant
  float4 gMoonCol1;
  float4 gMoonCol2;
};

[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] Texture2D<float4> gTrans : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] SamplerState gTransS : register(s0, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]] Texture2D<float4> gMulti : register(t1, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]] SamplerState gMultiS : register(s1, space2);
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]] TextureCube<float4> gAlb : register(t2, space2);
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]] SamplerState gAlbS : register(s2, space2);
[[vk::combinedImageSampler]] [[vk::binding(3, 2)]] TextureCube<float4> gNrm : register(t3, space2);
[[vk::combinedImageSampler]] [[vk::binding(3, 2)]] SamplerState gNrmS : register(s3, space2);
[[vk::combinedImageSampler]] [[vk::binding(4, 2)]] TextureCube<float4> gSurf : register(t4, space2);  // height, roughness
[[vk::combinedImageSampler]] [[vk::binding(4, 2)]] SamplerState gSurfS : register(s4, space2);
[[vk::combinedImageSampler]] [[vk::binding(5, 2)]] TextureCube<float4> gWet : register(t5, space2);   // heat, or still water
[[vk::combinedImageSampler]] [[vk::binding(5, 2)]] SamplerState gWetS : register(s5, space2);
[[vk::combinedImageSampler]] [[vk::binding(6, 2)]] TextureCube<float4> gCld : register(t6, space2);   // depth, the high veil
[[vk::combinedImageSampler]] [[vk::binding(6, 2)]] SamplerState gCldS : register(s6, space2);
[[vk::combinedImageSampler]] [[vk::binding(7, 2)]] TextureCube<float4> gLgt : register(t7, space2);
[[vk::combinedImageSampler]] [[vk::binding(7, 2)]] SamplerState gLgtS : register(s7, space2);
[[vk::combinedImageSampler]] [[vk::binding(8, 2)]] TextureCube<float4> gMoonAlb : register(t8, space2);
[[vk::combinedImageSampler]] [[vk::binding(8, 2)]] SamplerState gMoonAlbS : register(s8, space2);
[[vk::combinedImageSampler]] [[vk::binding(9, 2)]] TextureCube<float4> gMoonNrm : register(t9, space2);
[[vk::combinedImageSampler]] [[vk::binding(9, 2)]] SamplerState gMoonNrmS : register(s9, space2);

static const float PI = 3.14159265;
static const float2 TRANS_SIZE = float2(256.0, 64.0);
static const float MULTI_SIZE = 32.0;
static const float MOON_SIZE = 512.0;

// ---- the air
struct Medium {
  float3 scatR;
  float scatM;
  float3 ext;
};
Medium MediumAt(float h)
{
  float dr = exp(-max(h, 0.0) / gAtm.z), dm = exp(-max(h, 0.0) / gAtm.w);
  float oz = max(0.0, 1.0 - abs(h - gMie.z) / gMie.w);
  Medium m;
  m.scatR = gRay.rgb * dr;
  m.scatM = gMie.x * dm;
  m.ext = m.scatR + (m.scatM + gMie.y * dm) + gOzone.rgb * oz;
  return m;
}
// the near and far crossings of a ray with a sphere at the origin; (-1, -1) for none
float2 Sphere(float3 ro, float3 rd, float R)
{
  float b = dot(ro, rd), c = dot(ro, ro) - R * R, h = b * b - c;
  if (h < 0.0)
    return float2(-1.0, -1.0);
  h = sqrt(h);
  return float2(-b - h, -b + h);
}
// the transmittance table's mapping (Bruneton's, as Hillaire uses it): height and view angle
float2 TransUv(float r, float mu)
{
  float Rg = gAtm.x, Rt = gAtm.y, H = sqrt(Rt * Rt - Rg * Rg);
  float rho = sqrt(max(r * r - Rg * Rg, 0.0));
  float d = max(0.0, -r * mu + sqrt(max(r * r * (mu * mu - 1.0) + Rt * Rt, 0.0)));
  float dmin = Rt - r, dmax = rho + H;
  float2 x = float2((d - dmin) / max(dmax - dmin, 1e-4), rho / H);
  return x * (TRANS_SIZE - 1.0) / TRANS_SIZE + 0.5 / TRANS_SIZE;
}
float3 Trans(float r, float mu) { return gTrans.SampleLevel(gTransS, TransUv(r, mu), 0).rgb; }
// the planet's own shadow on a point of its air, soft over the sun's disc
float EarthShadow(float r, float mu)
{
  float muh = -sqrt(max(0.0, 1.0 - (gAtm.x * gAtm.x) / (r * r)));
  return smoothstep(muh - 0.004, muh + 0.004, mu);
}

// Table 1: what gets through to the top of the air.
float4 PSAirTrans(VSOut i) : SV_Target
{
  float2 x = (i.pos.xy - 0.5) / (TRANS_SIZE - 1.0);
  float Rg = gAtm.x, Rt = gAtm.y, H = sqrt(Rt * Rt - Rg * Rg);
  float rho = H * x.y, r = sqrt(rho * rho + Rg * Rg);
  float dmin = Rt - r, dmax = rho + H, d = dmin + x.x * (dmax - dmin);
  float mu = d <= 0.0 ? 1.0 : clamp((H * H - rho * rho - d * d) / (2.0 * r * d), -1.0, 1.0);
  float3 p0 = float3(0.0, r, 0.0), rd = float3(sqrt(max(0.0, 1.0 - mu * mu)), mu, 0.0);
  float dt = d / 40.0;
  float3 tau = 0.0;
  for (int k = 0; k < 40; k++) {
    float3 p = p0 + rd * (k + 0.5) * dt;
    tau += MediumAt(length(p) - Rg).ext * dt;
  }
  return float4(exp(-tau), 1.0);
}

// Table 2: light scattered more than once (Hillaire 2020, 5.5): the second order from 64
// directions, then the higher ones as the series 1 / (1 - f).
float4 PSAirMulti(VSOut i) : SV_Target
{
  float2 x = (i.pos.xy - 0.5) / (MULTI_SIZE - 1.0);
  float Rg = gAtm.x, Rt = gAtm.y;
  float mus = x.x * 2.0 - 1.0, r = clamp(Rg + x.y * (Rt - Rg), Rg + 0.01, Rt - 0.01);
  float3 pos = float3(0.0, r, 0.0), sd = float3(0.0, mus, sqrt(max(0.0, 1.0 - mus * mus)));
  float3 L2 = 0.0, fms = 0.0;
  for (int a = 0; a < 8; a++) {
    for (int j = 0; j < 8; j++) {
      float ct = 1.0 - 2.0 * (a + 0.5) / 8.0, st = sqrt(1.0 - ct * ct), ph = 2.0 * PI * (j + 0.5) / 8.0;
      float3 rd = float3(st * cos(ph), ct, st * sin(ph));
      float2 g = Sphere(pos, rd, Rg), top = Sphere(pos, rd, Rt);
      bool ground = g.x > 0.0;
      float tmax = ground ? g.x : top.y;
      float dt = tmax / 20.0;
      float3 thr = 1.0, L = 0.0, f = 0.0;
      for (int k = 0; k < 20; k++) {
        float3 p = pos + rd * (k + 0.5) * dt;
        float pr = length(p);
        float mu = dot(p / pr, sd);
        Medium m = MediumAt(pr - Rg);
        float3 sunT = Trans(pr, mu) * EarthShadow(pr, mu);
        float3 sc = m.scatR + m.scatM, ext = max(m.ext, 1e-7), sT = exp(-ext * dt);
        float3 S = sc * sunT / (4.0 * PI);
        L += thr * (S - S * sT) / ext;
        f += thr * (sc - sc * sT) / ext;
        thr *= sT;
      }
      if (ground) {
        float mu = dot(normalize(pos + rd * g.x), sd);
        L += thr * Trans(Rg, mu) * max(mu, 0.0) * gGroundAlb.rgb / PI;
      }
      L2 += L / 64.0;
      fms += f / 64.0;
    }
  }
  return float4(L2 / (1.0 - fms), 1.0);
}

// ---- the scene
float3 Multi(float r, float mu)
{
  float2 x = float2(mu * 0.5 + 0.5, (r - gAtm.x) / (gAtm.y - gAtm.x));
  return gMulti.SampleLevel(gMultiS, saturate(x) * 31.0 / 32.0 + 0.5 / 32.0, 0).rgb;
}
float PhaseR(float c) { return 3.0 / (16.0 * PI) * (1.0 + c * c); }
float PhaseHG(float c, float g)
{
  float g2 = g * g;
  return (1.0 - g2) / (4.0 * PI * pow(max(1.0 + g2 - 2.0 * g * c, 1e-4), 1.5));
}
float PhaseM(float c, float g)
{
  float g2 = g * g;
  return 3.0 / (8.0 * PI) * ((1.0 - g2) * (1.0 + c * c)) / ((2.0 + g2) * pow(max(1.0 + g2 - 2.0 * g * c, 1e-4), 1.5));
}

// model to world, and back
float3 Turn(float3 v) { return gSpin0.xyz * v.x + gSpin1.xyz * v.y + gSpin2.xyz * v.z; }
float3 Unturn(float3 v) { return float3(dot(gSpin0.xyz, v), dot(gSpin1.xyz, v), dot(gSpin2.xyz, v)); }
float3 CloudUnturn(float3 v) { return float3(dot(gCloudSpin0.xyz, v), dot(gCloudSpin1.xyz, v), dot(gCloudSpin2.xyz, v)); }

// Dave Hoskins' hash without sine: the same on every GPU
float Hash(float3 p)
{
  p = frac(p * 0.1031);
  p += dot(p, p.zyx + 31.32);
  return frac((p.x + p.y) * p.z);
}
float3 Hash3(float3 p) { return float3(Hash(p), Hash(p + 19.19), Hash(p + 47.31)); }
float Noise(float3 x)
{
  float3 i = floor(x), f = frac(x);
  f = f * f * (3.0 - 2.0 * f);
  return lerp(lerp(lerp(Hash(i), Hash(i + float3(1, 0, 0)), f.x), lerp(Hash(i + float3(0, 1, 0)), Hash(i + float3(1, 1, 0)), f.x), f.y),
              lerp(lerp(Hash(i + float3(0, 0, 1)), Hash(i + float3(1, 0, 1)), f.x), lerp(Hash(i + float3(0, 1, 1)), Hash(i + float3(1, 1, 1)), f.x), f.y), f.z);
}
float Fbm(float3 p)
{
  float a = 0.5, s = 0.0;
  for (int i = 0; i < 5; i++) {
    s += a * Noise(p);
    p = p * 2.03 + 0.7;
    a *= 0.5;
  }
  return s;
}
// detail finer than the maps, gone before a grain would be under two pixels
float Fine(float foot, float scale) { return smoothstep(1.5, 3.5, 1.0 / max(foot * scale, 1e-6)); }

// what glows, from its heat: dull red, then the world's own colour, then near white
float3 HeatLight(float t)
{
  float e = t * t * (0.35 + 1.65 * t);
  float3 c = lerp(gHeat.rgb * float3(0.62, 0.22, 0.10), gHeat.rgb, smoothstep(0.10, 0.45, t));
  c = lerp(c, float3(1.0, 0.72, 0.34), smoothstep(0.62, 1.0, t));
  return c * e * gGround.z;
}

// light scattered toward the eye along a stretch of the ray, and what the stretch lets through
void Air(float3 ro, float3 rd, float t0, float t1, int n, inout float3 L, inout float3 T)
{
  if (t1 <= t0)
    return;
  float dt = (t1 - t0) / n, c = dot(rd, gSun.xyz), pr = PhaseR(c), pm = PhaseM(c, gRay.w);
  float c2 = dot(rd, gSun2.xyz), pr2 = PhaseR(c2), pm2 = PhaseM(c2, gRay.w);
  for (int i = 0; i < n; i++) {
    float3 p = ro + rd * (t0 + (i + 0.5) * dt);
    float r = length(p), mu = dot(p / r, gSun.xyz);
    Medium m = MediumAt(r - gAtm.x);
    float3 sunT = Trans(r, mu) * EarthShadow(r, mu), ms = Multi(r, mu);
    float3 S = gSun.w * gSunCol.rgb * (m.scatR * (sunT * pr + ms) + m.scatM * (sunT * pm + ms));
    if (gSun2.w > 0.0) {
      float mu2 = dot(p / r, gSun2.xyz);
      S += gSun2.w * gSun2Col.rgb * Trans(r, mu2) * EarthShadow(r, mu2) * (m.scatR * pr2 + m.scatM * pm2);
    }
    float3 ext = max(m.ext, 1e-7), sT = exp(-ext * dt);
    L += T * (S - S * sT) / ext;
    T *= sT;
  }
}

// the mip a cube map of size n needs where a pixel covers foot radians, seen at cosine c: worked
// out, so that no derivative is taken inside a branch
float LodOf(float foot, float n, float c) { return max(0.0, log2(foot * n / 1.5708 / pow(max(c, 0.05), 0.75)) - 0.2); }

// ---- the clouds: a height field over a shell
float ThickAt(float3 d, float lod) { return gCld.SampleLevel(gCldS, d, lod).r; }
struct Cloud {
  float3 col;
  float a;
};
Cloud Clouds(float3 p, float3 rd, float foot)
{
  static const float kStep[5] = {7.0, 16.0, 34.0, 66.0, 120.0};
  Cloud k;
  float r = length(p);
  float3 up = p / r;
  float cv = max(-dot(rd, up), 0.0), c = max(cv, 0.16);
  float lod = LodOf(foot, gGround.w, cv);
  // the top of the cloud is nearer the eye than its foot: slide along the view until the ray meets it
  float3 slide = (rd + up * dot(-rd, up)) / c;
  float3 q = up;
  float t = 0.0;
  int i;
  for (i = 0; i < 3; i++) {
    t = ThickAt(CloudUnturn(q), lod);
    q = normalize(up - slide * (t * gCloud.y / gAtm.x));
  }
  float3 d = CloudUnturn(q);
  float2 m = gCld.SampleLevel(gCldS, d, lod).rg;
  t = m.r;
  // finer billows than the map holds, eating into the thin edges
  float f1 = Fine(foot, 420.0), f2 = Fine(foot, 1100.0), n = 0.0;
  if (f1 > 0.0)
    n += (Noise(d * 420.0) - 0.5) * 0.9 * f1;
  if (f2 > 0.0)
    n += (Noise(d * 1100.0) - 0.5) * 0.6 * f2;
  t = saturate(t + n * 0.46 * smoothstep(0.0, 0.22, t) * (1.15 - t));
  float mu = dot(up, gSun.xyz);
  // the sun's side: how much higher the cloud stands on the way to the sun than the light does
  float3 st = gSun.xyz - up * mu;
  float sl = max(length(st), 1e-3);
  st = CloudUnturn(st / sl);
  float rise = max(mu, 0.02) / sl;
  float occ = 0.0, near = t;
  for (i = 0; i < 5; i++) {
    float s = kStep[i];
    float ti = ThickAt(normalize(d + st * (s / gAtm.x)), lod + i * 0.4);
    if (i == 1)
      near = ti;
    occ = max(occ, saturate((ti - t) * gCloud.y / s - rise * 0.9) * (1.0 - i * 0.12));
  }
  float relief = clamp((t - near) * gCloud.y / 12.0, -0.75, 0.75) * smoothstep(0.02, 0.40, max(t, near));
  float hollow = clamp((ThickAt(d, lod + 3.5) - t) * 1.6, 0.0, 0.5);
  float lit = clamp(mu * 0.86 + relief * (0.30 + 0.60 * sqrt(max(1.0 - mu * mu, 0.0))), 0.0, 1.05) *
              smoothstep(-0.05, 0.10, mu) * (1.0 - gCloud.w * occ) * (1.0 - hollow);
  float rc = gAtm.x + gCloud.x + t * gCloud.y * 0.35;
  float3 sunT = Trans(rc, mu) * EarthShadow(rc, mu), amb = Multi(rc, mu) * 4.0 * PI * 0.42;
  float cs = dot(rd, gSun.xyz), ph = 0.82 + 0.9 * PhaseHG(cs, 0.6) * (1.0 - t);
  float3 col = gCloudCol.rgb * gSun.w * gSunCol.rgb * (sunT * lit * ph / PI + amb * (0.55 + 0.45 * t));
  if (gSun2.w > 0.0) {
    float mu2 = dot(up, gSun2.xyz);
    float3 s2 = gSun2.xyz - up * mu2;
    s2 = CloudUnturn(s2 / max(length(s2), 1e-3));
    float n2 = max(ThickAt(normalize(d + s2 * (9.0 / gAtm.x)), lod), ThickAt(normalize(d + s2 * (26.0 / gAtm.x)), lod + 0.5) * 0.9);
    float r2 = clamp((t - n2) * gCloud.y / 9.0, -0.9, 0.9);
    col += gCloudCol.rgb * gSun2.w * gSun2Col.rgb * Trans(rc, mu2) * EarthShadow(rc, mu2) *
           clamp(mu2 * 0.75 + 0.05 + r2 * 0.75, 0.0, 1.1) * (0.35 + 0.65 * smoothstep(0.0, 0.5, t)) * (1.0 - hollow) / PI;
  }
  col += gCloudCol.rgb * gNight.rgb;
  // lit from below by whatever glows under it, more where the cloud is thin
  if (gCloud2.x > 0.0) {
    float3 gd = Unturn(up);
    float g = gWet.SampleLevel(gWetS, gd, 4.5).r, g2 = gWet.SampleLevel(gWetS, gd, 6.0).r;
    col += (HeatLight(min(1.0, g * 1.5 + 0.02)) * 1.3 + gHeat.rgb * float3(0.9, 0.55, 0.4) * g2 * 0.55 * gGround.z * 0.2) *
           gCloud2.x * (1.0 - 0.72 * t) * 0.5;
  }
  float body = 1.0 - exp(-gCloud.z * t * (0.35 + t) * 1.35 / max(c, 0.30));
  float veil = m.g * gCloudCol.w * min(1.6, 0.55 / c);
  float3 vc = gCloudCol.rgb * gSun.w * gSunCol.rgb * (sunT * max(mu, 0.0) / PI + amb * 0.6 + gNight.rgb);
  k.a = 1.0 - (1.0 - body) * (1.0 - min(veil, 0.75));
  k.col = k.a > 1e-4 ? lerp(vc, col, body / max(k.a, 1e-4)) : col;
  return k;
}

// ---- the ground
float3 Ground(float3 p, float3 rd, float foot)
{
  static const float kStep[5] = {7.0, 15.0, 30.0, 56.0, 100.0};
  float3 up = normalize(p), V = -rd, d = Unturn(up);
  float cv = max(dot(up, V), 0.0);
  float lod = LodOf(foot, gGround.w, cv);
  int i;
  float3 alb = gAlb.SampleLevel(gAlbS, d, lod).rgb;
  float2 sf = gSurf.SampleLevel(gSurfS, d, lod).rg;
  float wet = gWet.SampleLevel(gWetS, d, lod).r;
  float3 nm = gNrm.SampleLevel(gNrmS, d, lod).rgb * 2.0 - 1.0;
  float still = wet * gGround.y, heat = gGround.z > 0.0 ? wet : 0.0, rough = clamp(sf.g, 0.08, 1.0);
  float3 n = normalize(d + (nm - d) * gSunCol.w * (1.0 - still));
  // grain the maps cannot hold
  for (i = 0; i < 2; i++) {
    float sc = i == 0 ? 520.0 : 1300.0, f = Fine(foot, sc) * (1.0 - still);
    if (f > 0.0) {
      float3 q = d * sc;
      const float e = 0.35;
      float3 g = float3(Noise(q + float3(e, 0, 0)) - Noise(q - float3(e, 0, 0)), Noise(q + float3(0, e, 0)) - Noise(q - float3(0, e, 0)),
                        Noise(q + float3(0, 0, e)) - Noise(q - float3(0, 0, e))) / (2.0 * e);
      n = normalize(n - (g - d * dot(g, d)) * f * (i == 0 ? 0.22 : 0.16));
      alb *= 1.0 + (Noise(q * 1.3 + 9.0) - 0.5) * 0.30 * f;
    }
  }
  n = Turn(n);
  float mu = dot(up, gSun.xyz), sinz = sqrt(max(1.0 - mu * mu, 1e-4));
  float3 sunT = Trans(gAtm.x + 0.05, mu) * EarthShadow(gAtm.x + 0.05, mu);
  // ranges throw shadows when the sun is low: does the ground on the way to it stand above the ray
  float3 st = Unturn((gSun.xyz - up * mu) / sinz);
  float hs = 1.0;
  if (mu > -0.03 && mu < 0.55 && still < 0.5) {
    float rise = max(mu, 0.0) / sinz;
    for (i = 0; i < 5; i++) {
      float s = kStep[i];
      float hh = gSurf.SampleLevel(gSurfS, normalize(d + st * (s / gAtm.x)), lod + i * 0.35).r;
      hs = min(hs, 1.0 - clamp(((hh - sf.r) * gGround.x * 5.0 / s - rise) * 3.0, 0.0, 0.88));
    }
  }
  // the clouds' shadows, thrown away from the sun
  float shade = 1.0;
  if (mu > -0.02) {
    float3 cs = CloudUnturn(up), cst = CloudUnturn(gSun.xyz - up * mu) / sinz;
    float off = min((gCloud.x + gCloud.y * 0.55) * sinz / max(mu, 0.12), 190.0) / gAtm.x;
    float a = ThickAt(normalize(cs + cst * off), lod + 0.8), b = ThickAt(normalize(cs + cst * off * 0.6), lod + 1.2);
    shade = 1.0 - 0.86 * (1.0 - exp(-gCloud.z * 0.75 * max(a, b * 0.7)));
  }
  float ndl = max(dot(n, gSun.xyz), 0.0) * smoothstep(-0.04, 0.09, mu);
  float3 H = normalize(gSun.xyz + V);
  float ndv = max(dot(n, V), 1e-3), ndh = max(dot(n, H), 0.0), vdh = max(dot(V, H), 0.0);
  float3 sky = Multi(gAtm.x, mu) * 4.0 * PI * 0.5;
  // wind on the water: rougher and calmer patches break the sun's glitter up
  if (still > 0.01) {
    float w = Fbm(d * 26.0) - 0.45;
    rough = lerp(rough, 0.25 + 0.22 * w, still);
  }
  float a2 = pow(rough, 4.0), D = a2 / (PI * pow(ndh * ndh * (a2 - 1.0) + 1.0, 2.0)), kk = (rough + 1.0) * (rough + 1.0) / 8.0;
  float G = ndl / (ndl * (1.0 - kk) + kk) * ndv / (ndv * (1.0 - kk) + kk), F = 0.02 + 0.98 * pow(saturate(1.0 - vdh), 5.0);
  float spec = D * G * F / max(4.0 * ndl * ndv, 1e-3) * lerp(0.6, 1.0, still);
  float3 L = gSun.w * gSunCol.rgb * (sunT * ndl * shade * hs * (alb / PI + spec) + alb * sky * (0.55 + 0.45 * shade));
  float fr = 0.02 + 0.98 * pow(saturate(1.0 - cv), 5.0);
  L += still * fr * gSun.w * gSunCol.rgb * sky * 0.35;
  if (gSun2.w > 0.0) {
    float mu2 = dot(up, gSun2.xyz);
    L += alb / PI * gSun2.w * gSun2Col.rgb * Trans(gAtm.x + 0.05, mu2) * EarthShadow(gAtm.x + 0.05, mu2) * max(dot(n, gSun2.xyz), 0.0);
  }
  L += alb * gNight.rgb;
  if (gLight.w > 0.0) {
    float g = gLgt.SampleLevel(gLgtS, d, max(lod - 0.5, 0.0)).r;
    L += lerp(gLight.rgb, 1.0, g * g * 0.45) * gLight.w * g * (0.25 + 0.75 * g) * (1.0 - smoothstep(-0.03, 0.17, mu));
  }
  if (gGround.z > 0.0) {
    // the melt moves: slow swells of brightness, and a glow on the rock beside it
    float swell = 0.86 + 0.28 * Noise(d * 60.0 + float3(0.0, gRes.z * 0.10, 0.0));
    float halo = gWet.SampleLevel(gWetS, d, max(lod, 3.2)).r;
    L += HeatLight(saturate(heat * swell)) + gHeat.rgb * float3(0.9, 0.45, 0.3) * halo * halo * gGround.z * 0.30 * (0.3 + alb.r * 6.0);
  }
  return L;
}

float3 MoonLight(float3 p, float3 rd, float4 m, float4 mc, float foot)
{
  float3 up = normalize(p - m.xyz), col = mc.rgb;
  if (mc.w > 0.5) {
    // a gas giant: bands that fray where they meet, soft at the edge
    float3 q = normalize(float3(up.x, up.y + 0.34 * up.x, up.z));
    float w = Fbm(float3(q.x * 3.0, q.y * 16.0, q.z * 3.0)) - 0.5, y = q.y + w * 0.05;
    float b = 0.55 + 0.30 * sin(y * 24.0) + 0.16 * sin(y * 57.0 + 1.0) + 0.5 * w, mu = dot(up, gSun.xyz);
    return lerp(col * 0.55, col * float3(1.35, 1.25, 1.1), saturate(b)) *
           (gSun.w * gSunCol.rgb * smoothstep(-0.12, 1.0, mu) / PI * (0.35 + 0.65 * max(dot(up, -rd), 0.0)) + 0.004);
  }
  float lod = LodOf(foot, MOON_SIZE, max(dot(up, -rd), 0.0));
  float3 alb = gMoonAlb.SampleLevel(gMoonAlbS, up, lod).rgb * col * 2.4;
  float3 n = normalize(up + ((gMoonNrm.SampleLevel(gMoonNrmS, up, lod).rgb * 2.0 - 1.0) - up) * 1.4);
  float m0 = max(dot(n, gSun.xyz), 0.0) * smoothstep(-0.03, 0.06, dot(up, gSun.xyz)), v = max(dot(n, -rd), 0.02);
  float3 L = gSun.w * gSunCol.rgb * (2.0 / PI) * m0 / (m0 + v);
  if (gSun2.w > 0.0) {
    float b = max(dot(n, gSun2.xyz), 0.0);
    L += gSun2.w * gSun2Col.rgb * (1.0 / PI) * b / (b + v);
  }
  return alb * (L * 0.55 + 0.006);
}

float3 StarTint(float t)
{
  return lerp(lerp(float3(1.0, 0.62, 0.42), float3(1.0, 0.95, 0.9), smoothstep(0.0, 0.5, t)), float3(0.72, 0.82, 1.0),
              smoothstep(0.55, 1.0, t));
}
float3 Stars(float3 d, float scale, float prob, float gain, float sharp)
{
  float3 cell = floor(d * scale), h = Hash3(cell);
  if (h.x > prob)
    return 0.0;
  float3 sd = normalize(cell + 0.25 + 0.5 * Hash3(cell + 7.7));
  float r = length(d - sd) * gRes.w / 0.8;
  return StarTint(h.z) * gain * pow(h.y, sharp) * exp(-0.5 * r * r);
}
float3 Sky(float3 d)
{
  float3 w = float3(Fbm(d * 1.7 + 1.0), Fbm(d * 1.7 + 5.2), Fbm(d * 1.7 - 3.4)) - 0.5;
  float gas = smoothstep(0.42, 0.72, Fbm(d * 2.6 + w * 2.0 + 4.0));
  float fil = pow(saturate(1.0 - abs(2.0 * Fbm(d * 7.0 + w * 3.0) - 1.0)), 6.0);
  float3 c = gNeb.rgb * gNeb.w * (gas * 0.9 + gas * fil * 1.6 + 0.10);
  return c + (Stars(d, 60.0, 0.05, 14.0, 9.0) + Stars(d, 170.0, 0.05, 1.6, 5.0) + Stars(d, 420.0, 0.05, 0.35, 2.5)) * gStars.x;
}

float4 PSWorld(VSOut i) : SV_Target
{
  float2 s = i.pos.xy / gRes.xy * 2.0 - 1.0;
  s.y = -s.y;
  float3 rd = normalize(gCamF.xyz + s.x * gCamR.w * gCamR.xyz + s.y * gCamU.w * gCamU.xyz), ro = gCamP.xyz;
  float px = 1.0 / gRes.w, tca = -dot(ro, rd), miss = sqrt(max(dot(ro, ro) - tca * tca, 0.0));
  float2 tg = Sphere(ro, rd, gAtm.x), ta = Sphere(ro, rd, gAtm.y), tc = Sphere(ro, rd, gAtm.x + gCloud.x + gCloud.y * 0.35);
  // the silhouettes are smoothed by how much of the pixel they cover, so no supersampling
  float cov = tca > 0.0 ? saturate((gAtm.x - miss) / (px * tca) + 0.5) : 0.0;
  float3 back = 0.0;
  if (cov < 1.0) {
    const float4 moon[3] = {gMoon0, gMoon1, gMoon2};
    const float4 moonCol[3] = {gMoonCol0, gMoonCol1, gMoonCol2};
    back = Sky(rd);
    for (int k = 0; k < 3; k++) {
      float3 om = moon[k].xyz - ro;
      float tm = dot(om, rd), b = sqrt(max(dot(om, om) - tm * tm, 0.0));
      float mc = tm > 0.0 && moon[k].w > 0.0 ? saturate((moon[k].w - b) / (px * tm) + 0.5) : 0.0;
      if (mc > 0.0) {
        float2 h = Sphere(ro - moon[k].xyz, rd, moon[k].w);
        float3 mp = ro + rd * (h.x > 0.0 ? h.x : tm);
        back = lerp(back, MoonLight(mp, rd, moon[k], moonCol[k], px * tm / moon[k].w), mc);
      }
    }
  }
  float tEnd = cov > 0.0 ? (tg.x > 0.0 ? tg.x : tca) : 1e9;
  if (cov > 0.0) {
    float3 gp = tg.x > 0.0 ? ro + rd * tg.x : normalize(ro + rd * tca) * gAtm.x;
    back = lerp(back, Ground(gp, rd, px * length(gp - ro) / gAtm.x), cov);
  }
  float3 L = 0.0, T = 1.0;
  if (ta.y > 0.0) {
    float t0 = max(ta.x, 0.0), t1 = min(ta.y, tEnd), a = t0;
    if (tc.x > t0 && tc.x < t1) {
      Air(ro, rd, t0, tc.x, 8, L, T);
      float3 cp = ro + rd * tc.x;
      Cloud k = Clouds(cp, rd, px * tc.x / gAtm.x);
      // at the limb the ray skims the deck: fade it out there so its edge is not a line
      float edge = smoothstep(0.0, 0.10, -dot(rd, normalize(cp)));
      L += T * k.col * k.a * edge;
      T *= 1.0 - k.a * edge;
      a = tc.x;
    }
    Air(ro, rd, a, t1, 14, L, T);
  }
  // the bright edge: thin air lit through, brightest at the rim, reaching further out than the tables' air
  if (tca > 0.0) {
    float x = miss - gAtm.x, e = x > 0.0 ? exp(-x / gEdge2.x) : exp(x / gEdge2.y), m = dot(normalize(ro + rd * tca), gSun.xyz);
    L += gEdge.rgb * gEdge.w * gSun.w * gSunCol.rgb * e * smoothstep(-0.30, 0.70, m) * (0.75 + 0.5 * max(dot(rd, gSun.xyz), 0.0));
  }
  return float4(min((L + T * back) * gCamF.w, 60000.0), 1.0);
}

// ---- bloom, and the picture
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] Texture2D<float4> gSource : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]] SamplerState gSourceS : register(s0, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]] Texture2D<float4> gBelow : register(t1, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]] SamplerState gBelowS : register(s1, space2);

// port_gpu_planet.cpp, PlanetBloomParams.
[[vk::binding(0, 3)]] cbuffer PlanetBloom : register(b0, space3)
{
  float4 gBloomSize;   // the target's 1 / width, 1 / height; a texel of the source, or of the level below
  float4 gBloomWeight; // this level's, the level below's
};

float3 Down(float2 uv, float x, float y) { return gSource.SampleLevel(gSourceS, uv + float2(x, y) * gBloomSize.zw, 0).rgb; }
// Jimenez's 13 taps
float4 PSWorldDown(VSOut i) : SV_Target
{
  float2 uv = i.pos.xy * gBloomSize.xy;
  float3 c = Down(uv, 0, 0) * 0.125;
  c += (Down(uv, -2, 2) + Down(uv, 2, 2) + Down(uv, -2, -2) + Down(uv, 2, -2)) * 0.03125;
  c += (Down(uv, 0, 2) + Down(uv, -2, 0) + Down(uv, 2, 0) + Down(uv, 0, -2)) * 0.0625;
  c += (Down(uv, -1, 1) + Down(uv, 1, 1) + Down(uv, -1, -1) + Down(uv, 1, -1)) * 0.125;
  return float4(c, 1.0);
}
float3 Below(float2 uv, float x, float y) { return gBelow.SampleLevel(gBelowS, uv + float2(x, y) * gBloomSize.zw, 0).rgb; }
float4 PSWorldUp(VSOut i) : SV_Target
{
  float2 uv = i.pos.xy * gBloomSize.xy;
  float3 s = Below(uv, 0, 0) * 4.0 + (Below(uv, -1, 0) + Below(uv, 1, 0) + Below(uv, 0, -1) + Below(uv, 0, 1)) * 2.0;
  s += Below(uv, -1, -1) + Below(uv, 1, -1) + Below(uv, -1, 1) + Below(uv, 1, 1);
  return float4(gSource.SampleLevel(gSourceS, uv, 0).rgb * gBloomWeight.x + s / 16.0 * gBloomWeight.y, 1.0);
}

// port_world.h, PlanetPost.
[[vk::binding(0, 3)]] cbuffer PlanetPost : register(b0, space3)
{
  float4 gPost;       // exposure, bloom, vignette, grain
  float4 gPostSize;   // 1 / width, 1 / height, time
  float4 gShadeName;  // the shade under the planet's name: its centre and 1 / its radii, in the picture
  float4 gShadeTitle; // and under the title
  float4 gShade;      // how much of each
};
float Hash1(float x) { return frac(sin(x * 127.1) * 43758.5453); }
// ACES, Hill's fit of the RRT and ODT
float3 Aces(float3 c)
{
  static const float3x3 A = {0.59719, 0.35458, 0.04823, 0.07600, 0.90834, 0.01566, 0.02840, 0.13383, 0.83777};
  static const float3x3 B = {1.60475, -0.53108, -0.07367, -0.10208, 1.10813, -0.00605, -0.00327, -0.07276, 1.07602};
  c = mul(A, c);
  float3 a = c * (c + 0.0245786) - 0.000090537, b = c * (0.983729 * c + 0.4329510) + 0.238081;
  return saturate(mul(B, a / b));
}
float3 Srgb(float3 c) { return lerp(c * 12.92, 1.055 * pow(max(c, 1e-6), 1.0 / 2.4) - 0.055, step(0.0031308, c)); }
float4 PSWorldFinal(VSOut i) : SV_Target
{
  float2 uv = i.pos.xy * gPostSize.xy;
  float3 col = (gSource.SampleLevel(gSourceS, uv, 0).rgb + gBelow.SampleLevel(gBelowS, uv, 0).rgb * gPost.y * 0.3) * gPost.x;
  float2 v = uv - 0.5;
  col *= 1.0 - gPost.z * dot(v, v) * 1.6;
  col = Srgb(Aces(col));
  // the shade the words stand on, dark blue as the sky
  static const float3 kNight = float3(1.0, 3.0, 8.0) / 255.0;
  float title = length((uv - gShadeTitle.xy) * gShadeTitle.zw);
  col = lerp(col, kNight, gShade.y * saturate(1.0 - title));
  float name = length((uv - gShadeName.xy) * gShadeName.zw);
  float dark = name < 0.62 ? lerp(0.86, 0.46, saturate((name - 0.34) / 0.28)) : lerp(0.46, 0.0, saturate((name - 0.62) / 0.38));
  col = lerp(col, kNight, gShade.x * dark);
  float n = Hash1(dot(i.pos.xy, float2(0.1031, 0.1137)) + gPostSize.z) + Hash1(dot(i.pos.xy, float2(0.0973, 0.1099)) - gPostSize.z) - 1.0;
  return float4(col + n * gPost.w / 255.0, 1.0);
}
