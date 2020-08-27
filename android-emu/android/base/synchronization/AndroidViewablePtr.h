// Copyright (C) 2014 The Android Open Source Project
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

#include <assert.h>
#include <atomic>
#include <memory>

#define AEMU_DEBUG 0

#if AEMU_DEBUG
#define AEMU_IF_DEBUG(x) x
#else
#define AEMU_IF_DEBUG(x)
#endif

namespace android {
namespace base {
namespace guest {

template <typename T>
class PtrView;

template <typename T>
class ViewablePtr {
public:
    explicit ViewablePtr(T* ptr = nullptr)
        : mNumViews(new std::atomic<size_t>(1u)),
          mPtr(new std::atomic<T*>(ptr)) {}

    ~ViewablePtr() {
        if (mNumViews->fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
            delete mNumViews;
            delete mPtr;
        }
        auto oldPtr = mPtr->exchange(nullptr, std::memory_order_release);
        delete oldPtr;
    }

    T* get() const { return mPtr->load(std::memory_order_acquire); }

    T* set(T* ptr) const {
        return mPtr->exchange(ptr, std::memory_order_acq_rel);
    }

    PtrView<T> newView() const { return PtrView<T>(mNumViews, mPtr); }

private:
    ViewablePtr(const ViewablePtr& other) = delete;
    ViewablePtr& operator=(const ViewablePtr& other) = delete;

    std::atomic<size_t>* mNumViews;
    std::atomic<T*>* mPtr;
};

template <typename T>
class PtrView {
public:
    PtrView() = default;

    PtrView(std::atomic<size_t>* numViews, std::atomic<T*>* ptr)
        : mNumViews(numViews), mPtr(ptr) {
        mNumViews->fetch_add(1u, std::memory_order_acq_rel);
    }

    PtrView(PtrView&& other) noexcept {
        cleanUp();
        mNumViews = other.mNumViews;
        mPtr = other.mPtr;
    }

    PtrView& operator=(PtrView&& other) noexcept {
        cleanUp();
        mNumViews = other.mNumViews;
        mPtr = other.mPtr;
        return *this;
    }

    ~PtrView() { cleanUp(); }

    T* get() const {
        if (!mPtr) {
            return nullptr;
        }
        return mPtr->load(std::memory_order_acquire);
    }

    PtrView<T> newView() const { return PtrView<T>(mNumViews, mPtr); }

private:
    void cleanUp() {
        if (mNumViews && mPtr) {
            if (mNumViews->fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
                delete mNumViews;
                delete mPtr;
            }
        }
    }

    PtrView(const PtrView& other) = delete;
    PtrView& operator=(const PtrView& other) = delete;

    std::atomic<size_t>* mNumViews = nullptr;
    std::atomic<T*>* mPtr = nullptr;
};

}  // namespace guest
}  // namespace base
}  // namespace android
