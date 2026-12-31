// design_emit.cpp -- emitters for the design engine's effects, built the way Unreal's Niagara builds
// them. An effect declares systems of emitters (its meta.systems), and its script places a system
// each frame with f.emit(name, key, at, o). A system placed spawns its emitters' particles: at a
// rate, in bursts as it starts, or one every so many units it moves. Each particle is kept and
// stepped every frame the window draws (gravity, drag, a push, curl noise), with its size, colour
// and alpha read from curves over its life, and drawn as a sprite or as part of a ribbon through
// its emitter's particles. A system not placed in a frame stops spawning, and goes once its
// particles have. Sizes, speeds and forces are in the source's units (a centimetre); o.units says
// how many map pixels one is.
//
// The particles are drawn in HDR into a target of their own (design_draw.cpp), bloomed there and
// shown through the ACES fit. Two more cameras show them as the game's never does: from the side
// of the attack, and from the eyes of its target (fx.view).
#include <math.h>
#include <stdio.h>
#include <string.h>
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "lua.h"
#include "lualib.h"
#include "CImage.h"
#include "CSprite.h"
#include "CUnit.h"
#include "grp.h"  // GroupHasFrame
#include "../port/render/port_hwcursor.h"  // PortGrpFrameDecode
#include "../port/tools/port_benchinfo.h"  // PortBenchUnitRead
#include "../port/tools/port_control.h"
#include "design_engine.h"
#include "design_hooks.h"


