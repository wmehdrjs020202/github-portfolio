#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p backup
initial_weights=${1:-darknet19_448.conv.23}
if [ ! -f "$initial_weights" ]; then
    echo "Supply a local Darknet initialization or checkpoint file: $initial_weights" >&2
    exit 1
fi
darknet detector train data/obj.data yolo-obj.cfg "$initial_weights" -dont_show
