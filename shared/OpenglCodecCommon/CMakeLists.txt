set(OpenglCodecCommon_host_src
    GLClientState.cpp
    GLESTextureUtils.cpp
    ChecksumCalculator.cpp
    GLSharedGroup.cpp
    glUtils.cpp
    IndexRangeCache.cpp
    SocketStream.cpp
    TcpStream.cpp
    auto_goldfish_dma_context.cpp
    # We are building fo the host, so include the dma & pipe.
    goldfish_dma_host.cpp qemu_pipe_host.cpp)
android_add_shared_library(OpenglCodecCommon_host)

# Dependencies that will be forwarded, not that most of these come from the emulator project.
android_target_link_libraries(OpenglCodecCommon_host all PUBLIC cutils log android-emu)
android_target_link_libraries(OpenglCodecCommon_host all PRIVATE goldfish)

# Includes that we wish to forward
android_target_include_directories(OpenglCodecCommon_host
                                   all
                                   PUBLIC
                                   ${GOLDFISH_ROOT_DIR}/host/include/libOpenglRender
                                   ${GOLDFISH_ROOT_DIR}/system/include
                                   ${ANDROID_QEMU2_TOP_DIR}/android/android-emugl/guest
                                   ${CMAKE_CURRENT_SOURCE_DIR})

# Addition compile options.
android_target_compile_options(OpenglCodecCommon_host all PRIVATE -fvisibility=default)
android_target_compile_definitions(OpenglCodecCommon_host all PRIVATE -DLOG_TAG=\"eglCodecCommon\")