namespace {

// ---- numbers -------------------------------------------------------------------------------------

struct V3 {
  double x, y, z;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double Len(V3 a) { return sqrt(Dot(a, a)); }
V3 Norm(V3 a) {
  const double l = Len(a);
  return l < 1e-12 ? V3{0, 0, 0} : a * (1 / l);
}
V3 Mix(V3 a, V3 b, double x) { return a + (b - a) * x; }

unsigned Pcg(unsigned v) {
  const unsigned s = v * 747796405u + 2891336453u;
  const unsigned w = ((s >> ((s >> 28) + 4u)) ^ s) * 277803737u;
  return (w >> 22) ^ w;
}

// 0 to 1, the same every time for a particle's seed and a slot of it
double Rand(unsigned seed, unsigned k) {
  return Pcg(seed ^ Pcg(k * 2654435761u + 0x9e3779b9u)) / 4294967296.0;
}

double Hash3(int x, int y, int z) {
  return Pcg(static_cast<unsigned>(x) * 73856093u ^ Pcg(static_cast<unsigned>(y) * 19349663u ^ Pcg(static_cast<unsigned>(z)))) /
         4294967296.0;
}

double Noise(double x, double y, double z) {
  const double xi = floor(x), yi = floor(y), zi = floor(z);
  const double xf = x - xi, yf = y - yi, zf = z - zi;
  const double u = xf * xf * (3 - 2 * xf), v = yf * yf * (3 - 2 * yf), w = zf * zf * (3 - 2 * zf);
  const int X = static_cast<int>(xi), Y = static_cast<int>(yi), Z = static_cast<int>(zi);
  auto lerp = [](double a, double b, double t) { return a + (b - a) * t; };
  const double a = lerp(lerp(Hash3(X, Y, Z), Hash3(X + 1, Y, Z), u), lerp(Hash3(X, Y + 1, Z), Hash3(X + 1, Y + 1, Z), u), v);
  const double b = lerp(lerp(Hash3(X, Y, Z + 1), Hash3(X + 1, Y, Z + 1), u),
                        lerp(Hash3(X, Y + 1, Z + 1), Hash3(X + 1, Y + 1, Z + 1), u), v);
  return lerp(a, b, w);
}

// The curl of three noise fields at a point: a flow with no sources, as curl noise forces use.
V3 Curl(V3 p) {
  const double e = 0.05;
  auto f = [](int k, V3 q) { return Noise(q.x + k * 31.7, q.y - k * 17.3, q.z + k * 11.1); };
  const V3 dx = {e, 0, 0}, dy = {0, e, 0}, dz = {0, 0, e};
  const double d3dy = f(2, p + dy) - f(2, p - dy), d2dz = f(1, p + dz) - f(1, p - dz);
  const double d1dz = f(0, p + dz) - f(0, p - dz), d3dx = f(2, p + dx) - f(2, p - dx);
  const double d2dx = f(1, p + dx) - f(1, p - dx), d1dy = f(0, p + dy) - f(0, p - dy);
  return V3{d3dy - d2dz, d1dz - d3dx, d2dx - d1dy} * (1 / (2 * e));
}

// A value over a life from keys x0, v0, x1, v1, ..., x rising, straight between them; none is 1.
struct Curve {
  std::vector<float> k;
  double At(double x) const {
    const size_t n = k.size();
    if (n < 2)
      return 1.0;
    if (x <= k[0])
      return k[1];
    for (size_t i = 2; i + 1 < n; i += 2)
      if (x <= k[i]) {
        const double a = k[i - 2], span = k[i] - a;
        return k[i - 1] + (k[i + 1] - k[i - 1]) * (span > 1e-9 ? (x - a) / span : 1.0);
      }
    return k[n - 1];
  }
};

struct Range {
  double lo = 0, hi = 0;
  double Pick(double r) const { return lo + (hi - lo) * r; }
};

// ---- what an effect declares ---------------------------------------------------------------------

// The sprites' looks, shaders/fx.hlsl's MAT_ numbers.
enum { MAT_SOFT, MAT_SQUARE, MAT_FLAME, MAT_CLUMP, MAT_TONGUE, MAT_MIST, MAT_SMOKE, MAT_ARC };
const char *const kMaterials[] = {"soft", "square", "flame", "clump", "tongue", "mist", "smoke", "arc"};

struct EmitterDef {
  std::string name;
  // spawning: a rate a second, bursts as the system starts (its age, how many), one a distance moved
  double fRate = 0, fPerDistance = 0;
  int nMaxPerFrame = 400;
  std::vector<std::pair<double, double>> bursts;
  Range life{1, 1};
  // where in a ball or a flat disc round the system's place, and an offset from it
  double fSphere = 0, fDisc = 0;
  V3 offset{0, 0, 0};
  // or in a ball stretched to these radii each way
  V3 ellipsoid{0, 0, 0};
  // the speed straight out from the shape's middle, not in a cone
  bool bOutward = false;
  // the ground at height 0: a place under it is mirrored over it, and a particle that reaches it
  // stays over it, bouncing back a share of its speed and losing a share along it
  bool bFloor = false;
  double fBounce = 0, fFriction = 0;
  // a speed in a cone round up or the system's facing (its half angle, picked from a range, and
  // an inner half angle it leaves empty), or any way; a rise; a share of the system's own velocity
  Range speed, cone{-1, -1};
  double fConeInner = 0, fUp = 0, fInherit = 0;
  bool bForward = false;
  // forces: gravity down (negative rises), picked for each particle; a push over the particle's
  // mass; drag; curl noise (its strength, frequency and rise over time)
  Range gravity, mass{1, 1};
  double fCurl = 0, fCurlFreq = 0, fCurlPan = 0;
  V3 accel{0, 0, 0};
  Range drag;
  // size (the source's full width), its height to its width or a height of its own, along its
  // life, and a scale over all
  Range size{10, 10}, sizeY;
  bool bSizeY = false;
  double fAspect = 1, fScale = 1;
  Curve sizeBy;
  // colour, HDR: one, one of several, or between two; along its life; alpha, and alpha by the red
  std::vector<V3> colours;
  bool bBetween = false;
  Curve colourBy, alphaBy;
  Range alpha{1, 1};
  double fByRed = 0;
  // drawn: its look, added or laid over, cut where its look times its alpha is under fCut, its
  // pivot in its own 0 to 1 (y down), facing the camera or along its velocity, its turn
  int nMat = MAT_SOFT;
  bool bAdd = true, bAlongVelocity = false, bRandomTurn = false;
  double fCut = 0, afPivot[2] = {0.5, 0.5};
  Range spin;
  // or a ribbon through the particles in the order they came: its width along their life and by
  // their place in it (0 the oldest, 1 the newest; one born this frame counts as 0), a fire's hot
  // and flare colours
  bool bRibbon = false;
  double fWidth = 10;
  Curve widthBy, widthByPlace;
  V3 flare{0, 0, 0};
  // particles kept in the system's own space, moving with it
  bool bLocal = false;
};

struct SystemDef {
  std::string name;
  std::vector<EmitterDef> emitters;
  bool bCut = false;  // its particles go with it the frame it is no longer placed
};

struct SetDef {
  std::string effect;
  std::vector<SystemDef> systems;
};

// ---- what is playing ----------------------------------------------------------------------------

struct Particle {
  V3 p, v, c;
  double age, life, size, asp, turn, spin, drag, a, grav, mass;
  unsigned seed, order;
  bool bFresh;  // born this frame
};

struct EmitterRun {
  std::vector<Particle> parts;
  double fRateLeft = 0, fDistLeft = 0;
  size_t nBurst = 0;
  unsigned nOrder = 0;
};

struct SystemRun {
  int nPlaying, nSet, nSystem;
  double key;
  V3 at, prev, dir, vel;  // the source's units
  bool bVel = false, bPlaced = false, bFirst = true;
  double fUnits = 1, fDensity = 1, fAge = 0;
  unsigned nSeed;
  std::vector<EmitterRun> runs;
};

struct PlayingNow {
  int nId, nSet;
  double t, dt;
  V3 from, to;  // map pixels
  bool bSeen;
  int nUnit = -1;  // the unit it follows
};

std::vector<SetDef> g_sets;
std::vector<SystemRun> g_runs;
std::vector<PlayingNow> g_now;
int g_nNow = -1;  // g_now's entry for the script running
unsigned g_nParticles;
DesignPost g_post = {0.675f, 1.0f, 1.0f, 0.0f, 12.0f, 90.0f, 160.0f, -2400.0f, -300.0f, 45.0f, 45.0f};

// ---- reading the declaration --------------------------------------------------------------------

double Num(lua_State *L, int o, const char *psz, double d) {
  lua_rawgetfield(L, o, psz);
  const double v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : d;
  lua_pop(L, 1);
  return v;
}

std::string Str(lua_State *L, int o, const char *psz, const char *pszDefault) {
  lua_rawgetfield(L, o, psz);
  std::string s = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : pszDefault;
  lua_pop(L, 1);
  return s;
}

bool Flag(lua_State *L, int o, const char *psz) {
  lua_rawgetfield(L, o, psz);
  const bool b = lua_toboolean(L, -1) != 0;
  lua_pop(L, 1);
  return b;
}

bool VecAt(lua_State *L, int idx, V3 *pOut) {
  if (!lua_isvector(L, idx))
    return false;
  const float *pf = lua_tovector(L, idx);
  *pOut = {pf[0], pf[1], pf[2]};
  return true;
}

bool Vec(lua_State *L, int o, const char *psz, V3 *pOut) {
  lua_rawgetfield(L, o, psz);
  const bool b = VecAt(L, -1, pOut);
  lua_pop(L, 1);
  return b;
}

// a number, or {low, high}
bool RangeOf(lua_State *L, int o, const char *psz, Range *pOut) {
  lua_rawgetfield(L, o, psz);
  bool b = true;
  if (lua_isnumber(L, -1)) {
    pOut->lo = pOut->hi = lua_tonumber(L, -1);
  } else if (lua_istable(L, -1)) {
    lua_rawgeti(L, -1, 1);
    lua_rawgeti(L, -2, 2);
    pOut->lo = lua_tonumber(L, -2);
    pOut->hi = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : pOut->lo;
    lua_pop(L, 2);
  } else {
    b = false;
  }
  lua_pop(L, 1);
  return b;
}

void CurveOf(lua_State *L, int o, const char *psz, Curve *pOut) {
  lua_rawgetfield(L, o, psz);
  if (lua_istable(L, -1)) {
    const int n = lua_objlen(L, -1);
    for (int i = 1; i <= n; ++i) {
      lua_rawgeti(L, -1, i);
      pOut->k.push_back(static_cast<float>(lua_tonumber(L, -1)));
      lua_pop(L, 1);
    }
    if (pOut->k.size() % 2 != 0)
      pOut->k.pop_back();
  }
  lua_pop(L, 1);
}

EmitterDef EmitterOf(lua_State *L, int o) {
  EmitterDef d;
  d.name = Str(L, o, "name", "");
  d.fRate = Num(L, o, "rate", 0);
  d.fPerDistance = Num(L, o, "perDistance", 0);
  d.nMaxPerFrame = static_cast<int>(Num(L, o, "maxPerFrame", 400));
  lua_rawgetfield(L, o, "burst");
  if (lua_isnumber(L, -1)) {
    d.bursts.push_back({0.0, lua_tonumber(L, -1)});
  } else if (lua_istable(L, -1)) {
    const int n = lua_objlen(L, -1);
    for (int i = 1; i <= n; ++i) {
      lua_rawgeti(L, -1, i);
      if (lua_istable(L, -1)) {
        lua_rawgeti(L, -1, 1);
        lua_rawgeti(L, -2, 2);
        d.bursts.push_back({lua_tonumber(L, -2), lua_tonumber(L, -1)});
        lua_pop(L, 2);
      }
      lua_pop(L, 1);
    }
    std::sort(d.bursts.begin(), d.bursts.end());
  }
  lua_pop(L, 1);
  RangeOf(L, o, "life", &d.life);
  d.fSphere = Num(L, o, "sphere", 0);
  d.fDisc = Num(L, o, "disc", 0);
  Vec(L, o, "offset", &d.offset);
  Vec(L, o, "ellipsoid", &d.ellipsoid);
  d.bOutward = Flag(L, o, "outward");
  d.bFloor = Flag(L, o, "floor");
  d.fBounce = Num(L, o, "bounce", 0);
  d.fFriction = Num(L, o, "friction", 0);
  RangeOf(L, o, "speed", &d.speed);
  RangeOf(L, o, "cone", &d.cone);
  d.fConeInner = Num(L, o, "coneInner", 0);
  d.bForward = Str(L, o, "axis", "up") == "forward";
  d.fUp = Num(L, o, "up", 0);
  d.fInherit = Num(L, o, "inherit", 0);
  RangeOf(L, o, "gravity", &d.gravity);
  RangeOf(L, o, "mass", &d.mass);
  Vec(L, o, "accel", &d.accel);
  RangeOf(L, o, "drag", &d.drag);
  lua_rawgetfield(L, o, "curl");
  if (lua_istable(L, -1)) {
    lua_rawgeti(L, -1, 1);
    lua_rawgeti(L, -2, 2);
    lua_rawgeti(L, -3, 3);
    d.fCurl = lua_tonumber(L, -3);
    d.fCurlFreq = lua_tonumber(L, -2);
    d.fCurlPan = lua_tonumber(L, -1);
    lua_pop(L, 3);
  }
  lua_pop(L, 1);
  RangeOf(L, o, "size", &d.size);
  d.bSizeY = RangeOf(L, o, "sizeY", &d.sizeY);
  d.fAspect = Num(L, o, "aspect", 1);
  d.fScale = Num(L, o, "scale", 1);
  CurveOf(L, o, "sizeBy", &d.sizeBy);
  V3 c;
  if (Vec(L, o, "color", &c))
    d.colours.push_back(c);
  for (const char *psz : {"colors", "between"}) {
    lua_rawgetfield(L, o, psz);
    if (lua_istable(L, -1)) {
      const int n = lua_objlen(L, -1);
      for (int i = 1; i <= n; ++i) {
        lua_rawgeti(L, -1, i);
        if (VecAt(L, -1, &c))
          d.colours.push_back(c);
        lua_pop(L, 1);
      }
      d.bBetween = strcmp(psz, "between") == 0;
    }
    lua_pop(L, 1);
  }
  if (d.colours.empty())
    d.colours.push_back({1, 1, 1});
  CurveOf(L, o, "colorBy", &d.colourBy);
  CurveOf(L, o, "alphaBy", &d.alphaBy);
  RangeOf(L, o, "alpha", &d.alpha);
  d.fByRed = Num(L, o, "opacityByRed", 0);
  const std::string mat = Str(L, o, "material", "soft");
  for (int i = 0; i < static_cast<int>(sizeof kMaterials / sizeof kMaterials[0]); ++i)
    if (mat == kMaterials[i])
      d.nMat = i;
  d.bAdd = Str(L, o, "blend", "add") != "over";
  d.fCut = Num(L, o, "cut", 0);
  lua_rawgetfield(L, o, "pivot");
  if (lua_istable(L, -1)) {
    lua_rawgeti(L, -1, 1);
    lua_rawgeti(L, -2, 2);
    d.afPivot[0] = lua_tonumber(L, -2);
    d.afPivot[1] = lua_tonumber(L, -1);
    lua_pop(L, 2);
  }
  lua_pop(L, 1);
  d.bAlongVelocity = Str(L, o, "align", "camera") == "velocity";
  d.bRandomTurn = Str(L, o, "rotation", "") == "random";
  RangeOf(L, o, "spin", &d.spin);
  d.bRibbon = Flag(L, o, "ribbon");
  d.fWidth = Num(L, o, "width", 10);
  CurveOf(L, o, "widthBy", &d.widthBy);
  CurveOf(L, o, "widthByPlace", &d.widthByPlace);
  Vec(L, o, "flare", &d.flare);
  d.bLocal = Flag(L, o, "local");
  return d;
}

// ---- stepping -----------------------------------------------------------------------------------

V3 Unit(double a, double b) {
  const double z = 1 - 2 * a, r = sqrt(fmax(0.0, 1 - z * z)), ph = 2 * 3.14159265358979 * b;
  return {r * cos(ph), r * sin(ph), z};
}

// A direction between an inner and an outer half angle of an axis, spread evenly over that band.
V3 InCone(V3 ax, double fInnerDeg, double fHalfDeg, double a, double b) {
  ax = Norm(ax);
  const V3 helper = fabs(ax.z) < 0.9 ? V3{0, 0, 1} : V3{1, 0, 0};
  const V3 u = Norm(Cross(helper, ax)), v = Cross(ax, u);
  const double ci = cos(fInnerDeg * 3.14159265358979 / 180), co = cos(fHalfDeg * 3.14159265358979 / 180);
  const double th = acos(ci + a * (co - ci));
  const double ph = b * 2 * 3.14159265358979;
  return ax * cos(th) + (u * cos(ph) + v * sin(ph)) * sin(th);
}

void Spawn(SystemRun &r, const EmitterDef &d, EmitterRun &e, V3 at, double fAgeNow) {
  Particle q;
  q.order = e.nOrder++;
  q.seed = Pcg(r.nSeed ^ Pcg(static_cast<unsigned>(&e - r.runs.data()) * 977u + q.order * 2654435761u));
  auto R = [&](unsigned k) { return Rand(q.seed, k); };
  q.life = fmax(0.01, d.life.Pick(R(1)));
  V3 p = d.offset;
  if (d.fSphere > 0)
    p = p + Unit(R(2), R(3)) * (d.fSphere * cbrt(R(4)));
  if (d.fDisc > 0) {
    const double an = R(2) * 2 * 3.14159265358979, rr = d.fDisc * sqrt(R(3));
    p = p + V3{cos(an) * rr, sin(an) * rr, 0};
  }
  if (d.ellipsoid.x > 0 || d.ellipsoid.y > 0 || d.ellipsoid.z > 0) {
    const V3 u = Unit(R(2), R(3)) * cbrt(R(4));
    p = p + V3{u.x * d.ellipsoid.x, u.y * d.ellipsoid.y, u.z * d.ellipsoid.z};
  }
  const double fBase = d.bLocal ? 0 : at.z;
  if (d.bFloor && fBase + p.z < 0)
    p.z = -2 * fBase - p.z;
  q.p = d.bLocal ? p : at + p;
  q.v = {0, 0, d.fUp};
  if (d.speed.hi > 0) {
    V3 dir;
    if (d.bOutward && Len(p - d.offset) > 1e-9)
      dir = Norm(p - d.offset);
    else if (d.cone.hi >= 0)
      dir = InCone(d.bForward ? r.dir : V3{0, 0, 1}, d.fConeInner, d.cone.Pick(R(14)), R(5), R(6));
    else
      dir = Unit(R(5), R(6));
    q.v = q.v + dir * d.speed.Pick(R(7));
  }
  if (d.fInherit != 0 && r.bVel)
    q.v = q.v + r.vel * d.fInherit;
  q.size = d.size.Pick(R(8)) * d.fScale;
  q.asp = d.bSizeY ? d.sizeY.Pick(R(15)) * d.fScale / fmax(q.size, 1e-6) : d.fAspect;
  q.grav = d.gravity.Pick(R(16));
  q.mass = fmax(0.01, d.mass.Pick(R(17)));
  q.bFresh = true;
  q.turn = d.bRandomTurn ? R(9) * 360 : 0;
  q.spin = d.spin.Pick(R(10));
  q.drag = d.drag.Pick(R(11));
  const size_t nc = d.colours.size();
  q.c = d.bBetween && nc > 1 ? Mix(d.colours[0], d.colours[1], R(12))
                             : d.colours[std::min(nc - 1, static_cast<size_t>(R(12) * nc))];
  q.a = d.alpha.Pick(R(13));
  q.age = 0;
  (void)fAgeNow;
  e.parts.push_back(q);
}

// A particle h seconds on, solved as the source solves it: the pushes over its mass and gravity
// into its velocity, the velocity over 1 + drag h, then its place. fCurlAt is the system's own
// offset into the noise.
void Step(const EmitterDef &d, Particle &q, double h, double t, double fCurlAt) {
  V3 push = d.accel;
  if (d.fCurl != 0 && d.fCurlFreq != 0) {
    const V3 s = (q.p + V3{fCurlAt, fCurlAt, fCurlAt}) * d.fCurlFreq - V3{0, 0, d.fCurlPan * t};
    push = push + Curl(s) * d.fCurl;
  }
  q.v = q.v + (push * (1 / q.mass) + V3{0, 0, -q.grav}) * h;
  if (q.drag > 0)
    q.v = q.v * (1 / (1 + q.drag * h));
  q.p = q.p + q.v * h;
  if (d.bFloor && q.p.z < 0) {
    q.p.z = -q.p.z * d.fBounce;
    if (q.v.z < 0)
      q.v.z = -q.v.z * d.fBounce;
    q.v.x *= 1 - d.fFriction;
    q.v.y *= 1 - d.fFriction;
  }
  q.age += h;
}

void Advance(const EmitterDef &d, Particle &q, double h, double t, double fCurlAt) {
  while (h > 1e-9) {
    const double s = fmin(h, 1.0 / 90);
    Step(d, q, s, t, fCurlAt);
    h -= s;
  }
}

void StepRun(SystemRun &r, const SystemDef &sys, double dt, double t) {
  if (r.bFirst) {
    r.prev = r.at;
    r.bFirst = false;
  }
  if (!r.bVel && dt > 0)
    r.vel = (r.at - r.prev) * (1 / dt);
  const double fCurlAt = Rand(r.nSeed, 99) * 4096;
  for (size_t ei = 0; ei < sys.emitters.size(); ++ei) {
    const EmitterDef &d = sys.emitters[ei];
    EmitterRun &e = r.runs[ei];
    for (Particle &q : e.parts) {
      q.bFresh = false;
      Advance(d, q, dt, t, fCurlAt);
    }
    e.parts.erase(std::remove_if(e.parts.begin(), e.parts.end(), [](const Particle &q) { return q.age >= q.life; }),
                  e.parts.end());
    if (!r.bPlaced)
      continue;
    // the new ones, each placed where the system was when it came and stepped the rest of the frame
    int nLeft = d.nMaxPerFrame;
    auto born = [&](double fSince, V3 at) {
      if (nLeft-- <= 0)
        return;
      Spawn(r, d, e, at, r.fAge);
      Particle &q = e.parts.back();
      if (q.age < q.life)
        Advance(d, q, fSince, t, fCurlAt);
    };
    while (e.nBurst < d.bursts.size() && d.bursts[e.nBurst].first <= r.fAge + dt) {
      const double fSince = r.fAge + dt - d.bursts[e.nBurst].first;
      const int n = static_cast<int>(floor(d.bursts[e.nBurst].second * r.fDensity + 0.5));
      for (int k = 0; k < n; ++k)
        born(fSince, r.at);
      ++e.nBurst;
    }
    if (d.fRate > 0 && dt > 0) {
      e.fRateLeft += d.fRate * r.fDensity * dt;
      const int n = static_cast<int>(floor(e.fRateLeft));
      e.fRateLeft -= n;
      for (int k = 0; k < n; ++k) {
        const double fSince = dt * (n - k - 0.5) / n;
        born(fSince, Mix(r.prev, r.at, 1 - fSince / dt));
      }
    }
    if (d.fPerDistance > 0) {
      const double spacing = d.fPerDistance / fmax(r.fDensity, 1e-3);
      const double L = Len(r.at - r.prev);
      double s = spacing - e.fDistLeft;
      if (L > 0) {
        for (; s <= L; s += spacing)
          born(dt > 0 ? dt * (1 - s / L) : 0, Mix(r.prev, r.at, s / L));
        e.fDistLeft = L - (s - spacing);
      }
    }
  }
  r.prev = r.at;
  r.fAge += dt;
}

// ---- drawing ------------------------------------------------------------------------------------

const DesignCamera *g_pCam;
std::vector<DesignPrim> *g_pOut;

// A point of the source's units in the target's pixels, and the target's pixels to a unit there;
// false when it is behind the eye.
bool Proj(const SystemRun &r, const PlayingNow &pn, V3 p, float *pfX, float *pfY, double *pPer) {
  const double K = r.fUnits;
  const DesignCamera &cam = *g_pCam;
  const int nView = static_cast<int>(g_post.fView + 0.5f);
  const V3 from = pn.from * (1 / K), to = pn.to * (1 / K);
  V3 aim = Norm(V3{to.x - from.x, to.y - from.y, 0});
  if (Len(aim) == 0)
    aim = {1, 0, 0};
  if (nView == 0) {
    DesignProject(cam, p.x * K, p.y * K, p.z * K, pfX, pfY);
    *pPer = K * cam.fPerMap;
    if (g_post.fPersp <= 0.5f)
      return true;
    // perspective round the attack's middle on the ground, as a camera looking north and down by the
    // pitch would see it: what stands nearer that camera (further south, higher) drawn larger and
    // further from the middle, so the middle stays where the map has it
    const V3 mid = (from + to) * 0.5;
    float fMidX, fMidY;
    DesignProject(cam, mid.x * K, mid.y * K, 0, &fMidX, &fMidY);
    const double pitch = g_post.fPerspPitch * 3.14159265358979 / 180;
    const double fHalf = (cam.afMap[3] - cam.afMap[1]) * 0.5 / *pPer;  // half the view's height, in units
    const double D = fHalf / tan(g_post.fPersp * 3.14159265358979 / 360);
    const double dep = -((p.y - mid.y) * cos(pitch) + p.z * sin(pitch));
    const double s = D / fmax(D + dep, D * 0.1);
    *pfX = static_cast<float>(fMidX + (*pfX - fMidX) * s);
    *pfY = static_cast<float>(fMidY + (*pfY - fMidY) * s);
    *pPer *= s;
    return true;
  }
  if (nView == 1) {
    // from the side, the attack's aim to the right, looking down by the pitch
    const V3 side = {-aim.y, aim.x, 0};
    const V3 d = p - V3{from.x, from.y, 0};
    const double pitch = g_post.fPitch * 3.14159265358979 / 180;
    float fX, fY;
    DesignProject(cam, pn.from.x, pn.from.y, 0, &fX, &fY);
    *pPer = K * cam.fPerMap;
    *pfX = fX + static_cast<float>(Dot(d, aim) * *pPer);
    *pfY = fY - static_cast<float>((d.z * cos(pitch) + Dot(d, side) * sin(pitch)) * *pPer);
    return true;
  }
  // a soldier's eyes beside the attack, by default to the enemy's left where its swing reaches
  // least, looking across at the middle of the attack at the height the flame passes
  const V3 side = {-aim.y, aim.x, 0};
  const V3 mid = (from + to) * 0.5;
  const V3 eye = V3{mid.x, mid.y, g_post.fEye} + side * g_post.fSide + aim * g_post.fBack;
  const V3 fwd = Norm(V3{mid.x, mid.y, 200} - eye);
  const V3 right = Norm(Cross(fwd, V3{0, 0, 1})), up = Cross(right, fwd);
  const V3 d = p - eye;
  const double z = Dot(d, fwd);
  if (z < 5)
    return false;
  const double w = cam.afMap[2] - cam.afMap[0];
  const double f = w * 0.5 / tan(fmax(10.0, g_post.fFov) * 3.14159265358979 / 360);
  *pfX = static_cast<float>((cam.afMap[0] + cam.afMap[2]) * 0.5 + Dot(d, right) / z * f);
  *pfY = static_cast<float>((cam.afMap[1] + cam.afMap[3]) * 0.5 - Dot(d, up) / z * f);
  *pPer = f / z;
  return true;
}

DesignPrim *Push(int nKind, bool bAdd) {
  g_pOut->emplace_back();
  DesignPrim *p = &g_pOut->back();
  DesignPrimClear(p, nKind, bAdd, g_pCam->afMap);
  return p;
}

void Rgba(float *pf, V3 c, double a) {
  pf[0] = static_cast<float>(fmax(0.0, c.x));
  pf[1] = static_cast<float>(fmax(0.0, c.y));
  pf[2] = static_cast<float>(fmax(0.0, c.z));
  pf[3] = static_cast<float>(fmax(0.0, a));
}

void DrawRibbon(const SystemRun &r, const PlayingNow &pn, const EmitterDef &d, const EmitterRun &e, double t) {
  const V3 base = d.bLocal ? r.at : V3{0, 0, 0};
  const size_t n = e.parts.size();
  auto place = [&](size_t i) { return e.parts[i].bFresh ? 0.0 : static_cast<double>(i) / n; };
  // the material's u runs once along the whole ribbon, 0 at its newest point
  auto along = [&](size_t i) { return n > 1 ? 1.0 - static_cast<double>(i) / (n - 1) : 0.0; };
  // each point on the screen, and how far along the ribbon it lies from the newest in pixels, which
  // keeps the fire's grain one size however long the ribbon grows
  struct Pt {
    float x, y;
    double per, dist;
    bool ok;
  };
  std::vector<Pt> pts(n);
  for (size_t i = 0; i < n; ++i)
    pts[i].ok = Proj(r, pn, base + e.parts[i].p, &pts[i].x, &pts[i].y, &pts[i].per);
  double fDist = 0;
  for (size_t i = n; i-- > 0;) {
    if (i + 1 < n && pts[i].ok && pts[i + 1].ok)
      fDist += hypot(pts[i].x - pts[i + 1].x, pts[i].y - pts[i + 1].y);
    pts[i].dist = fDist;
  }
  for (size_t i = 0; i + 1 < n; ++i) {
    const Particle &a = e.parts[i], &b = e.parts[i + 1];
    if (!pts[i].ok || !pts[i + 1].ok)
      continue;
    const float ax = pts[i].x, ay = pts[i].y, bx = pts[i + 1].x, by = pts[i + 1].y;
    const double pa = pts[i].per, pb = pts[i + 1].per;
    const double xa = a.age / a.life, xb = b.age / b.life;
    DesignPrim *p = Push(DESIGN_PRIM_RIBBON, d.bAdd);
    p->head[2] = 1;  // the fire's material
    p->head[3] = 3;  // round ends, so a bend leaves no gap
    p->at[0] = ax;
    p->at[1] = ay;
    p->at[2] = bx;
    p->at[3] = by;
    p->axes[0] = static_cast<float>(d.fWidth * d.widthBy.At(xa) * d.widthByPlace.At(place(i)) * pa);
    p->axes[3] = static_cast<float>(d.fWidth * d.widthBy.At(xb) * d.widthByPlace.At(place(i + 1)) * pb);
    p->axes[1] = static_cast<float>(along(i));
    p->axes[2] = static_cast<float>(along(i + 1));
    Rgba(p->c0, a.c * d.colourBy.At(xa), a.a * d.alphaBy.At(xa));
    Rgba(p->c1, b.c * d.colourBy.At(xb), b.a * d.alphaBy.At(xb));
    Rgba(p->c2, d.flare, 1);
    p->ring[0] = static_cast<float>(pts[i].dist);
    p->ring[1] = static_cast<float>(t);
    p->ring[2] = static_cast<float>((r.nSeed % 997) / 997.0);
    p->ring[3] = static_cast<float>(pts[i + 1].dist);
  }
}

void DrawSprites(const SystemRun &r, const PlayingNow &pn, const EmitterDef &d, const EmitterRun &e, double t) {
  const V3 base = d.bLocal ? r.at : V3{0, 0, 0};
  for (const Particle &q : e.parts) {
    const double x = q.age / q.life;
    float fX, fY;
    double per;
    const V3 at = base + q.p;
    if (!Proj(r, pn, at, &fX, &fY, &per))
      continue;
    double a = q.a * d.alphaBy.At(x);
    const V3 c = q.c * d.colourBy.At(x);
    if (d.fByRed > 0)
      a *= fmin(1.0, fmax(0.0, c.x * d.fByRed));
    double hw = q.size * d.sizeBy.At(x) * 0.5 * per;
    if (a <= 0.002 || hw <= 0.02)
      continue;
    // a sprite under a pixel keeps a pixel, its light spread thinner
    if (hw < 0.5) {
      a *= (hw / 0.5) * (hw / 0.5);
      hw = 0.5;
    }
    const double hh = hw * q.asp;
    double ux, uy, vx, vy;
    if (d.bAlongVelocity && Len(q.v) > 1e-6) {
      float gx, gy;
      double g;
      Proj(r, pn, at + Norm(q.v) * 10.0, &gx, &gy, &g);
      double dx = gx - fX, dy = gy - fY;
      const double l = sqrt(dx * dx + dy * dy);
      if (l > 1e-6) {
        dx /= l;
        dy /= l;
      } else {
        dx = 0;
        dy = -1;
      }
      vx = dx * hh;
      vy = dy * hh;
      ux = -dy * hw;
      uy = dx * hw;
    } else {
      const double an = (q.turn + q.spin * q.age) * 3.14159265358979 / 180;
      ux = cos(an) * hw;
      uy = sin(an) * hw;
      vx = sin(an) * hh;
      vy = -cos(an) * hh;
    }
    // the pivot: the particle's place in the sprite's own 0 to 1, y down
    const double lx = 2 * d.afPivot[0] - 1, ly = 1 - 2 * d.afPivot[1];
    DesignPrim *p = Push(DESIGN_PRIM_SPRITE, d.bAdd);
    p->head[2] = static_cast<float>(d.nMat);
    p->at[0] = static_cast<float>(fX - ux * lx - vx * ly);
    p->at[1] = static_cast<float>(fY - uy * lx - vy * ly);
    p->axes[0] = static_cast<float>(ux);
    p->axes[1] = static_cast<float>(uy);
    p->axes[2] = static_cast<float>(vx);
    p->axes[3] = static_cast<float>(vy);
    p->ring[0] = static_cast<float>((q.seed % 4093) / 4093.0);
    p->ring[1] = static_cast<float>(x);
    p->ring[2] = static_cast<float>(d.fCut);
    p->ring[3] = static_cast<float>(t);
    Rgba(p->c0, c, a);
  }
}

// The ground, the one attacking and its target, as faint lines, for a camera of our own.
void DrawStage(const PlayingNow &pn, double K) {
  SystemRun r;
  r.fUnits = K;
  const V3 from = pn.from * (1 / K), to = pn.to * (1 / K);
  auto line = [&](V3 a, V3 b, float fLight) {
    const int n = std::max(1, static_cast<int>(Len(b - a) / 250));
    for (int i = 0; i < n; ++i) {
      float ax, ay, bx, by;
      double pa, pb;
      if (!Proj(r, pn, Mix(a, b, double(i) / n), &ax, &ay, &pa) || !Proj(r, pn, Mix(a, b, double(i + 1) / n), &bx, &by, &pb))
        continue;
      DesignPrim *p = Push(DESIGN_PRIM_LINE, true);
      p->at[0] = ax;
      p->at[1] = ay;
      p->at[2] = bx;
      p->at[3] = by;
      p->axes[0] = 1.2f;
      Rgba(p->c1, V3{fLight, fLight, fLight * 1.1}, 1);
    }
  };
  const V3 mid = Mix(from, to, 0.5);
  const double span = Len(V3{to.x - from.x, to.y - from.y, 0}) * 0.5 + 2500;
  for (double s = -span; s <= span + 1; s += 500) {
    line(V3{mid.x + s, mid.y - span, 0}, V3{mid.x + s, mid.y + span, 0}, 0.05f);
    line(V3{mid.x - span, mid.y + s, 0}, V3{mid.x + span, mid.y + s, 0}, 0.05f);
  }
  line(V3{from.x, from.y, 0}, V3{from.x, from.y, 400}, 0.5f);
  line(V3{to.x, to.y, 0}, V3{to.x, to.y, 320}, 0.5f);
}

PlayingNow *NowOf(int nId) {
  for (PlayingNow &pn : g_now)
    if (pn.nId == nId)
      return &pn;
  return NULL;
}

}  // namespace

int DesignEmitDeclare(lua_State *L, int o, const char *pszEffect) {
  if (!lua_istable(L, o))
    return -1;
  SetDef set;
  set.effect = pszEffect;
  lua_pushnil(L);
  while (lua_next(L, o) != 0) {
    if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
      SystemDef sys;
      sys.name = lua_tostring(L, -2);
      const int nList = lua_gettop(L);
      const int n = lua_objlen(L, nList);
      sys.bCut = Flag(L, nList, "cut");
      for (int i = 1; i <= n; ++i) {
        lua_rawgeti(L, nList, i);
        if (lua_istable(L, -1))
          sys.emitters.push_back(EmitterOf(L, lua_gettop(L)));
        lua_pop(L, 1);
      }
      set.systems.push_back(sys);
    }
    lua_pop(L, 1);
  }
  for (size_t i = 0; i < g_sets.size(); ++i)
    if (g_sets[i].effect == set.effect) {
      g_sets[i] = set;
      return static_cast<int>(i);
    }
  g_sets.push_back(set);
  return static_cast<int>(g_sets.size() - 1);
}

