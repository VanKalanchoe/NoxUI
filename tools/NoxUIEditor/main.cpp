#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>

#include <NRIHPP/NRI.hpp>
#include <NRIHPP/NRIExtensions.hpp>
#include <NRIRenderGraph/RenderGraph.h>

#include <NoxUI/NoxUI.h>
#include <NoxUI/Backends/noxui_impl_noxrhi.h>
#include <NoxUI/Backends/noxui_impl_sdl3.h>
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

    nri::NativeWindowHandle GetWindowHandle(SDL_Window* window)
    {
        nri::NativeWindowHandle handle{};
#ifdef _WIN32
        handle.type = NRI_WINDOW_SYSTEM_WIN32;
        handle.hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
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
            auto cand = std::filesystem::path(base) / rel;
            if (std::filesystem::exists(cand, ec))
                return cand;
        }
        return rel;
    }

    struct EditorApp
    {
        NriGraphicsAPI api = NRI_GRAPHICS_API_NONE;
        bool vsync = false;
        int maxFrames = -1;
        std::string initialFile;

        SDL_Window* window = nullptr;
        int width = 1440;
        int height = 860;
        bool needsResize = false;

        nri::Device device;
        nri::Swapchain swapchain;
        nri::DescriptorHeap resourceHeap;
        nri::DescriptorHeap samplerHeap;
        nri::RenderGraph renderGraph;

        NoxUI::UIContext uiContext;
        NoxUI::UIDrawList uiDrawList;
        NoxUI::Ref<NoxUI::Editor::UIEditorWorkspace> workspace;

        uint32_t frameNumber = 0;
        std::chrono::steady_clock::time_point lastTime{};
    };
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
        else if (std::strcmp(argv[i], "--vsync") == 0)
            app->vsync = true;
        else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
            app->maxFrames = std::atoi(argv[++i]);
        else if (argv[i][0] != '-')
            app->initialFile = argv[i];
    }

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        std::fprintf(stderr, "[NoxUIEditor] SDL_Init failed: %s\n", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    app->window = SDL_CreateWindow("NoxUI Visual Editor", app->width, app->height,
                                   SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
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
        devDesc.window = GetWindowHandle(app->window);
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
            .maxImageDescriptors = 128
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

        auto theme = NoxUI::UITheme::CreateDefault();
        theme->LoadFromFile(ResolveAsset("assets/themes/DefaultDark.nstyle"));
        app->uiContext.SetTheme(theme);

        NoxUI::UIFont::SetDefaultFontPath(ResolveAsset("assets/fonts/OpenSans-Regular.ttf"));
        NoxUI::UIFont::GetDefault();

        app->workspace = NoxUI::MakeUI<NoxUI::Editor::UIEditorWorkspace>();
        app->workspace->OnThemeChanged = [ctx = &app->uiContext](const NoxUI::Ref<NoxUI::UITheme>& t) { ctx->SetTheme(t); };
        if (!app->initialFile.empty())
            app->workspace->LoadDocument(app->initialFile);

        app->uiContext.SetRoot(app->workspace);
        app->lastTime = std::chrono::steady_clock::now();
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
        const float dt = std::clamp(std::chrono::duration<float>(now - app->lastTime).count(), 0.0001f, 0.1f);
        app->lastTime = now;

        if (app->needsResize)
        {
            app->device.waitIdle();
            app->renderGraph.ReleaseResources();
            app->swapchain.reset();
            app->swapchain = nri::createSwapchain(app->device, {
                .width = static_cast<uint32_t>(std::max(1, app->width)),
                .height = static_cast<uint32_t>(std::max(1, app->height)),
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
        NoxUI_ImplSDL3_NewFrame(app->uiContext);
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
                b.SwapchainTarget(app->swapchain, imageIndex, NRI_LOAD_OP_CLEAR, NRI_STORE_OP_STORE, { 0.063f, 0.075f, 0.106f, 1.0f });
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
    NoxUI_ImplSDL3_Shutdown();
    NoxUI_ImplNoxRHI_Shutdown();
    app->samplerHeap.reset();
    app->resourceHeap.reset();
    app->swapchain.reset();
    app->device.reset();
    if (app->window)
        SDL_DestroyWindow(app->window);
    SDL_Quit();
    std::fprintf(stderr, "[NoxUIEditor] Clean exit (%u frames, %d errors).\n", app->frameNumber, g_Errors);
    delete app;
}
