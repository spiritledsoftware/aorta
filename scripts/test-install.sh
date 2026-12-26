#!/bin/sh
# End-to-end tests for install.sh using a local file:// AORTA_BASE_URL.
set -eu

repo_root="$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)"
installer="$repo_root/install.sh"
tmp=""

cleanup() {
  if [ -n "$tmp" ]; then
    rm -rf "$tmp"
  fi
}
trap cleanup EXIT INT TERM

fail() {
  printf 'test-install: FAIL: %s\n' "$*" >&2
  exit 1
}

# 1. POSIX syntax check.
sh -n "$installer" || fail "sh -n failed on install.sh"

# 2. --help check.
help_out="$(sh "$installer" --help)"
printf '%s\n' "$help_out" | grep -Fq "AORTA_VERSION" || fail "--help missing AORTA_VERSION"
printf '%s\n' "$help_out" | grep -Fq "AORTA_PREFIX" || fail "--help missing AORTA_PREFIX"
printf '%s\n' "$help_out" | grep -Fq "AORTA_BASE_URL" || fail "--help missing AORTA_BASE_URL"

# 3. Determine host target triple matching install.sh.
host_os="$(uname -s)"
host_arch="$(uname -m)"
case "$host_os:$host_arch" in
Darwin:arm64 | Darwin:aarch64) triple="aarch64-apple-darwin" ;;
Linux:x86_64 | Linux:amd64) triple="x86_64-unknown-linux-gnu" ;;
Linux:aarch64 | Linux:arm64) triple="aarch64-unknown-linux-gnu" ;;
*) fail "unsupported test host: $host_os/$host_arch" ;;
esac

if command -v sha256sum >/dev/null 2>&1; then
  hash_file() { sha256sum "$1" | awk '{ print $1 }'; }
elif command -v shasum >/dev/null 2>&1; then
  hash_file() { shasum -a 256 "$1" | awk '{ print $1 }'; }
else
  fail "needs sha256sum or shasum"
fi

tmp="$(mktemp -d)"
version="v0.1.0"
pkg="aorta-${version}-${triple}"
archive="${pkg}.tar.gz"

mkdir -p "$tmp/stage/$pkg/bin" "$tmp/dist"
cat <<'EOF' > "$tmp/stage/$pkg/bin/aorta"
#!/bin/sh
if [ "${1:-}" = "--version" ]; then
  printf 'aorta 0.1.0\n'
  exit 0
fi
printf 'args:%s\n' "$*"
EOF
chmod 0755 "$tmp/stage/$pkg/bin/aorta"

COPYFILE_DISABLE=1 tar -czf "$tmp/dist/$archive" -C "$tmp/stage" "$pkg"
good_hash="$(hash_file "$tmp/dist/$archive")"
printf '%s  %s\n' "$good_hash" "$archive" > "$tmp/dist/${archive}.sha256"
printf '%s  %s\n' "$good_hash" "$archive" > "$tmp/dist/SHA256SUMS"

# 4. Happy-path install using .sha256 and bare version (0.1.0 -> v0.1.0).
prefix1="$tmp/prefix1"
AORTA_BASE_URL="file://$tmp/dist" \
AORTA_VERSION="0.1.0" \
AORTA_PREFIX="$prefix1" \
  sh "$installer"

[ -x "$prefix1/bin/aorta" ] || fail "binary not installed to $prefix1/bin/aorta"
ver1="$("$prefix1/bin/aorta" --version)"
[ "$ver1" = "aorta 0.1.0" ] || fail "unexpected version output: $ver1"

# 5. Fallback to SHA256SUMS + CLI flags (--version / --prefix).
rm -f "$tmp/dist/${archive}.sha256"
prefix2="$tmp/prefix2"
AORTA_BASE_URL="file://$tmp/dist" \
  sh "$installer" --version "$version" --prefix "$prefix2"

[ -x "$prefix2/bin/aorta" ] || fail "SHA256SUMS fallback install failed"
ver2="$("$prefix2/bin/aorta" --version)"
[ "$ver2" = "aorta 0.1.0" ] || fail "unexpected version output on fallback: $ver2"

# 6. Checksum mismatch must be rejected cleanly.
bad_hash="0000000000000000000000000000000000000000000000000000000000000000"
printf '%s  %s\n' "$bad_hash" "$archive" > "$tmp/dist/${archive}.sha256"
prefix3="$tmp/prefix3"
if AORTA_BASE_URL="file://$tmp/dist" \
  AORTA_VERSION="$version" \
  AORTA_PREFIX="$prefix3" \
  sh "$installer" 2>"$tmp/mismatch.err"; then
  fail "expected checksum mismatch to fail"
fi
grep -Fq "checksum mismatch" "$tmp/mismatch.err" || fail "missing checksum mismatch error message"
[ ! -e "$prefix3/bin/aorta" ] || fail "binary should not be installed after checksum mismatch"

# 7. AORTA_BASE_URL without AORTA_VERSION must fail cleanly.
if AORTA_BASE_URL="file://$tmp/dist" \
  AORTA_PREFIX="$tmp/prefix4" \
  sh "$installer" 2>"$tmp/nover.err"; then
  fail "expected AORTA_BASE_URL without AORTA_VERSION to fail"
fi
grep -Fq "AORTA_VERSION" "$tmp/nover.err" || fail "missing AORTA_VERSION error message"

printf 'test-install: all checks passed\n'
