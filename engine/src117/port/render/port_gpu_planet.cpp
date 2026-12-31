// port_gpu_planet.cpp -- the realistic planet behind the menus on the GPU: its worlds' maps, and the
// passes of shaders/planet.hlsl into the planet's texture (port_gpu_ui.cpp). Presentation only.
#include <windows.h>
#include <string.h>
#include <memory>
#include <string>
#include "VSFull.dxil.h"
#include "VSFull.spv.h"
#include "PSAirTrans.dxil.h"
#include "PSAirTrans.spv.h"
#include "PSAirMulti.dxil.h"
#include "PSAirMulti.spv.h"
#include "PSWorld.dxil.h"
#include "PSWorld.spv.h"
#include "PSWorldDown.dxil.h"
#include "PSWorldDown.spv.h"
#include "PSWorldUp.dxil.h"
#include "PSWorldUp.spv.h"
#include "PSWorldFinal.dxil.h"
#include "PSWorldFinal.spv.h"
#if defined(__APPLE__)
#include "VSFull.msl.h"
#include "PSAirTrans.msl.h"
#include "PSAirMulti.msl.h"
#include "PSWorld.msl.h"
#include "PSWorldDown.msl.h"
#include "PSWorldUp.msl.h"
#include "PSWorldFinal.msl.h"
#endif
#include "port_gpu_internal.h"
#include "port_planetmaps.h"

