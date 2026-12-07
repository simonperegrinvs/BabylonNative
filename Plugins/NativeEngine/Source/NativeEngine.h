#pragma once

#include "NativeDataStream.h"
#include "PerFrameValue.h"
#include "Program.h"
#include "ShaderProvider.h"
#include "StaticWorld.h"
#include "VertexArray.h"

#include <sf2_replay.h>
#include <sf2_shaders.h>

#include <Babylon/JsRuntime.h>
#include <Babylon/JsRuntimeScheduler.h>

#include <Babylon/Graphics/DeviceContext.h>
#include <Babylon/Graphics/BgfxCallback.h>
#include <Babylon/Graphics/FrameBuffer.h>

#include <napi/napi.h>

#include <bgfx/bgfx.h>
#ifdef BABYLON_NATIVE_PLUGIN_NATIVEENGINE_LOAD_IMAGES
#include <bimg/bimg.h>
#include <bx/allocator.h>
#endif

#include <gsl/gsl>

#include <arcana/threading/cancellation.h>
#include <condition_variable>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <optional>

namespace Babylon
{
    namespace Graphics
    {
        class Texture;
    }

    class InstanceRepacker;
    class StorageBufferCopier;

    class NativeEngine final : public Napi::ObjectWrap<NativeEngine>
    {
        static constexpr auto JS_CLASS_NAME = "_NativeEngine";
        static constexpr auto JS_CONSTRUCTOR_NAME = "Engine";

    public:
        NativeEngine(const Napi::CallbackInfo& info);
        NativeEngine(const Napi::CallbackInfo& info, JsRuntime& runtime);
        ~NativeEngine();

        static void Initialize(Napi::Env env);

    private:
        void Dispose();

