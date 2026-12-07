#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#ifdef __APPLE__
#include <SDL3/SDL_metal.h>
#endif

#ifdef NOXUI_HAS_STB
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#endif
#ifdef NOXUI_DEMO_HAS_STB_IMAGE
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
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
#ifdef NOXUI_DEMO_HAS_STUDIO
#include <NoxUIEditor/UIEditorWorkspace.h>
#endif
#include <unordered_map>

static int g_validationErrors = 0;

static void NRI_CALL onNriLog(NriLogLevel level, const char* message, void* userData)
{
    (void)userData;
    const char* tag = level == NRI_LOG_ERROR ? "ERROR" : level == NRI_LOG_WARN ? "WARN" : "INFO";
    std::fprintf(stderr, "[UIDemo][%s] %s\n", tag, message);
    if (level == NRI_LOG_ERROR)
    {
        if (message && std::strstr(message, "Skipping layer") != nullptr)
            return;
        ++g_validationErrors;
    }
}

static void onRgLog(nri::RGLogLevel level, std::string_view message, void* userData)
{
    (void)userData;
    const char* tag = level == nri::RGLogLevel::Error ? "ERROR" : level == nri::RGLogLevel::Warn ? "WARN" : "INFO";
    std::fprintf(stderr, "[UIDemo][RG][%s] %.*s\n", tag, static_cast<int>(message.size()), message.data());
    if (level == nri::RGLogLevel::Error)
        ++g_validationErrors;
}

// --trace-ui-changes [file]: the trace lines go to the file (not the console), and the elements named are counted for a summary at exit.
static FILE* g_traceFile = nullptr;
static std::map<std::string, uint64_t> g_traceCounts;
static uint64_t g_traceFrames = 0;

static void onUILog(NoxUI::LogLevel level, std::string_view message)
{
    if (message.rfind("UIContext trace:", 0) == 0)
    {
        ++g_traceFrames;
        for (size_t open = message.find(" ["); open != std::string_view::npos; open = message.find(" [", open + 2))
        {
            const size_t close = message.find(']', open);
            if (close == std::string_view::npos)
                break;
            ++g_traceCounts[std::string(message.substr(open + 2, close - open - 2))];
        }
        if (g_traceFile)
        {
            std::fprintf(g_traceFile, "%.*s\n", static_cast<int>(message.size()), message.data());
            return;
        }
    }

    const char* tag = level == NoxUI::LogLevel::Error ? "ERROR" : level == NoxUI::LogLevel::Warn ? "WARN" : "INFO";
    std::fprintf(stderr, "[UIDemo][UI][%s] %.*s\n", tag, static_cast<int>(message.size()), message.data());
    if (level == NoxUI::LogLevel::Error)
        ++g_validationErrors;
}

