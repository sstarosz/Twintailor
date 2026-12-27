# The document model: parameters, panels, operations, seams; formulas;
# evaluation to 2D outlines; files. Uses nothing but the standard library, and
# the system's calls that put a saved file on the disk (src/File.cpp).
twintailor_library(core SOURCES
    src/Curves.cpp
    src/Document.cpp
    src/Drawing.cpp
    src/Evaluate.cpp
    src/Expr.cpp
    src/Fields.cpp
    src/File.cpp
    src/Outline.cpp
    src/Pattern.cpp
    src/Shapes.cpp
    src/Text.cpp
    src/Version.cpp
)

# The version and the commit, for one file only (Help > About, --version).
set(commit unknown)
find_package(Git QUIET)
if(Git_FOUND)
    execute_process(COMMAND ${GIT_EXECUTABLE} rev-parse --short HEAD
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        RESULT_VARIABLE result OUTPUT_VARIABLE head OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(result EQUAL 0)
        set(commit ${head})
    endif()
endif()
# Configured again after a commit or a checkout, so that it names what is built.
if(EXISTS "${PROJECT_SOURCE_DIR}/.git/logs/HEAD")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/.git/logs/HEAD")
endif()
set_source_files_properties(src/Version.cpp PROPERTIES
    COMPILE_DEFINITIONS "TWINTAILOR_VERSION=\"${PROJECT_VERSION}\";TWINTAILOR_COMMIT=\"${commit}\"")

if(TWINTAILOR_BUILD_TESTS)
    add_subdirectory(tests)
endif()
