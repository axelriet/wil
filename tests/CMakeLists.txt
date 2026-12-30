
include(${PROJECT_SOURCE_DIR}/cmake/common_build_flags.cmake)

# All projects need to reference the WIL headers
include_directories(${PROJECT_SOURCE_DIR}/include)

# Because we don't always use msbuild, we need to run nuget manually
find_program(NUGET nuget)
if (NOT NUGET)
    message(FATAL_ERROR "Unable to find the nuget CLI tool. Please install it from https://www.nuget.org/downloads and ensure it has been added to the PATH")
endif()

execute_process(COMMAND
    ${NUGET} install Microsoft.Windows.CppWinRT -Version ${CPPWINRT_VERSION} -OutputDirectory packages
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    RESULT_VARIABLE ret)
if (NOT ret EQUAL 0)
    message(FATAL_ERROR "Failed to install nuget package Microsoft.Windows.CppWinRT.${CPPWINRT_VERSION}")
endif()

set(CPPWINRT ${CMAKE_BINARY_DIR}/packages/Microsoft.Windows.CppWinRT.${CPPWINRT_VERSION}/bin/cppwinrt.exe)
execute_process(COMMAND
    ${CPPWINRT} -input sdk+ -output include
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    RESULT_VARIABLE ret)
if (NOT ret EQUAL 0)
    message(FATAL_ERROR "Failed to run cppwinrt.exe")
endif()

# In general, we've supported C++14 as the minimum standard, however the C++17 standard is already a couple releases old
# and the Windows OS build has been on C++17 for some time. For the time being, we will still try and guard uses of
# C++17+ features, however we've started to take dependencies on C++17 features in the tests and therefore no longer
# build them with older standards
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Turn on CTest support
enable_testing()

include_directories(BEFORE SYSTEM ${CMAKE_BINARY_DIR}/include)

# The build pipelines have limitations that local development environments do not, so turn a few knobs
if (${FAST_BUILD})
    if (MSVC)
        replace_cxx_flag("/GR" "/GR-") # Disables RTTI
    else()
        add_compile_options(-fno-rtti)
    endif()

    add_definitions(-DCATCH_CONFIG_FAST_COMPILE -DWIL_FAST_BUILD)
endif()

# For some unknown reason, 'RelWithDebInfo' compiles with '/Ob1' as opposed to '/Ob2' which prevents inlining of
# functions not marked 'inline'. The reason we prefer 'RelWithDebInfo' over 'Release' is to get debug info, so manually
# revert to the desired (and default) inlining behavior as that exercises more interesting code paths
if (MSVC AND "${CMAKE_BUILD_TYPE}" STREQUAL "RelWithDebInfo")
    # TODO: This is currently blocked by an apparent Clang bug: https://github.com/llvm/llvm-project/issues/59690
    # replace_cxx_flag("/Ob1" "/Ob2")
endif()

set(COMMON_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/CommonTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ComTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/FileSystemTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/LazyMessageArgumentsStdcallTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/LazyMessageArgumentsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/MockingTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/NTResultTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ResourceTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ResultTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Rpc.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/SafeCastTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/StlTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TraceLoggingTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TraceLoggingTests_PartB.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/WindowingTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/WistdTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/wiTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../natvis/wil.natvis
    )

# Source files that can be compiled downlevel to at least Win7
set(DOWNLEVEL_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/NetworkTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/RegistryTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TokenHelpersTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/WatcherTests.cpp
    )

# Source files that require WinRT (Win8+ & can compile with App partition)
set(WINRT_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/UniqueWinRTEventTokenTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/WinRTTests.cpp
    )

# Source files that can compile on Win11+, but only on the Desktop partition
set(WIN11_DESKTOP_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/WinVerifyTrustTest.cpp
    )

# Clang explicitly disables coroutine support when targeting the Windows ABI for x86
set(HAS_COROUTINE_SUPPORT ON)
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "X86")
    set(HAS_COROUTINE_SUPPORT OFF)
endif()

set(COROUTINE_SOURCES "")
if (HAS_COROUTINE_SUPPORT)
    set(COROUTINE_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/CoroutineTests.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/CppWinRT20Tests.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/CppWinRTAuthoringTests.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/CppWinRTTests.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/app.manifest
        )
endif()

