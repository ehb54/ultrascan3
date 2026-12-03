# US_Nnls
include(../../local.pri)

# us_mpi_analysis is built only on Linux
!linux: error("us_mpi_analysis is built only on Linux")

# Not a gui program

CONFIG      += $${DEBUGORRELEASE} qt thread warn
# The CMake builds require C++17 too; without this qmake uses the compiler's
# default, which is C++14 for MSVC.
CONFIG      += c++17
TEMPLATE     = app
QT          -= gui
QT          += network
DEFINES     += LINUX

TARGET       = us_mpi_analysis
DESTDIR      = .

MOC_DIR      = ./moc
OBJECTS_DIR  = ./obj
revision.target       = us_revision.h
revision.commands     = sh revision.sh
revision.depends      = FORCE
QMAKE_EXTRA_TARGETS  += revision

SOURCES      += us_mpi_analysis.cpp  \
                2dsa_master.cpp      \
                2dsa_worker.cpp      \
                ga_master.cpp        \
                ga_worker.cpp        \
                dmga_master.cpp      \
                dmga_worker.cpp      \
                pcsa_master.cpp      \
                pcsa_worker.cpp      \
                parallel_masters.cpp \
                pmasters_compjob.cpp \
                us_mpi_parse.cpp     \
                us_mpi_jobconfig.cpp \
                us_mpi_sim_cache.cpp \
                us_mpi_memlimit.cpp

HEADERS      += us_mpi_analysis.h \
                us_mpi_jobconfig.h \
                us_mpi_sim_cache.h \
                us_mpi_memlimit.h

INCLUDEPATH  += ../../utils /usr/include/mysql
DEPENDPATH   += ../../utils
LIBS         += -lus_utils -L../../lib -L$$(QTDIR)/lib

# mpi references
DEFINES      += OMPI_SKIP_MPICXX
INCLUDEPATH  += $${MPIPATH}/include
LIBS         += $${MPILIBS}

