#!/usr/bin/env python3
"""Regression tests for us_mpi_analysis.

Each case builds an HPC job archive (synthetic data written by
us_mpi_testdata plus an hpcrequest XML in the format the LIMS writes), runs
us_mpi_analysis under mpirun and reduces the result archive to a JSON summary
of every fitted model (RMSD and solute distribution) and noise vector.  The
summary is compared with the stored baseline in baseline/<case>.json.

Input cases (INPUT_CASES) run a regression case with a modified job --
defective or incomplete input, other command-line arguments -- and check how
us_mpi_analysis handles it: an orderly abort with a given message, values in
job_statistics.xml, or a result equal to that of another case.

Commands:
  check  <case>...   run cases and compare with the baselines
  update <case>...   run cases and (re)write the baselines
  list               print the case names

A case with a "baseline" entry has no baseline of its own:  it must give
the result of the named case (the same fit with another layout or input),
and "update" checks it instead of writing a file.

Use "all" as the case name to select every case, "input" for the input
cases.
"""

import argparse
import json
import math
import os
import re
import shutil
import signal
import subprocess
import sys
import tarfile
import xml.etree.ElementTree as ET
from pathlib import Path

HERE = Path(__file__).resolve().parent
BASELINE_DIR = HERE / "baseline"

# Dataset descriptors: (runID, cell, noise seed, concentration scale) and
# optionally a dict of us_mpi_testdata options ("scans": scan count,
# "nobottom": edit without <bottom>, "noise": noise sigma, "species": list
# of (s in S, f/f0, concentration) replacing the default sample, "cosed":
# simulate in a co-sedimenting buffer) and of job entries of the dataset
# ("cosed_components": <cosedcomponent> attributes of its buffer,
# "band_volume"; also accepted per case).  The experiment constants live in
# us_mpi_testdata.cpp.

# The CsCl salt of us_mpi_testdata's "cosed" buffer, as a LIMS job gives it:
# s in S, D in 1e-6 cm^2/s
CSCL = {"id": "1", "name": "CsCl", "overlay": "0", "conc": "1.0",
        "s": "1.2", "D": "10.0", "vbar": "0.251",
        "dens": "0.998234 0 0.12 0 0 0", "visc": "1.00194 0 0.05 0 0 0"}
SALT = {"cosed": True, "cosed_components": [CSCL]}
# The same CsCl as a lower layer which only diffuses, in a band-forming run
# ("codiff"), with scan temperatures ramped from and to "temp"
CSCL_CODIFF = dict(CSCL, s="0.0")
CODIFF = {"codiff": True, "cosed_components": [CSCL_CODIFF],
          "band_volume": "0.015"}

DS_A = ("regA", 1, 11, 1.0)
DS_B = ("regA", 2, 23, 0.6)
# 31 x 185 points:  an odd number of Monte Carlo deviates per iteration
DS_ODD = ("regA", 1, 11, 1.0, {"scans": 31})
DS_NOBOTTOM = ("regA", 1, 11, 1.0, {"nobottom": True})
# DS_B scanned more often, so its scan times differ from DS_A's
DS_B_OFTEN = ("regA", 2, 23, 0.6, {"interval": 150})
DS_A_DILUTE = ("regA", 1, 11, 0.5)
DS_B_DILUTE = ("regA", 2, 23, 0.5)
DS_SALT = ("regS", 1, 31, 1.0, SALT)
DS_B_SALT = ("regA", 2, 23, 0.6, SALT)
# A second salt run with less salt:  it cannot share DS_SALT's table
DS_SALT_LESS = ("regS", 2, 37, 1.0,
                dict(SALT, salt=0.8, cosed_components=[dict(CSCL, conc="0.8")]))
# A warming and a cooling run with the same mean temperature and scan times
RAMP = dict(CODIFF, noise=0.0, species=[(5.0, 1.4, 0.5)])
DS_WARM = ("regT", 1, 41, 1.0, dict(RAMP, temp=(15, 25)))
DS_COOL = ("regT", 2, 41, 1.0, dict(RAMP, temp=(25, 15)))

GRID_2DSA = {
    "s_min": "1.0", "s_max": "10.0",
    "ff0_min": "1.0", "ff0_max": "3.0",
    "s_grid_points": "36", "ff0_grid_points": "12",
    "uniform_grid": "3",
    "max_iterations": "1", "mc_iterations": "1",
    "tinoise_option": "0", "rinoise_option": "0",
    "meniscus_points": "1", "meniscus_range": "0.0", "fit_mb_select": "0",
    "debug_level": "0", "seed": "4711",
}

# GA buckets bracket the three simulated species (s in S, f/f0).
GA_BUCKETS = [(1.5, 3.5, 1.0, 1.6), (3.5, 5.5, 1.3, 2.0), (5.5, 8.5, 1.7, 2.6)]

GA_PARAMS = {
    "population": "30", "generations": "15", "crossover": "50",
    "mutation": "50", "plague": "4", "elitism": "2",
    "migration": "3", "regularization": "5",
    "conc_threshold": "0.000001", "s_grid": "100", "k_grid": "100",
    "mutate_sigma": "2", "p_mutate_s": "20", "p_mutate_k": "20",
    "p_mutate_sk": "20", "minimize_opt": "0",
    "mc_iterations": "1", "tinoise_option": "0", "rinoise_option": "0",
    "debug_level": "0", "seed": "4711",
}

# The GA mutation parameters and the defaults us_mpi_analysis documents for
# them (us_mpi_analysis.cpp, "Set some defaults")
GA_MUTATION_KEYS = ("mutate_sigma", "p_mutate_s", "p_mutate_k", "p_mutate_sk")
GA_MUTATION_DEFAULTS = {"mutate_sigma": "2.0", "p_mutate_s": "20",
                        "p_mutate_k": "20", "p_mutate_sk": "20"}


def without(params, keys):
    return {k: v for k, v in params.items() if k not in keys}


