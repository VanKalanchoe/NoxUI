#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#ifdef __APPLE__
#include <SDL3/SDL_metal.h>
#endif

#ifdef NOXUI_HAS_STB
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <NRIHPP/NRI.hpp>
#include <NRIHPP/NRIExtensions.hpp>
#include <NRIRenderGraph/RenderGraph.h>

#include <NoxUI/NoxUI.h>
#include <NoxUI/Backends/noxui_impl_noxrhi.h>
#include <NoxUI/Backends/noxui_impl_sdl3.h>
#ifdef NOXUI_HAS_FFMPEG
#include <NoxUI/Backends/noxui_video_ffmpeg.h>
#endif
#include <NoxUIEditor/StudioTheme.h>
#include <NoxUIEditor/UIEditorWorkspace.h>

namespace
{
    constexpr uint32_t kFramesInFlight = 2;
    int g_Errors = 0;

    void NRI_CALL OnNriLog(NriLogLevel level, const char* message, void*)
    {
        const char* tag = level == NRI_LOG_ERROR ? "ERROR" : level == NRI_LOG_WARN ? "WARN" : "INFO";
        std::fprintf(stderr, "[NoxUIEditor][%s] %s\n", tag, message);
        if (level == NRI_LOG_ERROR && (!message || std::strstr(message, "Skipping layer") == nullptr))
            ++g_Errors;
    }

    void OnRgLog(nri::RGLogLevel level, std::string_view message, void*)
    {
        const char* tag = level == nri::RGLogLevel::Error ? "ERROR" : level == nri::RGLogLevel::Warn ? "WARN" : "INFO";
        std::fprintf(stderr, "[NoxUIEditor][RG][%s] %.*s\n", tag, static_cast<int>(message.size()), message.data());
        if (level == nri::RGLogLevel::Error)
            ++g_Errors;
    }

    nri::NativeWindowHandle GetWindowHandle(SDL_Window* window, NriGraphicsAPI api
#ifdef __APPLE__
        , SDL_MetalView* outMetalView
#endif
    )
    {
        nri::NativeWindowHandle handle{};
#ifdef _WIN32
        (void)api;
        handle.type = NRI_WINDOW_SYSTEM_WIN32;
        handle.hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#elif defined(__APPLE__)
        if (api == NRI_GRAPHICS_API_METAL)
        {
            *outMetalView = SDL_Metal_CreateView(window);
            handle.type = NRI_WINDOW_SYSTEM_METAL;
            handle.hwnd = *outMetalView ? SDL_Metal_GetLayer(*outMetalView) : nullptr;
        }
#else
        (void)window;
        (void)api;
#endif
        return handle;
    }

    std::filesystem::path ResolveAsset(const std::filesystem::path& rel)
    {
        std::error_code ec;
        if (std::filesystem::exists(rel, ec))
            return rel;
        if (const char* base = SDL_GetBasePath())
        {
            std::filesystem::path dir(base);
            for (int depth = 0; depth < 5 && !dir.empty(); ++depth)
            {
                auto cand = dir / rel;
                if (std::filesystem::exists(cand, ec))
                    return cand;
                auto parent = dir.parent_path();
                if (parent == dir)
                    break;
                dir = parent;
            }
        }
        return rel;
    }

    struct EditorApp
    {
#ifdef __APPLE__
        NriGraphicsAPI api = NRI_GRAPHICS_API_METAL;
#else
        NriGraphicsAPI api = NRI_GRAPHICS_API_VULKAN;
#endif
        bool vsync = true;
        int maxFrames = -1;
        std::string initialFile;
        std::string screenshotPath;
        bool screenshotTaken = false;
        bool startLight = false;
        bool startCode = false;
        bool startPlay = false;
        bool startFullscreen = false;
        bool osFullscreen = false;
        bool inIterate = false;
        int startTemplate = -1;
        std::string hoverTarget;
        std::string clickTarget;
        bool interactionApplied = false;

