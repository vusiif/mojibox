"""Collect the license texts of everything a Windows package contains.

Qt's part is read from the bill of materials (SBOM) of the kit that built the app, so it stays
right after a Qt upgrade. A missing file or text is an error: a package must not go out without it.

Usage: Collect-Licenses.py --vcpkg-share DIR --qt-sbom DIR --out DIR
       Collect-Licenses.py --self-test
"""
import argparse
import json
import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TEXTS = ROOT / "third_party/licenses"

# (file in the package, source inside the repository)
OWN_FILES = [
    ("SarasaFixedSC-OFL.txt", "third_party/SarasaFixedSC/OFL.txt"),
    ("SarasaFixedSC-FONT-NOTICE.md", "third_party/SarasaFixedSC/FONT-NOTICE.md"),
    ("ElaWidgetTools-LICENSE.txt", "third_party/ElaWidgetTools-main/LICENSE"),
    ("FluentIcons-LICENSE.txt", "third_party/FluentIcons/LICENSE"),
    ("base64-LICENSE.txt", "third_party/licenses/base64-LICENSE.txt"),
    ("jieba-LICENSE.txt", "resources/charlm/jieba-LICENSE.txt"),
    ("Word-Model-NOTICE.txt", "resources/charlm/NOTICE.txt"),
    ("Text-Style-Data-LICENSE.txt", "resources/styles/LICENSE.txt"),
    ("Text-Style-Data-NOTICES.txt", "resources/styles/DATA-NOTICES.txt"),
    ("zang-ai-sans-NOTICE.txt", "resources/styles/curation/zang-ai-sans/NOTICE.txt"),
    ("zang-ai-sans-Unicode-LICENSE.txt", "resources/styles/curation/zang-ai-sans/unicode-license.txt"),
]
VCPKG = {"libmupdf": "MuPDF", "jbig2dec": "jbig2dec", "freetype": "FreeType",
         "libjpeg-turbo": "libjpeg-turbo", "openjpeg": "OpenJPEG", "zlib": "zlib"}

# What windeployqt puts into the package, by SBOM package name.
QT_MODULES = {
    "qtbase": ["Core", "Gui", "Widgets", "Network", "Concurrent", "QWindowsIntegrationPlugin", "QICOPlugin",
               "QJpegPlugin", "QGifPlugin", "QTuioTouchPlugin", "QModernWindowsStylePlugin", "QNLMNIPlugin",
               "QSchannelBackendPlugin", "QTlsBackendCertOnlyPlugin"],
    "qtmultimedia": ["Multimedia"],
}
NOT_SHIPPED = {"BundledResonanceAudio"}  # only used by Qt Spatial Audio


def wanted(name, modules):
    base = name.split("_Attribution_")[0]
    return base not in NOT_SHIPPED and (base in modules or base.startswith("Bundled"))


def license_ids(expression):
    words = re.sub(r"[()]", " ", expression).split()
    return [w for w in words if w not in ("AND", "OR", "WITH")]


