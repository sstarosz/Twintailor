# Tests that go across libraries: integration tests and benchmarks.
# The unit tests of each library are in libs/<library>/tests.
add_subdirectory(integration)
add_subdirectory(benchmarks)
add_subdirectory(probes)