        SDL_Window* window = nullptr;
#ifdef __APPLE__
        SDL_MetalView metalView = nullptr;
#endif
        int width = 1472;
        int height = 860;
        int screenshotWidth = 0;
        int screenshotHeight = 0;
        bool needsResize = false;

        nri::Device device;
        nri::Swapchain swapchain;
        nri::DescriptorHeap resourceHeap;
        nri::DescriptorHeap samplerHeap;
        nri::RenderGraph renderGraph;

        NoxUI::UIContext uiContext;
        NoxUI::UIDrawList uiDrawList;
        NoxUI::Ref<NoxUI::Editor::UIEditorWorkspace> workspace;

        struct CachedImageTex
        {
            NoxUI::UITextureID id = NoxUI::kInvalidTextureID;
            uint32_t w = 0;
            uint32_t h = 0;
        };
        std::unordered_map<std::string, CachedImageTex> imageCache;

        uint32_t frameNumber = 0;
        std::chrono::steady_clock::time_point lastTime{};
        std::chrono::steady_clock::time_point lastActivity{};
        std::chrono::steady_clock::time_point lastIdleBlink{};
    };

    void CaptureScreenshot(EditorApp& app, const NoxUI_NoxRHIDrawData& drawData, nri::Extent2D extent)
    {
#ifdef NOXUI_HAS_STB
        if (app.screenshotPath.empty() || app.api == NRI_GRAPHICS_API_NONE)
            return;
        const uint32_t w = extent.width >= 64u ? (extent.width & ~63u) : extent.width;
        const uint32_t h = extent.height;
        if (w == 0 || h == 0)
            return;

        app.device.waitIdle();
        nri::Texture target = app.device.createTexture({
            .width = w, .height = h, .arrayLayers = 1, .mipLevels = 1, .sampleCount = 1,
            .usage = NRI_TEXTURE_USAGE_COLOR_ATTACHMENT, .format = NRI_FORMAT_SURFACE
        });
        const uint64_t bytes = static_cast<uint64_t>(w) * h * 4ull;
        nri::Buffer readback = app.device.createBuffer({ .size = bytes, .usage = NRI_BUFFER_USAGE_READBACK });

        nri::CommandAllocator alloc = app.device.createCommandAllocator(NRI_COMMAND_BUFFER_RESET_WITH_ALLOCATOR, NRI_QUEUE_GRAPHICS);
        nri::CommandBuffer cmd = alloc.allocateCommandBuffer(1);
        cmd.begin(0, true);
        NoxUI_ImplNoxRHI_CopyData(cmd, drawData);
        const nri::TextureBarrierDesc toColor[1] = { {
            .texture = target.handle(),
            .before = { nri::AccessBits::None, nri::StageBits::None },
            .after = { nri::AccessBits::ColorAttachmentWrite, nri::StageBits::ColorAttachmentOutput }
        } };
        cmd.resourceBarriers(toColor, {});
        const nri::RenderAttachDesc att{ .attachment = target.handle(), .loadOp = NRI_LOAD_OP_CLEAR, .storeOp = NRI_STORE_OP_STORE,
                                         .clearColor = { 0.047f, 0.055f, 0.075f, 1.0f } };
        cmd.beginRendering({ .renderArea = { w, h }, .colorAttachments = { att }, .isSwapchainPass = false });
        NoxUI_ImplNoxRHI_RenderDrawData(cmd, drawData);
        cmd.endRendering();
        const nri::TextureBarrierDesc toCopy[1] = { {
            .texture = target.handle(),
            .before = { nri::AccessBits::ColorAttachmentWrite, nri::StageBits::ColorAttachmentOutput },
            .after = { nri::AccessBits::TransferRead, nri::StageBits::Transfer }
        } };
        cmd.resourceBarriers(toCopy, {});
        cmd.executionBarrier();
        target.copyToBuffer(cmd.handle(), readback.handle(), 0, 0, w, h);
        cmd.end(0);
        app.device.submitAndWait(cmd, 0);

        const auto* mapped = static_cast<const uint8_t*>(readback.map(0, bytes));
        std::vector<uint8_t> rgba(static_cast<size_t>(bytes));
        std::memcpy(rgba.data(), mapped, static_cast<size_t>(bytes));
        readback.unmap();

        // Vulkan Windows and Metal swapchain surface formats are BGRA; D3D12 NRI_FORMAT_SURFACE is RGBA.
        if (app.device.isSurfaceFormatBGRA())
        {
            for (size_t i = 0; i < rgba.size(); i += 4)
                std::swap(rgba[i], rgba[i + 2]);
        }

        if (stbi_write_png(app.screenshotPath.c_str(), static_cast<int>(w), static_cast<int>(h), 4, rgba.data(), static_cast<int>(w * 4)))
            std::fprintf(stderr, "[NoxUIEditor] Saved screenshot: %s (%ux%u)\n", app.screenshotPath.c_str(), w, h);
        else
            std::fprintf(stderr, "[NoxUIEditor] Failed to write screenshot: %s\n", app.screenshotPath.c_str());
#else
        (void)app; (void)drawData; (void)extent;
#endif
    }
}

SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv)
{
    auto app = std::make_unique<EditorApp>();
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--vk") == 0 || std::strcmp(argv[i], "--vulkan") == 0)
            app->api = NRI_GRAPHICS_API_VULKAN;
        else if (std::strcmp(argv[i], "--dx12") == 0 || std::strcmp(argv[i], "--d3d12") == 0)
            app->api = NRI_GRAPHICS_API_D3D12;
        else if (std::strcmp(argv[i], "--metal") == 0 || std::strcmp(argv[i], "--mtl") == 0)
            app->api = NRI_GRAPHICS_API_METAL;
        else if (std::strcmp(argv[i], "--none") == 0 || std::strcmp(argv[i], "--headless") == 0)
            app->api = NRI_GRAPHICS_API_NONE;
        else if (std::strcmp(argv[i], "--vsync") == 0)
            app->vsync = true;
        else if (std::strcmp(argv[i], "--no-vsync") == 0)
            app->vsync = false;
        else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
            app->maxFrames = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc)
            app->screenshotPath = argv[++i];
        else if (std::strcmp(argv[i], "--screenshot-size") == 0 && i + 2 < argc)
        {
            app->screenshotWidth = std::atoi(argv[++i]);
            app->screenshotHeight = std::atoi(argv[++i]);
        }
        else if (std::strcmp(argv[i], "--light") == 0)
            app->startLight = true;
        else if (std::strcmp(argv[i], "--code") == 0)
            app->startCode = true;
        else if (std::strcmp(argv[i], "--play") == 0)
            app->startPlay = true;
        else if (std::strcmp(argv[i], "--fullscreen") == 0)
            app->startFullscreen = true;
        else if (std::strcmp(argv[i], "--hover") == 0 && i + 1 < argc)
            app->hoverTarget = argv[++i];
        else if (std::strcmp(argv[i], "--click") == 0 && i + 1 < argc)
            app->clickTarget = argv[++i];
        else if (std::strcmp(argv[i], "--template") == 0 && i + 1 < argc)
            app->startTemplate = std::atoi(argv[++i]);
        else if (argv[i][0] != '-')
            app->initialFile = argv[i];
    }

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        std::fprintf(stderr, "[NoxUIEditor] SDL_Init failed: %s\n", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    SDL_WindowFlags winFlags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#ifdef __APPLE__
    if (app->api == NRI_GRAPHICS_API_METAL)
        winFlags |= SDL_WINDOW_METAL;
#endif
    app->window = SDL_CreateWindow("NoxUI Studio", app->width, app->height, winFlags);
    if (!app->window)
    {
        std::fprintf(stderr, "[NoxUIEditor] SDL_CreateWindow failed: %s\n", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_GetWindowSizeInPixels(app->window, &app->width, &app->height);

    try
    {
#ifndef NDEBUG
        constexpr bool kValidation = true;
#else
        constexpr bool kValidation = false;
#endif
        nri::DeviceDesc devDesc{};
        devDesc.api = app->api;
        devDesc.window = GetWindowHandle(app->window, app->api
#ifdef __APPLE__
            , &app->metalView
#endif
        );
        devDesc.enableValidation = kValidation;
        devDesc.shaderCacheDir = "shader_cache_uieditor";
        devDesc.logCallback = OnNriLog;

        app->device = nri::createDevice(devDesc);
        app->swapchain = nri::createSwapchain(app->device, {
            .width = static_cast<uint32_t>(std::max(1, app->width)),
            .height = static_cast<uint32_t>(std::max(1, app->height)),
            .vsync = app->vsync
        });

        app->resourceHeap = app->device.createDescriptorHeap({
            .type = NRI_DESCRIPTOR_HEAP_RESOURCE,
            .maxBufferDescriptors = 128,
            .maxImageDescriptors = 256
        });

        nri::SamplerDesc samp{};
        samp.magFilter = NRI_FILTER_LINEAR;
        samp.minFilter = NRI_FILTER_LINEAR;
        samp.addressModeU = NRI_SAMPLER_ADDRESS_CLAMP_TO_EDGE;
        samp.addressModeV = NRI_SAMPLER_ADDRESS_CLAMP_TO_EDGE;
        samp.addressModeW = NRI_SAMPLER_ADDRESS_CLAMP_TO_EDGE;
        samp.maxLod = 1000.0f;
        app->samplerHeap = app->device.createDescriptorHeap({
            .type = NRI_DESCRIPTOR_HEAP_SAMPLER,
            .maxSamplerDescriptors = 8,
            .samplers = { samp }
        });

        app->renderGraph.SetLogCallback(OnRgLog);
        app->renderGraph.SetValidationEnabled(kValidation);
        app->renderGraph.Initialize(app->device, app->resourceHeap, kFramesInFlight);

        NoxUI_ImplNoxRHI_Init({
            .device = &app->device,
            .resourceHeap = &app->resourceHeap,
            .samplerHeap = &app->samplerHeap,
            .colorFormat = NRI_FORMAT_SURFACE,
            .framesInFlight = kFramesInFlight,
            .shaderPath = ResolveAsset("shaders/UIPrimitives.slang").string()
        });
        NoxUI_ImplSDL3_Init(app->window, app->uiContext);

        app->uiContext.SetTheme(NoxUI::Editor::CreateStudioTheme(false));

        NoxUI::UIFont::SetPathResolver(ResolveAsset);
        NoxUI::UILottie::SetPathResolver(ResolveAsset);
        NoxUI::UIVideo::SetPathResolver(ResolveAsset);
#ifdef NOXUI_HAS_FFMPEG
        NoxUI_VideoFFmpeg_Init();
#endif
        NoxUI::UIFont::SetDefaultFontPath(ResolveAsset("assets/fonts/OpenSans-Regular.ttf"));
        NoxUI::UIFont::RegisterFontPath("Regular",  ResolveAsset("assets/fonts/OpenSans-Regular.ttf"));
        NoxUI::UIFont::RegisterFontPath("SemiBold", ResolveAsset("assets/fonts/OpenSans-SemiBold.ttf"));
        NoxUI::UIFont::RegisterFontPath("Bold",     ResolveAsset("assets/fonts/OpenSans-Bold.ttf"));
        NoxUI::UIFont::RegisterFontPath("Fantasy",  ResolveAsset("assets/fonts/Cinzel-Bold.ttf"));
        NoxUI::UIFont::RegisterFontPath("Pixel",    ResolveAsset("assets/fonts/Silkscreen-Bold.ttf"));
        NoxUI::UIFont::GetDefault();

#ifdef NOXUI_HAS_STB
        NoxUI::UIImage::SetTextureLoader([appPtr = app.get()](const std::string& path, NoxUI::UITextureID& outId, uint32_t& outW, uint32_t& outH) -> bool
        {
            if (auto it = appPtr->imageCache.find(path); it != appPtr->imageCache.end())
            {
                outId = it->second.id;
                outW = it->second.w;
                outH = it->second.h;
                return outId != NoxUI::kInvalidTextureID;
            }
            const std::filesystem::path resolved = ResolveAsset(path);
            std::string ext = resolved.extension().string();
            for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (ext == ".svg")
            {
                NoxUI::UISvgImage svg;
                if (NoxUI::UISvg::RasterizeFile(resolved, 512u, svg) && !svg.PixelsRGBA8.empty())
                {
                    const NoxUI::UITextureID id = NoxUI_ImplNoxRHI_CreateTexture(svg.Width, svg.Height, svg.PixelsRGBA8.data(), true);
                    appPtr->imageCache[path] = { id, svg.Width, svg.Height };
                    outId = id; outW = svg.Width; outH = svg.Height;
                    return id != NoxUI::kInvalidTextureID;
                }
                appPtr->imageCache[path] = {};
                return false;
            }
            int w = 0, h = 0, comp = 0;
            stbi_uc* pixels = stbi_load(resolved.string().c_str(), &w, &h, &comp, 4);
            if (!pixels || w <= 0 || h <= 0)
            {
                if (pixels) stbi_image_free(pixels);
                appPtr->imageCache[path] = {};
                return false;
            }
            const NoxUI::UITextureID id = NoxUI_ImplNoxRHI_CreateTexture(
                static_cast<uint32_t>(w), static_cast<uint32_t>(h), pixels, true);
            stbi_image_free(pixels);
            appPtr->imageCache[path] = { id, static_cast<uint32_t>(w), static_cast<uint32_t>(h) };
            outId = id;
            outW = static_cast<uint32_t>(w);
            outH = static_cast<uint32_t>(h);
            return id != NoxUI::kInvalidTextureID;
        });
#endif

        app->workspace = NoxUI::MakeUI<NoxUI::Editor::UIEditorWorkspace>(&app->uiContext);
        app->workspace->OnThemeChanged = [ctx = &app->uiContext](const NoxUI::Ref<NoxUI::UITheme>& t) { ctx->SetTheme(t); };
        if (app->startLight)
            app->workspace->SetLightTheme(true);
        if (!app->initialFile.empty())
        {
            const auto resolved = ResolveAsset(app->initialFile);
            if (app->workspace->LoadDocument(resolved))
                std::fprintf(stderr, "[NoxUIEditor] Loaded document: %s\n", resolved.string().c_str());
            else
                std::fprintf(stderr, "[NoxUIEditor] Failed to load document: %s\n", resolved.string().c_str());
        }
        else if (app->startTemplate >= 0)
            app->workspace->LoadTemplate(app->startTemplate);
        if (app->startCode)
            app->workspace->SetViewMode(NoxUI::Editor::EditorViewMode::Code);
        if (app->startPlay)
        {
            app->workspace->SetViewMode(NoxUI::Editor::EditorViewMode::Play);
            if (app->maxFrames >= 0)
            {
                app->workspace->GetStoryboard().Pause();
                app->workspace->EvaluateStoryboardAt(1.0f);
            }
        }
        if (app->startFullscreen)
        {
            app->workspace->SetFullscreenPreview(true);
            if (app->maxFrames >= 0)
            {
                app->workspace->GetStoryboard().Pause();
                app->workspace->EvaluateStoryboardAt(1.0f);
            }
        }

        app->uiContext.SetRoot(app->workspace);
        const auto now = std::chrono::steady_clock::now();
        app->lastTime = now;
        app->lastActivity = now;
        app->lastIdleBlink = now;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "[NoxUIEditor] Init exception: %s\n", e.what());
        *appstate = app.release();
        return SDL_APP_FAILURE;
    }

    *appstate = app.release();
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event)
{
    auto* app = static_cast<EditorApp*>(appstate);
    if (!app || !event)
        return SDL_APP_CONTINUE;
    if (event->type == SDL_EVENT_QUIT)
        return SDL_APP_SUCCESS;
    if (event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
        event->window.windowID == SDL_GetWindowID(app->window))
        return SDL_APP_SUCCESS;

    app->lastActivity = std::chrono::steady_clock::now();

    // Global studio shortcuts (always active regardless of widget focus)
    if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat && app->workspace)
    {
        if (event->key.scancode == SDL_SCANCODE_F5)
        {
            app->workspace->SetFullscreenPreview(!app->workspace->IsFullscreenPreview());
            return SDL_APP_CONTINUE;
        }
        if (event->key.scancode == SDL_SCANCODE_F11)
        {
            app->osFullscreen = !app->osFullscreen;
            SDL_SetWindowFullscreen(app->window, app->osFullscreen);
            return SDL_APP_CONTINUE;
        }
        if (event->key.scancode == SDL_SCANCODE_ESCAPE && app->workspace->IsFullscreenPreview())
        {
            app->workspace->SetFullscreenPreview(false);
            return SDL_APP_CONTINUE;
        }
    }

    NoxUI_ImplSDL3_ProcessEvent(event, app->uiContext);
    if ((event->type == SDL_EVENT_WINDOW_RESIZED || event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
         event->type == SDL_EVENT_WINDOW_RESTORED) &&
        event->window.windowID == SDL_GetWindowID(app->window))
    {
        SDL_GetWindowSizeInPixels(app->window, &app->width, &app->height);
        app->needsResize = true;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* appstate)
{
    auto* app = static_cast<EditorApp*>(appstate);
    if (!app || app->inIterate)
        return SDL_APP_CONTINUE;
    struct IterateGuard { bool& f; ~IterateGuard() { f = false; } } guard{ app->inIterate };
    app->inIterate = true;

    if (app->maxFrames >= 0 && static_cast<int>(app->frameNumber) >= app->maxFrames)
        return g_Errors > 0 ? SDL_APP_FAILURE : SDL_APP_SUCCESS;

    if ((SDL_GetWindowFlags(app->window) & SDL_WINDOW_MINIMIZED) != 0 || app->width <= 0 || app->height <= 0)
    {
        SDL_Delay(16);
        return SDL_APP_CONTINUE;
    }

    try
    {
        const auto now = std::chrono::steady_clock::now();

        // Low-power idle sleep (never call SDL_WaitEventTimeout inside SDL_AppIterate — it re-entrantly
        // pumps Win32 WM_SIZE/WM_MOVE callbacks and triggers STATUS_FATAL_USER_CALLBACK_EXCEPTION!).
        if (app->maxFrames < 0 && app->frameNumber >= 4 && !app->needsResize &&
            !(app->workspace && app->workspace->IsAnimating()))
        {
            const auto idleMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - app->lastActivity).count();
            if (idleMs > 450)
            {
                const auto blinkMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - app->lastIdleBlink).count();
                const bool hasTextFocus = app->uiContext.GetFocused() != nullptr;
                if (!hasTextFocus || blinkMs < 500)
                {
                    SDL_Delay(16);
                    return SDL_APP_CONTINUE;
                }
                app->lastIdleBlink = now;
            }
        }

        const float rawDt = std::clamp(std::chrono::duration<float>(now - app->lastTime).count(), 0.0001f, 0.1f);
        const float dt = (!app->screenshotPath.empty() && app->maxFrames > 0) ? (1.0f / 60.0f) : rawDt;
        app->lastTime = now;

        if (app->needsResize)
        {
            int curW = 0, curH = 0;
            SDL_GetWindowSizeInPixels(app->window, &curW, &curH);
            if (curW <= 0 || curH <= 0)
            {
                SDL_Delay(16);
                return SDL_APP_CONTINUE;
            }
            app->width = curW;
            app->height = curH;
            app->device.waitIdle();
            app->renderGraph.ReleaseResources();
            app->swapchain.reset();
            app->swapchain = nri::createSwapchain(app->device, {
                .width = static_cast<uint32_t>(app->width),
                .height = static_cast<uint32_t>(app->height),
                .vsync = app->vsync
            });
            app->needsResize = false;
        }

        app->device.beginFrame(app->frameNumber);
        const uint32_t frameSlot = app->frameNumber % kFramesInFlight;
        uint32_t imageIndex = 0;
        if (app->swapchain.acquireNextImage(frameSlot, imageIndex) == NRI_FRAME_RESULT_RESIZE_REQUIRED)
        {
            app->needsResize = true;
            return SDL_APP_CONTINUE;
        }

        const nri::Extent2D extent = app->swapchain.getExtent();
        if (extent.width == 0 || extent.height == 0)
        {
            app->needsResize = true;
            SDL_Delay(16);
            return SDL_APP_CONTINUE;
        }
        NoxUI_ImplSDL3_NewFrame(app->uiContext);

        // Optional automated hover/click injection for visual verification of interactive states!
        if (!app->interactionApplied && app->frameNumber == 2 && app->workspace && app->workspace->GetDocumentRoot() &&
            (!app->clickTarget.empty() || !app->hoverTarget.empty()))
        {
            app->interactionApplied = true;
            auto* root = app->workspace->GetDocumentRoot().get();
            if (!app->clickTarget.empty())
            {
                auto* el = NoxUI::UIDataContext::FindByName(root, app->clickTarget);
                if (!el)
                    el = NoxUI::UIDataContext::FindByName(app->workspace.get(), app->clickTarget);
                if (el)
                {
                    const NoxUI::UIVec2 sp = el->LocalToScreen(el->GetBounds().Center());
                    app->uiContext.OnPointerMove(sp);
                    app->uiContext.OnPointerDown(sp, NoxUI::UIMouseButton::Left);
                    app->uiContext.OnPointerUp(sp, NoxUI::UIMouseButton::Left);
                }
            }
            if (!app->hoverTarget.empty())
            {
                if (auto* el = NoxUI::UIDataContext::FindByName(root, app->hoverTarget))
                {
                    const NoxUI::UIVec2 sp = el->LocalToScreen(el->GetBounds().Center());
                    app->uiContext.OnPointerMove(sp);
                }
            }
        }

        app->uiContext.UpdateAndRender(app->uiDrawList, { static_cast<float>(extent.width), static_cast<float>(extent.height) }, dt);

        const NoxUI_NoxRHIDrawData drawData = NoxUI_ImplNoxRHI_PrepareDrawData(app->uiDrawList, frameSlot);

        app->renderGraph.Reset({ app->frameNumber, extent, extent });
        app->renderGraph.AddPass("EditorUIUpload", nri::RGPassFlags::NeverCull,
            [](nri::RGBuilder&) {},
            [drawData](nri::RGPassContext& ctx)
            {
                NoxUI_ImplNoxRHI_CopyData(ctx.Cmd(), drawData);
            });
        app->renderGraph.AddPass("EditorUIRender", nri::RGPassFlags::Raster,
            [&](nri::RGBuilder& b)
            {
                b.SwapchainTarget(app->swapchain, imageIndex, NRI_LOAD_OP_CLEAR, NRI_STORE_OP_STORE, { 0.094f, 0.094f, 0.102f, 1.0f });
                b.SetRenderArea(extent, nri::RGViewport::None);
            },
            [drawData](nri::RGPassContext& ctx)
            {
                NoxUI_ImplNoxRHI_RenderDrawData(ctx.Cmd(), drawData);
            });

        app->renderGraph.Compile();
        const auto submissions = app->renderGraph.Execute(frameSlot);
        for (size_t s = 0; s < submissions.size(); ++s)
        {
            const auto& sub = submissions[s];
            if (s + 1 == submissions.size())
                app->device.submitCommandBuffers(sub.CommandBuffers, app->swapchain.handle(), frameSlot, imageIndex, sub.Waits);
            else
                app->device.submit(sub.Queue, sub.CommandBuffers, sub.Waits, sub.Signals);
        }

        if (app->swapchain.present(frameSlot, imageIndex) == NRI_FRAME_RESULT_RESIZE_REQUIRED)
            app->needsResize = true;
        ++app->frameNumber;

        const uint32_t screenshotFrame = (!app->screenshotPath.empty() && app->maxFrames > 4)
            ? static_cast<uint32_t>(app->maxFrames - 1)
            : ((!app->clickTarget.empty() || !app->hoverTarget.empty()) ? 16u : 3u);
        if (!app->screenshotPath.empty() && !app->screenshotTaken && app->frameNumber >= screenshotFrame)
        {
            app->screenshotTaken = true;
            if (app->screenshotWidth > 0 && app->screenshotHeight > 0)
            {
                const nri::Extent2D offExt{ static_cast<uint32_t>(app->screenshotWidth), static_cast<uint32_t>(app->screenshotHeight) };
                NoxUI::UIDrawList offDl;
                app->uiContext.UpdateAndRender(offDl, { static_cast<float>(offExt.width), static_cast<float>(offExt.height) }, 1.0f / 60.0f);
                if (!app->hoverTarget.empty() && app->workspace && app->workspace->GetDocumentRoot())
                {
                    if (auto* el = NoxUI::UIDataContext::FindByName(app->workspace->GetDocumentRoot().get(), app->hoverTarget))
                        app->uiContext.OnPointerMove(el->LocalToScreen(el->GetBounds().Center()));
                }
                for (int k = 0; k < 12; ++k)
                    app->uiContext.UpdateAndRender(offDl, { static_cast<float>(offExt.width), static_cast<float>(offExt.height) }, 1.0f / 60.0f);
                const NoxUI_NoxRHIDrawData offDraw = NoxUI_ImplNoxRHI_PrepareDrawData(offDl, frameSlot);
                CaptureScreenshot(*app, offDraw, offExt);
            }
            else
            {
                CaptureScreenshot(*app, drawData, extent);
            }
        }
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "[NoxUIEditor] Frame exception: %s\n", e.what());
        ++g_Errors;
        return SDL_APP_FAILURE;
    }

    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* appstate, SDL_AppResult)
{
    auto* app = static_cast<EditorApp*>(appstate);
    if (!app)
        return;
    if (app->device.handle())
    {
        app->device.waitIdle();
        app->renderGraph.ReleaseResources();
    }
    app->workspace.reset();
    app->uiContext.SetRoot(nullptr);
    NoxUI::UIImage::SetTextureLoader(nullptr);
    NoxUI::UILottie::SetPathResolver({});
    NoxUI::UIVideo::SetPathResolver({});
#ifdef NOXUI_HAS_FFMPEG
    NoxUI_VideoFFmpeg_Shutdown();
#endif
    app->imageCache.clear();
    NoxUI::UIFont::ReleaseAll();
    NoxUI_ImplSDL3_Shutdown();
    NoxUI_ImplNoxRHI_Shutdown();
    app->samplerHeap.reset();
    app->resourceHeap.reset();
    app->swapchain.reset();
    app->device.reset();
#ifdef __APPLE__
    if (app->metalView)
        SDL_Metal_DestroyView(app->metalView);
#endif
    if (app->window)
        SDL_DestroyWindow(app->window);
    SDL_Quit();
    std::fprintf(stderr, "[NoxUIEditor] Clean exit (%u frames, %d errors).\n", app->frameNumber, g_Errors);
    delete app;
}