def qt_notice(sbom_dir):
    parts, ids, extracted = [], set(), {}
    for module, modules in QT_MODULES.items():
        files = [p for p in Path(sbom_dir).glob(f"{module}-*.spdx.json") if "source" not in p.name]
        if len(files) != 1:
            raise SystemExit(f"Expected one SBOM for {module} in {sbom_dir}, found {len(files)}")
        document = json.loads(files[0].read_text(encoding="utf-8"))
        for item in document.get("hasExtractedLicensingInfos", []):
            extracted[item["licenseId"]] = item["extractedText"]
        found = set()
        for package in sorted(document["packages"], key=lambda p: p["name"].lower()):
            name = package["name"]
            if not wanted(name, modules):
                continue
            found.add(name)
            license = package.get("licenseConcluded") or "NOASSERTION"
            if license in ("NOASSERTION", "NONE"):
                license = package.get("licenseDeclared") or license
            if license in ("NOASSERTION", "NONE"):
                raise SystemExit(f"Qt component without a license in the SBOM: {name}")
            # Qt itself is used under the LGPL; the commercial choice does not apply.
            if "LicenseRef-Qt-Commercial" in license:
                license = "LGPL-3.0-only"
            ids.update(license_ids(license))
            label = name.replace("_Attribution_", ": ").replace("Bundled", "")
            parts.append(f"{label}\n  License: {license}\n" + "\n".join(
                "  " + line for line in (package.get("copyrightText") or "").strip().splitlines()) + "\n")
        if missing := set(modules) - found:
            raise SystemExit(f"Not in the {module} SBOM: {', '.join(sorted(missing))}")
    texts = []
    for id in sorted(ids - {"LGPL-3.0-only", "GPL-3.0-only"}):  # these two are files of their own
        text = extracted.get(id)
        if text is None:
            path = TEXTS / f"{id}.txt"
            if not path.is_file():
                raise SystemExit(f"License text missing: {path}\n"
                                 f"Take it from https://github.com/spdx/license-list-data (text/{id}.txt).")
            text = path.read_text(encoding="utf-8")
        texts.append(f"{'=' * 78}\n{id}\n{'=' * 78}\n\n{text.strip()}\n")
    return ("Qt 6 is used under the GNU Lesser General Public License version 3 (LGPL-3.0-only.txt) and is\n"
            "linked dynamically: the Qt6*.dll files and plugins can be replaced with compatible builds.\n"
            "Source code: https://download.qt.io/official_releases/qt/ and https://code.qt.io/\n\n"
            "Components inside the Qt files, from Qt's own bill of materials:\n\n"
            + "\n".join(parts) + "\n\nLicense texts\n\n" + "\n".join(texts))


def collect(vcpkg_share, qt_sbom, out):
    out.mkdir(parents=True, exist_ok=True)
    for name, source in OWN_FILES:
        shutil.copyfile(ROOT / source, out / name)
    for port, title in VCPKG.items():
        shutil.copyfile(Path(vcpkg_share) / port / "copyright", out / f"{title}-LICENSE.txt")
    shutil.copyfile(TEXTS / "LGPL-3.0-only.txt", out / "LGPL-3.0-only.txt")
    (out / "Qt-NOTICES.txt").write_text(qt_notice(qt_sbom), encoding="utf-8")
    shutil.copyfile(TEXTS / "THIRD-PARTY-NOTICES.txt", out / "THIRD-PARTY-NOTICES.txt")
    overview = (out / "THIRD-PARTY-NOTICES.txt").read_text(encoding="utf-8")
    for path in out.iterdir():
        if path.stat().st_size == 0:
            raise SystemExit(f"Empty license file: {path.name}")
        if path.name != "THIRD-PARTY-NOTICES.txt" and path.name not in overview:
            raise SystemExit(f"THIRD-PARTY-NOTICES.txt does not mention {path.name}")


def self_test():
    assert license_ids("(FTL OR GPL-2.0-only) AND Zlib") == ["FTL", "GPL-2.0-only", "Zlib"]
    assert wanted("Core_Attribution_md5", ["Core"]) and wanted("BundledPcre2", [])
    assert not wanted("Sql", ["Core"]) and not wanted("BundledResonanceAudio_Attribution_eigen", [])
    for _, source in OWN_FILES:
        assert (ROOT / source).stat().st_size > 0, source
    print("PASS")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--vcpkg-share", type=Path)
    parser.add_argument("--qt-sbom", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    if not (args.vcpkg_share and args.qt_sbom and args.out):
        parser.error("--vcpkg-share, --qt-sbom and --out are required")
    collect(args.vcpkg_share, args.qt_sbom, args.out)
    print(f"License files: {len(list(args.out.iterdir()))}")


if __name__ == "__main__":
    sys.exit(main())