CASES = {
    "2dsa_basic": {
        "method": "2DSA", "datasets": [DS_A], "np": 2,
        "params": dict(GRID_2DSA),
    },
    "2dsa_refine": {
        "method": "2DSA", "datasets": [DS_A], "np": 2,
        "params": dict(GRID_2DSA, max_iterations="3"),
    },
    "2dsa_mc": {
        "method": "2DSA", "datasets": [DS_A], "np": 2,
        "params": dict(GRID_2DSA, mc_iterations="3"),
    },
    "2dsa_mc_pmasters": {
        "method": "2DSA", "datasets": [DS_A], "np": 6, "mgroupcount": 2,
        "params": dict(GRID_2DSA, mc_iterations="4"),
    },
    "2dsa_mc_pmasters3": {
        # Iterations 2 and 3 are the last ones of their groups
        "method": "2DSA", "datasets": [DS_A], "np": 9, "mgroupcount": 3,
        "params": dict(GRID_2DSA, mc_iterations="4"),
    },
    "2dsa_mc_pmasters_idle": {
        # More master groups than Monte Carlo iterations
        "method": "2DSA", "datasets": [DS_A], "np": 9, "mgroupcount": 3,
        "params": dict(GRID_2DSA, mc_iterations="2"),
    },
    "2dsa_mc_pmasters_uneven": {
        # 10 ranks do not split into 3 groups:  runs as 2 groups of 5
        "method": "2DSA", "datasets": [DS_A], "np": 10, "mgroupcount": 3,
        "params": dict(GRID_2DSA, mc_iterations="3"), "baseline": "2dsa_mc",
    },
    "2dsa_mc_odd": {
        "method": "2DSA", "datasets": [DS_ODD], "np": 2,
        "params": dict(GRID_2DSA, mc_iterations="3"),
    },
    "2dsa_mc_odd_pmasters": {
        # Each iteration's data must not depend on the deviates the group
        #  master drew before
        "method": "2DSA", "datasets": [DS_ODD], "np": 6, "mgroupcount": 2,
        "params": dict(GRID_2DSA, mc_iterations="3"),
        "baseline": "2dsa_mc_odd",
    },
    "2dsa_meniscus": {
        "method": "2DSA", "datasets": [DS_A], "np": 2,
        "params": dict(GRID_2DSA, meniscus_points="3", meniscus_range="0.04",
                       fit_mb_select="1"),
    },
    "2dsa_bottom": {
        "method": "2DSA", "datasets": [DS_A], "np": 2,
        "params": dict(GRID_2DSA, meniscus_points="3", meniscus_range="0.04",
                       fit_mb_select="2"),
    },
    "2dsa_meniscus_nobottom": {
        # Edit without <bottom>:  the stretched centerpiece bottom is used
        "method": "2DSA", "datasets": [DS_NOBOTTOM], "np": 2,
        "params": dict(GRID_2DSA, meniscus_points="3", meniscus_range="0.04",
                       fit_mb_select="1"),
        "baseline": "2dsa_meniscus",
    },
    "2dsa_menbot": {
        "method": "2DSA", "datasets": [DS_A], "np": 2,
        "params": dict(GRID_2DSA, meniscus_points="3", meniscus_range="0.04",
                       fit_mb_select="3"),
    },
    "2dsa_composite_menbot": {
        "method": "2DSA", "datasets": [DS_A, DS_B], "np": 2,
        "params": dict(GRID_2DSA, meniscus_points="2", meniscus_range="0.04",
                       fit_mb_select="3"),
    },
    "2dsa_composite_menbot_pmasters": {
        "method": "2DSA", "datasets": [DS_A, DS_B], "np": 6, "mgroupcount": 2,
        "params": dict(GRID_2DSA, meniscus_points="2", meniscus_range="0.04",
                       fit_mb_select="3"),
    },
    "2dsa_timestate": {
        # Timestate file given (as in every LIMS job), at 1-second intervals
        "method": "2DSA", "datasets": [DS_A], "np": 2,
        "params": dict(GRID_2DSA), "timestate": "given",
    },
    "2dsa_composite_timestate": {
        "method": "2DSA", "datasets": [DS_A, DS_B], "np": 2,
        "params": dict(GRID_2DSA), "timestate": "given",
    },
    "2dsa_noise": {
        "method": "2DSA", "datasets": [DS_A], "np": 2,
        "params": dict(GRID_2DSA, tinoise_option="1", rinoise_option="1"),
    },
    "2dsa_customgrid": {
        "method": "2DSA-CG", "datasets": [DS_A], "np": 2,
        "params": dict(GRID_2DSA, CG_model="regression.cgrid.model.xml"),
        "cgrid": "regression.cgrid.model.xml",
    },
    "2dsa_global": {
        "method": "2DSA", "datasets": [DS_A, DS_B], "np": 2,
        "params": dict(GRID_2DSA), "global_fit": True,
    },
    "2dsa_global_mc": {
        # Monte Carlo residuals span all datasets after the global write
        "method": "2DSA", "datasets": [DS_A, DS_B], "np": 2,
        "params": dict(GRID_2DSA, mc_iterations="3"), "global_fit": True,
    },
    "2dsa_composite": {
        "method": "2DSA", "datasets": [DS_A, DS_B], "np": 2,
        "params": dict(GRID_2DSA),
    },
    "2dsa_composite_pmasters": {
        "method": "2DSA", "datasets": [DS_A, DS_B], "np": 6, "mgroupcount": 2,
        "params": dict(GRID_2DSA),
    },
    "2dsa_composite_pmasters_np4": {
        # 4 ranks leave no worker for group 0 with 2 groups:  one master
        "method": "2DSA", "datasets": [DS_A, DS_B], "np": 4, "mgroupcount": 3,
        "params": dict(GRID_2DSA), "baseline": "2dsa_composite",
    },
    "2dsa_composite_mc": {
        "method": "2DSA", "datasets": [DS_A, DS_B], "np": 2,
        "params": dict(GRID_2DSA, mc_iterations="3"),
    },
    "2dsa_composite_mc_pmasters": {
        "method": "2DSA", "datasets": [DS_A, DS_B], "np": 6, "mgroupcount": 2,
        "params": dict(GRID_2DSA, mc_iterations="3"),
        "baseline": "2dsa_composite_mc",
    },
    "2dsa_composite_meniscus": {
        "method": "2DSA", "datasets": [DS_A, DS_B], "np": 2,
        "params": dict(GRID_2DSA, meniscus_points="3", meniscus_range="0.04",
                       fit_mb_select="1"),
    },
    "2dsa_composite_meniscus_pmasters": {
        "method": "2DSA", "datasets": [DS_A, DS_B], "np": 6, "mgroupcount": 2,
        "params": dict(GRID_2DSA, meniscus_points="3", meniscus_range="0.04",
                       fit_mb_select="1"),
    },
    "2dsa_refine_np4": {
        "method": "2DSA", "datasets": [DS_A], "np": 4,
        "params": dict(GRID_2DSA, max_iterations="3"),
    },
    "2dsa_mc_np4": {
        "method": "2DSA", "datasets": [DS_A], "np": 4,
        "params": dict(GRID_2DSA, mc_iterations="3"),
    },
    "pcsa_sl": {
        "method": "PCSA", "datasets": [DS_A], "np": 2,
        "params": {
            "curve_type": "SL", "solute_type": "013.skv",
            "x_min": "1.0", "x_max": "10.0", "y_min": "1.0", "y_max": "3.0",
            "z_value": "0.0", "vars_count": "6", "curves_points": "10",
            "gfit_iterations": "1", "thr_deltr_ratio": "0.0001",
            "max_iterations": "1", "mc_iterations": "1",
            "tikreg_option": "0", "tikreg_alpha": "0.0",
            "tinoise_option": "0", "rinoise_option": "0",
            "debug_level": "0", "seed": "4711",
        },
    },
    "ga_basic": {
        "method": "GA", "datasets": [DS_A], "np": 4,
        "params": dict(GA_PARAMS),
        "buckets": GA_BUCKETS,
    },
    "ga_np2": {
        "method": "GA", "datasets": [DS_A], "np": 2,
        "params": dict(GA_PARAMS),
        "buckets": GA_BUCKETS,
    },
    "dmga_basic": {
        "method": "DMGA", "datasets": [DS_A], "np": 2,
        "params": dict(GA_PARAMS, DC_model="regression.dmga.model.xml"),
        "dmga": "regression.dmga.model.xml",
    },
    "dmga_global": {
        "method": "DMGA", "datasets": [DS_A, DS_B], "np": 2,
        "params": dict(GA_PARAMS, DC_model="regression.dmga.model.xml"),
        "dmga": "regression.dmga.model.xml", "global_fit": True,
    },
    "dmga_global_dilute": {
        # Both datasets load about half the total of dmga_global's first one:
        # the constraints are in OD, not fractions of the total
        "method": "DMGA", "datasets": [DS_A_DILUTE, DS_B_DILUTE], "np": 2,
        "params": dict(GA_PARAMS, DC_model="regression.dmga.model.xml"),
        "dmga": "regression.dmga.model.xml", "global_fit": True,
        "dmga_loading": 0.5,
    },
    "dmga_global_mc": {
        # Monte Carlo data for the second dataset must come from its own
        # scans, which are at other times than the first one's
        "method": "DMGA", "datasets": [DS_A, DS_B_OFTEN], "np": 2,
        "params": dict(GA_PARAMS, DC_model="regression.dmga.model.xml",
                       generations="40", mc_iterations="3"),
        "dmga": "regression.dmga.model.xml", "global_fit": True,
    },
}

# ---------------------------------------------------------------------------
# Input cases
# ---------------------------------------------------------------------------

HPC_XML = "hpcrequest-local-regression-1.xml"


def no_hpc_xml(inputs):
    # Rename the hpcrequest file so that it does not match hpc*.xml
    (inputs / HPC_XML).rename(inputs / ("job-" + HPC_XML))


def second_hpc_xml(inputs):
    # Another hpcrequest file; it would abort (unknown method) if read
    text = (inputs / HPC_XML).read_text()
    (inputs / "hpcrequest-local-other-2.xml").write_text(
        re.sub(r'method="[^"]*"', 'method="2DXA"', text, count=1))


def unreadable_hpc_xml(inputs):
    # A directory matches the hpc*.xml pattern but cannot be opened as a file
    path = inputs / HPC_XML
    path.unlink()
    path.mkdir()


def jobxml_file(truncate=False, **entries):
    """A jobxmlfile.xml with the given Header entries (task_parse format).

    With truncate, the file ends inside the Header."""
    def prepare(inputs):
        root = ET.Element("Message")
        header = ET.SubElement(root, "Header")
        for key, value in entries.items():
            ET.SubElement(header, key).text = str(value)
        ET.SubElement(root, "Body")
        ET.indent(root)
        text = ET.tostring(root, encoding="unicode")
        if truncate:
            text = text[:text.index("</Header>")]
        (inputs / "jobxmlfile.xml").write_text(text)
    return prepare


def empty_cgrid_model(inputs):
    # A custom grid model without solutes (no analyte elements)
    path = inputs / CASES["2dsa_customgrid"]["cgrid"]
    tree = ET.parse(path)
    for parent in tree.iter():
        for child in list(parent):
            if child.tag == "analyte":
                parent.remove(child)
    tree.write(path, encoding="unicode")


def set_method(method):
    def edit(text):
        return re.sub(r'method="[^"]*"', 'method="%s"' % method, text, count=1)
    return edit


def truncate_after_first_dataset(text):
    # As a file cut off in transfer: the second dataset is missing entirely
    end = text.index("</dataset>") + len("</dataset>")
    return text[:end] + "\n"


def input_case(base, **changes):
    case = dict(CASES[base], base=base)
    if "params" in changes and callable(changes["params"]):
        changes["params"] = changes["params"](case["params"])
    case.update(changes)
    return case


