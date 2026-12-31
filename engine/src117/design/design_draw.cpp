// design_draw.cpp -- what the design engine draws over the game's frame in the window (port_gpu.cpp,
// GpuFrameWindow), before the HUD: the units' paths (design_paths.cpp), the effects (design_fx.cpp)
// and their emitters (design_emit.cpp). Each makes DesignPrims in the target's pixels, from the
// map's through the camera; a storage buffer holds a frame's list, and shaders/fx.hlsl draws it,
// one draw for each run of it in one blend. The emitters' list is drawn into an HDR target of its
// own, bloomed, and laid over the window through the ACES fit (shaders/post.hlsl).
#include <math.h>
#include <string.h>
#include <vector>
#include "../port/render/port_mask.h"  // PortMaskHasPixel
#include "../port/render/port_gpu_internal.h"  // g_device, GpuShader, GpuTransfer
#include "../port/render/port_teamcolor.h"
#include "../port/render/port_view.h"  // PortViewCamera, PortViewScreenToMap, g_portRender, g_portView
#include "design_engine.h"
#include "design_hooks.h"
#include "PSComposite.dxil.h"
#include "PSComposite.spv.h"
#include "PSEmitDown.dxil.h"
#include "PSEmitDown.spv.h"
#include "PSFx.dxil.h"
#include "PSFx.spv.h"
#include "PSEmitUp.dxil.h"
#include "PSEmitUp.spv.h"
#include "VSFx.dxil.h"
#include "VSFx.spv.h"
#include "VSPost.dxil.h"
#include "VSPost.spv.h"

