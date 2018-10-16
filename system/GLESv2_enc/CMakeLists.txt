set(GLESv2_enc_src
    GL2EncoderUtils.cpp
    GL2Encoder.cpp
    GLESv2Validation.cpp
    gl2_client_context.cpp
    gl2_enc.cpp
    gl2_entry.cpp
    ../enc_common/IOStream_common.cpp)
android_add_shared_library(GLESv2_enc)
android_target_link_libraries(GLESv2_enc all PUBLIC OpenglCodecCommon_host)
android_target_link_libraries(GLESv2_enc all PRIVATE goldfish)
android_target_include_directories(GLESv2_enc all PUBLIC .)
android_target_compile_options(GLESv2_enc all PRIVATE -fvisibility=default)
android_target_compile_definitions(GLESv2_enc all PRIVATE -DLOG_TAG=\"emuglGLESv2_enc\")
