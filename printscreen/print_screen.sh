#!/bin/bash
DIR=$(dirname "$(realpath "$0")")
pgrep -f "$DIR/core/displayer" && exit
unset MESA_GL_VERSION_OVERRIDE
unset MESA_GLSL_VERSION_OVERRIDE
mkdir /tmp/captures/
for output in $(wlr-randr | awk '/^[A-Za-z0-9_-]+/ {print $1}'); do
    grim -t ppm -o "$output" "/tmp/captures/$output.ppm"
done
output=$($DIR/core/displayer)
magick /tmp/captures/"${output%% *}.ppm" -crop "${output#* }" +repage png:- | wl-copy --type image/png
rm -rf /tmp/captures/