namespace {

const SDL_GPUTextureFormat kHdrFormat = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
const int kBloomLevels = 6;

SDL_GPUShader *g_pVertex;
SDL_GPUShader *g_pFragment;
SDL_GPUGraphicsPipeline *g_apPipeline[2];  // added, over
SDL_GPUGraphicsPipeline *g_apHdrPipeline[2];
int g_nPipelineFormat = -1;
bool g_bFailed;
// a list of primitives on the card, and the buffer it goes up through
struct PrimBuffer {
  SDL_GPUBuffer *pPrims;
  SDL_GPUTransferBuffer *pUp;
  Uint32 nCapacity;
};
PrimBuffer g_ldr, g_hdrBuf;
std::vector<DesignPrim> g_prims;
std::vector<DesignPrim> g_hdrPrims;
// the emitters' light, its bloom's levels, and the passes over them
SDL_GPUShader *g_pPostVertex;
SDL_GPUGraphicsPipeline *g_pDown, *g_pUpPipe, *g_pComposite;
int g_nCompositeFormat = -1;
bool g_bPostFailed;
SDL_GPUTexture *g_pHdr;
SDL_GPUTexture *g_apBloom[kBloomLevels];
int g_anBloomW[kBloomLevels], g_anBloomH[kBloomLevels];
int g_nHdrW, g_nHdrH;

struct PostParams {
  float afTexel[4];
  float afBox[4];
  float afMap[4];
  float afGame[4];
  float afTarget[4];
};
// the classic console's mask at the game's pixels, made again when the console or the view changes
SDL_GPUTexture *g_pMask;
const void *g_pMaskFrom;
int g_nMaskLeft, g_nMaskTop, g_nMaskW, g_nMaskH;

struct FxTarget {
  float afSize[2];
  float afUnused[2];
};

struct FxMask {
  float afBox[4];
  float afGame[2];
  float fOn;
  float fHdr;          // 1 into the emitters' HDR target
  float afPixel[4];    // the effects in the game's pixels: on, a cell, steps, colours
  float afPixelAt[4];  // the dither's offset in cells
};

SDL_GPUGraphicsPipeline *Pipeline(SDL_GPUTextureFormat format, bool bAdd) {
  SDL_GPUColorTargetDescription target;
  SDL_GPUGraphicsPipelineCreateInfo info;
  SDL_zero(target);
  SDL_zero(info);
  target.format = format;
  target.blend_state.enable_blend = true;
  target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
  target.blend_state.dst_color_blendfactor = bAdd ? SDL_GPU_BLENDFACTOR_ONE : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  target.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
  // light adds to the picture and leaves its alpha; a shape laid over covers it
  target.blend_state.src_alpha_blendfactor = bAdd ? SDL_GPU_BLENDFACTOR_ZERO : SDL_GPU_BLENDFACTOR_ONE;
  target.blend_state.dst_alpha_blendfactor = bAdd ? SDL_GPU_BLENDFACTOR_ONE : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
  info.vertex_shader = g_pVertex;
  info.fragment_shader = g_pFragment;
  info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
  info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
  info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
  info.target_info.color_target_descriptions = &target;
  info.target_info.num_color_targets = 1;
  return SDL_CreateGPUGraphicsPipeline(g_device, &info);
}

// The shaders once, and the two pipelines for the target's format.
bool Ready(SDL_GPUTextureFormat format) {
  if (g_bFailed || g_device == NULL)
    return false;
  if (g_pVertex == NULL) {
    g_pVertex = GpuShader(GPU_CODE(VSFx), "VSFx", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1, 1);
    g_pFragment = GpuShader(GPU_CODE(PSFx), "PSFx", SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 0, 1);
    if (g_pVertex == NULL || g_pFragment == NULL) {
      g_bFailed = true;
      return false;
    }
  }
  if (g_nPipelineFormat != static_cast<int>(format)) {
    for (SDL_GPUGraphicsPipeline *&p : g_apPipeline)
      if (p != NULL) {
        SDL_ReleaseGPUGraphicsPipeline(g_device, p);
        p = NULL;
      }
    g_apPipeline[0] = Pipeline(format, true);
    g_apPipeline[1] = Pipeline(format, false);
    if (g_apPipeline[0] == NULL || g_apPipeline[1] == NULL) {
      g_bFailed = true;
      return false;
    }
    g_nPipelineFormat = static_cast<int>(format);
  }
  return true;
}

// A pass over a whole target: none blended, added, or laid over as premultiplied colour is.
SDL_GPUGraphicsPipeline *PostPipeline(SDL_GPUShader *pFragment, SDL_GPUTextureFormat format, int nBlend) {
  SDL_GPUColorTargetDescription target;
  SDL_GPUGraphicsPipelineCreateInfo info;
  SDL_zero(target);
  SDL_zero(info);
  target.format = format;
  if (nBlend != 0) {
    target.blend_state.enable_blend = true;
    target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    target.blend_state.dst_color_blendfactor = nBlend == 1 ? SDL_GPU_BLENDFACTOR_ONE : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    target.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    target.blend_state.src_alpha_blendfactor = nBlend == 1 ? SDL_GPU_BLENDFACTOR_ZERO : SDL_GPU_BLENDFACTOR_ONE;
    target.blend_state.dst_alpha_blendfactor = nBlend == 1 ? SDL_GPU_BLENDFACTOR_ONE : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
  }
  info.vertex_shader = g_pPostVertex;
  info.fragment_shader = pFragment;
  info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
  info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
  info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
  info.target_info.color_target_descriptions = &target;
  info.target_info.num_color_targets = 1;
  return SDL_CreateGPUGraphicsPipeline(g_device, &info);
}

// The emitters' passes once, the composite again for a new target format, and the HDR target and
// the bloom's levels for the target's size.
bool HdrReady(SDL_GPUTextureFormat format, int nWidth, int nHeight) {
  if (g_bPostFailed)
    return false;
  if (g_pPostVertex == NULL) {
    g_pPostVertex = GpuShader(GPU_CODE(VSPost), "VSPost", SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, 0);
    SDL_GPUShader *pDown = GpuShader(GPU_CODE(PSEmitDown), "PSEmitDown", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 0, 1);
    SDL_GPUShader *pUp = GpuShader(GPU_CODE(PSEmitUp), "PSEmitUp", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 0, 1);
    if (g_pPostVertex == NULL || pDown == NULL || pUp == NULL) {
      g_bPostFailed = true;
      return false;
    }
    g_pDown = PostPipeline(pDown, kHdrFormat, 0);
    g_pUpPipe = PostPipeline(pUp, kHdrFormat, 1);
    g_apHdrPipeline[0] = Pipeline(kHdrFormat, true);
    g_apHdrPipeline[1] = Pipeline(kHdrFormat, false);
    if (g_pDown == NULL || g_pUpPipe == NULL || g_apHdrPipeline[0] == NULL || g_apHdrPipeline[1] == NULL) {
      g_bPostFailed = true;
      return false;
    }
  }
  if (g_nCompositeFormat != static_cast<int>(format)) {
    static SDL_GPUShader *s_pComposite;
    if (s_pComposite == NULL)
      s_pComposite = GpuShader(GPU_CODE(PSComposite), "PSComposite", SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 0, 1);
    if (g_pComposite != NULL)
      SDL_ReleaseGPUGraphicsPipeline(g_device, g_pComposite);
    g_pComposite = s_pComposite != NULL ? PostPipeline(s_pComposite, format, 2) : NULL;
    if (g_pComposite == NULL) {
      g_bPostFailed = true;
      return false;
    }
    g_nCompositeFormat = static_cast<int>(format);
  }
  if (g_pHdr == NULL || nWidth != g_nHdrW || nHeight != g_nHdrH) {
    if (g_pHdr != NULL)
      SDL_ReleaseGPUTexture(g_device, g_pHdr);
    for (SDL_GPUTexture *&p : g_apBloom)
      if (p != NULL) {
        SDL_ReleaseGPUTexture(g_device, p);
        p = NULL;
      }
    const SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    g_pHdr = GpuTexture(kHdrFormat, usage, nWidth, nHeight);
    int w = nWidth, h = nHeight;
    for (int i = 0; i < kBloomLevels; ++i) {
      w = w > 1 ? w / 2 : 1;
      h = h > 1 ? h / 2 : 1;
      g_anBloomW[i] = w;
      g_anBloomH[i] = h;
      g_apBloom[i] = GpuTexture(kHdrFormat, usage, w, h);
      if (g_apBloom[i] == NULL)
        g_pHdr = NULL;
    }
    g_nHdrW = nWidth;
    g_nHdrH = nHeight;
    if (g_pHdr == NULL)
      return false;
  }
  return true;
}

// A list into its storage buffer, before the passes.
bool Upload(SDL_GPUCommandBuffer *pCmd, const std::vector<DesignPrim> &prims, PrimBuffer *pBuf) {
  const Uint32 n = static_cast<Uint32>(prims.size());
  if (n > pBuf->nCapacity) {
    if (pBuf->pPrims != NULL)
      SDL_ReleaseGPUBuffer(g_device, pBuf->pPrims);
    if (pBuf->pUp != NULL)
      SDL_ReleaseGPUTransferBuffer(g_device, pBuf->pUp);
    pBuf->nCapacity = n < 4096 ? 4096 : n + n / 2;
    SDL_GPUBufferCreateInfo info;
    SDL_zero(info);
    info.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    info.size = pBuf->nCapacity * static_cast<Uint32>(sizeof(DesignPrim));
    pBuf->pPrims = SDL_CreateGPUBuffer(g_device, &info);
    pBuf->pUp = GpuTransfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, info.size);
    if (pBuf->pPrims == NULL || pBuf->pUp == NULL) {
      pBuf->nCapacity = 0;
      return false;
    }
  }
  void *pMapped = SDL_MapGPUTransferBuffer(g_device, pBuf->pUp, true);
  if (pMapped == NULL)
    return false;
  memcpy(pMapped, prims.data(), n * sizeof(DesignPrim));
  SDL_UnmapGPUTransferBuffer(g_device, pBuf->pUp);
  SDL_GPUTransferBufferLocation from;
  SDL_GPUBufferRegion to;
  SDL_zero(from);
  SDL_zero(to);
  from.transfer_buffer = pBuf->pUp;
  to.buffer = pBuf->pPrims;
  to.size = n * static_cast<Uint32>(sizeof(DesignPrim));
  SDL_GPUCopyPass *pCopy = SDL_BeginGPUCopyPass(pCmd);
  SDL_UploadToGPUBuffer(pCopy, &from, &to, true);
  SDL_EndGPUCopyPass(pCopy);
  return true;
}

