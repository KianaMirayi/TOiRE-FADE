#!/bin/bash
set -e
DIR="$(cd "$(dirname "$0")" && pwd)"
DST="$HOME/Documents/Steinberg/Cubase/MIDI Remote/Driver Scripts/Local/livtra/toire_fade"
mkdir -p "$DST"
cp -f "$DIR/livtra_toire_fade.js" "$DST/livtra_toire_fade.js"
echo "[OK] Installed TOiRE-FADE Cubase MIDI Remote script to:"
echo "     $DST/livtra_toire_fade.js"
echo ""
echo "Next steps in Cubase:"
echo "  1. Remove Resona Box from Studio -> Studio Setup -> Mackie Control (if present)."
echo "  2. Open Studio -> MIDI Remote Manager -> Scripts -> Reload Scripts."
echo ""
read -n 1 -s -r -p "Press any key to close..."
