# Which source files clang-tidy reads, when it is asked for the files a change
# touched (TWINTAILOR_CLANG_TIDY=CHANGED, TWINTAILOR_CLANG_ANALYZER=CHANGED).
# Reading takes far longer than compiling, so a pull request has it read what it
# changed; the whole of main has it read all.
#
#   twintailor_analyzed_sources(sources ROOT ${PROJECT_SOURCE_DIR} CHANGED libs/core/src/Document.cpp ...)
#
# sets `sources` to the library .cpp files to read, as paths from ROOT, or to
# ALL when the checks themselves changed. With EVERYWHERE, those of the program,
# the tests, the benchmarks and the probes too. A changed .cpp is read. A changed
# header is read through one .cpp that includes it, as its own name's .cpp if
# there is one, else one that includes it by way of other headers: a header's
# functions are checked in any file that includes it. What the change of a header
# makes wrong in the other files that include it is found when all is read.
# Anything else (documents, CMake) is no reason to read a file.
#
# Run as a script it checks that answer, for the tests:
#
#   cmake -DROOT=<repository> "-DCHANGED=a|b" "-DEXPECT=x|y" [-DEVERYWHERE=ON] -P cmake/AnalyzedSources.cmake

function(twintailor_analyzed_sources result)
    cmake_parse_arguments(ARG "EVERYWHERE" "ROOT" "CHANGED" ${ARGN})
    set(picked "")
    set(code libs/*/src)
    set(headers_in libs/*/include libs/*/src)
    if(ARG_EVERYWHERE)
        list(APPEND code apps tests libs/*/tests)
        list(APPEND headers_in tests libs/*/tests)
    endif()
    foreach(path IN LISTS ARG_CHANGED)
        if(path STREQUAL ".clang-tidy")
            set(${result} ALL PARENT_SCOPE)
            return()
        endif()
        if(path MATCHES "^(libs/[a-z]+)/(src|include)/")
            set(own "${CMAKE_MATCH_1}/src")
        elseif(ARG_EVERYWHERE AND path MATCHES "^((libs/[a-z]+/)?tests|apps)/")
            cmake_path(GET path PARENT_PATH own)
        else()
            continue()
        endif()
        if(path MATCHES "\\.cpp$")
            # A file that was deleted is not read.
            if(EXISTS "${ARG_ROOT}/${path}")
                list(APPEND picked "${path}")
            endif()
        elseif(path MATCHES "/([A-Za-z0-9_]+)\\.h$" AND EXISTS "${ARG_ROOT}/${path}")
            set(stem "${CMAKE_MATCH_1}")
            if(EXISTS "${ARG_ROOT}/${own}/${stem}.cpp")
                list(APPEND picked "${own}/${stem}.cpp")
                continue()
            endif()
            # A .cpp that includes it, its own folder's first; else one that
            # includes a header that includes it, and so on a few headers deep.
            set(found "")
            set(wanted "${stem}")
            foreach(depth RANGE 1 4)
                string(REPLACE ";" "|" names "${wanted}")
                foreach(where "${own}" ${code})
                    file(GLOB_RECURSE candidates RELATIVE "${ARG_ROOT}" "${ARG_ROOT}/${where}/*.cpp")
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
                list(TRANSFORM headers_in REPLACE "(.+)" "${ARG_ROOT}/\\1/*.h" OUTPUT_VARIABLE all_headers)
                file(GLOB_RECURSE headers RELATIVE "${ARG_ROOT}" ${all_headers})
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
    if(EVERYWHERE)
        set(everywhere EVERYWHERE)
    endif()
    twintailor_analyzed_sources(got ${everywhere} ROOT "${ROOT}" CHANGED ${changed})
    if(NOT got STREQUAL expected)
        message(FATAL_ERROR "For\n  ${changed}\nit read\n  ${got}\nand it should read\n  ${expected}")
    endif()
    message(STATUS "Read: ${got}")
endif()
