TEMPLATE = subdirs
TARGET = UltraScan
VERSION = 4.0.$$system(git log --oneline | wc -l)

SUBDIRS = qwtplot3d utils gui

## define subdir target qwtplot3d
qwtplot3d.file = qwtplot3d/qwtplot3d.pro
qwtplot3d.makefile = Makefile

## define subdir target utils
utils.depends = qwtplot3d
utils.file = utils/libus_utils.pro
utils.makefile = Makefile

# define subdir target gui
gui.depends = qwtplot3d utils
gui.file = gui/libus_gui.pro
gui.makefile = Makefile

## define subdir target gmp_signing: GMP report signing, over utils
SUBDIRS += gmp_signing
gmp_signing.depends = utils
gmp_signing.file = gmp_signing/libus_gmp_signing.pro
gmp_signing.makefile = Makefile

## define subdir target gmp_analysis: the manual GMP fit-meniscus decision, over utils
SUBDIRS += gmp_analysis
gmp_analysis.depends = utils
gmp_analysis.file = gmp_analysis/libus_gmp_analysis.pro
gmp_analysis.makefile = Makefile

## define subdir target doc: the Qt help manual. Its Makefile is generated
## as Makefile.qmake because doc/manual/Makefile is hand-written.
SUBDIRS += doc
doc.file = doc/manual/manual.pro
doc.makefile = Makefile.qmake

## define the area libraries, static libraries of sources that several programs use
PROGRAM_LIBS = data results analysis experiment gmp comproject
for(area, PROGRAM_LIBS){
lib_name = programlib_$${area}
SUBDIRS += $$lib_name
$$val_escape(lib_name).depends = qwtplot3d utils gui gmp_signing gmp_analysis
$$val_escape(lib_name).file = programlibs/$${area}/us_programs_$${area}.pro
$$val_escape(lib_name).makefile = Makefile
PROGRAM_LIB_TARGETS += $$lib_name
}

## define all standalone programs as sub dir target dynamically by looking for *.pro files
PROGRAMS = $$files(programs/*.pro,true)

## remove us_mpi_analysis when building gui
PROGRAMS -= "programs/us_mpi_analysis/us_mpi_analysis.pro"

for(tmp, PROGRAMS){
pro_file_name = $$basename(tmp)
pro_name = $$section(pro_file_name,.pro,0,0 )
SUBDIRS += $$pro_name
$$val_escape(pro_name).depends = qwtplot3d utils gui gmp_signing gmp_analysis $$PROGRAM_LIB_TARGETS
$$val_escape(pro_name).subdir = programs/$$val_escape(pro_name)
}
