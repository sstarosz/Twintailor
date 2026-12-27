# The program for a terminal: it needs neither Qt nor Vulkan.
include(GNUInstallDirs)
add_executable(twintailor-cli cli.cpp)
target_link_libraries(twintailor-cli PRIVATE twintailor::version)
twintailor_warnings(twintailor-cli)
install(TARGETS twintailor-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# The program: it opens the window of libs/ui. Built when that is, unless
# TWINTAILOR_WINDOW is off.
if(NOT TARGET twintailor::ui OR NOT TWINTAILOR_WINDOW)
    return()
endif()
# Qt is looked for here too: windeployqt and the deploy script are seen only
# where it was.
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)

add_executable(twintailor WIN32 main.cpp)
# On Windows the program carries its icon and its version. assets/icon/twintailor.svg is the picture;
# twintailor.ico holds it drawn at 16 to 256 pixels. Elsewhere the window carries it (libs/ui).
if(WIN32)
    configure_file(twintailor.rc.in twintailor.rc @ONLY)
    target_sources(twintailor PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/twintailor.rc")
endif()
target_link_libraries(twintailor PRIVATE twintailor::ui)
twintailor_warnings(twintailor)
# Only what the window uses: its icons are drawn in code, the file dialogs
# are Windows' own, the 3D view is Vulkan and nothing goes over a network.
# The compiler's runtime is added below as plain libraries, not as its
# installer. What ships is listed in THIRD-PARTY.md and checked by
# cmake/CheckPackage.cmake.
set(deploy_only --no-system-d3d-compiler --no-system-dxc-compiler --no-opengl-sw --no-compiler-runtime
    --skip-plugin-types generic,iconengines,imageformats,networkinformation,tls)
# On Windows, Qt's DLLs and plugins go next to the program, so that it
# starts from the build folder.
if(WIN32 AND TARGET Qt6::windeployqt)
    add_custom_command(TARGET twintailor POST_BUILD
        COMMAND Qt6::windeployqt --no-translations ${deploy_only} $<TARGET_FILE:twintailor>
        COMMENT "Putting Qt's libraries next to twintailor")
endif()
twintailor_avatars_beside(twintailor)

# A package to hand out: cmake --install out/build/x64-win-msvc2026
# --config Release --prefix <folder> puts the program, Qt's libraries, the
# avatars and the licences in <folder> (Qt's plugins in <folder>/plugins).
# Elsewhere than on Windows, <folder>/bin takes the place of <folder>.
file(GLOB avatars CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/assets/*.obj")
install(TARGETS twintailor RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ${avatars} DESTINATION ${CMAKE_INSTALL_BINDIR}/assets)
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/THIRD-PARTY.md" DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY "${PROJECT_SOURCE_DIR}/licenses" DESTINATION ${CMAKE_INSTALL_BINDIR})
# Qt's libraries as the build folder has them (see windeployqt above).
qt_generate_deploy_app_script(TARGET twintailor OUTPUT_SCRIPT twintailor_deploy NO_UNSUPPORTED_PLATFORM_ERROR NO_TRANSLATIONS
    DEPLOY_TOOL_OPTIONS ${deploy_only})
install(SCRIPT ${twintailor_deploy})
# The compiler's runtime, so that the package starts where it is not installed.
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
include(InstallRequiredSystemLibraries)
