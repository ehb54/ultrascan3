include ( ../library.pri )

QT          -= gui
QT          += network
QT          += sql
unix: TARGET = us_utils

macx {
      TARGET = us_utils
      LIBS  += -L$${MYSQLDIR} -lmysqlclient
      LIBS  += -L../lib
}

win32 {
      TARGET   = us_utils
      LIBS  += -L$${OPENSSL}/lib -lssl -lcrypto -lgdi32 -lcrypt32
      DEFINES += US_MAKE_UTIL_DLL
}

# Consolidate us_femglobal and us_femglobal_new when development is
# progressed to a point where us_femglobal can be removed

HEADERS      = us_ana_profile.h   \
               us_ana_profile_loader.h \
               us_analyte.h       \
               us_analyte_save.h  \
               us_archive.h       \
               us_astfem_math.h   \
               us_astfem_rsa.h    \
               us_thread_worker.h \
               us_sim_residuals.h \
               us_model_simulation.h \
               us_report_text.h \
               us_report_results.h \
               us_program_input.h \
               us_buffer.h        \
               us_buffer_calc.h   \
               us_capability.h    \
               us_investigator_save.h \
               us_buffer_save.h \
               us_project_save.h \
               us_solution_save.h \
               us_record_delete.h \
               us_model_save.h \
               us_run_protocol_save.h \
               us_data_delete.h \
               us_gmp_run_save.h \
               us_autoflow_records.h \
               us_optima_artifact.h \
               us_gmp_edit_calc.h \
               us_gmp_import_calc.h \
               us_optima_export.h \
               us_optima_submit.h \
               us_gmp_esign_save.h \
               us_run_import_save.h \
               us_cfa_data.h      \
               us_constants.h     \
               us_convert.h       \
               us_convertio.h     \
               us_crc.h           \
               us_credential_source.h \
               us_csv_data.h      \
               us_chromatic_aberration.h \
               us_chromatic_history.h \
               us_lims_version.h \
               us_dataIO.h        \
               us_datafiles.h     \
               us_db2.h           \
               us_db_unit_of_work.h \
               us_debug_text.h    \
               us_dmga_constr.h   \
               us_eprofile.h      \
               us_experiment.h  \
               us_hardware.h      \
               us_hydrosim.h      \
               us_http_post.h     \
               us_lamm_astfvm.h   \
               us_license_t.h     \
               us_link_ssl.h      \
               us_lm.h            \
               us_local_server.h  \
               us_math2.h         \
               us_matrix.h        \
               us_memory.h        \
               us_model.h         \
               us_noise.h         \
               us_pcsa_modelrec.h \
               us_profile_person_verifier.h \
               us_keychain_provider.h \
               us_master_password_provider.h \
               us_password_provider.h \
               us_security_registry.h \
               us_session_token_provider.h \
               ius_token_store.h \
               us_memory_token_store.h \
               us_private_directory.h \
               us_token_file.h \
               us_level_authorization.h \
               us_project.h       \
               us_protocol_util.h \
               us_report.h        \
               us_report_gmp.h    \
               us_rotor.h         \
               us_rotor_calibration_calc.h \
               us_run_protocol.h  \
               us_directory_provider.h \
               us_session.h       \
               us_settings.h      \
               us_sim_cli.h       \
               us_sim_input_loader.h \
               us_sim_inputs.h    \
               us_sim_optics.h    \
               us_sim_record.h    \
               us_sim_schedule.h  \
               us_sim_species.h   \
               us_simparms.h      \
               us_sim_cache.h     \
               us_solute.h        \
               us_solution.h      \
               us_solution_vals.h \
               us_solve_sim.h     \
               us_stiffbase.h     \
               us_time_state.h    \
               us_timer.h         \
               us_geturl.h        \
               us_util.h          \
               us_vector.h        \
               us_xpn_data.h      \
               us_zsolute.h       \
               us_utils_qt.h      
         
