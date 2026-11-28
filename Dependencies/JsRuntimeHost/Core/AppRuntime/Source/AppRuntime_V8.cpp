#include "AppRuntime.h"
#include "V8Platform.h"
#include <napi/env.h>

#ifdef JSRH_V8_LIBNODE
#include "V8NodePlatform.h"
#else
#include <libplatform/libplatform.h>
#endif

#ifdef ENABLE_V8_INSPECTOR
#include <V8InspectorAgent.h>
#endif

#include <cstdlib>
#include <memory>
#include <optional>
#include <stdexcept>

namespace Babylon
{
    namespace
    {
        class Module final
        {
        public:
            Module(const char* executablePath)
            {
                v8::V8::InitializeICUDefaultLocation(executablePath);
                v8::V8::InitializeExternalStartupData(executablePath);
#ifdef JSRH_V8_LIBNODE
                m_platform = std::make_unique<Internal::V8Platform>(Internal::CreateNodeV8Platform(m_tracing));
#else
                m_platform = std::make_unique<Internal::V8Platform>(v8::platform::NewDefaultPlatform());
#endif
                // Extra engine flags for measurements, for example "--no-sparkplug" or "--jitless".
                if (const auto* flags = std::getenv("JSRH_V8_FLAGS"); flags && *flags)
                {
                    v8::V8::SetFlagsFromString(flags);
                }
                v8::V8::InitializePlatform(m_platform.get());
                v8::V8::Initialize();
            }

            ~Module()
            {
                v8::V8::Dispose();
                v8::V8::DisposePlatform();
            }

            static void Initialize(const char* executablePath)
            {
                if (s_module == nullptr)
                {
                    s_module = std::make_unique<Module>(executablePath);
                }
            }

            static Module& Instance()
            {
                if (!s_module)
                {
                    throw std::runtime_error{"Module not available"};
                }

                return *s_module;
            }

            Internal::V8Platform& Platform()
            {
                return *m_platform;
            }

        private:
#ifdef JSRH_V8_LIBNODE
            v8::TracingController m_tracing;
#endif
            std::unique_ptr<Internal::V8Platform> m_platform;

            static std::unique_ptr<Module> s_module;
        };

        std::unique_ptr<Module> Module::s_module;
    }

    void AppRuntime::RunEnvironmentTier(const char* executablePath)
    {
        Module::Initialize(executablePath);
        auto& platform = Module::Instance().Platform();

        v8::Isolate::CreateParams create_params;
        create_params.array_buffer_allocator = v8::ArrayBuffer::Allocator::NewDefaultAllocator();
        v8::Isolate* isolate = v8::Isolate::Allocate();
        // Initialization can post foreground work, so register before it starts.
        platform.RegisterHost(isolate, *this, GetDelayedTaskScheduler());
        v8::Isolate::Initialize(isolate, create_params);

        {
            v8::Isolate::Scope isolate_scope{isolate};
            v8::HandleScope isolate_handle_scope{isolate};
            v8::Local<v8::Context> context = v8::Context::New(isolate);
            v8::Context::Scope context_scope{context};

            Napi::Env env = Napi::Attach(context);

#ifdef ENABLE_V8_INSPECTOR
            std::optional<V8InspectorAgent> agent;
            if (m_options.EnableDebugger)
            {
                agent.emplace(platform, isolate, context, "JsRuntimeHost");
                agent->Start(5643, "JsRuntimeHost");

                if (m_options.WaitForDebugger)
                {
                    agent->WaitForDebugger();
                }
            }
#endif

            Run(env);

#ifdef ENABLE_V8_INSPECTOR
            if (agent.has_value())
            {
                agent->Stop();
            }
#endif

            Napi::Detach(env);
        }

        // todo : GetArrayBufferAllocator not available?
        // delete isolate->GetArrayBufferAllocator();
        isolate->Dispose();
    }

    void AppRuntime::ShutdownEnvironment(Napi::Env)
    {
        Module::Instance().Platform().UnregisterHost(v8::Isolate::GetCurrent());
    }

    void AppRuntime::DrainMicrotasks(Napi::Env)
    {
        // V8 auto-drains microtasks. Foreground tasks run on AppRuntime's dispatcher.
    }
}
