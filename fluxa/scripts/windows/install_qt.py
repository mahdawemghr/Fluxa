# SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
"""Download Qt packages from the official download.qt.io repo, verify SHA-256, extract with 7z."""
import hashlib, os, subprocess, sys, urllib.request
import xml.etree.ElementTree as ET

ROOT = "https://download.qt.io/online/qtsdkrepository/windows_x86"
CACHE = os.path.expanduser(r"~\fluxa-tools\qt-cache")
DEST = r"C:\Qt"
SEVENZ = "7z"

JOBS = [
    (f"{ROOT}/desktop/qt6_6121/qt6_6121_msvc2022_64", [
        "qt.qt6.6121.win64_msvc2022_64",
        "qt.qt6.6121.addons.qtpositioning.win64_msvc2022_64",
        "qt.qt6.6121.addons.qtwebchannel.win64_msvc2022_64",
        "qt.qt6.6121.addons.qtwebsockets.win64_msvc2022_64",
        "qt.qt6.6121.addons.qtserialport.win64_msvc2022_64",
    ]),
    (f"{ROOT}/extensions/qtwebengine/6121/61400/msvc2022_64", [
        "extensions.qtwebengine.6121.61400.win64_msvc2022_64",
    ]),
]


def get(url):
    with urllib.request.urlopen(url, timeout=60) as r:
        return r.read()


def download(url, path):
    if os.path.exists(path):
        return
    tmp = path + ".part"
    with urllib.request.urlopen(url, timeout=60) as r, open(tmp, "wb") as f:
        while chunk := r.read(1 << 20):
            f.write(chunk)
    os.replace(tmp, path)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while chunk := f.read(1 << 20):
            h.update(chunk)
    return h.hexdigest()


os.makedirs(CACHE, exist_ok=True)
os.makedirs(DEST, exist_ok=True)

for repo, names in JOBS:
    root = ET.fromstring(get(f"{repo}/Updates.xml"))
    pk = {p.findtext("Name"): p for p in root.iter("PackageUpdate")}
    for name in names:
        p = pk[name]
        version = p.findtext("Version")
        archives = [a.strip() for a in (p.findtext("DownloadableArchives") or "").split(",") if a.strip()]
        print(f"== {name} {version}: {len(archives)} archives", flush=True)
        for a in archives:
            url = f"{repo}/{name}/{version}{a}"
            path = os.path.join(CACHE, f"{name}__{a}")
            expected = get(url + ".sha256").decode().split()[0].lower()
            if os.path.exists(path) and sha256(path) != expected:
                os.remove(path)
            download(url, path)
            actual = sha256(path)
            if actual != expected:
                sys.exit(f"CHECKSUM MISMATCH for {a}: {actual} != {expected}")
            print(f"   ok {a} (sha256 verified), extracting", flush=True)
            subprocess.run([SEVENZ, "x", path, f"-o{DEST}", "-y", "-bso0", "-bsp0"], check=True)
print("DONE", flush=True)
