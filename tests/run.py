"""Build and test GhostRun from a VS 2022 x86 Native Tools prompt."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
SA = ROOT / "games" / "gta-sa"
VC = ROOT / "games" / "gta-vc"
BM = ROOT / "games" / "hitman-bm"
HL = ROOT / "games" / "half-life"
FLAGS = ["cl", "/nologo", "/std:c++17", "/EHsc", "/W4", "/utf-8"]


def run(*args, cwd=ROOT):
    subprocess.run(args, cwd=cwd, check=True)


def test_core():
    # Keep game headers out of the include path and the source directory.
    with tempfile.TemporaryDirectory(dir=BUILD) as folder:
        isolated = Path(folder)
        shutil.copytree(ROOT / "core", isolated / "core")
        shutil.copyfile(ROOT / "tests/CoreTests.cpp", isolated / "CoreTests.cpp")
        run(*FLAGS, "/I.", "CoreTests.cpp", cwd=isolated)
        run(isolated / "CoreTests.exe", cwd=isolated)


def test_sa():
    run("msbuild", "GhostRunSA.vcxproj", "/p:Configuration=Release",
        "/p:Platform=Win32", "/verbosity:minimal")
    for test in ("Tests", "HudTests", "GridTests", "RelayTests"):
        link = []
        if test == "GridTests":
            link = ["/link", "/BASE:0x400000", "/DYNAMICBASE:NO", "user32.lib"]
        run(*FLAGS, f"/I{ROOT}", f"/I{SA}", ROOT / f"tests/gta-sa/{test}.cpp", *link, cwd=BUILD)
        if test != "RelayTests":
            run(BUILD / f"{test}.exe", cwd=BUILD)
    run(sys.executable, "tools/relay/test_relay.py")
    run(sys.executable, "tools/relay/relay_e2e.py")
    run(sys.executable, "test_pack.py")
    run(sys.executable, "test_package.py")


def test_vc(exe):
    run("msbuild", "GhostRunVC.vcxproj", "/p:Configuration=Release",
        "/p:Platform=Win32", "/verbosity:minimal")
    run(*FLAGS, f"/I{ROOT}", f"/I{VC}", ROOT / "tests/gta-vc/Tests.cpp", "/Fe:VcTests.exe", cwd=BUILD)
    run(BUILD / "VcTests.exe", *([exe] if exe else []), cwd=BUILD)


def test_bm(image, level):
    run("msbuild", "GhostRunBM.vcxproj", "/p:Configuration=Release",
        "/p:Platform=Win32", "/verbosity:minimal")
    run(*FLAGS, f"/I{ROOT}", f"/I{BM}", ROOT / "tests/hitman-bm/Tests.cpp", "/Fe:BmTests.exe",
        "/Fo:BmTests.obj", cwd=BUILD)
    run(BUILD / "BmTests.exe", BUILD / "Release/hitman-bm/dinput8.dll",
        *(["--image", Path(image).resolve()] if image else []),
        *(["--level", Path(level).resolve()] if level else []), cwd=BUILD)


def test_hl(client):
    run("msbuild", "GhostRunHL.vcxproj", "/p:Configuration=Release",
        "/p:Platform=Win32", "/verbosity:minimal")
    run(*FLAGS, f"/I{ROOT}", f"/I{HL}", ROOT / "tests/half-life/Tests.cpp", "/Fe:HlTests.exe",
        "/Fo:HlTests.obj", cwd=BUILD)
    run(BUILD / "HlTests.exe", *([Path(client).resolve()] if client else []), cwd=BUILD)
    run(*FLAGS, f"/I{ROOT}", f"/I{HL}", ROOT / "tests/half-life/LiveTests.cpp", "/Fe:LiveTests.exe",
        "/Fo:LiveTests.obj", cwd=BUILD)
    run(BUILD / "LiveTests.exe", cwd=BUILD)
    run(sys.executable, "tools/relay/test_relay.py")
    run(sys.executable, "tools/relay/topics_e2e.py")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--core", action="store_true", help="Run just the isolated core tests")
    parser.add_argument("--vc", action="store_true", help="Run the core and Vice City tests")
    parser.add_argument("--vc-exe", help="Japanese gta-vc.exe to check the hook addresses against")
    parser.add_argument("--bm", action="store_true", help="Run the core and Hitman: Blood Money tests")
    parser.add_argument("--bm-image", help="Unpacked Steam image to check the Blood Money signatures against")
    parser.add_argument("--bm-level", help="Unpacked level files, without extension, to draw 47's real model from")
    parser.add_argument("--hl", action="store_true", help="Run the core and Half-Life tests")
    parser.add_argument("--hl-client", help="valve_WON client.dll to check the hook against")
    args = parser.parse_args()
    BUILD.mkdir(exist_ok=True)
    test_core()
    if args.hl:
        test_hl(args.hl_client)
        raise SystemExit
    if args.bm:
        test_bm(args.bm_image, args.bm_level)
        raise SystemExit
    if not args.core:
        test_vc(args.vc_exe)
    if not args.core and not args.vc:
        test_bm(args.bm_image, args.bm_level)
        test_hl(args.hl_client)
        for pack in ("V1.grpack", "SideMissions.grpack", "RaceStarts.grpack"):
            if not (BUILD / pack).is_file():
                raise SystemExit(f"Full SA tests need the release {pack} in build/. See README.md.")
        test_sa()
