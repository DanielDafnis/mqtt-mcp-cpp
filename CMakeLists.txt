# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.16)

# Shared by the ESP-IDF component and the native library below.
set(MCP_CORE_SOURCES
    src/version.cpp
    src/jsonrpc/types.cpp
    src/jsonrpc/message.cpp
    src/transport/correlator.cpp
    src/transport/topic_scheme.cpp
    src/transport/device_id.cpp
    src/transport/connection_manager.cpp
    src/transport/dedup_window.cpp
    src/transport/transport.cpp
    src/protocol/types.cpp
    src/protocol/request_context.cpp
    src/protocol/meta.cpp
    src/protocol/result.cpp
    src/protocol/discover.cpp
    src/protocol/presence.cpp
    src/protocol/schema.cpp
    src/protocol/tool.cpp
    src/protocol/tool_registry.cpp
    src/protocol/subscriptions.cpp
    src/core/dispatcher.cpp
    src/node/mcp_server.cpp
    src/node/mcp_client.cpp
    src/node/mcp_node.cpp
    src/node/presence.cpp
    src/node/capability.cpp
    src/node/subscriptions.cpp
)
set(MCP_RESOURCE_SOURCES src/protocol/resource.cpp src/protocol/resource_registry.cpp)
set(MCP_PROMPT_SOURCES src/protocol/prompt.cpp src/protocol/prompt_registry.cpp)

# ESP-IDF has already called project() and builds this directory as a component.
if(ESP_PLATFORM)
    idf_component_register(
        SRCS
            src/json/value_arduinojson.cpp
            ${MCP_CORE_SOURCES}
            ${MCP_RESOURCE_SOURCES}
            ${MCP_PROMPT_SOURCES}
            src/port/esp_idf/EspMqttTransport.cpp
            src/port/esp_idf/MessageTask.cpp
        INCLUDE_DIRS include src/port/esp_idf/include
        REQUIRES mqtt
        PRIV_REQUIRES arduinojson
    )
    target_compile_definitions(${COMPONENT_LIB} PUBLIC MCP_PROFILE_EMBEDDED MCP_JSON_BACKEND_ARDUINOJSON)
    target_compile_options(${COMPONENT_LIB} PRIVATE -fno-exceptions -fno-rtti)
    if(CONFIG_MCP_ENABLE_RESOURCES)
        target_compile_definitions(${COMPONENT_LIB} PUBLIC MCP_ENABLE_RESOURCES)
    endif()
    if(CONFIG_MCP_ENABLE_PROMPTS)
        target_compile_definitions(${COMPONENT_LIB} PUBLIC MCP_ENABLE_PROMPTS)
    endif()
    # Each Kconfig limit becomes an MCP_* define. PUBLIC, so users of the component see the same type layouts.
    foreach(limit IN ITEMS
            MAX_TOPIC_LEN MAX_DESCRIPTION_LEN MAX_PAYLOAD_BYTES MAX_USER_PROPERTIES MAX_USER_PROPERTY_BYTES
            MAX_TOOLS MAX_METHODS MAX_METHOD_NAME_LEN MAX_SCHEMA_PROPERTIES MAX_CONTENT_BLOCKS DEDUP_WINDOW_BYTES
            MAX_PENDING_REQUESTS MAX_POSTED_JOBS MAX_TRACKED_FILTERS CONNECT_PUBLISH_BYTES JSON_VALUE_POOL JSON_CHUNK_POOL
            MAX_RESOURCES MAX_RESOURCE_TEMPLATES MAX_RESOURCE_CONTENTS
            MAX_RESOURCE_TEXT_BYTES MAX_RESOURCE_SUBSCRIPTIONS MAX_PROMPTS MAX_PROMPT_MESSAGES
            MAX_PROMPT_ARGUMENTS)
        if(DEFINED CONFIG_MCP_${limit})
            target_compile_definitions(${COMPONENT_LIB} PUBLIC MCP_${limit}=${CONFIG_MCP_${limit}})
        endif()
    endforeach()
    return()
endif()

