# Which source files clang-tidy's static analyzer reads, when it is asked for
# the files a change touched (TWINTAILOR_CLANG_ANALYZER=CHANGED). The analyzer
# follows every path through a function and is most of clang-tidy's time, so a
# pull request has it read what it changed; the whole of main has it read all.
#
#   twintailor_analyzed_sources(sources ROOT ${PROJECT_SOURCE_DIR} CHANGED libs/core/src/Document.cpp ...)
#
# sets `sources` to the library .cpp files to read, as paths from ROOT, or to
# ALL when the checks themselves changed. A changed .cpp is read. A changed
# header is read through one .cpp that includes it, as its own name's .cpp if
# there is one, else one that includes it by way of other headers: a header's
# functions are checked in any file that includes it.
# Anything else (documents, tests, CMake) is no reason to read a library.
#
# Run as a script it checks that answer, for the tests:
#
#   cmake -DROOT=<repository> "-DCHANGED=a|b" "-DEXPECT=x|y" -P cmake/AnalyzedSources.cmake

function(twintailor_analyzed_sources result)
    cmake_parse_arguments(ARG "" "ROOT" "CHANGED" ${ARGN})
    set(picked "")
    foreach(path IN LISTS ARG_CHANGED)
        if(path STREQUAL "libs/.clang-tidy")
            set(${result} ALL PARENT_SCOPE)
            return()
        endif()
        if(NOT path MATCHES "^libs/([a-z]+)/(src|include)/")
            continue()
        endif()
        set(library "${CMAKE_MATCH_1}")
        if(path MATCHES "\\.cpp$")
            # A file that was deleted is not read.
            if(EXISTS "${ARG_ROOT}/${path}")
                list(APPEND picked "${path}")
            endif()
        elseif(path MATCHES "/([A-Za-z0-9_]+)\\.h$" AND EXISTS "${ARG_ROOT}/${path}")
            set(stem "${CMAKE_MATCH_1}")
            if(EXISTS "${ARG_ROOT}/libs/${library}/src/${stem}.cpp")
                list(APPEND picked "libs/${library}/src/${stem}.cpp")
                continue()
            endif()
            # A .cpp that includes it, its own library's first; else one that
            # includes a header that includes it, and so on a few headers deep.
            set(found "")
            set(wanted "${stem}")
            foreach(depth RANGE 1 4)
                string(REPLACE ";" "|" names "${wanted}")
                foreach(where "${library}" "*")
                    file(GLOB_RECURSE candidates RELATIVE "${ARG_ROOT}" "${ARG_ROOT}/libs/${where}/src/*.cpp")
                    list(SORT candidates)
                    foreach(candidate IN LISTS candidates)
                        file(STRINGS "${ARG_ROOT}/${candidate}" hit LIMIT_COUNT 1
                             REGEX "#include [\"<]([^\">]*/)?(${names})\\.h[\">]")
                        if(hit)
                            set(found "${candidate}")
                            break()
                        endif()
                    endforeach()
                    if(found)
                        break()
                    endif()
                endforeach()
                if(found)
                    break()
                endif()
                file(GLOB_RECURSE headers RELATIVE "${ARG_ROOT}" "${ARG_ROOT}/libs/*/include/*.h" "${ARG_ROOT}/libs/*/src/*.h")
                foreach(header IN LISTS headers)
                    get_filename_component(header_stem "${header}" NAME_WE)
                    if(header_stem IN_LIST wanted)
                        continue()
                    endif()
                    file(STRINGS "${ARG_ROOT}/${header}" hit LIMIT_COUNT 1
                         REGEX "#include [\"<]([^\">]*/)?(${names})\\.h[\">]")
                    if(hit)
                        list(APPEND wanted "${header_stem}")
                    endif()
                endforeach()
            endforeach()
            if(found)
                list(APPEND picked "${found}")
            endif()
        endif()
    endforeach()
    list(REMOVE_DUPLICATES picked)
    list(SORT picked)
    set(${result} "${picked}" PARENT_SCOPE)
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    foreach(name ROOT CHANGED EXPECT)
        if(NOT DEFINED ${name})
            message(FATAL_ERROR "Give -D${name}=... ('|' between files).")
        endif()
    endforeach()
    string(REPLACE "|" ";" changed "${CHANGED}")
    string(REPLACE "|" ";" expected "${EXPECT}")
    twintailor_analyzed_sources(got ROOT "${ROOT}" CHANGED ${changed})
    if(NOT got STREQUAL expected)
        message(FATAL_ERROR "For\n  ${changed}\nit read\n  ${got}\nand it should read\n  ${expected}")
    endif()
    message(STATUS "Read: ${got}")
endif()
