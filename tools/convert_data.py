#!/usr/bin/env python3
"""Convert raw astronomical source data into Stargazer's data/ CSV files.

Sources (fetched by tools/fetch_data.sh into a work dir):
  bsc5.dat        Yale Bright Star Catalog 5 (fixed-width, J2000 at cols 76-90)
  conlines.json   d3-celestial constellations.lines.json (GeoJSON MultiLineString)
  connames.json   d3-celestial constellations.json (names + label positions)
  messier.json    d3-celestial messier.json (110 Messier objects)

Outputs (committed to the repo so builds never need the network):
  data/stars.csv                hr,ra_deg,dec_deg,mag,bv,name
  data/constellation_lines.csv  con,ra1,dec1,ra2,dec2
  data/constellation_names.csv  con,name,ra,dec
  data/dso.csv                  id,desig,common,type,mag,ra_deg,dec_deg,maj_arcmin,min_arcmin
"""
import json, sys, csv, os

SRC = sys.argv[1] if len(sys.argv) > 1 else "."
OUT = sys.argv[2] if len(sys.argv) > 2 else "data"

# Proper names keyed by HR number (BSC5 itself has only Bayer/Flamsteed designations).
PROPER = {
    2491: "Sirius", 2326: "Canopus", 5340: "Arcturus", 7001: "Vega", 1708: "Capella",
    1713: "Rigel", 2943: "Procyon", 2061: "Betelgeuse", 7557: "Altair", 1457: "Aldebaran",
    6134: "Antares", 5056: "Spica", 2990: "Pollux", 8728: "Fomalhaut", 7924: "Deneb",
    3982: "Regulus", 2891: "Castor", 424: "Polaris", 5054: "Mizar", 7417: "Albireo",
    4301: "Dubhe", 5191: "Alkaid", 4905: "Alioth", 4295: "Merak", 4554: "Phecda",
    4660: "Megrez", 5062: "Alcor", 15: "Alpheratz", 337: "Mirach", 603: "Almach",
    188: "Caph", 21: "Schedar", 8781: "Markab", 8775: "Scheat", 39: "Algenib",
    936: "Algol", 1017: "Mirfak", 1791: "Elnath", 1790: "Bellatrix", 1852: "Mintaka",
    1903: "Alnilam", 1948: "Alnitak", 2004: "Saiph", 2618: "Adhara", 2693: "Wezen",
    3207: "Alphard", 4534: "Denebola", 4730: "Acrux", 4763: "Gacrux", 5267: "Hadar",
    5459: "Rigil Kentaurus", 5288: "Menkent", 5793: "Alphecca", 6217: "Sabik",
    6556: "Rasalhague", 6879: "Kaus Australis", 7121: "Nunki", 7790: "Enif",
    8425: "Alnair", 8308: "Deneb Algedi", 6705: "Eltanin", 3748: "Alsephina",
}

DSO_TYPE = {  # d3-celestial type codes -> our type codes
    "gg": "GAL", "g": "GAL", "s": "GAL", "s0": "GAL", "sd": "GAL", "e": "GAL", "i": "GAL",
    "oc": "OC", "gc": "GC", "en": "EN", "bn": "EN", "sfr": "EN", "rn": "RN",
    "pn": "PN", "snr": "SNR", "dn": "DN", "pos": "POS", "": "GAL",
}

def hyg(path, out, maglimit=10.0):
    """HYG database: Hipparcos+Yale+Gliese merged. ra in hours; ci is B-V.
    Output is sorted by magnitude so renderers can early-out at their limit."""
    rows = []
    with open(path, newline="") as f:
        r = csv.DictReader(f)
        for rec in r:
            if rec["proper"] == "Sol":  # HYG row 0 is the Sun
                continue
            try:
                mag = float(rec["mag"])
            except ValueError:
                continue
            if mag > maglimit:
                continue
            ra = float(rec["ra"]) * 15.0
            dec = float(rec["dec"])
            try:
                bv = float(rec["ci"]) if rec["ci"] else 0.0
            except ValueError:
                bv = 0.0
            hr = rec["hr"] or "0"
            name = (rec["proper"] or "").replace(",", " ")
            rows.append((mag, hr, ra, dec, bv, name))
    rows.sort(key=lambda t: t[0])
    with open(out, "w", newline="") as o:
        w = csv.writer(o)
        w.writerow(["hr", "ra_deg", "dec_deg", "mag", "bv", "name"])
        for mag, hr, ra, dec, bv, name in rows:
            w.writerow([hr, f"{ra:.5f}", f"{dec:.5f}", f"{mag:.2f}", f"{bv:.2f}", name])
    print(f"stars: {len(rows)} (to mag {maglimit}, sorted by mag)")

def ra_norm(x):
    return x + 360.0 if x < 0 else x

def conlines(path, out):
    d = json.load(open(path))
    n = 0
    with open(out, "w", newline="") as o:
        w = csv.writer(o)
        w.writerow(["con", "ra1", "dec1", "ra2", "dec2"])
        for f in d["features"]:
            con = f["id"]
            for line in f["geometry"]["coordinates"]:
                for a, b in zip(line, line[1:]):
                    w.writerow([con, f"{ra_norm(a[0]):.4f}", f"{a[1]:.4f}",
                                f"{ra_norm(b[0]):.4f}", f"{b[1]:.4f}"])
                    n += 1
    print(f"constellation segments: {n}")

def connames(path, out):
    d = json.load(open(path))
    with open(out, "w", newline="") as o:
        w = csv.writer(o)
        w.writerow(["con", "name", "ra", "dec"])
        for f in d["features"]:
            p = f["geometry"]["coordinates"]
            w.writerow([f["id"], f["properties"]["name"],
                        f"{ra_norm(p[0]):.4f}", f"{p[1]:.4f}"])
    print(f"constellation names: {len(d['features'])}")

