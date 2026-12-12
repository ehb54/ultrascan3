# The manual GMP fit-meniscus decision (us_gmp_analysis), shared by the desktop
# fit-meniscus dialog and the headless us_gmp_fitmen.  A static library over
# utils; no widgets.
include ( ../library.pri )

CONFIG      += staticlib
QT          -= gui
TARGET       = us_gmp_analysis

HEADERS      = $$files(*.h)
SOURCES      = $$files(*.cpp)
