set(shader_headers)
foreach(shader surface.vert:surfaceVertexCode surface.frag:surfaceFragmentCode line.vert:lineVertexCode line.frag:lineFragmentCode)
    string(REPLACE ":" ";" parts ${shader})
    list(GET parts 0 file)
    list(GET parts 1 name)
    set(out ${CMAKE_CURRENT_BINARY_DIR}/shaders/${file}.h)
    add_custom_command(OUTPUT ${out}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/shaders
        COMMAND Vulkan::glslangValidator -V --target-env vulkan1.1 --vn ${name} -o ${out} ${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/${file}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/${file}
        COMMENT "Compiling the shader ${file}")
    list(APPEND shader_headers ${out})
endforeach()

twintailor_library(render
    SOURCES
        src/Camera.cpp
        src/Card.cpp
        src/Gizmo.cpp
        src/GizmoParts.cpp
        src/Labels.cpp
        src/Picking.cpp
        src/Renderer.cpp
        src/SceneOf.cpp
        src/WindowChain.cpp
        ${shader_headers}
    DEPENDS twintailor::session
    PRIVATE_DEPENDS Vulkan::Headers
)
target_include_directories(twintailor_render PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_definitions(twintailor_render PRIVATE VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1)
if(CMAKE_DL_LIBS)
    target_link_libraries(twintailor_render PRIVATE ${CMAKE_DL_LIBS})
endif()

if(TWINTAILOR_BUILD_TESTS)
    add_subdirectory(tests)
endif()
