#include "V8NodePlatform.h"

// Keep Node's Node-API declarations separate from JsRuntimeHost's Node-API.
#include <node.h>

namespace Babylon::Internal
{
    std::unique_ptr<v8::Platform> CreateNodeV8Platform(v8::TracingController& tracing)
    {
        return node::MultiIsolatePlatform::Create(4, &tracing);
    }
}
