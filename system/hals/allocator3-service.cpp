#include <android/hardware/graphics/allocator/3.0/IAllocator.h>
#include <hidl/LegacySupport.h>

using ::android::hardware::graphics::allocator::V3_0::IAllocator;
using ::android::hardware::defaultPassthroughServiceImplementation;

int main() {
    return defaultPassthroughServiceImplementation<IAllocator>();
}
