// port_planetmaps.cpp -- the realistic planets' maps: read, halved into their levels, and
// block-compressed, a face a job over a few threads (port_planetmaps.h). Compressed here rather than
// in the files: BC7 on disk is some fifteen times the WebP's size. Presentation only.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <chrono>
#include <mutex>
#include <thread>
#include "port_planetmaps.h"
#include "../data/port_imagefile.h"
#include "../platform/port_paths.h"
#include "../platform/port_posix.h"  // PortNativePath

namespace {

const char *const kFaces[6] = {"px", "nx", "py", "ny", "pz", "nz"};

// sRGB to light and back, for halving a colour map as light adds.
struct Srgb {
  float to[256];
  unsigned char from[4096];
  Srgb()
  {
    for (int i = 0; i < 256; ++i) {
      const float c = i / 255.0f;
      to[i] = c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
    }
    for (int i = 0; i < 4096; ++i) {
      const float c = i / 4095.0f;
      from[i] = static_cast<unsigned char>((c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f) * 255.0f + 0.5f);
    }
  }
};

void Halve(const std::vector<unsigned char> &in, int nSide, bool bSrgb, std::vector<unsigned char> *pOut)
{
  static const Srgb s_srgb;
  const int n = nSide / 2;
  const size_t nRow = static_cast<size_t>(nSide) * 4;
  pOut->resize(static_cast<size_t>(n) * n * 4);
  unsigned char *o = pOut->data();
  for (int y = 0; y < n; ++y) {
    const unsigned char *a = in.data() + nRow * (y * 2), *b = a + nRow;
    for (int x = 0; x < n; ++x, a += 8, b += 8, o += 4) {
      for (int c = 0; c < 3; ++c)
        o[c] = bSrgb ? s_srgb.from[static_cast<int>((s_srgb.to[a[c]] + s_srgb.to[a[c + 4]] + s_srgb.to[b[c]] + s_srgb.to[b[c + 4]]) *
                                                        (4095.0f / 4.0f) + 0.5f)]
                     : static_cast<unsigned char>((a[c] + a[c + 4] + b[c] + b[c + 4] + 2) >> 2);
      o[3] = 255;
    }
  }
}

// BC4: one channel, sixteen values between the block's least and greatest in eight steps.
void Bc4(const unsigned char *px, unsigned char *out)
{
  int lo = 255, hi = 0;
  for (int i = 0; i < 16; ++i) {
    lo = std::min<int>(lo, px[i]);
    hi = std::max<int>(hi, px[i]);
  }
  out[0] = static_cast<unsigned char>(hi);
  out[1] = static_cast<unsigned char>(lo);
  unsigned long long bits = 0;
  if (hi > lo) {
    const int d = hi - lo;
    for (int i = 0; i < 16; ++i) {
      const int level = ((px[i] - lo) * 14 + d) / (d * 2);  // 0 the least to 7 the greatest
      const unsigned long long index = level == 7 ? 0 : level == 0 ? 1 : 8 - level;
      bits |= index << (i * 3);
    }
  }
  for (int i = 0; i < 6; ++i)
    out[2 + i] = static_cast<unsigned char>(bits >> (i * 8));
}

// Bits laid from the least significant up, as BC7 has them.
struct Bits {
  unsigned long long w[2] = {0, 0};
  int at = 0;
  void Put(unsigned v, int n)
  {
    const int i = at >> 6, s = at & 63;
    w[i] |= static_cast<unsigned long long>(v) << s;
    if (s + n > 64)
      w[i + 1] |= static_cast<unsigned long long>(v) >> (64 - s);
    at += n;
  }
};

// BC7's mode 6 alone: one line through the block's colours, sixteen steps along it, ends of seven
// bits and a shared low one. Opaque.
void Bc7(const float px[16][3], unsigned char *out)
{
  static const int kWeight[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
  float mean[3] = {0, 0, 0}, lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
  for (int i = 0; i < 16; ++i)
    for (int c = 0; c < 3; ++c) {
      mean[c] += px[i][c] * (1.0f / 16.0f);
      lo[c] = std::min(lo[c], px[i][c]);
      hi[c] = std::max(hi[c], px[i][c]);
    }
  // the colours' main axis
  float cov[6] = {0, 0, 0, 0, 0, 0};
  for (int i = 0; i < 16; ++i) {
    const float r = px[i][0] - mean[0], g = px[i][1] - mean[1], b = px[i][2] - mean[2];
    cov[0] += r * r, cov[1] += r * g, cov[2] += r * b, cov[3] += g * g, cov[4] += g * b, cov[5] += b * b;
  }
  float axis[3] = {hi[0] - lo[0], cov[1] < 0 ? lo[1] - hi[1] : hi[1] - lo[1], cov[2] < 0 ? lo[2] - hi[2] : hi[2] - lo[2]};
  for (int k = 0; k < 4; ++k) {
    const float x = cov[0] * axis[0] + cov[1] * axis[1] + cov[2] * axis[2];
    const float y = cov[1] * axis[0] + cov[3] * axis[1] + cov[4] * axis[2];
    const float z = cov[2] * axis[0] + cov[4] * axis[1] + cov[5] * axis[2];
    const float m = std::max(fabsf(x), std::max(fabsf(y), fabsf(z)));
    if (m < 1e-6f)
      break;
    axis[0] = x / m, axis[1] = y / m, axis[2] = z / m;
  }
  const float len = axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2];
  float end[2][3];
  float t0 = 0.0f, t1 = 0.0f;
  if (len > 1e-6f) {
    t0 = 1e9f, t1 = -1e9f;
    for (int i = 0; i < 16; ++i) {
      const float t = ((px[i][0] - mean[0]) * axis[0] + (px[i][1] - mean[1]) * axis[1] + (px[i][2] - mean[2]) * axis[2]) / len;
      t0 = std::min(t0, t);
      t1 = std::max(t1, t);
    }
  }
  for (int c = 0; c < 3; ++c) {
    end[0][c] = mean[c] + axis[c] * t0;
    end[1][c] = mean[c] + axis[c] * t1;
  }
  int q[2][3], p[2], index[16];
  for (int pass = 0;; ++pass) {
    // each end to seven bits and the low bit that suits its three channels best
    int e[2][3];
    for (int k = 0; k < 2; ++k) {
      float best = 1e9f;
      for (int bit = 0; bit < 2; ++bit) {
        float err = 0.0f;
        int v[3];
        for (int c = 0; c < 3; ++c) {
          v[c] = std::max(0, std::min(127, static_cast<int>((end[k][c] - bit) * 0.5f + 0.5f)));
          const float d = v[c] * 2 + bit - end[k][c];
          err += d * d;
        }
        if (err < best) {
          best = err;
          p[k] = bit;
          q[k][0] = v[0], q[k][1] = v[1], q[k][2] = v[2];
        }
      }
      for (int c = 0; c < 3; ++c)
        e[k][c] = q[k][c] * 2 + p[k];
    }
    const float dir[3] = {static_cast<float>(e[1][0] - e[0][0]), static_cast<float>(e[1][1] - e[0][1]), static_cast<float>(e[1][2] - e[0][2])};
    const float dd = dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2];
    for (int i = 0; i < 16; ++i) {
      const float t = dd > 0.0f ? ((px[i][0] - e[0][0]) * dir[0] + (px[i][1] - e[0][1]) * dir[1] + (px[i][2] - e[0][2]) * dir[2]) / dd : 0.0f;
      index[i] = std::max(0, std::min(15, static_cast<int>(t * 15.0f + 0.5f)));
    }
    if (pass == 1 || dd <= 0.0f)
      break;
    // the ends that fit those steps best, by least squares
    float aa = 0, ab = 0, bb = 0, ax[3] = {0, 0, 0}, bx[3] = {0, 0, 0};
    for (int i = 0; i < 16; ++i) {
      const float b = kWeight[index[i]] / 64.0f, a = 1.0f - b;
      aa += a * a, ab += a * b, bb += b * b;
      for (int c = 0; c < 3; ++c)
        ax[c] += a * px[i][c], bx[c] += b * px[i][c];
    }
    const float det = aa * bb - ab * ab;
    if (fabsf(det) < 1e-4f)
      break;
    for (int c = 0; c < 3; ++c) {
      end[0][c] = std::max(0.0f, std::min(255.0f, (ax[c] * bb - bx[c] * ab) / det));
      end[1][c] = std::max(0.0f, std::min(255.0f, (bx[c] * aa - ax[c] * ab) / det));
    }
  }
  // the first step's top bit is not stored, so it must be 0
  if (index[0] >= 8) {
    for (int c = 0; c < 3; ++c)
      std::swap(q[0][c], q[1][c]);
    std::swap(p[0], p[1]);
    for (int i = 0; i < 16; ++i)
      index[i] = 15 - index[i];
  }
  Bits b;
  b.Put(1u << 6, 7);
  for (int c = 0; c < 3; ++c) {
    b.Put(q[0][c], 7);
    b.Put(q[1][c], 7);
  }
  b.Put(127, 7);
  b.Put(127, 7);
  b.Put(p[0], 1);
  b.Put(p[1], 1);
  b.Put(index[0], 3);
  for (int i = 1; i < 16; ++i)
    b.Put(index[i], 4);
  for (int i = 0; i < 16; ++i)
    out[i] = static_cast<unsigned char>(b.w[i >> 3] >> ((i & 7) * 8));
}

