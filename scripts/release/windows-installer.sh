#!/usr/bin/env bash
# The per-user Windows installer from the portable zip (build-windows.sh): needs makensis (NSIS).
#   windows-installer.sh dist/AirLink-<version>-windows-x64.zip
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
version="$(cat "$root/VERSION")"
zip="$(realpath "${1:-$root/dist/AirLink-$version-windows-x64.zip}")"
# Absolute: makensis works in the .nsi's folder.
out="$(dirname "$zip")/AirLink-$version-windows-x64-setup.exe"
# Windows 11's new menu signed (the release workflow's windows-shell job puts airlink-shell.msix
# beside the zip): into the zip, so the portable one has it too.
msix="$(dirname "$zip")/airlink-shell.msix"
if [ -f "$msix" ]; then
    python3 - "$zip" "$msix" <<'EOF'
import sys
from zipfile import ZIP_DEFLATED, ZipFile
name = "AirLink/shell/airlink-shell.msix"
with ZipFile(sys.argv[1]) as bundle:
    present = name in bundle.namelist()
if not present:
    with ZipFile(sys.argv[1], "a", ZIP_DEFLATED) as bundle:
        bundle.write(sys.argv[2], name)
EOF
fi
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
python3 -m zipfile -e "$zip" "$stage"
# The certificate's thumbprint (SHA-1 of its DER): the installer looks for it among the trusted ones.
thumb="$(python3 -c 'import hashlib, sys; print(hashlib.sha1(open(sys.argv[1], "rb").read()).hexdigest().upper())' \
         "$stage/AirLink/shell/airlink-sign.cer")"
# (C locale: under a Turkish one makensis lowercases "/IfNDef" with a dotless ı and rejects its own headers)
LC_ALL=C makensis -V2 -DVERSION="$version" -DSOURCE="$stage/AirLink" -DOUTFILE="$out" -DCERT_THUMB="$thumb" \
    "$root/app/packaging/windows/installer.nsi"
ls -la "$out"
