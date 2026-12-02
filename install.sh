#!/usr/bin/env bash
# Build Sysquill from this folder and install it (Kubuntu / Ubuntu 26.04 or newer).
#
#   ./install.sh               install the build tools that are missing, build, install
#   ./install.sh --skip-deps   don't check the build tools
#   ./install.sh --uninstall   remove Sysquill
#
# Run it as your normal user; it asks for your password (sudo) when it needs to.
set -euo pipefail
cd "$(dirname "$0")"

say() { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
die() { printf '\033[1;31mError:\033[0m %s\n' "$*" >&2; exit 1; }

skip_deps=0
case "${1:-}" in
    "") ;;
    --skip-deps) skip_deps=1 ;;
    --uninstall)
        say "Removing Sysquill"
        sudo apt-get remove -y sysquill
        exit 0
        ;;
    -h|--help)
        sed -n '2,8p' "$0" | sed 's/^# \{0,1\}//'
        exit 0
        ;;
    *) die "unknown option '$1' (try --help)" ;;
esac

[[ $EUID -ne 0 ]] || die "run this as your normal user, not with sudo. It asks for your password when needed."
command -v apt-get >/dev/null && command -v dpkg-query >/dev/null \
    || die "this script needs apt (Kubuntu, Ubuntu, Debian). See 'Building from source' in README.md."

# 1. Build tools
build_deps=(
    build-essential cmake dpkg-dev file
    qt6-base-dev qt6-base-dev-tools
    qt6-declarative-dev qt6-declarative-dev-tools
    qml6-module-qtcore qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-layouts
    qml6-module-qtquick-templates qml6-module-qtquick-window qml6-module-qtqml-workerscript
)
if [[ $skip_deps -eq 0 ]]; then
    missing=()
    for p in "${build_deps[@]}"; do
        dpkg-query -W -f='${Status}' "$p" 2>/dev/null | grep -q "install ok installed" || missing+=("$p")
    done
    if [[ ${#missing[@]} -gt 0 ]]; then
        say "Installing build tools: ${missing[*]}"
        sudo apt-get update
        sudo apt-get install -y "${missing[@]}"
    else
        say "Build tools are already installed"
    fi
fi

# 2. Build the .deb
say "Building Sysquill"
./scripts/build-deb.sh >/dev/null
deb=$(ls -t build/sysquill_*_amd64.deb 2>/dev/null | head -1)
[[ -n "$deb" ]] || die "the build finished but no .deb was found in build/"
say "Built $deb"

# 3. Install it. apt downloads as its own user, which can't read your home
# folder, so hand it a copy in a world-readable temporary folder.
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
chmod 755 "$tmp"
cp "$deb" "$tmp/"
chmod 644 "$tmp/$(basename "$deb")"
say "Installing (apt also installs the Qt packages Sysquill needs)"
sudo apt-get install -y --reinstall "$tmp/$(basename "$deb")"

echo
say "Sysquill is installed. Open it from the application launcher or run: sysquill"
if pgrep -x sysquill >/dev/null; then
    echo "    Sysquill is running right now. Close and reopen it to use the new version."
fi
