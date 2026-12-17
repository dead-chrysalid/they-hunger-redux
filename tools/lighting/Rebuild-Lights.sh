#!/bin/sh
# Rebuilds every map's lights from the original scenes: brightness pass, fixtures, your recorded F10 edits.
# Usage: tools/lighting/Rebuild-Lights.sh <original scenes dir> [maps,comma,separated]
# Run `lights.py remember` first, so edits made in F10 since the last commit are kept.
set -e
cd "$(dirname "$0")/../.."
ORIG="$1"; ONLY="$2"
L=tools/lighting/lights.py
python - "$ONLY" <<'PY'
import json, sys
p = 'tools/lighting/state.json'; st = json.load(open(p))
only = [m for m in sys.argv[1].split(',') if m]
for k in ('normalized', 'fixtures'):
    st[k] = {m: v for m, v in st.get(k, {}).items() if only and m not in only}
st.pop('sources', None) if not only else None
json.dump(st, open(p, 'w'), indent=1)
PY
for d in "$ORIG"/*/; do
  m=$(basename "$d")
  [ -f "$d/$m.gltf" ] || continue
  case ",$ONLY," in ,,|*,$m,*) cp "$d/$m.gltf" "work/lighting/rt/scenes/$m/$m.gltf";; esac
done
A=""; [ -n "$ONLY" ] && A="--only $ONLY"
python $L normalize $A | grep -v rescaled || true
python $L fixtures --collect --dry-run $A > /dev/null   # your light per texture (kept per map in state.json)
python $L fixtures $A
python $L apply-edits $A
