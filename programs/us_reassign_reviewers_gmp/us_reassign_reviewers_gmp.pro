include( ../../gui.pri )

# us_esigner_gmp.cpp signs through the static signing library, which needs
# utils and libarchive, so it links ahead of them and names libarchive itself.
DEPENDPATH   += ../../gmp_signing
INCLUDEPATH  += ../../gmp_signing
LIBS          = -L../../lib -lus_gmp_signing -larchive $$LIBS

TARGET        = us_reassign_reviewers_gmp
QT           += xml
QT           += sql
QT           += svg opengl
QT           += printsupport

HEADERS       = ../us_esigner_gmp/us_esigner_gmp.h                  

SOURCES       = us_reassign_reviewers_gmp_main.cpp       \
                ../us_esigner_gmp/us_esigner_gmp.cpp



               