# It appears as though Clang has some issues with exception handling inside of coroutines, which causes issues when
# trying to run the ComApartmentVariableTests.cpp tests, so disable on Clang for now
if (NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set(COROUTINE_SOURCES
        ${COROUTINE_SOURCES}
        ${CMAKE_CURRENT_SOURCE_DIR}/ComApartmentVariableTests.cpp
        )
endif()

if (MSVC)
    add_link_options(/NATVIS:${CMAKE_SOURCE_DIR}/natvis/wil.natvis)
endif()

find_path(DETOURS_INCLUDE_DIRS detours/detours.h)
find_library(DETOURS_LIBRARY detours REQUIRED)

find_package(Catch2 CONFIG REQUIRED)

include_directories(${DETOURS_INCLUDE_DIRS})
add_definitions(-DNOMINMAX)

# We build the 'app' tests just to ensure various things can build for the App partition. We don't actually run them in
# an app container or anything. By building 'main.cpp' separately and linking to it, we allow the app tests to get the
# same callstack printing logic as the rest of the tests.
add_library(witest.main STATIC)
target_sources(witest.main
    PRIVATE
        main.cpp
    )
target_link_libraries(witest.main
    INTERFACE
        ${DETOURS_LIBRARY}
        Catch2::Catch2
        ntdll.lib
        dbghelp.lib
        ws2_32.lib
    )

link_libraries(witest.main)

add_subdirectory(app)
add_subdirectory(cpplatest)
add_subdirectory(noexcept)
add_subdirectory(normal)
add_subdirectory(win7)

add_test(NAME app COMMAND $<TARGET_FILE:witest.app>)
add_test(NAME cpplatest COMMAND $<TARGET_FILE:witest.cpplatest>)
add_test(NAME noexcept COMMAND $<TARGET_FILE:witest.noexcept>)
add_test(NAME normal COMMAND $<TARGET_FILE:witest>)
add_test(NAME win7 COMMAND $<TARGET_FILE:witest.win7>)

if (HAS_COROUTINE_SUPPORT)
    add_subdirectory(cppwinrt-notifiable-server-lock)
    add_test(NAME cppwinrt-notifiable-server-lock COMMAND $<TARGET_FILE:witest.cppwinrt-notifiable-server-lock>)
endif()

if (${WIL_ENABLE_ASAN})
    add_subdirectory(sanitize-address)
    add_test(NAME witest.asan COMMAND $<TARGET_FILE:witest.asan>)
endif()

# LazyMessageArgumentsStdcallTests.cpp is built without the precompiled header, and on x86 with another default calling
# convention than the other sources (/Gz), so that units built with different defaults report failures through the same
# macros in one binary
set(WIL_TEST_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}" app cpplatest noexcept normal win7)
if (${WIL_ENABLE_ASAN})
    list(APPEND WIL_TEST_DIRECTORIES sanitize-address)
endif()

set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/LazyMessageArgumentsStdcallTests.cpp
    DIRECTORY ${WIL_TEST_DIRECTORIES}
    PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

if (MSVC AND (CMAKE_SIZEOF_VOID_P EQUAL 4))
    set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/LazyMessageArgumentsStdcallTests.cpp
        DIRECTORY ${WIL_TEST_DIRECTORIES}
        PROPERTIES COMPILE_OPTIONS /Gz)
endif()

if (${WIL_ENABLE_UBSAN})
    # TODO: Disabled until https://github.com/microsoft/STL/issues/3568 is resolved
    # add_subdirectory(sanitize-undefined-behavior)
endif()

# Opt-in focused coverage for the compile-time settings that change lazy reporter types and call sites.
option(WIL_BUILD_LAZY_MESSAGE_MATRIX "Build lazy-message diagnostic-setting tests" OFF)
if (WIL_BUILD_LAZY_MESSAGE_MATRIX)
    foreach (diagnostics RANGE 0 5)
        foreach (inline_tests RANGE 0 1)
            foreach (caller_address RANGE 0 1)
                math(EXPR fail_fast_diagnostics "5 - ${diagnostics}")
                math(EXPR fail_fast_inline "1 - ${inline_tests}")
                math(EXPR fail_fast_caller "1 - ${caller_address}")
                set(target "witest.lazy.d${diagnostics}.i${inline_tests}.c${caller_address}")
                add_executable(${target}
                    LazyMessageArgumentsTests.cpp
                    LazyMessageArgumentsStdcallTests.cpp)
                target_compile_definitions(${target} PRIVATE
                    RESULT_DIAGNOSTICS_LEVEL=${diagnostics}
                    RESULT_INLINE_ERROR_TESTS=${inline_tests}
                    RESULT_INCLUDE_CALLER_RETURNADDRESS=${caller_address}
                    RESULT_DIAGNOSTICS_LEVEL_FAIL_FAST=${fail_fast_diagnostics}
                    RESULT_INLINE_ERROR_TESTS_FAIL_FAST=${fail_fast_inline}
                    RESULT_INCLUDE_CALLER_RETURNADDRESS_FAIL_FAST=${fail_fast_caller})
                add_test(NAME ${target} COMMAND $<TARGET_FILE:${target}>)
                set_tests_properties(${target} PROPERTIES LABELS "lazy-message")
            endforeach()
        endforeach()
    endforeach()
