cmake_minimum_required(VERSION 3.21)
project(LeonidaFR CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "GTA VI plugins are x64 only")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # no VC++ redist needed

# The SDK folder of a ViceHook release zip. Point this at a newer one to build against it.
set(VICEHOOK_SDK "${CMAKE_SOURCE_DIR}/SDK" CACHE PATH "ViceHook SDK folder (inc/ and lib/)")

add_library(LeonidaFR SHARED src/plugin.cpp src/host.cpp src/neonmenu.cpp src/mouse.cpp src/preview.cpp src/duty.cpp src/uniform.cpp src/els.cpp src/pointer.cpp
            src/hud.cpp src/person.cpp src/stop.cpp src/traffic.cpp
            src/radio.cpp src/callout.cpp)
set_target_properties(LeonidaFR PROPERTIES SUFFIX ".asi")
target_include_directories(LeonidaFR PRIVATE "${VICEHOOK_SDK}/inc" "${CMAKE_SOURCE_DIR}/SDK")
target_link_libraries(LeonidaFR PRIVATE "${VICEHOOK_SDK}/lib/ViceHook.lib")
target_compile_definitions(LeonidaFR PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(LeonidaFR PRIVATE /W4 /WX /utf-8)
