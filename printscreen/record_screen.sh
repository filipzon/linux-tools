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
$DIR/core/displayer --transparent --format wf-recorder --script $DIR/record_screen_core.sh
rm -rf /tmp/captures/
