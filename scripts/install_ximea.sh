#!/usr/bin/env bash
# Install the XIMEA Linux Software Package (xiAPI) for the MC050MG and detect it.
#
# Usage:
#   ./install_ximea.sh             # install SDK + USB tuning + detect
#   ./install_ximea.sh --detect    # skip installation, only detect the camera
#
# Downloads the ARM package automatically on ARM systems (e.g. NVIDIA Jetson).

set -euo pipefail

XIMEA_USB_VID="20f7"

log()  { echo -e "\033[1;32m[ximea]\033[0m $*"; }
fail() { echo -e "\033[1;31m[ximea] ERROR:\033[0m $*" >&2; exit 1; }

# --- architecture detection -------------------------------------------------
case "$(uname -m)" in
    x86_64)               PKG="ximea_linux_sp.tgz" ;;
    aarch64|arm64|armv7l) PKG="ximea_linux_arm_sp.tgz" ;;
    *) fail "unsupported architecture: $(uname -m)" ;;
esac
URL="https://updates.ximea.com/public/${PKG}"
log "architecture: $(uname -m) → package: $PKG"

detect_camera() {
    log "looking for XIMEA camera on USB (vendor id $XIMEA_USB_VID)..."
    if lsusb -d "${XIMEA_USB_VID}:" >/dev/null 2>&1; then
        lsusb -d "${XIMEA_USB_VID}:"
        # xiCOP (XIMEA Control & Optimization Program) prints camera details
        # and flags common configuration problems, if it is installed.
        for xicop in /opt/XIMEA/bin/xiCOP xiCOP; do
            if command -v "$xicop" >/dev/null 2>&1; then
                log "running xiCOP diagnostics:"
                "$xicop" || true
                break
            fi
        done
        log "camera detected OK"
    else
        fail "no XIMEA device found — check the USB3 cable and 'lsusb' output"
    fi
}

if [[ "${1:-}" == "--detect" ]]; then
    detect_camera
    exit 0
fi

# --- install ------------------------------------------------------------------
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

log "installing build prerequisites"
sudo apt-get install -y build-essential "linux-headers-$(uname -r)" || true

log "downloading $URL"
curl -fL -o "$TMP/$PKG" "$URL"
tar xzf "$TMP/$PKG" -C "$TMP"
log "running XIMEA installer (installs to /opt/XIMEA)"
( cd "$TMP/package" && sudo ./install )

# --- USB tuning: required for high-fps USB3 streaming -------------------------
log "raising usbfs memory limit (required for 1000 fps streaming)"
echo 0 | sudo tee /sys/module/usbcore/parameters/usbfs_memory_mb >/dev/null
if ! grep -qs "usbfs_memory_mb" /etc/rc.local 2>/dev/null; then
    sudo tee /etc/rc.local >/dev/null <<'EOF'
#!/bin/sh
echo 0 > /sys/module/usbcore/parameters/usbfs_memory_mb
exit 0
EOF
    sudo chmod +x /etc/rc.local
    log "persisted usbfs setting in /etc/rc.local"
fi

# --- permissions ---------------------------------------------------------------
if ! id -nG "$USER" | grep -qw plugdev; then
    sudo usermod -aG plugdev "$USER"
    log "added $USER to the plugdev group — log out and back in for it to apply"
fi

detect_camera
log "done. next: build and run:"
log "  cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j"
log "  ./build/thermo_fasttrigger --config config.yaml"
