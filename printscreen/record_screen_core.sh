#!/bin/bash
OUTPUT_DIR=~/my_tmp/
DIR=$(dirname "$(realpath "$0")")
unset MESA_GL_VERSION_OVERRIDE
unset MESA_GLSL_VERSION_OVERRIDE
mkdir -p $OUTPUT_DIR
if [[ "$1" =~ ^-?[0-9]+,-?[0-9]+\ [0-9]+x[0-9]+$ ]]; then
    wf-recorder -p g=5 -g "$1" --audio=alsa_output.pci-0000_00_1b.0.analog-stereo.monitor -f "$OUTPUT_DIR/my_record $(date).mp4" &
    $DIR/scriptable_tray --action "kill $!" --icon $DIR/rec_icon.png
fi
