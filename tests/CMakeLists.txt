# SPDX-License-Identifier: Apache-2.0
# Tests are found by file name, so adding one needs no edit here. CONFIGURE_DEPENDS re-checks at build time.

# Helpers shared by every test: this directory on the include path, plus anything in fake/.
file(GLOB MCP_TEST_FAKES CONFIGURE_DEPENDS fake/*.cpp)
if(MCP_TEST_FAKES)
    add_library(mcp_test_support STATIC ${MCP_TEST_FAKES})
    target_include_directories(mcp_test_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(mcp_test_support PUBLIC mcp::core)
else()
    add_library(mcp_test_support INTERFACE)
    target_include_directories(mcp_test_support INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(mcp_test_support INTERFACE mcp::core)
endif()

# Makes one executable and one ctest test per file matching `pattern`, tagged with `label` for `ctest -L`.
function(mcp_add_tests pattern label)
    file(GLOB sources CONFIGURE_DEPENDS ${pattern})
    foreach(source IN LISTS sources)
        get_filename_component(name ${source} NAME_WE)
        add_executable(${name} ${source})
        target_link_libraries(${name} PRIVATE mcp_test_support ${ARGN})
        add_test(NAME ${name} COMMAND ${name})
        set_tests_properties(${name} PROPERTIES LABELS ${label})
    endforeach()
endfunction()

if(MCP_BUILD_TESTS)
    mcp_add_tests(test_*.cpp unit)
    mcp_add_tests(conformance/test_*.cpp conformance)
    if(MCP_BUILD_PORT_PAHO)
        mcp_add_tests(paho/test_*.cpp paho mcp::port::paho)
    endif()

    # B1.7 is checked through the Paho port, so the coverage check needs that port's tests too.
    if(MCP_BUILD_PORT_PAHO AND MCP_ENABLE_RESOURCES AND MCP_ENABLE_PROMPTS)
        add_test(NAME conformance_coverage
                 COMMAND ${CMAKE_COMMAND} -DBINDING=${PROJECT_SOURCE_DIR}/docs/architecture/mqtt-binding.md
                         "-DTESTS=${CMAKE_CURRENT_SOURCE_DIR}/conformance$<SEMICOLON>${CMAKE_CURRENT_SOURCE_DIR}/paho"
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/check_conformance.cmake)
        set_tests_properties(conformance_coverage PROPERTIES LABELS conformance)
    endif()
endif()

# Installs into a scratch prefix and builds tests/package against it. Skipped where nothing can run, and for
# instrumented builds, whose library a plain consumer cannot link.
if(MCP_BUILD_TESTS AND MCP_INSTALL AND NOT CMAKE_CROSSCOMPILING AND NOT MCP_ENABLE_SANITIZERS AND NOT MCP_BUILD_FUZZERS)
    add_test(NAME package_consumer
             COMMAND ${CMAKE_COMMAND} -DBUILD_DIR=${PROJECT_BINARY_DIR}
                     -DCONSUMER_SOURCE=${CMAKE_CURRENT_SOURCE_DIR}/package
                     -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/package-check "-DGENERATOR=${CMAKE_GENERATOR}"
                     -DCXX=${CMAKE_CXX_COMPILER} "-DCXX_FLAGS=${CMAKE_CXX_FLAGS}"
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/check_package.cmake)
    set_tests_properties(package_consumer PROPERTIES LABELS package TIMEOUT 600)
endif()

# Needs a live broker, so a plain ctest never builds or runs these. The timeout turns a hang into a failure.
if(MCP_BUILD_INTEGRATION_TESTS)
    mcp_add_tests(integration/test_*.cpp integration mcp::port::paho)
    file(GLOB MCP_INTEGRATION_TESTS CONFIGURE_DEPENDS integration/test_*.cpp)
    foreach(source IN LISTS MCP_INTEGRATION_TESTS)
        get_filename_component(name ${source} NAME_WE)
        set_tests_properties(${name} PROPERTIES TIMEOUT 120)
    endforeach()
endif()

# Each fuzz_<name>.cpp gets its seed corpus from fuzz/corpus/<name>/. ctest runs every target over its corpus once,
# as a regression check; a real run is e.g. `fuzz_node_route -max_total_time=600 <scratch dir> <corpus dir>`.
if(MCP_BUILD_FUZZERS)
    file(GLOB MCP_FUZZERS CONFIGURE_DEPENDS fuzz/fuzz_*.cpp)
    foreach(source IN LISTS MCP_FUZZERS)
        get_filename_component(name ${source} NAME_WE)
        add_executable(${name} ${source})
        target_link_libraries(${name} PRIVATE mcp_test_support)
        target_link_options(${name} PRIVATE -fsanitize=fuzzer)
        string(REGEX REPLACE "^fuzz_" "" corpus ${name})
        add_test(NAME ${name}_corpus COMMAND ${name} -runs=0 ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/${corpus})
        set_tests_properties(${name}_corpus PROPERTIES LABELS fuzz)
    endforeach()
endif()
