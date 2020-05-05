
#pragma once
#include <EmulatorFeatureInfo.h>
#include <renderControl_enc.h>

// Abstraction for process pipe helper
class ProcessPipe {
public:
    virtual ~ProcessPipe() {}
    virtual bool processPipeInit(HostConnectionType connType,
                                 renderControl_encoder_context_t *rcEnc) = 0;
};