namespace {

enum { TRANS_W = 256, TRANS_H = 64, MULTI = 32, LEVELS = 6 };
const SDL_GPUTextureFormat HDR = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
// a world not drawn for this long gives its memory back, in a game above all
const Uint64 KEEP_MS = 20000;

// planet.hlsl's PlanetBloom.
struct PlanetBloomParams {
  float size[4];
  float weight[4];
};

// A world's maps, being loaded, going up a map a frame, or drawn from.
struct Set {
  std::string name;
  bool bSmall = false;
  std::shared_ptr<PlanetLoad> load;  // until the last map is up
  SDL_GPUTexture *maps[PLANET_MAPS] = {};
  int nUp = 0;       // the maps up so far
  int nSize = 0;
  bool bReady = false, bFailed = false;
  Uint64 nUsed = 0;
};

Set g_worlds[2];  // the one shown and the one it is changing to
Set g_moon;
std::string g_note;  // what the log is told next
SDL_GPUGraphicsPipeline *g_trans, *g_multi, *g_world, *g_down, *g_up, *g_final;
SDL_GPUSampler *g_cube;
SDL_GPUTexture *g_transTex, *g_multiTex, *g_hdr, *g_downs[LEVELS], *g_ups[LEVELS - 1];
SDL_GPUTexture *g_dark;  // for a world with no cities
int g_nHdrW, g_nHdrH;
bool g_bTried, g_bAirOk;
PlanetAir g_air;  // the air the tables hold

SDL_GPUTextureFormat FormatOf(int map)
{
  switch (map) {
    case PLANET_ALBEDO: return SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM_SRGB;
    case PLANET_NORMAL: return SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM;
    case PLANET_SURF:
    case PLANET_CLOUD: return SDL_GPU_TEXTUREFORMAT_BC5_RG_UNORM;
    default: return SDL_GPU_TEXTUREFORMAT_BC4_R_UNORM;
  }
}

SDL_GPUTexture *Cube(SDL_GPUTextureFormat format, int nSize, int nLevels)
{
  SDL_GPUTextureCreateInfo info;
  SDL_zero(info);
  info.type = SDL_GPU_TEXTURETYPE_CUBE;
  info.format = format;
  info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
  info.width = info.height = static_cast<Uint32>(nSize);
  info.layer_count_or_depth = 6;
  info.num_levels = static_cast<Uint32>(nLevels);
  return SDL_CreateGPUTexture(g_device, &info);
}

SDL_GPUGraphicsPipeline *Pass(SDL_GPUShader *pVs, SDL_GPUShader *pPs, SDL_GPUTextureFormat format)
{
  SDL_GPUGraphicsPipeline *p = pVs != NULL && pPs != NULL ? GpuPipeline(pVs, pPs, format) : NULL;
  if (pPs != NULL)
    SDL_ReleaseGPUShader(g_device, pPs);
  return p;
}

bool Ready(void)
{
  return g_trans != NULL && g_multi != NULL && g_world != NULL && g_down != NULL && g_up != NULL && g_final != NULL &&
         g_cube != NULL && g_transTex != NULL && g_multiTex != NULL && g_dark != NULL;
}

// The pipelines and the fixed textures, once. False on a card that cannot: the plain planet then.
bool Init(void)
{
  if (g_bTried)
    return Ready();
  g_bTried = true;
  for (int i = 0; i < PLANET_MAPS; ++i)
    if (!SDL_GPUTextureSupportsFormat(g_device, FormatOf(i), SDL_GPU_TEXTURETYPE_CUBE, SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
      g_note = "planet: this card does not take the maps' formats";
      return false;
    }
  if (!SDL_GPUTextureSupportsFormat(g_device, HDR, SDL_GPU_TEXTURETYPE_2D,
                                    SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET)) {
    g_note = "planet: this card has no half-float targets";
    return false;
  }
  const SDL_GPUShaderStage ps = SDL_GPU_SHADERSTAGE_FRAGMENT;
  SDL_GPUShader *pVs = GpuShader(GPU_CODE(VSFull), "VSFull", SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, 0);
  g_trans = Pass(pVs, GpuShader(GPU_CODE(PSAirTrans), "PSAirTrans", ps, 0, 0, 1), HDR);
  g_multi = Pass(pVs, GpuShader(GPU_CODE(PSAirMulti), "PSAirMulti", ps, 1, 0, 1), HDR);
  g_world = Pass(pVs, GpuShader(GPU_CODE(PSWorld), "PSWorld", ps, 10, 0, 2), HDR);
  g_down = Pass(pVs, GpuShader(GPU_CODE(PSWorldDown), "PSWorldDown", ps, 1, 0, 1), HDR);
  g_up = Pass(pVs, GpuShader(GPU_CODE(PSWorldUp), "PSWorldUp", ps, 2, 0, 1), HDR);
  g_final = Pass(pVs, GpuShader(GPU_CODE(PSWorldFinal), "PSWorldFinal", ps, 2, 0, 1), SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
  if (pVs != NULL)
    SDL_ReleaseGPUShader(g_device, pVs);
  SDL_GPUSamplerCreateInfo info;
  SDL_zero(info);
  info.min_filter = info.mag_filter = SDL_GPU_FILTER_LINEAR;
  info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
  info.address_mode_u = info.address_mode_v = info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  info.max_lod = 16.0f;
  g_cube = SDL_CreateGPUSampler(g_device, &info);
  const SDL_GPUTextureUsageFlags both = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
  g_transTex = GpuTexture(HDR, both, TRANS_W, TRANS_H);
  g_multiTex = GpuTexture(HDR, both, MULTI, MULTI);
  g_dark = Cube(SDL_GPU_TEXTUREFORMAT_R8_UNORM, 4, 1);
  SDL_GPUTransferBuffer *pUp = GpuTransfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, 16);
  SDL_GPUCommandBuffer *pCmd = g_dark != NULL && pUp != NULL ? SDL_AcquireGPUCommandBuffer(g_device) : NULL;
  if (pCmd != NULL) {
    if (void *p = SDL_MapGPUTransferBuffer(g_device, pUp, false)) {
      memset(p, 0, 16);
      SDL_UnmapGPUTransferBuffer(g_device, pUp);
    }
    SDL_GPUCopyPass *pCopy = SDL_BeginGPUCopyPass(pCmd);
    for (Uint32 f = 0; f < 6; ++f) {
      SDL_GPUTextureTransferInfo from;
      SDL_GPUTextureRegion to;
      SDL_zero(from);
      SDL_zero(to);
      from.transfer_buffer = pUp;
      to.texture = g_dark;
      to.layer = f;
      to.w = to.h = 4;
      to.d = 1;
      SDL_UploadToGPUTexture(pCopy, &from, &to, false);
    }
    SDL_EndGPUCopyPass(pCopy);
    SDL_SubmitGPUCommandBuffer(pCmd);
  }
  if (pUp != NULL)
    SDL_ReleaseGPUTransferBuffer(g_device, pUp);
  if (!Ready())
    g_note = std::string("planet: its passes did not build: ") + SDL_GetError();
  return Ready();
}

void Drop(Set &s)
{
  if (s.load)
    s.load->bDrop = true;
  for (SDL_GPUTexture *&t : s.maps)
    if (t != NULL)
      SDL_ReleaseGPUTexture(g_device, t);
  s = Set();
}

// One more of a loaded set's maps up: a map a frame, so no frame waits long.
bool UploadNext(Set &s)
{
  const PlanetMapData &m = s.load->maps[s.nUp];
  if (m.nSize == 0) {
    ++s.nUp;
    return true;
  }
  size_t nBytes = 0;
  for (const std::vector<unsigned char> &f : m.faces)
    nBytes += f.size();
  SDL_GPUTexture *pTex = Cube(FormatOf(s.nUp), m.nSize, m.nLevels);
  SDL_GPUTransferBuffer *pUp = pTex != NULL ? GpuTransfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, static_cast<Uint32>(nBytes)) : NULL;
  Uint8 *p = pUp != NULL ? static_cast<Uint8 *>(SDL_MapGPUTransferBuffer(g_device, pUp, false)) : NULL;
  SDL_GPUCommandBuffer *pCmd = p != NULL ? SDL_AcquireGPUCommandBuffer(g_device) : NULL;
  if (pCmd != NULL) {
    SDL_GPUCopyPass *pCopy = SDL_BeginGPUCopyPass(pCmd);
    Uint32 at = 0;
    for (Uint32 f = 0; f < 6; ++f) {
      SDL_memcpy(p + at, m.faces[f].data(), m.faces[f].size());
      int nSide = m.nSize;
      for (int l = 0; l < m.nLevels; ++l, nSide /= 2) {
        SDL_GPUTextureTransferInfo from;
        SDL_GPUTextureRegion to;
        SDL_zero(from);
        SDL_zero(to);
        from.transfer_buffer = pUp;
        from.offset = at;
        to.texture = pTex;
        to.layer = f;
        to.mip_level = static_cast<Uint32>(l);
        to.w = to.h = static_cast<Uint32>(nSide);
        to.d = 1;
        SDL_UploadToGPUTexture(pCopy, &from, &to, false);
        at += PlanetLevelBytes(static_cast<PlanetMap>(s.nUp), nSide);
      }
    }
    SDL_UnmapGPUTransferBuffer(g_device, pUp);
    p = NULL;
    SDL_EndGPUCopyPass(pCopy);
    SDL_SubmitGPUCommandBuffer(pCmd);
  }
  if (p != NULL)
    SDL_UnmapGPUTransferBuffer(g_device, pUp);
  if (pUp != NULL)
    SDL_ReleaseGPUTransferBuffer(g_device, pUp);
  if (pCmd == NULL) {
    if (pTex != NULL)
      SDL_ReleaseGPUTexture(g_device, pTex);
    return false;
  }
  s.maps[s.nUp++] = pTex;
  s.nSize = m.nSize;
  return true;
}

// A set brought on: started, waited for, its maps sent up.
void Step(Set &s, const char *pszName, bool bLights, bool bSmall, Uint64 nNow)
{
  s.nUsed = nNow;
  if (s.bReady || s.bFailed)
    return;
  if (!s.load) {
    s.name = pszName;
    s.bSmall = bSmall;
    s.load = PlanetLoadStart(pszName, bLights, bSmall);
    return;
  }
  const int state = s.load->state;
  if (state == PlanetLoad::LOADING)
    return;
  if (state == PlanetLoad::FAILED || !UploadNext(s)) {
    g_note = "planet: " + s.name + " does not load: " + (state == PlanetLoad::FAILED ? s.load->error : std::string(SDL_GetError()));
    const std::string name = s.name;
    Drop(s);
    s.name = name;  // kept, so it is not tried again each frame
    s.bSmall = bSmall;
    s.bFailed = true;
    s.nUsed = nNow;
    return;
  }
  if (s.nUp == PLANET_MAPS) {
    char sz[128];
    SDL_snprintf(sz, sizeof sz, "planet: %s's maps, %d a side, read in %.2f s", s.name.c_str(), s.nSize, s.load->dSeconds);
    g_note = sz;
    s.load.reset();
    s.bReady = true;
  }
}

bool Fit(int nW, int nH)
{
  if (g_hdr != NULL && g_nHdrW == nW && g_nHdrH == nH)
    return true;
  if (g_hdr != NULL)
    SDL_ReleaseGPUTexture(g_device, g_hdr);
  for (SDL_GPUTexture *&t : g_downs)
    if (t != NULL)
      SDL_ReleaseGPUTexture(g_device, t), t = NULL;
  for (SDL_GPUTexture *&t : g_ups)
    if (t != NULL)
      SDL_ReleaseGPUTexture(g_device, t), t = NULL;
  const SDL_GPUTextureUsageFlags both = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
  g_nHdrW = nW;
  g_nHdrH = nH;
  g_hdr = GpuTexture(HDR, both, nW, nH);
  bool bOk = g_hdr != NULL;
  for (int i = 0; i < LEVELS; ++i) {
    nW = SDL_max(1, nW >> 1);
    nH = SDL_max(1, nH >> 1);
    g_downs[i] = GpuTexture(HDR, both, nW, nH);
    bOk = bOk && g_downs[i] != NULL;
    if (i < LEVELS - 1) {
      g_ups[i] = GpuTexture(HDR, both, nW, nH);
      bOk = bOk && g_ups[i] != NULL;
    }
  }
  if (!bOk && g_hdr != NULL) {  // tried again next frame
    SDL_ReleaseGPUTexture(g_device, g_hdr);
    g_hdr = NULL;
  }
  return bOk;
}

// One full-screen pass: textures sampled through g_linear, or, from the third, the cube maps'.
void Draw(SDL_GPUCommandBuffer *pCmd, SDL_GPUTexture *pTarget, SDL_GPUGraphicsPipeline *pPipeline,
          SDL_GPUTexture *const *ppTex, int nTex)
{
  SDL_GPUColorTargetInfo target;
  SDL_zero(target);
  target.texture = pTarget;
  target.load_op = SDL_GPU_LOADOP_DONT_CARE;
  target.store_op = SDL_GPU_STOREOP_STORE;
  target.cycle = true;
  SDL_GPURenderPass *pPass = SDL_BeginGPURenderPass(pCmd, &target, 1, NULL);
  SDL_BindGPUGraphicsPipeline(pPass, pPipeline);
  SDL_GPUTextureSamplerBinding bind[10];
  for (int i = 0; i < nTex; ++i) {
    bind[i].texture = ppTex[i];
    bind[i].sampler = i < 2 ? g_linear : g_cube;
  }
  if (nTex > 0)
    SDL_BindGPUFragmentSamplers(pPass, 0, bind, static_cast<Uint32>(nTex));
  SDL_DrawGPUPrimitives(pPass, 3, 1, 0, 0);
  SDL_EndGPURenderPass(pPass);
}

Set *Find(const char *pszWorld)
{
  for (Set &s : g_worlds)
    if (s.name == pszWorld)
      return &s;
  return NULL;
}

}  // namespace

