# One test file per source file of the library. The tests that need Vulkan draw
# with whatever the machine has, and are skipped where it has none.
twintailor_unit_tests(render SOURCES
    CameraTests.cpp
    CardTests.cpp
    GizmoDrawingTests.cpp
    GizmoTests.cpp
    LabelsTests.cpp
    PickingTests.cpp
    RendererGeometryTests.cpp
    RendererTests.cpp
    RendererWindowTests.cpp
    SceneOfTests.cpp
    WindowChainTests.cpp
)
# As the library sees Vulkan: the tests of its insides use the same.
target_link_libraries(twintailor_render_tests PRIVATE Vulkan::Headers)
target_compile_definitions(twintailor_render_tests PRIVATE VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1)
if(WIN32)
    target_sources(twintailor_render_tests PRIVATE HiddenWindow.cpp)  # the window the tests draw into
    target_compile_definitions(twintailor_render_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# The same tests with Vulkan's validation layers watching, which report what
# passing pictures do not show: use of Vulkan against its rules, and work not
# waited for. Added where the SDK has the layer. Left out: the tests that ask
# for more memory than there is, or break Vulkan's rules to see a failure
# handled.
if(EXISTS "$ENV{VULKAN_SDK}/Bin/VkLayer_khronos_validation.json")
    add_test(NAME "render: Vulkan's validation layers find nothing" COMMAND twintailor_render_tests "~[beyond-memory]~[breaks-rules]")
    set_tests_properties("render: Vulkan's validation layers find nothing" PROPERTIES LABELS unit
        ENVIRONMENT "VK_LOADER_LAYERS_ENABLE=*validation;VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "VUID-;SYNC-HAZARD-")
endif()
