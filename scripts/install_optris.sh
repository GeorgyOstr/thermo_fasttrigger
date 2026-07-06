#!/usr/bin/env bash
# Install the Optris SDK for the PI 640 thermal camera and detect the device.
#
# Usage:
#   ./install_optris.sh            # install SDK (auto-picks OTC or legacy) + detect
#   ./install_optris.sh --legacy   # force the legacy libirimager SDK
#   ./install_optris.sh --detect   # skip installation, only detect the camera
#
# Picks the arm64 packages automatically on ARM systems (e.g. NVIDIA Jetson).

set -euo pipefail

OTC_VER="${OTC_VER:-11.3.0}"
LEGACY_VER="${LEGACY_VER:-8.9.3}"
OPTRIS_USB_VID="20b1"

log()  { echo -e "\033[1;34m[optris]\033[0m $*"; }
fail() { echo -e "\033[1;31m[optris] ERROR:\033[0m $*" >&2; exit 1; }

# --- architecture detection -------------------------------------------------
case "$(uname -m)" in
    x86_64)          ARCH=amd64 ;;
    aarch64|arm64)   ARCH=arm64 ;;
    *) fail "unsupported architecture: $(uname -m) (need x86_64 or aarch64)" ;;
esac
log "architecture: $ARCH"

# --- OS version → SDK selection ---------------------------------------------
. /etc/os-release
UBUNTU_VER="${VERSION_ID:-unknown}"
SDK=otc
case "$UBUNTU_VER" in
    22.04|24.04|20.04) SDK=otc ;;
    *)           SDK=legacy
                 log "Ubuntu $UBUNTU_VER has no OTC SDK package, using legacy libirimager" ;;
esac
[[ "${1:-}" == "--legacy" ]] && SDK=legacy

detect_camera() {
    log "looking for Optris camera on USB (vendor id $OPTRIS_USB_VID)..."
    if lsusb -d "${OPTRIS_USB_VID}:" >/dev/null 2>&1; then
        lsusb -d "${OPTRIS_USB_VID}:"
        if command -v otc_find_devices >/dev/null 2>&1; then
            log "devices reported by OTC SDK:"
            otc_find_devices --exit --connection usb || true
        elif command -v ir_find_serial >/dev/null 2>&1; then
            log "serial reported by legacy SDK:"
            ir_find_serial || true
        fi
        log "camera detected OK"
    else
        fail "no Optris device found — check the USB cable and 'lsusb' output"
    fi
}

if [[ "${1:-}" == "--detect" ]]; then
    detect_camera
    exit 0
fi

# --- install ------------------------------------------------------------------
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

if [[ "$SDK" == otc ]]; then
    DEB="otcsdk-${OTC_VER}-ubuntu-${UBUNTU_VER}-${ARCH}.deb"
    URL="https://github.com/Optris/otcsdk_downloads/releases/download/v${OTC_VER}/${DEB}"
    log "downloading OTC SDK ${OTC_VER}: $URL"
    curl -fL -o "$TMP/$DEB" "$URL"
    log "installing $DEB"
    sudo apt install -y "$TMP/$DEB"
    log "NOTE: the OTC SDK fetches the camera's calibration files automatically"
    log "      on first connection (device → filesystem → internet), so connect"
    log "      the camera once with internet access."
else
    DEB="libirimager-${LEGACY_VER}-${ARCH}.deb"
    URL="https://sdk.optris.com/${DEB}"
    log "downloading legacy libirimager ${LEGACY_VER}: $URL"
    sudo apt install -y libusb-1.0-0-dev
    curl -fL -o "$TMP/$DEB" "$URL"
    log "installing $DEB"
    sudo dpkg -i "$TMP/$DEB" || sudo apt install -yf
    log "downloading calibration files (needs internet)"
    sudo ir_download_calibration
fi

detect_camera
log "done. next: ./scripts/install_ximea.sh, then build and run:"
log "  cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j"
log "  ./build/thermo_fasttrigger --config config.yaml"
