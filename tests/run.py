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
III = ROOT / "games" / "gta-3"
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


def test_iii(exe, packs):
    run("msbuild", "GhostRunIII.vcxproj", "/p:Configuration=Release",
        "/p:Platform=Win32", "/verbosity:minimal")
    run(*FLAGS, f"/I{ROOT}", f"/I{III}", ROOT / "tests/gta-3/Tests.cpp", "/Fe:IIItests.exe", cwd=BUILD)
    with tempfile.TemporaryDirectory(dir=BUILD) as folder:
        run(BUILD / "IIItests.exe", exe.resolve() if exe else "",
            packs.resolve() if packs else "", cwd=folder)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--core", action="store_true", help="Run just the isolated core tests")
    parser.add_argument("--vc", action="store_true", help="Run the core and Vice City tests")
    parser.add_argument("--vc-exe", help="Japanese gta-vc.exe to check the hook addresses against")
    parser.add_argument("--iii", action="store_true", help="Run the core and GTA III tests")
    parser.add_argument("--iii-exe", type=Path, help="Local gta3.exe to check hook addresses against")
    parser.add_argument("--iii-packs", type=Path, help="Folder containing both GTA III practice packs")
    args = parser.parse_args()
    BUILD.mkdir(exist_ok=True)
    test_core()
    if not args.core and (args.vc or not args.iii):
        test_vc(args.vc_exe)
    if not args.core and (args.iii or not args.vc):
        test_iii(args.iii_exe, args.iii_packs)
    if not args.core and not args.vc and not args.iii:
        if not (BUILD / "V1.grpack").is_file():
            raise SystemExit("Full SA tests need the release V1.grpack in build/. See README.md.")
        test_sa()