int PortGpuPlanetAsk(const char *pszWorld, bool bLights, bool bSmall)
{
  if (g_device == NULL || !Init())
    return PORT_PLANET_NONE;
  const Uint64 nNow = SDL_GetTicks();
  Set *p = Find(pszWorld);
  if (p != NULL && p->bSmall != bSmall)
    Drop(*p), p = NULL;
  if (p == NULL) {
    p = g_worlds[0].nUsed <= g_worlds[1].nUsed ? &g_worlds[0] : &g_worlds[1];
    Drop(*p);
  }
  Step(*p, pszWorld, bLights, bSmall, nNow);
  Step(g_moon, "moon", false, false, nNow);
  if (p->bFailed || g_moon.bFailed)
    return PORT_PLANET_NONE;
  return p->bReady && g_moon.bReady ? PORT_PLANET_READY : PORT_PLANET_LOADING;
}

std::string PortGpuPlanetNote(void)
{
  std::string s;
  s.swap(g_note);
  return s;
}

void GpuPlanetIdle(void)
{
  Set *const sets[3] = {&g_worlds[0], &g_worlds[1], &g_moon};
  const Uint64 nNow = SDL_GetTicks();
  for (Set *s : sets)
    if (s->nUsed != 0 && nNow - s->nUsed > KEEP_MS) {
      g_note += (g_note.empty() ? "planet: " : "; ") + s->name + "'s maps let go";
      Drop(*s);
    }
}