namespace {

// ---- a unit's outline in light ------------------------------------------------------------------
// f.outline(o) asks for the unit the effect follows to be overlaid this frame: the frames its
// images and its turret's are drawn in, laid down in the game's pixels where the game drew them,
// become a field of each pixel's distance to the unit's edge, in a tile of an atlas the shader
// reads (fx.hlsl, KIND_OUTLINE), so the overlay keeps to the unit at any size of the window. The
// overlay is a masked material over the sprite: a line outside its edge, blocks in a band past it
// and streaks on its faces, the last two lit as a wave crosses it, all in one emissive colour.

struct OutlineAsk {
  int nUnit;
  int nKind;  // DESIGN_PRIM_OUTLINE or DESIGN_PRIM_GHOST
  unsigned nSeed;
  double t;
  float afColour[4];  // the colour, and the emissive's strength over it
  float afWave[4];    // the wave's speed, waves across the unit's box, the line's width, the cut; a ghost's fade, cell and halo
  float afEdge[4];    // the blocks' band and size in game pixels, their slide a second, the streaks' strength
};
// the atlas of the units' fields, and how far a field reaches past an edge, in game pixels
const int kFieldW = 1024, kFieldH = 1024, kFieldReach = 24;
std::vector<OutlineAsk> g_outlines;
std::vector<unsigned char> g_field(static_cast<size_t>(kFieldW) * kFieldH, 255);  // far where no tile is
int g_nFieldRows;
// each frame's pixels drawn or not, by the frame
std::unordered_map<const FRAME *, std::vector<unsigned char>> g_frameMasks;

}  // namespace

