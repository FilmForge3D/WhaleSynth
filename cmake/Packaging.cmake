# Release package: one archive per platform holding only the autoplayer, its guide and the
# licence texts. Build with `cpack --preset <platform>`.

# Only this component is packed; the dependencies bring install rules of their own.
set(_component autoplayer)
install(TARGETS walsynth_autoplayer RUNTIME DESTINATION . COMPONENT ${_component})
install(FILES docs/autoplayer-anleitung.txt DESTINATION . RENAME LIESMICH.txt COMPONENT ${_component})
install(FILES LICENSE DESTINATION . RENAME LICENSE.txt COMPONENT ${_component})
install(FILES docs/LICENSES.md DESTINATION licenses COMPONENT ${_component})
install(FILES "${juce_SOURCE_DIR}/LICENSE.md" DESTINATION licenses RENAME JUCE.md COMPONENT ${_component})
install(FILES "${nlohmann_json_SOURCE_DIR}/LICENSE.MIT" DESTINATION licenses RENAME nlohmann-json.txt COMPONENT ${_component})

set(CPACK_PACKAGE_NAME "Walsynth-Autoplayer")
set(CPACK_PACKAGE_VENDOR "OtterTech")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Generative whale song scenes")
if(WIN32)
    set(CPACK_GENERATOR ZIP)
    set(CPACK_SYSTEM_NAME windows-x64)
else()
    set(CPACK_GENERATOR TGZ)
    set(CPACK_SYSTEM_NAME linux-x64)
endif()
set(CPACK_ARCHIVE_COMPONENT_INSTALL ON)
set(CPACK_COMPONENTS_GROUPING ALL_COMPONENTS_IN_ONE)
set(CPACK_COMPONENTS_ALL ${_component})
include(CPack)
