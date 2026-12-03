include( ../../gui.pri )

TARGET        = us_search_runs
QT           += xml
QT           += sql
QT           += svg opengl
QT           += printsupport

HEADERS       = us_search_runs.h

SOURCES       = us_search_runs_main.cpp \
                us_search_runs.cpp