int DesignOutlineLua(lua_State *L) {
  if (g_nNow < 0)
    return 0;
  const PlayingNow &pn = g_now[g_nNow];
  if (pn.nUnit < 0)
    return 0;
  OutlineAsk a;
  a.nUnit = pn.nUnit;
  a.nKind = DESIGN_PRIM_OUTLINE;
  a.nSeed = Pcg(static_cast<unsigned>(pn.nId) * 7919u);
  a.t = pn.t;
  const int o = lua_istable(L, 1) ? 1 : 0;
  auto num = [&](const char *psz, double d) { return static_cast<float>(o != 0 ? Num(L, o, psz, d) : d); };
  V3 v = {0, 1, 0.052};
  if (o != 0)
    Vec(L, o, "color", &v);
  a.afColour[0] = static_cast<float>(v.x), a.afColour[1] = static_cast<float>(v.y), a.afColour[2] = static_cast<float>(v.z);
  a.afColour[3] = num("emissive", 2);
  a.afWave[0] = num("wave", 0.8);
  a.afWave[1] = num("waves", 1);
  a.afWave[2] = num("line", 0.8);
  a.afWave[3] = num("cut", 0.3333);
  a.afEdge[0] = std::min(num("band", 3), static_cast<float>(kFieldReach - 2));
  a.afEdge[1] = std::max(num("block", 2), 0.25f);
  a.afEdge[2] = num("slide", 12.8);
  a.afEdge[3] = num("arcs", 30);
  for (OutlineAsk &b : g_outlines)
    if (b.nUnit == a.nUnit && b.nSeed == a.nSeed && b.nKind == a.nKind) {
      b = a;
      return 0;
    }
  g_outlines.push_back(a);
  return 0;
}

