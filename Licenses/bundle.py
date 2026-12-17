"""Package the same offline license catalog on macOS and Quest."""
import argparse
from pathlib import Path
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
DOCUMENTS = [
    ("NOTICE", "LumenVR · 版权声明"),
    ("LICENSE", "Apache License 2.0"),
    ("THIRD_PARTY_NOTICES.md", "第三方组件与来源"),
    ("Licenses/ATTRIBUTIONS.txt", "上游版权声明"),
    ("Vendor/jsoncpp-LICENSE", "JsonCpp"),
    ("Licenses/jnipp.txt", "jnipp · MIT"),
    ("Vendor/LICENSES/BSL-1.0.txt", "Boost 1.0 · JNI / cereal"),
    ("Licenses/LLVM.txt", "LLVM · Android 运行库"),
    ("Vendor/OpenVR/LICENSE", "Valve OpenVR"),
    ("Licenses/cereal.txt", "cereal"),
    ("Licenses/SPIRV-Cross.txt", "SPIRV-Cross"),
    ("Licenses/SPIRV-Headers.txt", "SPIRV-Headers"),
]


def catalog():
    files = {}
    for path, _ in DOCUMENTS:
        data = (ROOT / path).read_bytes()
        if not data.decode("utf-8").strip():
            raise ValueError(f"Empty license file: {path}")
        files[path] = data
    # Keep relative links in THIRD_PARTY_NOTICES.md valid. These are identical
    # to LICENSE and need only one entry in the Quest reader.
    for path in ("Vendor/OpenXR-LICENSE", "Vendor/MoltenVK/LICENSE"):
        if (ROOT / path).read_bytes() != files["LICENSE"]:
            raise ValueError(f"Review changed upstream license: {path}")
        files[path] = files["LICENSE"]
    files["index.tsv"] = "".join(f"{p}\t{title}\n" for p, title in DOCUMENTS).encode()
    return files


def verify(read):
    for path, data in catalog().items():
        if read(path) != data:
            raise ValueError(f"Wrong packaged license: {path}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", type=Path)
    parser.add_argument("--verify", action="store_true", help="Check an .app or .apk")
    args = parser.parse_args()
    if not args.verify:
        for path, data in catalog().items():
            dest = args.target / path
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
    elif args.target.suffix == ".apk":
        with ZipFile(args.target) as apk:
            verify(lambda p: apk.read("assets/licenses/" + p))
    else:
        verify(lambda p: (args.target / "Contents/Resources/Licenses" / p).read_bytes())
