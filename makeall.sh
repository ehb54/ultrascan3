#!/bin/bash

QTVERS=`qmake --version 2>/dev/null|sed -n 2,2p|awk '{print $4}'`
echo "Make All for Qt Version ${QTVERS} ..."
QTMAJV=`echo ${QTVERS}|cut -d. -f1`
case "${QTMAJV}" in
  5|6) ;;
  *)
    echo "Wrong qmake, check environment"
    echo " QT Major version must be 5 or 6; is '${QTMAJV}'"
    qmake --version
    exit 1
    ;;
esac

MKARGS="$@"
if [ $# -eq 0 ]; then
  MKARGS="-j 7"
  if [ `uname -s|grep -ci "msys"` -ne 0 ]; then
    MKARGS="-j 2"
  fi
  if [ `uname -s|grep -ci "mingw"` -ne 0 ]; then
    MKARGS="-j 2"
  fi
  echo "MKARGS=$MKARGS"
fi
export MAKE="make ${MKARGS}"

ISMAC=0
FIXMAC=""
if [ "`uname -s`" = "Darwin" ]; then
  ISMAC=1
  FIXMAC=./fix-mac-make.sh
fi

ISWIN=0
if [ `uname -s|grep -ci "mingw"` -ne 0 ]; then
  ISWIN=1
fi

if [ `uname -s|grep -ci "cygwin"` -ne 0 ]; then
  (cd programs/us;./revision.sh)
  echo "*** A Windows build must be done in the MSYS window!!! ***"
  exit 1
fi

ISL64=0
if [ `uname -m|grep -ci "x86_64"` -ne 0 ]; then
  ISL64=1
fi

DOMAN=1
DODOX=1
DOC_PYTHON=""
DOC_PYTHON_BINDIR=""

# doc/manual/source/conf.py uses Python >=3.9 syntax (PEP 585 builtin
# generics, e.g. "list[str]"), so any candidate interpreter older than
# that must be rejected outright -- even if some (possibly stale) Sphinx
# package happens to already be importable for it. A too-old default
# python3 (e.g. RHEL's 3.6) with a leftover manual "pip install --user"
# from before this version check existed is exactly this trap: "import
# sphinx" succeeds, but the build then fails on conf.py.
_doc_python_version_ok() {
  "$1" -c 'import sys; sys.exit(0 if sys.version_info >= (3, 9) else 1)' >/dev/null 2>&1
}

# Find a Python interpreter that can run Sphinx, installing it for that
# interpreter if needed. Avoids hardcoding a single python3.X version since
# RHEL8 variants ship different combinations of python3.11/python3.12 (and a
# too-old default python3).
find_doc_python() {
  # doc/manual/Makefile invokes the interpreter as plain "python3", not
  # "sphinx-build" (SPHINXBUILD ?= python3 -m sphinx). Checking
  # sphinx-build here would be checking the wrong command: an unrelated
  # sphinx-build script tied to some other (possibly too-old) interpreter
  # can be on PATH and "work" while "python3 -m sphinx" still fails.
  if _doc_python_version_ok python3 && python3 -c 'import sphinx' >/dev/null 2>&1; then
    return 0
  fi

  local pyver py
  for pyver in python3.12 python3.11 python3.10 python3.9 python3; do
    py=`command -v ${pyver} 2>/dev/null`
    if [ -z "$py" ] || ! _doc_python_version_ok "$py"; then
      continue
    fi

    if ${py} -c 'import sphinx' >/dev/null 2>&1; then
      DOC_PYTHON=${py}
      return 0
    fi

    # Plain ensurepip (no --upgrade) just installs the wheel bundled in
    # the Python install itself -- fully offline. --upgrade would make
    # pip then try to upgrade itself from PyPI, which fails outright on
    # network-restricted hosts and isn't needed just to get a working
    # pip module for the requirements.txt install below.
    ${py} -m ensurepip >/dev/null 2>&1
    if ${py} -m pip install --user -q -r doc/manual/source/requirements.txt >/dev/null 2>&1 \
      || ${py} -m pip install --user --break-system-packages -q -r doc/manual/source/requirements.txt >/dev/null 2>&1
    then
      if ${py} -c 'import sphinx' >/dev/null 2>&1; then
        DOC_PYTHON=${py}
        return 0
      fi
    fi
  done

  return 1
}

if ! find_doc_python; then
  echo "WARNING: no usable Python/Sphinx found - documentation will not be built."
  echo "  Install manually: python3 -m pip install -r doc/manual/source/requirements.txt"
  DOMAN=0
fi
if [ -z "`which doxygen`" ]; then
  DODOX=0
fi
if [ -z "`which latex`" ]; then
  DODOX=0
fi
if [ -z "`which dvips`" ]; then
  DODOX=0
fi

DIR=$(pwd)
rm -f build.log
NBERR=0

for d in qwtplot3d utils gui gmp_signing gmp_analysis programlibs/* programs/*
do
  if [ ! -d $d                          ]; then continue; fi
  if [ $d == "programs/config2"         ]; then continue; fi
  if [ $d == "programs/us_1dsa"         ]; then continue; fi
  if [ $d == "programs/us_mpi_analysis" ]; then continue; fi
  if [ $d == "programs/us_mwla_viewer"  ]; then continue; fi
  pushd $d
  sdir=`pwd`
  echo "Making in $d"   >> $DIR/build.log
  # A failed qmake can leave an older Makefile that still builds, so its
  # failure is counted on its own.
  if ! qmake *.pro; then
     echo "  ***ERROR*** qmake failed in $d"
     echo "*** [qmake] Error in $d" >> $DIR/build.log
     NBERR=`expr ${NBERR} + 1`
     popd
     continue
  fi
  if [ $ISMAC -ne 0 ] && [ "$d" = "gui" ]; then
    ${FIXMAC}
  fi
  (cd $sdir;${MAKE} 2>&1)  >> $DIR/build.log
  stat=$?
  if [ $stat -gt 0 ]; then
     echo "  ***ERROR*** building $d"
     NBERR=`expr ${NBERR} + 1`
  fi
  popd
done

if [ $DOMAN -ne 0 ]; then
  d=doc/manual
  pushd $d
  sdir=`pwd`
  # doc/manual/Makefile invokes the interpreter as plain "python3"; if the
  # interpreter we found is named e.g. python3.11, shim a "python3" on
  # PATH for this build only, so we don't affect anything else.
  DOC_PATH="$PATH"
  DOC_PYTHON_BINDIR=
  if [ -n "$DOC_PYTHON" ]; then
    DOC_PYTHON_BINDIR=`mktemp -d`
    ln -s "$DOC_PYTHON" "$DOC_PYTHON_BINDIR/python3"
    DOC_PATH="$DOC_PYTHON_BINDIR:$PATH"
  fi
  # The same check as doc/manual/manual.pro: without Sphinx or
  # qhelpgenerator the manual is skipped with a warning.
  if PATH="$DOC_PATH" make -s qch-tools; then
    echo "Making in $d"   >> $DIR/build.log
    ## n.b. the make failes with parallel builds, require -j1
    PATH="$DOC_PATH" make -j1 2>&1  >> $DIR/build.log
    stat=$?
    if [ $stat -gt 0 ]; then
       echo "  ***ERROR*** building $d"
       NBERR=`expr ${NBERR} + 1`
    fi
  else
    echo "WARNING: documentation tools not found - the help manual will not be built."
    echo "  Install them: python3 -m pip install -r doc/manual/source/requirements.txt"
  fi
  if [ -n "$DOC_PYTHON_BINDIR" ]; then
    rm -rf "$DOC_PYTHON_BINDIR"
  fi
  popd
fi

if [ $DODOX -ne 0 ]; then
  echo "Running doxygen ..."
  ##doxygen >> $DIR/build.log 2>$DIR/doxy.err
  doxygen >> $DIR/build.log &
else
  echo "NO Doxygen used"
fi

if [ $ISMAC -ne 0 ]; then
  echo "Running libnames and appnames ..." |tee -a $DIR/build.log
  $DIR/libnames.sh >> $DIR/build.log
  $DIR/appnames.sh >> $DIR/build.log
fi

if [ $NBERR -gt 0 ]; then
  echo "*** $NBERR Build Error(s) ***"
  echo "*** $NBERR Build Error(s) ***" >> $DIR/build.log
  # Callers such as release images and us_branch.php keep only this output,
  # so show the first errors from the log here.
  echo "First errors from $DIR/build.log:"
  grep -n -E ': (fatal )?error|\*\*\* \[|Error [0-9]+' $DIR/build.log | head -40
  exit 1
fi
