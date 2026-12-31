"""Make the key Hyperion's released Android app is signed with, once.

    python tools/android_key.py

Android updates an app only from one signed with the same key, so this key is for every release and
a lost one cannot be made again. It goes in .hyperion-android in your own user folder, outside the
repository, with a long random password in a file beside it: hyperion-release.keystore and
password.txt. Neither is shown. Keep a copy of the folder somewhere safe, and give it to nobody.
HYPERION_ANDROID_KEY names another folder. package_android.py --release signs with it.
"""
import glob
import os
import secrets
import shutil
import subprocess
import sys
from pathlib import Path

FOLDER = Path(os.environ.get("HYPERION_ANDROID_KEY") or Path.home() / ".hyperion-android")
STORE, PASSWORD = FOLDER / "hyperion-release.keystore", FOLDER / "password.txt"
ALIAS = "hyperion"


def keytool() -> str:
    names = [shutil.which("keytool")]
    if os.environ.get("JAVA_HOME"):
        names.append(str(Path(os.environ["JAVA_HOME"]) / "bin" / "keytool"))
    names += sorted(glob.glob("C:/Program Files/Java/*/bin/keytool.exe"), reverse=True)
    for n in names:
        if n and (Path(n).is_file() or Path(n + ".exe").is_file()):
            return n
    sys.exit("no keytool: it comes with a JDK; set JAVA_HOME to one")


def main() -> int:
    if STORE.exists() or PASSWORD.exists():
        sys.exit(f"there is a key in {FOLDER} already; it is never made again")
    tool = keytool()
    FOLDER.mkdir(parents=True, exist_ok=True)
    PASSWORD.write_text(secrets.token_urlsafe(32), encoding="ascii")
    r = subprocess.run([tool, "-genkeypair", "-keystore", str(STORE), "-storetype", "PKCS12", "-alias", ALIAS,
                        "-keyalg", "RSA", "-keysize", "4096", "-validity", "18250", "-dname", "CN=Hyperion",
                        "-storepass:file", str(PASSWORD)])
    if r.returncode or not STORE.is_file():
        PASSWORD.unlink()
        sys.exit("keytool made no key")
    print(f"the release key is in {FOLDER}. Copy that folder somewhere safe: without it no released app can be updated.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
