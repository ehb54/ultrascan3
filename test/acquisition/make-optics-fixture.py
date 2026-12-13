#!/usr/bin/env python3
"""Derives an interference or combined run from a us_gmp_baseline record, for seed-autoflow-fixture.py.

  make-optics-fixture.py BASELINE_DIR IP_AUC OUT_DIR ip|ri_ip [IP_TIME_STATE]

The protocol's channels get Rayleigh interference optics (in place of UV/visible for ip, beside it for ri_ip), and
the analysis profile gets the Interf. channels the profile editor writes for them, each with its own report. The
interference file IP_AUC is moved to the baseline's first cell and channel and named with the baseline's run name.
For ip, IP_TIME_STATE (the .tmst beside its .xml) replaces the baseline's time state, so it matches the scans.
"""
import json
import os
import re
import shutil
import struct
import sys
import uuid
import zlib


def auc_in_cell(data, cell, channel):
    """The .auc with its cell and channel bytes changed and its checksum redone."""
    b = bytearray(data[:-4])
    b[8] = cell
    b[9] = ord(channel)
    return bytes(b) + struct.pack("<I", zlib.crc32(bytes(b), 0xFFFFFFFF))


def main():
    base, ip_auc, out, optics = sys.argv[1:5]
    ip_tmst = sys.argv[5] if len(sys.argv) > 5 else None
    rows = json.load(open(os.path.join(base, "21-lims-submission-rows.json")))
    proto = rows["protocol"][0]
    prof = rows["analysisprofile"][0]
    af = rows["autoflow"][0]

    # Protocol: interference on every channel's optics
    if optics == "ip":
        proto["xml"] = proto["xml"].replace('scan1="UV/visible"', 'scan1="" scan2="Rayleigh Interference"')
    else:
        proto["xml"] = proto["xml"].replace('scan1="UV/visible"', 'scan1="UV/visible" scan2="Rayleigh Interference"')

    # Profile: an Interf. entry for each UV/vis. one, with its own report at 660 nm
    reports = {r["reportID"]: r for r in rows["autoflowReport"]}
    next_id = max(int(k) for k in reports) + 1
    lines = []
    for line in prof["xml"].split("\n"):
        if "UV/vis." not in line:
            lines.append(line)
            continue
        ip_line = line.replace("UV/vis.", "Interf.")
        if "load_volume=" in line:
            ip_line = re.sub(r'wvl_edit="[^"]*"', 'wvl_edit="660"', ip_line)
            old = re.search(r'report_id="(\d+)"', line).group(1)
            report = dict(reports[old])
            report["wavelength"] = "660"
            report["channelName"] = report["channelName"].replace("UV/vis.", "Interf.")
            if optics == "ri_ip":
                report["reportID"] = str(next_id)
                report["reportGUID"] = str(uuid.uuid5(uuid.NAMESPACE_OID, "fixture-report-%d" % next_id))
                ip_line = re.sub(r'report_id="\d+"', 'report_id="%d"' % next_id, ip_line)
                ip_line = re.sub(r'report_guid="[^"]*"', 'report_guid="%s"' % report["reportGUID"], ip_line)
                rows["autoflowReport"].append(report)
                next_id += 1
            else:
                reports[old].update(report)
        if optics == "ri_ip":
            lines.append(line)
        lines.append(ip_line)
    prof["xml"] = "\n".join(lines)

    channels = len(re.findall(r'<optical_system ', proto["xml"]))
    cells_ip = str(channels // 2)
    af["cellChNum"] = cells_ip if optics == "ip" else "IP:%s,RI:%d" % (cells_ip, channels)
    af["tripleNum"] = cells_ip if optics == "ip" else "IP:%s,RI:%s" % (cells_ip, af["tripleNum"])

    # Data: the interference file in the first cell and channel, under the baseline's run name
    src = os.path.join(base, "export")
    dst = os.path.join(out, "export")
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(dst)
    names = sorted(os.listdir(src))
    run_name = names[0].split(".RI.")[0].split(".time_state")[0]
    first = next(n for n in names if ".RI." in n)
    cell, channel = int(first.split(".")[-4]), first.split(".")[-3]
    for n in names:
        if optics == "ip" and (".RI." in n or (ip_tmst and ".time_state." in n)):
            continue
        shutil.copy(os.path.join(src, n), os.path.join(dst, n))
    ip_name = "%s.IP.%d.%s.660.auc" % (run_name, cell, channel)
    open(os.path.join(dst, ip_name), "wb").write(auc_in_cell(open(ip_auc, "rb").read(), cell, channel))
    if optics == "ip" and ip_tmst:
        shutil.copy(ip_tmst, os.path.join(dst, run_name + ".time_state.tmst"))
        shutil.copy(ip_tmst[:-len(".tmst")] + ".xml", os.path.join(dst, run_name + ".time_state.xml"))
    json.dump(rows, open(os.path.join(out, "21-lims-submission-rows.json"), "w"), indent=1)


if __name__ == "__main__":
    main()