static nri::NativeWindowHandle getWindowHandle(SDL_Window* window, NriGraphicsAPI api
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

static std::filesystem::path resolveAssetPath(const std::filesystem::path& relPath)
{
    std::error_code ec;
    if (std::filesystem::exists(relPath, ec))
        return relPath;
    if (const char* basePath = SDL_GetBasePath())
    {
        auto candidate = std::filesystem::path(basePath) / relPath;
        if (std::filesystem::exists(candidate, ec))
            return candidate;
    }
    return relPath;
}

namespace
{
    constexpr uint32_t kFramesInFlight = 2;
    constexpr size_t kMetricWindow = 60;

    struct PassTimingRecord
    {
        std::string name;
        uint32_t queryId = NRI_GPU_PROFILER_INVALID_QUERY_ID;
    };

    struct FrameTimingSlot
    {
        uint32_t frameBeginQuery = NRI_GPU_PROFILER_INVALID_QUERY_ID;
        uint32_t frameEndQuery = NRI_GPU_PROFILER_INVALID_QUERY_ID;
        std::vector<PassTimingRecord> passes;
        std::vector<size_t> openPassIndices;
    };

    struct ProfilerState
    {
        nri::GpuProfiler* profiler = nullptr;
        uint32_t activeSlot = 0;
        std::array<FrameTimingSlot, kFramesInFlight> slots{};

        double lastGpuFrameMs = 0.0;
        std::vector<std::pair<std::string, double>> lastPassTimesMs;
        // Every pass's GPU time summed over the run (name: total ms, frames it ran in), for the summary at exit: where a frame's GPU
        // time goes (the UI redraw, the composite, the uploads, or none of them -- the rest of the frame).
        std::map<std::string, std::pair<double, uint64_t>> passTotals;
        double frameTotalMs = 0.0;
        uint64_t frameCount = 0;
    };

    void profilerBeginFrame(uint32_t frameSlot, void* userData)
    {
        auto* ps = static_cast<ProfilerState*>(userData);
        if (!ps || !ps->profiler || !ps->profiler->isSupported())
            return;

        ps->activeSlot = frameSlot % kFramesInFlight;
        ps->profiler->beginFrame(ps->activeSlot);

        const auto timestamps = ps->profiler->getReadbackTimestamps();
        const float periodNs = ps->profiler->getTimestampPeriod();
        const uint32_t validBits = ps->profiler->getTimestampValidBits();
        const uint64_t validMask = (validBits >= 64 || validBits == 0) ? ~0ull : ((1ull << validBits) - 1ull);

        auto lookupTicks = [&](uint32_t queryId, uint64_t& outTicks) -> bool
        {
            if (queryId == NRI_GPU_PROFILER_INVALID_QUERY_ID)
                return false;
            for (const auto& ts : timestamps)
            {
                if (ts.queryId == queryId)
                {
                    outTicks = ts.ticks;
                    return true;
                }
            }
            return false;
        };

        auto ticksToMs = [periodNs, validMask](uint64_t beginTicks, uint64_t endTicks) -> double
        {
            const uint64_t delta = (endTicks - beginTicks) & validMask;
            return (static_cast<double>(delta) * static_cast<double>(periodNs)) / 1'000'000.0;
        };

        FrameTimingSlot& completed = ps->slots[ps->activeSlot];
        uint64_t frameStart = 0;
        uint64_t frameEnd = 0;
        if (lookupTicks(completed.frameBeginQuery, frameStart) && lookupTicks(completed.frameEndQuery, frameEnd))
            ps->lastGpuFrameMs = ticksToMs(frameStart, frameEnd);

        ps->lastPassTimesMs.clear();
        for (const auto& p : completed.passes)
        {
            uint64_t s = 0;
            uint64_t e = 0;
            if (p.queryId != NRI_GPU_PROFILER_INVALID_QUERY_ID && lookupTicks(p.queryId, s) && lookupTicks(p.queryId + 1, e))
                ps->lastPassTimesMs.emplace_back(p.name, ticksToMs(s, e));
        }
        if (ps->lastGpuFrameMs > 0.0 && !ps->lastPassTimesMs.empty())
        {
            ps->frameTotalMs += ps->lastGpuFrameMs;
            ++ps->frameCount;
            for (const auto& [name, ms] : ps->lastPassTimesMs)
            {
                auto& total = ps->passTotals[name];
                total.first += ms;
                ++total.second;
            }
        }

        completed.frameBeginQuery = NRI_GPU_PROFILER_INVALID_QUERY_ID;
        completed.frameEndQuery = NRI_GPU_PROFILER_INVALID_QUERY_ID;
        completed.passes.clear();
        completed.openPassIndices.clear();
    }

    void profilerRecordFrameBegin(nri::CommandBuffer& cmd, void* userData)
    {
        auto* ps = static_cast<ProfilerState*>(userData);
        if (!ps || !ps->profiler || !ps->profiler->isSupported())
            return;
        ps->profiler->resetQueries(cmd);
        const uint32_t pairId = ps->profiler->allocateQueryPair();
        if (pairId != NRI_GPU_PROFILER_INVALID_QUERY_ID)
        {
            ps->slots[ps->activeSlot].frameBeginQuery = pairId;
            ps->slots[ps->activeSlot].frameEndQuery = pairId + 1;
            ps->profiler->writeTimestamp(cmd, pairId);
        }
    }

    void profilerRecordFrameEnd(nri::CommandBuffer& cmd, void* userData)
    {
        auto* ps = static_cast<ProfilerState*>(userData);
        if (!ps || !ps->profiler || !ps->profiler->isSupported())
            return;
        const uint32_t endId = ps->slots[ps->activeSlot].frameEndQuery;
        if (endId != NRI_GPU_PROFILER_INVALID_QUERY_ID)
            ps->profiler->writeTimestamp(cmd, endId);
    }

    void profilerBeginGpuZone(void*, nri::CommandBuffer& cmd, uint32_t, const char* name, void* userData)
    {
        auto* ps = static_cast<ProfilerState*>(userData);
        if (!ps || !ps->profiler || !ps->profiler->isSupported())
            return;
        auto& slot = ps->slots[ps->activeSlot];
        const uint32_t pairId = ps->profiler->allocateQueryPair();
        slot.openPassIndices.push_back(slot.passes.size());
        slot.passes.push_back({ name ? name : "Pass", pairId });
        if (pairId != NRI_GPU_PROFILER_INVALID_QUERY_ID)
            ps->profiler->writeTimestamp(cmd, pairId);
    }

    void profilerEndGpuZone(void*, nri::CommandBuffer& cmd, void* userData)
    {
        auto* ps = static_cast<ProfilerState*>(userData);
        if (!ps || !ps->profiler || !ps->profiler->isSupported())
            return;
        auto& slot = ps->slots[ps->activeSlot];
        if (slot.openPassIndices.empty())
            return;
        const size_t idx = slot.openPassIndices.back();
        slot.openPassIndices.pop_back();
        if (slot.passes[idx].queryId != NRI_GPU_PROFILER_INVALID_QUERY_ID)
            ps->profiler->writeTimestamp(cmd, slot.passes[idx].queryId + 1);
    }

    struct AppState
    {
        SDL_Window* window = nullptr;
#ifdef __APPLE__
        SDL_MetalView metalView = nullptr;
#endif
        NriGraphicsAPI api = NRI_GRAPHICS_API_NONE;
        int width = 1472;
        int height = 860;
        int maxFrames = -1;
        bool vsync = false;
        // (--tearing, without vsync: frames shown as they finish, tearing allowed -- Vulkan IMMEDIATE, D3D12 DXGI_PRESENT_ALLOW_TEARING;
        // without it Vulkan presents MAILBOX and D3D12 Present(0, 0), which in a window waits for the desktop compositor)
        bool tearing = false;
        // (--fullscreen, or F11 at any time: borderless fullscreen on the window's display. Covering the whole monitor, a D3D12
        // swapchain is flipped straight to the display instead of composed by the desktop -- with --tearing, frames are no longer held
        // to the monitor's refresh rate)
        bool fullscreen = false;
        bool resizeTest = false;
        bool minimizeTest = false;
        bool tabCycleTest = false;
        bool enableViewports = true;
        bool needsResize = false;
        uint32_t frameNumber = 0;
        uint32_t tickNumber = 0;
        bool failed = false;
        bool uiInitialized = false;
        std::string screenshotPath;

        std::array<float, 3> clearColor{ 0.063f, 0.075f, 0.106f };

        // The UI drawn into a texture of its own and redrawn only when its draw list changed (UIDrawList::GetRevision, which an idle
        // UpdateAndRender leaves as it was): other frames show the texture with one full-screen quad. --no-ui-cache: drawn every frame.
        bool uiCacheEnabled = true;
        bool traceUiChanges = false; // (--trace-ui-changes [file]: log what keeps the UI from being idle)
        bool partialFrames = true;   // (--no-partial: drawn frames lay out and paint everything, no layout / paint cache)
        bool partialRedraw = true;   // (--no-partial-redraw: the UI cache is redrawn in full, not only the rects that changed)
        bool verifyCache = false;    // (--verify-ui-cache: each partial redraw compared with drawing everything; slow)
        bool fixedClock = false;     // (--fixed-clock: the UI's clock and frame time advance 1/60 s a frame, whatever the real time)
        uint64_t fixedClockMs = 0;
        uint64_t uiCacheVerified = 0, uiCacheVerifyFailures = 0, uiCompositeVerifyFailures = 0;
        NoxUI_NoxRHIDrawData lastCompositeData{}; // (the composite's draw data, for --verify-ui-cache)
        bool verifyCacheThisFrame = false;
        uint64_t uiPartialRedraws = 0;
        double uiPartialArea = 0.0;
        uint64_t partialMeasured = 0, partialPainted = 0, partialCopied = 0; // (summed over drawn frames, for the summary at exit)
        // Telemetry over the last quarter second, split by kind of frame (an average over a mix of idle and drawn frames jumps):
        // UI CPU on drawn and on idle frames, GPU time of frames that redrew the UI and of frames that only composited it.
        double uiDrawnSum = 0.0, uiIdleSum = 0.0, gpuRedrawSum = 0.0, gpuCompositeSum = 0.0;
        // (the same over the whole run, for the summary at exit)
        double runUiDrawnMs = 0.0, runUiIdleMs = 0.0, runGpuRedrawMs = 0.0, runGpuCompositeMs = 0.0;
        uint64_t runUiDrawnCount = 0, runUiIdleCount = 0, runGpuRedrawCount = 0, runGpuCompositeCount = 0;
        std::string commandLine;
        // (CPU time per part of a frame over the run, for the summary: waiting for a frame slot and the swapchain image, submitting,
        // the floating viewports, presenting -- where a frame's time goes when the GPU is not the limit)
        double cpuAcquireMs = 0.0, cpuSubmitMs = 0.0, cpuViewportsMs = 0.0, cpuPresentMs = 0.0;
        uint64_t cpuTimedFrames = 0;
        std::chrono::steady_clock::time_point runStart = std::chrono::steady_clock::now();
        uint32_t uiDrawnCount = 0, uiIdleCount = 0, gpuRedrawCount = 0, gpuCompositeCount = 0;
        double shownUiDrawn = 0.0, shownUiIdle = 0.0, shownGpuRedraw = 0.0, shownGpuComposite = 0.0;
        std::array<bool, kFramesInFlight> slotRedrewUi{}; // (what the frame last run in each slot did: its GPU time comes back later)
        std::array<bool, kFramesInFlight> slotUsed{};
        int startTab = -1;           // (--tab N: the gallery opens on tab N)
        nri::Texture uiCache;
        uint32_t uiCacheSlot = 0;
        nri::Extent2D uiCacheExtent{ 0, 0 };
        uint64_t uiCacheRevision = 0;
        std::array<float, 3> uiCacheClear{};
        bool uiCacheValid = false;
        uint64_t uiCacheRedraws = 0;
        NoxUI::UIDrawList uiCompositeList;
        // The telemetry readouts change four times a second (every frame, their text alone kept every UI frame from being idle).
        std::chrono::steady_clock::time_point lastTelemetry{};

        std::array<double, kMetricWindow> cpuHistoryMs{};
        std::array<double, kMetricWindow> gpuHistoryMs{};
        std::array<double, kMetricWindow> uiHistoryMs{}; // (UIContext::UpdateAndRender alone: the UI's CPU work)
        double lastUiMs = 0.0;
        size_t metricIndex = 0;
        size_t metricCount = 0;
        std::chrono::steady_clock::time_point lastFrameTime = std::chrono::steady_clock::now();

        nri::Device device;
        nri::Swapchain swapchain;
        nri::DescriptorHeap resourceHeap;
        nri::DescriptorHeap samplerHeap;
        nri::GpuProfiler gpuProfiler;
        nri::RenderGraph renderGraph;
        ProfilerState profilerState{};

        NoxUI::UIContext uiContext;
        NoxUI::UIDrawList uiDrawList;
        NoxUI::Ref<NoxUI::UITheme> uiTheme;
        NoxUI::Ref<NoxUI::UIDockSpace> dockSpace;
        std::unique_ptr<NoxUI::UIViewportManager> viewportManager;
        NoxUI::Ref<NoxUI::UILabel> telemetryFpsLabel;
        NoxUI::Ref<NoxUI::UILabel> telemetryGpuLabel;
        NoxUI::Ref<NoxUI::UILabel> telemetryPrimsLabel;
        int startPanel = -1;          // (--panel N: 0 gallery, 1 UI Studio, 2 Data Binding)
        NoxUI::UIDataContext bindingDemoData; // (the Data Binding panel's view model: lives as long as the app)
        NoxUI::UIDocument bindingDemoDoc;
        struct CachedImage { NoxUI::UITextureID id = NoxUI::kInvalidTextureID; uint32_t w = 0, h = 0; };
        std::unordered_map<std::string, CachedImage> imageCache;
#ifdef NOXUI_DEMO_HAS_STUDIO
        NoxUI::Ref<NoxUI::Editor::UIEditorWorkspace> studio;
#endif
    };
}

static NoxUI::Ref<NoxUI::UIElement> buildTelemetryPanel(AppState& state)
{
    using namespace NoxUI;

    const char* apiLabel = (state.api == NRI_GRAPHICS_API_D3D12) ? "Direct3D 12"
                         : (state.api == NRI_GRAPHICS_API_VULKAN) ? "Vulkan"
                         : (state.api == NRI_GRAPHICS_API_METAL) ? "Metal 4"
                         : "None (No-GPU)";

    auto page = MakeUI<UIScrollView>();
    page->WidthMode = UISizeMode::Fill;
    page->HeightMode = UISizeMode::Fill;
    page->Padding = UIThickness::All(12.0f);
    page->ChildSpacing = 10.0f;

    auto infoCard = MakeUI<UIGroupBox>("NoxRHI + NoxUI Telemetry");
    infoCard->AddContent(MakeUI<UILabel>(std::string("Backend API: ") + apiLabel));
    infoCard->AddContent(MakeUI<UILabel>("Renderer: noxui_impl_noxrhi (SDF VS/PS)"));

    state.telemetryFpsLabel = MakeUI<UILabel>("FPS: --");
    state.telemetryGpuLabel = MakeUI<UILabel>("GPU Frame: -- ms");
    state.telemetryPrimsLabel = MakeUI<UILabel>("UI Primitives: --");
    infoCard->AddContent(state.telemetryFpsLabel);
    infoCard->AddContent(state.telemetryGpuLabel);
    infoCard->AddContent(state.telemetryPrimsLabel);

    auto vsyncCheck = MakeUI<UICheckBox>("Enable VSync", state.vsync, [&state](bool v)
    {
        state.vsync = v;
        state.needsResize = true;
    });
    infoCard->AddContent(vsyncCheck);

    // Unified global UI scale (scales layout, MSDF fonts, icons, spacing, and hit-testing uniformly).
    auto scaleRow = MakeUI<UIStackBox>(UIOrientation::Horizontal, 6.0f);
    scaleRow->WidthMode = UISizeMode::Fill;
    auto scaleSlider = MakeUI<UISlider>(state.uiContext.GetUIScale() * 100.0f, 75.0f, 175.0f, [&state](float v)
    {
        state.uiContext.SetUIScale(v * 0.01f);
    });
    scaleSlider->Format = "UI Scale {:.0f}%";
    scaleSlider->TrackHeight = 5.0f;
    scaleSlider->ThumbSize = { 6.0f, 16.0f };
    scaleSlider->ThumbRadius = 2.0f;
    scaleSlider->WidthMode = UISizeMode::Fill;
    auto scaleReset = MakeUI<UIButton>("100%", [&state, scaleSlider]()
    {
        scaleSlider->Value = 100.0f;
        state.uiContext.SetUIScale(1.0f);
    });
    scaleRow->AddChild(scaleSlider);
    scaleRow->AddChild(scaleReset);
    infoCard->AddContent(scaleRow);

    auto reloadThemeBtn = MakeUI<UIButton>("Reload DefaultDark.nstyle", [&state]()
    {
        const auto themePath = resolveAssetPath("assets/themes/DefaultDark.nstyle");
        if (state.uiTheme && state.uiTheme->LoadFromFile(themePath))
            state.uiContext.PushToast("Reloaded DefaultDark.nstyle");
    });
    reloadThemeBtn->StyleVariant = "primary";
    infoCard->AddContent(reloadThemeBtn);

    page->AddChild(infoCard);
    return page;
}

// Showcases NoxUI's newest features in one declarative .nui screen:
// {Binding ...} + UIDataContext (JSON/YAML), declarative Command="...", dynamic <ItemsRepeater>,
// custom-styled UISlider & UIToggleSwitch, clipped bitmap <Image> with border-on-top, vector <Path>,
// <ScaleBox> auto-scaling, Observable<T> two-way bindings, and UIDocument JSON Storyboard playback.
static const char* kBindingDemoNui = R"NUI(
<VStack Name="BindRoot" Spacing="12" Padding="16">
  <HStack Spacing="14">
    <Box Width="96" Height="116" Bg="#111622" BorderColor="#3794FF" BorderThickness="2" Radius="8" ClipChildren="true" HoverScale="1.04" HoverBorderColor="#93C5FD">
      <Image Src="assets/templates/ombras_1.jpg" Anchor="FullRect" Stretch="UniformToFill" />
    </Box>
    <VStack Width="Fill" Spacing="6">
      <HStack Spacing="8">
        <Path Data="M12 2 L15 9 L22 9 L16.5 13.5 L18.5 21 L12 16.8 L5.5 21 L7.5 13.5 L2 9 L9 9 Z" ViewBox="0, 0, 24, 24" Size="22" Stroke="#F5B942" StrokeWidth="2" VAlign="Center" />
        <Label Name="Heading" Text="{Binding PlayerName}" FontSize="22" Font="Fantasy" TextColor="#F3F6FC" VAlign="Center" />
        <Badge Text="{Binding Rank}" Color="#FF4655" TextColor="#FFFFFF" Font="Bold" FontSize="11.5" VAlign="Center" />
      </HStack>
      <Label Text="{Binding Status}" FontSize="14.5" TextColor="#A6B0C2" />
      <ProgressBar Name="HpBar" Progress="{Binding Health}" Text="{Binding HealthText}" Height="22" Bg="#1A0E12" BorderColor="#61222C" BorderThickness="1" Radius="4" FillColor="#EA3B4F" FillBottom="#9B1528" Font="Bold" FontSize="12.5" TextColor="#FFFFFF" />
      <HStack Spacing="12">
        <Slider Name="VolumeSlider" Width="Fill" Min="0" Max="1" Accent="#FF4655" TrackColor="#1E232E" ThumbColor="#F6F7FA" TrackHeight="6" ThumbSize="6, 18" ThumbRadius="1" Format="Master Audio {:.2f}" Font="SemiBold" />
        <HStack Spacing="6" VAlign="Center">
          <Label Text="Hardcore" FontSize="13.5" TextColor="#C8D0DF" VAlign="Center" />
          <ToggleSwitch Name="HardcoreToggle" Accent="#FF4655" OffColor="#252B37" KnobColor="#F4F6FA" TrackRadius="2" ShowStateText="true" />
        </HStack>
      </HStack>
    </VStack>
  </HStack>
  <Box Bg="#121620" BorderColor="#262E3F" BorderThickness="1" Radius="6" Padding="10" Height="74">
    <ScaleBox ReferenceSize="540, 52" AutoScale="true">
      <HStack Spacing="12" VAlign="Center">
        <Badge Text="SCALEBOX" Color="#2563EB" TextColor="#FFFFFF" Font="Bold" FontSize="11" VAlign="Center" />
        <Label Text="Resolution-independent HUD strip (auto-scales smoothly with container size)" FontSize="13.5" TextColor="#D4DCEB" VAlign="Center" />
      </HStack>
    </ScaleBox>
  </Box>
  <Label Text="Dynamic Inventory (&lt;ItemsRepeater ItemsSource=&quot;Inventory&quot; Columns=&quot;3&quot;&gt; + Command=&quot;UseItem&quot;)" FontSize="14" Font="SemiBold" TextColor="#A6B0C2" />
  <ItemsRepeater Name="InventoryGrid" ItemsSource="Inventory" Columns="3" Spacing="8"
    ItemTemplate="&lt;Button Text=&quot;{Binding Name}&quot; Tooltip=&quot;{Binding Desc}&quot; Command=&quot;UseItem&quot; CommandParameter=&quot;{Binding Name}&quot; /&gt;" />
  <HStack Spacing="8">
    <Button Name="HealBtn" Text="Heal +25" Command="Heal" />
    <Button Name="HitBtn" Text="Take Hit -40" Command="Hit" />
    <Button Name="LootBtn" Text="Loot Item" Command="Loot" />
    <Button Name="JsonPresetBtn" Text="Load Boss JSON" Command="LoadBossJson" />
    <Button Name="ReplayBtn" Text="Replay Storyboard" Command="ReplayIntro" Variant="primary" />
  </HStack>
</VStack>
)NUI";