endif()

# Keep C++14 consumers independent of the C++17 test runner and its precompiled headers.
add_executable(witest.headers-cxx14 Cxx14HeaderTests.cpp)
set_target_properties(witest.headers-cxx14 PROPERTIES CXX_STANDARD 14 LINK_LIBRARIES "ws2_32.lib")
add_test(NAME witest.headers-cxx14 COMMAND $<TARGET_FILE:witest.headers-cxx14>)

add_executable(witest.array-deleters ArrayDeleterTests.cpp)
set_target_properties(witest.array-deleters PROPERTIES CXX_STANDARD 14 LINK_LIBRARIES "")
add_test(NAME witest.array-deleters COMMAND $<TARGET_FILE:witest.array-deleters>)

# This executable uses a private allocation-failure seam; do not combine it with other WIL translation units.
add_executable(witest.stored-failure-info StoredFailureInfoTests.cpp)
set_property(TARGET witest.stored-failure-info PROPERTY LINK_LIBRARIES "")
add_test(NAME witest.stored-failure-info COMMAND $<TARGET_FILE:witest.stored-failure-info>)
if (WIL_ENABLE_ASAN)
    add_executable(witest.stored-failure-info.asan StoredFailureInfoTests.cpp)
    set_property(TARGET witest.stored-failure-info.asan PROPERTY LINK_LIBRARIES "")
    target_compile_options(witest.stored-failure-info.asan PRIVATE -fsanitize=address)
    if (MSVC)
        target_link_options(witest.stored-failure-info.asan PRIVATE /INCREMENTAL:NO)
    endif()
    add_test(NAME witest.stored-failure-info.asan COMMAND $<TARGET_FILE:witest.stored-failure-info.asan>)
endif()

add_executable(witest.lazy-analysis LazyMessageAnalysisTests.cpp)
set_property(TARGET witest.lazy-analysis PROPERTY LINK_LIBRARIES "")
add_test(NAME witest.lazy-analysis COMMAND $<TARGET_FILE:witest.lazy-analysis>)
if (MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_executable(witest.lazy-analysis.prefast LazyMessageAnalysisTests.cpp)
    set_property(TARGET witest.lazy-analysis.prefast PROPERTY LINK_LIBRARIES "")
    target_compile_options(witest.lazy-analysis.prefast PRIVATE /analyze)
    add_test(NAME witest.lazy-analysis.prefast COMMAND $<TARGET_FILE:witest.lazy-analysis.prefast>)
endif()

add_executable(witest.wdf-locks WdfLockTests.cpp)
set_property(TARGET witest.wdf-locks PROPERTY LINK_LIBRARIES "")
add_test(NAME witest.wdf-locks COMMAND $<TARGET_FILE:witest.wdf-locks>)
add_executable(witest.lock-guards LockGuardTests.cpp)
set_property(TARGET witest.lock-guards PROPERTY LINK_LIBRARIES "")
add_test(NAME witest.lock-guards COMMAND $<TARGET_FILE:witest.lock-guards>)
# The lock checks are in the concurrency checker, which '/analyze' alone does not run: it is an extension of a plugin that sits
# next to the compiler, and is selected with an environment variable.
if (MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    get_filename_component(WIL_COMPILER_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set(WIL_ESPX_ENGINE "${WIL_COMPILER_DIR}/EspXEngine.dll")
    if (EXISTS "${WIL_ESPX_ENGINE}")
        foreach (lock_test "wdf-locks;WdfLockTests.cpp" "lock-guards;LockGuardTests.cpp")
            list(GET lock_test 0 lock_test_name)
            list(GET lock_test 1 lock_test_source)
            set(target "witest.${lock_test_name}.prefast")
            add_executable(${target} ${lock_test_source})
            set_target_properties(${target} PROPERTIES
                LINK_LIBRARIES ""
                CXX_COMPILER_LAUNCHER "${CMAKE_COMMAND};-E;env;Esp_Extensions=ConcurrencyCheck.dll")
            target_compile_options(${target} PRIVATE
                # Only the lock checks are errors, not what else the analysis reports in the SDK and WIL headers
                /analyze /analyze:WX- "/analyze:plugin${WIL_ESPX_ENGINE}" /we26110 /we26111 /we26117 /we26165 /we26166 /we26167)
            add_test(NAME ${target} COMMAND $<TARGET_FILE:${target}>)
        endforeach()
    endif()
endif()
