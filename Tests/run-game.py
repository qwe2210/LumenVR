"""Launch a trusted Mac OpenXR or OpenVR application with the Lumen loopback test."""
from pathlib import Path
import argparse
import os
import plistlib
import subprocess
import sys

def executable(target):
    path = target.expanduser().resolve(strict=True)
    if path.is_dir() and path.suffix.lower() == ".app":
        with (path / "Contents" / "Info.plist").open("rb") as file:
            name = plistlib.load(file)["CFBundleExecutable"]
        if not name or Path(name).name != name or name in (".",".."):
            raise ValueError("Invalid CFBundleExecutable")
        path = path / "Contents" / "MacOS" / name
    if not path.is_file() or not os.access(path, os.X_OK):
        raise ValueError("Expected a Mac .app or an executable file")
    return path

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path, help="trusted .app or executable path")
    parser.add_argument("--width", type=int, default=1536,
                        choices=[1024,1280,1536,1920,1832,2064], help="per-eye width")
    parser.add_argument("--save", type=Path, help="new file for the raw video elementary stream")
    parser.add_argument("--intel", action="store_true", help="select x86_64 on a universal app")
    parser.add_argument("--xr-only", action="store_true", help="omit Lumen's OpenVR override")
    args = parser.parse_args()
    tests = Path(__file__).resolve().parent
    try:
        binary = executable(args.game)
    except (OSError, KeyError, ValueError, plistlib.InvalidFileException) as exc:
        parser.error(str(exc))
    width = args.width
    height = {1832:1920,2064:2208}.get(width,width)
    env = dict(os.environ, LUMEN_ASYMMETRIC="1", LUMEN_TEST_SHUTDOWN="1",
               LUMEN_EYE_PX=str(width), LUMEN_EYE_HEIGHT=str(height),
               LUMEN_APP_PATH=str(Path(os.environ.get("LUMEN_OUTPUT", tests.parent / "build")).resolve() / "Lumen.app"))
    for name in ("LUMEN_SOUND","LUMEN_RECORD_PACKETS","LUMEN_FD"):
        env.pop(name, None)
    if not args.xr_only:
        env["LUMEN_OPENVR_ROOT"]=str(Path(env["LUMEN_APP_PATH"])/"Contents/Frameworks/OpenVR")
    if args.intel: env["LUMEN_FORCE_INTEL"]="1"
    print(f"Testing {binary} at {width} x {height} per eye", flush=True)
    if args.save:
        clip = args.save.expanduser().resolve()
        try:
            clip.touch(exist_ok=False)
        except OSError as e:
            parser.error(str(e))
    else:
        clip = Path(os.devnull)
    try:
        subprocess.run([sys.executable, str(tests / "smoke.py"), str(clip), str(binary)],
                       cwd=binary.parent, env=env, check=True)
    except subprocess.CalledProcessError:
        print("Loopback failed. Any saved recording may be incomplete.", file=sys.stderr)
        return 1
    print("Received 100 frames. Session closed cleanly.")
    if args.save:
        print(f"Video saved to {clip}")
    return 0

if __name__ == "__main__":
    sys.exit(main())
