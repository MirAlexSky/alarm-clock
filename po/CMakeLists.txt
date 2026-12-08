# SPDX-License-Identifier: GPL-2.0-or-later
set(POTFILE "alarm-clock-applet.pot")
set(LINGUAS_FILE "${CMAKE_CURRENT_SOURCE_DIR}/LINGUAS")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${LINGUAS_FILE}")
file(STRINGS "${LINGUAS_FILE}" LINGUAS REGEX "^[A-Za-z]")

set(translation_catalogs)
set(translation_sources "${LINGUAS_FILE}")
foreach(locale IN LISTS LINGUAS)
    set(source "${CMAKE_CURRENT_SOURCE_DIR}/${locale}.po")
    set(catalog "${CMAKE_CURRENT_BINARY_DIR}/${locale}.gmo")
    add_custom_command(
        OUTPUT "${catalog}"
        COMMAND "${GETTEXT_MSGFMT_EXECUTABLE}" -o "${catalog}" "${source}"
        DEPENDS "${source}"
        VERBATIM
    )
    install(
        FILES "${catalog}"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/locale/${locale}/LC_MESSAGES"
        RENAME "alarm-clock-applet.mo"
    )
    list(APPEND translation_catalogs "${catalog}")
    list(APPEND translation_sources "${source}")
endforeach()
add_custom_target(translations ALL DEPENDS ${translation_catalogs})
set(TRANSLATION_SOURCES "${translation_sources}" PARENT_SCOPE)

find_program(GETTEXT_XGETTEXT_EXECUTABLE xgettext)
if(NOT GETTEXT_XGETTEXT_EXECUTABLE)
    message(FATAL_ERROR "xgettext not found")
endif()

add_custom_target(pot
    COMMAND "${GETTEXT_XGETTEXT_EXECUTABLE}"
        --from-code=UTF-8
        --keyword=_
        --keyword=N_
        --keyword=C_:1c,2
        --add-comments
        -f po/POTFILES.in
        -o "po/${POTFILE}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/POTFILES.in"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    VERBATIM
)
