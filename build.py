"""Builds the Windows release into build/ and zips it. Needs: pip install ziglang pillow"""
import pathlib, shutil, subprocess, sys

root = pathlib.Path(__file__).resolve().parent
out = root / "build" / "MantisVRMotionCancellation"
shutil.rmtree(root / "build", ignore_errors=True)
shutil.copytree(root / "package", out)

zig = [sys.executable, "-m", "ziglang"]
subprocess.check_call([sys.executable, str(root / "assets" / "make_logo.py")], cwd=root)
subprocess.check_call(zig + ["rc", "app.rc", "app.res"], cwd=root / "assets")

flags = ["c++", "-target", "x86_64-windows-gnu", "-std=c++17", "-O2", "-s", "-Isrc"]
common = ["-ldinput8", "-ldxguid", "-luser32", "-ladvapi32"]

def compile(args, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    subprocess.check_call(zig + flags + args + ["-o", str(target)] + common, cwd=root)

compile(["-shared", "-Isrc/include", "src/layer.cpp"], out / "openxr" / "MantisHT.dll")
compile(["-shared", "-Isrc/openvr", "src/driver.cpp"], out / "steamvr" / "mantis_ht" / "bin" / "win64" / "driver_mantis_ht.dll")
compile(["src/app.cpp", "assets/app.res", "-Wl,--subsystem,windows", "-lgdiplus", "-lgdi32", "-lshell32", "-lole32", "-lcomdlg32", "-lwinhttp"],
        out / "MantisVRMotionCancellation.exe")

for junk in list(out.rglob("*.pdb")) + list(out.rglob("*.lib")):
    junk.unlink()
shutil.make_archive(str(root / "build" / "MantisVRMotionCancellation-v1.2"), "zip", out)
print("Done:", root / "build")
