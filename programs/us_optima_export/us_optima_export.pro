# us_optima_export converts one Optima run to .auc and time-state
# files as the GMP live update does: no widgets, no display.
include( ../../local.pri )

TEMPLATE     = app
TARGET       = us_optima_export
DESTDIR      = ../../bin
MOC_DIR      = ./moc
OBJECTS_DIR  = ./obj
VER          = 10

QT          -= gui
QT          += sql
CONFIG      += $$DEBUGORRELEASE qt thread warn console
CONFIG      += c++17
CONFIG      -= app_bundle

DEPENDPATH  += ../../utils ../us ..
INCLUDEPATH += ../../utils ../us ..

unix:!macx {
  LIBS      += -L../../lib -lus_utils
  LIBS      += -lcrypto
  LIBS      += -L$$MYSQLDIR -lmysqlclient
  INCLUDEPATH += $$MYSQLPATH
  DEFINES   += INTEL LINUX
}

win32 {
  LIBS      += -L../../lib -lus_utils$${VER}
  LIBS      += $$MYSQLLIB
  LIBS      += -L$$OPENSSL/lib -lssl -lcrypto
  INCLUDEPATH += $$MYSQLPATH/include $$OPENSSL/include $$QTPATH/include
  DEFINES   += INTEL
}

macx {
  LIBS      += -L../../lib -lus_utils -lmysqlclient
  INCLUDEPATH += $$MYSQLPATH/include
  DEFINES   += MAC OSX
}

SOURCES      = us_optima_export_main.cpp