# Each input case documents one defect of the input handling.  "expect":
#   abort       regex the ***ABORTED*** message must match (orderly abort)
#   statistics  attribute values required in job_statistics.xml
#   same_as     case whose result this run must reproduce exactly
#   finite      all fitted values must be finite numbers
#   loose_vs    case whose RMSD this run must not exceed by more than 15 %
#   log         regex the run log must match
#   log_absent  regex the run log must not match
#   log_max     {regex with a number group: limit}; each match must not exceed it
#   log_min     {regex with a number group: limit}; each match must reach it
#   log_count_between  {regex: (lo, hi)}; from lo to hi matches
#   s_mean_range  (lo, hi) in S:  every model's signal-weighted mean s
#   mc_variance_vs_ref  (triple, REF_CASES name, rel. tol.):  the variance
#               of the triple's combined Monte Carlo model in
#               analysis_files.txt must agree with the reference run's
#   rmsd_below  the fit RMSD must be below this value
#   rmsd_above  the fit RMSD must be above this value
#   within      boxes (s_min, s_max, f/f0_min, f/f0_max; s in S): every solute
#               must lie inside one of them
#   leaves      boxes:  at least one solute must lie outside all of them
#   mc_models   number of models in the single Monte Carlo model file
#   mc_models_per_file  list of model counts, one per Monte Carlo model file
#                       (file order does not matter)
#   has_noise   the result must hold noise vectors
#   log_distinct  (regex, n): at least n matches, all different
#   log_agree   (regex, regex, rel. tol.): the first numbers each matches
#               must agree
# A case with "pending" documents a defect whose fix is still to come: it is
# reported as XFAIL while it fails and as an error once it passes, so that
# the marker gets removed.
INPUT_CASES = {
    # #1316: RESULTS_MC must not leave a final READY queued at shutdown.
    "input_pcsa_mc_shutdown": input_case(
        "pcsa_sl", params=lambda p: dict(p, mc_iterations="3"),
        expect={"finite": True, "mc_models": 3}),
    "input_pcsa_mc_shutdown_uneven": input_case(
        "pcsa_sl", np=3, params=lambda p: dict(p, mc_iterations="5"),
        expect={"finite": True, "mc_models": 5}),
    "input_pcsa_mc_shutdown_idle": input_case(
        "pcsa_sl", np=4, params=lambda p: dict(p, mc_iterations="2"),
        expect={"finite": True, "mc_models": 2}),
    "input_pcsa_mc_shutdown_pmasters": input_case(
        "pcsa_sl", datasets=[DS_A, DS_B], np=6, mgroupcount=2,
        params=lambda p: dict(p, mc_iterations="3"),
        expect={"finite": True, "mc_models_per_file": [3, 3]}),
    # A9: an abort before the inputs are read archives and removes the
    #     files of the work directory (the job's input files)
    "input_hpcxml_missing": input_case(
        "2dsa_basic", prepare=no_hpc_xml,
        expect={"abort": r"Could not find unique hpc input file"}),
    # A1: unreadable hpcrequest file -> MPI_Finalize, then execution goes on
    "input_hpcxml_unreadable": input_case(
        "2dsa_basic", prepare=unreadable_hpc_xml,
        expect={"abort": r"Cannot open .*hpcrequest"}),
    # A2: a jobxmlfile.xml without walltime resets -walltime to 1440
    "input_walltime_jobxml_without": input_case(
        "2dsa_basic", prepare=jobxml_file(queue="normal"),
        expect={"statistics": {"maxwalltime": "60"}}),
    # A2: the command line takes precedence over the job xml
    "input_walltime_cmdline_precedence": input_case(
        "2dsa_basic", prepare=jobxml_file(walltime="30"),
        expect={"statistics": {"maxwalltime": "60"}}),
    # A3/A6: GA mutation defaults are never applied
    "input_ga_mutation_defaults": input_case(
        "ga_np2", params=lambda p: without(p, GA_MUTATION_KEYS),
        expect={"same_as": "ga_np2"}),
    # A3: DMGA reads mutate_sigma before its default is set
    "input_dmga_sigma_default": input_case(
        "dmga_basic", params=lambda p: without(p, ("mutate_sigma",)),
        expect={"same_as": "dmga_basic"}),
    # A4: a flotation (negative s) GA bucket gives log10 of a negative value
    "input_ga_negative_bucket": input_case(
        "ga_np2", buckets=GA_BUCKETS + [(-3.0, -1.0, 1.0, 2.0)],
        expect={"finite": True, "loose_vs": "ga_np2"}),
    # A5: rotor_stretch with one value is indexed past its end
    "input_rotor_stretch_short": input_case(
        "2dsa_basic", rotor_stretch="0",
        expect={"abort": r"rotor_stretch"}),
    # A8: an XML file cut off after the first of two datasets is run as a
    #     single-dataset fit
    "input_xml_truncated": input_case(
        "2dsa_global", edit_xml=truncate_after_first_dataset,
        expect={"abort": r"XML"}),
    # A8: a job xml file cut off inside its Header
    "input_jobxml_truncated": input_case(
        "2dsa_basic", prepare=jobxml_file(truncate=True, walltime="30"),
        expect={"abort": r"XML"}),

    # A10: a timestate file listed but not in the archive was not created:
    #      ranks ran with different speed profiles
    "input_timestate_missing": input_case(
        "2dsa_timestate", timestate="missing", debug_log=True,
        expect={"same_as": "2dsa_timestate",
                "log_absent": r"timestate file does not exist"}),

    # Two hpcrequest files: not unique without -hpcrequest, the one named
    #  with it
    "input_hpcxml_two": input_case(
        "2dsa_basic", prepare=second_hpc_xml,
        expect={"abort": r"Could not find unique hpc input file"}),
    "input_hpcxml_named": input_case(
        "2dsa_basic", prepare=second_hpc_xml,
        args=["-walltime", "60", "-mgroupcount", "1", "-hpcrequest", HPC_XML],
        expect={"same_as": "2dsa_basic"}),

    # D2: an abort on the master alone, during the run: abort() waited in a
    #     barrier the workers never reach.  Only the master reads the
    #     custom grid model.
    "input_master_abort": input_case(
        "2dsa_customgrid", prepare=empty_cgrid_model, timeout=90,
        expect={"abort": r"no solutes"}),
    # One process: the master waited for workers that do not exist
    "input_single_rank": input_case(
        "2dsa_basic", np=1, timeout=60,
        expect={"abort": r"at least 2 processes"}),
    # D2: a data read failing on one worker only (test hook in debug_text)
    "input_load_fails_on_worker": input_case(
        "2dsa_basic", params=lambda p: dict(p, debug_text="fail_load_rank=1"),
        timeout=90, expect={"abort": r"Bad data file.*rank 1"}),

    # Validation of job parameters (US_MPI_JobConfig::validate)
    "input_invalid_number": input_case(
        "2dsa_basic", params=lambda p: dict(p, s_max="ten"),
        expect={"abort": r"s_max"}),
    "input_missing_required": input_case(
        "2dsa_basic", params=lambda p: without(p, ("s_max",)),
        expect={"abort": r"s_max"}),
    "input_unknown_method": input_case(
        "2dsa_basic", edit_xml=set_method("2DXA"),
        expect={"abort": r"2DXA"}),
    "input_meniscus_points_negative": input_case(
        "2dsa_meniscus", params=lambda p: dict(p, meniscus_points="-3"),
        expect={"abort": r"meniscus_points"}),
    "input_bucket_inverted": input_case(
        "ga_np2", buckets=GA_BUCKETS + [(9.5, 8.6, 1.0, 2.0)],
        expect={"abort": r"[Bb]ucket"}),
    "input_centerpiece_bottom_default": input_case(
        "2dsa_basic", centerpiece_bottom="7.3",
        expect={"abort": r"invalid default value of 7\.3"}),
    # An unknown parameter is reported, the run goes on
    "input_unknown_key": input_case(
        "2dsa_basic", params=lambda p: dict(p, s_mx="10.0"),
        expect={"same_as": "2dsa_basic", "log": r"[Uu]nknown parameter.*s_mx"}),
}

# A compact grid for co-sedimenting buffers, whose ASTFVM simulations take
# much longer
GRID_SALT = dict(GRID_2DSA, s_grid_points="18", ff0_grid_points="6",
                 uniform_grid="2")

# Runs which only serve as the reference of an input case; they have no
# baseline, so "check all" and "update all" do not select them
REF_CASES = {
    "2dsa_mc_b": {
        "method": "2DSA", "datasets": [DS_B], "np": 2,
        "params": dict(GRID_2DSA, mc_iterations="3"),
    },
    "2dsa_mc_b_salt": {
        "method": "2DSA", "datasets": [DS_B_SALT], "np": 2,
        "params": dict(GRID_SALT, mc_iterations="3"),
    },
}

# GA features.  One worker (np 2) makes a GA reproducible on one platform, so
# what must not change the fit can be required to reproduce ga_np2 exactly.
# The middle bucket of MISPLACED ends below the true species at s = 4.5.
MISPLACED = [(1.5, 3.5, 1.0, 1.6), (3.5, 4.2, 1.3, 2.0), (5.5, 8.5, 1.7, 2.6)]
GA_LONGER = {"population": "60", "generations": "40", "regularization": "0"}


