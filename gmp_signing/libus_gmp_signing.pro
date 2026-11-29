# GMP report signing (us_gmp_signing), shared by the desktop e-signer and the
# headless us_gmp_sign.  A static library over utils; no widgets.
include ( ../library.pri )

CONFIG      += staticlib
QT          += gui printsupport
QT          -= widgets
TARGET       = us_gmp_signing

HEADERS      = $$files(*.h)
SOURCES      = $$files(*.cpp)
