    void flush();
    void lock();
    void unlock();
    void incRef();
    bool decRef();
    uint32_t refCount = 1;
