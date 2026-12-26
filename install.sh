#!/bin/sh
# Installs aorta from a GitHub Release on macOS (Apple Silicon) or Linux:
#
#   curl -fsSL https://aorta.spiritledsoftware.com/install.sh | sh
#
# Environment variables:
#   AORTA_VERSION   Release tag or version (e.g. v0.1.0 or 0.1.0; default: latest)
#   AORTA_PREFIX    Install prefix for bin/aorta (default: ~/.local)
#   AORTA_BASE_URL  Override release download base URL (requires AORTA_VERSION)
#
# CLI flags:
#   -h, --help            Show this help message and exit
#   --version <version>   Install a specific release version
#   --prefix <dir>        Install into <dir>/bin/aorta
set -eu

repo="spiritledsoftware/aorta"
docs_url="https://aorta.spiritledsoftware.com/docs/getting-started/"
version="${AORTA_VERSION:-latest}"
prefix="${AORTA_PREFIX:-$HOME/.local}"
base_url_override="${AORTA_BASE_URL:-}"
tmp=""

say() {
  printf 'aorta install: %s\n' "$*" >&2
}

die() {
  say "$*"
  exit 1
}

usage() {
  cat <<EOF
Usage: install.sh [OPTIONS]

Install the aorta CLI binary from GitHub Releases (${repo}).

Options:
  -h, --help            Show this help message and exit
  --version <version>   Release tag or semver (e.g. v0.1.0 or 0.1.0)
  --prefix <dir>        Install prefix (binary placed at <dir>/bin/aorta)

Environment variables:
  AORTA_VERSION         Release tag or version (default: latest)
  AORTA_PREFIX          Install prefix (default: \$HOME/.local)
  AORTA_BASE_URL        Override download base URL (requires AORTA_VERSION)

Supported targets:
  aarch64-apple-darwin       macOS (Apple Silicon / arm64)
  x86_64-unknown-linux-gnu   Linux (x86_64)
  aarch64-unknown-linux-gnu  Linux (arm64 / aarch64)
EOF
}

cleanup() {
  if [ -n "$tmp" ]; then
    rm -rf "$tmp"
  fi
}
trap cleanup EXIT INT TERM

while [ $# -gt 0 ]; do
  case "$1" in
  -h | --help)
    usage
    exit 0
    ;;
  --version)
    [ $# -ge 2 ] || die "--version requires an argument"
    version="$2"
    shift 2
    ;;
  --version=*)
    version="${1#--version=}"
    shift
    ;;
  --prefix)
    [ $# -ge 2 ] || die "--prefix requires an argument"
    prefix="$2"
    shift 2
    ;;
  --prefix=*)
    prefix="${1#--prefix=}"
    shift
    ;;
  *)
    die "unknown option: $1 (run with --help for usage)"
    ;;
  esac
done

[ -n "$prefix" ] || die "install prefix cannot be empty"
bin_dir="$prefix/bin"

host_os="$(uname -s)"
host_arch="$(uname -m)"

case "$host_os" in
Darwin)
  case "$host_arch" in
  arm64 | aarch64)
    triple="aarch64-apple-darwin"
    ;;
  x86_64 | amd64)
    die "prebuilt macOS binaries require Apple Silicon (arm64) because Blood v0.0.23 has no Intel macOS toolchain; see $docs_url"
    ;;
  *)
    die "unsupported macOS architecture: $host_arch (supported targets: aarch64-apple-darwin, x86_64-unknown-linux-gnu, aarch64-unknown-linux-gnu; see $docs_url)"
    ;;
  esac
  ;;
Linux)
  case "$host_arch" in
  x86_64 | amd64)
    triple="x86_64-unknown-linux-gnu"
    ;;
  aarch64 | arm64)
    triple="aarch64-unknown-linux-gnu"
    ;;
  *)
    die "unsupported Linux architecture: $host_arch (supported targets: aarch64-apple-darwin, x86_64-unknown-linux-gnu, aarch64-unknown-linux-gnu; see $docs_url)"
    ;;
  esac
  ;;
*)
  die "unsupported OS: $host_os/$host_arch (supported targets: aarch64-apple-darwin, x86_64-unknown-linux-gnu, aarch64-unknown-linux-gnu; see $docs_url)"
  ;;