// The console's mask as a texture of the game's size, on the copy pass before the drawing; false
// when no classic console is drawn.
bool MaskReady(SDL_GPUCommandBuffer *pCmd, int nGameW, int nGameH) {
  int nLeft = 0, nTop = 0;
  const struct _HSTRANS *pMask = DesignHudHidden() ? NULL : DesignConsoleMask(&nLeft, &nTop);
  if (pMask == NULL)
    return false;
  if (g_pMask != NULL && pMask == g_pMaskFrom && nLeft == g_nMaskLeft && nTop == g_nMaskTop &&
      nGameW == g_nMaskW && nGameH == g_nMaskH)
    return true;
  if (g_pMask != NULL)
    SDL_ReleaseGPUTexture(g_device, g_pMask);
  g_pMaskFrom = NULL;
  g_pMask = GpuTexture(SDL_GPU_TEXTUREFORMAT_R8_UNORM, SDL_GPU_TEXTUREUSAGE_SAMPLER, nGameW, nGameH);
  const Uint32 nBytes = static_cast<Uint32>(nGameW) * static_cast<Uint32>(nGameH);
  SDL_GPUTransferBuffer *pUp = GpuTransfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, nBytes);
  unsigned char *pBytes = pUp != NULL ? static_cast<unsigned char *>(SDL_MapGPUTransferBuffer(g_device, pUp, false)) : NULL;
  if (g_pMask == NULL || pBytes == NULL) {
    if (pUp != NULL)
      SDL_ReleaseGPUTransferBuffer(g_device, pUp);
    return false;
  }
  for (int y = 0; y < nGameH; ++y)
    for (int x = 0; x < nGameW; ++x)
      pBytes[y * nGameW + x] = PortMaskHasPixel(pMask, x - nLeft, y - nTop) ? 255 : 0;
  SDL_UnmapGPUTransferBuffer(g_device, pUp);
  SDL_GPUTextureTransferInfo from;
  SDL_GPUTextureRegion to;
  SDL_zero(from);
  SDL_zero(to);
  from.transfer_buffer = pUp;
  from.pixels_per_row = static_cast<Uint32>(nGameW);
  from.rows_per_layer = static_cast<Uint32>(nGameH);
  to.texture = g_pMask;
  to.w = static_cast<Uint32>(nGameW);
  to.h = static_cast<Uint32>(nGameH);
  to.d = 1;
  SDL_GPUCopyPass *pCopy = SDL_BeginGPUCopyPass(pCmd);
  SDL_UploadToGPUTexture(pCopy, &from, &to, false);
  SDL_EndGPUCopyPass(pCopy);
  SDL_ReleaseGPUTransferBuffer(g_device, pUp);  // released once the card has used it
  g_pMaskFrom = pMask;
  g_nMaskLeft = nLeft;
  g_nMaskTop = nTop;
  g_nMaskW = nGameW;
  g_nMaskH = nGameH;
  return true;
}

