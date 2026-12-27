include(GNUInstallDirs)
add_executable(twintailor-cli cli.cpp)
target_link_libraries(twintailor-cli PRIVATE twintailor::version)
twintailor_warnings(twintailor-cli)
install(TARGETS twintailor-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(NOT TWINTAILOR_BUILD_UI)
    return()
endif()

add_executable(twintailor WIN32 main.cpp)
if(WIN32)
    configure_file(twintailor.rc.in twintailor.rc @ONLY)
    target_sources(twintailor PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/twintailor.rc")
endif()
target_link_libraries(twintailor PRIVATE twintailor::ui)
twintailor_warnings(twintailor)
# The compiler's runtime is added below as plain libraries, not as its installer.
set(deploy_only --no-system-d3d-compiler --no-system-dxc-compiler --no-opengl-sw --no-compiler-runtime
    --skip-plugin-types generic,iconengines,imageformats,networkinformation,tls)
if(WIN32 AND TARGET Qt6::windeployqt)
    add_custom_command(TARGET twintailor POST_BUILD
        COMMAND Qt6::windeployqt --no-translations ${deploy_only} $<TARGET_FILE:twintailor>
        COMMENT "Putting Qt's libraries next to twintailor")
endif()
twintailor_avatars_beside(twintailor)

file(GLOB avatars CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/assets/*.obj")
install(TARGETS twintailor RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ${avatars} DESTINATION ${CMAKE_INSTALL_BINDIR}/assets)
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/THIRD-PARTY.md" DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY "${PROJECT_SOURCE_DIR}/licenses" DESTINATION ${CMAKE_INSTALL_BINDIR})
qt_generate_deploy_app_script(TARGET twintailor OUTPUT_SCRIPT twintailor_deploy NO_UNSUPPORTED_PLATFORM_ERROR NO_TRANSLATIONS
    DEPLOY_TOOL_OPTIONS ${deploy_only})
install(SCRIPT ${twintailor_deploy})
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
include(InstallRequiredSystemLibraries)