bool GpuPlanetDraw(SDL_GPUCommandBuffer *pCmd, SDL_GPUTexture *pTarget, int nW, int nH, const PlanetReal &real)
{
  const Set *s = Find(real.pszWorld);
  if (s == NULL || !s->bReady || !g_moon.bReady || !Ready() || !Fit(nW, nH))
    return false;
  if (!g_bAirOk || memcmp(&g_air, &real.air, sizeof g_air) != 0) {
    SDL_PushGPUFragmentUniformData(pCmd, 0, &real.air, sizeof real.air);
    Draw(pCmd, g_transTex, g_trans, NULL, 0);
    Draw(pCmd, g_multiTex, g_multi, &g_transTex, 1);
    g_air = real.air;
    g_bAirOk = true;
  }
  PlanetScene scene = real.scene;
  // the shader works in the planet texture's pixels
  scene.res[0] = static_cast<float>(nW);
  scene.res[1] = static_cast<float>(nH);
  scene.res[3] = nW / (2.0f * scene.camR[3]);
  scene.ground[3] = static_cast<float>(s->nSize);
  SDL_GPUTexture *const tex[10] = {g_transTex, g_multiTex, s->maps[PLANET_ALBEDO], s->maps[PLANET_NORMAL], s->maps[PLANET_SURF],
                                   s->maps[PLANET_WET], s->maps[PLANET_CLOUD],
                                   s->maps[PLANET_LIGHTS] != NULL ? s->maps[PLANET_LIGHTS] : g_dark,
                                   g_moon.maps[PLANET_ALBEDO], g_moon.maps[PLANET_NORMAL]};
  SDL_PushGPUFragmentUniformData(pCmd, 0, &real.air, sizeof real.air);
  SDL_PushGPUFragmentUniformData(pCmd, 1, &scene, sizeof scene);
  Draw(pCmd, g_hdr, g_world, tex, 10);

  int w[LEVELS + 1] = {nW}, h[LEVELS + 1] = {nH};
  PlanetBloomParams bloom;
  SDL_zero(bloom);
  for (int i = 0; i < LEVELS; ++i) {
    w[i + 1] = SDL_max(1, w[i] >> 1);
    h[i + 1] = SDL_max(1, h[i] >> 1);
    bloom.size[0] = 1.0f / w[i + 1];
    bloom.size[1] = 1.0f / h[i + 1];
    bloom.size[2] = 1.0f / w[i];
    bloom.size[3] = 1.0f / h[i];
    SDL_PushGPUFragmentUniformData(pCmd, 0, &bloom, sizeof bloom);
    Draw(pCmd, g_downs[i], g_down, i == 0 ? &g_hdr : &g_downs[i - 1], 1);
  }
  static const float kWeight[LEVELS] = {0.3465f, 0.138f, 0.1176f, 0.066f, 0.066f, 0.061f};
  for (int i = LEVELS - 2; i >= 0; --i) {
    SDL_GPUTexture *const two[2] = {g_downs[i], i == LEVELS - 2 ? g_downs[LEVELS - 1] : g_ups[i + 1]};
    bloom.size[0] = 1.0f / w[i + 1];
    bloom.size[1] = 1.0f / h[i + 1];
    bloom.size[2] = 1.0f / w[i + 2];
    bloom.size[3] = 1.0f / h[i + 2];
    bloom.weight[0] = kWeight[i];
    bloom.weight[1] = i == LEVELS - 2 ? kWeight[LEVELS - 1] : 1.0f;
    SDL_PushGPUFragmentUniformData(pCmd, 0, &bloom, sizeof bloom);
    Draw(pCmd, g_ups[i], g_up, two, 2);
  }
  PlanetPost post = real.post;
  post.size[0] = 1.0f / nW;
  post.size[1] = 1.0f / nH;
  SDL_GPUTexture *const last[2] = {g_hdr, g_ups[0]};
  SDL_PushGPUFragmentUniformData(pCmd, 0, &post, sizeof post);
  Draw(pCmd, pTarget, g_final, last, 2);
  return true;
}

