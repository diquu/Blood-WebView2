cmake_minimum_required(VERSION 3.24)
project(BloodWebView2 LANGUAGES C CXX)

option(BLOOD_WEBVIEW2_ENABLE_TEST_HOOKS "Enable deterministic failure injection hooks for CI tests" OFF)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Blood WebView2 currently supports Windows x64 only.")
endif()

if(NOT DEFINED WEBVIEW2_SDK_DIR)
  message(FATAL_ERROR "Set WEBVIEW2_SDK_DIR to the extracted Microsoft.Web.WebView2 NuGet package.")
endif()

if(NOT DEFINED BLOOD_UI_SOURCE_DIR OR NOT EXISTS "${BLOOD_UI_SOURCE_DIR}/ui_win_host_lease.h")
  message(FATAL_ERROR "Set BLOOD_UI_SOURCE_DIR to the patched Blood pkg/ui source directory.")
endif()

find_path(WEBVIEW2_INCLUDE_DIR WebView2.h
  PATHS "${WEBVIEW2_SDK_DIR}/build/native/include"
  NO_DEFAULT_PATH REQUIRED)
find_library(WEBVIEW2_LOADER_LIBRARY WebView2LoaderStatic
  PATHS "${WEBVIEW2_SDK_DIR}/build/native/x64"
  NO_DEFAULT_PATH REQUIRED)

# The minimal example must not acquire a dependency on pkg/ui's internal HWND resolver.
add_library(blood_webview2 STATIC
  src/blood_webview2.cpp)

# Optional production bridge for a borrowed pkg/ui host HWND.
add_library(blood_webview2_ui STATIC
  src/blood_webview2_ui.cpp)

# Dynamic native tests are linked only by the Blood integration runner.
add_library(blood_webview2_tests STATIC
  tests/integration_suite.cpp)

# Compile the public lease header as strict C as well as C++ (the adapter).
add_library(blood_ui_host_lease_abi_c OBJECT tests/host_lease_abi.c)
set_target_properties(blood_ui_host_lease_abi_c PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(blood_ui_host_lease_abi_c PRIVATE "${BLOOD_UI_SOURCE_DIR}")

foreach(target IN ITEMS blood_webview2 blood_webview2_ui blood_webview2_tests)
  target_compile_features(${target} PUBLIC cxx_std_17)
  if(MSVC)
    target_compile_options(${target} PRIVATE /utf-8 /W4 /permissive-)
  endif()
  target_include_directories(${target} PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${BLOOD_UI_SOURCE_DIR}"
    "${WEBVIEW2_INCLUDE_DIR}")
  target_compile_definitions(${target} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(${target} PUBLIC "${WEBVIEW2_LOADER_LIBRARY}" user32 ole32 comctl32)
  set_target_properties(${target} PROPERTIES
    CXX_EXTENSIONS OFF
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endforeach()

if(BLOOD_WEBVIEW2_ENABLE_TEST_HOOKS)
  target_compile_definitions(blood_webview2_ui PRIVATE BLOOD_WEBVIEW2_TESTING=1)
endif()

# Blood deliberately restricts lib_dirs to paths inside each package.
# The standalone example gets only the base adapter. Integration links all three archives.
set(EXAMPLE_LIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../examples/minimal/vendor/lib")
set(TEST_LIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../tests/integration/vendor/lib")
add_custom_command(TARGET blood_webview2 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${EXAMPLE_LIB_DIR}" "${TEST_LIB_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:blood_webview2>" "${EXAMPLE_LIB_DIR}/blood_webview2.lib"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:blood_webview2>" "${TEST_LIB_DIR}/blood_webview2.lib"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WEBVIEW2_LOADER_LIBRARY}" "${EXAMPLE_LIB_DIR}/WebView2LoaderStatic.lib"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WEBVIEW2_LOADER_LIBRARY}" "${TEST_LIB_DIR}/WebView2LoaderStatic.lib"
  VERBATIM)

add_custom_command(TARGET blood_webview2_ui POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${TEST_LIB_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:blood_webview2_ui>" "${TEST_LIB_DIR}/blood_webview2_ui.lib"
  VERBATIM)

add_custom_command(TARGET blood_webview2_tests POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${TEST_LIB_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:blood_webview2_tests>" "${TEST_LIB_DIR}/blood_webview2_tests.lib"
  VERBATIM)
