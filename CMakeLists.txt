cmake_minimum_required(VERSION 3.5)
project(goldfish-opengl)

# Note that we cannot build this outside of the emulator right now.

# We start of defining an interface library that defines all the compiler
# settings we wish to use for all libs. please keep this at a bare minimum!
set(GOLDFISH_ROOT_DIR ${CMAKE_CURRENT_LIST_DIR})
android_add_interface(goldfish)
android_target_compile_options(goldfish all INTERFACE "-fvisibility=default")
android_target_include_directories(goldfish all INTERFACE ${ANDROID_QEMU2_TOP_DIR}/android/android-emugl/guest)
android_target_compile_definitions(goldfish
                                   all
                                   INTERFACE
                                   "-DANDROID"
                                   "-DEMULATOR_OPENGL_POST_O=1"
                                   "-DGOLDFISH_HIDL_GRALLOC"
                                   "-DHOST_BUILD"
                                   "-DGL_GLEXT_PROTOTYPES"
                                   # Uncomment the flag below for extensive debug logging, make sure to suppress all warnings
                                   # "-DEMUGL_DEBUG=1"
                                   "-DPAGE_SIZE=4096"
                                   "-DPLATFORM_SDK_VERSION=29")


add_subdirectory(shared/OpenglCodecCommon)
add_subdirectory(system/GLESv1_enc)
add_subdirectory(system/GLESv2_enc)
add_subdirectory(system/renderControl_enc)
add_subdirectory(system/OpenglSystemCommon)

# System shared libs
add_subdirectory(system/GLESv1)
add_subdirectory(system/GLESv2)
add_subdirectory(system/gralloc)
add_subdirectory(system/egl)
