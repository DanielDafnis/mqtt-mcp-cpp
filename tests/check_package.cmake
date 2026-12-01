# SPDX-License-Identifier: Apache-2.0
# Installs the build tree into a scratch prefix, then configures, builds and runs tests/package against it alone.
# Usage: cmake -DBUILD_DIR=<build> -DCONSUMER_SOURCE=<tests/package> -DWORK_DIR=<scratch> -DGENERATOR=<gen>
#        [-DCXX=<compiler> -DCXX_FLAGS=<flags>] -P check_package.cmake
# The consumer is built with the library's compiler and flags.

file(REMOVE_RECURSE "${WORK_DIR}")
set(prefix "${WORK_DIR}/prefix")
set(consumer "${WORK_DIR}/consumer")

function(run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "failed: ${ARGN}\n${output}")
    endif()
endfunction()

run(${CMAKE_COMMAND} --install "${BUILD_DIR}" --prefix "${prefix}")
set(compiler_args "")
if(CXX)
    list(APPEND compiler_args "-DCMAKE_CXX_COMPILER=${CXX}" "-DCMAKE_CXX_FLAGS=${CXX_FLAGS}")
endif()
run(${CMAKE_COMMAND} -S "${CONSUMER_SOURCE}" -B "${consumer}" -G "${GENERATOR}" "-DCMAKE_PREFIX_PATH=${prefix}"
    ${compiler_args})
run(${CMAKE_COMMAND} --build "${consumer}")
if(EXISTS "${consumer}/consumer.exe")
    run("${consumer}/consumer.exe")
else()
    run("${consumer}/consumer")
endif()
# The same consumer, core only, built from pkg-config's flags.
find_program(PKG_CONFIG pkg-config)
if(PKG_CONFIG AND CXX)
    set(ENV{PKG_CONFIG_PATH} "${prefix}/lib/pkgconfig:${prefix}/lib64/pkgconfig")
    execute_process(COMMAND ${PKG_CONFIG} --cflags --libs mqtt-mcp-cpp OUTPUT_VARIABLE flags RESULT_VARIABLE result
                    OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "pkg-config does not find mqtt-mcp-cpp")
    endif()
    separate_arguments(flags UNIX_COMMAND "${flags}")
    separate_arguments(extra UNIX_COMMAND "${CXX_FLAGS}")
    run(${CXX} -std=c++17 ${extra} "${CONSUMER_SOURCE}/main.cpp" ${flags} -o "${WORK_DIR}/pkg-consumer")
    run("${WORK_DIR}/pkg-consumer")
endif()
message(STATUS "the installed package builds and runs a consumer")
