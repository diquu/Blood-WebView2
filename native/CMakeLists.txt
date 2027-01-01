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

add_library(blood_webview2 STATIC
  src/blood_webview2.cpp
  src/blood_webview2_ui.cpp
  tests/integration_suite.cpp)

target_compile_features(blood_webview2 PUBLIC cxx_std_17)
if(MSVC)
  target_compile_options(blood_webview2 PRIVATE /utf-8 /W4 /permissive-)
endif()
target_include_directories(blood_webview2 PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${WEBVIEW2_INCLUDE_DIR}")
target_compile_definitions(blood_webview2 PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(blood_webview2 PUBLIC "${WEBVIEW2_LOADER_LIBRARY}" user32 ole32)

set_target_properties(blood_webview2 PROPERTIES
  CXX_EXTENSIONS OFF
  MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Blood deliberately restricts lib_dirs to paths inside each package.
# Stage the generated .lib and the WebView2 static loader into each consumer package.
set(EXAMPLE_LIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../examples/minimal/vendor/lib")
set(TEST_LIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../tests/integration/vendor/lib")
add_custom_command(TARGET blood_webview2 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${EXAMPLE_LIB_DIR}" "${TEST_LIB_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:blood_webview2>" "${EXAMPLE_LIB_DIR}/blood_webview2.lib"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:blood_webview2>" "${TEST_LIB_DIR}/blood_webview2.lib"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WEBVIEW2_LOADER_LIBRARY}" "${EXAMPLE_LIB_DIR}/WebView2LoaderStatic.lib"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WEBVIEW2_LOADER_LIBRARY}" "${TEST_LIB_DIR}/WebView2LoaderStatic.lib"
  VERBATIM)
