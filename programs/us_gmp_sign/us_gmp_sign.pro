# us_gmp_sign signs a GMP report for the LIMS GMP Reports plugin: Qt Gui on the
# offscreen platform, no widgets.
include( ../../local.pri )

TEMPLATE     = app
TARGET       = us_gmp_sign
DESTDIR      = ../../bin
MOC_DIR      = ./moc
OBJECTS_DIR  = ./obj
VER          = 10

QT          += gui printsupport
CONFIG      += $$DEBUGORRELEASE qt thread warn console
CONFIG      += c++17
CONFIG      -= app_bundle

DEPENDPATH  += ../../gmp_signing ../../utils ..
INCLUDEPATH += ../../gmp_signing ../../utils ..

unix:!macx {
  LIBS      += -L../../lib -lus_gmp_signing -lus_utils -larchive
  LIBS      += -lcrypto
  LIBS      += -L$$MYSQLDIR -lmysqlclient
  INCLUDEPATH += $$MYSQLPATH
  DEFINES   += INTEL LINUX
}

win32 {
  LIBS      += -L../../lib -lus_gmp_signing -lus_utils$${VER} -larchive
  LIBS      += $$MYSQLLIB
  LIBS      += -L$$OPENSSL/lib -lssl -lcrypto
  INCLUDEPATH += $$MYSQLPATH/include $$OPENSSL/include $$QTPATH/include
  DEFINES   += INTEL
}

macx {
  LIBS      += -L../../lib -lus_gmp_signing -lus_utils -larchive -lmysqlclient
  INCLUDEPATH += $$MYSQLPATH/include
  DEFINES   += MAC OSX
}

SOURCES      = us_gmp_sign.cpp