// The units' fields (DesignEmitField) as a texture, the rows used sent up on the copy pass before the
// drawing.
SDL_GPUTexture *g_pField;
bool FieldReady(SDL_GPUCommandBuffer *pCmd) {
  int nRows = 0;
  const unsigned char *pField = DesignEmitField(&nRows);
  if (nRows <= 0)
    return false;
  const int nW = 1024, nH = 1024;
  if (g_pField == NULL)
    g_pField = GpuTexture(SDL_GPU_TEXTUREFORMAT_R8_UNORM, SDL_GPU_TEXTUREUSAGE_SAMPLER, nW, nH);
  const Uint32 nBytes = static_cast<Uint32>(nW) * static_cast<Uint32>(nRows);
  SDL_GPUTransferBuffer *pUp = GpuTransfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, nBytes);
  void *pMapped = pUp != NULL ? SDL_MapGPUTransferBuffer(g_device, pUp, false) : NULL;
  if (g_pField == NULL || pMapped == NULL) {
    if (pUp != NULL)
      SDL_ReleaseGPUTransferBuffer(g_device, pUp);
    return false;
  }
  memcpy(pMapped, pField, nBytes);
  SDL_UnmapGPUTransferBuffer(g_device, pUp);
  SDL_GPUTextureTransferInfo from;
  SDL_GPUTextureRegion to;
  SDL_zero(from);
  SDL_zero(to);
  from.transfer_buffer = pUp;
  from.pixels_per_row = static_cast<Uint32>(nW);
  from.rows_per_layer = static_cast<Uint32>(nRows);
  to.texture = g_pField;
  to.w = static_cast<Uint32>(nW);
  to.h = static_cast<Uint32>(nRows);
  to.d = 1;
  SDL_GPUCopyPass *pCopy = SDL_BeginGPUCopyPass(pCmd);
  SDL_UploadToGPUTexture(pCopy, &from, &to, false);
  SDL_EndGPUCopyPass(pCopy);
  SDL_ReleaseGPUTransferBuffer(g_device, pUp);
  return true;
}

