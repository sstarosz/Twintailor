set(scripts ${PROJECT_SOURCE_DIR}/cmake)

twintailor_check("the workflows name exact tools"
    COMMAND ${CMAKE_COMMAND} -DFOLDER=${PROJECT_SOURCE_DIR}/.github/workflows -P ${scripts}/CheckWorkflows.cmake)

foreach(tag "v${PROJECT_VERSION}" "v${PROJECT_VERSION}-rc1")
    twintailor_check("${tag} has this version's notes"
        COMMAND ${CMAKE_COMMAND} -DTAG=${tag} -DNOTES=${CMAKE_CURRENT_BINARY_DIR}/notes-${tag}.md -P ${scripts}/ReleaseNotes.cmake)
endforeach()
foreach(tag "v99.0.0" "${PROJECT_VERSION}" "v${PROJECT_VERSION}-beta")
    twintailor_check("the tag ${tag} is refused"
        COMMAND ${CMAKE_COMMAND} -DTAG=${tag} -DNOTES=${CMAKE_CURRENT_BINARY_DIR}/notes-refused.md -P ${scripts}/ReleaseNotes.cmake
        PROPERTIES WILL_FAIL TRUE)
endforeach()

string(REPLACE "." "\\." version "${PROJECT_VERSION}")
set(version_line "Twintailor ${version}(\\+[0-9]+)? \\(([0-9a-f]+|unknown)\\), built [0-9][0-9]-[0-9][0-9]-20[0-9][0-9] [0-9][0-9]:[0-9][0-9]")
twintailor_check("twintailor-cli --version prints the version and ends" COMMAND twintailor-cli --version PRINTS "${version_line}")
if(NOT TWINTAILOR_BUILD_UI)
    return()
endif()
twintailor_check("twintailor --version prints the version and ends" COMMAND twintailor --version PRINTS "${version_line}")

# A Debug build is not handed out: its libraries are not in the package.
if(WIN32)
    twintailor_check("the installed folder is complete, and its program starts"
        COMMAND ${CMAKE_COMMAND} -DBUILD=${CMAKE_BINARY_DIR} -DCONFIG=$<CONFIG> -DVERSION=${PROJECT_VERSION}
                -DFOLDER=${CMAKE_CURRENT_BINARY_DIR}/package-$<CONFIG> -P ${scripts}/CheckPackage.cmake
        CONFIGURATIONS Release RelWithDebInfo)
endif()
if(MSVC)
    twintailor_check("the program has its debug symbols"
        COMMAND ${CMAKE_COMMAND} -E sha256sum $<TARGET_PDB_FILE:twintailor>
        CONFIGURATIONS Release RelWithDebInfo)
endif()