def ga_feature(params=None, base_params=None, debug_text="", **changes):
    merged = dict(GA_PARAMS, **(base_params or {}), **(params or {}))
    if debug_text:
        own = merged.get("debug_text", "")
        merged["debug_text"] = ",".join(t for t in (own, debug_text) if t)
    return input_case("ga_np2", params=merged, debug_log=True, **changes)


FEATURE_CASES = {
    # The simulation cache must not change the fit, in any configuration
    "feature_cache_off": ga_feature(
        debug_text="SimCache=off",
        expect={"same_as": "ga_np2", "log_absent": "Simulation cache:"}),
    "feature_cache_default_policy": ga_feature(
        debug_text="SimCachePolicy=first",
        expect={"same_as": "ga_np2", "log": "Simulation cache:"}),
    # The host's size (US3_SIM_CACHE_MB) bounds a GA's default size too:
    #  64 MB for the node's 2 ranks
    "feature_cache_host_size": ga_feature(
        env={"US3_SIM_CACHE_MB": "64"},
        expect={"same_as": "ga_np2", "log": r"GA simulation cache per rank \(MB\): 32 "}),
    # A job's SimCacheMB overrides an installation default SimCache=off
    "feature_cache_job_over_default": ga_feature(
        debug_text="SimCacheMB=64", env={"US3_DEBUG_DEFAULTS": "SimCache=off"},
        expect={"same_as": "ga_np2",
                "log": r"Simulation cache: shared by the ranks of each node, 64 MB"
                       r"|GA simulation cache in each rank instead \(MB\): 32"}),
    # A job's SimCache=on keeps the cache on against a default SimCacheMB=0
    "feature_cache_on_over_default": ga_feature(
        debug_text="SimCache=on", env={"US3_DEBUG_DEFAULTS": "SimCacheMB=0"},
        expect={"same_as": "ga_np2",
                "log": r"Simulation cache: shared|GA simulation cache in each rank instead"}),
    # The "key value" form the validator accepts sets the size, too
    "feature_cache_spaced": ga_feature(
        debug_text="SimCacheMB 64",
        expect={"same_as": "ga_np2",
                "log": r"Simulation cache: shared by the ranks of each node, 64 MB"
                       r"|GA simulation cache in each rank instead \(MB\): 32"}),
    # Evicting must not change the fit either:  the smallest cap, in a run
    #  that needs about 46 MB of simulations
    "feature_cache_large": ga_feature(
        base_params=GA_LONGER, expect={"log": r" 0 evicted, 0 rejected"}),
    "feature_cache_small": ga_feature(
        debug_text="SimCacheMB=32", base_params=GA_LONGER,
        expect={"same_as": "feature_cache_large",
                "log": r"[1-9]\d* evicted, 0 rejected"}),
    "feature_cache_reused": ga_feature(
        expect={"same_as": "ga_np2", "log_min": {r"simulations reused \((\d+\.\d+)%\)": 20.0}}),
    # Normal equations:  same quality, agreement with QR for every gene
    "feature_normal": ga_feature(
        debug_text="ga_normal=1",
        expect={"loose_vs": "ga_np2",
                "log_min": {r"(\d+) fitness values from the normal equations": 1},
                "log": r" 0 from QR"}),
    "feature_normal_check": ga_feature(
        debug_text="ga_normal=1,ga_normal_check=1",
        expect={"loose_vs": "ga_np2",
                "log_max": {r"max rel\. variance diff\. ([\d.eE+-]+)": 1.0e-7,
                            r"max conc\. diff\. / total ([\d.eE+-]+)": 1.0e-5}}),
    # GA workers do not fit noise, only the master does:  with the normal
    #  equations its refinement and final fit must fall back and fit the noise
    "feature_noise_qr": ga_feature(
        {"tinoise_option": "1"}, expect={"has_noise": True}),
    "feature_normal_noise": ga_feature(
        {"tinoise_option": "1"}, debug_text="ga_normal=1",
        expect={"finite": True, "has_noise": True, "loose_vs": "feature_noise_qr",
                "log_min": {r"(\d+) fitness values from the normal equations": 1}}),
    # Absolute grid step:  points per bucket from the step (debug level 1 logs
    #  the grid), rounded so that the grid ends on the bucket edges
    "feature_grid_step": ga_feature(
        {"debug_level": "1"}, debug_text="s_step=1.0,k_step=0.25",
        expect={"within": GA_BUCKETS, "finite": True,
                "log": r"(?s)bucket 0 ns nk 3 3 .*bucket 1 ns nk 3 4 .*bucket 2 ns nk 4 5 "}),
    "feature_grid_step_one_axis": ga_feature(
        {"debug_level": "1"}, debug_text="k_step=0.25",
        expect={"within": GA_BUCKETS,
                "log": r"(?s)bucket 0 ns nk 100 3 .*bucket 2 ns nk 100 5 "}),
    # Soft buckets:  a true species outside its bucket
    "feature_hard_misplaced": ga_feature(
        base_params=GA_LONGER, buckets=MISPLACED,
        expect={"within": MISPLACED, "rmsd_above": 0.0055}),
    "feature_soft_walls": ga_feature(
        debug_text="bucket_soft=1,bucket_lambda=0", base_params=GA_LONGER, buckets=MISPLACED,
        expect={"leaves": MISPLACED, "rmsd_below": 0.0045,
                "within": [(1.0, 4.5, 1.0, 1.9), (3.15, 4.55, 1.0, 2.35), (4.0, 10.0, 1.25, 3.05)]}),
    "feature_soft_gaussian": ga_feature(
        debug_text="bucket_soft=2,bucket_lambda=0", base_params=GA_LONGER, buckets=MISPLACED,
        expect={"leaves": MISPLACED, "rmsd_below": 0.0045}),
    # Margin 0 leaves no room, and walls cost nothing inside:  as hard buckets
    "feature_soft_no_margin": ga_feature(
        debug_text="bucket_soft=1,bucket_margin=0",
        expect={"same_as": "ga_np2", "within": GA_BUCKETS}),
    # The margin limits how far a solute may go (0.1 widths, bucket 2 of 0.7)
    "feature_soft_margin": ga_feature(
        debug_text="bucket_soft=1,bucket_lambda=0,bucket_margin=0.1",
        base_params=GA_LONGER, buckets=MISPLACED,
        expect={"rmsd_above": 0.0045,
                "within": [(1.3, 3.7, 0.94, 1.66), (3.43, 4.27, 1.23, 2.07), (5.2, 8.8, 1.61, 2.69)]}),
    # A heavy prior holds each solute near its bucket centre
    "feature_soft_prior_strong": ga_feature(
        debug_text="bucket_soft=2,bucket_lambda=1000000", base_params=GA_LONGER,
        expect={"within": [(2.3, 2.7, 1.2, 1.4), (4.3, 4.7, 1.55, 1.75), (6.8, 7.2, 2.05, 2.25)]}),
    # Early termination, and running all generations
    "feature_early_stop": ga_feature(
        {"population": "10", "generations": "400", "regularization": "0"},
        expect={"log": "Early Termination"}),
    "feature_no_early_stop": ga_feature(
        {"population": "10", "generations": "150", "regularization": "0"},
        debug_text="early_stop=0",
        expect={"log_absent": "Early Termination", "log": r"for 1500 checks"}),
    # Seed 0 (the LIMS default):  every deme must get its own random
    #  sequence.  Demes with the same sequence evolve identically and report
    #  the same simulation cache use.
    "feature_seed0_demes": ga_feature(
        {"seed": "0"}, np=3,
        expect={"finite": True,
                "log_distinct": (r"Deme \d+ \d+ : \"?(Simulation cache:[^\"\n]*)", 2)}),
    # Monte Carlo:  the sigmas come from the reported (refined) model of
    #  iteration 1, the model whose simulation is the base of the synthetic
    #  data
    "feature_mc_sigma_model": ga_feature(
        {"mc_iterations": "3"},
        expect={"finite": True,
                "log": r"Gradient search refinement",
                "log_agree": (r"Fit RMSD ([\d.eE+-]+)\s+of MC_Iteration 1",
                              r"MC_Iteration 1 Simulation RMSD \"?([\d.eE+-]+)", 1.0e-4)}),
    # Parallel Monte Carlo groups refine their models too
    "feature_mc_pmasters": ga_feature(
        {"mc_iterations": "4"}, np=5, mgroupcount=2,
        expect={"finite": True,
                "log_min": {r"Gradient search refinement: fitness [\d.eE+-]+ -> ([\d.eE+-]+)": 0.0}}),
    # The default cache size stays within the job's memory limit:  64 MB
    #  for 2 ranks leaves too little for a cache
    "feature_cache_job_limit": ga_feature(
        env={"SLURM_MEM_PER_NODE": "64"},
        expect={"same_as": "ga_np2", "log_absent": "Simulation cache:",
                "log": r"cache per rank \(MB\): 0 .*job memory limit on node \(MB, 0 none\) 64 "}),
    # 2DSA had no cache before the node's cache:  without a job memory limit
    #  (where a container or Slurm sets none) it gets none, unless the host
    #  sets a size for it
    "feature_2dsa_cache_no_limit": input_case(
        "2dsa_refine_np4", debug_log=True,
        expect={"same_as": "2dsa_refine_np4",
                "log": r"Simulation caching is off: no job memory limit"
                       r"|Simulation cache: .*job memory limit [1-9]\d* MB"}),
    "feature_2dsa_cache_host_size": input_case(
        "2dsa_refine_np4", debug_log=True, env={"US3_SIM_CACHE_MB": "64"},
        expect={"same_as": "2dsa_refine_np4",
                "log": r"Simulation cache: shared by the ranks of each node, \d+ MB"}),
    # With a limit, the cache starts with the room the predicted peak leaves
    "feature_2dsa_cache_room": input_case(
        "2dsa_refine_np4", debug_log=True, params=lambda p: dict(p, debug_text="SimCacheLimitMB=8192"),
        expect={"same_as": "2dsa_refine_np4",
                "log": r"job memory limit 8192 MB; room \d+ MB for a predicted peak of [1-9]\d* MB"}),
    # Per-installation debug_text defaults (env and site file) and job overrides
    "feature_debug_defaults_env": input_case(
        "2dsa_refine_np4", debug_log=True,
        env={"US3_SIM_CACHE_MB": "64", "US3_DEBUG_DEFAULTS": "SimFloat=on,SimFloatNNLS=on"},
        expect={"finite": True,
                "log": r"(?s)Debug text: SimFloat=on \(US3_DEBUG_DEFAULTS\), SimFloatNNLS=on \(US3_DEBUG_DEFAULTS\).*readings stored as floats"}),
    "feature_debug_defaults_override": input_case(
        "2dsa_basic", debug_log=True,
        env={"US3_DEBUG_DEFAULTS": "SimFloat=on,SimFloatNNLS=on"},
        params=lambda p: dict(p, debug_text="SimFloat=off,-SimFloatNNLS"),
        expect={"same_as": "2dsa_basic",
                "log": r"Debug text: SimFloat=off \(job\)",
                "log_absent": r"SimFloatNNLS"}),
    "feature_debug_defaults_site_file": input_case(
        "2dsa_refine_np4", debug_log=True,
        env={"US3_SIM_CACHE_MB": "64"},
        site_defaults_text="# Cluster defaults\nSimFloat=on\nfail_load_rank=1\n",
        expect={"finite": True,
                "log": r"(?s)Debug text: SimFloat=on \(site defaults\).*Warning: debug_text fail_load_rank in site defaults is a test hook and is ignored.*readings stored as floats"}),
    # A wrong value is an orderly abort
    "feature_invalid_soft": input_case(
        "ga_np2", params=dict(GA_PARAMS, debug_text="bucket_soft=3"),
        expect={"abort": "bucket_soft"}),
    "feature_invalid_step": input_case(
        "ga_np2", params=dict(GA_PARAMS, debug_text="s_step=-1"),
        expect={"abort": "s_step"}),
    # The combined Monte Carlo model of a composite job is scored against its
    #  own data set, not the first one
    "feature_2dsa_composite_mc_variance": input_case(
        "2dsa_composite_mc", timeout=540,
        expect={"finite": True,
                "mc_variance_vs_ref": ("2A260", "2dsa_mc_b", 0.2)}),
    # A co-sedimenting salt:  forced onto the ASTFVM moving mesh, and the fit
    #  finds the sample (mean s 4.76 S, noise 0.004) only with the salt taken
    #  into account.  One NNLS over this grid gives RMSD 0.0040 and mean s
    #  4.77 S with the salt, 0.040 and 3.18 S without it
    "feature_2dsa_cosed_salt": input_case(
        "2dsa_basic", datasets=[DS_SALT], params=dict(GRID_SALT),
        debug_log=True, timeout=540,
        expect={"finite": True, "rmsd_below": 0.006,
                "s_mean_range": (4.5, 5.0),
                "log": r"forcing ASTFVM \+ MOVING mesh"}),
    # The co-sedimentation data are built once per meniscus point and rank,
    #  not for every job
    "feature_2dsa_cosed_meniscus": input_case(
        "2dsa_meniscus", datasets=[DS_SALT],
        params=dict(GRID_SALT, meniscus_points="3", meniscus_range="0.04",
                    fit_mb_select="1", debug_level="1"),
        debug_log=True, timeout=540,
        # 0.02 cm off the true meniscus:  RMSD 0.013 and 4.5 to 5.0 S with
        #  the salt, 0.04 and 3.0 to 3.4 S without it
        expect={"finite": True, "rmsd_below": 0.02, "s_mean_range": (4.3, 5.2),
                "log_count_between": {r"CosedData built for dataset": (4, 8)}}),
    # As feature_2dsa_composite_mc_variance with a salt in the second data set
    "feature_2dsa_cosed_composite_mc": input_case(
        "2dsa_composite_mc", datasets=[DS_A, DS_B_SALT],
        params=dict(GRID_SALT, mc_iterations="3"), timeout=540,
        expect={"finite": True,
                "mc_variance_vs_ref": ("2A260", "2dsa_mc_b_salt", 0.2)}),
    # A global fit gives each data set the gradient of its own temperature
    #  history.  Without noise, the warming and the cooling run alone fit with
    #  RMSD 1.0e-6, in the global fit too;  with the first one's gradient for
    #  both, the global fit gives 3e-4 and 5e-4
    "feature_2dsa_global_codiff_ramps": input_case(
        "2dsa_global", datasets=[DS_WARM, DS_COOL], timeout=540,
        params=dict(GRID_2DSA, s_min="4.0", s_max="6.0", s_grid_points="3",
                    ff0_min="1.2", ff0_max="1.6", ff0_grid_points="3",
                    uniform_grid="1"),
        expect={"finite": True, "rmsd_below": 1.0e-5}),
    # A global fit of data sets which cannot share a salt table builds each
    #  one's once per rank, not in every simulation.  "RSA:calc: ss size" is
    #  logged by each ASTFEM solve, here one per table (one salt) built
    "feature_2dsa_global_cosed_unequal": input_case(
        "2dsa_global", datasets=[DS_SALT, DS_SALT_LESS], timeout=540,
        params=dict(GRID_SALT, debug_level="1"), debug_log=True,
        expect={"finite": True, "rmsd_below": 0.006,
                "s_mean_range": (4.5, 5.0),
                "log_count_between": {r"RSA:calc: ss size": (4, 4)}}),
}
INPUT_CASES.update(FEATURE_CASES)