void GpuPlanetRelease(void)
{
  for (Set &s : g_worlds)
    Drop(s);
  Drop(g_moon);
  SDL_GPUGraphicsPipeline **const pipes[] = {&g_trans, &g_multi, &g_world, &g_down, &g_up, &g_final};
  for (SDL_GPUGraphicsPipeline **p : pipes)
    if (*p != NULL)
      SDL_ReleaseGPUGraphicsPipeline(g_device, *p), *p = NULL;
  SDL_GPUTexture **const fixed[] = {&g_transTex, &g_multiTex, &g_dark, &g_hdr};
  for (SDL_GPUTexture **p : fixed)
    if (*p != NULL)
      SDL_ReleaseGPUTexture(g_device, *p), *p = NULL;
  for (SDL_GPUTexture *&t : g_downs)
    if (t != NULL)
      SDL_ReleaseGPUTexture(g_device, t), t = NULL;
  for (SDL_GPUTexture *&t : g_ups)
    if (t != NULL)
      SDL_ReleaseGPUTexture(g_device, t), t = NULL;
  if (g_cube != NULL)
    SDL_ReleaseGPUSampler(g_device, g_cube), g_cube = NULL;
  g_nHdrW = g_nHdrH = 0;
  g_bTried = g_bAirOk = false;
}
