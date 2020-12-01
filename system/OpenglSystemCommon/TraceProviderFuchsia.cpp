/*
 * Copyright (C) 2020 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "TraceProviderFuchsia.h"

#include <log/log.h>

#include <lib/async-loop/default.h>
#include <lib/async/cpp/task.h>
#include <lib/fdio/directory.h>
#include <lib/zx/channel.h>

// static
TraceProviderFuchsia* TraceProviderFuchsia::get() {
    if (!s_traceProviderFuchsia) {
        // TraceProviderFuchsia has a private constructor unvisible to
        // std::make_unique. So here we use new operator instead to create the
        // singleton.
        s_traceProviderFuchsia =
            std::unique_ptr<TraceProviderFuchsia>(new TraceProviderFuchsia);
    }

    // TraceProviderFuchsia may fail to initialize (for example, if there is no
    // trace provider Registry service available); in that case we return a
    // nullptr indicating there is no tracing provider available.
    if (!s_traceProviderFuchsia->traceProvider) {
        return nullptr;
    }
    return s_traceProviderFuchsia.get();
}

TraceProviderFuchsia::~TraceProviderFuchsia() {
    if (traceProvider) {
        async::PostTask(loop.dispatcher(), [this]() {
            // trace_provider_.reset() needs to run on loop_'s dispatcher or
            // else its teardown can be racy and crash.
            traceProvider.reset();
            // Run Quit() in the loop to ensure this task executes before
            // JoinThreads() returns and the destructor finishes.
            loop.Quit();
        });
    } else {
        loop.Quit();
    }
    loop.JoinThreads();
}

TraceProviderFuchsia::TraceProviderFuchsia()
    : loop(&kAsyncLoopConfigNeverAttachToThread) {
    // Connect to fuchsia.tracing.provider.Registry service.
    zx::channel client_channel, server_channel;
    zx_status_t status =
        zx::channel::create(0, &client_channel, &server_channel);
    if (status != ZX_OK) {
        ALOGE("Could not allocate channel: %d", status);
        return;
    }

    status = fdio_service_connect("/svc/fuchsia.tracing.provider.Registry",
                                  server_channel.release());
    if (status != ZX_OK) {
        ALOGE("Could not connect to tracing provider register: %d", status);
        return;
    }

    status = loop.StartThread();
    if (status != ZX_OK) {
        ALOGE("Failed to start async loop: %d", status);
        return;
    }

    traceProvider = std::make_unique<trace::TraceProvider>(
        std::move(client_channel), loop.dispatcher());
}
