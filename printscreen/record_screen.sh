#!/bin/bash
OUTPUT_DIR=~/my_tmp/
DIR=$(dirname "$(realpath "$0")")
#pkill wf-recorder
#pkill scriptable_tray
unset MESA_GL_VERSION_OVERRIDE
unset MESA_GLSL_VERSION_OVERRIDE
mkdir -p $OUTPUT_DIR
mkdir -p /tmp/captures/
for output in $(wlr-randr | awk '/^[A-Za-z0-9_-]+/ {print $1}'); do
    grim -t ppm -o "$output" "/tmp/captures/$output.ppm"
done
region=$($DIR/core/displayer --transparent --format wf-recorder)
if [[ "$region" =~ ^-?[0-9]+,-?[0-9]+\ [0-9]+x[0-9]+$ ]]; then
    wf-recorder -p g=5 -g "$region" --audio=alsa_output.pci-0000_00_1b.0.analog-stereo.monitor -f "$OUTPUT_DIR/my_record $(date).mp4" &
    $DIR/scriptable_tray --action "kill $!" --icon $DIR/rec_icon.png
fi
rm -rf /tmp/captures/