SOURCES      = us_ana_profile.cpp   \
               us_ana_profile_loader.cpp \
               us_analyte.cpp       \
               us_analyte_save.cpp  \
               us_archive.cpp       \
               us_astfem_math.cpp   \
               us_astfem_rsa.cpp    \
               us_thread_worker.cpp \
               us_sim_residuals.cpp \
               us_model_simulation.cpp \
               us_report_text.cpp \
               us_report_results.cpp \
               us_buffer.cpp        \
               us_buffer_calc.cpp   \
               us_capability.cpp    \
               us_investigator_save.cpp \
               us_buffer_save.cpp \
               us_project_save.cpp \
               us_solution_save.cpp \
               us_record_delete.cpp \
               us_model_save.cpp \
               us_run_protocol_save.cpp \
               us_data_delete.cpp \
               us_gmp_run_save.cpp \
               us_autoflow_records.cpp \
               us_optima_artifact.cpp \
               us_gmp_edit_calc.cpp \
               us_gmp_import_calc.cpp \
               us_optima_export.cpp \
               us_optima_submit.cpp \
               us_gmp_esign_save.cpp \
               us_run_import_save.cpp \
               us_cfa_data.cpp      \
               us_constants.cpp     \
               us_convert.cpp       \
               us_convertio.cpp     \
               us_crc.cpp           \
               us_credential_source.cpp \
               us_csv_data.cpp      \
               us_dataIO.cpp        \
               us_datafiles.cpp     \
               us_db2.cpp           \
               us_db_unit_of_work.cpp \
               us_debug_text.cpp    \
               us_dmga_constr.cpp   \
               us_eprofile.cpp      \
               us_experiment.cpp  \
               us_hardware.cpp      \
               us_http_post.cpp     \
               us_hydrosim.cpp      \
               us_lamm_astfvm.cpp   \
               us_license_t.cpp     \
               us_link_ssl.cpp      \
               us_lm.cpp            \
               us_local_server.cpp  \
               us_math2.cpp         \
               us_matrix.cpp        \
               us_memory.cpp        \
               us_model.cpp         \
               us_noise.cpp         \
               us_pcsa_modelrec.cpp \
               us_profile_person_verifier.cpp \
               us_keychain_provider.cpp \
               us_master_password_provider.cpp \
               us_password_provider.cpp \
               us_security_registry.cpp \
               us_session_token_provider.cpp \
               us_memory_token_store.cpp \
               us_private_directory.cpp \
               us_token_file.cpp \
               us_level_authorization.cpp \
               us_project.cpp       \
               us_protocol_util.cpp \
               us_report.cpp        \
               us_report_gmp.cpp    \
               us_rotor.cpp         \
               us_rotor_calibration_calc.cpp \
               us_run_protocol.cpp  \
               us_directory_provider.cpp \
               us_session.cpp       \
               us_settings.cpp      \
               us_sim_input_loader.cpp \
               us_sim_cli.cpp       \
               us_sim_inputs.cpp    \
               us_sim_optics.cpp    \
               us_sim_record.cpp    \
               us_sim_schedule.cpp  \
               us_sim_species.cpp   \
               us_simparms.cpp      \
               us_sim_cache.cpp     \
               us_solute.cpp        \
               us_solution.cpp      \
               us_solution_vals.cpp \
               us_solve_sim.cpp     \
               us_stiffbase.cpp     \
               us_time_state.cpp    \
               us_timer.cpp         \
               us_geturl.cpp        \
               us_util.cpp          \
               us_vector.cpp        \
               us_xpn_data.cpp      \
               us_zsolute.cpp

# The calculations shared by the programs (namespace US_Calc, QtCore only)
HEADERS      += $$files(us_calc_*.h)
SOURCES      += $$files(us_calc_*.cpp)

# Only include us_crypto when not on a supercomputer

!contains( DEFINES, NO_DB ) {
   HEADERS      += us_crypto.h
   SOURCES      += us_crypto.cpp
   # The manual GMP fit-meniscus decision
   HEADERS      += $$files(us_gmp_fitmen_*.h)
   SOURCES      += $$files(us_gmp_fitmen_*.cpp)
   # The GMP import and edit stages of us_gmp_autoflow
   HEADERS      += $$files(us_gmp_autoflow_*.h)
   SOURCES      += $$files(us_gmp_autoflow_*.cpp)
   # The rotor calibration of us_rotor_calc
   HEADERS      += us_rotor_calibration_run.h
   SOURCES      += us_rotor_calibration_run.cpp
   HEADERS      += $$files(us_gmp_analysis_*.h)
   SOURCES      += $$files(us_gmp_analysis_*.cpp)
}
contains( DEFINES, NO_DB ) {
   LIBS         += -L$${MPIPATH}/lib
   INCLUDE      += -I$${MPIPATH}/include
}

!isEmpty( US3_DEFAULT_DEBUG_TEXT ) {
   # qmake splits whitespace-separated tokens into separate DEFINES; use
   # comma-separated key=value entries without spaces here, or place
   # space-separated entries in etc/us3_debug_defaults instead.
   DEFINES      += US3_DEFAULT_DEBUG_TEXT=$$US3_DEFAULT_DEBUG_TEXT
}
