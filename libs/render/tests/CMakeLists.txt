if(WIN32)
    set(tests_with_a_window HiddenWindow.cpp WindowChainTests.cpp)
endif()
twintailor_unit_tests(render SOURCES
    CameraTests.cpp
    CardTests.cpp
    GizmoTests.cpp
    GizmoPartsTests.cpp
    LabelsTests.cpp
    PickingTests.cpp
    RendererTests.cpp
    SceneOfTests.cpp
    ${tests_with_a_window}
)
target_link_libraries(twintailor_render_tests PRIVATE Vulkan::Headers)
target_compile_definitions(twintailor_render_tests PRIVATE VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1)

# Left out: the tests that ask for more memory than there is, or break Vulkan's rules to see a failure handled.
if(EXISTS "$ENV{VULKAN_SDK}/Bin/VkLayer_khronos_validation.json")
    add_test(NAME "render: Vulkan's validation layers find nothing" COMMAND twintailor_render_tests "~[beyond-memory]~[breaks-rules]")
    set_tests_properties("render: Vulkan's validation layers find nothing" PROPERTIES LABELS unit-slow
        ENVIRONMENT "VK_LOADER_LAYERS_ENABLE=*validation;VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "VUID-;SYNC-HAZARD-")
endif()
