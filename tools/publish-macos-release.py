"""Publish a verified, notarized Cliptiq.app to GitHub Releases."""
import argparse
import os
import pathlib
import plistlib
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parents[1]
REPO = "Hydrock/Cliptiq"


SDK = ROOT / "out/update-sdk/Build/Products/Release"
ACCOUNT = "io.github.hydrock.Cliptiq.updates"
SPARKLE = "http://www.andymatuschak.org/xml-namespaces/sparkle"


def signed_assets(archive, version, archs, signer):
    """Verify both signatures locally before making any release visible."""
    length = archive.stat().st_size
    if not 0 < length <= 5 * 1024 * 1024:
        raise ValueError("Update exceeds the 5 MiB download limit")
    signature = subprocess.check_output([*signer, "-p", archive], text=True).strip()
    subprocess.run([*signer, "--verify", archive, signature], check=True)
    ET.register_namespace("sparkle", SPARKLE)
    assets = []
    for arch in archs:
        if arch not in ("arm64", "x86_64"):
            raise ValueError("Unsupported architecture")
        asset = archive.with_name(f"Cliptiq-{version}-macOS-{arch}.zip")
        os.link(archive, asset)
        feed = archive.with_name(f"appcast-{arch}.xml")
        rss = ET.Element("rss", version="2.0")
        channel = ET.SubElement(rss, "channel")
        ET.SubElement(channel, "title").text = "Cliptiq"
        item = ET.SubElement(channel, "item")
        ET.SubElement(item, "title").text = f"Cliptiq {version}"
        ET.SubElement(item, f"{{{SPARKLE}}}version").text = version
        url = f"https://github.com/{REPO}/releases/download/v{version}/{asset.name}"
        enclosure = ET.SubElement(item, "enclosure", url=url, length=str(length), type="application/zip")
        enclosure.set(f"{{{SPARKLE}}}edSignature", signature)
        ET.ElementTree(rss).write(feed, encoding="utf-8", xml_declaration=True)
        subprocess.run([*signer, "-p", feed], check=True)
        subprocess.run([*signer, "--verify", feed], check=True)
        assets.extend((asset, feed))
    return assets


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=pathlib.Path)
    parser.add_argument("--publish", action="store_true", help="Create a public release after verification")
    args = parser.parse_args()
    app = args.app.resolve()
    if app.name != "Cliptiq.app" or not app.is_dir():
        parser.error("Expected Cliptiq.app")
    version = re.search(r"project\(Cliptiq VERSION (\d+\.\d+\.\d+) ", (ROOT / "CMakeLists.txt").read_text())[1]
    tag = "v" + version
    with tempfile.TemporaryDirectory() as folder:
        staged = pathlib.Path(folder) / app.name
        subprocess.run(["ditto", app, staged], check=True)
        info = plistlib.loads((staged / "Contents/Info.plist").read_bytes())
        if (info.get("CFBundleIdentifier") != "io.github.hydrock.Cliptiq" or
                info.get("CFBundleShortVersionString") != version or info.get("CFBundleVersion") != version):
            parser.error("Bundle identity or version differs from Cliptiq " + version)
        subprocess.run([sys.executable, ROOT / "tools/verify-release.py", "--checklist",
                        ROOT / "docs/support/release-checklist.json", "--artifact", staged], check=True)
        archs = subprocess.check_output(["lipo", "-archs", staged / "Contents/MacOS/Cliptiq"], text=True).split()
        public = subprocess.check_output([SDK / "generate_keys", "--account", ACCOUNT, "-p"], text=True).strip()
        if (not public or info.get("SUPublicEDKey") != public or not info.get("SURequireSignedFeed")
                or not info.get("SUVerifyUpdateBeforeExtraction")
                or not (staged / "Contents/Frameworks/Sparkle.framework/Sparkle").is_file()):
            parser.error("Missing Sparkle installation or mismatched signing key")
        archive = staged.parent / "payload.zip"
        subprocess.run(["ditto", "-c", "-k", "--keepParent", staged, archive], check=True)
        assets = signed_assets(archive, version, archs, [SDK / "sign_update", "--account", ACCOUNT])
        if args.publish:
            subprocess.run(["gh", "release", "create", tag, *assets, "--repo", REPO, "--verify-tag",
                            "--title", "Cliptiq " + version, "--generate-notes"], check=True)
        else:
            print("Verified", [a.name for a in assets], "for", tag, "without publishing")


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        sys.exit(error.returncode)
