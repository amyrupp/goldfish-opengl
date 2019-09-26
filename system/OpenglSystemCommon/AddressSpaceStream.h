/*
* Copyright (C) 2011 The Android Open Source Project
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
#ifndef __ADDRESS_SPACE_STREAM_H
#define __ADDRESS_SPACE_STREAM_H

#include "IOStream.h"

#include "goldfish_address_space.h"

class DriverThread;

class AddressSpaceStream : public IOStream {
public:
    explicit AddressSpaceStream(GoldfishAddressSpaceGraphics*);
    ~AddressSpaceStream();

    virtual size_t idealAllocSize(size_t len);
    virtual void *allocBuffer(size_t minSize);
    virtual int commitBuffer(size_t size);
    virtual const unsigned char *readFully( void *buf, size_t len);
    virtual const unsigned char *commitBufferAndReadFully(size_t size, void *buf, size_t len);
    virtual const unsigned char *read( void *buf, size_t *inout_len);

    bool valid() { return m_as_graphics != 0; }

    virtual int writeFully(const void *buf, size_t len);

private:
    void switchBuffer();
    void switchWritePos();
    const unsigned char *commitBufferAndReadFully_prev(size_t size, void *buf, size_t len);
    const unsigned char *commitBufferAndReadFully_ptrsSizes(size_t size, void *buf, size_t len);
    GoldfishAddressSpaceGraphics* m_as_graphics;

    DriverThread* m_driverThread;

    size_t m_bufsize;
    bool m_usingBufferB;
    unsigned char *m_buf;
    unsigned char *m_bufA;
    unsigned char *m_bufB;
    unsigned char *m_readBuf;
    size_t m_read;
    size_t m_readLeft;

    size_t m_writePos;

    unsigned char *m_tmpBuf;
    size_t m_tmpBufSize;
    size_t m_tmpBufXferSize;
    bool m_usingTmpBuf;
};

#endif