// A texture to bind when there is no mask, which the shader then does not read.
SDL_GPUTexture *NoMask(void) {
  static SDL_GPUTexture *s_pNone;
  if (s_pNone == NULL)
    s_pNone = GpuTexture(SDL_GPU_TEXTUREFORMAT_R8_UNORM, SDL_GPU_TEXTUREUSAGE_SAMPLER, 1, 1);
  return s_pNone;
}

}  // namespace

void DesignPrimClear(DesignPrim *p, int nKind, bool bAdd, const float *pafClip) {
  memset(p, 0, sizeof *p);
  p->head[0] = static_cast<float>(nKind);
  p->head[1] = bAdd ? 0.0f : 1.0f;
  for (int i = 0; i < 4; ++i)
    p->clip[i] = pafClip[i];
}

bool DesignCameraNow(const SDL_FRect &box, int nGameW, int nGameH, DesignCamera *pCam) {
  if (!DesignInGame() || nGameW <= 0 || nGameH <= 0)
    return false;
  if (g_portRender.bOn) {
    // zoomed: a game pixel is the middle of its square of the map
    PortViewCamera(&pCam->fCamX, &pCam->fCamY, &pCam->fZoom);
    pCam->fHalf = 0.5;
  } else {
    int nX = 0, nY = 0;
    PortViewScreenToMap(0, 0, &nX, &nY);
    pCam->fCamX = nX;
    pCam->fCamY = nY;
    pCam->fZoom = 1.0;
    pCam->fHalf = 0.0;
  }
  if (pCam->fZoom <= 0.0)
    pCam->fZoom = 1.0;
  pCam->fX = box.x;
  pCam->fY = box.y;
  pCam->fSx = box.w / nGameW;
  pCam->fSy = box.h / nGameH;
  pCam->fPerMap = static_cast<float>(pCam->fSx / pCam->fZoom);
  // the map's rows; the classic console over them is left out by its mask (fx.hlsl), and a HUD
  // design is drawn over these
  const int nRows = g_portView.nMapRows > 0 && g_portView.nMapRows < nGameH ? g_portView.nMapRows : nGameH;
  pCam->afMap[0] = box.x;
  pCam->afMap[1] = box.y;
  pCam->afMap[2] = box.x + box.w;
  pCam->afMap[3] = box.y + nRows * pCam->fSy;
  return true;
}

void DesignPlayerRgb(int nPlayer, float *pafRgb) {
  // classic's red, blue, teal, purple, orange, brown, white and yellow
  static const unsigned char kClassic[8][3] = {{244, 4, 4},   {12, 72, 204},  {44, 180, 148}, {136, 64, 156},
                                               {248, 140, 20}, {112, 48, 20},  {204, 224, 208}, {252, 252, 56}};
  unsigned char rgb[3] = {200, 200, 200};
  if (!PortTeamColorGet(nPlayer, rgb) && nPlayer >= 0 && nPlayer < 8)
    memcpy(rgb, kClassic[nPlayer], 3);
  for (int i = 0; i < 3; ++i)
    pafRgb[i] = rgb[i] / 255.0f;
}