esac

command -v curl >/dev/null 2>&1 || die "needs curl"
command -v tar >/dev/null 2>&1 || die "needs tar"

if command -v sha256sum >/dev/null 2>&1; then
  calc_sha256() {
    sha256sum "$1" | awk '{ print $1 }'
  }
elif command -v shasum >/dev/null 2>&1; then
  calc_sha256() {
    shasum -a 256 "$1" | awk '{ print $1 }'
  }
else
  die "needs sha256sum or shasum to verify the download"
fi

if [ "$version" = "latest" ]; then
  [ -z "$base_url_override" ] || die "AORTA_VERSION (or --version) must be set when AORTA_BASE_URL is set"
  latest_url="$(curl -fsSLI -o /dev/null -w '%{url_effective}' "https://github.com/$repo/releases/latest")" ||
    die "couldn't resolve latest release tag for $repo"
  version="${latest_url##*/}"
  case "$version" in
  v?*) ;;
  *) die "couldn't resolve a release tag from $latest_url" ;;
  esac
else
  case "$version" in
  "")
    die "version cannot be empty"
    ;;
  v?*)
    ;;
  v)
    die "invalid version: $version"
    ;;
  *)
    version="v$version"
    ;;
  esac
fi

pkg="aorta-${version}-${triple}"
archive="${pkg}.tar.gz"

if [ -n "$base_url_override" ]; then
  base="${base_url_override%/}"
else
  base="https://github.com/$repo/releases/download/$version"
fi

tmp="$(mktemp -d)"

say "downloading $base/$archive"
curl -fsSL --retry 3 -o "$tmp/$archive" "$base/$archive" ||
  die "couldn't download $base/$archive"

want=""
if curl -fsSL --retry 3 -o "$tmp/$archive.sha256" "$base/$archive.sha256" 2>/dev/null; then
  want="$(awk '{ print $1 }' "$tmp/$archive.sha256" | head -n1)"
elif curl -fsSL --retry 3 -o "$tmp/SHA256SUMS" "$base/SHA256SUMS" 2>/dev/null; then
  want="$(awk -v f="$archive" '$2 == f || $2 == ("*" f) || $2 == ("./" f) { print $1 }' "$tmp/SHA256SUMS" | head -n1)"
else
  die "couldn't download checksum ($archive.sha256 or SHA256SUMS) from $base"
fi

want="$(printf '%s\n' "$want" | tr 'A-F' 'a-f')"
case "$want" in
*[!0-9a-f]* | "")
  die "no valid sha256 entry for $archive"
  ;;
esac
if [ "${#want}" -ne 64 ]; then
  die "invalid sha256 length for $archive: $want"
fi

got="$(calc_sha256 "$tmp/$archive" | tr 'A-F' 'a-f')"
if [ "$want" != "$got" ]; then
  die "$archive checksum mismatch: got $got, expected $want"
fi

tar -xzf "$tmp/$archive" -C "$tmp"
unpacked="$tmp/$pkg"
[ -f "$unpacked/bin/aorta" ] || die "$archive does not contain $pkg/bin/aorta"

mkdir -p "$bin_dir"

# Copy to a fresh temp path beside the destination and rename over it so macOS
# does not SIGKILL a signed binary overwritten in place.
install_file() {
  _src="$1"
  _dst="$2"
  _mode="$3"
  _stage="${_dst}.new.$$"
  cp "$_src" "$_stage"
  chmod "$_mode" "$_stage"
  mv -f "$_stage" "$_dst"
}

install_file "$unpacked/bin/aorta" "$bin_dir/aorta" 0755

installed_raw="$("$bin_dir/aorta" --version)" || die "$bin_dir/aorta failed to run"
installed="$(printf '%s\n' "$installed_raw" | sed -n '1p')"
say "installed ${installed} to $bin_dir/aorta"

case ":$PATH:" in
*":$bin_dir:"*) ;;
*)
  say "$bin_dir is not on your PATH; add it to run aorta directly:"
  say "  export PATH=\"$bin_dir:\$PATH\""
  ;;
esac
