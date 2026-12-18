cmake_minimum_required(VERSION 3.16)
project(kalagas_port C CXX)

if(NOT EMSCRIPTEN)
  message(FATAL_ERROR "Configure with: emcmake cmake -B build")
endif()

option(KALAGAS_THREADS "Build with pthreads. Also set isolate: true in index.html" OFF)
option(KALAGAS_GLES3 "The game uses OpenGL ES 3" {{GLES3}})

file(GLOB GAME_SOURCES CONFIGURE_DEPENDS src/*.c src/*.cpp game/*.c game/*.cpp)
if(EXISTS ${CMAKE_SOURCE_DIR}/lifted/image.bin) # made by: kalagas web lift
  file(GLOB LIFTED_SOURCES CONFIGURE_DEPENDS lifted/*.c runtime/*.c)
endif()
add_executable(game ${GAME_SOURCES} ${LIFTED_SOURCES})
target_include_directories(game PRIVATE include game src runtime lifted)
target_compile_definitions(game PRIVATE __ANDROID__=1 ANDROID=1 KALAGAS_WEB=1)
target_compile_options(game PRIVATE -O2)

# MAXIMUM_MEMORY stays at 1 GB because iPads close tabs that go much higher.
set(LINK_FLAGS -O2
  -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=64MB -sMAXIMUM_MEMORY=1GB -sSTACK_SIZE=1MB
  -sEXIT_RUNTIME=0 -sFULL_ES2=1 -sWASM_BIGINT=0 -lopenal -lidbfs.js
  "-sEXPORTED_RUNTIME_METHODS=['UTF8ToString','stringToUTF8','lengthBytesUTF8']"
  "-sEXPORTED_FUNCTIONS=['_main','_malloc','_free']")
if(EMSCRIPTEN_VERSION VERSION_LESS 3.1.25)
  list(REMOVE_ITEM LINK_FLAGS -sSTACK_SIZE=1MB)
  list(APPEND LINK_FLAGS -sTOTAL_STACK=1MB)
endif()
if(KALAGAS_GLES3)
  list(APPEND LINK_FLAGS -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sFULL_ES3=1)
endif()
if(KALAGAS_THREADS)
  target_compile_options(game PRIVATE -pthread)
  list(APPEND LINK_FLAGS -pthread -sPTHREAD_POOL_SIZE=4)
endif()
if(EXISTS ${CMAKE_SOURCE_DIR}/assets)
  list(APPEND LINK_FLAGS "SHELL:--preload-file \"${CMAKE_SOURCE_DIR}/assets@/assets\"")
endif()
if(KALAGAS_GLES3)
  target_compile_definitions(game PRIVATE KALAGAS_GLES3=1)
endif()
if(LIFTED_SOURCES)
  set_source_files_properties(${LIFTED_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
  list(APPEND LINK_FLAGS "SHELL:--preload-file \"${CMAKE_SOURCE_DIR}/lifted/image.bin@/lifted/image.bin\"")
endif()
target_link_options(game PRIVATE ${LINK_FLAGS})
set_target_properties(game PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/site)

file(GLOB PAGE_FILES kalagas-icon.* kalagas.webmanifest)
foreach(f ${PAGE_FILES})
  get_filename_component(name ${f} NAME)
  configure_file(${f} ${CMAKE_SOURCE_DIR}/site/${name} COPYONLY)
endforeach()
foreach(f index.html kalagas-runtime.js kalagas-sw.js)
  configure_file(${f} ${CMAKE_SOURCE_DIR}/site/${f} COPYONLY)
endforeach()
