set(INTERNAL_DIRS
    core/device
    core/profiler
    core/validation
    core/scheduler
    compute/motion
    compute/filters
    compute/transforms
    compute/reconstruction
    compute/temporal
    codecs/vvc
    integrations/ffmpeg
    "${GEN}")
list(TRANSFORM INTERNAL_DIRS PREPEND "${PROJECT_SOURCE_DIR}/" REGEX "^[a-z]+/")
target_sources(vvenc PRIVATE
    core/profiler/trace28.cpp
    core/scheduler/pool16.cpp
    compute/motion/bounds.cpp
    compute/motion/field.cpp
    compute/motion/multi.cpp
    compute/motion/resident.cpp
    compute/motion/tz.cpp
    compute/filters/filters.cpp
    compute/reconstruction/recon19.cpp
    compute/temporal/mctf23.cpp)
target_include_directories(vvenc PRIVATE ${INTERNAL_DIRS})
target_link_libraries(vvenc PRIVATE Vulkan::Vulkan)
target_compile_features(vvenc PRIVATE cxx_std_17)
target_compile_options(vvenc PRIVATE /GT)
if(TARGET vvenc_x86_simd)
  target_include_directories(vvenc_x86_simd PRIVATE ${INTERNAL_DIRS})
  target_compile_features(vvenc_x86_simd PRIVATE cxx_std_17)
endif()
find_path(VVC_NVTX28_INCLUDE nvtx3/nvToolsExt.h HINTS "$ENV{VVC_NVTX_INCLUDE}" "$ENV{CUDA_PATH}/include")
if(VVC_NVTX28_INCLUDE)
  target_include_directories(vvenc PRIVATE "${VVC_NVTX28_INCLUDE}")
  target_compile_definitions(vvenc PRIVATE VVC_HAVE_NVTX28)
endif()

add_library(vkcf_interop STATIC integrations/ffmpeg/direct.cpp)
target_include_directories(vkcf_interop PRIVATE ffmpeg/include "${GEN}")
target_link_libraries(vkcf_interop PUBLIC Vulkan::Vulkan "${PROJECT_SOURCE_DIR}/ffmpeg/lib/avutil.lib")
add_library(vkcf_runtime SHARED compute/transforms/blocks.cpp codecs/av2/backend.cpp codecs/av2/motion.cpp core/registry.cpp core/frames.cpp codecs/vvc/driver.cpp core/profiler/energy.cpp)
# Localized MSVC /showIncludes may go undetected by Ninja. Both translation
# units instantiate Search and must agree on its layout even in incremental builds.
set_property(SOURCE compute/transforms/blocks.cpp codecs/av2/motion.cpp APPEND PROPERTY OBJECT_DEPENDS
    "${GEN}/search.inc;${PROJECT_SOURCE_DIR}/compute/motion/search.hpp;${PROJECT_SOURCE_DIR}/compute/motion/device-trace.hpp;${PROJECT_SOURCE_DIR}/compute/kernel.hpp;${PROJECT_SOURCE_DIR}/core/memory/vram.hpp")
set_property(SOURCE compute/transforms/blocks.cpp APPEND PROPERTY OBJECT_DEPENDS "${GEN}/blocks.inc")
set_property(SOURCE codecs/av2/backend.cpp APPEND PROPERTY OBJECT_DEPENDS
    "${PROJECT_SOURCE_DIR}/codecs/av2/frame-session.hpp;${PROJECT_SOURCE_DIR}/integrations/ffmpeg/av2-frames.h;${PROJECT_SOURCE_DIR}/integrations/ffmpeg/media.hpp")