namespace {

// One list's runs, a draw for each run in one blend, the first nSmooth never in the game's pixels.
void DrawList(SDL_GPUCommandBuffer *pCmd, SDL_GPURenderPass *pPass, const std::vector<DesignPrim> &prims,
              size_t nSmooth, SDL_GPUGraphicsPipeline *const *apPipeline, FxMask *pMask, bool bPixel) {
  size_t nFirst = 0;
  while (nFirst < prims.size()) {
    const bool bOver = prims[nFirst].head[1] > 0.5f;
    size_t nEnd = nFirst + 1;
    while (nEnd < prims.size() && nEnd != nSmooth && (prims[nEnd].head[1] > 0.5f) == bOver)
      ++nEnd;
    pMask->afPixel[0] = nFirst >= nSmooth && bPixel ? 1.0f : 0.0f;
    SDL_PushGPUFragmentUniformData(pCmd, 0, pMask, sizeof *pMask);
    SDL_BindGPUGraphicsPipeline(pPass, apPipeline[bOver ? 1 : 0]);
    SDL_DrawGPUPrimitives(pPass, static_cast<Uint32>(nEnd - nFirst) * 6u, 1, static_cast<Uint32>(nFirst) * 6u, 0);
    nFirst = nEnd;
  }
}

// A whole-target pass from one texture into another.
void PostPass(SDL_GPUCommandBuffer *pCmd, SDL_GPUTexture *pInto, bool bClear, SDL_GPUGraphicsPipeline *pPipeline,
              const SDL_GPUTextureSamplerBinding *pBindings, Uint32 nBindings, const PostParams &params) {
  SDL_GPUColorTargetInfo target;
  SDL_zero(target);
  target.texture = pInto;
  target.load_op = bClear ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
  target.store_op = SDL_GPU_STOREOP_STORE;
  SDL_GPURenderPass *pPass = SDL_BeginGPURenderPass(pCmd, &target, 1, NULL);
  SDL_BindGPUGraphicsPipeline(pPass, pPipeline);
  SDL_BindGPUFragmentSamplers(pPass, 0, pBindings, nBindings);
  SDL_PushGPUFragmentUniformData(pCmd, 0, &params, sizeof params);
  SDL_DrawGPUPrimitives(pPass, 3, 1, 0, 0);
  SDL_EndGPURenderPass(pPass);
}

// The emitters' light: drawn into the HDR target, halved down the bloom's levels and added back up,
// then laid over the window through the ACES fit.
void DrawHdr(SDL_GPUCommandBuffer *pCmd, SDL_GPUTexture *pTarget, int nWidth, int nHeight, const DesignCamera &cam,
             FxTarget tp, FxMask mask, SDL_GPUTexture *pMaskTex, SDL_GPUTexture *pFieldTex) {
  SDL_GPUColorTargetInfo target;
  SDL_zero(target);
  target.texture = g_pHdr;
  target.load_op = SDL_GPU_LOADOP_CLEAR;
  target.store_op = SDL_GPU_STOREOP_STORE;
  SDL_GPURenderPass *pPass = SDL_BeginGPURenderPass(pCmd, &target, 1, NULL);
  SDL_BindGPUVertexStorageBuffers(pPass, 0, &g_hdrBuf.pPrims, 1);
  SDL_PushGPUVertexUniformData(pCmd, 0, &tp, sizeof tp);
  const SDL_GPUTextureSamplerBinding hdrBindings[2] = {{pMaskTex, g_nearest}, {pFieldTex, g_linear}};
  SDL_BindGPUFragmentSamplers(pPass, 0, hdrBindings, 2);
  mask.fHdr = 1.0f;
  DrawList(pCmd, pPass, g_hdrPrims, g_hdrPrims.size(), g_apHdrPipeline, &mask, false);
  SDL_EndGPURenderPass(pPass);
  const DesignPost &post = *DesignEmitPost();
  PostParams params;
  SDL_zero(params);
  if (post.fBloom > 0.0f) {
    for (int i = 0; i < kBloomLevels; ++i) {
      SDL_GPUTexture *pFrom = i == 0 ? g_pHdr : g_apBloom[i - 1];
      const int nFromW = i == 0 ? nWidth : g_anBloomW[i - 1], nFromH = i == 0 ? nHeight : g_anBloomH[i - 1];
      params.afTexel[0] = 1.0f / nFromW;
      params.afTexel[1] = 1.0f / nFromH;
      const SDL_GPUTextureSamplerBinding from = {pFrom, g_linear};
      PostPass(pCmd, g_apBloom[i], true, g_pDown, &from, 1, params);
    }
    for (int i = kBloomLevels - 2; i >= 0; --i) {
      params.afTexel[0] = 1.0f / g_anBloomW[i + 1];
      params.afTexel[1] = 1.0f / g_anBloomH[i + 1];
      params.afTexel[2] = post.fRadius;
      const SDL_GPUTextureSamplerBinding from = {g_apBloom[i + 1], g_linear};
      PostPass(pCmd, g_apBloom[i], false, g_pUpPipe, &from, 1, params);
    }
  }
  // the levels added up are each a copy of the light, so the strength is shared among them
  params.afTexel[3] = post.fBloom > 0.0f ? post.fBloom / kBloomLevels : 0.0f;
  params.afBox[0] = mask.afBox[0];
  params.afBox[1] = mask.afBox[1];
  params.afBox[2] = mask.afBox[2];
  params.afBox[3] = mask.afBox[3];
  for (int k = 0; k < 4; ++k)
    params.afMap[k] = cam.afMap[k];
  params.afGame[0] = mask.afGame[0];
  params.afGame[1] = mask.afGame[1];
  params.afGame[2] = mask.fOn;
  params.afGame[3] = post.fExposure;
  params.afTarget[0] = static_cast<float>(nWidth);
  params.afTarget[1] = static_cast<float>(nHeight);
  const SDL_GPUTextureSamplerBinding bindings[3] = {{g_pHdr, g_nearest}, {g_apBloom[0], g_linear}, {pMaskTex, g_nearest}};
  PostPass(pCmd, pTarget, false, g_pComposite, bindings, 3, params);
}

}  // namespace

