#!/bin/sh
# screenshots.sh -- each view and state of the app, from the desktop
# simulator, into screenshot/: the README's and the store's pictures.
#
#   cardputerzero/tools/screenshots.sh [build dir] [out dir]
#
# Each picture is one run of the simulator in a scratch HOME, on a
# made-up signal (LOTHESOME_SIGNAL, src/engine/test_signal.h), with its
# own config (LOTHESOME_CONFIG, so config/ is left alone), keys typed by
# LOTHESOME_KEYS from 1 s after start, one every 400 ms, and
# LOTHESOME_SCREENSHOT_AFTER_MS to take the picture and quit. SDL's dummy
# video driver: no window. Errant Moving Map's script, for the analyzer.
#
# SPDX-License-Identifier: MIT
set -eu

here=$(cd "$(dirname "$0")/.." && pwd)
build=${1:-$here/build/linux-x86-64/Debug}
out=${2:-$here/screenshot}
app=$build/lothesome_analyzer
[ -x "$app" ] || { echo "no $app: build the simulator first" >&2; exit 1; }
mkdir -p "$out"
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT

# Inputs for key 6, on ALSA's null device (silent): a card named as the
# board's ES8389 names itself (built-in, and mic with the jack in), a USB
# card named as a Synaptics dongle names itself, a bluealsa headset.
cat > "$scratch/asoundrc" <<'ASOUND'
pcm.!default { type null }
pcm.es8389 {
    type null
    hint { show on description "ES8389-Audio, ES8389 HiFi" }
}
pcm.hiresaudio {
    type null
    hint { show on description "Hi-Res Audio, USB Audio" }
}
pcm.bluealsa_headset {
    type null
    hint { show on description "Bluetooth headset microphone" }
}
ASOUND

# A USB bus with the Host/Slave switch at Slave: the root hub alone.
mkdir -p "$scratch/slave/usb1"
echo 09 > "$scratch/slave/usb1/bDeviceClass"

# shot NAME AFTER_MS SIGNAL KEYS [dark] [view] [slow] [lang] [sysfs]  (dark: the old
# dark_mode= line, which the app now ignores: night is all there is, 0059)
shot() {
    name=$1 after=$2 signal=$3 keys=$4 theme=${5:-dark} view=${6:-bars} slow=${7:-no} lang=${8:-C} sysfs=${9:-}
    home=$scratch/$name
    mkdir -p "$home"
    dark=no; [ "$theme" = dark ] && dark=yes
    cat > "$home/lothesome-analyzer.conf" <<CONF
[application]
dark_mode=$dark

[analyzer]
view=$view
slow=$slow
CONF
    if [ -n "$sysfs" ]; then export LOTHESOME_USB_SYSFS=$sysfs; else unset LOTHESOME_USB_SYSFS || true; fi
    # signal "inputs": no signal, the three made-up devices instead
    if [ "$signal" = inputs ]; then cp "$scratch/asoundrc" "$home/.asoundrc"; signal=; fi
    env HOME="$home" XDG_CONFIG_HOME="$home/.config" SDL_VIDEODRIVER=dummy LANG="$lang" \
        LOTHESOME_CONFIG="$home/lothesome-analyzer.conf" ${signal:+LOTHESOME_SIGNAL=$signal} \
        ${jack:+LOTHESOME_JACK=$jack} \
        LOTHESOME_KEYS="$keys" LOTHESOME_SCREENSHOT_AFTER_MS=$after \
        "$app" > "$home/log" 2>&1 || true
    png=$(ls -t "$home/Pictures/Screenshots/"*.png 2>/dev/null | head -n1)
    if [ -z "$png" ]; then
        echo "$name: no picture; see $home/log" >&2
        tail -n 20 "$home/log" >&2
        return 1
    fi
    cp "$png" "$out/lothesome-$name.png"
    echo "$name"
}

w='\w\w\w\w\w'      # two seconds of nothing, for a page to settle
jack=               # LOTHESOME_JACK for the shots after it: in, out, or none

# The views, 4 going round them
shot bars         4000 chord ''
shot oct          6000 pink  ''      dark oct yes
shot fall         11500 sweep ''     dark fall
shot view-key     5000 chord "4$w"
# 7: the meter's readings large, and the details
shot meter        5000 pink  "7$w"
# 8: the settings, and a language chosen there
shot settings     4500 chord "8$w"
shot settings-lang 7000 chord "8\\d\\d\\d\\n\\n$w"
# Enter held, and HELP on each page
shot reset        2200 chord "\\N$w"
shot help         4000 chord "\\h$w"
shot help-meter   4500 chord "7\\h$w"
shot help-settings 4500 chord "8\\h$w"
# 6: the input in use, and the next
shot input-uac    3500 inputs ''
shot input-bt     5000 inputs "6$w"
shot input-builtin 6500 inputs "66$w"
jack=in
shot input-mic    7500 inputs "666$w"
jack=
# What the source line says
shot usb-off      4000 chord ''      dark bars no C "$scratch/slave"
# Two of the other languages
shot ja           4000 chord ''      dark oct no ja_JP.UTF-8
shot fr           4500 chord "8$w"   dark bars no fr_FR.UTF-8
