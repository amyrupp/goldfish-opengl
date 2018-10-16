set(GLESv1_CM_emulation_src gl.cpp)
android_add_shared_library(GLESv1_CM_emulation)
android_target_link_libraries(GLESv1_CM_emulation all PRIVATE goldfish)
android_target_compile_options(GLESv1_CM_emulation all PRIVATE -fvisibility=default)
android_target_compile_definitions(GLESv1_CM_emulation all PRIVATE "-DLOG_TAG=\"GLES_emulation\""
                                   "-DGL_GLEXT_PROTOTYPES")
android_target_link_libraries(GLESv1_CM_emulation all PUBLIC GLESv1_enc OpenglSystemCommon)
