# GMP report signing (us_gmp_signing), shared by the desktop e-signer and the
# headless us_gmp_sign.  A static library over utils; no widgets.
include ( ../library.pri )

CONFIG      += staticlib
QT          += gui printsupport
TARGET       = us_gmp_signing

HEADERS      = $$files(*.h)
SOURCES      = $$files(*.cpp)

# qpdf appends signature pages to a base PDF report.  It is required unless
# CONFIG+=us3_no_gmp_base_pdf, a build that refuses such reports.
!us3_no_gmp_base_pdf {
  packagesExist( libqpdf ) {
    CONFIG    += link_pkgconfig
    PKGCONFIG += libqpdf
    DEFINES   += US3_HAVE_QPDF
  } else {
    error( "qpdf (libqpdf) is required to sign base PDF GMP reports: install qpdf-devel or libqpdf-dev, or run qmake with CONFIG+=us3_no_gmp_base_pdf" )
  }
}