static const char* kBindingDemoAnim = R"JSON({
  "Name": "Intro", "Duration": 0.75, "Loop": false,
  "Tracks": [
    { "Target": "BindRoot", "Property": "Opacity", "Keys": [ { "t": 0, "v": 0 }, { "t": 0.45, "v": 1 } ] },
    { "Target": "Heading", "Property": "TranslateX", "Keys": [ { "t": 0, "v": -36 }, { "t": 0.6, "v": 0, "ease": "EaseOutBack" } ] }
  ]
})JSON";

static NoxUI::Ref<NoxUI::UIElement> buildBindingDemoPanel(AppState& state)
{
    using namespace NoxUI;
    UIDataContext& vm = state.bindingDemoData;
    UIDocument& doc = state.bindingDemoDoc;

    std::string err;
    doc.Root = UIMarkup::LoadXmlString(kBindingDemoNui, &err);
    if (!doc.Root)
        return MakeUI<UILabel>("Binding demo markup failed: " + err);
    LoadStoryboardJson(kBindingDemoAnim, doc.Storyboard);

    // Game state -> view model (what an engine does whenever its data changes).
    struct Player { std::string name = "Alex_Builder"; std::string rank = "LVL 42"; int hp = 380, maxHp = 500; std::vector<std::pair<std::string, std::string>> items; };
    static Player player;
    player.items = { { "Iron Sword", "+12 attack" }, { "Oak Shield", "+8 armor" }, { "Crimson Elixir", "Restores 70 HP" } };
    auto push = [&state, &vm]()
    {
        vm.Set("PlayerName", player.name);
        vm.Set("Rank", player.rank);
        vm.Set("Health", std::to_string(static_cast<float>(player.hp) / static_cast<float>(player.maxHp)));
        vm.Set("HealthText", std::to_string(player.hp) + " / " + std::to_string(player.maxHp));
        vm.Set("Status", player.hp <= 120 ? "Critical health! Use Crimson Elixir." : "Live MVVM DataContext - " + std::to_string(player.items.size()) + " inventory items");
        std::vector<UIDataContext::DataRow> rows;
        for (const auto& [n, d] : player.items)
            rows.push_back({ { "Name", n }, { "Desc", d } });
        vm.SetItems("Inventory", std::move(rows));
        vm.ApplyToTree(state.bindingDemoDoc.Root.get());
    };

    // Commands from the markup -> game code.
    vm.BindCommand("Heal", [push]() { player.hp = std::min(player.maxHp, player.hp + 25); push(); });
    vm.BindCommand("Hit", [push]() { player.hp = std::max(0, player.hp - 40); push(); });
    vm.BindCommand("Loot", [push]()
    {
        static int n = 0;
        player.items.push_back({ "Relic #" + std::to_string(++n), "Found in dungeon" });
        push();
    });
    vm.BindCommand("LoadBossJson", [&state, &vm]()
    {
        const char* bossJson = R"JSON({
          "PlayerName": "Valkyrie_Zero",
          "Rank": "BOSS",
          "Health": "0.24",
          "HealthText": "120 / 500",
          "Status": "Loaded directly from JSON via UIDataContext::LoadFromString()",
          "Inventory": [
            { "Name": "Obsidian Greatsword", "Desc": "+45 fire damage" },
            { "Name": "Phoenix Feather", "Desc": "Auto-revive on death" },
            { "Name": "Aegis Ward", "Desc": "Blocks 80% spell damage" },
            { "Name": "Mana Crystal", "Desc": "+150 MP instant" }
          ]
        })JSON";
        vm.LoadFromString(bossJson);
        vm.ApplyToTree(state.bindingDemoDoc.Root.get());
        state.uiContext.PushToast("Loaded Boss JSON snapshot into UIDataContext");
    });
    vm.BindCommand("UseItem", [&state](const std::string& item) { state.uiContext.PushToast("Command UseItem(\"" + item + "\")"); });
    vm.BindCommand("ReplayIntro", [&doc]() { doc.PlayStoryboard(true); });
    push();

    // Two-way bindings: C++ Observable<T> <-> UI widgets.
    static Observable<float> volume{ 0.72f };
    static Observable<bool> hardcore{ true };
    if (UISlider* s = UIMarkup::FindByName<UISlider>(*doc.Root, "VolumeSlider"))
        BindTwoWay(volume, Ref<UISlider>(s));
    if (UIToggleSwitch* sw = UIMarkup::FindByName<UIToggleSwitch>(*doc.Root, "HardcoreToggle"))
        BindTwoWay(hardcore, Ref<UIToggleSwitch>(sw));

    // Plays the authored intro storyboard until it finishes (settled idle frames resume once done).
    doc.Root->OnSync = [&doc]()
    {
        if (doc.Storyboard.Playing)
            doc.UpdateStoryboard(1.0f / 60.0f);
    };
    if (state.maxFrames > 0)
        doc.EvaluateStoryboardAt(doc.Storyboard.Duration);
    else
        doc.PlayStoryboard(true);

    auto scroll = MakeUI<UIScrollView>();
    scroll->WidthMode = UISizeMode::Fill;
    scroll->HeightMode = UISizeMode::Fill;
    scroll->AddChild(doc.Root);
    return scroll;
}

