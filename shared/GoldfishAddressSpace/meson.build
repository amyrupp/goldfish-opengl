# Copyright 2022 Android Open Source Project
# SPDX-License-Identifier: MIT

inc_goldfish_address_space = include_directories('include')

files_lib_goldfish_address_space = files(
  'goldfish_address_space.cpp',
)

lib_goldfish_address_space = static_library(
   'goldfish_address_space',
   files_lib_goldfish_address_space,
   gfxstream_virtio_gpu_execbuf_cmd,
   cpp_args: cpp_args,
   include_directories: [inc_android_compat,
                         inc_goldfish_address_space,
                         inc_system,
                         inc_flatbuffers],
   dependencies: drm_dep
)