set_property(SOURCE codecs/av2/motion.cpp APPEND PROPERTY OBJECT_DEPENDS
    "${GEN}/av2_tip_pack.inc;${GEN}/av2_tip8.inc;${GEN}/av2_tip.inc;${GEN}/av2_refinemv.inc;${GEN}/av2_screen.inc;${GEN}/av2_half.inc;${GEN}/av2_center.inc;${GEN}/av2_joint.inc;${GEN}/av2_cdef_fused.inc;${GEN}/av2_cdef_uv.inc;${GEN}/av2_cdef_luma.inc;${GEN}/av2_cdef.inc;${GEN}/av2_field.inc;${GEN}/av2_gdf.inc;${GEN}/av2_gdf_apply.inc;${GEN}/av2_temporal.inc;${GEN}/av2_open_me.inc;${GEN}/av2_dip.inc;${PROJECT_SOURCE_DIR}/codecs/av2/activity.hpp;${PROJECT_SOURCE_DIR}/codecs/av2/joint.hpp;${PROJECT_SOURCE_DIR}/codecs/av2/cdef-map.hpp;${PROJECT_SOURCE_DIR}/codecs/av2/dip.hpp;${PROJECT_SOURCE_DIR}/codecs/av2/recon-window.hpp;${PROJECT_SOURCE_DIR}/codecs/av2/open-me.hpp;${PROJECT_SOURCE_DIR}/codecs/av2/temporal.hpp;${PROJECT_SOURCE_DIR}/codecs/av2/field.hpp;${PROJECT_SOURCE_DIR}/codecs/av2/gdf.hpp;${PROJECT_SOURCE_DIR}/codecs/av2/hooks.h")
set_target_properties(vkcf_runtime PROPERTIES OUTPUT_NAME vkcf ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
target_compile_definitions(vkcf_runtime PRIVATE VKCF_BUILD)
target_include_directories(vkcf_runtime PUBLIC include PRIVATE ${INTERNAL_DIRS} ffmpeg/include "${GEN}/src/thirdparty/nlohmann_json/single_include")
target_link_directories(vkcf_runtime PRIVATE "${PROJECT_SOURCE_DIR}/ffmpeg/lib")
target_link_libraries(vkcf_runtime PRIVATE vkcf_interop Vulkan::Vulkan vvenc avcodec avformat avutil swscale)
file(GLOB DLLS "${PROJECT_SOURCE_DIR}/ffmpeg/bin/*.dll")
add_custom_command(TARGET vkcf_runtime POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different ${DLLS} "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}" VERBATIM)

# The optional software-only integration test has its own DLL directory.
# Never add its binaries to the CLI or redistributable package.
get_target_property(VKCF_NATIVE_SOURCES vkcf_runtime SOURCES)
add_library(av2_sw_runtime SHARED EXCLUDE_FROM_ALL ${VKCF_NATIVE_SOURCES})
set_target_properties(av2_sw_runtime PROPERTIES OUTPUT_NAME vkcf
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/sw-av2"
    ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/sw-av2")
target_compile_definitions(av2_sw_runtime PRIVATE VKCF_BUILD VKCF_SOFTWARE_TEST_ONLY=1)
target_include_directories(av2_sw_runtime PRIVATE include ${INTERNAL_DIRS} ffmpeg/include "${GEN}/src/thirdparty/nlohmann_json/single_include")
target_link_directories(av2_sw_runtime PRIVATE "${PROJECT_SOURCE_DIR}/ffmpeg/lib")
target_link_libraries(av2_sw_runtime PRIVATE vkcf_interop Vulkan::Vulkan vvenc avcodec avformat avutil swscale)
add_custom_command(TARGET av2_sw_runtime POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different ${DLLS} "$<TARGET_FILE_DIR:av2_sw_runtime>" VERBATIM)

add_executable(vkcf apps/cli/main.cpp)
target_link_libraries(vkcf PRIVATE vkcf_runtime)
add_executable(vkcf_studio WIN32 apps/studio/studio.cpp)
target_link_libraries(vkcf_studio PRIVATE user32 gdi32 shell32 comctl32 comdlg32)
set_target_properties(vkcf_studio PROPERTIES OUTPUT_NAME "VKCF-Studio")
