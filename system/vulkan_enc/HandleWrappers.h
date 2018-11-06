// Copyright (C) 2018 The Android Open Source Project
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
#pragma once

#include <hardware/hwvulkan.h>
#include <vulkan/vulkan.h>

namespace goldfish_vk {

struct Instance {
    hwvulkan_dispatch_t dispatch;
    VkInstance underlying;
};

struct PhysicalDevice {
    hwvulkan_dispatch_t dispatch;
    VkPhysicalDevice underlying;
};

struct Device {
    hwvulkan_dispatch_t dispatch;
    VkDevice underlying;
};

struct Queue {
    hwvulkan_dispatch_t dispatch;
    VkQueue underlying;
};

struct CommandBuffer {
    hwvulkan_dispatch_t dispatch;
    VkCommandBuffer underlying;
};


struct Instance* wrap_VkInstance(VkInstance);
struct PhysicalDevice* wrap_VkPhysicalDevice(VkPhysicalDevice);
struct Device* wrap_VkDevice(VkDevice);
struct Queue* wrap_VkQueue(VkQueue);
struct CommandBuffer* wrap_VkCommandBuffer(VkCommandBuffer);

struct Instance* discard_VkInstance(VkInstance);
struct PhysicalDevice* discard_VkPhysicalDevice(VkPhysicalDevice);
struct Device* discard_VkDevice(VkDevice);
struct Queue* discard_VkQueue(VkQueue);
struct CommandBuffer* discard_VkCommandBuffer(VkCommandBuffer);

} // namespace goldfish_vk
