#!/bin/sh
# Fetch raw astronomical source data and regenerate data/*.csv.
# The generated CSVs are committed, so this only needs re-running to refresh sources.
set -e
cd "$(dirname "$0")/.."
WORK="${TMPDIR:-/tmp}/stargazer-data"
mkdir -p "$WORK"

echo "fetching HYG star database..."
curl -sL https://raw.githubusercontent.com/astronexus/HYG-Database/main/hyg/CURRENT/hygdata_v41.csv -o "$WORK/hyg.csv"

echo "fetching d3-celestial constellation + Messier data..."
BASE=https://raw.githubusercontent.com/ofrohn/d3-celestial/master/data
curl -sL "$BASE/constellations.lines.json" -o "$WORK/conlines.json"
curl -sL "$BASE/constellations.json"       -o "$WORK/connames.json"
curl -sL "$BASE/messier.json"              -o "$WORK/messier.json"
curl -sL "$BASE/dsos.14.json"              -o "$WORK/ngc14.json"

python3 tools/convert_data.py "$WORK" data
echo "done."
