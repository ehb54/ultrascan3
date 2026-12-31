#!/usr/bin/env python3
"""Derives a multi-wavelength intensity run from a us_gmp_baseline record, for seed-autoflow-fixture.py.

  make-mwl-fixture.py BASELINE_DIR SOURCE_DIR OUT_DIR [EDIT_WAVELENGTH]

SOURCE_DIR holds one run's intensity .auc files with several wavelengths per channel and its time state. Its
channels take the baseline's channels in order, its files the baseline's run name, and its time state replaces the
baseline's. The protocol's ranges list the source's wavelengths and the profile's wvl_edit becomes EDIT_WAVELENGTH
(default: the middle one).
"""
import json
import os
import re
import shutil
import struct
import sys
import zlib


def auc_in_cell(data, cell, channel):
    """The .auc with its cell and channel bytes changed and its checksum redone."""
    b = bytearray(data[:-4])
    b[8] = cell
    b[9] = ord(channel)
    return bytes(b) + struct.pack("<I", zlib.crc32(bytes(b), 0xFFFFFFFF))


def main():
    base, source, out = sys.argv[1:4]
    rows = json.load(open(os.path.join(base, "21-lims-submission-rows.json")))
    proto = rows["protocol"][0]
    prof = rows["analysisprofile"][0]
    af = rows["autoflow"][0]

    aucs = sorted(n for n in os.listdir(source) if n.endswith(".auc") and ".RI." in n)
    src_channels = sorted({tuple(n.split(".")[-4:-2]) for n in aucs})
    waves = sorted({int(n.split(".")[-2]) for n in aucs})
    edit = int(sys.argv[4]) if len(sys.argv) > 4 else waves[len(waves) // 2]

    src = os.path.join(base, "export")
    names = sorted(os.listdir(src))
    run_name = names[0].split(".RI.")[0].split(".time_state")[0]
    base_channels = sorted({tuple(n.split(".")[-4:-2]) for n in names if ".RI." in n})
    if len(src_channels) > len(base_channels):
        sys.exit("The source has more channels than the baseline")
    cmap = dict(zip(src_channels, base_channels))

    # Protocol: every range lists the source's wavelengths
    lams = "".join('\n                <wavelength lambda="%d"/>' % w for w in waves)
    proto["xml"] = re.sub(r'(<range [^>]*>)(\s*<wavelength lambda="[^"]*"/>)+', lambda m: m.group(1) + lams,
                          proto["xml"])
    prof["xml"] = re.sub(r'wvl_edit="[^"]*"', 'wvl_edit="%d"' % edit, prof["xml"])
    for r in rows["autoflowReport"]:
        r["wavelength"] = str(edit)
    af["tripleNum"] = str(len(base_channels) * len(waves))

    dst = os.path.join(out, "export")
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(dst)
    for n in aucs:
        cell, channel = cmap[tuple(n.split(".")[-4:-2])]
        name = "%s.RI.%s.%s.%s.auc" % (run_name, cell, channel, n.split(".")[-2])
        data = open(os.path.join(source, n), "rb").read()
        open(os.path.join(dst, name), "wb").write(auc_in_cell(data, int(cell), channel))
    for ext in ("tmst", "xml"):
        t = [n for n in os.listdir(source) if n.endswith(".time_state." + ext)]
        shutil.copy(os.path.join(source, t[0]), os.path.join(dst, "%s.time_state.%s" % (run_name, ext)))
    json.dump(rows, open(os.path.join(out, "21-lims-submission-rows.json"), "w"), indent=1)


if __name__ == "__main__":
    main()