        void Dispose(const Napi::CallbackInfo& info);
#ifdef BABYLON_NATIVE_NATIVEENGINE_TEST_HOOKS
        void DisposeDrainTestSchedule(const Napi::CallbackInfo& info);
#endif
        void RequestAnimationFrame(const Napi::CallbackInfo& info);
        Napi::Value CreateVertexArray(const Napi::CallbackInfo& info);
        void DeleteVertexArray(NativeDataStream::Reader& data);
        void BindVertexArray(NativeDataStream::Reader& data);
        Napi::Value CreateIndexBuffer(const Napi::CallbackInfo& info);
        void DeleteIndexBuffer(NativeDataStream::Reader& data);
        void RecordIndexBuffer(const Napi::CallbackInfo& info);
        void UpdateDynamicIndexBuffer(const Napi::CallbackInfo& info);
        Napi::Value CreateVertexBuffer(const Napi::CallbackInfo& info);
        void DeleteVertexBuffer(NativeDataStream::Reader& data);
        void RecordVertexBuffer(const Napi::CallbackInfo& info);
        void UpdateDynamicVertexBuffer(const Napi::CallbackInfo& info);
        void ReadTransformFeedbackBuffer(const Napi::CallbackInfo& info);
        Napi::Value CreateProgram(const Napi::CallbackInfo& info);
        Napi::Value CreateProgramAsync(const Napi::CallbackInfo& info);
        // Shaders made at stage time (sf2_shaders.h, the host's sf2-native crate): loadStagedShaders opens a text pack
        // and loads its compiled programs into the ShaderCache plugin; createProgramStaged and createProgramStagedAsync
        // make an effect's program from the pack's texts found by its key, as createProgram and createProgramAsync make
        // one from texts the script sends, so the cache finds it and nothing compiles; hasStagedShader and
        // stagedShaderTexts answer the script's lookups and its verify; getShaderCompiles counts the programs this
        // engine compiled.
        Napi::Value LoadStagedShaders(const Napi::CallbackInfo& info);
        Napi::Value HasStagedShader(const Napi::CallbackInfo& info);
        Napi::Value StagedShaderTexts(const Napi::CallbackInfo& info);
        Napi::Value CreateProgramStaged(const Napi::CallbackInfo& info);
        Napi::Value CreateProgramStagedAsync(const Napi::CallbackInfo& info);
        Napi::Value GetShaderCompiles(const Napi::CallbackInfo& info);
        Napi::Value MakeProgram(Napi::Env env, const std::string& vertexSource, const std::string& fragmentSource, const std::vector<std::string>& varyings);
        Napi::Value MakeProgramAsync(Napi::Env env, std::string vertexSource, std::string fragmentSource, std::vector<std::string> varyings,
            const Napi::Function& onSuccess, const Napi::Function& onError);
        bool FindStagedShader(const Napi::Value& key, Sf2ShaderTexts& texts) const;
        Napi::Value GetUniforms(const Napi::CallbackInfo& info);
        Napi::Value GetAttributes(const Napi::CallbackInfo& info);
        void SetProgram(NativeDataStream::Reader& data);
        void DeleteProgram(NativeDataStream::Reader& data);
        void SetState(NativeDataStream::Reader& data);
        void SetZOffset(NativeDataStream::Reader& data);
        void SetZOffsetUnits(NativeDataStream::Reader& data);
        void SetDepthTest(NativeDataStream::Reader& data);
        void SetDepthWrite(NativeDataStream::Reader& data);
        void SetColorWrite(NativeDataStream::Reader& data);
        void SetBlendMode(NativeDataStream::Reader& data);
        void SetBlendEquation(NativeDataStream::Reader& data);
        void SetMatrix(NativeDataStream::Reader& data);
        void SetInt(NativeDataStream::Reader& data);
        void SetIntArray(NativeDataStream::Reader& data);
        void SetIntArray2(NativeDataStream::Reader& data);
        void SetIntArray3(NativeDataStream::Reader& data);
        void SetIntArray4(NativeDataStream::Reader& data);
        void SetFloatArray(NativeDataStream::Reader& data);
        void SetFloatArray2(NativeDataStream::Reader& data);
        void SetFloatArray3(NativeDataStream::Reader& data);
        void SetFloatArray4(NativeDataStream::Reader& data);
        void SetMatrices(NativeDataStream::Reader& data);
        void SetMatrix3x3(NativeDataStream::Reader& data);
        void SetMatrix2x2(NativeDataStream::Reader& data);
        void SetFloat(NativeDataStream::Reader& data);
        void SetFloat2(NativeDataStream::Reader& data);
        void SetFloat3(NativeDataStream::Reader& data);
        void SetFloat4(NativeDataStream::Reader& data);
        Napi::Value CreateTexture(const Napi::CallbackInfo& info);
        void InitializeTexture(const Napi::CallbackInfo& info);
        void LoadTexture(const Napi::CallbackInfo& info);
        void CopyTexture(NativeDataStream::Reader& data);
        void CopyTextureRegion(NativeDataStream::Reader& data);
        // COMMAND_UPDATEFLOATTEXTURES: whole float textures written in one command (a frame's bone textures), where
        // loadRawTexture would take one call, a staging texture and a view each.
        void UpdateFloatTextures(NativeDataStream::Reader& data);
        void InvalidateFrameBuffer(NativeDataStream::Reader& data);
        void LoadRawTexture(const Napi::CallbackInfo& info);
        void UpdateTextureData(const Napi::CallbackInfo& info);
        void LoadRawTexture2DArray(const Napi::CallbackInfo& info);
        void LoadRawTexture3D(const Napi::CallbackInfo& info);
        void LoadCubeTexture(const Napi::CallbackInfo& info);
        void LoadCubeTextureWithMips(const Napi::CallbackInfo& info);
        Napi::Value GetTextureWidth(const Napi::CallbackInfo& info);
        Napi::Value GetTextureHeight(const Napi::CallbackInfo& info);
        Napi::Value GetTextureLayerCount(const Napi::CallbackInfo& info);
        void SetTextureSampling(NativeDataStream::Reader& data);
        void SetTextureWrapMode(NativeDataStream::Reader& data);
        void SetTextureAnisotropicLevel(NativeDataStream::Reader& data);
        void SetTextureComparisonFunction(const Napi::CallbackInfo& info);
        void SetTexture(NativeDataStream::Reader& data);
        void UnsetTexture(NativeDataStream::Reader& data);
        void DiscardAllTextures(NativeDataStream::Reader& data);
        void DeleteTexture(const Napi::CallbackInfo& info);
        Napi::Value ReadTexture(const Napi::CallbackInfo& info);
        Napi::Value ReadTexture2(const Napi::CallbackInfo& info);
        Napi::Value ReadTextureImpl(const Napi::CallbackInfo& info, bool preserveFloat);
        Napi::Value CreateFrameBuffer(const Napi::CallbackInfo& info);
        Napi::Value CreateMultiFrameBuffer(const Napi::CallbackInfo& info);
        Napi::Value CreateFrameBufferImpl(Napi::Env env, gsl::span<Graphics::Texture* const> colorTextures, uint16_t width, uint16_t height, bool generateStencilBuffer, bool generateDepth, uint32_t samples, uint16_t layer = 0, uint16_t mip = 0, gsl::span<const uint16_t> perAttachmentLayers = {}, Graphics::Texture* explicitDepthTexture = nullptr, uint8_t autoGenerateMipMask = UINT8_MAX, Graphics::Texture* depthStencilTexture = nullptr);
        void DeleteFrameBuffer(NativeDataStream::Reader& data);
        void BindFrameBuffer(NativeDataStream::Reader& data);
        void UnbindFrameBuffer(NativeDataStream::Reader& data);
        void GenerateMipMaps(NativeDataStream::Reader& data);
        VertexBuffer::InstanceDataLayout GetInstanceDataLayout() const;
        void DrawIndexed(NativeDataStream::Reader& data);
        void DrawIndexedInstanced(NativeDataStream::Reader& data);
        void DrawIndexedImpl(NativeDataStream::Reader& data, bool instanced);
        void Draw(NativeDataStream::Reader& data);
        void DrawInstanced(NativeDataStream::Reader& data);
        void DrawImpl(NativeDataStream::Reader& data, bool instanced);
        void DrawTransformFeedback(NativeDataStream::Reader& data);
        void Clear(NativeDataStream::Reader& data);
        void Clear2(NativeDataStream::Reader& data);
        void ClearImpl(NativeDataStream::Reader& data, bool hasAttachmentMask);
        Napi::Value GetRenderWidth(const Napi::CallbackInfo& info);
        Napi::Value GetRenderHeight(const Napi::CallbackInfo& info);
        Napi::Value GetHardwareScalingLevel(const Napi::CallbackInfo& info);
        void SetHardwareScalingLevel(const Napi::CallbackInfo& info);
        Napi::Value CreateImageBitmap(const Napi::CallbackInfo& info);
        Napi::Value ResizeImageBitmap(const Napi::CallbackInfo& info);
        void GetFrameBufferData(const Napi::CallbackInfo& info);
        void SetRenderResetCallback(const Napi::CallbackInfo& info);
        void SetStencil(NativeDataStream::Reader& data);
        void SetStencil2(NativeDataStream::Reader& data);
        void SetStencilImpl(NativeDataStream::Reader& data, bool hasComparisonMask);
        void SetViewPort(NativeDataStream::Reader& data);
        void SetScissor(NativeDataStream::Reader& data);
        void SetCommandDataStream(const Napi::CallbackInfo& info);
        void SubmitCommands(const Napi::CallbackInfo& info);
        void SetDrawStateTracking(const Napi::CallbackInfo& info);
        void SetImagePreparation(const Napi::CallbackInfo& info);
        Napi::Value GetImagePreparationCounts(const Napi::CallbackInfo& info);
        void SetFrameBufferName(const Napi::CallbackInfo& info);
        // A static world (StaticWorld.h): createStaticWorld makes one from a pack; COMMAND_SETSTATICKEYS,
        // COMMAND_SETSTATICSELECTION and COMMAND_SETSTATICAREAS choose what its draws submit;
        // COMMAND_DRAWSTATIC draws a key's entries in place of the stand-in draw that bound the program;
        // COMMAND_DELETESTATICWORLD frees its buffers.
        Napi::Value CreateStaticWorld(const Napi::CallbackInfo& info);
        // Recorded draws the engine keeps (sf2_replay.h, the host's sf2-native crate): createReplayList makes a
        // list; COMMAND_SETREPLAYENTRY and COMMAND_DELETEREPLAYENTRY change an entry in stream order, so a draw
        // already in the stream runs the entry it was written against; COMMAND_SHAREREPLAYVALUES writes the list's
        // shared words (values many entries read: the frame's view and lights), in stream order too;
        // COMMAND_DRAWREPLAY writes a draw's own values and the shared ones into its entry and runs the words in its
        // place, through the stream's own code; COMMAND_DRAWREPLAYS does so for a batch of draws, one after another, in
        // one command (a frame's main pass); readReplayEntry writes values into an entry at once and answers its
        // words (the script's verify, after it sends the stream). createReplayBlock makes a block, words several lists
        // read (the cast meshes' worlds); COMMAND_SHAREREPLAYBLOCK writes into it and COMMAND_ATTACHREPLAYBLOCK gives
        // it to a list, whose draws then read it, both in stream order.
        Napi::Value CreateReplayList(const Napi::CallbackInfo& info);
        Napi::Value CreateReplayBlock(const Napi::CallbackInfo& info);
        Napi::Value ReadReplayEntry(const Napi::CallbackInfo& info);
        void SetReplayEntry(NativeDataStream::Reader& data);
        void DeleteReplayEntry(NativeDataStream::Reader& data);
        void ShareReplayValues(NativeDataStream::Reader& data);
        void ShareReplayBlock(NativeDataStream::Reader& data);
        void AttachReplayBlock(NativeDataStream::Reader& data);
        void DrawReplay(NativeDataStream::Reader& data);
        void DrawReplays(NativeDataStream::Reader& data);
        void RunReplayWords(const uint32_t* words, size_t count);
        void SetStaticKeys(NativeDataStream::Reader& data);
        void SetStaticSelection(NativeDataStream::Reader& data);
        void SetStaticAreas(NativeDataStream::Reader& data);
        void DrawStatic(NativeDataStream::Reader& data);
        void DrawStaticInstances(NativeDataStream::Reader& data);
        void DrawStaticEntries(NativeDataStream::Reader& data, bool cullInstances);
        void DeleteStaticWorld(NativeDataStream::Reader& data);
        // Why a static draw cannot be made with what is bound (StaticRefusal), with the program's binding
        // when it can.
        uint32_t BindStatic(const StaticWorld& world, uint32_t fillMode, Sf2StaticBinding& binding);
        // Decodes and executes commands until the reader has no more.
        void RunCommands(NativeDataStream::Reader& reader);
        void PopulateFrameStats(const Napi::CallbackInfo& info);
        void BeginFrame(const Napi::CallbackInfo&);
        void EndFrame(const Napi::CallbackInfo&);
        void DrawInternal(bgfx::Encoder* encoder, uint32_t fillMode, const VertexBuffer::InstanceDataLayout& instanceDataLayout);