// f.ghost(o): the unit the effect follows drawn this frame as a glowing copy of itself, from the
// same field: its body in one colour over a still pattern of eddies, holed where a moving pattern
// of blotches crossed with fine upright streaks is bright, more of it as the fade falls toward 0,
// with a flickering halo in a thin band past its edge (fx.hlsl, KIND_GHOST).
int DesignGhostLua(lua_State *L) {
  if (g_nNow < 0)
    return 0;
  const PlayingNow &pn = g_now[g_nNow];
  if (pn.nUnit < 0)
    return 0;
  OutlineAsk a = {};
  a.nUnit = pn.nUnit;
  a.nKind = DESIGN_PRIM_GHOST;
  a.nSeed = Pcg(static_cast<unsigned>(pn.nId) * 7919u);
  a.t = pn.t;
  const int o = lua_istable(L, 1) ? 1 : 0;
  auto num = [&](const char *psz, double d) { return static_cast<float>(o != 0 ? Num(L, o, psz, d) : d); };
  V3 v = {0.479, 0, 1};
  if (o != 0)
    Vec(L, o, "color", &v);
  a.afColour[0] = static_cast<float>(v.x), a.afColour[1] = static_cast<float>(v.y), a.afColour[2] = static_cast<float>(v.z);
  a.afColour[3] = num("glow", 20);
  a.afWave[0] = num("fade", 1);
  a.afWave[1] = std::max(num("cell", 3), 0.5f);
  a.afWave[2] = num("halo", 1);
  for (OutlineAsk &b : g_outlines)
    if (b.nUnit == a.nUnit && b.nSeed == a.nSeed && b.nKind == a.nKind) {
      b = a;
      return 0;
    }
  g_outlines.push_back(a);
  return 0;
}

