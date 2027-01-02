twintailor_library(core SOURCES
    src/ClothMesh.cpp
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
)

# Compiled again with every change, so a library of its own: only the programs are linked again for it.
twintailor_library(version SOURCES src/Version.cpp)
set(version ${PROJECT_VERSION})
set(commit unknown)
if(Git_FOUND)
    set(git COMMAND ${GIT_EXECUTABLE} -C ${PROJECT_SOURCE_DIR})
    set(quietly OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(${git} rev-parse --short HEAD RESULT_VARIABLE failed OUTPUT_VARIABLE head ${quietly})
    if(NOT failed)
        set(commit ${head})
    endif()
    execute_process(${git} rev-list --count v${PROJECT_VERSION}..HEAD RESULT_VARIABLE failed OUTPUT_VARIABLE since ${quietly})
    if(NOT failed AND since GREATER 0)
        string(APPEND version "+${since}")
    endif()
    # Configured again after a commit or a checkout, so that it names what is built.
    execute_process(${git} rev-parse --path-format=absolute --git-path logs/HEAD RESULT_VARIABLE failed OUTPUT_VARIABLE log ${quietly})
    if(NOT failed AND EXISTS "${log}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${log}")
    endif()
endif()
file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/apps/*.cpp" "${PROJECT_SOURCE_DIR}/libs/*.cpp" "${PROJECT_SOURCE_DIR}/libs/*.h")
list(FILTER sources EXCLUDE REGEX "/libs/[a-z]+/tests/")
set_source_files_properties(src/Version.cpp PROPERTIES
    COMPILE_DEFINITIONS "TWINTAILOR_VERSION=\"${version}\";TWINTAILOR_COMMIT=\"${commit}\""
    OBJECT_DEPENDS "${sources}")

if(TWINTAILOR_BUILD_TESTS)
    add_subdirectory(tests)
endif()
