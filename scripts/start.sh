#!/bin/sh
# start.sh - launch kobocal from NickelMenu on a Kobo.
# POSIX sh, busybox only, LF line endings.
# Adapted from KOReader's platform/kobo/koreader.sh.

ROOT=/mnt/onboard/.adds/kobocal
LOG=$ROOT/launch.log

log() {
    echo "$(date '+%Y-%m-%d %H:%M:%S') $*" >> "$LOG" 2>/dev/null
}

# 1. Single instance.
if pidof kobocal >/dev/null 2>&1 || pidof -x kobocal >/dev/null 2>&1; then
    exit 0
fi

log "start.sh begin"

# 2. Harvest the environment while Nickel is still alive.
field() {
    # field <file> <KEY> -> first matching value
    tr '\0' '\n' < "$1" 2>/dev/null | sed -n "s/^$2=//p" | head -n 1
}

NICKEL_PID=$(pidof -s nickel 2>/dev/null)
if [ -n "$NICKEL_PID" ] && [ -r "/proc/$NICKEL_PID/environ" ]; then
    DBUS_SESSION_BUS_ADDRESS=$(field "/proc/$NICKEL_PID/environ" DBUS_SESSION_BUS_ADDRESS)
    WIFI_MODULE=$(field "/proc/$NICKEL_PID/environ" WIFI_MODULE)
    INTERFACE=$(field "/proc/$NICKEL_PID/environ" INTERFACE)
fi

UDEVD_PID=$(pidof -s udevd 2>/dev/null)
if [ -n "$UDEVD_PID" ] && [ -r "/proc/$UDEVD_PID/environ" ]; then
    PLATFORM=$(field "/proc/$UDEVD_PID/environ" PLATFORM)
    PRODUCT=$(field "/proc/$UDEVD_PID/environ" PRODUCT)
fi

# Glo N613: codename "kraken", but platform (driver folder) is ntx508, interface eth0.
[ -n "$PLATFORM" ] || PLATFORM=ntx508
[ -n "$PRODUCT" ] || PRODUCT=kraken
[ -n "$INTERFACE" ] || INTERFACE=eth0
[ -n "$WIFI_MODULE" ] || WIFI_MODULE=dhd
export DBUS_SESSION_BUS_ADDRESS WIFI_MODULE INTERFACE PLATFORM PRODUCT
PATH="$PATH:/sbin:/bin:/usr/sbin:/usr/bin"; export PATH  # the app calls wpa_cli

# 3. Log config problems only; never abort because of them.
"$ROOT/kobocal" --check-config >> "$LOG" 2>&1 || true

# 4. Sync and stop Nickel (same process list as KOReader).
#    killall/pkill availability varies between firmware versions, so try
#    every mechanism and escalate to SIGKILL if Nickel refuses to die.
sync
kill_proc() {
    p=$1
    killall -TERM "$p" >/dev/null 2>&1 || true
    pkill -x "$p" >/dev/null 2>&1 || true
    for pid in $(pidof "$p" 2>/dev/null); do
        kill -TERM "$pid" >/dev/null 2>&1 || true
    done
}
for proc in nickel hindenburg sickel fickel strickel fontickel adobehost \
            foxitpdf iink dhcpcd-dbus dhcpcd bluealsa bluetoothd fmon \
            nanoclock.lua; do
    kill_proc "$proc"
done
i=0
while pidof nickel >/dev/null 2>&1 && [ "$i" -lt 8 ]; do
    sleep 1
    i=$((i + 1))
done
if pidof nickel >/dev/null 2>&1; then
    log "nickel still present after TERM; sending KILL"
    for pid in $(pidof nickel 2>/dev/null); do
        kill -9 "$pid" >/dev/null 2>&1 || true
    done
    sleep 1
fi
if pidof nickel >/dev/null 2>&1; then
    log "WARNING: nickel is still running"
else
    log "nickel stopped"
fi
rm -f /tmp/nickel-hardware-status

# 6. Whatever happens, never leave the device without Nickel and the app.
#    Reboot at most once, even if INT/TERM and EXIT both fire.
REBOOTED=0
reboot_now() {
    [ "$REBOOTED" = "1" ] && return
    REBOOTED=1
    log "rebooting"
    sync
    reboot
}
trap reboot_now EXIT
trap 'exit 0' INT TERM HUP

# Development safety net: reboot after 5 minutes if `dev_mode` exists.
if [ -e "$ROOT/dev_mode" ]; then
    log "dev_mode present: auto-reboot in 5 minutes"
    (sleep 300; reboot) >/dev/null 2>&1 &
fi

# mbedTLS in this build reads /dev/random, which can block for a very long time
# on this kernel. Point it at /dev/urandom until reboot.
if mount -o bind /dev/urandom /dev/random; then
    log "random: /dev/random now uses urandom"
else
    log "WARNING: random bind mount failed; app may hang at curl_global_init"
fi

# Bring Wi-Fi up here: the app only checks wlan0 and assumes "online" without it.
log "wifi: platform=$PLATFORM module=$WIFI_MODULE interface=$INTERFACE"
"$ROOT/wifi.sh" up >> "$ROOT/wifi.log" 2>&1
log "wifi: up exited with code $?"
(
    while sleep 60; do
        "$ROOT/wifi.sh" status >/dev/null 2>&1 || "$ROOT/wifi.sh" up >> "$ROOT/wifi.log" 2>&1
    done
) >/dev/null 2>&1 &

# 7. Run kobocal:
#    exit code 0 = the user chose Exit -> exit 0, the EXIT trap reboots.
#    anything else = crash -> restart, at most 3 starts in 10 minutes,
#    then reboot.
STATE=$ROOT/.starts
while :; do
    now=$(date +%s)
    : > "$STATE.tmp"
    if [ -r "$STATE" ]; then
        while read -r t; do
            case "$t" in
                ''|*[!0-9]*) continue ;;
            esac
            if [ $((now - t)) -lt 600 ]; then
                echo "$t" >> "$STATE.tmp"
            fi
        done < "$STATE"
    fi
    n=$(wc -l < "$STATE.tmp")
    if [ "$n" -ge 3 ]; then
        log "3 starts within 10 minutes; rebooting to Nickel"
        rm -f "$STATE" "$STATE.tmp"
        exit 0
    fi
    echo "$now" >> "$STATE.tmp"
    mv "$STATE.tmp" "$STATE"

    log "launching kobocal (start $((n + 1)) of 3 in 10 min)"
    "$ROOT/kobocal" >> "$LOG" 2>&1
    rc=$?
    log "kobocal exited with code $rc"
    if [ "$rc" -eq 0 ]; then
        exit 0   # Exit button: EXIT trap reboots (in case the app did not)
    fi
    sleep 2      # crash: loop and restart, counted above
done