void Compress(PlanetMap map, const std::vector<unsigned char> &rgba, int nSide, unsigned char *out)
{
  // the channels of a picture a BC4 or BC5 map takes: surf's blue is a map of its own
  const int nFirst = map == PLANET_WET ? 2 : 0;
  for (int by = 0; by < nSide; by += 4)
    for (int bx = 0; bx < nSide; bx += 4) {
      const unsigned char *at = rgba.data() + (static_cast<size_t>(by) * nSide + bx) * 4;
      if (map == PLANET_ALBEDO || map == PLANET_NORMAL) {
        float px[16][3];
        for (int i = 0; i < 16; ++i) {
          const unsigned char *s = at + ((i >> 2) * nSide + (i & 3)) * 4;
          px[i][0] = s[0], px[i][1] = s[1], px[i][2] = s[2];
        }
        Bc7(px, out);
        out += 16;
        continue;
      }
      for (int c = 0; c < (map == PLANET_SURF || map == PLANET_CLOUD ? 2 : 1); ++c, out += 8) {
        unsigned char px[16];
        for (int i = 0; i < 16; ++i)
          px[i] = at[((i >> 2) * nSide + (i & 3)) * 4 + nFirst + c];
        Bc4(px, out);
      }
    }
}

bool ReadAll(const std::string &path, std::vector<unsigned char> *pOut)
{
  FILE *f = fopen(path.c_str(), "rb");
  if (f == NULL)
    return false;
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  pOut->resize(n > 0 ? static_cast<size_t>(n) : 0);
  const bool bOk = n > 0 && fread(pOut->data(), 1, pOut->size(), f) == pOut->size();
  fclose(f);
  return bOk;
}