        // Repack before setting draw bindings because the compute dispatch resets pending state.
        bgfx::DynamicVertexBufferHandle RepackStorageInstances(VertexArray* vertexArray,
            const VertexBuffer::InstanceDataLayout& instanceDataLayout, uint32_t instanceCount);

        // Copies GPU storage whose element stride differs from the stride the vertex array draws
        // the buffer with into storage with the draw stride. Same call-order rule as above.
        void MatchStorageVertexStrides(bgfx::Encoder* encoder, VertexArray& vertexArray);

        // The encoder for anything but a draw. It ends the run of draws (see DrawRun), because what
        // takes the encoder may leave its own bindings and uniforms in it.
        bgfx::Encoder* GetEncoder();
        // The encoder for a draw, which may go on with the run.
        bgfx::Encoder* GetDrawEncoder();
        Graphics::FrameBuffer& GetBoundFrameBuffer();
        void BindWithScissor(Graphics::FrameBuffer& frameBuffer);
        void ResetDefaultFrameBuffer();

        std::shared_ptr<arcana::cancellation_source> m_cancellationSource{};

        // Tracks in-flight threadpool work that touches graphics resources (bgfx handles,
        // textures, the shader provider). Cancellation only short-circuits scheduling, so a
        // task already running on a threadpool thread keeps going; Dispose() drains these
        // before teardown frees the resources they reference.
        struct AsyncTaskTracker
        {
            // RAII token: increments the in-flight count on construction and decrements it
            // (notifying any waiter) on destruction. Counting is tied to the token's lifetime
            // so the Enter/Leave pair can never be split by an exception.
            struct Scope
            {
                explicit Scope(std::shared_ptr<AsyncTaskTracker> tracker);
                ~Scope();
                Scope(const Scope&) = delete;
                Scope& operator=(const Scope&) = delete;

