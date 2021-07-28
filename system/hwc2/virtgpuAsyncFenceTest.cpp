#include <unistd.h>
#include <fcntl.h>
#include <xf86drm.h>
#include <drm.h>
#include <drm/virtgpu_drm.h>
#include <endian.h>
#include <sync/sync.h>

#include <chrono>
#include <iomanip>
#include <iostream>
#include <vector>
#include <thread>
#include <sstream>

struct drm_virtgpu_execbuffer_with_ring_idx {
    uint32_t flags;
    uint32_t size;
    uint64_t command; /* void* */
    uint64_t bo_handles;
    uint32_t num_bo_handles;
    int64_t fence_fd; /* in/out fence fd (see VIRTGPU_EXECBUF_FENCE_FD_IN/OUT) */
    uint32_t ring_idx; /* command ring index (see VIRTGPU_EXECBUF_RING_IDX) */
    uint32_t pad;
};

#ifndef DRM_VIRTGPU_CONTEXT_INIT

#define DRM_VIRTGPU_CONTEXT_INIT 0x0b
#define VIRTGPU_EXECBUF_RING_IDX 0x04

#define VIRTGPU_CONTEXT_PARAM_CAPSET_ID       0x0001
#define VIRTGPU_CONTEXT_PARAM_NUM_RINGS       0x0002
#define VIRTGPU_CONTEXT_PARAM_POLL_RINGS_MASK 0x0003
#define VIRTGPU_EXECBUF_FENCE_CONTEXT 0x04

struct drm_virtgpu_context_set_param {
    uint64_t param;
    uint64_t value;
};

struct drm_virtgpu_context_init {
    uint32_t num_params;
    uint32_t pad;

    /* pointer to drm_virtgpu_context_set_param array */
    uint64_t ctx_set_params;
};

/*
 * Queues an event on a fence to be delivered on the drm character device
 * when a fence from a pollable fence context has been signaled.  The param
 * VIRTGPU_CONTEXT_PARAM_POLL_RINGS_MASK specifies pollable rings during
 * context creation.
 */
#define DRM_VIRTGPU_EVENT_FENCE_SIGNALED 0x80000000

struct drm_virtgpu_event_fence {
    struct drm_event base;
    uint32_t ring_idx;
    uint32_t pad;
};

#else

#endif

#define DRM_IOCTL_VIRTGPU_CONTEXT_INIT                  \
        DRM_IOWR(DRM_COMMAND_BASE + DRM_VIRTGPU_CONTEXT_INIT,       \
                        struct drm_virtgpu_context_init)

class Logger {
 public:
  std::stringstream ss;
  const std::chrono::time_point<std::chrono::steady_clock>& baseTime;
  Logger(const std::chrono::time_point<std::chrono::steady_clock>& _baseTime): baseTime(_baseTime) {}
  ~Logger() {
    auto now = std::chrono::steady_clock::now();
    std::chrono::duration<double> elapsed = now - baseTime;
    std::cout << "[" << std::setw(9) << elapsed.count() << " s, tid = " << std::this_thread::get_id() << "] " << ss.str() << std::endl;
  }
  template<class T>
  Logger& operator<<(const T &msg) {
    ss << msg;
    return *this;
  }
};

#define LOG(baseTime) (Logger((baseTime)) << __func__ << "(" << __FILE__ << ":" << __LINE__ << "): ")

int test_main(const uint32_t wait_ms, const std::chrono::time_point<std::chrono::steady_clock> &start_time) {
  int fd;
  int res;

  fd = drmOpenRender(128);
  LOG(start_time) << "open drm fd = " << fd;

  if (fd < 0) {
    LOG(start_time) << "errno = " << errno;
    return 0;
  }

  struct drm_virtgpu_context_set_param drm_setparams[] = {
    { VIRTGPU_CONTEXT_PARAM_NUM_RINGS, 2 },
  };
  struct drm_virtgpu_context_init drm_ctx_init = {
    1, 0, (uint64_t)(uintptr_t)drm_setparams,
  };
  res = drmIoctl(fd, DRM_IOCTL_VIRTGPU_CONTEXT_INIT, &drm_ctx_init);
  LOG(start_time) << "virtgpu context init ret = " << res;
  if (res < 0) {
    LOG(start_time) << "errno = " << errno;
    return 0;
  }

  #define VIRTIO_GPU_NATIVE_SYNC_WAIT_FOR_MS (0xb000)
  std::vector<uint32_t> cmdDwords {
    VIRTIO_GPU_NATIVE_SYNC_WAIT_FOR_MS,
    htole32(wait_ms),
  };
  drm_virtgpu_execbuffer execbuffer = {
      .flags = VIRTGPU_EXECBUF_FENCE_FD_OUT | VIRTGPU_EXECBUF_FENCE_CONTEXT,
      .size = static_cast<uint32_t>(cmdDwords.size() * sizeof(uint32_t)),
      .command = (uint64_t)(cmdDwords.data()),
      .bo_handles = 0,
      .num_bo_handles = 0,
      .fence_fd = -1,
  };
  res = drmIoctl(fd, DRM_IOCTL_VIRTGPU_EXECBUFFER, &execbuffer);
  LOG(start_time) << "virtgpu execbuffer ioctl ret = " << res;
  if (res < 0) {
    LOG(start_time) << "errno = " << errno;
    return 0;
  }
  LOG(start_time) << "sync wait starts";
  res = sync_wait(execbuffer.fence_fd, 10000);
  LOG(start_time) << "sync wait ret = " << res;
  if (res < 0) {
    LOG(start_time) << "errno = " << errno;
    return 0;
  }

  close(execbuffer.fence_fd);
  close(fd);
  return 0;
}

int main() {
  auto now = std::chrono::steady_clock::now();
  std::thread t1(test_main, 1000, std::ref(now));
  std::thread t2(test_main, 2000, std::ref(now));
  t1.join();
  t2.join();
  return 0;
}
