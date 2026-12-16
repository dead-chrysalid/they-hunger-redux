#!/bin/bash
# pv.sh <mdl> <out> [args...]  - preview render, quiet
"/d/Modding/theyhunger/Blender 5.2.2/blender" -b -P "$(dirname "$0")/preview.py" -- "$@" 2>&1 | grep -E "^wrote|Error" | grep -v "valvesource\|attribute .vs.\|bpy.app.handlers"