static void initNoxUI(AppState& state)
{
    NoxUI::SetLogCallback(onUILog);
    NoxUI::UIFont::SetPathResolver(resolveAssetPath);
    NoxUI::UILottie::SetPathResolver(resolveAssetPath);
    NoxUI::UIVideo::SetPathResolver(resolveAssetPath);
#ifdef NOXUI_HAS_FFMPEG
    NoxUI_VideoFFmpeg_Init();
#endif
    NoxUI::UIFont::SetDefaultFontPath(resolveAssetPath("assets/fonts/OpenSans-Regular.ttf"));

    state.uiTheme = NoxUI::UITheme::CreateDefault();
    const auto themePath = resolveAssetPath("assets/themes/DefaultDark.nstyle");
    if (std::filesystem::exists(themePath))
        state.uiTheme->LoadFromFile(themePath);
    state.uiContext.SetTheme(state.uiTheme);
    state.uiContext.SetTraceStateChanges(state.traceUiChanges);
    state.uiContext.SetLayoutCache(state.partialFrames);
    state.uiContext.SetPaintCache(state.partialFrames);

    state.dockSpace = NoxUI::MakeUI<NoxUI::UIDockSpace>();
    state.dockSpace->SetContext(&state.uiContext);
    state.uiContext.SetRoot(state.dockSpace);

    if (state.enableViewports)
    {
        state.viewportManager = std::make_unique<NoxUI::UIViewportManager>(state.uiContext, state.dockSpace.get());
        state.dockSpace->SetViewportManager(state.viewportManager.get());
    }

    NoxUI_ImplSDL3_Init(state.window, state.uiContext, state.viewportManager.get());
    NoxUI_ImplNoxRHI_Init({
        .device = &state.device,
        .resourceHeap = &state.resourceHeap,
        .samplerHeap = &state.samplerHeap,
        .samplerSlot = 0,
        .colorFormat = NRI_FORMAT_SURFACE,
        .framesInFlight = kFramesInFlight,
        .linearColorOutput = true,
        .shaderPath = resolveAssetPath("shaders/UIPrimitives.slang").string(),
        .viewportManager = state.viewportManager.get()
    });

    // Ensure default MSDF font atlas is built and uploaded
    NoxUI::UIFont::GetDefault();

    // Named fonts and bitmap images, as the UI Studio's templates (and any .nui screen) use them.
    NoxUI::UIFont::RegisterFontPath("Regular",  resolveAssetPath("assets/fonts/OpenSans-Regular.ttf"));
    NoxUI::UIFont::RegisterFontPath("SemiBold", resolveAssetPath("assets/fonts/OpenSans-SemiBold.ttf"));
    NoxUI::UIFont::RegisterFontPath("Bold",     resolveAssetPath("assets/fonts/OpenSans-Bold.ttf"));
    NoxUI::UIFont::RegisterFontPath("Fantasy",  resolveAssetPath("assets/fonts/Cinzel-Bold.ttf"));
    NoxUI::UIFont::RegisterFontPath("Pixel",    resolveAssetPath("assets/fonts/Silkscreen-Bold.ttf"));
    // Pre-upload named font atlases before the render loop so switching tabs never triggers mid-frame GPU waitIdle/upload stalls.
    if (state.api != NRI_GRAPHICS_API_NONE)
    {
        for (const char* fontName : { "SemiBold", "Bold", "Fantasy", "Pixel" })
            NoxUI::UIFont::GetFont(fontName);
    }
#ifdef NOXUI_DEMO_HAS_STB_IMAGE
    if (state.api != NRI_GRAPHICS_API_NONE)
    {
        NoxUI::UIImage::SetTextureLoader([s = &state](const std::string& path, NoxUI::UITextureID& outId, uint32_t& outW, uint32_t& outH) -> bool
        {
            auto it = s->imageCache.find(path);
            if (it == s->imageCache.end())
            {
                AppState::CachedImage entry{};
                const std::filesystem::path resolved = resolveAssetPath(path);
                std::string ext = resolved.extension().string();
                for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                if (ext == ".svg")
                {
                    NoxUI::UISvgImage svg;
                    if (NoxUI::UISvg::RasterizeFile(resolved, 512u, svg) && !svg.PixelsRGBA8.empty())
                    {
                        entry = { NoxUI_ImplNoxRHI_CreateTexture(svg.Width, svg.Height, svg.PixelsRGBA8.data(), true),
                                  svg.Width, svg.Height };
                    }
                }
                else
                {
                    int w = 0, h = 0, comp = 0;
                    if (stbi_uc* pixels = stbi_load(resolved.string().c_str(), &w, &h, &comp, 4))
                    {
                        if (w > 0 && h > 0)
                            entry = { NoxUI_ImplNoxRHI_CreateTexture(static_cast<uint32_t>(w), static_cast<uint32_t>(h), pixels, true),
                                      static_cast<uint32_t>(w), static_cast<uint32_t>(h) };
                        stbi_image_free(pixels);
                    }
                }
                it = s->imageCache.emplace(path, entry).first;
            }
            outId = it->second.id;
            outW = it->second.w;
            outH = it->second.h;
            return outId != NoxUI::kInvalidTextureID;
        });
    }
#endif

    // Populate dockable demo gallery + telemetry panel
    auto gallery = NoxUI::CreateUIDemoGallery(state.uiContext);
    if (state.startTab >= 0)
    {
        // (the gallery's tab panel: the first one in it)
        std::vector<NoxUI::UIElement*> open{ gallery.get() };
        while (!open.empty())
        {
            NoxUI::UIElement* element = open.back();
            open.pop_back();
            if (auto* tabs = dynamic_cast<NoxUI::UITabPanel*>(element))
            {
                tabs->SetActiveTab(static_cast<size_t>(state.startTab));
                break;
            }
            for (auto it = element->GetChildren().rbegin(); it != element->GetChildren().rend(); ++it)
                open.push_back(it->get());
        }
    }
    state.dockSpace->AddPanel("NoxUI Component Gallery", gallery, NoxUI::UIDockDropZone::Center);
    state.dockSpace->AddPanel("Modern UI & MVVM", buildBindingDemoPanel(state), NoxUI::UIDockDropZone::Center, "NoxUI Component Gallery");
#ifdef NOXUI_DEMO_HAS_STUDIO
    // The UI Studio as one more tab next to the gallery: the same widget an engine editor embeds (NoxUI::EditorTools). It
    // inherits this app's theme (DefaultDark.nstyle) -- no theme of its own.
    state.studio = NoxUI::MakeUI<NoxUI::Editor::UIEditorWorkspace>(&state.uiContext);
    state.studio->OnThemeChanged = [&state](const NoxUI::Ref<NoxUI::UITheme>& t)
    {
        state.uiTheme = t;
        state.uiContext.SetTheme(t);
    };
    state.studio->LoadTemplate(1);
    state.dockSpace->AddPanel("UI Studio", state.studio, NoxUI::UIDockDropZone::Center, "NoxUI Component Gallery");
#endif
    state.dockSpace->AddPanel("NoxRHI Telemetry", buildTelemetryPanel(state), NoxUI::UIDockDropZone::Right, "NoxUI Component Gallery", 0.22f);

    {
        const int targetPanel = state.startPanel >= 0 ? state.startPanel : 0;
        const char* titles[] = { "NoxUI Component Gallery", "UI Studio", "Modern UI & MVVM" };
        if (targetPanel >= 0 && targetPanel < 3)
        {
            std::vector<NoxUI::UIElement*> open{ state.dockSpace.get() };
            while (!open.empty())
            {
                NoxUI::UIElement* element = open.back();
                open.pop_back();
                if (auto* tabs = dynamic_cast<NoxUI::UITabPanel*>(element))
                    for (size_t i = 0; i < tabs->GetTabCount(); ++i)
                        if (tabs->GetTabTitle(i) == titles[targetPanel])
                            tabs->SetActiveTab(i);
                for (const auto& ch : element->GetChildren())
                    open.push_back(ch.get());
            }
        }
    }

    state.uiInitialized = true;
}

static void shutdownNoxUI(AppState& state)
{
    if (!state.uiInitialized)
        return;

    if (state.viewportManager)
        state.viewportManager->Shutdown();
    state.viewportManager.reset();
#ifdef NOXUI_DEMO_HAS_STUDIO
    state.studio.reset();
#endif
    state.bindingDemoDoc.Root.reset();
    NoxUI::UIImage::SetTextureLoader({});
    NoxUI::UILottie::SetPathResolver({});
    NoxUI::UIVideo::SetPathResolver({});
#ifdef NOXUI_HAS_FFMPEG
    NoxUI_VideoFFmpeg_Shutdown();
#endif
    state.dockSpace.reset();
    state.uiTheme.reset();
    state.uiContext.SetRoot(nullptr);

    NoxUI_ImplNoxRHI_Shutdown();
    NoxUI_ImplSDL3_Shutdown();
    state.uiInitialized = false;
}

// --verify-ui-cache: after a partial redraw of the UI cache, the whole list is drawn into a texture of its own (cleared to the same
// colour) and both are read back -- they must be the same, byte for byte (what redrawing only the dirty rects promises).
static void verifyUiCache(AppState& state, const NoxUI_NoxRHIDrawData& drawData, const NoxUI_NoxRHIDrawData& compositeData, nri::Extent2D extent)
{
    const uint32_t w = extent.width >= 64u ? (extent.width & ~63u) : extent.width; // (256-byte rows for D3D12's copy)
    const uint32_t h = extent.height;
    if (w == 0 || h == 0 || !state.uiCache)
        return;
    state.device.waitIdle();
    nri::Texture full = state.device.createTexture({ .width = w, .height = h, .arrayLayers = 1, .mipLevels = 1, .sampleCount = 1,
                                                     .usage = NRI_TEXTURE_USAGE_COLOR_ATTACHMENT, .format = NRI_FORMAT_SURFACE });
    const uint64_t bytes = static_cast<uint64_t>(w) * h * 4ull;
    nri::Buffer fullPixels = state.device.createBuffer({ .size = bytes, .usage = NRI_BUFFER_USAGE_READBACK });
    nri::Buffer cachePixels = state.device.createBuffer({ .size = bytes, .usage = NRI_BUFFER_USAGE_READBACK });
    // (and the composite -- the cache through the swapchain's quad, which no clear precedes -- drawn over magenta: it must give the cache
    // back exactly, every pixel covered and nothing of what was there blended in)
    nri::Texture composited = state.device.createTexture({ .width = w, .height = h, .arrayLayers = 1, .mipLevels = 1, .sampleCount = 1,
                                                           .usage = NRI_TEXTURE_USAGE_COLOR_ATTACHMENT, .format = NRI_FORMAT_SURFACE });
    nri::Buffer compositedPixels = state.device.createBuffer({ .size = bytes, .usage = NRI_BUFFER_USAGE_READBACK });
    nri::CommandAllocator alloc = state.device.createCommandAllocator(NRI_COMMAND_BUFFER_RESET_WITH_ALLOCATOR, NRI_QUEUE_GRAPHICS);
    nri::CommandBuffer cmd = alloc.allocateCommandBuffer(1);
    cmd.begin(0, true);
    NoxUI_ImplNoxRHI_CopyData(cmd, drawData);
    const nri::RenderAttachDesc colorAttach{ .attachment = full.handle(), .loadOp = NRI_LOAD_OP_CLEAR, .storeOp = NRI_STORE_OP_STORE,
                                             .clearColor = { state.uiCacheClear[0], state.uiCacheClear[1], state.uiCacheClear[2], 1.0f } };
    const nri::RenderDesc renderDesc{ .renderArea = { w, h }, .colorAttachments = { colorAttach }, .isSwapchainPass = false };
    cmd.beginRendering(renderDesc);
    NoxUI_ImplNoxRHI_RenderDrawData(cmd, drawData);
    cmd.endRendering();
    NoxUI_ImplNoxRHI_CopyData(cmd, compositeData);
    const nri::RenderAttachDesc magentaAttach{ .attachment = composited.handle(), .loadOp = NRI_LOAD_OP_CLEAR, .storeOp = NRI_STORE_OP_STORE,
                                               .clearColor = { 1.0f, 0.0f, 1.0f, 1.0f } };
    const nri::RenderDesc compositeDesc{ .renderArea = { w, h }, .colorAttachments = { magentaAttach }, .isSwapchainPass = false };
    cmd.beginRendering(compositeDesc);
    NoxUI_ImplNoxRHI_RenderDrawData(cmd, compositeData);
    cmd.endRendering();
    // (the cache was last sampled by the composite: read for the copy, then left as the render graph expects it)
    const nri::TextureBarrierDesc toCopy[] = { { .texture = state.uiCache.handle(),
                                                 .before = { nri::AccessBits::ShaderRead, nri::StageBits::Fragment },
                                                 .after = { nri::AccessBits::TransferRead, nri::StageBits::Transfer } } };
    cmd.resourceBarriers(toCopy, {});
    cmd.executionBarrier();
    full.copyToBuffer(cmd.handle(), fullPixels.handle(), 0, 0, w, h);
    state.uiCache.copyToBuffer(cmd.handle(), cachePixels.handle(), 0, 0, w, h);
    composited.copyToBuffer(cmd.handle(), compositedPixels.handle(), 0, 0, w, h);
    const nri::TextureBarrierDesc back[] = { { .texture = state.uiCache.handle(),
                                               .before = { nri::AccessBits::TransferRead, nri::StageBits::Transfer },
                                               .after = { nri::AccessBits::ShaderRead, nri::StageBits::Fragment } } };
    cmd.resourceBarriers(back, {});
    cmd.end(0);
    state.device.submitAndWait(cmd, 0);

    const auto* a = static_cast<const uint8_t*>(fullPixels.map(0, bytes));
    const auto* b = static_cast<const uint8_t*>(cachePixels.map(0, bytes));
    uint64_t differing = 0;
    uint32_t minX = w, minY = h, maxX = 0, maxY = 0;
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x)
        {
            const size_t i = (static_cast<size_t>(y) * w + x) * 4;
            if (std::memcmp(a + i, b + i, 4) != 0)
            {
                ++differing;
                minX = std::min(minX, x), minY = std::min(minY, y), maxX = std::max(maxX, x), maxY = std::max(maxY, y);
            }
        }
    const auto* c = static_cast<const uint8_t*>(compositedPixels.map(0, bytes));
    uint64_t compositeDiffering = 0;
    for (uint64_t i = 0; i < bytes; i += 4)
        if (std::memcmp(b + i, c + i, 4) != 0)
            ++compositeDiffering;
    compositedPixels.unmap();
    fullPixels.unmap();
    cachePixels.unmap();
    ++state.uiCacheVerified;
    if (compositeDiffering > 0)
    {
        ++state.uiCompositeVerifyFailures;
        std::fprintf(stderr, "[UIDemo] verify-ui-cache: frame %u: the composite (no clear before it) differs from the cache in %llu pixels\n",
                     state.frameNumber, static_cast<unsigned long long>(compositeDiffering));
    }
    if (differing > 0)
    {
        ++state.uiCacheVerifyFailures;
        std::fprintf(stderr, "[UIDemo] verify-ui-cache: frame %u: %llu pixels differ from drawing everything (x %u..%u, y %u..%u)\n", state.frameNumber,
                     static_cast<unsigned long long>(differing), minX, maxX, minY, maxY);
    }
}

