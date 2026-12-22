cd utils 
nmake -nologo -f Makefile.Release

cd ..\gui
nmake -nologo -f Makefile.Release

rem Build shared program libraries before the programs that link them.
rem Only these builds stop the script, since a failed area library leaves
rem every program that links it unable to build.
cd ..\programlibs
for %%A in (data results analysis experiment gmp comproject) do (
  pushd %%A
  nmake -nologo -f Makefile.Release
  if errorlevel 1 (
    popd
    exit /b 1
  )
  popd
)

cd ..\programs\us
nmake -nologo -f Makefile.Release

cd ..\us_2dsa
nmake -nologo -f Makefile.Release

cd ..\us_analyte
nmake -nologo -f Makefile.Release

cd ..\us_astfem_sim
nmake -nologo -f Makefile.Release

cd ..\us_buffer
nmake -nologo -f Makefile.Release

cd ..\us_colorgradient
nmake -nologo -f Makefile.Release

cd ..\us_config
nmake -nologo -f Makefile.Release

cd ..\us_convert
nmake -nologo -f Makefile.Release

cd ..\us_dcdt
nmake -nologo -f Makefile.Release

cd ..\us_edit
nmake -nologo -f Makefile.Release

cd ..\us_equiltime
nmake -nologo -f Makefile.Release

cd ..\us_fematch
nmake -nologo -f Makefile.Release

cd ..\us_fit_meniscus
nmake -nologo -f Makefile.Release

cd ..\us_ga_init
nmake -nologo -f Makefile.Release

cd ..\us_globalequil
nmake -nologo -f Makefile.Release

cd ..\us_helpdaemon
nmake -nologo -f Makefile.Release

cd ..\us_investigator
nmake -nologo -f Makefile.Release

cd ..\us_license
nmake -nologo -f Makefile.Release

cd ..\us_manage_data
nmake -nologo -f Makefile.Release

cd ..\us_model_gui
nmake -nologo -f Makefile.Release

cd ..\us_predict1
nmake -nologo -f Makefile.Release

cd ..\us_predict2
nmake -nologo -f Makefile.Release

cd ..\us_project
nmake -nologo -f Makefile.Release

cd ..\us_pseudo3d_combine
nmake -nologo -f Makefile.Release

cd ..\us_reporter
nmake -nologo -f Makefile.Release

cd ..\us_rotor
nmake -nologo -f Makefile.Release

cd ..\us_rotor_calibration
nmake -nologo -f Makefile.Release

cd ..\us_sassoc
nmake -nologo -f Makefile.Release

cd ..\us_second_moment
nmake -nologo -f Makefile.Release

cd ..\us_solution
nmake -nologo -f Makefile.Release

cd ..\us_vhw_enhanced
nmake -nologo -f Makefile.Release

cd ../..

