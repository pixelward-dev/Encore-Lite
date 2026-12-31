#!/bin/bash
# SL: build iOS 17.0 compat library from source (docs/IOS17.md) so the
# AssociatedWitness17 fix is actually compiled into the deb.
set -euxo pipefail
df -h .
command -v ipsw || brew install blacktop/tap/ipsw
ipsw version || true
bash scripts/modern/swiftrt/fetch_sources.sh
ipsw_url() {
  python3 - "$1" "$2" <<'PYEOF'
import json, sys, urllib.request
version, build = sys.argv[1], sys.argv[2]
with urllib.request.urlopen('https://api.ipsw.me/v4/device/iPhone15,2?type=ipsw') as r:
    data = json.load(r)
for fw in data['firmwares']:
    if fw['version'] == version and fw['buildid'] == build:
        print(fw['url']); break
else:
    sys.exit(f'no IPSW {version} {build}')
PYEOF
}
URL17="$(ipsw_url 17.0 21A329)"
URL186="$(ipsw_url 18.6 22G86)"
echo "IPSW 17.0: $URL17"
echo "IPSW 18.6: $URL186"
mkdir -p /tmp/dyld17 /tmp/dyld186
ipsw extract --dyld --dyld-arch arm64e --remote -o /tmp/dyld17 "$URL17"
ipsw extract --dyld --dyld-arch arm64e --remote -o /tmp/dyld186 "$URL186"
find /tmp/dyld17 /tmp/dyld186 -maxdepth 4 | head -50
CACHE17="$(dirname "$(find /tmp/dyld17 -name 'dyld_shared_cache_arm64e' | head -1)")"
CACHE186="$(dirname "$(find /tmp/dyld186 -name 'dyld_shared_cache_arm64e' | head -1)")"
test -n "$CACHE17" && test -n "$CACHE186"
ls -lh "$CACHE17" "$CACHE186"
python3 tweak/ios17/reference.py 17.0 "$CACHE17"
python3 tweak/ios17/reference.py 18.6 "$CACHE186"
python3 tweak/ios17/build_compat.py 17.0
ls -lh build/ios17/ref/17.0/compat/EncoreApps17.dylib
shasum -a 256 build/ios17/ref/17.0/compat/EncoreApps17.dylib
strings build/ios17/ref/17.0/compat/EncoreApps17.dylib | grep -E 'encore-witness|unknown requirement' 
