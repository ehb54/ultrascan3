# GMP report signing (us_gmp_signing), shared by the desktop e-signer and the
# headless us_gmp_sign.  A static library over utils; no widgets.
include ( ../library.pri )

CONFIG      += staticlib
QT          += gui printsupport
TARGET       = us_gmp_signing

HEADERS      = $$files(*.h)
SOURCES      = $$files(*.cpp)

# qpdf appends signature pages to a base PDF report; without it such reports
# are refused before signing.
packagesExist( libqpdf ) {
  CONFIG    += link_pkgconfig
  PKGCONFIG += libqpdf
  DEFINES   += US3_HAVE_QPDF
}