def messier(path, out):
    d = json.load(open(path))
    n = 0
    with open(out, "w", newline="") as o:
        w = csv.writer(o)
        w.writerow(["id", "desig", "common", "type", "mag",
                    "ra_deg", "dec_deg", "maj_arcmin", "min_arcmin"])
        for f in d["features"]:
            p = f["properties"]
            ra, dec = f["geometry"]["coordinates"]
            dim = str(p.get("dim", "")) or "1"
            parts = dim.lower().replace("x", " ").split()
            try:
                maj = float(parts[0])
            except (ValueError, IndexError):
                maj = 1.0
            try:
                mnr = float(parts[1]) if len(parts) > 1 else maj
            except ValueError:
                mnr = maj
            t = DSO_TYPE.get(str(p.get("type", "")).lower(), "GAL")
            mag = p.get("mag", 99) if p.get("mag") not in ("", None) else 99
            w.writerow([f["id"], p.get("desig", ""), p.get("alt", ""), t, mag,
                        f"{ra_norm(ra):.4f}", f"{dec:.4f}", maj, mnr])
            n += 1
    print(f"dsos: {n}")

NGC_NAMES = {
    "NGC869": "Double Cluster (h)", "NGC884": "Double Cluster (chi)",
    "NGC253": "Sculptor Galaxy", "NGC457": "ET Cluster", "NGC7789": "Caroline's Rose",
    "NGC7009": "Saturn Nebula", "NGC7662": "Blue Snowball", "NGC2392": "Clown Face",
    "NGC6543": "Cat's Eye", "NGC4565": "Needle Galaxy", "NGC6826": "Blinking Planetary",
    "NGC6960": "Veil (west)", "NGC6992": "Veil (east)", "NGC891": "Silver Sliver",
    "NGC2244": "Rosette Cluster", "NGC663": "Letter S Cluster", "NGC6633": "",
    "IC4665": "Summer Beehive", "NGC752": "", "NGC6940": "", "NGC5907": "Splinter",
    "NGC6946": "Fireworks Galaxy", "NGC6939": "", "NGC1502": "", "NGC1528": "",
}

def ngc(path, dso_csv, lat=34.7, count=110):
    """Append the brightest non-Messier NGC/IC showpieces visible from lat."""
    import json as _json
    d = _json.load(open(path))["features"]
    have = set()
    rows_out = []
    for r in csv.DictReader(open(dso_csv)):
        have.add(r["desig"].replace(" ", ""))
    def mg(x):
        try: return float(x["properties"].get("mag"))
        except (TypeError, ValueError): return 99
    cands = []
    for x in d:
        i = str(x["id"]).replace(" ", "")
        if not (i.startswith("NGC") or i.startswith("IC")): continue
        if i in have or mg(x) >= 99: continue
        ra, dec = x["geometry"]["coordinates"]
        if dec < lat - 90 + 18: continue  # never rises usefully
        cands.append((mg(x), i, x))
    cands.sort(key=lambda t: t[0])
    n = 0
    with open(dso_csv, "a", newline="") as o:
        w = csv.writer(o)
        for mag, i, x in cands:
            if n >= count: break
            p = x["properties"]
            ra, dec = x["geometry"]["coordinates"]
            dim = str(p.get("dim", "") or "4")
            parts = dim.lower().replace("x", " ").split()
            try: maj = float(parts[0])
            except (ValueError, IndexError): maj = 4.0
            try: mnr = float(parts[1]) if len(parts) > 1 else maj
            except ValueError: mnr = maj
            t = DSO_TYPE.get(str(p.get("type", "")).lower(), "GAL")
            w.writerow([i, i, NGC_NAMES.get(i, ""), t, mag,
                        f"{ra_norm(ra):.4f}", f"{dec:.4f}", maj, mnr])
            n += 1
    print(f"ngc showpieces appended: {n}")

os.makedirs(OUT, exist_ok=True)
hyg(os.path.join(SRC, "hyg.csv"), os.path.join(OUT, "stars.csv"))
conlines(os.path.join(SRC, "conlines.json"), os.path.join(OUT, "constellation_lines.csv"))
connames(os.path.join(SRC, "connames.json"), os.path.join(OUT, "constellation_names.csv"))
messier(os.path.join(SRC, "messier.json"), os.path.join(OUT, "dso.csv"))
ngc(os.path.join(SRC, "ngc14.json"), os.path.join(OUT, "dso.csv"))

# Sanity checks against well-known values; hard-fail so bad column math can't ship.
import math
stars = {}
for r in csv.DictReader(open(os.path.join(OUT, "stars.csv"))):
    try:
        stars.setdefault(int(r["hr"]), r)
    except ValueError:
        pass
sirius = stars[2491]
assert abs(float(sirius["mag"]) - (-1.46)) < 0.1, sirius
assert abs(float(sirius["ra_deg"]) - 101.287) < 0.05, sirius
assert abs(float(sirius["dec_deg"]) - (-16.716)) < 0.05, sirius
vega = stars[7001]
assert abs(float(vega["mag"]) - 0.03) < 0.1, vega
assert abs(float(vega["ra_deg"]) - 279.234) < 0.05, vega
assert abs(float(vega["dec_deg"]) - 38.784) < 0.05, vega
polaris = stars[424]
assert abs(float(polaris["dec_deg"]) - 89.264) < 0.05, polaris
print("sanity checks passed (Sirius, Vega, Polaris)")
