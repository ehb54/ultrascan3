# Include file for programs that use the area libraries. Include it after
# gui.pri, with the program's libraries in PROGRAM_LIBS.

# The libraries that each one needs
contains( PROGRAM_LIBS, comproject ) : PROGRAM_LIBS += gmp
contains( PROGRAM_LIBS, gmp )        : PROGRAM_LIBS += experiment analysis results data
contains( PROGRAM_LIBS, experiment ) : PROGRAM_LIBS += analysis

# The GMP library signs through the static signing library, whose headers the
# e-signer's and reporter's headers include. It needs utils and libarchive, so
# it goes after the area libraries and before gui and utils.
contains( PROGRAM_LIBS, gmp ) {
  DEPENDPATH     += ../../gmp_signing
  INCLUDEPATH    += ../../gmp_signing
  LIBS            = -lus_gmp_signing -larchive $$LIBS
  PRE_TARGETDEPS += ../../lib/$${QMAKE_PREFIX_STATICLIB}us_gmp_signing.$${QMAKE_EXTENSION_STATICLIB}
}

# The analysis library's fit-meniscus dialog decides and commits through the
# static fit-meniscus library, which needs only utils.
contains( PROGRAM_LIBS, analysis ) {
  DEPENDPATH     += ../../gmp_analysis
  INCLUDEPATH    += ../../gmp_analysis
  LIBS            = -lus_gmp_analysis $$LIBS
  PRE_TARGETDEPS += ../../lib/$${QMAKE_PREFIX_STATICLIB}us_gmp_analysis.$${QMAKE_EXTENSION_STATICLIB}
}

# Each library goes before the ones it needs, and all go before gui and utils
PROGRAM_LIBS_ORDER = data results analysis experiment gmp comproject
for( area, PROGRAM_LIBS_ORDER ) {
  contains( PROGRAM_LIBS, $$area ) {
    LIBS            = -lus_programs_$${area} $$LIBS
    PRE_TARGETDEPS += ../../lib/$${QMAKE_PREFIX_STATICLIB}us_programs_$${area}.$${QMAKE_EXTENSION_STATICLIB}
  }
}
LIBS          = -L../../lib $$LIBS