namespace {

// The sprites left undrawn, the unit's and its turret's: those the effects ask for in a frame
// (g_veilAsked, on the window's thread) are the ones left undrawn once the frame's effects have run
// (DesignEmitBuild), so a unit is drawn again the frame its effect stops asking. Each holds a while
// on the tick count, in case the effects stop running. The looks' hook reads them on the game's
// thread.
std::vector<const CSprite *> g_veilAsked;
std::mutex g_veilLock;
std::vector<std::pair<const CSprite *, ULONGLONG>> g_veils;
std::atomic<int> g_nVeils{0};
const ULONGLONG kVeilHold = 250;

void VeilsPublish(void) {
  const ULONGLONG until = GetTickCount64() + kVeilHold;
  std::lock_guard<std::mutex> lock(g_veilLock);
  g_veils.clear();
  for (const CSprite *p : g_veilAsked)
    g_veils.push_back({p, until});
  g_nVeils = static_cast<int>(g_veils.size());
  g_veilAsked.clear();
}

}  // namespace

int DesignVeilLua(lua_State *L) {
  (void)L;
  if (g_nNow < 0)
    return 0;
  const PlayingNow &pn = g_now[g_nNow];
  PortBenchUnit u;
  if (pn.nUnit < 0 || !PortBenchUnitRead(pn.nUnit, &u))
    return 0;
  const CUnit *pUnit = CUnit::Head() + pn.nUnit;
  const CSprite *apSprite[2] = {pUnit->pSprite, pUnit->subunit != NULL ? pUnit->subunit->pSprite : NULL};
  for (const CSprite *pSprite : apSprite)
    if (pSprite != NULL && std::find(g_veilAsked.begin(), g_veilAsked.end(), pSprite) == g_veilAsked.end())
      g_veilAsked.push_back(pSprite);
  return 0;
}

bool DesignVeilAny(void) {
  return g_nVeils.load(std::memory_order_relaxed) != 0;
}

bool DesignSpriteVeiled(const CSprite *pSprite) {
  if (!DesignVeilAny())
    return false;
  const ULONGLONG now = GetTickCount64();
  std::lock_guard<std::mutex> lock(g_veilLock);
  g_veils.erase(std::remove_if(g_veils.begin(), g_veils.end(), [&](const std::pair<const CSprite *, ULONGLONG> &v) {
                  return v.second < now;
                }),
                g_veils.end());
  g_nVeils = static_cast<int>(g_veils.size());
  for (const auto &v : g_veils)
    if (v.first == pSprite)
      return true;
  return false;
}

const unsigned char *DesignEmitField(int *pnRows) {
  *pnRows = g_nFieldRows;
  return g_field.data();
}

namespace {

// One frame of an image as the game drew it: where its top left is on the map, and whether it is
// drawn mirrored.
struct Drawn {
  const FRAME *pFrame;
  int nLeft, nTop;
  bool bMirror;
};

// The images of a unit's sprite and its turret's that show it, as drawn this frame: not shadows,
// selection marks, health bars or the flames over a hurt building.
void UnitDrawn(int nUnit, std::vector<Drawn> *pOut) {
  pOut->clear();
  PortBenchUnit u;
  if (nUnit < 0 || !PortBenchUnitRead(nUnit, &u))
    return;
  const CUnit *pUnit = CUnit::Head() + nUnit;
  const CSprite *apSprite[2] = {pUnit->pSprite, pUnit->subunit != NULL ? pUnit->subunit->pSprite : NULL};
  for (const CSprite *pSprite : apSprite) {
    if (pSprite == NULL)
      continue;
    for (const CImage *p = pSprite->pImageHead; p != NULL; p = p->pNext) {
      const int nKind = p->bPaletteType;
      if ((p->flags.w & 0x40) != 0 || (nKind != 0 && nKind != 1 && nKind != 16))
        continue;
      if (static_cast<short>(p->wDrawWidth) <= 0 || static_cast<short>(p->wDrawHeight) <= 0 ||
          !GroupHasFrame(p->pGroup, p->wFrameIndex))
        continue;
      Drawn d;
      d.pFrame = &p->pGroup->frames[p->wFrameIndex];
      // its frame's top left on the map (CImage::DrawUpdateRect)
      d.nLeft = p->wMapX;
      d.nTop = p->wMapY;
      d.bMirror = (p->flags.w & 2) != 0;
      pOut->push_back(d);
    }
  }
}

}  // namespace