            private:
                std::shared_ptr<AsyncTaskTracker> m_tracker;
            };

            // Blocks until the in-flight count reaches zero.
            void Wait();

        private:
            std::mutex m_mutex{};
            std::condition_variable m_condition{};
            uint32_t m_count{};
        };

        std::shared_ptr<AsyncTaskTracker> m_asyncTaskTracker{std::make_shared<AsyncTaskTracker>()};

        // Returns an RAII token whose destruction marks the tracked task complete. Call on the
        // JS thread and capture the token into the graphics-touching lambda; it decrements when
        // the lambda runs or is discarded on cancellation.
        std::shared_ptr<void> TrackAsyncTask();

        ShaderProvider m_shaderProvider{};
        std::unique_ptr<Sf2ShaderPack, decltype(&sf2_shaders_free)> m_stagedShaders{nullptr, &sf2_shaders_free};

        Program* m_currentProgram{nullptr};

        JsRuntime& m_runtime;
        Graphics::DeviceContext& m_deviceContext;

        JsRuntimeScheduler m_runtimeScheduler;

        void ScheduleRequestAnimationFrameCallbacks();
        bool m_requestAnimationFrameCallbacksScheduled{};

        uint64_t m_engineState{BGFX_STATE_DEFAULT};
        uint32_t m_stencilState{BGFX_STENCIL_TEST_ALWAYS | BGFX_STENCIL_FUNC_REF(0) | BGFX_STENCIL_FUNC_RMASK(UINT8_MAX) | BGFX_STENCIL_OP_FAIL_S_KEEP | BGFX_STENCIL_OP_FAIL_Z_KEEP | BGFX_STENCIL_OP_PASS_Z_REPLACE};