void DesignWorldDraw(SDL_GPUCommandBuffer *pCmd, SDL_GPUTexture *pTarget, int nWidth, int nHeight,
                     const SDL_FRect &box, int nGameW, int nGameH, int nFormat) {
  g_prims.clear();
  g_hdrPrims.clear();
  DesignCamera cam;
  if (!DesignCameraNow(box, nGameW, nGameH, &cam))
    return;
  DesignPathsBuild(cam, &g_prims);
  const size_t nPaths = g_prims.size();  // the effects after the paths, which stay smooth
  DesignFxBuild(cam, &g_prims);
  DesignEmitBuild(cam, &g_hdrPrims);
  const SDL_GPUTextureFormat format = static_cast<SDL_GPUTextureFormat>(nFormat);
  const bool bLdr = !g_prims.empty() && Ready(format) && Upload(pCmd, g_prims, &g_ldr);
  const bool bHdr = !g_hdrPrims.empty() && Ready(format) && HdrReady(format, nWidth, nHeight) &&
                    Upload(pCmd, g_hdrPrims, &g_hdrBuf);
  if (!bLdr && !bHdr)
    return;
  const bool bMask = MaskReady(pCmd, nGameW, nGameH);
  SDL_GPUTexture *pMaskTex = bMask ? g_pMask : NoMask();
  if (pMaskTex == NULL)
    return;
  FxTarget tp;
  tp.afSize[0] = static_cast<float>(nWidth);
  tp.afSize[1] = static_cast<float>(nHeight);
  tp.afUnused[0] = tp.afUnused[1] = 0.0f;
  FxMask mask;
  mask.afBox[0] = box.x;
  mask.afBox[1] = box.y;
  mask.afBox[2] = box.w / nGameW;
  mask.afBox[3] = box.h / nGameH;
  mask.afGame[0] = static_cast<float>(nGameW);
  mask.afGame[1] = static_cast<float>(nGameH);
  mask.fOn = bMask ? 1.0f : 0.0f;
  mask.fHdr = 0.0f;
  const DesignPixel &pixel = *DesignFxPixel();
  const float fCell = DesignPixelCell(pixel.fSize);
  mask.afPixel[0] = 0.0f;
  mask.afPixel[1] = fCell;
  mask.afPixel[2] = pixel.fSteps;
  mask.afPixel[3] = pixel.fColours;
  // the dither's cells counted from the map's corner, so it stays on the map as it scrolls
  for (int k = 0; k < 2; ++k) {
    const double fCells = floor((k == 0 ? cam.fCamX : cam.fCamY) / cam.fZoom / fCell);
    mask.afPixelAt[k] = static_cast<float>(fCells - 4.0 * floor(fCells / 4.0));
  }
  mask.afPixelAt[2] = mask.afPixelAt[3] = 0.0f;
  if (bLdr) {
    SDL_GPUColorTargetInfo target;
    SDL_zero(target);
    target.texture = pTarget;
    target.load_op = SDL_GPU_LOADOP_LOAD;
    target.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pPass = SDL_BeginGPURenderPass(pCmd, &target, 1, NULL);
    SDL_BindGPUVertexStorageBuffers(pPass, 0, &g_ldr.pPrims, 1);
    SDL_PushGPUVertexUniformData(pCmd, 0, &tp, sizeof tp);
    const SDL_GPUTextureSamplerBinding bindings[2] = {{pMaskTex, g_nearest}, {NoMask(), g_linear}};
    SDL_BindGPUFragmentSamplers(pPass, 0, bindings, 2);
    // in order, the paths' runs apart from the effects'
    DrawList(pCmd, pPass, g_prims, nPaths, g_apPipeline, &mask, pixel.fOn != 0.0f);
    SDL_EndGPURenderPass(pPass);
  }
  if (bHdr)
    DrawHdr(pCmd, pTarget, nWidth, nHeight, cam, tp, mask, pMaskTex, FieldReady(pCmd) ? g_pField : NoMask());
}