struct Job {
  const char *pszFile;
  int nFace;
  PlanetMap map, second;  // second: PLANET_MAPS for none
};

struct Work {
  std::shared_ptr<PlanetLoad> load;
  std::string folder;
  bool bSmall;
  std::vector<Job> jobs;
  std::atomic<size_t> nNext{0};
  std::atomic<size_t> nDone{0};
  std::mutex lock;  // the load's error and its maps' sizes
  std::chrono::steady_clock::time_point start;
};

bool Run(Work &w, const Job &j, std::string *pError)
{
  const std::string name = std::string(j.pszFile) + "_" + kFaces[j.nFace] + ".webp";
  std::vector<unsigned char> bytes, rgba, half;
  int nW = 0, nH = 0;
  if (!ReadAll(w.folder + name, &bytes)) {
    *pError = name + " is missing";
    return false;
  }
  if (!PortImageDecode(bytes.data(), bytes.size(), name, &rgba, &nW, &nH, pError)) {
    *pError = name + " " + *pError;
    return false;
  }
  if (nW != nH || nW < 64 || (nW & (nW - 1)) != 0) {
    *pError = name + " is not a square with a power of two for its side";
    return false;
  }
  int nSide = nW;
  const bool bSrgb = j.map == PLANET_ALBEDO;
  if (w.bSmall) {
    Halve(rgba, nSide, bSrgb, &half);
    rgba.swap(half);
    nSide /= 2;
  }
  int nLevels = 1;
  for (int n = nSide; n > 4; n /= 2)
    ++nLevels;
  const PlanetMap maps[2] = {j.map, j.second};
  size_t at[2] = {0, 0};
  for (int k = 0; k < 2 && maps[k] != PLANET_MAPS; ++k) {
    PlanetMapData &m = w.load->maps[maps[k]];
    {
      std::lock_guard<std::mutex> hold(w.lock);
      if (m.nSize != 0 && m.nSize != nSide) {
        *pError = name + " is not the size of the map's other faces";
        return false;
      }
      m.nSize = nSide;
      m.nLevels = nLevels;
    }
    size_t n = 0;
    for (int s = nSide; s >= 4; s /= 2)
      n += PlanetLevelBytes(maps[k], s);
    m.faces[j.nFace].resize(n);
  }
  for (int s = nSide; s >= 4; s /= 2) {
    if (w.load->bDrop)
      return true;
    for (int k = 0; k < 2 && maps[k] != PLANET_MAPS; ++k) {
      Compress(maps[k], rgba, s, w.load->maps[maps[k]].faces[j.nFace].data() + at[k]);
      at[k] += PlanetLevelBytes(maps[k], s);
    }
    if (s > 4) {
      Halve(rgba, s, bSrgb, &half);
      rgba.swap(half);
    }
  }
  return true;
}

