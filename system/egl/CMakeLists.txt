set(EGL_emulation_src eglDisplay.cpp egl.cpp ClientAPIExts.cpp)
android_add_shared_library(EGL_emulation)
# The libraries that we depend on.
android_target_link_libraries(EGL_emulation all PUBLIC OpenglSystemCommon)
android_target_link_libraries(EGL_emulation all PRIVATE goldfish)
android_target_compile_definitions(EGL_emulation
                                   all
                                   PRIVATE
                                   -DLOG_TAG=\"EGL_emulation\"
                                   -DEGL_EGLEXT_PROTOTYPES
                                   -DWITH_GLES2)

# We want to make sure that our methods are visible for others.
android_target_compile_options(EGL_emulation all PRIVATE -fvisibility=default)
