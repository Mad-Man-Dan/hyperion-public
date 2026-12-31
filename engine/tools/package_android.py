"""Package the Android build as an app: Hyperion.apk.

    python tools/package_android.py [--release] [--install] [--serial <device>]

After tools/build_engine_android.py. The app (engine/android/) is SDL's activity with Hyperion's
libraries, and what Hyperion brings (mods, game types, HUDs, planets, web pages, maps) in one zip that
the first start of a build unpacks. No Gradle: the Android SDK's own tools and the JDK's javac, with
SDL's Java from its source. Signed with this machine's debug key, so it is a build for the user's own
devices, debuggable, with what is not ready for players (package.py's NOT_READY_MODES) in it. With
--release it is the app players get: not debuggable, without those, and signed with the release key
(tools/android_key.py). Android takes one for the other only after the first is removed, with its data.
Nothing of Blizzard's goes in: the player's files go in the app's StarCraft folder.

Writes testrun/share/android/Hyperion.apk, or Hyperion-<version>-android-arm64.apk for a
release. --install puts it on the one device named, or the only one connected, keeping the app's data.
"""
import argparse
import glob
import io
import os
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import android_key as key  # noqa: E402
import package as pk  # noqa: E402

ENGINE = pk.ENGINE
BUILT = ENGINE / "src117" / "build" / "android-arm64"
APP = ENGINE / "android"
SDL_JAVA = ENGINE / "third_party" / "SDL3-3.4.16-src" / "android-project" / "app" / "src" / "main" / "java"
SDK = Path(os.environ.get("ANDROID_HOME") or Path(os.environ.get("LOCALAPPDATA", Path.home())) / "Android" / "Sdk")
OUT = ENGINE / "testrun" / "share" / "android"
MIN_SDK, TARGET_SDK = 29, 35
APP_ID = "dev.hyperionhq.hyperion"


def newest(pattern: str) -> Path:
    found = sorted(SDK.glob(pattern), key=lambda p: [int(n) for n in re.findall(r"\d+", p.name)])
    if not found:
        sys.exit(f"no {pattern} in {SDK}")
    return found[-1]


def run(*cmd, **kw):
    r = subprocess.run([str(c) for c in cmd], **kw)
    if r.returncode:
        sys.exit(f"[package_android] {Path(str(cmd[0])).name} failed")
    return r


def sdl_java(to: Path) -> None:
    """SDL's Java, with the game's thread given the stack a program's own has: Java's threads have about
    1 MB."""
    shutil.copytree(SDL_JAVA, to, dirs_exist_ok=True)
    f = to / "org" / "libsdl" / "app" / "SDLActivity.java"
    text = f.read_text(encoding="utf-8")
    plain = 'new Thread(new SDLMain(), "SDLThread")'
    if text.count(plain) != 1:
        sys.exit("[package_android] SDLActivity.java does not start its thread as expected")
    f.write_text(text.replace(plain, 'new Thread(null, new SDLMain(), "SDLThread", 16 << 20)'), encoding="utf-8")


def icons(res: Path) -> None:
    from PIL import Image
    picture = Image.open(ENGINE / "hyperion" / "hyperion.ico").convert("RGBA")
    for name, side in (("mdpi", 48), ("hdpi", 72), ("xhdpi", 96), ("xxhdpi", 144), ("xxxhdpi", 192)):
        folder = res / f"mipmap-{name}"
        folder.mkdir(parents=True, exist_ok=True)
        picture.resize((side, side), Image.LANCZOS).save(folder / "ic_launcher.png")