        template<int size, typename arrayType>
        void SetTypeArrayN(const UniformInfo& uniformInfo, const uint32_t elementLength, const arrayType& array);

        template<int size>
        void SetIntArrayN(NativeDataStream::Reader& data);

        template<int size>
        void SetFloatArrayN(NativeDataStream::Reader& data);

        template<int size>
        void SetFloatN(NativeDataStream::Reader& data);

        template<int size>
        void SetMatrixN(NativeDataStream::Reader& data);

        // Scratch storage preserves alignment when reading matrix data.
        std::vector<float> m_scratch{};

        std::vector<Napi::FunctionReference> m_requestAnimationFrameCallbacks{};

        VertexArray* m_boundVertexArray{};
        std::unique_ptr<InstanceRepacker> m_instanceRepacker{};
        // Copies a storage buffer into an R32F image for readTransformFeedbackBuffer; created on first use.
        std::shared_ptr<Program> m_bufferReadbackProgram{};
        std::unique_ptr<StorageBufferCopier> m_storageBufferCopier{};
        Graphics::FrameBuffer m_defaultFrameBuffer;
        Graphics::FrameBuffer* m_boundFrameBuffer{};
        // Last scissor set by JS, in WebGL's bottom-left origin. All zero means disabled, matching COMMAND_SETSCISSOR.
        struct ScissorRect
        {
            float X{};
            float Y{};
            float Width{};
            float Height{};
        };
        ScissorRect m_scissor{};
        PerFrameValue<bool> m_boundFrameBufferNeedsRebinding;

        // WebGL resets the drawing buffer's depth and stencil at the start of every frame.
        PerFrameValue<bool> m_defaultFrameBufferNeedsReset;

        // Cache texture changes until submission so each sampler uniform is written only once per draw.
        struct BoundTexture
        {
            bgfx::TextureHandle Texture{bgfx::kInvalidHandle};
            uint32_t Flags{};
            uint16_t FirstLayer{};
            uint16_t NumLayers{};
            uint8_t MaxLod{UINT8_MAX};
            float PointSampleHeight{};
        };
        std::map<uint8_t, BoundTexture> m_boundTextures{};
        // Counts the changes of m_boundTextures, so a draw can tell that the bindings it left in the
        // encoder still stand.
        uint64_t m_boundTexturesVersion{};
        void ApplyBoundTextures(bgfx::Encoder* encoder);

        // Draw state tracking (setDrawStateTracking, off by default). A run is a sequence of draws of
        // one program into one frame buffer, recorded through one encoder in one submitCommands call
        // with nothing between them but state, uniform, texture and vertex array commands. bgfx keeps
        // the value of a uniform until another draw writes it, and a view draws in recording order, so
        // a draw that goes on with a run sends only the uniforms that changed since the draw before
        // it, and leaves the texture bindings in the encoder while the bound textures are the same.
        struct DrawRun
        {
            const Program* Drawn{};
            const Graphics::FrameBuffer* Target{};
            bgfx::Encoder* Encoder{};
            uint32_t ViewIdGeneration{};
            uint64_t TexturesVersion{};
            // The encoder holds the texture bindings of the run's last draw.
            bool HoldsBindings{};
        };
        DrawRun m_drawRun{};
        bool m_drawStateTracking{};
        bool DrawRunContinues(const bgfx::Encoder* encoder, const Graphics::FrameBuffer& frameBuffer) const;
        // Ends the run and takes its texture bindings out of the encoder. Called before anything that
        // is not a draw of the run uses the encoder, and when submitCommands returns.
        void EndDrawRun();

