#!/bin/sh
# Renders Formula/aorta.rb for spiritledsoftware/homebrew-tap from a release's
# SHA256SUMS file. .github/workflows/homebrew.yml invokes this on every stable
# release and opens + squash-merges a PR in the tap.
#
#   scripts/homebrew-formula.sh VERSION SUMS
set -eu

if [ $# -ne 2 ]; then
  echo "usage: $0 VERSION SUMS" >&2
  exit 2
fi

version="${1#v}"
sums="$2"

if [ -z "$version" ]; then
  echo "$0: VERSION cannot be empty" >&2
  exit 2
fi

if [ ! -f "$sums" ]; then
  echo "$0: checksums file not found: $sums" >&2
  exit 1
fi

base="https://github.com/spiritledsoftware/aorta/releases/download/v$version"

sum() {
  _file="aorta-v$version-$1.tar.gz"
  _s="$(awk -v f="$_file" '$2 == f || $2 == ("*" f) || $2 == ("./" f) { print $1 }' "$sums" | head -n1)"
  case "$_s" in
  *[!0-9a-fA-F]* | "")
    echo "$0: no sha256 for $_file in $sums" >&2
    exit 1
    ;;
  esac
  if [ "${#_s}" -ne 64 ]; then
    echo "$0: invalid sha256 length for $_file in $sums: $_s" >&2
    exit 1
  fi
  printf '%s\n' "$_s" | tr 'A-F' 'a-f'
}

mac_arm="$(sum aarch64-apple-darwin)"
linux_arm="$(sum aarch64-unknown-linux-gnu)"
linux_intel="$(sum x86_64-unknown-linux-gnu)"

cat <<EOF
class Aorta < Formula
  desc "High-performance ECMAScript and TypeScript runtime written in Blood"
  homepage "https://aorta.spiritledsoftware.com"
  license "MIT"

  on_macos do
    depends_on arch: :arm64

    url "$base/aorta-v$version-aarch64-apple-darwin.tar.gz"
    sha256 "$mac_arm"
  end

  on_linux do
    on_arm do
      url "$base/aorta-v$version-aarch64-unknown-linux-gnu.tar.gz"
      sha256 "$linux_arm"
    end

    on_intel do
      url "$base/aorta-v$version-x86_64-unknown-linux-gnu.tar.gz"
      sha256 "$linux_intel"
    end
  end

  def install
    bin.install "bin/aorta"
  end
EOF

cat <<'EOF'

  test do
    assert_match "aorta #{version}", shell_output("#{bin}/aorta --version")
    assert_equal "4\n", shell_output("#{bin}/aorta -e 'console.log(2 + 2)'")
  end
end
EOF
