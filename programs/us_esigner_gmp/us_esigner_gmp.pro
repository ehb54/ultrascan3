include( ../../gui.pri )

TARGET        = us_esigner_gmp
QT           += xml
QT           += sql
QT           += svg opengl
QT           += printsupport

# The signing library is static and needs utils and libarchive, so it links
# ahead of them and names libarchive itself.
DEPENDPATH   += ../../gmp_signing
INCLUDEPATH  += ../../gmp_signing
LIBS          = -L../../lib -lus_gmp_signing -larchive $$LIBS

HEADERS       = us_esigner_gmp.h                  

SOURCES       = us_esigner_gmp_main.cpp       \
                us_esigner_gmp.cpp



               
