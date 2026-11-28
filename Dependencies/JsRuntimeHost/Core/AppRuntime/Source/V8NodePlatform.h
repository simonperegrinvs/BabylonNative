#pragma once

#include <memory>

namespace v8
{
    class Platform;
    class TracingController;
}

namespace Babylon::Internal
{
    std::unique_ptr<v8::Platform> CreateNodeV8Platform(v8::TracingController& tracing);
}