        // True while a recorded draw's words run (COMMAND_DRAWREPLAY, COMMAND_DRAWREPLAYS): they run through the stream's
        // own code, with the program, state and textures bound when they run, and form a run like any draws (see
        // DrawRun). Nothing may change a replay list then, and a recorded draw cannot hold another.
        bool m_runningRecordedDraw{};

        // Words several replay lists read (sf2_replay.h), freed when neither the script's object that names it nor a
        // list it was given to holds it.
        struct ReplayBlock
        {
            ReplayBlock()
                : Block{sf2_replay_block_create()}
            {
            }
            ~ReplayBlock()
            {
                sf2_replay_block_free(Block);
            }
            ReplayBlock(const ReplayBlock&) = delete;
            ReplayBlock& operator=(const ReplayBlock&) = delete;

            Sf2ReplayBlock* Block;
        };

        // What the script's object of a block holds.
        struct ReplayBlockHandle
        {
            std::shared_ptr<ReplayBlock> Block{std::make_shared<ReplayBlock>()};
        };

        // A list of recorded draws (sf2_replay.h), freed with the script's object that names it, and the block its draws
        // read, if it was given one.
        struct ReplayList
        {
            ReplayList()
                : List{sf2_replay_create()}
            {
            }
            ~ReplayList()
            {
                sf2_replay_free(List);
            }
            ReplayList(const ReplayList&) = delete;
            ReplayList& operator=(const ReplayList&) = delete;

            // The block the draws read, or null.
            const Sf2ReplayBlock* ReadBlock() const
            {
                return Block ? Block->Block : nullptr;
            }

            Sf2ReplayList* List;
            std::shared_ptr<ReplayBlock> Block;
        };

        // Why a static draw was refused whole: the world is disposed or its device lost, the fill mode is
        // not triangles, no program is bound, the bound vertex array has an instance attribute that is not
        // built in, or the program reads what the pack lacks (Binding plus SF2_STATIC_BINDING_*).
        enum class StaticRefusal : uint32_t
        {
            None = 0,
            World = 1,
            FillMode = 2,
            Program = 3,
            InstanceAttribute = 4,
            Binding = 10,
        };
        // Kept between static draws, so a draw allocates nothing once they have grown.
        std::vector<uint32_t> m_staticDrawn{};
        std::vector<uint32_t> m_staticKept{};
        std::vector<Sf2StaticAttribute> m_staticAttributes{};
        std::vector<Sf2StaticBuiltIn> m_staticBuiltIns{};

        // What the engine has done since it was created; populateFrameStats reports the sums, and a
        // caller takes the difference of two readings.
        struct Statistics
        {
            // Draws submitted, and those of them that went on with a run (see DrawRun).
            uint64_t Draws{};
            uint64_t RunDraws{};
            // Uniforms sent with draws, and draws that set their texture bindings.
            uint64_t UniformWrites{};
            uint64_t TextureBinds{};
            // Recorded draws run (COMMAND_DRAWREPLAY).
            uint64_t ReplayDraws{};
            // Textures written by COMMAND_UPDATEFLOATTEXTURES.
            uint64_t FloatTextureUpdates{};
            // Static draw commands and those refused whole, with the last refusal (StaticRefusal); the
            // entries they drew, left in hidden areas, left outside their planes, and refused for a stream
            // their geometry lacks; and the instances drawn. With COMMAND_DRAWSTATICINSTANCES besides: the
            // instances left outside the planes inside the entries drawn, the entries drawn from a gathered
            // buffer, and those drawn whole because the frame's transient buffer was short.
            uint64_t StaticDraws{};
            uint64_t StaticRefused{};
            uint32_t LastStaticRefusal{};
            uint64_t StaticEntries{};
            uint64_t StaticEntriesHidden{};
            uint64_t StaticEntriesOutside{};
            uint64_t StaticEntriesRefused{};
            uint64_t StaticInstances{};
            uint64_t StaticInstancesCulled{};
            uint64_t StaticInstanceGathers{};
            uint64_t StaticInstanceFallbacks{};
            // Time spent decoding and executing command streams in submitCommands.
            std::chrono::steady_clock::duration CommandDecode{};
        };
        Statistics m_statistics{};

        // TODO: This should be changed to a non-owning ref once multi-update is available.
        NativeDataStream* m_commandStream{};

        // JavaScript feature information used for backwards compatibility.
        struct
        {
            bool NonFloatVertexBuffers{};
        } m_jsInfo;
    };
}
