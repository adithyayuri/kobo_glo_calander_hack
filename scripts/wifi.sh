#!/bin/sh
# wifi.sh up|down|status|renew|prepare   -- Kobo Glo Wi-Fi without Nickel.
# Exit codes: 0 ok, 10 module file missing, 11 insmod failed, 12 no interface,
# 13 wpa_supplicant not answering, 14 not associated, 15 no IP, 16 no default route,
# 20 another run is in progress, 2 usage
PATH="${KOBO_PATH:-/sbin:/bin:/usr/sbin:/usr/bin}"; export PATH
APP="${APP:-/mnt/onboard/.adds/kobocal}"
SYSNET="${SYSNET:-/sys/class/net}"
MODS="${MODS:-/proc/modules}"
DRIVERS="${DRIVERS:-/drivers}"
RESOLV="${RESOLV:-/etc/resolv.conf}"
LOCK="${LOCK:-/tmp/kobocal-wifi.lock}"
CTRL=/var/run/wpa_supplicant

# Values captured from Nickel by the launcher, then Glo fallbacks
[ -f "$APP/wifi.env" ] && . "$APP/wifi.env"
: "${PLATFORM:=ntx508}" "${WIFI_MODULE:=dhd}" "${INTERFACE:=eth0}"
KMOD="$DRIVERS/$PLATFORM/wifi"

log() { echo "$(date '+%F %T') wifi: $*"; }
loaded() { grep -q "^$1 " "$MODS"; }
wpa_state() { wpa_cli -p "$CTRL" -i "$INTERFACE" status 2>/dev/null | sed -n 's/^wpa_state=//p'; }
has_ip() { ifconfig "$INTERFACE" 2>/dev/null | grep -qE 'inet (addr:)?[0-9]'; }
has_route() { route -n 2>/dev/null | grep -qE "^0\.0\.0\.0 .*[[:space:]]$INTERFACE\$"; }

wait_for() {  # seconds command...
    n=$1; shift
    while [ "$n" -gt 0 ]; do "$@" && return 0; sleep 1; n=$((n - 1)); done
    "$@"
}
associated() { [ "$(wpa_state)" = COMPLETED ]; }
answering()  { [ -n "$(wpa_state)" ]; }

take_lock() {
    if ! mkdir "$LOCK" 2>/dev/null; then
        old=$(cat "$LOCK/pid" 2>/dev/null)
        if [ -n "$old" ] && kill -0 "$old" 2>/dev/null; then log "busy (pid $old)"; exit 20; fi
        rm -rf "$LOCK"; mkdir "$LOCK" || exit 20
    fi
    echo $$ > "$LOCK/pid"
    trap 'rm -rf "$LOCK"' EXIT
    trap 'exit 1' INT TERM
}

load() {  # module
    loaded "$1" && return 0
    [ -e "$KMOD/$1.ko" ] || { log "missing $KMOD/$1.ko"; exit 10; }
    insmod "$KMOD/$1.ko" || { log "insmod $1 failed"; exit 11; }
    sleep 1
}

stop_dhcp() {
    cp "$RESOLV" /tmp/resolv.keep 2>/dev/null
    [ -x "${DHCPCD:-/sbin/dhcpcd}" ] && dhcpcd -k "$INTERFACE" >/dev/null 2>&1
    killall -q -TERM udhcpc default.script 2>/dev/null
    sleep 1
    # releasing a lease can wipe resolv.conf
    grep -q '^nameserver' "$RESOLV" 2>/dev/null || cp /tmp/resolv.keep "$RESOLV" 2>/dev/null
}

get_ip() {
    stop_dhcp
    # Nickel's FIFO with no reader can hang DHCP hook scripts
    rm -f /tmp/nickel-hardware-status
    if [ -x "${DHCPCD:-/sbin/dhcpcd}" ]; then
        dhcpcd -t 30 -w "$INTERFACE"
    else
        # no -q: the client must stay running to renew the lease
        udhcpc -S -i "$INTERFACE" -s /etc/udhcpc.d/default.script -t 10 -b
    fi
    wait_for 30 has_ip || { log "no IP address"; exit 15; }
    wait_for 5 has_route || { log "no default route"; exit 16; }
    grep -q '^nameserver' "$RESOLV" 2>/dev/null || echo "nameserver 1.1.1.1" >> "$RESOLV"
}

