"""Exercise the actual Sparkle signer using a disposable test key and no network."""
import base64
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import xml.etree.ElementTree as ET
import zipfile

root = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("release", root / "tools/publish-macos-release.py")
release = importlib.util.module_from_spec(spec)
spec.loader.exec_module(release)
with tempfile.TemporaryDirectory() as directory:
    folder = Path(directory)
    key = folder / "fixture-key"
    key.write_bytes(base64.b64encode(os.urandom(32)))
    key.chmod(0o600)
    signer = [release.SDK / "sign_update", "--ed-key-file", key]
    archive = folder / "test.zip"
    with zipfile.ZipFile(archive, "w") as z:
        z.writestr("fixture", "test")
    assets = release.signed_assets(archive, "1.2.3", ["arm64", "x86_64"], signer)
    for asset, feed in zip(assets[::2], assets[1::2]):
        item = ET.parse(feed).find("./channel/item")
        enclosure = item.find("enclosure")
        assert item.findtext(f"{{{release.SPARKLE}}}version") == "1.2.3"
        assert enclosure.get("url") == f"https://github.com/Hydrock/Cliptiq/releases/download/v1.2.3/{asset.name}"
        assert int(enclosure.get("length")) == asset.stat().st_size
        signature = enclosure.get(f"{{{release.SPARKLE}}}edSignature")
        feed.write_bytes(feed.read_bytes().replace(b"1.2.3", b"9.9.9"))
        assert subprocess.run([*signer, "--verify", feed], capture_output=True).returncode != 0
    archive.write_bytes(b"modified")
    assert subprocess.run([*signer, "--verify", archive, signature], capture_output=True).returncode != 0
    print("Signed architecture feeds, archive and tamper rejection passed")
