#!/usr/bin/env python3
"""The stars and constellations of the night sky (stars.c), as C tables: stars-data/catalogue.h.

From d3-celestial by Olaf Frohn (BSD 3-clause, LICENSE beside this file):
  https://github.com/ofrohn/d3-celestial, data/stars.6.json (the stars to magnitude 6, from the
  Hipparcos catalogue: J2000 positions, magnitude, B-V colour) and data/constellations.lines.json
Only what the eye sees on a small screen is kept: the stars to magnitude MAG. Names are French.

  python3 generate.py stars.6.json constellations.lines.json > catalogue.h
"""
import json
import math
import sys

MAG = 5.2

# the names shown: Hipparcos number, name, and its place roughly (hours, degrees), to catch a slip
NAMED = [
    (32349, "Sirius", 6.75, -16.7), (30438, "Canopus", 6.40, -52.7), (69673, "Arcturus", 14.26, 19.2),
    (91262, "Véga", 18.62, 38.8), (24608, "Capella", 5.28, 46.0), (24436, "Rigel", 5.24, -8.2),
    (37279, "Procyon", 7.66, 5.2), (27989, "Bételgeuse", 5.92, 7.4), (7588, "Achernar", 1.63, -57.2),
    (68702, "Hadar", 14.06, -60.4), (97649, "Altaïr", 19.85, 8.9), (21421, "Aldébaran", 4.60, 16.5),
    (80763, "Antarès", 16.49, -26.4), (65474, "Spica", 13.42, -11.2), (37826, "Pollux", 7.76, 28.0),
    (113368, "Fomalhaut", 22.96, -29.6), (102098, "Deneb", 20.69, 45.3), (49669, "Régulus", 10.14, 12.0),
    (36850, "Castor", 7.58, 31.9), (11767, "Étoile polaire", 2.53, 89.3), (17702, "Pléiades", 3.79, 24.1),
    (65378, "Mizar", 13.40, 54.9), (57632, "Denebola", 11.82, 14.6), (9884, "Hamal", 2.12, 23.5),
    (14576, "Algol", 3.14, 41.0), (95947, "Albireo", 19.51, 28.0), (46390, "Alphard", 9.46, -8.7),
]

FRENCH = dict(zip(
    "And Ant Aps Aqr Aql Ara Ari Aur Boo Cae Cam Cnc CVn CMa CMi Cap Car Cas Cen Cep Cet Cha Cir Col Com "
    "CrA CrB Crv Crt Cru Cyg Del Dor Dra Equ Eri For Gem Gru Her Hor Hya Hyi Ind Lac Leo LMi Lep Lib Lup "
    "Lyn Lyr Men Mic Mon Mus Nor Oct Oph Ori Pav Peg Per Phe Pic Psc PsA Pup Pyx Ret Sge Sgr Sco Scl Sct "
    "Ser Sex Tau Tel Tri TrA Tuc UMa UMi Vel Vir Vol Vul".split(),
    ["Andromède", "Machine pneumatique", "Oiseau de paradis", "Verseau", "Aigle", "Autel", "Bélier", "Cocher",
     "Bouvier", "Burin", "Girafe", "Cancer", "Chiens de chasse", "Grand Chien", "Petit Chien", "Capricorne",
     "Carène", "Cassiopée", "Centaure", "Céphée", "Baleine", "Caméléon", "Compas", "Colombe",
     "Chevelure de Bérénice", "Couronne australe", "Couronne boréale", "Corbeau", "Coupe", "Croix du Sud",
     "Cygne", "Dauphin", "Dorade", "Dragon", "Petit Cheval", "Éridan", "Fourneau", "Gémeaux", "Grue",
     "Hercule", "Horloge", "Hydre", "Hydre mâle", "Indien", "Lézard", "Lion", "Petit Lion", "Lièvre",
     "Balance", "Loup", "Lynx", "Lyre", "Table", "Microscope", "Licorne", "Mouche", "Règle", "Octant",
     "Ophiuchus", "Orion", "Paon", "Pégase", "Persée", "Phénix", "Peintre", "Poissons", "Poisson austral",
     "Poupe", "Boussole", "Réticule", "Flèche", "Sagittaire", "Scorpion", "Sculpteur", "Écu", "Serpent",
     "Sextant", "Taureau", "Télescope", "Triangle", "Triangle austral", "Toucan", "Grande Ourse",
     "Petite Ourse", "Voiles", "Vierge", "Poisson volant", "Petit Renard"]))