# Default comparison tolerances.  RMSD differences are relative; solute
# distribution moments are compared relative to their scale.
DEFAULT_TOL = {"rmsd_rel": 1e-6, "moment_rel": 1e-4, "noise_abs": 1e-6}

# GA migrates genes asynchronously, so its result depends on message timing.
# Only require a fit that is not markedly worse.
LOOSE = {"rmsd_rel": 0.15, "moment_rel": 0.0, "noise_abs": 0.0, "loose": True}
# Global DMGA also checks the concentration scaling of each written model and
# that each has its own dataset's RMSD
GLOBAL_DMGA = dict(LOOSE, rmsd_min_rel=0.5, total_rel=0.02)
# DMGA with one worker is reproducible on one platform, but its mutations
# go through log and sqrt: a last-bit libm difference sends the search down
# another path (Linux and Windows differ by 2.4 % in RMSD).
CASE_TOL = {
    "ga_basic": LOOSE,
    "dmga_basic": LOOSE,
    "dmga_global": GLOBAL_DMGA,
    "dmga_global_dilute": GLOBAL_DMGA,
    # Seeds 1-6 end within 30 % of the case's own RMSD
    "dmga_global_mc": dict(GLOBAL_DMGA, rmsd_rel=0.4),
}

INPUT_TIMEOUT = 180   # A broken input must not run for long


# ---------------------------------------------------------------------------
# Job archive
# ---------------------------------------------------------------------------

def sub(parent, tag, **attrs):
    return ET.SubElement(parent, tag, {k: str(v) for k, v in attrs.items()})


