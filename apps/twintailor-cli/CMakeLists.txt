# The program for a terminal. It needs neither Qt nor Vulkan.
add_executable(twintailor-cli main.cpp)
target_link_libraries(twintailor-cli PRIVATE twintailor::core)
twintailor_warnings(twintailor-cli)

include(GNUInstallDirs)
install(TARGETS twintailor-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
