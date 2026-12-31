// port_gpu_low.cpp -- a lower screen's picture (hud/port_low.h) on the GPU. SDL's device presents to
// one window alone, so the picture is drawn into a texture, read back once the card has done it, a
// frame or two later, and handed to the screen from there.
#include <SDL3/SDL.h>
#include "port_gpu.h"
#include "port_gpu_internal.h"
#include "port_present.h"
#include "../front/port_ui.h"
#include "../hud/port_lowdraw.h"

namespace {

SDL_GPUTexture *g_target;
SDL_GPUTransferBuffer *g_down;
SDL_GPUFence *g_fence;  // the picture on its way
int g_nW, g_nH;

bool Fit(int nW, int nH)
{
  if (g_target != NULL && g_down != NULL && nW == g_nW && nH == g_nH)
    return true;
  GpuLowRelease();
  g_target = GpuTexture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, nW, nH);
  g_down = GpuTransfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, static_cast<Uint32>(nW) * nH * 4);
  g_nW = nW;
  g_nH = nH;
  return g_target != NULL && g_down != NULL;
}

SDL_GPURenderPass *Pass(SDL_GPUCommandBuffer *pCmd, SDL_GPULoadOp op)
{
  SDL_GPUColorTargetInfo t;
  SDL_zero(t);
  t.texture = g_target;
  t.clear_color.a = 1.0f;
  t.load_op = op;
  t.store_op = SDL_GPU_STOREOP_STORE;
  return SDL_BeginGPURenderPass(pCmd, &t, 1, NULL);
}

}  // namespace

void GpuLowFrame(void)
{
  if (g_fence != NULL) {
    if (!SDL_QueryGPUFence(g_device, g_fence)) {
      PortPresentRedraw();  // a paused game draws no more by itself
      return;
    }
    SDL_ReleaseGPUFence(g_device, g_fence);
    g_fence = NULL;
    const void *p = SDL_MapGPUTransferBuffer(g_device, g_down, false);
    if (p != NULL) {
      PortLowDrawn(p, g_nW, g_nH);
      SDL_UnmapGPUTransferBuffer(g_device, g_down);
    }
  }
  const int nUiW = UiWidth(), nUiH = UiHeight();
  PortLowPicture pic = {};
  if (!PortLowDraw(&pic) || !Fit(pic.nWidth, pic.nHeight))
    return;
  SDL_GPUCommandBuffer *pCmd = SDL_AcquireGPUCommandBuffer(g_device);
  if (pCmd == NULL)
    return;
  const Uint32 nW = static_cast<Uint32>(pic.nWidth), nH = static_cast<Uint32>(pic.nHeight);
  SDL_EndGPURenderPass(Pass(pCmd, SDL_GPU_LOADOP_CLEAR));
  if (pic.pPlayer != NULL)
    GpuHudLow(pCmd, g_target, nW, nH, pic);
  if (GpuUiStage(pCmd, pic.pPrims, pic.nPrims, false)) {
    SDL_GPURenderPass *pPass = Pass(pCmd, SDL_GPU_LOADOP_LOAD);
    GpuUiDrawPart(pCmd, pPass, nW, nH, 0, pic.nPrims, false);
    SDL_EndGPURenderPass(pPass);
  }
  SDL_GPUTextureRegion from;
  SDL_GPUTextureTransferInfo to;
  SDL_zero(from);
  SDL_zero(to);
  from.texture = g_target;
  from.w = nW;
  from.h = nH;
  from.d = 1;
  to.transfer_buffer = g_down;
  to.pixels_per_row = nW;
  to.rows_per_layer = nH;
  SDL_GPUCopyPass *pCopy = SDL_BeginGPUCopyPass(pCmd);
  SDL_DownloadFromGPUTexture(pCopy, &from, &to);
  SDL_EndGPUCopyPass(pCopy);
  g_fence = SDL_SubmitGPUCommandBufferAndAcquireFence(pCmd);
  PortPresentRedraw();
  // the UI kit's stage is the window's again
  if (pic.pPlayer != NULL && nUiW > 0 && nUiH > 0)
    UiBegin(nUiW, nUiH);
}

void PortGpuLowStep(void)
{
  if (g_device != NULL)
    GpuLowFrame();
}

void GpuLowRelease(void)
{
  if (g_fence != NULL) {
    SDL_WaitForGPUFences(g_device, true, &g_fence, 1);
    SDL_ReleaseGPUFence(g_device, g_fence);
  }
  if (g_target != NULL)
    SDL_ReleaseGPUTexture(g_device, g_target);
  if (g_down != NULL)
    SDL_ReleaseGPUTransferBuffer(g_device, g_down);
  g_fence = NULL;
  g_target = NULL;
  g_down = NULL;
  g_nW = g_nH = 0;
}