def job_xml(name, case):
    root = ET.Element("US_JobSubmit", method=case["method"], version="1.0")
    job = sub(root, "job")
    sub(job, "cluster", name="local", shortname="local")
    sub(job, "name", value="us3_regression")
    sub(job, "udp", server="127.0.0.1", port="12233")
    sub(job, "global_fit", value="1" if case.get("global_fit") else "0")
    sub(job, "request", id="1", guid="00000000-0000-4000-8000-000000000001")
    params = sub(job, "jobParameters")
    for key, value in case["params"].items():
        if key in ("CG_model", "DC_model"):
            sub(params, key, filename=value)
        else:
            sub(params, key, value=value)
    for (xmin, xmax, ymin, ymax) in case.get("buckets", []):
        sub(params, "bucket", s_min=xmin, s_max=xmax, ff0_min=ymin, ff0_max=ymax)

    for (run_id, cell, _seed, scale, *opts) in case["datasets"]:
        opts = opts[0] if opts else {}
        triple = "RI.%d.A.260" % cell
        dset = sub(root, "dataset")
        files = sub(dset, "files")
        sub(files, "auc", filename="%s.%s.auc" % (run_id, triple))
        sub(files, "edit", filename="%s.e1.%s.xml" % (run_id, triple))
        if case.get("timestate"):
            # As in LIMS jobs; "missing": listed, but not in the archive
            sub(files, "timestate", filename="%s.time_state.tmst" % run_id)
        solution = sub(dset, "solution")
        buffer = sub(solution, "buffer", density="0.998234", viscosity="1.00194",
                     compress="0", manual="0")
        for comp in opts.get("cosed_components", case.get("cosed_components", [])):
            sub(buffer, "cosedcomponent", **comp)
        sub(solution, "analyte", mw="50000", vbar20="0.72", amount="1",
            type="Protein")
        # Without band_volume the default (0.015) makes a band-forming run
        sub(dset, "band_volume",
            value=opts.get("band_volume", case.get("band_volume", "0.0")))
        sub(dset, "rotor_stretch", value=case.get("rotor_stretch", "0 1e-12"))
        sub(dset, "centerpiece_bottom", value=case.get("centerpiece_bottom", "7.2"))
        sub(dset, "centerpiece_shape", value="standard")
        sub(dset, "centerpiece_angle", value="2.5")
        sub(dset, "centerpiece_pathlength", value="1.2")
        sub(dset, "centerpiece_width", value="0")
        sub(dset, "total_concentration", value="%.4f" % (0.95 * scale))

    if hasattr(ET, "indent"):  # Python 3.9+
        ET.indent(root)
    return ET.tostring(root, encoding="unicode")


