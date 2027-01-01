cmake_minimum_required(VERSION 3.24)
project(BloodWebView2 LANGUAGES CXX)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Blood WebView2 currently supports Windows x64 only.")
endif()

if(NOT DEFINED WEBVIEW2_SDK_DIR)
  message(FATAL_ERROR "Set WEBVIEW2_SDK_DIR to the extracted Microsoft.Web.WebView2 NuGet package.")
endif()

find_path(WEBVIEW2_INCLUDE_DIR WebView2.h
  PATHS "${WEBVIEW2_SDK_DIR}/build/native/include"
  NO_DEFAULT_PATH REQUIRED)
find_library(WEBVIEW2_LOADER_LIBRARY WebView2LoaderStatic
  PATHS "${WEBVIEW2_SDK_DIR}/build/native/x64"
  NO_DEFAULT_PATH REQUIRED)

# Keep the standalone demo/test archive independent of pkg/ui's internal HWND
# resolver. Only the integration package links the optional pkg/ui bridge.
add_library(blood_webview2 STATIC
  src/blood_webview2.cpp
  tests/integration_suite.cpp)

add_library(blood_webview2_ui STATIC
  src/blood_webview2_ui.cpp)

foreach(target IN ITEMS blood_webview2 blood_webview2_ui)
  target_compile_features(${target} PUBLIC cxx_std_17)
  if(MSVC)
    target_compile_options(${target} PRIVATE /utf-8 /W4 /permissive-)
  endif()
  target_include_directories(${target} PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${WEBVIEW2_INCLUDE_DIR}")
  target_compile_definitions(${target} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(${target} PUBLIC "${WEBVIEW2_LOADER_LIBRARY}" user32 ole32)
  set_target_properties(${target} PROPERTIES
    CXX_EXTENSIONS OFF
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endforeach()

# Blood deliberately restricts lib_dirs to paths inside each package.
# Stage the base archive into both packages; only integration links the pkg/ui bridge.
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