void Worker(std::shared_ptr<Work> w)
{
  for (;;) {
    const size_t i = w->nNext++;
    if (i >= w->jobs.size())
      return;
    std::string error;
    bool bOk = false;
    try {
      bOk = w->load->bDrop || Run(*w, w->jobs[i], &error);
    } catch (const std::exception &) {
      error = "there is not enough memory";
    }
    if (!bOk) {
      std::lock_guard<std::mutex> hold(w->lock);
      if (w->load->error.empty())
        w->load->error = error;
    }
    if (++w->nDone == w->jobs.size()) {
      w->load->dSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - w->start).count();
      w->load->state = w->load->error.empty() ? PlanetLoad::READY : PlanetLoad::FAILED;
    }
  }
}

}  // namespace

unsigned PlanetLevelBytes(PlanetMap map, int nSide)
{
  const unsigned nBlocks = static_cast<unsigned>(nSide / 4) * static_cast<unsigned>(nSide / 4);
  return nBlocks * (map == PLANET_WET || map == PLANET_LIGHTS ? 8u : 16u);
}

std::shared_ptr<PlanetLoad> PlanetLoadStart(const char *pszFolder, bool bLights, bool bSmall)
{
  std::shared_ptr<Work> w = std::make_shared<Work>();
  w->load = std::make_shared<PlanetLoad>();
  w->folder = PortNativePath(PortPackagedFile((std::string("planets\\") + pszFolder + "\\").c_str()));
  w->bSmall = bSmall;
  w->start = std::chrono::steady_clock::now();
  const bool bMoon = strcmp(pszFolder, "moon") == 0;
  for (int f = 0; f < 6; ++f) {
    w->jobs.push_back({"albedo", f, PLANET_ALBEDO, PLANET_MAPS});
    w->jobs.push_back({"normal", f, PLANET_NORMAL, PLANET_MAPS});
    if (bMoon)
      continue;
    w->jobs.push_back({"surf", f, PLANET_SURF, PLANET_WET});
    w->jobs.push_back({"cloud", f, PLANET_CLOUD, PLANET_MAPS});
    if (bLights)
      w->jobs.push_back({"lights", f, PLANET_LIGHTS, PLANET_MAPS});
  }
  // a thread's picture and its levels take some 40 MB, so not every core of a large machine
  const int nCores = static_cast<int>(std::thread::hardware_concurrency());
  const int nThreads = std::max(1, std::min(bMoon ? 2 : 12, nCores - 2));
  int nStarted = 0;
  for (int i = 0; i < nThreads; ++i) {
    try {
      std::thread(Worker, w).detach();
      ++nStarted;
    } catch (const std::exception &) {
      break;
    }
  }
  if (nStarted == 0) {
    w->load->error = "no thread could be started";
    w->load->state = PlanetLoad::FAILED;
  }
  return w->load;
}