def build_archive(name, case, testdata, casedir):
    inputs = casedir / "inputs"
    inputs.mkdir(parents=True)
    for (run_id, cell, seed, scale, *opts) in case["datasets"]:
        opts = opts[0] if opts else {}
        extra = ["scans=%d" % opts["scans"]] if "scans" in opts else []
        extra += ["interval=%g" % opts["interval"]] if "interval" in opts else []
        extra += ["nobottom"] if opts.get("nobottom") else []
        extra += ["tmst"] if case.get("timestate") == "given" else []
        extra += ["noise=%g" % opts["noise"]] if "noise" in opts else []
        extra += ["cosed"] if opts.get("cosed") else []
        extra += ["codiff"] if opts.get("codiff") else []
        extra += ["salt=%g" % opts["salt"]] if "salt" in opts else []
        extra += ["temp=%g:%g" % opts["temp"]] if "temp" in opts else []
        if "species" in opts:
            extra += ["species=" + ",".join("%g:%g:%g" % sp
                                            for sp in opts["species"])]
        subprocess.run([testdata, "data", str(inputs), run_id, str(cell),
                        str(seed), str(scale)] + extra, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for kind in ("cgrid", "dmga"):
        if kind in case:
            extra = ([str(case["dmga_loading"])]
                     if kind == "dmga" and "dmga_loading" in case else [])
            subprocess.run([testdata, kind, str(inputs), case[kind]] + extra,
                           check=True, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL)
    text = job_xml(name, case)
    if "edit_xml" in case:
        text = case["edit_xml"](text)
    (inputs / "hpcrequest-local-regression-1.xml").write_text(text)
    if "prepare" in case:
        case["prepare"](inputs)

    archive = casedir / ("%s.tar" % name)
    with tarfile.open(archive, "w") as tar:
        for path in sorted(inputs.iterdir()):
            tar.add(path, arcname=path.name)
    return archive


# ---------------------------------------------------------------------------
# Running
# ---------------------------------------------------------------------------

def mpirun_command(mpirun, nprocs):
    cmd = [mpirun]
    version = subprocess.run([mpirun, "--version"], stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE,
                             universal_newlines=True).stdout
    if "Open MPI" in version or "OpenRTE" in version:
        cmd += ["--oversubscribe"]
    return cmd + ["-np", str(nprocs)]


def kill_process_tree(proc):
    """Stop mpirun and every process it started (the ranks, and on Windows
    the smpd of MS-MPI), so that no rank keeps running or holds the
    program file open."""
    if sys.platform == "win32":
        # No process groups to signal:  taskkill /T follows the parent ids
        subprocess.run(["taskkill", "/F", "/T", "/PID", str(proc.pid)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    else:
        os.killpg(proc.pid, signal.SIGKILL)
    proc.wait()


def run_job(name, case, args):
    """Build the archive and run us_mpi_analysis.

    Returns (exit status, log text, path of analysis-results.tar)."""
    casedir = Path(args.workdir) / name
    if casedir.exists():
        shutil.rmtree(casedir)
    casedir.mkdir(parents=True)
    if getattr(args, "debug_text", None):
        # Debug text switches, e.g. "SimCache=off" or "SimCacheMB=1"
        # Added to any debug_text the case has itself
        own = case["params"].get("debug_text", "")
        dtext = ",".join(t for t in (own, args.debug_text) if t)
        case = dict(case, params=dict(case["params"], debug_text=dtext))
    archive = build_archive(name, case, args.testdata, casedir)

    env = dict(os.environ)
    env.pop("US3_DEBUG_DEFAULTS", None)
    env.pop("US3_DEBUG_DEFAULTS_FILE", None)
    env.pop("US3_SIM_CACHE_MB", None)
    env["US3_DEBUG_DEFAULTS_IGNORE_BUILD"] = "1"
    env["US3_DEBUG_DEFAULTS_IGNORE_SITE"] = "1"
    env.setdefault("OMPI_ALLOW_RUN_AS_ROOT", "1")
    env.setdefault("OMPI_ALLOW_RUN_AS_ROOT_CONFIRM", "1")
    env.setdefault("OMPI_MCA_rmaps_base_oversubscribe", "1")
    env["QT_LOGGING_RULES"] = "*.debug=false"
    if "site_defaults_text" in case:
        defaults_path = casedir / "us3_debug_defaults"
        defaults_path.write_text(case["site_defaults_text"], encoding="utf-8")
        env["US3_DEBUG_DEFAULTS_FILE"] = str(defaults_path)
    env.update(case.get("env", {}))

    if case.get("debug_log"):
        env["QT_LOGGING_RULES"] = "*.debug=true"
        # (On Windows qDebug goes to the debugger unless told otherwise)
        env["QT_FORCE_STDERR_LOGGING"] = "1"

    cmd = mpirun_command(args.mpirun, case["np"]) + [args.program]
    cmd += case.get("args", ["-walltime", "60",
                             "-mgroupcount", str(case.get("mgroupcount", 1))])
    cmd += [archive.name]
    # The log is kept outside the work directory, which a defect may clear
    log = casedir.parent / ("%s.log" % name)
    with open(log, "w") as out:
        # Own process group, so that a hanging run is stopped completely
        if sys.platform == "win32":
            group = {"creationflags": subprocess.CREATE_NEW_PROCESS_GROUP}
        else:
            group = {"start_new_session": True}
        proc = subprocess.Popen(cmd, cwd=casedir, env=env, stdout=out,
                                stderr=subprocess.STDOUT, **group)
        try:
            status = proc.wait(timeout=case.get("timeout", args.timeout))
        except subprocess.TimeoutExpired:
            kill_process_tree(proc)
            status = "timeout"
    results = casedir / "output" / "analysis-results.tar"
    return status, log.read_text(errors="replace"), results


def lost_inputs(name, case, args):
    """Input files that are no longer in the work directory."""
    casedir = Path(args.workdir) / name
    expected = [casedir / ("%s.tar" % name)]
    expected += [casedir / p.name for p in (casedir / "inputs").iterdir()]
    return [p.name for p in expected if not p.exists()]


def run_case(name, case, args):
    status, text, results = run_job(name, case, args)
    if status != 0 or not results.exists():
        tail = text.splitlines()[-30:]
        raise RuntimeError("%s: us_mpi_analysis failed (exit %s)\n%s"
                           % (name, status, "\n".join(tail)))
    return summarize(results)


# ---------------------------------------------------------------------------
# Result summary
# ---------------------------------------------------------------------------

def model_key(fname):
    # Strip the run-specific date stamp so names are comparable across runs.
    return re.sub(r"_a\d{10}_", "_aDATE_", fname)


def summarize_model(root):
    models = []
    for model in root.iter("model"):
        comps = []
        for ana in model.iter("analyte"):
            comps.append({k: float(ana.get(k, "0"))
                          for k in ("s", "f_f0", "vbar20", "signal")})
        desc = model.get("description", "")
        variance = float(model.get("variance", "nan"))
        total = sum(c["signal"] for c in comps)
        moments = {"total": total, "count": len(comps)}
        if total > 0:
            for key in ("s", "f_f0", "vbar20"):
                mean = sum(c[key] * c["signal"] for c in comps) / total
                var = sum((c[key] - mean) ** 2 * c["signal"]
                          for c in comps) / total
                moments[key + "_mean"] = mean
                moments[key + "_sd"] = math.sqrt(max(var, 0.0))
        models.append({
            "description": re.sub(r"_a\d{10}_", "_aDATE_", desc),
            "rmsd": math.sqrt(variance) if variance >= 0 else variance,
            "moments": moments,
            "solutes": sorted([[c["s"], c["f_f0"], c["vbar20"], c["signal"]]
                               for c in comps]),
        })
    return models


def summarize_noise(root):
    noise = root.find("noise")
    key = "%s:%s" % (noise.get("type"),
                     re.sub(r"_a\d{10}_", "_aDATE_", noise.get("description", "")))
    return key, [float(d.get("v")) for d in noise.iter("d")]


def summarize(results):
    summary = {"models": {}, "noises": {}}
    with tarfile.open(results) as tar:
        for member in sorted(tar.getmembers(), key=lambda m: m.name):
            name = os.path.basename(member.name)
            data = tar.extractfile(member)
            if data is None:
                continue
            text = data.read().decode("utf-8", errors="replace")
            key = model_key(name)
            if name.endswith(".model.xml") or name.endswith(".mdl.tmp"):
                # MC files hold several concatenated model documents
                docs = re.findall(r"<ModelData.*?</ModelData>", text, re.S)
                models = []
                for doc in docs:
                    models += summarize_model(ET.fromstring(doc))
                summary["models"][key] = models
            elif re.match(r"(ti|ri)\.noise\.", name):
                # Noise files are named by a random GUID; key by description
                nkey, values = summarize_noise(ET.fromstring(text))
                summary["noises"][nkey] = values
    return summary


def job_statistics(results):
    """Attributes of job_statistics.xml (statistics and id elements)."""
    with tarfile.open(results) as tar:
        for member in tar.getmembers():
            if os.path.basename(member.name) == "job_statistics.xml":
                root = ET.fromstring(tar.extractfile(member).read())
                stats = {}
                for elem in root:
                    stats.update(elem.attrib)
                return stats
    return {}


def analysis_file_variances(results):
    """The variances analysis_files.txt lists:  {file name: (triple, variance)}."""
    variances = {}
    with tarfile.open(results) as tar:
        for member in tar.getmembers():
            if os.path.basename(member.name) != "analysis_files.txt":
                continue
            text = tar.extractfile(member).read().decode("utf-8", errors="replace")
            for line in text.splitlines():
                fname, *fields = line.split(";")
                values = dict(f.split("=", 1) for f in fields if "=" in f)
                if "variance" in values:
                    # run is "Run: <number> <triple>"
                    triple = (values.get("run", "").split() or [""])[-1]
                    variances[fname] = (triple, float(values["variance"]))
    return variances


def combined_mc_variance(results, triple):
    """The variance of the triple's combined Monte Carlo model, or None."""
    found = [variance for fname, (name, variance) in analysis_file_variances(results).items()
             if name == triple and ".mcN" in fname]
    return found[0] if len(found) == 1 else None


# ---------------------------------------------------------------------------
# Comparison
# ---------------------------------------------------------------------------

def rel_diff(a, b):
    scale = max(abs(a), abs(b), 1e-30)
    return abs(a - b) / scale


def compare(name, base, cur, tol):
    errors = []
    if sorted(base["models"]) != sorted(cur["models"]):
        errors.append("model files differ: %s vs %s"
                      % (sorted(base["models"]), sorted(cur["models"])))
    if sorted(base["noises"]) != sorted(cur["noises"]):
        errors.append("noise files differ: %s vs %s"
                      % (sorted(base["noises"]), sorted(cur["noises"])))

    for fname in sorted(set(base["models"]) & set(cur["models"])):
        bms, cms = base["models"][fname], cur["models"][fname]
        if len(bms) != len(cms):
            errors.append("%s: %d models vs %d" % (fname, len(bms), len(cms)))
            continue
        for idx, (bm, cm) in enumerate(zip(bms, cms)):
            where = "%s[%d]" % (fname, idx)
            if bm["description"] != cm["description"]:
                errors.append("%s: description %s vs baseline %s"
                              % (where, cm["description"], bm["description"]))
            if tol.get("loose"):
                # Only require a fit that is not worse than the baseline
                if cm["rmsd"] > bm["rmsd"] * (1.0 + tol["rmsd_rel"]):
                    errors.append("%s: rmsd %.6g worse than baseline %.6g"
                                  % (where, cm["rmsd"], bm["rmsd"]))
                # "not >=" also catches the NaN of a zero variance
                if "rmsd_min_rel" in tol and not (
                        cm["rmsd"] >= bm["rmsd"] * tol["rmsd_min_rel"]):
                    errors.append("%s: rmsd %.6g implausibly low (baseline %.6g)"
                                  % (where, cm["rmsd"], bm["rmsd"]))
                total_b = bm["moments"]["total"]
                total_c = cm["moments"]["total"]
                if rel_diff(total_b, total_c) > tol.get("total_rel", float("inf")):
                    errors.append("%s: total signal %.6g vs baseline %.6g"
                                  % (where, total_c, total_b))
                continue
            if rel_diff(bm["rmsd"], cm["rmsd"]) > tol["rmsd_rel"]:
                errors.append("%s: rmsd %.10g vs baseline %.10g"
                              % (where, cm["rmsd"], bm["rmsd"]))
            for key, bval in bm["moments"].items():
                cval = cm["moments"].get(key)
                if cval is None:
                    errors.append("%s: moment %s missing" % (where, key))
                    continue
                if key == "count":
                    continue
                ref = bm["moments"].get(key.replace("_sd", "_mean"), bval)
                if abs(bval - cval) > tol["moment_rel"] * max(abs(ref), 1e-30):
                    errors.append("%s: %s %.8g vs baseline %.8g"
                                  % (where, key, cval, bval))

    if not tol.get("loose"):
        for fname in sorted(set(base["noises"]) & set(cur["noises"])):
            bn, cn = base["noises"][fname], cur["noises"][fname]
            if len(bn) != len(cn):
                errors.append("%s: %d values vs %d" % (fname, len(cn), len(bn)))
                continue
            worst = max((abs(b - c) for b, c in zip(bn, cn)), default=0.0)
            if worst > tol["noise_abs"]:
                errors.append("%s: max difference %.3g" % (fname, worst))
    return errors


def all_finite(summary):
    for models in summary["models"].values():
        for model in models:
            values = [model["rmsd"]] + list(model["moments"].values())
            values += [v for sol in model["solutes"] for v in sol]
            if not all(math.isfinite(v) for v in values):
                return False
    return all(math.isfinite(v) for vals in summary["noises"].values()
               for v in vals)


def in_boxes(solute, boxes):
    """Whether a [s, f/f0, ...] solute lies inside one of the boxes (s in S)."""
    s_sv, ff0 = solute[0] * 1.0e13, solute[1]
    eps = 1.0e-6
    return any(xmin - eps <= s_sv <= xmax + eps and ymin - eps <= ff0 <= ymax + eps
               for (xmin, xmax, ymin, ymax) in boxes)


def variances_agree(got, want, tol):
    """Whether two variances agree within tol, relative to want.  A NaN,
    infinite or negative variance agrees with nothing."""
    if not all(math.isfinite(v) and v >= 0 for v in (got, want)):
        return False
    return abs(got - want) <= tol * want


def check_fit(summary, expect):
    """Check the fitted models against the rmsd and solute limits of a case."""
    errors = []
    for fname, models in summary["models"].items():
        for model in models:
            # (a negative rmsd stands for a negative variance, see
            #  summarize_model;  NaN fails every comparison)
            if "rmsd_below" in expect and not 0 <= model["rmsd"] < expect["rmsd_below"]:
                errors.append("%s: rmsd %.6g not below %g"
                              % (fname, model["rmsd"], expect["rmsd_below"]))
            if "rmsd_above" in expect and model["rmsd"] <= expect["rmsd_above"]:
                errors.append("%s: rmsd %.6g not above %g"
                              % (fname, model["rmsd"], expect["rmsd_above"]))
            if "s_mean_range" in expect:
                low, high = expect["s_mean_range"]
                s_mean = model["moments"].get("s_mean", math.nan) * 1.0e13  # S
                if not low <= s_mean <= high:
                    errors.append("%s: mean s %.4g S not in %g to %g S"
                                  % (fname, s_mean, low, high))
            if "within" in expect:
                errors += ["%s: solute s %.4g S, f/f0 %.4g outside the limits"
                           % (fname, sol[0] * 1.0e13, sol[1])
                           for sol in model["solutes"]
                           if not in_boxes(sol, expect["within"])]
            if "leaves" in expect and all(in_boxes(sol, expect["leaves"])
                                          for sol in model["solutes"]):
                errors.append("%s: no solute left the buckets" % fname)
    return errors


def check_input_case(name, case, args, reference, reference_results):
    """Run an input case; return a list of errors (empty if it passed)."""
    case = dict(case, timeout=min(args.timeout, case.get("timeout", INPUT_TIMEOUT)))
    expect = case["expect"]
    status, text, results = run_job(name, case, args)
    tail = "\n      ".join(text.splitlines()[-12:])

    if "abort" in expect:
        aborts = re.findall(r"\*\*\*ABORTED\*\*\*:\s*(.*)", text)
        if status == 0 or status == "timeout":
            return ["expected an abort, got exit %s\n      %s" % (status, tail)]
        if not any(re.search(expect["abort"], msg) for msg in aborts):
            return ["expected abort message /%s/, got %s (exit %s)\n      %s"
                    % (expect["abort"], aborts or "no abort message",
                       status, tail)]
        # An abort must leave the job's input files in place
        lost = lost_inputs(name, case, args)
        if lost:
            return ["abort removed input files from the work directory: %s"
                    % ", ".join(sorted(lost))]
        return []

    if status != 0 or not results.exists():
        return ["us_mpi_analysis failed (exit %s)\n      %s" % (status, tail)]

    errors = []
    if "log" in expect and not re.search(expect["log"], text):
        errors.append("log does not match /%s/" % expect["log"])
    for pattern, limit in expect.get("log_max", {}).items():
        values = [float(v) for v in re.findall(pattern, text)]
        if not values or max(values) > limit:
            errors.append("log /%s/: %s exceeds %g" % (pattern, values, limit))
    for pattern, limit in expect.get("log_min", {}).items():
        values = [float(v) for v in re.findall(pattern, text)]
        if not values or min(values) < limit:
            errors.append("log /%s/: %s below %g" % (pattern, values, limit))
    for pattern, (low, high) in expect.get("log_count_between", {}).items():
        count = len(re.findall(pattern, text))
        if not low <= count <= high:
            errors.append("log /%s/: %d matches, not %d to %d"
                          % (pattern, count, low, high))
    if "log_distinct" in expect:
        pattern, count = expect["log_distinct"]
        values = re.findall(pattern, text)
        if len(values) < count or len(set(values)) < len(values):
            errors.append("log /%s/: %s not %d or more different values"
                          % (pattern, values, count))
    if "log_agree" in expect:
        first, second, tol = expect["log_agree"]
        one = re.search(first, text)
        two = re.search(second, text)
        if not one or not two:
            errors.append("log does not match /%s/ and /%s/" % (first, second))
        elif abs(float(one.group(1)) - float(two.group(1))) > tol * abs(float(two.group(1))):
            errors.append("log values %s and %s differ by more than %g"
                          % (one.group(1), two.group(1), tol))
    if "log_absent" in expect:
        found = re.search(r".*%s.*" % expect["log_absent"], text)
        if found:
            errors.append("log matches /%s/: %s"
                          % (expect["log_absent"], found.group(0).strip()))
    summary = summarize(results)
    for key, value in expect.get("statistics", {}).items():
        got = job_statistics(results).get(key)
        if got != value:
            errors.append("job_statistics %s=%s, expected %s" % (key, got, value))
    if "mc_models" in expect or "mc_models_per_file" in expect:
        counts = {filename: len(models)
                  for filename, models in summary["models"].items()
                  if ".mcN" in filename}
        expected_counts = (expect["mc_models_per_file"]
                           if "mc_models_per_file" in expect
                           else [expect["mc_models"]])
        if sorted(counts.values()) != sorted(expected_counts):
            errors.append("Monte Carlo model counts %s, expected %s"
                          % (counts, expected_counts))
    errors += check_fit(summary, expect)
    if expect.get("has_noise") and not summary["noises"]:
        errors.append("result holds no noise")
    if expect.get("finite") and not all_finite(summary):
        errors.append("result contains non-finite values")
    if "same_as" in expect:
        errors += compare(name, reference(expect["same_as"]), summary,
                          DEFAULT_TOL)
    if "loose_vs" in expect:
        errors += compare(name, reference(expect["loose_vs"]), summary,
                          dict(DEFAULT_TOL, **LOOSE))
    if "mc_variance_vs_ref" in expect:
        triple, ref, tol = expect["mc_variance_vs_ref"]
        got = combined_mc_variance(results, triple)
        want = combined_mc_variance(reference_results(ref), triple)
        if got is None or want is None:
            errors.append("no single combined Monte Carlo variance of %s: %s, %s %s"
                          % (triple, got, ref, want))
        elif not variances_agree(got, want, tol):
            errors.append("combined Monte Carlo variance of %s %.6g, %s gives %.6g"
                          % (triple, got, ref, want))
    return errors


# ---------------------------------------------------------------------------

def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=["check", "update", "list"])
    parser.add_argument("cases", nargs="*")
    parser.add_argument("--program", help="us_mpi_analysis executable")
    parser.add_argument("--testdata", help="us_mpi_testdata executable")
    parser.add_argument("--mpirun", default="mpirun")
    parser.add_argument("--workdir", default="mpi_regression_work")
    parser.add_argument("--timeout", type=int, default=540)
    parser.add_argument("--debug-text", dest="debug_text", default="",
                        help="debug_text entries added to every case,"
                             " e.g. SimCache=off or SimCacheMB=1")
    parser.add_argument("--reference-debug-text", dest="reference_debug_text", default="",
                        help="check: compare each fit case with a run of it"
                             " with this debug_text instead of the stored"
                             " baseline (e.g. a float mode, SimFloat=on, as"
                             " the reference of its cache variants)")
    args = parser.parse_args()

    if args.command == "list":
        print("\n".join(list(CASES) + list(INPUT_CASES)))
        return 0
    if not args.program or not args.testdata:
        parser.error("--program and --testdata are required")

    args.program = str(Path(args.program).resolve())
    args.testdata = str(Path(args.testdata).resolve())
    args.workdir = str(Path(args.workdir).resolve())

    if args.cases in ([], ["all"]):
        names = list(CASES) + list(INPUT_CASES)
    elif args.cases == ["input"]:
        names = list(INPUT_CASES)
    else:
        names = args.cases
    unknown = [n for n in names if n not in CASES and n not in INPUT_CASES]
    if unknown:
        parser.error("unknown case(s): %s" % ", ".join(unknown))

    references = {}

    def reference(ref):
        # Reference result for an input case, run once
        if ref not in references:
            references[ref] = run_case(ref + "_ref",
                                       CASES.get(ref) or INPUT_CASES[ref], args)
        return references[ref]

    reference_archives = {}

    def reference_results(ref):
        # Result archive of a REF_CASES run, run once
        if ref not in reference_archives:
            run = ref + "_ref"
            status, text, results = run_job(run, REF_CASES[ref], args)
            if status != 0 or not results.exists():
                tail = "\n".join(text.splitlines()[-30:])
                raise RuntimeError("%s: us_mpi_analysis failed (exit %s)\n%s"
                                   % (run, status, tail))
            reference_archives[ref] = results
        return reference_archives[ref]

    failed = 0
    for name in names:
        if name in INPUT_CASES:
            if args.command == "update":
                continue    # Input cases have no baseline
            case = INPUT_CASES[name]
            errors = check_input_case(name, case, args, reference,
                                      reference_results)
            pending = case.get("pending")
            if errors and pending:
                print("%s: XFAIL (pending %s)" % (name, pending))
                for err in errors[:5]:
                    print("   " + err)
            elif errors:
                failed += 1
                print("%s: FAIL" % name)
                for err in errors[:40]:
                    print("   " + err)
            elif pending:
                failed += 1
                print("%s: XPASS -- remove the pending marker (%s)"
                      % (name, pending))
            else:
                print("%s: OK" % name)
            continue
        summary = run_case(name, CASES[name], args)
        if args.reference_debug_text and args.command == "check":
            # Compare with a run of the same case with the reference debug
            #  text (e.g. a float mode without cache variant), not with the
            #  stored baseline
            ref_args = argparse.Namespace(**vars(args))
            ref_args.debug_text = args.reference_debug_text
            reference = run_case(name + "_ref", CASES[name], ref_args)
            tol = dict(DEFAULT_TOL, **CASE_TOL.get(name, {}))
            errors = compare(name, reference, summary, tol)
            if errors:
                failed += 1
                print("%s: FAIL (vs reference %s)" % (name, args.reference_debug_text))
                for err in errors[:40]:
                    print("   " + err)
            else:
                print("%s: OK" % name)
            continue
        # A case with "baseline" must equal that case's result
        shared = CASES[name].get("baseline")
        path = BASELINE_DIR / ("%s.json" % (shared or name))
        if args.command == "update" and not shared:
            BASELINE_DIR.mkdir(exist_ok=True)
            path.write_text(json.dumps(summary, indent=1, sort_keys=True) + "\n")
            print("%s: baseline written (%d model files)"
                  % (name, len(summary["models"])))
            continue
        if not path.exists():
            print("%s: FAIL no baseline %s" % (name, path))
            failed += 1
            continue
        tol = dict(DEFAULT_TOL, **CASE_TOL.get(name, {}))
        errors = compare(name, json.loads(path.read_text()), summary, tol)
        if errors:
            failed += 1
            print("%s: FAIL" % name)
            for err in errors[:40]:
                print("   " + err)
        else:
            print("%s: OK" % name)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
