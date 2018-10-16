set(OpenglSystemCommon_src
    FormatConversions.cpp
    HostConnection.cpp
    QemuPipeStream.cpp
    ProcessPipe.cpp
    ThreadInfo_host.cpp)
android_add_shared_library(OpenglSystemCommon)
android_target_link_libraries(OpenglSystemCommon all PUBLIC GLESv1_enc GLESv2_enc renderControl_enc)
android_target_link_libraries(OpenglSystemCommon all PRIVATE goldfish)
android_target_include_directories(OpenglSystemCommon all PUBLIC .)
android_target_compile_options(OpenglSystemCommon all PRIVATE -fvisibility=default)