# The version is stated once, in include/mcp/version.hpp.
file(STRINGS include/mcp/version.hpp MCP_VERSION_LINE REGEX "#define MCP_VERSION_STRING ")
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" MCP_VERSION "${MCP_VERSION_LINE}")
project(mqtt_mcp_cpp VERSION ${MCP_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

# Paho needs a native build with exceptions, so embedded and cross builds leave it off.
if(CMAKE_CROSSCOMPILING OR MCP_PROFILE_EMBEDDED)
    set(MCP_BUILD_PORT_PAHO_DEFAULT OFF)
else()
    set(MCP_BUILD_PORT_PAHO_DEFAULT ON)
endif()

option(MCP_PROFILE_EMBEDDED "Fixed-capacity containers, no exceptions, no RTTI" OFF)
option(MCP_ENABLE_RESOURCES "Build resources/* support" ON)
option(MCP_ENABLE_PROMPTS "Build prompts/* support" ON)
option(MCP_BUILD_PORT_PAHO "Build the Eclipse Paho MQTT C++ port" ${MCP_BUILD_PORT_PAHO_DEFAULT})
option(MCP_BUILD_TESTS "Build the tests" ON)
option(MCP_BUILD_INTEGRATION_TESTS "Build the real-broker tests (needs MCP_BUILD_PORT_PAHO and a broker)" OFF)
option(MCP_BUILD_FUZZERS "Build the libFuzzer targets (Clang only)" OFF)
option(MCP_BUILD_EXAMPLES "Build examples/ (needs MCP_BUILD_PORT_PAHO)" OFF)
option(MCP_ENABLE_SANITIZERS "Build everything with ASan and UBSan" OFF)
option(MCP_WARNINGS_AS_ERRORS "Treat warnings in mcp_core as errors" OFF)
set(MCP_CONFIG_DEFINITIONS "" CACHE STRING
    "Limits from include/mcp/config.hpp to override, e.g. MCP_MAX_PAYLOAD_BYTES=4096;MCP_MAX_TOOLS=8")
set(MCP_JSON_BACKEND "nlohmann" CACHE STRING "JSON backend for mcp::json::Value (nlohmann|arduinojson)")
set_property(CACHE MCP_JSON_BACKEND PROPERTY STRINGS nlohmann arduinojson)
set(MCP_PAHO "AUTO" CACHE STRING "Paho source: AUTO (installed, else download), SYSTEM or BUNDLED")
set_property(CACHE MCP_PAHO PROPERTY STRINGS AUTO SYSTEM BUNDLED)
set(MCP_PAHO_GIT_TAG "v1.5.3" CACHE STRING "Paho MQTT C++ release downloaded when Paho is bundled")

if(MCP_BUILD_INTEGRATION_TESTS AND NOT MCP_BUILD_PORT_PAHO)
    message(FATAL_ERROR "MCP_BUILD_INTEGRATION_TESTS requires MCP_BUILD_PORT_PAHO=ON")
endif()
if(MCP_BUILD_EXAMPLES AND NOT MCP_BUILD_PORT_PAHO)
    message(FATAL_ERROR "MCP_BUILD_EXAMPLES requires MCP_BUILD_PORT_PAHO=ON")
endif()

# These flags come first so they also reach the fetched dependencies.
if(MCP_BUILD_FUZZERS)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "MCP_BUILD_FUZZERS needs Clang (libFuzzer); got ${CMAKE_CXX_COMPILER_ID}")
    endif()
    add_compile_options(-fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()
if(MCP_ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
    add_link_options(-fsanitize=address,undefined)
    # UBSan's vptr check needs RTTI, which the embedded profile compiles out.
    if(MCP_PROFILE_EMBEDDED)
        add_compile_options(-fno-sanitize=vptr)
    endif()
endif()

include(FetchContent)
include(GNUInstallDirs)

FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(nlohmann_json)

if(MCP_JSON_BACKEND STREQUAL "nlohmann")
    set(MCP_JSON_VALUE_SOURCE src/json/value_nlohmann.cpp)
elseif(MCP_JSON_BACKEND STREQUAL "arduinojson")
    set(MCP_JSON_VALUE_SOURCE src/json/value_arduinojson.cpp)
    FetchContent_Declare(ArduinoJson
        GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git
        GIT_TAG v7.4.3
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(ArduinoJson)
    if(NOT TARGET ArduinoJson::ArduinoJson)
        add_library(ArduinoJson::ArduinoJson ALIAS ArduinoJson)
    endif()
else()
    message(FATAL_ERROR "MCP_JSON_BACKEND must be 'nlohmann' or 'arduinojson', got: ${MCP_JSON_BACKEND}")
endif()

add_library(mcp_core STATIC ${MCP_JSON_VALUE_SOURCE} ${MCP_CORE_SOURCES})
add_library(mcp::core ALIAS mcp_core)
set_target_properties(mcp_core PROPERTIES EXPORT_NAME core)
target_compile_features(mcp_core PUBLIC cxx_std_17)
target_include_directories(mcp_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

if(MCP_ENABLE_RESOURCES)
    target_sources(mcp_core PRIVATE ${MCP_RESOURCE_SOURCES})
    target_compile_definitions(mcp_core PUBLIC MCP_ENABLE_RESOURCES)
endif()
if(MCP_ENABLE_PROMPTS)
    target_sources(mcp_core PRIVATE ${MCP_PROMPT_SOURCES})
    target_compile_definitions(mcp_core PUBLIC MCP_ENABLE_PROMPTS)
endif()

# The limits change type layouts, so they are PUBLIC: an application compiled with other values would not match.
foreach(definition IN LISTS MCP_CONFIG_DEFINITIONS)
    if(NOT definition MATCHES "^MCP_[A-Z0-9_]+=[0-9]+$")
        message(FATAL_ERROR "MCP_CONFIG_DEFINITIONS entries look like MCP_MAX_TOOLS=8, got: ${definition}")
    endif()
    target_compile_definitions(mcp_core PUBLIC ${definition})
endforeach()

if(MCP_PROFILE_EMBEDDED)
    target_compile_definitions(mcp_core PUBLIC MCP_PROFILE_EMBEDDED)
    if(MSVC)
        target_compile_options(mcp_core PRIVATE /EHs-c- /GR-)
    else()
        target_compile_options(mcp_core PRIVATE -fno-exceptions -fno-rtti)
    endif()
endif()

if(MCP_JSON_BACKEND STREQUAL "nlohmann")
    target_link_libraries(mcp_core PRIVATE $<BUILD_INTERFACE:nlohmann_json::nlohmann_json>)
else()
    target_compile_definitions(mcp_core PUBLIC MCP_JSON_BACKEND_ARDUINOJSON)
    target_link_libraries(mcp_core PRIVATE $<BUILD_INTERFACE:ArduinoJson::ArduinoJson>)
endif()

if(MSVC)
    target_compile_options(mcp_core PRIVATE /W4)
else()
    target_compile_options(mcp_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(MCP_WARNINGS_AS_ERRORS)
    target_compile_options(mcp_core PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/WX,-Werror>)
endif()

if(MCP_BUILD_PORT_PAHO)
    if(NOT MCP_PAHO MATCHES "^(AUTO|SYSTEM|BUNDLED)$")
        message(FATAL_ERROR "MCP_PAHO must be AUTO, SYSTEM or BUNDLED, got: ${MCP_PAHO}")
    endif()
    if(MCP_PAHO STREQUAL "SYSTEM")
        find_package(PahoMqttCpp CONFIG REQUIRED)
    elseif(MCP_PAHO STREQUAL "AUTO")
        find_package(PahoMqttCpp CONFIG QUIET)
    endif()

    if(PahoMqttCpp_FOUND)
        message(STATUS "mqtt-mcp-cpp: using installed Paho MQTT C++ ${PahoMqttCpp_VERSION}")
        if(TARGET PahoMqttCpp::paho-mqttpp3-static)
            set(MCP_PAHO_CPP_TARGET PahoMqttCpp::paho-mqttpp3-static)
        elseif(TARGET PahoMqttCpp::paho-mqttpp3)
            set(MCP_PAHO_CPP_TARGET PahoMqttCpp::paho-mqttpp3)
        else()
            message(FATAL_ERROR "The installed PahoMqttCpp package exports no paho-mqttpp3 target")
        endif()
    else()
        message(STATUS "mqtt-mcp-cpp: building bundled Paho MQTT C++ ${MCP_PAHO_GIT_TAG}")
        find_package(OpenSSL QUIET)
        option(MCP_PAHO_WITH_SSL "Build the bundled Paho with TLS support (needs OpenSSL)" ${OPENSSL_FOUND})
        set(PAHO_WITH_MQTT_C ON CACHE BOOL "" FORCE)
        set(PAHO_WITH_SSL ${MCP_PAHO_WITH_SSL} CACHE BOOL "" FORCE)
        set(PAHO_BUILD_STATIC ON CACHE BOOL "" FORCE)
        set(PAHO_BUILD_SHARED OFF CACHE BOOL "" FORCE)
        set(PAHO_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
        set(PAHO_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(PAHO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        set(PAHO_BUILD_DOCUMENTATION OFF CACHE BOOL "" FORCE)
        set(PAHO_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(paho_mqtt_cpp
            GIT_REPOSITORY https://github.com/eclipse-paho/paho.mqtt.cpp.git
            GIT_TAG ${MCP_PAHO_GIT_TAG}
            GIT_SHALLOW TRUE
            GIT_SUBMODULES_RECURSE TRUE
        )
        FetchContent_MakeAvailable(paho_mqtt_cpp)
        set(MCP_PAHO_CPP_TARGET paho-mqttpp3-static)
    endif()

    add_library(mcp_port_paho STATIC src/port/paho/PahoTransport.cpp)
    add_library(mcp::port::paho ALIAS mcp_port_paho)
    set_target_properties(mcp_port_paho PROPERTIES EXPORT_NAME port::paho)
    target_compile_features(mcp_port_paho PUBLIC cxx_std_17)
    target_include_directories(mcp_port_paho PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src/port/paho/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    )
    target_link_libraries(mcp_port_paho PUBLIC mcp::core ${MCP_PAHO_CPP_TARGET})
endif()

# Install rules, so another CMake project can find_package(mqtt-mcp-cpp). Off when this is a subproject.
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(MCP_INSTALL_DEFAULT ON)
else()
    set(MCP_INSTALL_DEFAULT OFF)
endif()
option(MCP_INSTALL "Generate install rules" ${MCP_INSTALL_DEFAULT})
if(MCP_INSTALL)
    include(CMakePackageConfigHelpers)
    set(MCP_CMAKE_INSTALL_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/mqtt-mcp-cpp)
    set(MCP_INSTALL_TARGETS mcp_core)
    install(DIRECTORY include/mcp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    if(MCP_BUILD_PORT_PAHO)
        list(APPEND MCP_INSTALL_TARGETS mcp_port_paho)
        install(DIRECTORY src/port/paho/include/mcp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    endif()
    install(TARGETS ${MCP_INSTALL_TARGETS} EXPORT mqtt-mcp-cppTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
    install(EXPORT mqtt-mcp-cppTargets NAMESPACE mcp:: DESTINATION ${MCP_CMAKE_INSTALL_DIR})

    set(MCP_PACKAGE_HAS_PAHO_PORT ${MCP_BUILD_PORT_PAHO})
    configure_package_config_file(cmake/mqtt-mcp-cppConfig.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/mqtt-mcp-cppConfig.cmake
        INSTALL_DESTINATION ${MCP_CMAKE_INSTALL_DIR}
    )
    # Before 1.0 a minor bump may break the API, so only the same minor matches.
    write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/mqtt-mcp-cppConfigVersion.cmake
        COMPATIBILITY SameMinorVersion
    )
    install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/mqtt-mcp-cppConfig.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/mqtt-mcp-cppConfigVersion.cmake
        DESTINATION ${MCP_CMAKE_INSTALL_DIR}
    )

    # pkg-config for the core alone; the Paho port's own dependencies are only described to CMake.
    get_target_property(MCP_PUBLIC_DEFINITIONS mcp_core INTERFACE_COMPILE_DEFINITIONS)
    set(MCP_PC_DEFINITIONS "")
    foreach(definition IN LISTS MCP_PUBLIC_DEFINITIONS)
        if(NOT definition MATCHES "^\\$<")
            string(APPEND MCP_PC_DEFINITIONS " -D${definition}")
        endif()
    endforeach()
    # Relative to the .pc file, so the package can be installed with any --prefix.
    file(RELATIVE_PATH MCP_PC_PREFIX_FROM_PCFILEDIR /root/${CMAKE_INSTALL_LIBDIR}/pkgconfig /root)
    configure_file(cmake/mqtt-mcp-cpp.pc.in ${CMAKE_CURRENT_BINARY_DIR}/mqtt-mcp-cpp.pc @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/mqtt-mcp-cpp.pc DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
    install(FILES LICENSE NOTICE THIRD_PARTY_NOTICES.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/mqtt-mcp-cpp)
endif()

if(MCP_BUILD_TESTS OR MCP_BUILD_FUZZERS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(MCP_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
