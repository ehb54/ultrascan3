include ( ../library.pri )

QT            += opengl
QT            += printsupport

unix:   TARGET = us_gui
macx:   LIBS  += -L../lib -lus_utils

win32 {
        DEFINES += QWT_DLL US_MAKE_GUI_DLL
        TARGET   = us_gui
        LIBS    += -L../lib -lus_utils$${VER} -lqwtplot3d$${VER}
        LIBS    += -L$${QWTPATH}/lib -lqwt
        QMAKE_LFLAGS += -shared 
        # We assume QMAKE_LFLAGS += Wl,--out-implib,../lib/lib$${TARGET}$${VER}.a
}

QT          += network svg
greaterThan( QT_VERSION, 5.99 ) {
QT          += openglwidgets
}

HEADERS      = \
               us_abstractrotor_gui.h   \
               us_analysis_base2.h      \
               us_analyte_gui.h         \
               us_associations_gui.h    \
               us_buffer_gui.h          \
               us_choice.h              \
               us_colorgradIO.h         \
               us_combined_plots_parms_gui.h \
               us_convert_gui.h         \
               us_csv_loader.h \
               us_data_loader.h         \
               us_edit_spectrum.h       \
               us_editor.h              \
               us_editor_gui.h          \
               us_experiment_gui.h      \
               us_extinction_gui.h      \
               us_extinctfitter_gui.h   \
               us_failed_gmp_run_gui.h  \
               us_get_run.h             \
               us_gui_settings.h        \
               us_ana_profile_load_gui.h \
               us_gui_util.h            \
               us_help.h                \
               us_images.h              \
               us_intensity.h           \
               us_investigator.h        \
               us_license.h             \
               us_load_auc.h            \
               us_loadable_noise.h      \
               us_auto_noise.h          \
               us_distrib_stick.h          \
               us_minimize.h            \
               us_model_gui.h           \
               us_model_loader.h        \
               us_mwl_data.h            \
               us_new_spectrum.h        \
               us_noise_loader.h        \
               us_db_provider.h         \
               us_notify.h              \
               us_passwd.h              \
               us_plot.h                \
               us_plot3d.h              \
               us_predict1.h            \
               us_project_gui.h         \
               us_properties.h          \
               us_resids_bitmap.h       \
               us_resplot_fem.h         \
               us_plot_control_fem.h    \
               us_report_gui.h          \
               us_report_general_gui.h  \
               us_rotor_gui.h           \
               us_run_details2.h        \
               us_sassoc.h              \
               us_scan_excl_gui.h       \
               us_select_edits.h        \
               us_advanced_search.h     \
               us_advanced_search_form.h \
               us_select_item.h         \
               us_select_runs.h         \
               us_select_triples.h      \
               us_selectbox.h           \
               us_sim_params_gui.h      \
               us_solution_gui.h        \
               us_spectrodata.h         \
               us_style.h               \
               us_table.h               \
               us_theme.h               \
               us_tmst_plot.h           \
               us_widgets.h             \
               us_widgets_dialog.h      \
               us_gmp_progress.h

SOURCES      = \
               us_abstractrotor_gui.cpp   \
               us_analysis_base2.cpp      \
               us_analyte_gui.cpp         \
               us_associations_gui.cpp    \
               us_buffer_gui.cpp          \
               us_choice.cpp              \
               us_colorgradIO.cpp         \
               us_combined_plots_parms_gui.cpp \
               us_convert_gui.cpp         \
               us_csv_loader.cpp \
               us_data_loader.cpp         \
               us_edit_spectrum.cpp       \
               us_editor.cpp              \
               us_editor_gui.cpp          \
               us_experiment_gui.cpp      \
               us_extinction_gui.cpp      \
               us_extinctfitter_gui.cpp   \
               us_failed_gmp_run_gui.cpp  \
               us_get_run.cpp             \
               us_gui_settings.cpp        \ 
               us_gui_util.cpp            \ 
               us_help.cpp                \
               us_images.cpp              \
               us_investigator.cpp        \
               us_intensity.cpp           \
               us_license.cpp             \
               us_load_auc.cpp            \
               us_loadable_noise.cpp      \
               us_auto_noise.cpp          \
               us_distrib_stick.cpp          \
               us_minimize.cpp            \
               us_model_gui.cpp           \
               us_model_loader.cpp        \
               us_mwl_data.cpp            \
               us_new_spectrum.cpp        \
               us_noise_loader.cpp        \
               us_db_provider.cpp         \
               us_notify.cpp              \
               us_passwd.cpp              \
               us_plot.cpp                \
               us_plot3d.cpp              \
               us_predict1.cpp            \
               us_project_gui.cpp         \
               us_properties.cpp          \
               us_resids_bitmap.cpp       \
               us_resplot_fem.cpp         \
               us_plot_control_fem.cpp    \
               us_report_gui.cpp          \
               us_report_general_gui.cpp  \
               us_rotor_gui.cpp           \
               us_run_details2.cpp        \
               us_sassoc.cpp              \
               us_scan_excl_gui.cpp       \
               us_advanced_search.cpp      \
               us_advanced_search_form.cpp \
               us_select_item.cpp         \
               us_select_edits.cpp        \
               us_select_runs.cpp         \
               us_select_triples.cpp      \
               us_selectbox.cpp           \
               us_sim_params_gui.cpp      \
               us_solution_gui.cpp        \
               us_spectrodata.cpp         \
               us_style.cpp               \
               us_table.cpp               \
               us_theme.cpp               \
               us_tmst_plot.cpp           \
               us_widgets.cpp             \
               us_widgets_dialog.cpp


GUI_IMAGE_FILES = $$files($$PWD/images/*.png, true) \
                  $$files($$PWD/images/*.svg, true) \
                  $$files($$PWD/images/*.xpm, true) \
                  $$files($$PWD/images/*.ico, true)

QRC_CONTENT = "<RCC>" \
              "  <qresource prefix=\"/images\">"

for(img_path, GUI_IMAGE_FILES) {
    rel_path = $$relative_path($$img_path, $$PWD/images)
    QRC_CONTENT += "    <file alias=\"$$rel_path\">$$img_path</file>"
}

QRC_CONTENT += "  </qresource>" \
               "</RCC>"

US3_GUI_QRC = $$PWD/us3_gui_images.qrc
write_file($$US3_GUI_QRC, QRC_CONTENT)

RESOURCES += us3_gui_images.qrc
