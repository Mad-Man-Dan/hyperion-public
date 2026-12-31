// port_lowscreen.cpp -- a device's second screen (port_lowscreen.h). On Android the window there is
// LowerScreen.java's; its surface takes pixels from the processor, since SDL's GPU device presents to
// SDL's one window alone.
#include <stdio.h>
#include <atomic>
#include <deque>
#include <mutex>
#include <SDL3/SDL.h>
#include "port_lowscreen.h"

namespace {

std::mutex g_lock;  // the touches, and the surface against its going away under a picture
std::deque<PortLowTouch> g_touches;
std::atomic<unsigned int> g_nOpened;

}  // namespace

void PortLowScreenTouchPut(int nKind, float x, float y)
{
  std::lock_guard<std::mutex> hold(g_lock);
  // a move not taken yet gives way to the next
  if (nKind == PORT_LOW_MOVE && !g_touches.empty() && g_touches.back().nKind == PORT_LOW_MOVE)
    g_touches.pop_back();
  if (g_touches.size() < 256)
    g_touches.push_back(PortLowTouch{nKind, x, y});
}

bool PortLowScreenTouch(PortLowTouch *pTouch)
{
  std::lock_guard<std::mutex> hold(g_lock);
  if (g_touches.empty())
    return false;
  *pTouch = g_touches.front();
  g_touches.pop_front();
  return true;
}

#ifdef SDL_PLATFORM_ANDROID

#include <jni.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>

static ANativeWindow *g_pSurface;
static unsigned int g_nSurfaces;

extern "C" JNIEXPORT void JNICALL Java_dev_hyperionhq_hyperion_LowerScreen_nativeSurface(JNIEnv *pEnv, jclass,
                                                                                      jobject surface, jint, jint)
{
  std::lock_guard<std::mutex> hold(g_lock);
  if (g_pSurface != NULL)
    ANativeWindow_release(g_pSurface);
  g_pSurface = surface != NULL ? ANativeWindow_fromSurface(pEnv, surface) : NULL;
  g_nOpened = g_pSurface != NULL ? ++g_nSurfaces : 0;
}

extern "C" JNIEXPORT void JNICALL Java_dev_hyperionhq_hyperion_LowerScreen_nativeTouch(JNIEnv *, jclass, jint nAction,
                                                                                    jfloat x, jfloat y)
{
  // MotionEvent's ACTION_DOWN, UP, MOVE and CANCEL
  static const int kKinds[] = {PORT_LOW_DOWN, PORT_LOW_UP, PORT_LOW_MOVE, PORT_LOW_CANCEL};
  if (nAction >= 0 && nAction < 4)
    PortLowScreenTouchPut(kKinds[nAction], x, y);
}

// HyperionActivity's lowerSize and lowerWanted.
bool PortLowScreenHas(int *pnWidth, int *pnHeight)
{
  static int s_nW = -1, s_nH;
  if (s_nW < 0) {
    s_nW = s_nH = 0;
    JNIEnv *pEnv = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
    jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (pEnv != NULL && activity != NULL) {
      jclass c = pEnv->GetObjectClass(activity);
      const jmethodID m = pEnv->GetStaticMethodID(c, "lowerSize", "()[I");
      jintArray a = m != NULL ? static_cast<jintArray>(pEnv->CallStaticObjectMethod(c, m)) : NULL;
      if (pEnv->ExceptionCheck())
        pEnv->ExceptionClear();
      else if (a != NULL) {
        jint an[2] = {0, 0};
        pEnv->GetIntArrayRegion(a, 0, 2, an);
        s_nW = an[0];
        s_nH = an[1];
      }
      pEnv->DeleteLocalRef(c);
      pEnv->DeleteLocalRef(activity);
    }
  }
  if (pnWidth != NULL)
    *pnWidth = s_nW;
  if (pnHeight != NULL)
    *pnHeight = s_nH;
  return s_nW > 0 && s_nH > 0;
}

void PortLowScreenOpen(bool bOpen)
{
  static int s_nOpen = -1;
  if (s_nOpen == (bOpen ? 1 : 0))
    return;
  JNIEnv *pEnv = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
  jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
  if (pEnv == NULL || activity == NULL)
    return;
  s_nOpen = bOpen ? 1 : 0;
  jclass c = pEnv->GetObjectClass(activity);
  const jmethodID m = pEnv->GetStaticMethodID(c, "lowerWanted", "(Z)V");
  if (m != NULL)
    pEnv->CallStaticVoidMethod(c, m, bOpen ? JNI_TRUE : JNI_FALSE);
  if (pEnv->ExceptionCheck())
    pEnv->ExceptionClear();
  pEnv->DeleteLocalRef(c);
  pEnv->DeleteLocalRef(activity);
}

bool PortLowScreenPost(const void *pRgba, int nWidth, int nHeight)
{
  std::lock_guard<std::mutex> hold(g_lock);
  ANativeWindow_Buffer buffer;
  if (g_pSurface == NULL ||
      ANativeWindow_setBuffersGeometry(g_pSurface, nWidth, nHeight, AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM) != 0 ||
      ANativeWindow_lock(g_pSurface, &buffer, NULL) != 0)
    return false;
  const Uint8 *pFrom = static_cast<const Uint8 *>(pRgba);
  Uint8 *pTo = static_cast<Uint8 *>(buffer.bits);
  for (int y = 0; y < SDL_min(nHeight, buffer.height); ++y)
    SDL_memcpy(pTo + static_cast<size_t>(y) * buffer.stride * 4, pFrom + static_cast<size_t>(y) * nWidth * 4,
               static_cast<size_t>(SDL_min(nWidth, buffer.width)) * 4);
  return ANativeWindow_unlockAndPost(g_pSurface) == 0;
}

#else

bool PortLowScreenHas(int *pnWidth, int *pnHeight)
{
  static int s_nW = -1, s_nH;
  if (s_nW < 0) {
    s_nW = s_nH = 0;
    const char *psz = SDL_getenv("HYPERION_LOW_SCREEN");
    if (psz == NULL || SDL_sscanf(psz, "%dx%d", &s_nW, &s_nH) != 2 || s_nW < 64 || s_nH < 64 || s_nW > 8192 || s_nH > 8192)
      s_nW = s_nH = 0;
  }
  if (pnWidth != NULL)
    *pnWidth = s_nW;
  if (pnHeight != NULL)
    *pnHeight = s_nH;
  return s_nW > 0;
}

void PortLowScreenOpen(bool bOpen) { g_nOpened = bOpen ? 1 : 0; }

bool PortLowScreenPost(const void *, int, int) { return g_nOpened != 0; }

#endif

unsigned int PortLowScreenOpened(void) { return g_nOpened; }