bool DesignUnitBox(int nUnit, int *panBox) {
  std::vector<Drawn> drawn;
  UnitDrawn(nUnit, &drawn);
  if (drawn.empty())
    return false;
  panBox[0] = panBox[1] = 1 << 30;
  panBox[2] = panBox[3] = -(1 << 30);
  for (const Drawn &d : drawn) {
    panBox[0] = std::min(panBox[0], d.nLeft);
    panBox[1] = std::min(panBox[1], d.nTop);
    panBox[2] = std::max(panBox[2], d.nLeft + static_cast<int>(d.pFrame->bWidth));
    panBox[3] = std::max(panBox[3], d.nTop + static_cast<int>(d.pFrame->bHeight));
  }
  return true;
}

namespace {

const std::vector<unsigned char> &FrameMask(const FRAME *pFrame) {
  auto it = g_frameMasks.find(pFrame);
  if (it != g_frameMasks.end())
    return it->second;
  if (g_frameMasks.size() > 4096)
    g_frameMasks.clear();
  std::vector<int> px;
  PortGrpFrameDecode(*pFrame, &px);
  std::vector<unsigned char> &m = g_frameMasks[pFrame];
  m.resize(px.size());
  for (size_t i = 0; i < px.size(); ++i)
    m[i] = px[i] >= 0 ? 1 : 0;
  return m;
}

// The squared distance along a row or column to the nearest point whose f is 0, f's others far
// (Felzenszwalb and Huttenlocher's lower envelope of parabolas).
void Edt1(const float *f, int n, float *d, int *v, float *z) {
  int k = 0;
  v[0] = 0;
  z[0] = -1e20f;
  z[1] = 1e20f;
  for (int q = 1; q < n; ++q) {
    float s = ((f[q] + q * q) - (f[v[k]] + v[k] * v[k])) / (2.0f * (q - v[k]));
    while (s <= z[k]) {
      --k;
      s = ((f[q] + q * q) - (f[v[k]] + v[k] * v[k])) / (2.0f * (q - v[k]));
    }
    ++k;
    v[k] = q;
    z[k] = s;
    z[k + 1] = 1e20f;
  }
  k = 0;
  for (int q = 0; q < n; ++q) {
    while (z[k + 1] < q)
      ++k;
    d[q] = (q - v[k]) * (q - v[k]) + f[v[k]];
  }
}

// g's zeros' squared distance at every point of a w x h grid, in place.
void Edt2(std::vector<float> &g, int w, int h) {
  const int n = w > h ? w : h;
  std::vector<float> f(n), d(n), z(n + 1);
  std::vector<int> v(n);
  for (int x = 0; x < w; ++x) {
    for (int y = 0; y < h; ++y)
      f[y] = g[y * w + x];
    Edt1(f.data(), h, d.data(), v.data(), z.data());
    for (int y = 0; y < h; ++y)
      g[y * w + x] = d[y];
  }
  for (int y = 0; y < h; ++y) {
    Edt1(&g[y * w], w, d.data(), v.data(), z.data());
    memcpy(&g[y * w], d.data(), w * sizeof(float));
  }
}

// Each asked-for unit's field into the atlas, shelf by shelf, and its primitive into the list.
void DrawOutlines(const DesignCamera &cam) {
  g_nFieldRows = 0;
  int nShelfX = 0, nShelfY = 0, nShelfH = 0;
  std::vector<Drawn> drawn;
  for (const OutlineAsk &a : g_outlines) {
    UnitDrawn(a.nUnit, &drawn);
    if (drawn.empty())
      continue;
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
    for (const Drawn &d : drawn) {
      x0 = std::min(x0, d.nLeft);
      y0 = std::min(y0, d.nTop);
      x1 = std::max(x1, d.nLeft + static_cast<int>(d.pFrame->bWidth));
      y1 = std::max(y1, d.nTop + static_cast<int>(d.pFrame->bHeight));
    }
    const int nPad = kFieldReach + 2;
    const int w = x1 - x0 + 2 * nPad, h = y1 - y0 + 2 * nPad;
    if (w <= 0 || h <= 0 || w > kFieldW)
      continue;
    if (nShelfX + w > kFieldW) {
      nShelfX = 0;
      nShelfY += nShelfH;
      nShelfH = 0;
    }
    if (nShelfY + h > kFieldH)
      break;
    // drawn pixels 0, the rest far; then the same turned about for the distance inside
    std::vector<unsigned char> in(static_cast<size_t>(w) * h, 0);
    for (const Drawn &d : drawn) {
      const std::vector<unsigned char> &m = FrameMask(d.pFrame);
      const int fw = d.pFrame->bWidth, fh = d.pFrame->bHeight;
      for (int y = 0; y < fh; ++y)
        for (int x = 0; x < fw; ++x)
          if (m[y * fw + x] != 0)
            in[(d.nTop - y0 + nPad + y) * w + d.nLeft - x0 + nPad + (d.bMirror ? fw - 1 - x : x)] = 1;
    }
    std::vector<float> out(in.size()), inside(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
      out[i] = in[i] != 0 ? 0.0f : 1e20f;
      inside[i] = in[i] != 0 ? 1e20f : 0.0f;
    }
    Edt2(out, w, h);
    Edt2(inside, w, h);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t i = static_cast<size_t>(y) * w + x;
        const float d = in[i] != 0 ? -(sqrtf(inside[i]) - 0.5f) : sqrtf(out[i]) - 0.5f;
        const float b = 128.0f + d * 127.0f / kFieldReach;
        g_field[static_cast<size_t>(nShelfY + y) * kFieldW + nShelfX + x] =
            static_cast<unsigned char>(b < 0 ? 0 : b > 255 ? 255 : b + 0.5f);
      }
    // its tile's corners on the window
    const double fLeft = x0 - nPad, fTop = y0 - nPad;
    float sx0, sy0, sx1, sy1;
    DesignProject(cam, fLeft, fTop, 0, &sx0, &sy0);
    DesignProject(cam, fLeft + w, fTop + h, 0, &sx1, &sy1);
    DesignPrim pr;
    DesignPrimClear(&pr, a.nKind, false, cam.afMap);  // masked or translucent: laid over
    pr.head[2] = static_cast<float>(a.t);
    pr.head[3] = static_cast<float>(a.nSeed % 997u);
    pr.at[0] = (sx0 + sx1) * 0.5f;
    pr.at[1] = (sy0 + sy1) * 0.5f;
    pr.at[2] = (sx1 - sx0) / w;
    pr.axes[0] = (sx1 - sx0) * 0.5f;
    pr.axes[3] = (sy1 - sy0) * 0.5f;
    pr.ring[0] = static_cast<float>(nShelfX) / kFieldW;
    pr.ring[1] = static_cast<float>(nShelfY) / kFieldH;
    pr.ring[2] = static_cast<float>(nShelfX + w) / kFieldW;
    pr.ring[3] = static_cast<float>(nShelfY + h) / kFieldH;
    memcpy(pr.c0, a.afColour, sizeof pr.c0);
    memcpy(pr.c1, a.afWave, sizeof pr.c1);
    memcpy(pr.c2, a.afEdge, sizeof pr.c2);
    g_pOut->push_back(pr);
    nShelfX += w;
    nShelfH = std::max(nShelfH, h);
    g_nFieldRows = std::max(g_nFieldRows, nShelfY + h);
  }
  g_outlines.clear();
}

}  // namespace