def data_zip(own: bool) -> bytes:
    """What Hyperion brings, as the other packages have it in Data/."""
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for f in pk.shipped_mod_files(own=own):
            z.write(f, "Data/" + f.relative_to(ENGINE).as_posix())
        for root in (pk.WEB, pk.HUDS, pk.PLANETS):
            for f in sorted(root.rglob("*")):
                if f.is_file():
                    z.write(f, f"Data/{root.name}/" + f.relative_to(root).as_posix())
        for f in pk.WEB_PROGRAM:
            if f.is_file():
                z.write(f, "Data/web/play/" + f.name)
        for m in pk.shipped_maps():
            z.write(m, "Data/maps/Hyperion/" + ("Experimental/" if pk.experimental(m) else "") + m.name)
        z.writestr("docs/licenses/fonts.txt", pk.font_licenses())
    return out.getvalue()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--install", action="store_true", help="put it on a device over adb")
    ap.add_argument("--release", action="store_true", help="the app for players, signed with the release key")
    ap.add_argument("--serial", help="the device, as adb devices lists it")
    args = ap.parse_args()
    if args.release and not (key.STORE.is_file() and key.PASSWORD.is_file()):
        sys.exit(f"no release key in {key.FOLDER} (python tools/android_key.py)")
    for lib in ("libmain.so", "libSDL3.so"):
        if not (BUILT / lib).is_file():
            sys.exit(f"missing {BUILT / lib} (python tools/build_engine_android.py)")
    tools, jar = newest("build-tools/*"), newest("platforms/android-*") / "android.jar"
    ndk = Path(os.environ.get("ANDROID_NDK_HOME") or newest("ndk/*"))
    strip = glob.glob(str(ndk / "toolchains" / "llvm" / "prebuilt" / "*" / "bin" / "llvm-strip*"))[0]
    bat = ".bat" if os.name == "nt" else ""

    text = (BUILT / "build_id.h").read_text()
    number = int(re.search(r"HYPERION_BUILD_NUMBER (\d+)", text).group(1))
    commit = re.search(r'HYPERION_COMMIT "([^"]*)"', text).group(1)
    ver = pk.version()

    work = OUT / "work"
    shutil.rmtree(work, ignore_errors=True)
    java, classes, res, lib = work / "java", work / "classes", work / "res", work / "lib" / "arm64-v8a"
    for d in (classes, lib):
        d.mkdir(parents=True)
    sdl_java(java)
    shutil.copytree(APP / "java", java, dirs_exist_ok=True)
    shutil.copytree(APP / "res", res)
    icons(res)

    run(tools / "aapt2", "compile", "--dir", res, "-o", work / "res.zip")
    base = work / "base.apk"
    run(tools / "aapt2", "link", "-o", base, "-I", jar, "--manifest", APP / "AndroidManifest.xml",
        "--min-sdk-version", MIN_SDK, "--target-sdk-version", TARGET_SDK, "--version-code", number,
        "--version-name", ver if args.release else f"{ver} ({commit})",
        *([] if args.release else ["--debug-mode"]), "--java", java, work / "res.zip")
    run("javac", "-nowarn", "-Xlint:-options", "--release", "11", "-encoding", "UTF-8", "-classpath", jar, "-d", classes,
        *sorted(java.rglob("*.java")))
    run(tools / f"d8{bat}", "--min-api", MIN_SDK, "--lib", jar, "--output", work, *sorted(classes.rglob("*.class")))
    for name in ("libmain.so", "libSDL3.so"):
        run(strip, "--strip-unneeded", "-o", lib / name, BUILT / name)

    data = data_zip(own=not args.release)
    mark = f"{ver} build {number} {commit} {len(data)} {pk.hashlib.sha1(data).hexdigest()}\n"
    with zipfile.ZipFile(base, "a", zipfile.ZIP_DEFLATED) as z:
        z.write(work / "classes.dex", "classes.dex")
        z.writestr("assets/build.txt", mark)
        # stored: the zip inside is packed already, and Android maps the libraries from the app's file
        z.writestr(zipfile.ZipInfo("assets/data.zip"), data, zipfile.ZIP_STORED)
        for name in ("libmain.so", "libSDL3.so"):
            z.write(lib / name, f"lib/arm64-v8a/{name}", zipfile.ZIP_STORED)
    apk = OUT / (f"Hyperion-{ver}-android-arm64.apk" if args.release else "Hyperion.apk")
    run(tools / "zipalign", "-f", "-P", "16", "4", base, work / "aligned.apk")
    signer = ["--ks", key.STORE, "--ks-key-alias", key.ALIAS, "--ks-pass", f"file:{key.PASSWORD}"] if args.release else \
        ["--ks", Path.home() / ".android" / "debug.keystore", "--ks-pass", "pass:android"]
    run(tools / f"apksigner{bat}", "sign", *signer, "--out", apk, work / "aligned.apk")
    run(tools / f"apksigner{bat}", "verify", apk)
    shutil.rmtree(work)
    pk.keep_symbols(ver, release=args.release, program=BUILT / "Hyperion.aarch64")
    print(f"{apk}  ({apk.stat().st_size:,} bytes), {APP_ID} {ver} build {number} {commit}")
    if args.install:
        adb = [str(SDK / "platform-tools" / "adb")] + (["-s", args.serial] if args.serial else [])
        run(*adb, "install", "-r", apk)
    return 0


if __name__ == "__main__":
    sys.exit(main())
