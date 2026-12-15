#!/bin/sh
# unplug-test.sh [BUILD_DIR] -- a USB microphone pulled out while in use
# (0062). A fake ALSA card (tools/unplug/fakeusb.c, needs libasound2-dev)
# acts as an unplugged one does; the app must move to the codec, and
# still exit on SIGTERM. Then the same with the card still listed, which
# the stall check must catch. The first time, its node also goes from a
# made-up /dev/snd (LOTHESOME_SND_DIR), and the move must come within a
# second (0064).
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
build=${1:-$here/build/linux-x86-64/Debug}
app=$build/lothesome_analyzer
scratch=$(mktemp -d)
trap 'rm -rf "$scratch" /tmp/fakeusb.gone' EXIT
cc -O2 -DPIC -shared -fPIC -o "$scratch/libasound_module_pcm_fakeusb.so" "$here/tools/unplug/fakeusb.c" -lasound -lm

asoundrc() {   # asoundrc yes|no: with the fake card listed or not
    {
        echo "pcm_type.fakeusb { lib \"$scratch/libasound_module_pcm_fakeusb.so\" }"
        echo 'pcm.!default { type null }'
        echo 'pcm.es8389 { type null  hint { show on description "ES8389-Audio, ES8389 HiFi" } }'
        [ "$1" = yes ] && echo 'pcm.fakeusb { type fakeusb  hint { show on description "Fake USB Audio" } }'
        true
    } > "$scratch/.asoundrc"
}

now_ms() { date +%s%3N; }

run() {   # run listed_after_unplug
    rm -f /tmp/fakeusb.gone
    asoundrc yes
    mkdir -p "$scratch/snd"
    touch "$scratch/snd/controlC1" "$scratch/snd/pcmC1D0c"
    printf '[application]\n' > "$scratch/c.conf"
    HOME=$scratch SDL_VIDEODRIVER=dummy LOTHESOME_CONFIG=$scratch/c.conf LOTHESOME_SND_DIR=$scratch/snd \
        stdbuf -oL -eL "$app" > "$scratch/log" 2>&1 &
    pid=$!
    sleep 3
    t0=$(now_ms)
    touch /tmp/fakeusb.gone
    asoundrc "$1"
    [ "$1" = no ] && rm "$scratch/snd/controlC1" "$scratch/snd/pcmC1D0c"
    took=
    while [ $(( $(now_ms) - t0 )) -lt 6000 ]; do
        if [ -z "$took" ] && grep -q 'codec:builtin "ES8389' "$scratch/log"; then took=$(( $(now_ms) - t0 )); fi
        sleep 0.05
    done
    kill "$pid"
    sleep 2
    if kill -0 "$pid" 2>/dev/null; then
        kill -9 "$pid"
        echo "FAIL (listed=$1): hung, still running after SIGTERM"
        return 1
    fi
    if ! grep -q 'codec:builtin "ES8389' "$scratch/log"; then
        echo "FAIL (listed=$1): never moved to the codec"
        grep audio "$scratch/log"
        return 1
    fi
    if [ "$1" = no ] && [ "${took:-9999}" -gt 1000 ]; then
        echo "FAIL (listed=$1): moved after ${took:-?} ms, not within a second"
        return 1
    fi
    echo "ok (listed=$1): moved after ${took:-?} ms"
}

run no
run yes
