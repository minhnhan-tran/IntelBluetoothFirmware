#!/bin/sh
# Manage IntelBTPatcher's resolving-list key (NVRAM variable "ibt-irk") from the
# System keychain BluetoothLE items. Key values are never printed.
#   sudo scripts/ibt-irk.sh list                                  # BluetoothLE accounts (names only)
#   sudo scripts/ibt-irk.sh set "Public AA:BB:CC:DD:EE:FF" [...]  # up to 4 accounts
#   sudo scripts/ibt-irk.sh status | clear
#   sudo scripts/ibt-irk.sh oc <EFI>/EFI/OC/config.plist         # persist current value (OpenCore NVRAM Add)
#   sudo scripts/ibt-irk.sh oc-remove <EFI>/EFI/OC/config.plist
# macOS may ask for an administrator password to allow keychain access.
# Takes effect on the next controller reset (reboot, or Bluetooth off/on). Use "oc" when NVRAM
# written from macOS doesn't survive a reboot (OpenCore then sets it on every boot).
set -eu
KC=/Library/Keychains/System.keychain
[ "$(id -u)" = 0 ] || { echo "run with sudo" >&2; exit 1; }
case "${1:-}" in
list)
    security dump-keychain "$KC" 2>/dev/null | awk '
        /^keychain:/ { if (s ~ /"BluetoothLE"$/ && a != "") print a; s = ""; a = "" }
        /"svce"<blob>=/ { s = $0 } /"acct"<blob>=/ { a = $0 }
        END { if (s ~ /"BluetoothLE"$/ && a != "") print a }' |
        sed -E 's/.*"acct"<blob>="(.*)"$/\1/' | sort -u ;;
set)
    shift; [ $# -ge 1 ] && [ $# -le 4 ] || { echo "give 1-4 accounts (see: list)" >&2; exit 1; }
    val=""
    for acct in "$@"; do
        case "$acct" in
            "Public "*) t=P ;; "Random "*) t=R ;;
            *) echo "account must start with Public/Random: $acct" >&2; exit 1 ;;
        esac
        addr=$(printf '%s' "${acct#* }" | tr -d ':' | tr 'a-f' 'A-F')
        printf '%s' "$addr" | grep -q -E '^[0-9A-F]{12}$' || { echo "bad address in: $acct" >&2; exit 1; }
        irk=$(security find-generic-password -s BluetoothLE -a "$acct" -w "$KC" 2>/dev/null | xxd -r -p |
              plutil -extract "Remote IRK" raw -o - - 2>/dev/null | base64 -D 2>/dev/null | xxd -p | tr -d '\n')
        [ ${#irk} -eq 32 ] || { echo "no Remote IRK for: $acct" >&2; exit 1; }
        val="${val:+$val,}$t$addr:$irk"
    done
    nvram ibt-irk="$val"
    val=""; irk=""
    echo "ibt-irk set for $# peer(s): $*" ;;
status)
    if v=$(nvram ibt-irk 2>/dev/null); then
        n=$(printf '%s' "$v" | cut -f2- | tr ',' '\n' | grep -c ':' || true)
        echo "ibt-irk set ($n peer(s))"
    else
        echo "ibt-irk not set"
    fi ;;
oc|oc-remove)
    C="${2:-}"; [ -f "$C" ] || { echo "usage: $0 $1 /Volumes/EFI/EFI/OC/config.plist" >&2; exit 1; }
    G=7C436110-AB2A-4BBB-A880-FE41995C9F82; PB=/usr/libexec/PlistBuddy; v=""
    if [ "$1" = oc ]; then
        v=$(nvram ibt-irk 2>/dev/null | cut -f2-)
        [ -n "$v" ] || { echo "ibt-irk not set in NVRAM; run set first" >&2; exit 1; }
    fi
    # keep the first backup: it is the pre-ibt-irk config that "restore the backup" refers to
    [ -f "$C.ibt-irk.bak" ] || cp -p "$C" "$C.ibt-irk.bak"
    # create the per-GUID containers first so a failure can't leave a half-edited config
    $PB -c "Print :NVRAM:Add:$G" "$C" >/dev/null 2>&1 || $PB -c "Add :NVRAM:Add:$G dict" "$C"
    $PB -c "Print :NVRAM:Delete:$G" "$C" >/dev/null 2>&1 || $PB -c "Add :NVRAM:Delete:$G array" "$C"
    $PB -c "Delete :NVRAM:Add:$G:ibt-irk" "$C" >/dev/null 2>&1 || true
    if [ "$1" = oc ]; then
        $PB -c "Add :NVRAM:Add:$G:ibt-irk string $v" "$C"; v=""
    fi
    # keep ibt-irk in Delete so OpenCore overwrites (or, after oc-remove, removes) a stale copy
    $PB -c "Print :NVRAM:Delete:$G" "$C" 2>/dev/null | grep -q '^ *ibt-irk$' || $PB -c "Add :NVRAM:Delete:$G:0 string ibt-irk" "$C"
    plutil -lint -s "$C" && echo "OpenCore config updated ($1), backup: $C.ibt-irk.bak; applies on next boot" ;;
clear)
    nvram -d ibt-irk 2>/dev/null || true; echo "ibt-irk cleared" ;;
*)
    sed -n '2,/^set -eu/p' "$0" | grep '^#' | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