def ra16(deg):
    return round(deg % 360 / 360 * 65536) % 65536


def dec16(deg):
    return round(deg / 90 * 32767)


def upper(s):       # Python's keeps the accents, as French capitals should
    return s.upper()


def main():
    stars = json.load(open(sys.argv[1]))["features"]
    lines = json.load(open(sys.argv[2]))["features"]
    assert len(FRENCH) == 88
    wanted = {hip for hip, *_ in NAMED}
    keep = sorted((f for f in stars if f["properties"]["mag"] <= MAG or f["id"] in wanted),
                  key=lambda f: f["properties"]["mag"])
    index = {f["id"]: i for i, f in enumerate(keep)}
    out = [
        "/* Made by generate.py from d3-celestial's data (Olaf Frohn, BSD 3-clause: LICENSE): do not edit. */",
        "/* the stars, brightest first: right ascension (65536 a turn), declination (32767: 90 degrees),",
        " * (magnitude + 2) * 25, B-V colour * 50 + 25 */",
        "static const struct { uint16_t ra; int16_t dec; uint8_t mag, bv; } cat[] = {",
    ]
    row = []
    for f in keep:
        ra, dec = f["geometry"]["coordinates"]
        try:
            bv = float(f["properties"]["bv"])
        except ValueError:
            bv = 0.4
        row.append("{%d,%d,%d,%d}," % (ra16(ra), dec16(dec), round((f["properties"]["mag"] + 2) * 25),
                                       max(0, min(255, round(bv * 50 + 25)))))
        if len(row) == 6:
            out.append("\t" + " ".join(row))
            row = []
    out += ["\t" + " ".join(row), "};", "",
            "/* the stars with a name: their number above */",
            "static const struct { uint16_t star; const char *name; } named[] = {"]
    for hip, name, hours, dec in sorted(NAMED, key=lambda n: index[n[0]]):
        at = keep[index[hip]]["geometry"]["coordinates"]
        off = math.hypot(((at[0] - hours * 15 + 180) % 360 - 180) * math.cos(math.radians(dec)), at[1] - dec)
        assert off < 0.3, (name, at)
        out.append('\t{ %d, "%s" },' % (index[hip], name))
    out += ["};", "", "/* the constellations' lines: from ra, dec to ra, dec, as above */",
            "static const struct { uint16_t ra1; int16_t dec1; uint16_t ra2; int16_t dec2; } seg[] = {"]
    cons, n = [], 0
    for f in sorted(lines, key=lambda f: int(f["properties"]["rank"])):
        first = n
        for line in f["geometry"]["coordinates"]:
            for a, b in zip(line, line[1:]):
                out.append("\t{%d,%d,%d,%d}," % (ra16(a[0]), dec16(a[1]), ra16(b[0]), dec16(b[1])))
                n += 1
        cons.append('\t{ "%s", %s, %d, %d },' % (upper(FRENCH[f["id"][:3]]), f["properties"]["rank"], first, n - first))
    out += ["};", "", "/* the constellations, the best known first (rank 1 to 3): their first line and how many */",
            "static const struct { const char *name; uint8_t rank; uint16_t first, n; } con[] = {"] + cons + ["};"]
    print("\n".join(out))
    print("%d stars, %d lines, %d constellations" % (len(keep), n, len(cons)), file=sys.stderr)


main()