static void captureScreenshotIfRequested(AppState& state, const NoxUI_NoxRHIDrawData& drawData, nri::Extent2D extent)
{
#ifdef NOXUI_HAS_STB
    if (state.screenshotPath.empty() || state.api == NRI_GRAPHICS_API_NONE)
        return;

    // Align width down to multiple of 64 pixels (256 bytes/row) for D3D12 copyToBuffer pitch alignment
    const uint32_t capW = (extent.width >= 64u) ? (extent.width & ~63u) : extent.width;
    const uint32_t capH = extent.height;
    if (capW == 0 || capH == 0)
        return;

    state.device.waitIdle();

    nri::Texture offscreen = state.device.createTexture({
        .width = capW,
        .height = capH,
        .arrayLayers = 1,
        .mipLevels = 1,
        .sampleCount = 1,
        .usage = NRI_TEXTURE_USAGE_COLOR_ATTACHMENT,
        .format = NRI_FORMAT_SURFACE
    });

    const uint64_t readbackBytes = static_cast<uint64_t>(capW) * static_cast<uint64_t>(capH) * 4ull;
    nri::Buffer readback = state.device.createBuffer({
        .size = readbackBytes,
        .usage = NRI_BUFFER_USAGE_READBACK
    });

    nri::CommandAllocator alloc = state.device.createCommandAllocator(NRI_COMMAND_BUFFER_RESET_WITH_ALLOCATOR, NRI_QUEUE_GRAPHICS);
    nri::CommandBuffer cmd = alloc.allocateCommandBuffer(1);

    cmd.begin(0, true);
    NoxUI_ImplNoxRHI_CopyData(cmd, drawData);

    const nri::RenderAttachDesc colorAttach{
        .attachment = offscreen.handle(),
        .loadOp = NRI_LOAD_OP_CLEAR,
        .storeOp = NRI_STORE_OP_STORE,
        .clearColor = { state.clearColor[0], state.clearColor[1], state.clearColor[2], 1.0f }
    };
    const nri::RenderDesc renderDesc{
        .renderArea = { capW, capH },
        .colorAttachments = { colorAttach },
        .isSwapchainPass = false
    };
    cmd.beginRendering(renderDesc);
    NoxUI_ImplNoxRHI_RenderDrawData(cmd, drawData);
    cmd.endRendering();

    cmd.executionBarrier();
    offscreen.copyToBuffer(cmd.handle(), readback.handle(), 0, 0, capW, capH);
    cmd.end(0);

    state.device.submitAndWait(cmd, 0);

    const auto* rawPixels = static_cast<const uint8_t*>(readback.map(0, readbackBytes));
    std::vector<uint8_t> rgba(static_cast<size_t>(readbackBytes));
    std::memcpy(rgba.data(), rawPixels, rgba.size());
    readback.unmap();

    if (state.device.isSurfaceFormatBGRA())
    {
        for (size_t i = 0; i + 3 < rgba.size(); i += 4)
            std::swap(rgba[i + 0], rgba[i + 2]);
    }

    std::filesystem::path outPath(state.screenshotPath);
    if (outPath.has_parent_path())
    {
        std::error_code ec;
        std::filesystem::create_directories(outPath.parent_path(), ec);
    }
    if (stbi_write_png(outPath.string().c_str(), static_cast<int>(capW), static_cast<int>(capH), 4, rgba.data(), static_cast<int>(capW * 4)))
        std::printf("[UIDemo] Wrote screenshot (%ux%u): %s\n", capW, capH, outPath.string().c_str());
    else
        std::fprintf(stderr, "[UIDemo] Failed to write screenshot: %s\n", outPath.string().c_str());
#else
    (void)state;
    (void)drawData;
    (void)extent;
#endif
}

SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv)
{
    auto state = std::make_unique<AppState>();
    for (int i = 1; i < argc; ++i)
        state->commandLine += std::string(" ") + argv[i];
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
            state->maxFrames = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc)
            state->screenshotPath = argv[++i];
        else if (std::strcmp(argv[i], "--resize-test") == 0)
            state->resizeTest = true;
        else if (std::strcmp(argv[i], "--minimize-test") == 0)
            state->minimizeTest = true;
        else if (std::strcmp(argv[i], "--tab-cycle-test") == 0)
            state->tabCycleTest = true;
        else if (std::strcmp(argv[i], "--vsync") == 0)
            state->vsync = true;
        else if (std::strcmp(argv[i], "--tearing") == 0)
            state->tearing = true;
        else if (std::strcmp(argv[i], "--fullscreen") == 0)
            state->fullscreen = true;
        else if (std::strcmp(argv[i], "--vk") == 0 || std::strcmp(argv[i], "--vulkan") == 0)
            state->api = NRI_GRAPHICS_API_VULKAN;
        else if (std::strcmp(argv[i], "--dx12") == 0 || std::strcmp(argv[i], "--d3d12") == 0)
            state->api = NRI_GRAPHICS_API_D3D12;
        else if (std::strcmp(argv[i], "--metal") == 0 || std::strcmp(argv[i], "--mtl") == 0)
            state->api = NRI_GRAPHICS_API_METAL;
        else if (std::strcmp(argv[i], "--tab") == 0 && i + 1 < argc)
            state->startTab = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--panel") == 0 && i + 1 < argc)
            state->startPanel = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--trace-ui-changes") == 0)
        {
            state->traceUiChanges = true;
            if (i + 1 < argc && argv[i + 1][0] != '-')
            {
                g_traceFile = std::fopen(argv[++i], "w");
                if (!g_traceFile)
                    std::fprintf(stderr, "[UIDemo] cannot write %s; the trace goes to the console\n", argv[i]);
                else
                    std::printf("[UIDemo] UI trace: %s\n", std::filesystem::absolute(argv[i]).string().c_str());
            }
        }
        else if (std::strcmp(argv[i], "--no-ui-cache") == 0)
            state->uiCacheEnabled = false;
        else if (std::strcmp(argv[i], "--no-partial") == 0)
            state->partialFrames = false;
        else if (std::strcmp(argv[i], "--no-partial-redraw") == 0)
            state->partialRedraw = false;
        else if (std::strcmp(argv[i], "--verify-ui-cache") == 0)
            state->verifyCache = true;
        else if (std::strcmp(argv[i], "--fixed-clock") == 0)
            state->fixedClock = true;
        else if (std::strcmp(argv[i], "--no-viewports") == 0)
            state->enableViewports = false;
    }

    if (state->fixedClock)
    {
        static const AppState* s_ClockState = nullptr;
        s_ClockState = state.get();
        NoxUI::SetTimeSource([]() { return s_ClockState->fixedClockMs; });
    }

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    SDL_WindowFlags winFlags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (state->fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
#ifdef __APPLE__
    if (state->api == NRI_GRAPHICS_API_METAL)
        winFlags |= SDL_WINDOW_METAL;
#endif
    state->window = SDL_CreateWindow("NoxUI Demo Gallery (NoxRHI Backend)", state->width, state->height, winFlags);
    if (!state->window)
    {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_GetWindowSizeInPixels(state->window, &state->width, &state->height);

    try
    {
#ifndef NDEBUG
        constexpr bool kEnableValidation = true;
#else
        constexpr bool kEnableValidation = false;
#endif
        nri::DeviceDesc devDesc{};
        devDesc.api = state->api;
        devDesc.window = getWindowHandle(state->window, state->api
#ifdef __APPLE__
            , &state->metalView
#endif
        );
        devDesc.enableValidation = kEnableValidation;
        devDesc.shaderCacheDir = "shader_cache_uidemo";
        devDesc.logCallback = onNriLog;

        state->device = nri::createDevice(devDesc);
        state->swapchain = nri::createSwapchain(state->device, {
            .width = static_cast<uint32_t>(state->width),
            .height = static_cast<uint32_t>(state->height),
            .vsync = state->vsync,
            .allowTearing = state->tearing
        });

        state->resourceHeap = state->device.createDescriptorHeap({
            .type = NRI_DESCRIPTOR_HEAP_RESOURCE,
            .maxBufferDescriptors = 128,
            .maxImageDescriptors = 256
        });

        nri::SamplerDesc defaultSampler{};
        defaultSampler.magFilter = NRI_FILTER_LINEAR;
        defaultSampler.minFilter = NRI_FILTER_LINEAR;
        defaultSampler.addressModeU = NRI_SAMPLER_ADDRESS_CLAMP_TO_EDGE;
        defaultSampler.addressModeV = NRI_SAMPLER_ADDRESS_CLAMP_TO_EDGE;
        defaultSampler.addressModeW = NRI_SAMPLER_ADDRESS_CLAMP_TO_EDGE;
        defaultSampler.maxLod = 1000.0f;
        state->samplerHeap = state->device.createDescriptorHeap({
            .type = NRI_DESCRIPTOR_HEAP_SAMPLER,
            .maxSamplerDescriptors = 8,
            .samplers = { defaultSampler }
        });

        state->gpuProfiler = nri::createGpuProfiler(state->device, kFramesInFlight);
        state->profilerState.profiler = &state->gpuProfiler;

        nri::RGProfilerHooks hooks{};
        hooks.UserData = &state->profilerState;
        hooks.BeginGpuFrame = &profilerBeginFrame;
        hooks.RecordGpuFrameBegin = &profilerRecordFrameBegin;
        hooks.RecordGpuFrameEnd = &profilerRecordFrameEnd;
        hooks.BeginGpuZone = &profilerBeginGpuZone;
        hooks.EndGpuZone = &profilerEndGpuZone;

        state->renderGraph.SetLogCallback(onRgLog);
        state->renderGraph.SetValidationEnabled(kEnableValidation);
        state->renderGraph.SetProfilerHooks(hooks);
        state->renderGraph.Initialize(state->device, state->resourceHeap, kFramesInFlight);

        initNoxUI(*state);
        state->lastFrameTime = std::chrono::steady_clock::now();
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "[UIDemo] Init Exception: %s\n", e.what());
        state->failed = true;
        *appstate = state.release();
        return SDL_APP_FAILURE;
    }

    *appstate = state.release();
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event)
{
    auto* state = static_cast<AppState*>(appstate);
    if (state->uiInitialized)
        NoxUI_ImplSDL3_ProcessEvent(event, state->uiContext, state->viewportManager.get());

    if (event->type == SDL_EVENT_QUIT)
        return SDL_APP_SUCCESS;
    if (event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
        event->window.windowID == SDL_GetWindowID(state->window))
        return SDL_APP_SUCCESS;
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.key == SDLK_F11 && !event->key.repeat &&
        event->key.windowID == SDL_GetWindowID(state->window))
    {
        // (borderless fullscreen and back; the resize events that follow recreate the swapchain)
        state->fullscreen = !state->fullscreen;
        SDL_SetWindowFullscreen(state->window, state->fullscreen);
    }
    if ((event->type == SDL_EVENT_WINDOW_RESIZED || event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || event->type == SDL_EVENT_WINDOW_RESTORED) &&
        event->window.windowID == SDL_GetWindowID(state->window))
    {
        SDL_GetWindowSizeInPixels(state->window, &state->width, &state->height);
        state->needsResize = true;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* appstate)
{
    auto* state = static_cast<AppState*>(appstate);
    if (state->maxFrames >= 0 && static_cast<int>(state->frameNumber) >= state->maxFrames)
        return g_validationErrors > 0 ? SDL_APP_FAILURE : SDL_APP_SUCCESS;

    try
    {
        ++state->tickNumber;
        if (state->minimizeTest)
        {
            if (state->tickNumber == 3)
                SDL_MinimizeWindow(state->window);
            else if (state->tickNumber == 6)
            {
                SDL_RestoreWindow(state->window);
                SDL_GetWindowSizeInPixels(state->window, &state->width, &state->height);
                state->needsResize = true;
            }
        }

        const auto now = std::chrono::steady_clock::now();
        const double dtMs = std::chrono::duration<double, std::milli>(now - state->lastFrameTime).count();
        float dtSec = static_cast<float>(std::clamp(dtMs / 1000.0, 0.0001, 0.1));
        if (state->fixedClock)
        {
            // (a frame of 1/60 s, whatever it took: the animated values come out the same every run)
            dtSec = 1.0f / 60.0f;
            state->fixedClockMs = static_cast<uint64_t>(state->frameNumber) * 1000ull / 60ull;
        }
        state->lastFrameTime = now;
        if (state->frameNumber > 0)
        {
            state->cpuHistoryMs[state->metricIndex] = dtMs;
            state->gpuHistoryMs[state->metricIndex] = state->profilerState.lastGpuFrameMs;
            state->uiHistoryMs[state->metricIndex] = state->lastUiMs;
            state->metricIndex = (state->metricIndex + 1) % kMetricWindow;
            state->metricCount = std::min(state->metricCount + 1, kMetricWindow);
        }

        double cpuAvgMs = 0.0;
        double gpuAvgMs = 0.0;
        double uiAvgMs = 0.0;
        if (state->metricCount > 0)
        {
            for (size_t i = 0; i < state->metricCount; ++i)
            {
                cpuAvgMs += state->cpuHistoryMs[i];
                gpuAvgMs += state->gpuHistoryMs[i];
                uiAvgMs += state->uiHistoryMs[i];
            }
            cpuAvgMs /= static_cast<double>(state->metricCount);
            gpuAvgMs /= static_cast<double>(state->metricCount);
            uiAvgMs /= static_cast<double>(state->metricCount);
        }
        const double fps = cpuAvgMs > 0.001 ? 1000.0 / cpuAvgMs : 0.0;

        if (state->resizeTest && state->frameNumber == 4)
        {
            SDL_SetWindowSize(state->window, 1152, 720);
            SDL_GetWindowSizeInPixels(state->window, &state->width, &state->height);
            state->needsResize = true;
        }
        if (state->tabCycleTest)
        {
            auto selectTab = [&](const char* want)
            {
                std::vector<NoxUI::UIElement*> open{ state->dockSpace.get() };
                while (!open.empty())
                {
                    NoxUI::UIElement* element = open.back();
                    open.pop_back();
                    if (auto* tabs = dynamic_cast<NoxUI::UITabPanel*>(element))
                        for (size_t i = 0; i < tabs->GetTabCount(); ++i)
                            if (tabs->GetTabTitle(i) == want)
                                tabs->SetActiveTab(i);
                    for (const auto& ch : element->GetChildren())
                        open.push_back(ch.get());
                }
                state->uiContext.RequestRedraw();
            };
            if (state->frameNumber == 5)
                selectTab("Modern UI & MVVM");
            else if (state->frameNumber == 10)
                selectTab("UI Studio");
            else if (state->frameNumber == 14)
            {
#ifdef NOXUI_DEMO_HAS_STUDIO
                if (state->studio)
                    state->studio->LoadTemplate(2);
#endif
                state->uiContext.RequestRedraw();
            }
            else if (state->frameNumber == 18)
            {
                SDL_SetWindowSize(state->window, 1216, 720);
                SDL_GetWindowSizeInPixels(state->window, &state->width, &state->height);
                state->needsResize = true;
            }
            else if (state->frameNumber == 22)
                selectTab("NoxUI Component Gallery");
            else if (state->frameNumber == 26)
                selectTab("UI Studio");
        }

        const bool minimized = (SDL_GetWindowFlags(state->window) & SDL_WINDOW_MINIMIZED) != 0;
        if (minimized || state->width <= 0 || state->height <= 0)
        {
            state->lastFrameTime = std::chrono::steady_clock::now();
            SDL_Delay(16);
            return SDL_APP_CONTINUE;
        }

        if (state->needsResize)
        {
            state->device.waitIdle();
            state->renderGraph.ReleaseResources();
            state->swapchain.reset();
            state->swapchain = nri::createSwapchain(state->device, {
                .width = static_cast<uint32_t>(state->width),
                .height = static_cast<uint32_t>(state->height),
                .vsync = state->vsync,
                .allowTearing = state->tearing
            });
            state->needsResize = false;
        }

        using PhaseClock = std::chrono::steady_clock;
        const auto msSince = [](PhaseClock::time_point t) { return std::chrono::duration<double, std::milli>(PhaseClock::now() - t).count(); };
        const auto acquireStart = PhaseClock::now();
        state->device.beginFrame(state->frameNumber);

        const uint32_t frameSlot = state->frameNumber % kFramesInFlight;
        uint32_t imageIndex = 0;
        if (state->swapchain.acquireNextImage(frameSlot, imageIndex) == NRI_FRAME_RESULT_RESIZE_REQUIRED)
        {
            state->needsResize = true;
            return SDL_APP_CONTINUE;
        }
        const double acquireMs = msSince(acquireStart);

        const nri::Extent2D extent = state->swapchain.getExtent();
        if (extent.width == 0 || extent.height == 0)
        {
            state->needsResize = true;
            SDL_Delay(16);
            return SDL_APP_CONTINUE;
        }

        // Update telemetry labels (four times a second: readable, and the frames between can be idle)
        const auto telemetryNow = std::chrono::steady_clock::now();
        const bool telemetryDue = std::chrono::duration<double>(telemetryNow - state->lastTelemetry).count() >= 0.25;
        if (telemetryDue)
        {
            state->lastTelemetry = telemetryNow;
            const auto average = [](double& sum, uint32_t& count, double& shown)
            {
                if (count > 0)
                    shown = sum / count;
                sum = 0.0;
                count = 0;
            };
            average(state->uiDrawnSum, state->uiDrawnCount, state->shownUiDrawn);
            average(state->uiIdleSum, state->uiIdleCount, state->shownUiIdle);
            average(state->gpuRedrawSum, state->gpuRedrawCount, state->shownGpuRedraw);
            average(state->gpuCompositeSum, state->gpuCompositeCount, state->shownGpuComposite);
        }
        if (state->telemetryFpsLabel && telemetryDue)
        {
            char buf[96]{};
            // (the frame time is one frame to the next -- waiting for the GPU and the swapchain included; the UI's CPU work is
            // UpdateAndRender alone)
            const uint64_t frames = std::max<uint64_t>(state->frameNumber, 1);
            (void)uiAvgMs;
            std::snprintf(buf, sizeof(buf), "FPS: %.0f (frame %.2f ms) | UI CPU: drawn %.3f ms, idle %.3f ms | idle %.0f%%", fps, cpuAvgMs,
                          state->shownUiDrawn, state->shownUiIdle,
                          100.0 * static_cast<double>(state->uiContext.GetSkippedFrameCount()) / static_cast<double>(frames));
            state->telemetryFpsLabel->Text = buf;
        }
        if (state->telemetryGpuLabel && telemetryDue)
        {
            char buf[128]{};
            const uint64_t frames = std::max<uint64_t>(state->frameNumber, 1);
            (void)gpuAvgMs;
            std::snprintf(buf, sizeof(buf), "GPU: UI redraw %.3f ms, composite only %.3f ms | UI redrawn %.0f%% of frames", state->shownGpuRedraw,
                          state->shownGpuComposite, 100.0 * static_cast<double>(state->uiCacheRedraws) / static_cast<double>(frames));
            state->telemetryGpuLabel->Text = buf;
        }

        NoxUI_ImplSDL3_NewFrame(state->uiContext, state->viewportManager.get());
        const auto uiStart = std::chrono::steady_clock::now();
        state->uiContext.UpdateAndRender(
            state->uiDrawList,
            { static_cast<float>(extent.width), static_cast<float>(extent.height) },
            dtSec);
        state->lastUiMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - uiStart).count();
        if (state->uiContext.WasLastFrameSkipped())
        {
            state->uiIdleSum += state->lastUiMs;
            state->runUiIdleMs += state->lastUiMs;
            ++state->runUiIdleCount;
            ++state->uiIdleCount;
        }
        else
        {
            state->uiDrawnSum += state->lastUiMs;
            state->runUiDrawnMs += state->lastUiMs;
            ++state->runUiDrawnCount;
            ++state->uiDrawnCount;
            state->partialMeasured += state->uiContext.GetLastMeasuredCount();
            state->partialPainted += state->uiContext.GetLastPaintedCount();
            state->partialCopied += state->uiContext.GetLastReplayedCount();
        }

        if (state->telemetryPrimsLabel && telemetryDue) // (four times a second, as the other telemetry: text that changes is a drawn frame)
        {
            char buf[160]{};
            // (the last drawn frame: elements measured and painted again, and elements copied from the frame before with what is
            // inside them -- UIContext::SetLayoutCache / SetPaintCache; --no-partial: everything every drawn frame)
            std::snprintf(buf, sizeof(buf), "UI Primitives: %zu  |  Clips: %zu  |  drawn frame: %u measured, %u painted, %u copied",
                          state->uiDrawList.GetPrimitives().size(), state->uiDrawList.GetClipRects().size(),
                          state->uiContext.GetLastMeasuredCount(), state->uiContext.GetLastPaintedCount(),
                          state->uiContext.GetLastReplayedCount());
            state->telemetryPrimsLabel->Text = buf;
        }

        const NoxUI_NoxRHIDrawData mainDrawData = NoxUI_ImplNoxRHI_PrepareDrawData(state->uiDrawList, frameSlot);

        // The UI's own texture (UI cache): the swapchain's format and size; made again when the size changes.
        const bool useUiCache = state->uiCacheEnabled && state->api != NRI_GRAPHICS_API_NONE;
        if (useUiCache && (!state->uiCache.handle() || state->uiCacheExtent.width != extent.width || state->uiCacheExtent.height != extent.height))
        {
            state->device.waitIdle(); // (the old texture may still be read by a frame in flight)
            if (state->uiCache.handle())
            {
                // Vulkan's TextureVK::~TextureVK() automatically unregisters its descriptor slot when NoxRHI's
                // deferred deletion queue destroys the old texture on a later frame. Calling unregisterTexture()
                // manually here on Vulkan frees the slot early so the new uiCache reclaims it, and then the
                // deferred ~TextureVK() frees the live slot again (causing subsequent textures to collide with
                // uiCache). D3D12's TextureD3D12 destructor does not unregister slots, so D3D12 unregisters here.
                if (state->api == NRI_GRAPHICS_API_D3D12 || state->api == NRI_GRAPHICS_API_METAL)
                    state->resourceHeap.unregisterTexture(state->uiCacheSlot);
                state->uiCache.reset();
            }
            state->uiCache = state->device.createTexture({
                .width = extent.width,
                .height = extent.height,
                .arrayLayers = 1,
                .mipLevels = 1,
                .sampleCount = 1,
                .usage = NRI_TEXTURE_USAGE_COLOR_ATTACHMENT, // (sampled too: Vulkan adds eSampled, D3D12 render targets allow shader reads)
                .format = NRI_FORMAT_SURFACE
            });
            state->resourceHeap.registerTexture(state->uiCache, NRI_TEXTURE_USAGE_SHADER_RESOURCE);
            state->uiCacheSlot = state->uiCache.getDescriptorSlot();
            state->uiCacheExtent = extent;
            state->uiCacheValid = false;
        }
        // Redrawn when the draw list or the clear colour changed (an idle UpdateAndRender keeps the list's revision).
        const bool redrawUi = !useUiCache || !state->uiCacheValid || state->uiDrawList.GetRevision() != state->uiCacheRevision ||
                              state->clearColor != state->uiCacheClear;
        if (redrawUi)
            ++state->uiCacheRedraws;
        // Partial: the texture shows the list the UI context compares this frame with (GetDirtyBaseRevision), cleared to the same
        // colour -- only the rects it changed are cleared and drawn again (--no-partial-redraw: all of it).
        const bool partialUi = redrawUi && useUiCache && state->partialRedraw && state->uiCacheValid && state->clearColor == state->uiCacheClear &&
                               !state->uiContext.IsDirtyFull() && state->uiContext.GetDirtyBaseRevision() == state->uiCacheRevision;
        const std::vector<NoxUI::UIRect> dirtyRects = partialUi ? state->uiContext.GetDirtyRects() : std::vector<NoxUI::UIRect>{};
        state->verifyCacheThisFrame = partialUi && state->verifyCache;
        if (partialUi)
        {
            ++state->uiPartialRedraws;
            for (const NoxUI::UIRect& r : dirtyRects)
                state->uiPartialArea += static_cast<double>(r.Width()) * r.Height() / (static_cast<double>(extent.width) * extent.height);
        }

        state->renderGraph.Reset({ state->frameNumber, extent, extent });

        if (redrawUi)
        {
            state->renderGraph.AddPass("NoxUIUpload", nri::RGPassFlags::NeverCull,
                [](nri::RGBuilder&) {},
                [mainDrawData](nri::RGPassContext& ctx)
                {
                    NoxUI_ImplNoxRHI_CopyData(ctx.Cmd(), mainDrawData);
                });
        }

        if (!useUiCache)
        {
            state->renderGraph.AddPass("NoxUIOverlay", nri::RGPassFlags::Raster,
                [&](nri::RGBuilder& b)
                {
                    b.SwapchainTarget(state->swapchain, imageIndex, NRI_LOAD_OP_CLEAR, NRI_STORE_OP_STORE,
                                      { state->clearColor[0], state->clearColor[1], state->clearColor[2], 1.0f });
                    b.SetRenderArea(extent, nri::RGViewport::None);
                },
                [mainDrawData](nri::RGPassContext& ctx)
                {
                    NoxUI_ImplNoxRHI_RenderDrawData(ctx.Cmd(), mainDrawData);
                });
        }
        else
        {
            const nri::RGTexture cache = state->renderGraph.ImportTexture("NoxUICache", state->uiCache);
            if (redrawUi)
            {
                // Over an opaque clear the UI pipeline's alpha (src + dst * (1 - src)) stays 1: the texture is opaque, and the
                // quad below copies it to the swapchain as it would have been drawn there.
                const std::array<float, 4> clear{ state->clearColor[0], state->clearColor[1], state->clearColor[2], 1.0f };
                state->renderGraph.AddPass("NoxUIToCache", nri::RGPassFlags::Raster,
                    [&](nri::RGBuilder& b)
                    {
                        b.ColorTarget(cache, partialUi ? NRI_LOAD_OP_LOAD : NRI_LOAD_OP_CLEAR, NRI_STORE_OP_STORE,
                                      { clear[0], clear[1], clear[2], clear[3] });
                        b.SetRenderArea(extent, nri::RGViewport::None);
                    },
                    [mainDrawData, partialUi, dirtyRects, clear](nri::RGPassContext& ctx)
                    {
                        if (partialUi)
                            NoxUI_ImplNoxRHI_RenderDrawDataRects(ctx.Cmd(), mainDrawData, dirtyRects.data(), static_cast<uint32_t>(dirtyRects.size()),
                                                                 clear.data());
                        else
                            NoxUI_ImplNoxRHI_RenderDrawData(ctx.Cmd(), mainDrawData);
                    });
                state->uiCacheRevision = state->uiDrawList.GetRevision();
                state->uiCacheClear = state->clearColor;
                state->uiCacheValid = true;
            }

            // The texture on the swapchain: one textured quad over the whole target, through the same pipeline. The quad reaches 2
            // pixels past every edge (its UVs as far past 0 and 1, so each pixel samples the same texel): every pixel of the target is
            // deep inside it, where its edge mask is 1 -- the opaque texture covers every pixel exactly, and the target needs no clear.
            // (Clearing a D3D12 back buffer writes all of it -- it has no optimized clear value -- and the quad wrote it again.)
            const glm::vec2 size{ static_cast<float>(extent.width), static_cast<float>(extent.height) };
            constexpr float kOverscan = 2.0f;
            state->uiCompositeList.Clear(size);
            state->uiCompositeList.AddTexturedQuad(glm::vec2(-kOverscan), size + kOverscan, static_cast<NoxUI::UITextureID>(state->uiCacheSlot),
                                                   glm::vec2(-kOverscan) / size, glm::vec2(1.0f) + glm::vec2(kOverscan) / size);
            constexpr uint32_t kCompositeViewportSlot = 0x7FFFFFFFu; // (its own geometry buffers in the backend)
            const NoxUI_NoxRHIDrawData compositeData = NoxUI_ImplNoxRHI_PrepareDrawData(state->uiCompositeList, frameSlot, kCompositeViewportSlot);
            state->lastCompositeData = compositeData;
            state->renderGraph.AddPass("NoxUICompositeUpload", nri::RGPassFlags::NeverCull,
                [](nri::RGBuilder&) {},
                [compositeData](nri::RGPassContext& ctx)
                {
                    NoxUI_ImplNoxRHI_CopyData(ctx.Cmd(), compositeData);
                });
            state->renderGraph.AddPass("NoxUIComposite", nri::RGPassFlags::Raster,
                [&](nri::RGBuilder& b)
                {
                    b.Read(cache, nri::RGTextureAccess::Sampled);
                    b.SwapchainTarget(state->swapchain, imageIndex, NRI_LOAD_OP_DONT_CARE, NRI_STORE_OP_STORE, {}); // (the quad covers it)
                    b.SetRenderArea(extent, nri::RGViewport::None);
                },
                [compositeData](nri::RGPassContext& ctx)
                {
                    NoxUI_ImplNoxRHI_RenderDrawData(ctx.Cmd(), compositeData);
                });
        }

        state->renderGraph.Compile();
        const auto submissions = state->renderGraph.Execute(frameSlot);
        // (Execute read back the GPU time of the frame that last ran in this slot: filed under what that frame did)
        if (state->slotUsed[frameSlot] && state->profilerState.lastGpuFrameMs > 0.0)
        {
            if (state->slotRedrewUi[frameSlot])
            {
                state->gpuRedrawSum += state->profilerState.lastGpuFrameMs;
                state->runGpuRedrawMs += state->profilerState.lastGpuFrameMs;
                ++state->runGpuRedrawCount;
                ++state->gpuRedrawCount;
            }
            else
            {
                state->gpuCompositeSum += state->profilerState.lastGpuFrameMs;
                state->runGpuCompositeMs += state->profilerState.lastGpuFrameMs;
                ++state->runGpuCompositeCount;
                ++state->gpuCompositeCount;
            }
        }
        state->slotRedrewUi[frameSlot] = redrawUi;
        state->slotUsed[frameSlot] = true;
        const auto submitStart = PhaseClock::now();
        for (size_t s = 0; s < submissions.size(); ++s)
        {
            const auto& sub = submissions[s];
            if (s + 1 == submissions.size())
                state->device.submitCommandBuffers(sub.CommandBuffers, state->swapchain.handle(), frameSlot, imageIndex, sub.Waits);
            else
                state->device.submit(sub.Queue, sub.CommandBuffers, sub.Waits, sub.Signals);
        }

        const double submitMs = msSince(submitStart);

        const auto viewportsStart = PhaseClock::now();
        if (state->viewportManager)
            state->viewportManager->UpdateAndRender(dtSec);
        const double viewportsMs = msSince(viewportsStart);

        const auto presentStart = PhaseClock::now();
        if (state->swapchain.present(frameSlot, imageIndex) == NRI_FRAME_RESULT_RESIZE_REQUIRED)
            state->needsResize = true;
        state->cpuAcquireMs += acquireMs;
        state->cpuSubmitMs += submitMs;
        state->cpuViewportsMs += viewportsMs;
        state->cpuPresentMs += msSince(presentStart);
        ++state->cpuTimedFrames;

        ++state->frameNumber;

        if (state->verifyCacheThisFrame)
            verifyUiCache(*state, mainDrawData, state->lastCompositeData, extent);

        if (!state->screenshotPath.empty() &&
            ((state->maxFrames > 0 && static_cast<int>(state->frameNumber) == state->maxFrames) ||
             (state->maxFrames < 0 && state->frameNumber == 3)))
        {
            captureScreenshotIfRequested(*state, mainDrawData, extent);
        }
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "[UIDemo] Exception: %s\n", e.what());
        state->failed = true;
        return SDL_APP_FAILURE;
    }

    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* appstate, SDL_AppResult result)
{
    auto* state = static_cast<AppState*>(appstate);
    if (state)
    {
        if (state->device.handle())
        {
            state->device.waitIdle();
            state->renderGraph.ReleaseResources();
        }
        shutdownNoxUI(*state);
        state->uiCache.reset();
        state->gpuProfiler.reset();
        state->samplerHeap.reset();
        state->resourceHeap.reset();
        state->swapchain.reset();
        state->device.reset();
#ifdef __APPLE__
        if (state->metalView)
            SDL_Metal_DestroyView(state->metalView);
#endif
        if (state->window)
            SDL_DestroyWindow(state->window);

        // The summary: everything the telemetry showed, over the whole run, and what the run did -- printed and written to
        // UIDemo-summary.txt in the working directory (one file to send instead of numbers typed off the screen).
        std::string summary;
        const auto line = [&summary](const char* format, auto... args)
        {
            char buf[512];
            if constexpr (sizeof...(args) == 0)
                std::snprintf(buf, sizeof(buf), "%s", format);
            else
                std::snprintf(buf, sizeof(buf), format, args...);
            summary += "[UIDemo] ";
            summary += buf;
            summary += "\n";
        };
        const auto average = [](double sum, uint64_t count) { return count ? sum / static_cast<double>(count) : 0.0; };
        const uint64_t frames = std::max<uint64_t>(state->frameNumber, 1);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - state->runStart).count();
        const char* api = state->api == NRI_GRAPHICS_API_VULKAN ? "Vulkan"
                        : state->api == NRI_GRAPHICS_API_D3D12 ? "D3D12"
                        : state->api == NRI_GRAPHICS_API_METAL ? "Metal 4"
                        : "None (no GPU)";
        line("==== summary ====");
        line("command line:%s", state->commandLine.c_str());
        line("API %s, %s %dx%d, %u frames in %.1f s (%.0f FPS, %.3f ms a frame), present: %s", api, state->fullscreen ? "borderless fullscreen" : "window", state->width, state->height, state->frameNumber,
             seconds, seconds > 0.0 ? state->frameNumber / seconds : 0.0, state->frameNumber ? 1000.0 * seconds / state->frameNumber : 0.0,
             state->vsync ? "vsync" : state->tearing ? "tearing allowed (--tearing)" : "no vsync, no tearing");
        if (state->cpuTimedFrames > 0)
            line("CPU per frame: waiting for a frame slot and the swapchain image %.3f ms, submit %.3f ms, floating viewports %.3f ms, present %.3f ms",
                 average(state->cpuAcquireMs, state->cpuTimedFrames), average(state->cpuSubmitMs, state->cpuTimedFrames),
                 average(state->cpuViewportsMs, state->cpuTimedFrames), average(state->cpuPresentMs, state->cpuTimedFrames));
        line("UI CPU (UpdateAndRender): drawn %.3f ms (%llu frames), idle %.3f ms (%llu frames) | idle %.0f%% of frames", average(state->runUiDrawnMs, state->runUiDrawnCount),
             static_cast<unsigned long long>(state->runUiDrawnCount), average(state->runUiIdleMs, state->runUiIdleCount),
             static_cast<unsigned long long>(state->runUiIdleCount), 100.0 * static_cast<double>(state->uiContext.GetSkippedFrameCount()) / frames);
        {
            const uint64_t drawn = state->frameNumber - std::min<uint64_t>(state->frameNumber, state->uiContext.GetSkippedFrameCount());
            if (drawn > 0 && state->partialFrames)
                line("drawn frames: %.1f elements measured, %.1f painted, %.1f copied from the frame before (on average)",
                     static_cast<double>(state->partialMeasured) / drawn, static_cast<double>(state->partialPainted) / drawn,
                     static_cast<double>(state->partialCopied) / drawn);
            else if (!state->partialFrames)
                line("partial frames off (--no-partial): drawn frames laid out and painted everything");
        }
        if (state->api != NRI_GRAPHICS_API_NONE)
        {
            line("GPU frame: UI redraw %.3f ms (%llu frames), composite only %.3f ms (%llu frames) | UI redrawn %.0f%% of frames%s",
                 average(state->runGpuRedrawMs, state->runGpuRedrawCount), static_cast<unsigned long long>(state->runGpuRedrawCount),
                 average(state->runGpuCompositeMs, state->runGpuCompositeCount), static_cast<unsigned long long>(state->runGpuCompositeCount),
                 100.0 * static_cast<double>(state->uiCacheRedraws) / frames, state->uiCacheEnabled ? "" : " (UI cache off: drawn every frame)");
            if (state->uiPartialRedraws > 0)
                line("UI cache: %llu of %llu redraws only redrew what changed (%.1f%% of the window on average)",
                     static_cast<unsigned long long>(state->uiPartialRedraws), static_cast<unsigned long long>(state->uiCacheRedraws),
                     100.0 * state->uiPartialArea / static_cast<double>(state->uiPartialRedraws));
            else if (!state->partialRedraw)
                line("UI cache: partial redraw off (--no-partial-redraw)");
            if (state->verifyCache)
                line("verify-ui-cache: %llu partial redraws compared with drawing everything, %llu differed; the composite (no clear) differed from "
                     "the cache in %llu%s", static_cast<unsigned long long>(state->uiCacheVerified),
                     static_cast<unsigned long long>(state->uiCacheVerifyFailures), static_cast<unsigned long long>(state->uiCompositeVerifyFailures),
                     (state->uiCacheVerifyFailures + state->uiCompositeVerifyFailures) ? " -- FAILED (the frames and pixels are above)" : "");
            const ProfilerState& ps = state->profilerState;
            if (ps.frameCount > 0)
            {
                line("GPU time per render-graph pass, in the frames it ran (frame %.3f ms on average over %llu frames):", ps.frameTotalMs / ps.frameCount,
                     static_cast<unsigned long long>(ps.frameCount));
                for (const auto& [name, total] : ps.passTotals)
                    line("  %-22s %.3f ms  (%llu frames)", name.c_str(), total.first / total.second, static_cast<unsigned long long>(total.second));
            }
        }
        {
            using Reason = NoxUI::UIContext::DrawReason;
            const auto count = [&](Reason r) { return static_cast<unsigned long long>(state->uiContext.GetDrawReasonCount(r)); };
            line("UI frames drawn because of: input / changes %llu, state changed %llu, incomplete fingerprint %llu%s%s, draw list changed %llu",
                 count(Reason::Changed), count(Reason::StateChanged), count(Reason::Incomplete), count(Reason::Incomplete) ? " -- class " : "",
                 state->uiContext.GetIncompleteClassName(), count(Reason::DrawListChanged));
        }
        if (!g_traceCounts.empty())
        {
            std::vector<std::pair<uint64_t, std::string>> top;
            for (const auto& [name, count] : g_traceCounts)
                top.emplace_back(count, name);
            std::sort(top.rbegin(), top.rend());
            line("trace: %llu frames had changes; the elements changed most often (in how many of them):", static_cast<unsigned long long>(g_traceFrames));
            for (size_t i = 0; i < std::min<size_t>(top.size(), 12); ++i)
                line("  %6llu  %s", static_cast<unsigned long long>(top[i].first), top[i].second.c_str());
        }
        if (g_traceFile)
            std::fclose(g_traceFile);
        line("validation / NRI errors: %d%s", g_validationErrors, state->failed ? " (the run failed)" : "");
        std::fputs(summary.c_str(), stdout);
        if (FILE* file = std::fopen("UIDemo-summary.txt", "w"))
        {
            std::fputs(summary.c_str(), file);
            std::fclose(file);
            std::printf("[UIDemo] summary written to %s\n", std::filesystem::absolute("UIDemo-summary.txt").string().c_str());
        }
        const bool hadFailure = state->failed || result == SDL_APP_FAILURE || g_validationErrors > 0;
        delete state;
        if (hadFailure)
        {
            std::fprintf(stderr, "[UIDemo] Failed with %d validation/NRI errors\n", g_validationErrors);
            return;
        }
    }
    std::printf("[UIDemo] Clean exit.\n");
}
