/*
 * Copyright (C) 2020 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <string>
#include <errno.h>
#include <log/log.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <linux/vm_sockets.h>
#include <qemu_pipe_bp.h>

namespace {
int open_verbose_path(const char* name, int flags) {
    const int fd = QEMU_PIPE_RETRY(open(name, flags));
    if (fd < 0) {
        ALOGE("%s:%d: Could not open '%s': %s",
              __func__, __LINE__, name, strerror(errno));
    }
    return fd;
}

int open_verbose_vsock(const char* pipeName, unsigned int port, int flags) {
    const int fd = QEMU_PIPE_RETRY(socket(AF_VSOCK, SOCK_STREAM, 0));
    if (fd < 0) {
        ALOGE("rkir555 %s:%d socket failed with '%s' (%d)",
              __func__, __LINE__, strerror(errno), errno);
        return -1;
    }

    struct sockaddr_vm sa;
    memset(&sa, 0, sizeof(sa));
    sa.svm_family = AF_VSOCK;
    sa.svm_port = port;
    sa.svm_cid = VMADDR_CID_HOST;

    int r;

    r = QEMU_PIPE_RETRY(connect(fd, (struct sockaddr*)&sa, sizeof(sa)));
    if (r < 0) {
        ALOGE("rkir555 %s:%d connect(fd=%d port=%d pipeName=%s flags=%d) failed with '%s' (%d)",
              __func__, __LINE__, fd, port, pipeName, flags, strerror(errno), errno);
        close(fd);
        return -1;
    }

    if (flags & O_NONBLOCK) {
        r = QEMU_PIPE_RETRY(fcntl(fd, F_GETFL, 0));
        if (r < 0) {
            ALOGE("rkir555 %s:%d fcntl(F_GETFL fd=%d flags=%d pipeName=%s) failed with '%s' (%d)",
                  __func__, __LINE__, fd, flags, pipeName, strerror(errno), errno);
            close(fd);
            return -1;
        }
    
        r = QEMU_PIPE_RETRY(fcntl(fd, F_SETFL, r | O_NONBLOCK));
        if (r < 0) {
            ALOGE("rkir555 %s:%d fcntl(F_SETFL fd=%d flags=%d pipeName=%s) failed with '%s' (%d)",
                  __func__, __LINE__, fd, flags, pipeName, strerror(errno), errno);
            close(fd);
            return -1;
        }
    }

    return fd;
}

int open_verbose(const char* pipeName, int flags) {
    int port;
    if (!strcmp(pipeName, "opengles")) {
        port = 77881000;
    } else if (!strcmp(pipeName, "camera")) {
        port = 77882000;
    } else if (!strcmp(pipeName, "fingerprintlisten")) {
        port = 77883000;
    } else if (!strcmp(pipeName, "sensors")) {
        port = 77884000;
    } else if (!strcmp(pipeName, "QemuMiscPipe")) {
        port = 77885000;
    } else if (!strcmp(pipeName, "boot-properties")) {
        port = 77886000;
    } else if (!strcmp(pipeName, "qemud:wififorward")) {
        port = 77887000;
    } else if (!strcmp(pipeName, "qemud:network")) {
        port = 77888000;
    } else {
        port = 55000;
        ALOGE("rkir555 %s:%d pipeName=%s default port %d",
                  __func__, __LINE__, pipeName, port);
    }

    if (!strcmp(pipeName, "opengles1")) {
        return open_verbose_path("/dev/goldfish_pipe", flags);
    } else if (!strcmp(pipeName, "GLProcessPipe")) {
        return open_verbose_path("/dev/goldfish_pipe", flags);
    } else {
        timespec t = {};
        clock_gettime(CLOCK_MONOTONIC, &t);
        port += t.tv_nsec % 1000;

        const int fd = open_verbose_vsock(pipeName, port, flags);
        if (fd >= 0) {
            ALOGE("rkir555 %s:%d ok fd=%d pipeName=%s port=%d flags=%d",
                      __func__, __LINE__, fd, pipeName, port, flags);
            return fd;
        } else {
            return -1; //open_verbose_path("/dev/goldfish_pipe", flags);
        }
    }
}

}  // namespace

extern "C" {

int qemu_pipe_open_ns(const char* ns, const char* pipeName, int flags) {
    if (pipeName == NULL || pipeName[0] == '\0') {
        errno = EINVAL;
        return -1;
    }

    const int fd = open_verbose(pipeName, flags);
    if (fd < 0) {
        return fd;
    }

    char buf[256];
    int bufLen;
    if (ns) {
        bufLen = snprintf(buf, sizeof(buf), "pipe:%s:%s", ns, pipeName);
    } else {
        bufLen = snprintf(buf, sizeof(buf), "pipe:%s", pipeName);
    }

    if (qemu_pipe_write_fully(fd, buf, bufLen + 1)) {
        ALOGE("%s:%d: Could not connect to the '%s' service: %s",
              __func__, __LINE__, buf, strerror(errno));
        close(fd);
        return -1;
    }

    ALOGE("rkir555 %s:%d ok fd=%d pipeName=%s", __func__, __LINE__, fd, pipeName);
    return fd;
}

int qemu_pipe_open(const char* pipeName) {
    return qemu_pipe_open_ns(NULL, pipeName, O_RDWR | O_NONBLOCK);
}

void qemu_pipe_close(int pipe) {
    ALOGE("%s:%d fd=%d", __func__, __LINE__, pipe);
    close(pipe);
}

int qemu_pipe_read(int pipe, void* buffer, int size) {
    int r = read(pipe, buffer, size);
    if (r >= 8) {
        ALOGE("rkir555 %s:%d pipe=%d size=%d r=%d", __func__, __LINE__, pipe, size, r);
    } else if (r >= 0) {
        ALOGE("rkir555 %s:%d pipe=%d size=%d r=%d data='%*s'", __func__, __LINE__, pipe, size, r, r, (char*)buffer);
    } else if (errno != 11) {
        ALOGE("rkir555 %s:%d failed: pipe=%d size=%d '%s' (%d)", __func__, __LINE__, pipe, size, strerror(errno), errno);
    }
    return r;
}

int qemu_pipe_write(int pipe, const void* buffer, int size) {
    int r = write(pipe, buffer, size);
    if (r >= 0) {
        std::string str((const char*)buffer, r);
        ALOGE("rkir555 %s:%d pipe=%d size=%d r=%d data='%s'", __func__, __LINE__, pipe, size, r, str.c_str());
    } else {
        ALOGE("rkir555 %s:%d failed: pipe=%d size=%d '%s' (%d)", __func__, __LINE__, pipe, size, strerror(errno), errno);
    }
    return r;
}

int qemu_pipe_try_again(int ret) {
    return (ret < 0) && (errno == EINTR || errno == EAGAIN) && (usleep(250) == 0);
}

void qemu_pipe_print_error(int pipe) {
    ALOGE("pipe error: fd %d errno %d", pipe, errno);
}

}  // extern "C"
