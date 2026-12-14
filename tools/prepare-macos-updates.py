"""Build the pinned Sparkle framework and release signing tools for this Mac."""
import hashlib
import os
from pathlib import Path
import platform
import subprocess
import sys
import tarfile
import urllib.request

root = Path(__file__).resolve().parents[1]
out = root / 'out'
out.mkdir(exist_ok=True)
archive = out / 'cliptiq-sparkle.tar.gz'
source = out / 'Sparkle-2.10.0'
derived = out / 'update-sdk'
products = derived / 'Build/Products/Release'
digest = 'cf43af1f26a921a8dc0be80834b9c3038bea5fd645708d26375126cbc57c316b'
if not archive.exists():
    urllib.request.urlretrieve('https://codeload.github.com/sparkle-project/Sparkle/tar.gz/refs/tags/2.10.0', archive)
if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
    sys.exit('Unexpected Sparkle archive digest')
with tarfile.open(archive) as contents:
    contents.extractall(out, filter='data')
patched = subprocess.check_output([sys.executable, root / 'packaging/updates/patch_sparkle.py', source], text=True).strip()
os.environ.setdefault('DEVELOPER_DIR', '/Applications/Xcode.app/Contents/Developer')
for scheme in ('Sparkle', 'generate_keys', 'sign_update'):
    subprocess.run(['xcodebuild', '-project', source / 'Sparkle.xcodeproj', '-scheme', scheme,
                    '-configuration', 'Release', '-derivedDataPath', derived, '-arch', platform.machine(),
                    '-onlyUsePackageVersionsFromResolvedFile', 'CODE_SIGNING_ALLOWED=NO', 'CODE_SIGN_IDENTITY=',
                    'DEVELOPMENT_TEAM=', 'build'], check=True)
(products / 'Sparkle.framework.cliptiq-byte-bounds').write_text(f'{digest}\n{patched}\n')
