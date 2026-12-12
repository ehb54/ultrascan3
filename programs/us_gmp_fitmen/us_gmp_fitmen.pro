# us_gmp_fitmen previews and applies a manual GMP
# fit-meniscus decision: Qt Core only, no widgets.
include( ../../local.pri )

TEMPLATE     = app
TARGET       = us_gmp_fitmen
DESTDIR      = ../../bin
MOC_DIR      = ./moc
OBJECTS_DIR  = ./obj
VER          = 10

QT          -= gui
CONFIG      += $$DEBUGORRELEASE qt thread warn console
CONFIG      += c++17
CONFIG      -= app_bundle

DEPENDPATH  += ../../gmp_analysis ../../utils ..
INCLUDEPATH += ../../gmp_analysis ../../utils ..

unix:!macx {
  LIBS      += -L../../lib -lus_gmp_analysis -lus_utils
  LIBS      += -lcrypto
  LIBS      += -L$$MYSQLDIR -lmysqlclient
  INCLUDEPATH += $$MYSQLPATH
  DEFINES   += INTEL LINUX
}

win32 {
  LIBS      += -L../../lib -lus_gmp_analysis -lus_utils$${VER}
  LIBS      += $$MYSQLLIB
  LIBS      += -L$$OPENSSL/lib -lssl -lcrypto
  INCLUDEPATH += $$MYSQLPATH/include $$OPENSSL/include $$QTPATH/include
  DEFINES   += INTEL
}

macx {
  LIBS      += -L../../lib -lus_gmp_analysis -lus_utils -lmysqlclient
  INCLUDEPATH += $$MYSQLPATH/include
  DEFINES   += MAC OSX
}

SOURCES      = us_gmp_fitmen.cpp