# modules, interface and wpa_supplicant, without waiting for a network
prepare() {
    # Built into some setups via ioctl; on the Glo it is normally a module
    if ! loaded sdio_wifi_pwr; then
        if [ -e "$KMOD/sdio_wifi_pwr.ko" ]; then load sdio_wifi_pwr
        else "$APP/kobocal" --wifi-power 1; sleep 1; fi
    fi
    load "$WIFI_MODULE"
    wait_for 10 test -e "$SYSNET/$INTERFACE" || { log "no interface $INTERFACE"; exit 12; }
    ifconfig "$INTERFACE" up
    [ "$WIFI_MODULE" = dhd ] && wlarm_le -i "$INTERFACE" up
    if ! answering; then
        killall -q -TERM wpa_supplicant 2>/dev/null; sleep 1
        rm -f "$CTRL/$INTERFACE"
        conf=/mnt/onboard/.kobo/wpa_supplicant.conf
        [ -f "$conf" ] || conf="${WPACONF:-/etc/wpa_supplicant/wpa_supplicant.conf}"
        if [ ! -f "$conf" ]; then   # nothing saved yet: start empty
            conf="$APP/wpa.conf"
            [ -f "$conf" ] || printf 'ctrl_interface=%s\nupdate_config=1\n' "$CTRL" > "$conf"
        fi
        wpa_supplicant -D wext -i "$INTERFACE" -c "$conf" -C "$CTRL" -B
        wait_for 10 answering || { log "wpa_supplicant not answering"; exit 13; }
    fi
}

# ssid / password from the wifi: section of config.yaml (same quoting as the app)
cfg() {
    [ -f "$APP/config.yaml" ] || return 0
    awk -v key="$1" '
        { sub(/\r$/, "") }
        /^[^ \t#]/ { in_wifi = ($0 ~ /^wifi:/); next }
        in_wifi {
            line = $0; sub(/^[ \t]+/, "", line)
            if (index(line, key ":") != 1) next
            v = substr(line, length(key) + 2); sub(/^[ \t]+/, "", v)
            q = substr(v, 1, 1)
            if (q == "\"" || q == "\047") {
                v = substr(v, 2); end = 0
                for (i = length(v); i > 0; i--) if (substr(v, i, 1) == q) { end = i; break }
                if (end) v = substr(v, 1, end - 1)
            } else {
                sub(/[ \t]+#.*$/, "", v); sub(/[ \t]+$/, "", v)
            }
            print v; exit
        }' "$APP/config.yaml"
}

wcli() { wpa_cli -p "$CTRL" -i "$INTERFACE" "$@"; }

# add the config.yaml network to the running wpa_supplicant (never logged)
use_config_network() {
    ssid=$(cfg ssid); psk=$(cfg password)
    [ -n "$ssid" ] || return 0
    # reuse an entry with this name, so a changed password takes effect
    id=$(wcli list_networks 2>/dev/null | S="$ssid" awk -F'\t' '$2 == ENVIRON["S"] { print $1; exit }')
    [ -n "$id" ] || id=$(wcli add_network 2>/dev/null)
    case "$id" in ''|*[!0-9]*) return 0 ;; esac
    wcli set_network "$id" ssid "\"$ssid\"" >/dev/null
    if [ -n "$psk" ]; then wcli set_network "$id" psk "\"$psk\"" >/dev/null
    else wcli set_network "$id" key_mgmt NONE >/dev/null; fi
    wcli enable_network "$id" >/dev/null
    log "using the network from config.yaml"
}

up() {
    if associated && has_ip && has_route; then log "already up"; return 0; fi
    prepare
    use_config_network
    if ! wait_for 20 associated; then
        wpa_cli -p "$CTRL" -i "$INTERFACE" reassociate >/dev/null 2>&1
        wait_for 20 associated || { log "not associated, state=$(wpa_state)"; exit 14; }
    fi
    # power saving makes an always-plugged-in link flaky
    iwconfig "$INTERFACE" power off >/dev/null 2>&1
    get_ip
    log "up"
}

down() {
    stop_dhcp
    wpa_cli -p "$CTRL" -i "$INTERFACE" terminate >/dev/null 2>&1
    [ "$WIFI_MODULE" = dhd ] && wlarm_le -i "$INTERFACE" down 2>/dev/null
    ifconfig "$INTERFACE" down 2>/dev/null
    if loaded "$WIFI_MODULE"; then sleep 1; rmmod "$WIFI_MODULE"; fi
    if loaded sdio_wifi_pwr; then sleep 1; rmmod sdio_wifi_pwr
    elif [ ! -e "$KMOD/sdio_wifi_pwr.ko" ]; then "$APP/kobocal" --wifi-power 0; fi
    log "down"
}

status() {
    echo "module=$WIFI_MODULE loaded=$(loaded "$WIFI_MODULE" && echo yes || echo no)"
    echo "wpa_state=$(wpa_state)"
    has_ip && echo ip=yes || echo ip=no
    has_route && echo route=yes || echo route=no
    echo "dns=$(sed -n 's/^nameserver //p' "$RESOLV" 2>/dev/null | tr '\n' ' ')"
    associated && has_ip && has_route
}

# the app runs this script with no argument
case "${1:-up}" in
    up)     take_lock; up ;;
    down)   take_lock; down ;;
    prepare) take_lock; prepare ;;
    renew)  take_lock; associated || exit 14; get_ip ;;
    status) status ;;
    *) echo "usage: wifi.sh up|down|renew|prepare|status"; exit 2 ;;
esac
