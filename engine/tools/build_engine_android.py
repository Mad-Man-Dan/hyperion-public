"""Build Hyperion for Android with the NDK.

    python tools/build_engine_android.py [--sdl] [--libs] [--webrtc] [-j N]

Writes src117/build/android-arm64/: libmain.so, Hyperion as the library an app loads, with
libSDL3.so beside it; Hyperion.aarch64, the same as a program for adb's shell, which the replay
harness runs on a device; and rt_observer.so, the harness's observer. arm64 only, Android 10 on.

It is the Linux build (tools/build_engine_linux.py: the same units, flags and Win32 layer) with the
NDK's clang, run on this machine and not in Docker. The NDK is ANDROID_NDK_HOME's, else the newest
under the Android SDK. The shaders are the Windows build's SPIR-V, so build for Windows first.
"""
import glob
import os
import sys


def ndk():
    named = os.environ.get("ANDROID_NDK_HOME")
    sdk = os.environ.get("ANDROID_HOME") or os.path.join(os.environ.get("LOCALAPPDATA", os.path.expanduser("~")),
                                                         "Android", "Sdk")
    found = [named] if named else sorted(glob.glob(os.path.join(sdk, "ndk", "*")),
                                         key=lambda p: [int(n) for n in os.path.basename(p).split(".") if n.isdigit()])
    if not found or not os.path.isdir(found[-1]):
        sys.exit("[build_engine_android] no NDK: set ANDROID_NDK_HOME, or install one under %s" % sdk)
    return found[-1].replace("\\", "/")


NDK = ndk()
BIN = glob.glob(NDK + "/toolchains/llvm/prebuilt/*/bin")[0]
os.environ["HYPERION_TARGET"] = "android"
os.environ["HYPERION_NDK"] = NDK
os.environ["PATH"] = BIN + os.pathsep + os.environ["PATH"]
if os.name == "nt":
    # paths go into assembler and C sources, where a backslash is an escape
    _join = os.path.join
    os.path.join = lambda *parts: _join(*parts).replace("\\", "/")

import build_engine_linux  # noqa: E402

if __name__ == "__main__":
    build_engine_linux.main()