int DesignEmitLua(lua_State *L) {
  const char *pszName = luaL_checkstring(L, 1);
  const double key = luaL_optnumber(L, 2, 0);
  if (g_nNow < 0)
    return 0;
  const PlayingNow &pn = g_now[g_nNow];
  if (pn.nSet < 0 || pn.nSet >= static_cast<int>(g_sets.size()))
    luaL_error(L, "f.emit: this effect declares no systems");
  const SetDef &set = g_sets[pn.nSet];
  int nSystem = -1;
  for (size_t i = 0; i < set.systems.size(); ++i)
    if (set.systems[i].name == pszName)
      nSystem = static_cast<int>(i);
  if (nSystem < 0)
    luaL_error(L, "f.emit: no system %s", pszName);
  V3 at;
  if (!VecAt(L, 3, &at))
    luaL_error(L, "f.emit(name, key, at, o): at is a vector");
  const bool bOpts = lua_istable(L, 4);
  const double K = bOpts ? fmax(1e-6, Num(L, 4, "units", 1)) : 1;
  SystemRun *pRun = NULL;
  for (SystemRun &r : g_runs)
    if (r.nPlaying == pn.nId && r.nSystem == nSystem && r.key == key)
      pRun = &r;
  if (pRun == NULL) {
    SystemRun r;
    r.nPlaying = pn.nId;
    r.nSet = pn.nSet;
    r.nSystem = nSystem;
    r.key = key;
    r.nSeed = Pcg(static_cast<unsigned>(pn.nId) * 7919u ^ Pcg(static_cast<unsigned>(nSystem) * 104729u ^
                                                                 static_cast<unsigned>(static_cast<long long>(key * 64))));
    r.runs.resize(set.systems[nSystem].emitters.size());
    r.dir = {1, 0, 0};
    g_runs.push_back(r);
    pRun = &g_runs.back();
  }
  SystemRun &r = *pRun;
  r.fUnits = K;
  r.at = at * (1 / K);
  r.bPlaced = true;
  r.bVel = false;
  if (bOpts) {
    r.fDensity = Num(L, 4, "density", 1);
    V3 v;
    if (Vec(L, 4, "dir", &v) && Len(v) > 0)
      r.dir = Norm(v);
    if (Vec(L, 4, "vel", &v)) {
      r.vel = v;
      r.bVel = true;
    }
  }
  return 0;
}

void DesignEmitNow(int nPlaying, int nSet, double t, const double *pafFrom, const double *pafTo, int nUnit) {
  g_nNow = -1;
  if (nPlaying < 0)
    return;
  PlayingNow *pn = NowOf(nPlaying);
  if (pn == NULL) {
    g_now.push_back(PlayingNow{nPlaying, nSet, t, 0, {0, 0, 0}, {0, 0, 0}, false});
    pn = &g_now.back();
  } else {
    pn->dt = t - pn->t;
    // back to its start, or a jump: what it had made is gone
    if (pn->dt < -1e-6 || pn->dt > 0.5) {
      g_runs.erase(std::remove_if(g_runs.begin(), g_runs.end(), [&](const SystemRun &r) { return r.nPlaying == nPlaying; }),
                   g_runs.end());
      pn->dt = 0;
    }
    pn->t = t;
  }
  pn->nSet = nSet;
  pn->from = {pafFrom[0], pafFrom[1], pafFrom[2]};
  pn->to = {pafTo[0], pafTo[1], pafTo[2]};
  pn->nUnit = nUnit;
  pn->bSeen = true;
  g_nNow = static_cast<int>(pn - g_now.data());
}

void DesignEmitBuild(const DesignCamera &cam, std::vector<DesignPrim> *pOut) {
  g_nNow = -1;
  g_pCam = &cam;
  g_pOut = pOut;
  // a run whose effect stopped goes with it
  g_runs.erase(std::remove_if(g_runs.begin(), g_runs.end(),
                              [](const SystemRun &r) {
                                const PlayingNow *pn = NowOf(r.nPlaying);
                                return pn == NULL || !pn->bSeen;
                              }),
               g_runs.end());
  g_now.erase(std::remove_if(g_now.begin(), g_now.end(), [](const PlayingNow &pn) { return !pn.bSeen; }), g_now.end());
  g_nParticles = 0;
  std::vector<int> staged;
  for (size_t i = 0; i < g_runs.size();) {
    SystemRun &r = g_runs[i];
    const PlayingNow &pn = *NowOf(r.nPlaying);
    const SystemDef &sys = g_sets[r.nSet].systems[r.nSystem];
    if (!r.bPlaced && sys.bCut) {
      g_runs.erase(g_runs.begin() + i);
      continue;
    }
    StepRun(r, sys, pn.dt, pn.t);
    size_t nLive = 0;
    for (const EmitterRun &e : r.runs)
      nLive += e.parts.size();
    if (nLive == 0 && !r.bPlaced) {
      g_runs.erase(g_runs.begin() + i);
      continue;
    }
    g_nParticles += static_cast<unsigned>(nLive);
    if (g_post.fView >= 0.5f && std::find(staged.begin(), staged.end(), r.nPlaying) == staged.end()) {
      staged.push_back(r.nPlaying);
      DrawStage(pn, r.fUnits);
    }
    for (size_t ei = 0; ei < sys.emitters.size(); ++ei) {
      if (sys.emitters[ei].bRibbon)
        DrawRibbon(r, pn, sys.emitters[ei], r.runs[ei], pn.t);
      else
        DrawSprites(r, pn, sys.emitters[ei], r.runs[ei], pn.t);
    }
    r.bPlaced = false;
    ++i;
  }
  DrawOutlines(cam);
  VeilsPublish();
  for (PlayingNow &pn : g_now) {
    pn.bSeen = false;
    pn.dt = 0;
  }
}

void DesignEmitReset(void) {
  g_veilAsked.clear();
  VeilsPublish();
  g_runs.clear();
  g_now.clear();
  g_sets.clear();
  g_nNow = -1;
}

unsigned DesignEmitCount(void) {
  return g_nParticles;
}

DesignPost *DesignEmitPost(void) {
  return &g_post;
}

void DesignEmitInit(void) {
  PortControlFloat("fx.bloom", &g_post.fBloom, 0.0f, 4.0f, "how strongly the emitters' light blooms; 0 none");
  PortControlFloat("fx.bloom.radius", &g_post.fRadius, 0.25f, 3.0f, "how far the bloom reaches");
  PortControlFloat("fx.exposure", &g_post.fExposure, 0.1f, 4.0f,
                   "the emitters' light before it is shown through the ACES fit");
  PortControlFloat("fx.view", &g_post.fView, 0.0f, 2.0f,
                   "the camera the emitters are drawn through: 0 the game's, 1 from the side of the attack, 2 "
                   "a soldier's eyes beside it",
                   1.0f);
  PortControlFloat("fx.view.pitch", &g_post.fPitch, 0.0f, 90.0f, "the side camera's look down, in degrees", 1.0f);
  PortControlFloat("fx.view.fov", &g_post.fFov, 30.0f, 120.0f, "the soldier's eyes' field of view across, in degrees",
                   1.0f);
  PortControlFloat("fx.view.eye", &g_post.fEye, 0.0f, 600.0f, "the soldier's eyes' height, in the source's units",
                   10.0f);
  PortControlFloat("fx.view.side", &g_post.fSide, -4000.0f, 4000.0f,
                   "how far the soldier's eyes stand to the enemy's right of the attack's middle (left below 0), "
                   "in the source's units",
                   10.0f);
  PortControlFloat("fx.view.back", &g_post.fBack, -4000.0f, 4000.0f,
                   "how far the soldier's eyes stand past the attack's middle, toward its target, in the source's "
                   "units",
                   10.0f);
  PortControlFloat("fx.persp", &g_post.fPersp, 0.0f, 90.0f,
                   "the game's camera's perspective on the emitters, its field of view in degrees; 0 none", 1.0f);
  PortControlFloat("fx.persp.pitch", &g_post.fPerspPitch, 10.0f, 90.0f,
                   "how far the game's camera looks down for that perspective, in degrees", 1.0f);
}
