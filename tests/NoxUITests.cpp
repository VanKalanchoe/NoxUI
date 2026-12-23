#include <NoxUI/Widgets/UIVectorEdit.h>
#include <NoxUI/Widgets/UISearchPicker.h>
#include <NoxUI/Widgets/UIPickerField.h>
#include <NoxUI/Widgets/UIColorPicker.h>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include "NoxUI/Layout/UISplitter.h"
#include <fstream>
#include <string>

#include <NoxUI/NoxUI.h>

#ifdef NOXUI_HAS_FFMPEG
#include <NoxUI/Backends/noxui_video_ffmpeg.h>
#endif

#ifdef NOXUI_HAS_SDL3_TESTS
#include <NoxUI/Backends/noxui_impl_sdl3.h>
#endif

#ifdef NOXUI_HAS_EDITOR_TESTS
#include "NoxUIEditor/StudioTheme.h"
#include "NoxUIEditor/UIEditorWorkspace.h"
#endif

using namespace NoxUI;

namespace
{
    int g_Failures = 0;

    void Check(bool cond, const char* expr, int line)
    {
        if (!cond)
        {
            std::fprintf(stderr, "[FAIL] line %d: %s\n", line, expr);
            ++g_Failures;
        }
    }

    bool Near(float a, float b, float eps = 0.01f)
    {
        return std::abs(a - b) <= eps;
    }

#define CHECK(expr) Check((expr), #expr, __LINE__)

    class WrapTestBox : public UIElement
    {
    public:
        NOXUI_STATE_HASH(WrapTestBox)
        float ComputeHeightForWidth(float width) override
        {
            return width < 100.0f ? 80.0f : 30.0f;
        }
        UIVec2 ComputeDesiredSize() override { return { 120.0f, 30.0f }; }
    };

    void WrapTestBox::HashState(UIStateHasher& h) const
    {
        UIElement::HashState(h);
    }

    void TestRefAndWeakRef()
    {
        // Reassigning parent ref to its own child must not UAF.
        auto parent = CreateRef<UIElement>();
        auto child = CreateRef<UIButton>("Child");
        child->Name = "SurvivingChild";
        parent->AddChild(child);

        WeakRef<UIElement> weakParent(parent);
        WeakRef<UIButton> weakChild(child);
        child = nullptr; // parent is now the sole owner of child

        CHECK(!weakParent.Expired());
        CHECK(!weakChild.Expired());

        parent = parent->GetChildren()[0]; // triggers parent destruction while retaining child
        CHECK(weakParent.Expired());
        CHECK(weakParent.Lock() == nullptr);
        CHECK(!weakChild.Expired());

        auto lockedChild = weakChild.Lock();
        CHECK(lockedChild != nullptr);
        CHECK(lockedChild->Name == "SurvivingChild");

        // Safe RefCast
        Ref<UIElement> base = lockedChild;
        CHECK(RefCast<UIButton>(base) != nullptr);
        CHECK(RefCast<UILabel>(base) == nullptr);

        parent = nullptr;
        lockedChild = nullptr;
        base = nullptr;
        CHECK(weakChild.Expired());
        CHECK(weakChild.Lock() == nullptr);
    }

    void TestStateHasherEmptyView()
    {
        UIStateHasher h;
        h.Add(std::string_view{});
        h.Bytes(nullptr, 0);
        CHECK(h.Value() != 0);
    }

    void TestVisibleToggleMeasureCache()
    {
        UIContext ctx;
        auto theme = UITheme::CreateDefault();
        ctx.SetTheme(theme);

        // UIElement::ComputeDesiredSize calls Measure() on all children (including hidden ones),
        // exercising the Visible true -> false -> true measure cache path.
        auto root = CreateRef<UIElement>();
        auto box = CreateRef<UIElement>();
        box->WidthMode = UISizeMode::Fixed;
        box->HeightMode = UISizeMode::Fixed;
        box->FixedSize = { 100.0f, 40.0f };
        box->VAlign = UIAlignment::Start;
        root->AddChild(box);
        ctx.SetRoot(root);

        UIDrawList dl;
        ctx.UpdateAndRender(dl, { 400.0f, 300.0f }, 1.0f / 60.0f);
        CHECK(Near(box->GetDesiredSize().y, 40.0f));

        // Hide -> update -> show -> update: must NOT stay {0, 0}.
        box->Visible = false;
        ctx.UpdateAndRender(dl, { 400.0f, 300.0f }, 1.0f / 60.0f);
        CHECK(Near(box->GetDesiredSize().y, 0.0f));

        box->Visible = true;
        ctx.UpdateAndRender(dl, { 400.0f, 300.0f }, 1.0f / 60.0f);
        CHECK(Near(box->GetDesiredSize().y, 40.0f));
        CHECK(Near(box->GetBounds().Height(), 40.0f));
    }

    void TestStackBoxAndScrollViewMargins()
    {
        // StackBox vertical margin must not be double-counted.
        auto stack = CreateRef<UIStackBox>(UIOrientation::Vertical, 0.0f);
        stack->Padding = UIThickness::All(0.0f);

        auto item = CreateRef<UIElement>();
        item->WidthMode = UISizeMode::Fixed;
        item->HeightMode = UISizeMode::Fixed;
        item->FixedSize = { 100.0f, 40.0f };
        item->Margin = UIThickness::All(10.0f);
        stack->AddChild(item);

        UIElement::BeginLayoutPass();
        const UIVec2 desired = stack->Measure();
        CHECK(Near(desired.x, 120.0f));
        CHECK(Near(desired.y, 60.0f));
        CHECK(Near(stack->HeightForWidth(200.0f), 60.0f));

        stack->Arrange({ { 0.0f, 0.0f }, { 200.0f, 200.0f } });
        UIElement::EndLayoutPass();
        CHECK(Near(item->GetBounds().Min.y, 10.0f));
        CHECK(Near(item->GetBounds().Height(), 40.0f));

        // UIScrollView must not double-count or double-inset Margin.
        auto scroll = CreateRef<UIScrollView>();
        scroll->Padding = UIThickness::All(0.0f);
        auto child = CreateRef<UIElement>();
        child->WidthMode = UISizeMode::Fixed;
        child->HeightMode = UISizeMode::Fixed;
        child->FixedSize = { 100.0f, 50.0f };
        child->Margin = UIThickness::All(10.0f);
        scroll->AddChild(child);

        UIElement::BeginLayoutPass();
        const UIVec2 scrollDesired = scroll->Measure();
        CHECK(Near(scrollDesired.x, 120.0f));
        CHECK(Near(scrollDesired.y, 70.0f));
        scroll->Arrange({ { 0.0f, 0.0f }, { 200.0f, 200.0f } });
        UIElement::EndLayoutPass();

        CHECK(Near(child->GetBounds().Min.x, 10.0f));
        CHECK(Near(child->GetBounds().Min.y, 10.0f));
        CHECK(Near(child->GetBounds().Height(), 50.0f));
    }

    void TestGridBoxFixedColumnsHeightForWidth()
    {
        auto grid = CreateRef<UIGridBox>(2, 0.0f, 0.0f);
        grid->Padding = UIThickness::All(0.0f);
        grid->MinColumnWidth = 0.0f; // fixed 2 columns

        auto a = CreateRef<WrapTestBox>();
        auto b = CreateRef<WrapTestBox>();
        a->Margin = UIThickness::All(5.0f);
        grid->AddChild(a);
        grid->AddChild(b);

        UIElement::BeginLayoutPass();
        grid->Measure();
        // Total width 160 -> 80 per column (< 100) -> WrapTestBox wants height 80;
        // 'a' has 5px margin -> row height 90, 'b' has 0 margin and VAlign=Stretch -> height 90.
        grid->Arrange({ { 0.0f, 0.0f }, { 160.0f, 200.0f } });
        UIElement::EndLayoutPass();

        CHECK(Near(a->GetBounds().Height(), 80.0f));
        CHECK(Near(b->GetBounds().Height(), 90.0f));
    }

    void TestFocusAndInputBehavior()
    {
        UIContext ctx;
        ctx.SetTheme(UITheme::CreateDefault());

        int startCount = 0;
        int stopCount = 0;
        UIPlatformCallbacks cb{};
        cb.StartTextInput = [&]() { ++startCount; };
        cb.StopTextInput = [&]() { ++stopCount; };
        ctx.SetPlatformCallbacks(cb);

        auto root = CreateRef<UIStackBox>(UIOrientation::Vertical, 0.0f);
        auto focusParent = CreateRef<UIElement>();
        focusParent->Focusable = true;
        focusParent->WidthMode = UISizeMode::Fixed;
        focusParent->HeightMode = UISizeMode::Fixed;
        focusParent->FixedSize = { 120.0f, 40.0f };

        auto innerChild = CreateRef<UIElement>();
        innerChild->Focusable = false;
        innerChild->HitTestMode = UIHitTestMode::Self;
        innerChild->WidthMode = UISizeMode::Fixed;
        innerChild->HeightMode = UISizeMode::Fixed;
        innerChild->FixedSize = { 100.0f, 30.0f };
        focusParent->AddChild(innerChild);
        root->AddChild(focusParent);

        ctx.SetRoot(root);
        UIDrawList dl;
        ctx.UpdateAndRender(dl, { 400.0f, 300.0f }, 1.0f / 60.0f);

        // Clicking non-focusable child should focus its focusable parent.
        const UIVec2 clickPos = innerChild->GetBounds().Center();
        ctx.OnPointerMove(clickPos);
        ctx.OnPointerDown(clickPos, UIMouseButton::Left);
        CHECK(ctx.GetFocused() == focusParent.get());
        CHECK(startCount == 1);

        // Ctrl+Tab must NOT be hijacked for focus cycling.
        const bool ctrlTabHandled = ctx.OnKeyDown(UIKey::Tab, UIMod::Ctrl, false);
        CHECK(!ctrlTabHandled);

        // Clearing focus must invoke StopTextInput.
        ctx.SetFocus(nullptr);
        CHECK(stopCount == 1);
    }

    // A dropdown in a modal dialog (the engine's Import Model window): opening its list must not close the dialog, and picking an item
    // must take away only the list. (The list replaced the whole overlay stack: the dialog vanished on the first click.)
    void TestDropdownInsideModalKeepsModal()
    {
        UIContext ctx;
        ctx.SetTheme(UITheme::CreateDefault());
        ctx.SetRoot(CreateRef<UIStackBox>(UIOrientation::Vertical, 0.0f));
        UIDrawList dl;
        ctx.UpdateAndRender(dl, { 800.0f, 600.0f }, 1.0f / 60.0f);

        int picked = -1;
        Ref<UIDropdown> dropdown(new UIDropdown(&ctx, { "Meshes", "Voxel Model (.vox)" }, 0, [&](int index) { picked = index; }));
        auto content = CreateRef<UIStackBox>(UIOrientation::Vertical, 4.0f);
        content->AddChild(dropdown);
        UIModal::ShowCustom(ctx, "Import Model", content, { { "Cook & Import", {}, true }, { "Cancel", {}, false } }, 400.0f);
        ctx.UpdateAndRender(dl, { 800.0f, 600.0f }, 1.0f / 60.0f);
        CHECK(ctx.GetOverlayCount() == 1);
        const Ref<UIElement> dialog = ctx.GetOverlay();

        // Open the list (a click on the dropdown).
        const UIVec2 at = dropdown->GetBounds().Center();
        ctx.OnPointerMove(at);
        ctx.OnPointerDown(at, UIMouseButton::Left);
        ctx.OnPointerUp(at, UIMouseButton::Left);
        ctx.UpdateAndRender(dl, { 800.0f, 600.0f }, 1.0f / 60.0f);
        CHECK(ctx.GetOverlayCount() == 2);

        // Pick the second item (its button in the list).
        std::function<UIButton*(UIElement*)> find = [&](UIElement* element) -> UIButton*
        {
            if (auto* button = dynamic_cast<UIButton*>(element); button && button->GetText() == "Voxel Model (.vox)")
                return button;
            for (const Ref<UIElement>& child : element->GetChildren())
                if (UIButton* found = find(child.get()))
                    return found;
            return nullptr;
        };
        UIButton* item = ctx.GetOverlay() ? find(ctx.GetOverlay().get()) : nullptr;
        CHECK(item != nullptr);
        if (item)
        {
            const UIVec2 itemAt = item->GetBounds().Center();
            ctx.OnPointerMove(itemAt);
            ctx.OnPointerDown(itemAt, UIMouseButton::Left);
            ctx.OnPointerUp(itemAt, UIMouseButton::Left);
            ctx.UpdateAndRender(dl, { 800.0f, 600.0f }, 1.0f / 60.0f);
        }
        CHECK(picked == 1);
        CHECK(ctx.GetOverlayCount() == 1);
        CHECK(ctx.GetOverlay() == dialog);
        CHECK(dropdown->GetSelectedIndex() == 1);
    }

    void TestTextInputBlinkIdleHash()
    {
        auto theme = UITheme::CreateDefault();
        auto input = CreateRef<UITextInput>();
        input->SetStateFlag(UIState::Focused, true);
        input->UpdateStylesRecursive(*theme, 1.0f); // settle style transition

        UIStateHasher h1, h2;
        input->HashState(h1);
        input->UpdateStylesRecursive(*theme, 0.016f);
        input->HashState(h2);
        CHECK(h1.Value() == h2.Value()); // same blink phase -> identical hash!
    }

    void TestThemeFixes()
    {
        auto theme = UITheme::CreateDefault();

        // Variant style must not be clobbered by base :hover when variant has no :hover.
        UIStyleBox danger{};
        danger.FillColor = { 0.8f, 0.1f, 0.1f, 1.0f };
        theme->SetStyle("Button.danger", danger);
        const UIStyleBox resolved = theme->Resolve("Button", "danger", UIState::Hovered);
        CHECK(Near(resolved.FillColor.r, 0.8f));

        // Atomic LoadFromFile: invalid YAML must not corrupt existing tokens.
        theme->SetToken("CustomToken", { 0.25f, 0.5f, 0.75f, 1.0f });
        const auto tmpPath = std::filesystem::temp_directory_path() / "noxui_bad_theme_test.nstyle";
        {
            std::ofstream out(tmpPath);
            out << "tokens:\n  CustomToken: \"#ZZZZZZ\"\nstyles:\n  [broken yaml\n";
        }
        CHECK(!theme->LoadFromFile(tmpPath));
        std::filesystem::remove(tmpPath);
        const UIColor afterFail = theme->GetToken("CustomToken");
        CHECK(Near(afterFail.r, 0.25f) && Near(afterFail.g, 0.5f) && Near(afterFail.b, 0.75f));
    }

    void TestCommandListFixes()
    {
        CHECK(!UIKeyChord{ UIKey::Escape }.TypesText());
        CHECK(!UIKeyChord{ UIKey::Tab }.TypesText());
        CHECK(!UIKeyChord{ UIKey::Return }.TypesText());
        CHECK(!UIKeyChord{ UIKey::Delete }.TypesText());
        CHECK(UIKeyChord{ UIKey::A }.TypesText());
        CHECK(UIKeyChord{ UIKey::Space }.TypesText());

        UICommandList cmds;
        cmds.Add({ .Id = "view.focus", .Label = "Focus", .Scope = 1, .DefaultKey = { UIKey::F } });
        cmds.Add({ .Id = "tree.find", .Label = "Find", .Scope = 2, .DefaultKey = { UIKey::G } });

        // Binding F in scope 2 must NOT evict F in scope 1.
        const std::string evicted = cmds.Bind("tree.find", { UIKey::F });
        CHECK(evicted.empty());
        CHECK(cmds.Find("view.focus")->Key.Key == UIKey::F);
        CHECK(cmds.Find("tree.find")->Key.Key == UIKey::F);
    }

    void TestAssetPickerRows()
    {
        UIContext ctx;
        ctx.SetRoot(CreateRef<UIStackBox>(UIOrientation::Vertical, 0.f));
        UISearchPickerSettings settings;
        int count = 0;
        uint64_t chosen = 0;
        Ref<UIButton> current;
        settings.DecorateRow = [&](const Ref<UIButton>& b, uint64_t id, bool selected) -> Ref<UIElement> {
            ++count;
            CHECK(selected == (id == 2));
            if (selected) current = b;
            return b;
        };
        UISearchPicker::Show(ctx, {{0, 0}, {120, 34}}, {{"A", "", 1}, {"B", "", 2}}, 2,
            [&](uint64_t id) { chosen = id; }, settings);
        CHECK(count == 2 && current);
        if (current) current->OnClick();
        CHECK(chosen == 2);
        UIPickerField picker;
        picker.Arrange({{0, 0}, {120, 34}});
        UIPointerEvent event{};
        event.Position = {10, 10};
        event.Button = UIMouseButton::Right;
        CHECK(!picker.OnPointerUp(event));
        picker.OnContextMenu = [&](const UIRect&) { ++count; };
        CHECK(picker.OnPointerUp(event) && count == 3);
    }

    void TestMixedVectorAxis()
    {
        UIVectorEdit axes(3, {12.f, 4.f, 3.f, 0.f});
        CHECK(!axes.Axis(-1) && !axes.Axis(3));
        int changed = -1;
        axes.OnAxisChanged = [&](int i, float value) { changed = i; CHECK(value == 4.f); };
        auto* y = axes.Axis(1);
        y->Mixed = true;
        y->ResetOnPrefixClick = true;
        y->DefaultValue = 4.f;
        y->InlineStyle.Metrics = { {"prefix_width", 21}, {"prefix_edge_inset", 0} };
        auto theme = UITheme::CreateDefault();
        y->UpdateStylesRecursive(*theme, 1.f);
        y->Measure();
        y->Arrange({{0, 0}, {80, 34}});
        UIPointerEvent click{};
        click.Button = 1;
        click.Position = {10, 15};
        CHECK(y->OnPointerDown(click));
        CHECK(changed == 1 && !y->Mixed);
        CHECK(axes.GetValue().x == 12.f && axes.GetValue().z == 3.f);
    }

    void TestVectorPrefixLayout()
    {
        auto theme = UITheme::CreateDefault();
        auto drag = CreateRef<UIDragScalar>(12.0f);
        drag->Prefix = "X";
        drag->PrefixColorToken = "Accent";
        drag->MinSize.x = 0;
        drag->TrimZeros = true;
        drag->InlineStyle.Metrics = { {"prefix_width", 21}, {"prefix_edge_inset", 0}, {"prefix_gap", 4},
                                     {"value_min_width", 36}, {"value_inset", 7}, {"value_right", 1}, {"trim_integer", 1} };
        drag->UpdateStylesRecursive(*theme, 1.0f);
        drag->Measure();
        CHECK(drag->MinimumWidth() == 68.0f);
        const float shortWidth = drag->FormattedWidth();
        drag->Value = -12450.5f;
        CHECK(drag->FormattedWidth() > shortWidth);
        drag->Value = 12.f;
        drag->Arrange({ { 0, 0 }, { 80, 34 } });
        UIDrawList dl;
        dl.Clear({ 100, 50 });
        drag->PaintRecursive(dl, *theme);
        bool flush = false;
        for (const auto& prim : dl.GetPrimitives())
            flush |= prim.bounds == glm::vec4(0, 0, 21, 34);
        CHECK(flush);
    }

    void TestColorFieldSwatch()
    {
        auto theme = UITheme::CreateDefault();
        auto color = CreateRef<UIColorEdit>();
        color->SetColor({1.f, .5f, 0.f, .5f});
        color->UpdateStylesRecursive(*theme, 1.f);
        color->Measure();
        color->Arrange({{0, 0}, {240, 34}});
        UIDrawList dl;
        dl.Clear({260, 50});
        color->PaintRecursive(dl, *theme);
        const auto* field = dynamic_cast<const UIPickerField*>(color->GetChildren().back().get());
        CHECK(field && field->Tooltip.find("#FF8000") != std::string::npos);
        CHECK(field && field->Tooltip.find("50%") != std::string::npos);
        bool full = false;
        for (const auto& primitive : dl.GetPrimitives())
            full |= primitive.bounds == glm::vec4(0, 0, 240, 34);
        CHECK(full && dl.GetPrimitives().size() > 2);
        color->ShowAlpha = false;
        color->SetColor({0.f, 0.f, 0.f, 0.f});
        CHECK(field && field->Swatch.a == 1.f && field->Tooltip.find("Alpha") == std::string::npos);
        color->Arrange({{0, 0}, {72, 34}});
        dl.Clear({100, 50});
        color->PaintRecursive(dl, *theme);
        CHECK(!dl.GetPrimitives().empty() && dl.GetPrimitives().back().bounds == glm::vec4(0, 0, 72, 34));
    }

    void TestDragScalarBadFormat()
    {
        auto theme = UITheme::CreateDefault();
        auto drag = CreateRef<UIDragScalar>(3.14f);
        drag->Format = "{invalid_format";
        drag->UpdateStylesRecursive(*theme, 1.0f);
        drag->Measure();
        drag->Arrange({ { 0.0f, 0.0f }, { 120.0f, 28.0f } });
        UIDrawList dl;
        dl.Clear({ 200.0f, 100.0f });
        drag->PaintRecursive(dl, *theme);
        CHECK(!dl.GetPrimitives().empty());
    }

    void TestPartialStyleCascadeAndInlineOverrides()
    {
        auto dark = UITheme::CreateDefault();
        auto light = UITheme::CreateLight();

        // Multi-class composition: .danger + .compact + .pill
        UIStylePatch inlinePatch{};
        inlinePatch.BorderThickness = 2.5f;
        const std::vector<std::string> classes = { "danger", "compact", "pill" };
        const UIStyleBox resolved = dark->Resolve("Button", "", classes, UIState::Normal, &inlinePatch);
        const UIColor dangerColor = dark->GetToken("Danger");
        CHECK(Near(resolved.FillColor.r, dangerColor.r));
        CHECK(Near(resolved.FontSize, 14.0f));
        CHECK(Near(resolved.CornerRadius.TopLeft, 999.0f));
        CHECK(Near(resolved.BorderThickness, 2.5f));

        // Token-backed inline override dynamically follows dark vs light theme.
        UIStylePatch tokenInline{};
        tokenInline.FillToken = "$Accent";
        const UIStyleBox darkBox = dark->Resolve("Panel", "", {}, UIState::Normal, &tokenInline);
        const UIStyleBox lightBox = light->Resolve("Panel", "", {}, UIState::Normal, &tokenInline);
        CHECK(Near(darkBox.FillColor.r, dark->GetToken("Accent").r));
        CHECK(Near(lightBox.FillColor.r, light->GetToken("Accent").r));
        CHECK(!Near(darkBox.FillColor.r, lightBox.FillColor.r));
    }

    void TestVisibilityHiddenVsCollapsed()
    {
        auto theme = UITheme::CreateDefault();
        auto stack = CreateRef<UIStackBox>(UIOrientation::Vertical, 0.0f);
        stack->Padding = UIThickness::All(0.0f);

        auto hiddenBox = CreateRef<UIElement>();
        hiddenBox->WidthMode = UISizeMode::Fixed;
        hiddenBox->HeightMode = UISizeMode::Fixed;
        hiddenBox->FixedSize = { 100.0f, 40.0f };
        hiddenBox->DrawBackground = true;
        hiddenBox->HitTestMode = UIHitTestMode::Self;
        hiddenBox->Visibility = UIVisibility::Hidden;

        auto collapsedBox = CreateRef<UIElement>();
        collapsedBox->WidthMode = UISizeMode::Fixed;
        collapsedBox->HeightMode = UISizeMode::Fixed;
        collapsedBox->FixedSize = { 100.0f, 40.0f };
        collapsedBox->Visibility = UIVisibility::Collapsed;

        auto visibleBox = CreateRef<UIElement>();
        visibleBox->WidthMode = UISizeMode::Fixed;
        visibleBox->HeightMode = UISizeMode::Fixed;
        visibleBox->FixedSize = { 100.0f, 30.0f };
        visibleBox->DrawBackground = true;

        stack->AddChild(hiddenBox);
        stack->AddChild(collapsedBox);
        stack->AddChild(visibleBox);

        UIElement::BeginLayoutPass();
        const UIVec2 desired = stack->Measure();
        stack->Arrange({ { 0.0f, 0.0f }, { 200.0f, 200.0f } });
        UIElement::EndLayoutPass();

        // Hidden reserves 40px, Collapsed takes 0px, Visible takes 30px -> total 70px.
        CHECK(Near(desired.y, 70.0f));
        CHECK(Near(visibleBox->GetBounds().Min.y, 40.0f));
        // Hidden element must NOT be hit-tested or painted.
        CHECK(stack->HitTest({ 20.0f, 20.0f }) == nullptr);

        UIDrawList dl;
        dl.Clear({ 200.0f, 200.0f });
        hiddenBox->PaintRecursive(dl, *theme);
        CHECK(dl.GetPrimitives().empty());
    }

    void TestUIGridTracksAndSpans()
    {
        auto grid = CreateRef<UIGrid>(
            std::vector<UIGridLength>{ UIGridLength::Px(100.0f), UIGridLength::Star(1.0f), UIGridLength::Star(2.0f) },
            std::vector<UIGridLength>{ UIGridLength::Px(40.0f), UIGridLength::Star(1.0f) },
            0.0f, 0.0f);
        grid->Padding = UIThickness::All(0.0f);

        auto c00 = CreateRef<UIElement>(); c00->GridRow = 0; c00->GridColumn = 0;
        auto c01 = CreateRef<UIElement>(); c01->GridRow = 0; c01->GridColumn = 1; c01->GridColumnSpan = 2;
        auto c11 = CreateRef<UIElement>(); c11->GridRow = 1; c11->GridColumn = 1;
        auto c12 = CreateRef<UIElement>(); c12->GridRow = 1; c12->GridColumn = 2;
        grid->AddChild(c00);
        grid->AddChild(c01);
        grid->AddChild(c11);
        grid->AddChild(c12);

        UIElement::BeginLayoutPass();
        grid->Measure();
        // Width 400 -> col0 = 100, remaining 300 split 1:2 -> col1 = 100, col2 = 200.
        // Height 200 -> row0 = 40, row1 = 160.
        grid->Arrange({ { 0.0f, 0.0f }, { 400.0f, 200.0f } });
        UIElement::EndLayoutPass();

        CHECK(Near(c00->GetBounds().Width(), 100.0f));
        CHECK(Near(c00->GetBounds().Height(), 40.0f));
        CHECK(Near(c01->GetBounds().Min.x, 100.0f));
        CHECK(Near(c01->GetBounds().Width(), 300.0f)); // spanned col1 + col2
        CHECK(Near(c11->GetBounds().Width(), 100.0f));
        CHECK(Near(c11->GetBounds().Height(), 160.0f));
        CHECK(Near(c12->GetBounds().Min.x, 200.0f));
        CHECK(Near(c12->GetBounds().Width(), 200.0f));
    }

    void TestUIDockPanelAndCanvasAndOverlayAndSpacer()
    {
        // UIDockPanel: Top(40), Left(100), Bottom(24), Fill(center)
        auto dock = CreateRef<UIDockPanel>(true, 0.0f);
        dock->Padding = UIThickness::All(0.0f);
        auto top = CreateRef<UIElement>(); top->Dock = UIDock::Top; top->HeightMode = UISizeMode::Fixed; top->FixedSize = { 0, 40 };
        auto left = CreateRef<UIElement>(); left->Dock = UIDock::Left; left->WidthMode = UISizeMode::Fixed; left->FixedSize = { 100, 0 };
        auto bottom = CreateRef<UIElement>(); bottom->Dock = UIDock::Bottom; bottom->HeightMode = UISizeMode::Fixed; bottom->FixedSize = { 0, 24 };
        auto body = CreateRef<UIElement>();
        dock->AddChild(top);
        dock->AddChild(left);
        dock->AddChild(bottom);
        dock->AddChild(body);

        UIElement::BeginLayoutPass();
        dock->Measure();
        dock->Arrange({ { 0.0f, 0.0f }, { 500.0f, 300.0f } });
        UIElement::EndLayoutPass();

        CHECK(Near(body->GetBounds().Min.x, 100.0f));
        CHECK(Near(body->GetBounds().Min.y, 40.0f));
        CHECK(Near(body->GetBounds().Width(), 400.0f));
        CHECK(Near(body->GetBounds().Height(), 236.0f));

        // UICanvas anchor presets
        auto canvas = CreateRef<UICanvas>();
        canvas->Padding = UIThickness::All(0.0f);
        auto centered = CreateRef<UIElement>();
        centered->WidthMode = UISizeMode::Fixed; centered->HeightMode = UISizeMode::Fixed; centered->FixedSize = { 100.0f, 40.0f };
        centered->SetAnchorPreset(UIAnchorPreset::Center);

        auto br = CreateRef<UIElement>();
        br->WidthMode = UISizeMode::Fixed; br->HeightMode = UISizeMode::Fixed; br->FixedSize = { 100.0f, 40.0f };
        br->SetAnchorPreset(UIAnchorPreset::BottomRight, { 0.0f, 0.0f, 16.0f, 16.0f });

        canvas->AddChild(centered);
        canvas->AddChild(br);

        UIElement::BeginLayoutPass();
        canvas->Measure();
        canvas->Arrange({ { 0.0f, 0.0f }, { 400.0f, 300.0f } });
        UIElement::EndLayoutPass();

        CHECK(Near(centered->GetBounds().Min.x, 150.0f));
        CHECK(Near(centered->GetBounds().Min.y, 130.0f));
        CHECK(Near(br->GetBounds().Max.x, 384.0f));
        CHECK(Near(br->GetBounds().Max.y, 284.0f));

        // UIBuilder Spacer in HStack pushes trailing button to the right edge
        Ref<UIElement> leftBtn, rightBtn;
        auto row = HStack(0.0f, {
            UIWidget<UIElement>(CreateRef<UIElement>()).FixedSize(60.0f, 30.0f).RefOut(leftBtn),
            Spacer(),
            UIWidget<UIElement>(CreateRef<UIElement>()).FixedSize(80.0f, 30.0f).RefOut(rightBtn)
        }).Padding(0.0f).Get();

        UIElement::BeginLayoutPass();
        row->Measure();
        row->Arrange({ { 0.0f, 0.0f }, { 400.0f, 30.0f } });
        UIElement::EndLayoutPass();

        CHECK(Near(leftBtn->GetBounds().Min.x, 0.0f));
        CHECK(Near(rightBtn->GetBounds().Min.x, 320.0f));
        CHECK(Near(rightBtn->GetBounds().Max.x, 400.0f));
    }

    void TestOverlayStackAndFocusNavigation()
    {
        UIContext ctx;
        ctx.SetTheme(UITheme::CreateDefault());

        Ref<UIButton> btnA, btnB;
        auto root = HStack(20.0f, {
            Button("A").FixedSize(80.0f, 32.0f).RefOut(btnA),
            Button("B").FixedSize(80.0f, 32.0f).RefOut(btnB)
        }).Padding(10.0f).Get();
        ctx.SetRoot(root);

        UIDrawList dl;
        ctx.UpdateAndRender(dl, { 400.0f, 200.0f }, 1.0f / 60.0f);

        // Directional spatial focus navigation
        ctx.SetFocus(btnA.get());
        CHECK(ctx.MoveFocus(UIFocusDirection::Right));
        CHECK(ctx.GetFocused() == btnB.get());
        CHECK(ctx.MoveFocus(UIFocusDirection::Left));
        CHECK(ctx.GetFocused() == btnA.get());

        // Overlay stack: push modal, then push dropdown on top of modal
        auto modal = CreateRef<UIElement>();
        auto modalBtn = CreateRef<UIButton>("ModalOK");
        modal->AddChild(modalBtn);
        UIOverlayOptions modalOpts{};
        modalOpts.Modal = true;
        modalOpts.DismissOnOutsideClick = false;
        modalOpts.BackdropColor = { 0.0f, 0.0f, 0.0f, 0.5f };
        ctx.PushOverlay(modal, modalOpts);
        CHECK(ctx.GetOverlayCount() == 1);

        auto dropdown = CreateRef<UIElement>();
        ctx.PushOverlay(dropdown, UIOverlayOptions{});
        CHECK(ctx.GetOverlayCount() == 2);
        CHECK(ctx.GetOverlay() == dropdown);

        // Pressing Escape pops dropdown only, leaving modal intact.
        CHECK(ctx.OnKeyDown(UIKey::Escape, UIMod::None, false));
        CHECK(ctx.GetOverlayCount() == 1);
        CHECK(ctx.GetOverlay() == modal);

        // Popping modal restores focus to btnA.
        ctx.SetFocus(modalBtn.get());
        ctx.PopOverlay();
        CHECK(ctx.GetOverlayCount() == 0);
        CHECK(ctx.GetFocused() == btnA.get());
    }

    void TestRenderTransformOpacityAndTween()
    {
        UITween<float> tween(0.0f);
        tween.Start(0.0f, 100.0f, 0.5f, UIEasing::EaseOutCubic);
        CHECK(tween.IsRunning());
        const float mid = tween.Update(0.25f);
        CHECK(mid > 50.0f && mid < 100.0f); // EaseOutCubic is > 0.5 at t=0.5
        const float end = tween.Update(0.30f);
        CHECK(Near(end, 100.0f));
        CHECK(!tween.IsRunning());

        auto theme = UITheme::CreateDefault();
        auto box = CreateRef<UIElement>();
        box->DrawBackground = true;
        box->WidthMode = UISizeMode::Fixed;
        box->HeightMode = UISizeMode::Fixed;
        box->FixedSize = { 100.0f, 40.0f };
        box->Opacity = 0.5f;
        box->RenderTransform.Translate = { 25.0f, 10.0f };
        box->UpdateStylesRecursive(*theme, 1.0f);
        box->Measure();
        box->Arrange({ { 0.0f, 0.0f }, { 100.0f, 40.0f } });

        UIDrawList dl;
        dl.Clear({ 400.0f, 300.0f });
        box->PaintRecursive(dl, *theme);
        CHECK(!dl.GetPrimitives().empty());
        const UIPrimitive& p = dl.GetPrimitives().front();
        CHECK(Near(p.bounds.x, 25.0f));
        CHECK(Near(p.bounds.y, 10.0f));
        CHECK(Near(p.color0.a, 0.5f));
    }

    void TestUtf8AndTextInputEditing()
    {
        // UTF-8 decode round-trip on ASCII + 2-byte + 3-byte codepoints
        const std::string utf8 = "caf\xC3\xA9 \xE4\xB8\x96\xE7\x95\x8C"; // "café 世界"
        size_t idx = 0;
        CHECK(DecodeUtf8(utf8, idx) == 'c');
        CHECK(DecodeUtf8(utf8, idx) == 'a');
        CHECK(DecodeUtf8(utf8, idx) == 'f');
        CHECK(DecodeUtf8(utf8, idx) == 0x00E9u); // é
        CHECK(DecodeUtf8(utf8, idx) == ' ');
        CHECK(DecodeUtf8(utf8, idx) == 0x4E16u); // 世
        CHECK(DecodeUtf8(utf8, idx) == 0x754Cu); // 界
        CHECK(idx == utf8.size());

        // UITextInput UTF-8 Backspace must remove the full 3-byte character '界', not 1 byte.
        auto input = CreateRef<UITextInput>(utf8);
        input->OnKeyDown({ static_cast<int>(UIKey::Backspace), UIMod::None, false, false });
        CHECK(input->Text == "caf\xC3\xA9 \xE4\xB8\x96");

        // Shift+Left selects '世' (3 bytes) cleanly.
        input->OnKeyDown({ static_cast<int>(UIKey::Left), UIMod::Shift, false, false });
        CHECK(input->HasSelection());
        CHECK(input->GetSelectedText() == "\xE4\xB8\x96");

        // Ctrl+Left word navigation
        input->Text = "hello world test";
        input->OnKeyDown({ static_cast<int>(UIKey::End), UIMod::None, false, false });
        input->OnKeyDown({ static_cast<int>(UIKey::Left), UIMod::Ctrl | UIMod::Shift, false, false });
        CHECK(input->GetSelectedText() == "test");
    }

    void TestMarkupXmlAndNuibBinaryRoundTrip()
    {
        const char* xml = R"(
            <!-- Sample NoxUI .nui screen -->
            <DockPanel Name="RootDock" Padding="12">
                <HStack Dock="Top" Spacing="8">
                    <Label Name="TitleLbl" Text="Audio &amp; Video" FontSize="20" />
                    <Spacer />
                    <Button Name="PlayBtn" Text="Play" Classes="danger compact" />
                </HStack>
                <Grid Columns="Auto, *" Gap="10" AutoFlow="true">
                    <Label Text="Volume" />
                    <Slider Name="VolSlider" Value="0.75" Min="0" Max="1" />
                </Grid>
            </DockPanel>
        )";

        std::string err;
        Ref<UIElement> root = UIMarkup::LoadXmlString(xml, &err);
        CHECK(root != nullptr);
        if (!root)
            return;

        auto* title = UIMarkup::FindByName<UILabel>(*root, "TitleLbl");
        auto* play = UIMarkup::FindByName<UIButton>(*root, "PlayBtn");
        auto* slider = UIMarkup::FindByName<UISlider>(*root, "VolSlider");
        CHECK(title != nullptr && title->Text == "Audio & Video");
        CHECK(play != nullptr && play->GetText() == "Play" && play->StyleClasses.size() == 2 && play->StyleClasses[0] == "danger");
        CHECK(slider != nullptr && Near(slider->Value, 0.75f));

        // Cook to .nuib binary and reload
        std::vector<uint8_t> nuib;
        CHECK(UIMarkup::CookToBinary(*root, nuib));
        CHECK(!nuib.empty());

        Ref<UIElement> fromBin = UIMarkup::LoadBinary(nuib.data(), nuib.size(), &err);
        CHECK(fromBin != nullptr);
        if (fromBin)
        {
            auto* binPlay = UIMarkup::FindByName<UIButton>(*fromBin, "PlayBtn");
            auto* binSlider = UIMarkup::FindByName<UISlider>(*fromBin, "VolSlider");
            CHECK(binPlay != nullptr && binPlay->GetText() == "Play");
            CHECK(binSlider != nullptr && Near(binSlider->Value, 0.75f));
        }

        // XML save round-trip
        const std::string saved = UIMarkup::SaveXmlString(*root);
        Ref<UIElement> reloaded = UIMarkup::LoadXmlString(saved, &err);
        CHECK(reloaded != nullptr);
        CHECK(UIMarkup::FindByName<UIButton>(*reloaded, "PlayBtn") != nullptr);
    }

    void TestCssStyleParser()
    {
        auto theme = UITheme::CreateDefault();
        const char* css = R"(
            /* CSS-like .nstyle */
            @tokens {
                HeroPink: #FF3366;
            }
            Button.hero {
                fill: $HeroPink;
                corner-radius: 10;
                padding: 14 8;
            }
        )";
        CHECK(theme->LoadFromCssString(css));
        const UIStyleBox box = theme->Resolve("Button", "hero", UIState::Normal);
        CHECK(Near(box.FillColor.r, 1.0f));
        CHECK(Near(box.FillColor.g, 51.0f / 255.0f, 0.02f));
        CHECK(Near(box.CornerRadius.TopLeft, 10.0f));
        CHECK(Near(box.Padding.Left, 14.0f));
        CHECK(Near(box.Padding.Top, 8.0f));
    }

    void TestObservableBindingsAndAutoPrune()
    {
        Observable<std::string> title("Hello");
        Observable<float> volume(0.5f);

        {
            auto lbl = CreateRef<UILabel>();
            auto slider = CreateRef<UISlider>(0.0f, 0.0f, 1.0f);
            BindText(title, lbl);
            BindTwoWay(volume, slider);

            CHECK(lbl->Text == "Hello");
            CHECK(Near(slider->Value, 0.5f));

            title.Set("Updated");
            CHECK(lbl->Text == "Updated");

            // Simulate user moving slider -> updates Observable
            slider->OnChanged(0.9f);
            CHECK(Near(volume.Get(), 0.9f));
        }

        // Widgets destroyed -> next Set() auto-prunes expired WeakRef listeners without crashing.
        title.Set("AfterDestroy");
        volume.Set(0.25f);
        CHECK(title.ListenerCount() == 0);
        CHECK(volume.ListenerCount() == 0);
    }

    void TestLiveInspectorOverlay()
    {
        UIContext ctx;
        auto theme = UITheme::CreateDefault();
        ctx.SetTheme(theme);

        auto btn = CreateRef<UIButton>("InspectMe");
        btn->Name = "TargetBtn";
        btn->Margin = UIThickness::All(6.0f);
        btn->Padding = UIThickness::All(8.0f);
        ctx.SetRoot(btn);

        auto inspector = CreateRef<UIInspectorOverlay>();
        inspector->Target = WeakRef<UIElement>(btn);
        UIOverlayOptions opts{};
        opts.Modal = false;
        opts.DismissOnOutsideClick = false;
        opts.TrapFocus = false;
        ctx.PushOverlay(inspector, opts);

        UIDrawList dl;
        ctx.UpdateAndRender(dl, { 400.0f, 300.0f }, 1.0f / 60.0f);
        CHECK(dl.GetPrimitives().size() > 3);
    }

    void TestFixedSizeUnderStretchAndCoreUpgrades()
    {
        // 1. Explicit FixedSize must be respected in VStack, UIGrid, and UIDockPanel even with default HAlign/VAlign::Stretch.
        auto vstack = CreateRef<UIStackBox>(UIOrientation::Vertical, 4.0f);
        auto fixedChild = CreateRef<UIElement>();
        fixedChild->WidthMode = UISizeMode::Fixed;
        fixedChild->HeightMode = UISizeMode::Fixed;
        fixedChild->FixedSize = { 120.0f, 40.0f };
        vstack->AddChild(fixedChild);
        vstack->Measure();
        vstack->Arrange({ { 0.0f, 0.0f }, { 400.0f, 300.0f } });
        CHECK(std::abs(fixedChild->GetBounds().Width() - 120.0f) < 0.5f);
        CHECK(std::abs(fixedChild->GetBounds().Height() - 40.0f) < 0.5f);

        auto grid = CreateRef<UIGrid>(
            std::vector<UIGridLength>{ UIGridLength::Star(1.0f) },
            std::vector<UIGridLength>{ UIGridLength::Star(1.0f) });
        auto gChild = CreateRef<UIElement>();
        gChild->WidthMode = UISizeMode::Fixed;
        gChild->HeightMode = UISizeMode::Fixed;
        gChild->FixedSize = { 150.0f, 50.0f };
        grid->AddChild(gChild);
        grid->Measure();
        grid->Arrange({ { 0.0f, 0.0f }, { 400.0f, 300.0f } });
        CHECK(std::abs(gChild->GetBounds().Width() - 150.0f) < 0.5f);
        CHECK(std::abs(gChild->GetBounds().Height() - 50.0f) < 0.5f);

        // 2. Storyboard keyframe interpolation
        UIStoryboard sb;
        sb.Duration = 2.0f;
        auto& tr = sb.FindOrAddTrack("Card", UIAnimProp::Opacity);
        tr.SetKeyframe(0.0f, 0.0f);
        tr.SetKeyframe(1.0f, 1.0f, UIEasing::Linear);
        float sampled = -1.0f;
        sb.Evaluate(0.5f, [&](const std::string&, UIAnimProp, float v) { sampled = v; });
        CHECK(std::abs(sampled - 0.5f) < 0.01f);

        // 3. UIDataContext MVVM binding + Reflection hex color/transform round-trip
        auto root = UIMarkup::LoadXmlString(
            R"(<VStack Name="Root" Bg="#336699" BorderColor="#FFFFFF" BorderThickness="2" ShadowBlur="8" TranslateX="12" ScaleX="1.25">
                <Label Name="HeroTitle" Text="Init" />
                <ProgressBar Name="Hp" Progress="0.2" />
               </VStack>)");
        CHECK(root != nullptr);
        CHECK(root->InlineStyle.FillColor.has_value());
        CHECK(std::abs(root->InlineStyle.BorderThickness.value_or(0.0f) - 2.0f) < 0.01f);
        CHECK(std::abs(root->RenderTransform.Translate.x - 12.0f) < 0.01f);
        CHECK(std::abs(root->RenderTransform.Scale.x - 1.25f) < 0.01f);

        UIDataContext dc;
        dc.Set("Title", "Updated Hero");
        dc.Set("Health", "0.90");
        dc.BindProperty("HeroTitle", "Text", "Title");
        dc.BindProperty("Hp", "Progress", "Health");
        dc.ApplyToTree(root.get());
        auto* lbl = dynamic_cast<UILabel*>(UIDataContext::FindByName(root.get(), "HeroTitle"));
        auto* pb  = dynamic_cast<UIProgressBar*>(UIDataContext::FindByName(root.get(), "Hp"));
        CHECK(lbl != nullptr && lbl->Text == "Updated Hero");
        CHECK(pb != nullptr && std::abs(pb->GetFraction() - 0.90f) < 0.01f);
    }

    void TestPaintCacheWithRenderTransformAndOpacity()
    {
        UIContext ctx;
        ctx.SetTheme(UITheme::CreateDefault());
        ctx.SetIncremental(true);
        ctx.SetPaintCache(true);
        ctx.SetVerifyMode(true);

        auto root = CreateRef<UIOverlayBox>();
        auto stage = CreateRef<UIOverlayBox>();
        stage->WidthMode = UISizeMode::Fixed;
        stage->HeightMode = UISizeMode::Fixed;
        stage->FixedSize = { 300.0f, 200.0f };
        stage->HAlign = UIAlignment::Start;
        stage->VAlign = UIAlignment::Start;
        stage->ClipChildren = true;

        auto artboard = CreateRef<UIStackBox>(UIOrientation::Vertical, 6.0f);
        artboard->WidthMode = UISizeMode::Fixed;
        artboard->HeightMode = UISizeMode::Fixed;
        artboard->FixedSize = { 240.0f, 160.0f };
        artboard->DrawBackground = true;
        artboard->ClipChildren = true;
        auto lbl = CreateRef<UILabel>("Zoom Target");
        auto btn = CreateRef<UIButton>("Click");
        artboard->AddChild(lbl);
        artboard->AddChild(btn);
        stage->AddChild(artboard);
        root->AddChild(stage);
        ctx.SetRoot(root);

        UIDrawList dl;
        auto pump = [&]() { ctx.UpdateAndRender(dl, { 400.0f, 300.0f }, 1.0f / 60.0f); };
        pump();
        // Multi-step zoom in, child mutation while zoomed, pan, opacity fade, zoom out, reset to 1.0
        for (float s : { 1.1f, 1.25f, 1.5f, 2.0f, 0.5f, 1.0f })
        {
            artboard->RenderTransform.Scale = { s, s };
            pump();
            lbl->Text = "Scale " + std::to_string(static_cast<int>(s * 100.0f));
            pump();
            // Every transformed clip must remain inside stage bounds (0..300, 0..200)
            for (size_t ci = 1; ci < dl.GetClipRects().size(); ++ci)
            {
                const glm::vec4 r = dl.GetClipRects()[ci].rect;
                CHECK(r.x >= -0.5f && r.y >= -0.5f && r.z <= 300.5f && r.w <= 200.5f);
            }
        }
        artboard->RenderTransform.Scale = { 1.3f, 1.3f };
        artboard->RenderTransform.Translate = { 25.0f, -15.0f };
        artboard->Opacity = 0.6f;
        pump();
        artboard->Opacity = 0.85f;
        pump();
        CHECK(ctx.GetVerifyFailureCount() == 0);
    }

#ifdef NOXUI_HAS_EDITOR_TESTS
    void TestEditorInteractiveClicksAndViewportResize()
    {
        UIContext ctx;
        ctx.SetTheme(Editor::CreateStudioTheme(false));
        ctx.SetIncremental(true);
        ctx.SetPaintCache(true);
        ctx.SetVerifyMode(true);
        auto ws = MakeUI<Editor::UIEditorWorkspace>(&ctx);
        ws->OnThemeChanged = [&ctx](const Ref<UITheme>& t) { ctx.SetTheme(t); };
        ctx.SetRoot(ws);

        UIDrawList dl;
        auto pump = [&]() { ctx.UpdateAndRender(dl, { 1472.0f, 860.0f }, 1.0f / 60.0f); };
        auto clickAt = [&](UIVec2 p)
        {
            ctx.OnPointerMove(p);
            ctx.OnPointerDown(p, UIMouseButton::Left);
            ctx.OnPointerUp(p, UIMouseButton::Left);
            pump();
        };
        auto dragBetween = [&](UIVec2 a, UIVec2 b)
        {
            ctx.OnPointerMove(a);
            ctx.OnPointerDown(a, UIMouseButton::Left);
            ctx.OnPointerMove((a + b) * 0.5f);
            ctx.OnPointerMove(b);
            ctx.OnPointerUp(b, UIMouseButton::Left);
            pump();
        };

        pump();

        // 1. Click Left Activity Rail Theme button -> MUST toggle light theme!
        UIElement* railTheme = UIDataContext::FindByName(ws.get(), "RailTheme");
        CHECK(railTheme != nullptr);
        CHECK(!ws->IsLightTheme());
        clickAt(railTheme->GetBounds().Center());
        CHECK(ws->IsLightTheme());
        clickAt(railTheme->GetBounds().Center());
        CHECK(!ws->IsLightTheme());

        // 2. Click Left Activity Rail Data button -> MUST activate Data tab!
        UIElement* railData = UIDataContext::FindByName(ws.get(), "RailData");
        CHECK(railData != nullptr);
        clickAt(railData->GetBounds().Center());
        auto dataNode = ws->GetDockSpace()->FindNodeByPanelTitle("Data");
        CHECK(dataNode != nullptr && dataNode->TabPanel != nullptr);
        CHECK(dataNode->TabPanel->GetTabTitle(dataNode->TabPanel->GetActiveTab()) == "Data");
        // Switch back to Properties
        ws->FocusDockPanel("Properties");
        pump();

        // 3. Undo/Redo MUST start disabled before any edit, then enable/disable cleanly!
        UIElement* undoBtn = UIDataContext::FindByName(ws.get(), "BtnUndo");
        UIElement* redoBtn = UIDataContext::FindByName(ws.get(), "BtnRedo");
        CHECK(undoBtn != nullptr && !undoBtn->IsEnabled());
        CHECK(redoBtn != nullptr && !redoBtn->IsEnabled());

        // Click Add Element icon ("Add_Button") -> MUST insert a new UIButton into the document and enable Undo!
        const size_t beforeChildren = ws->GetDocumentRoot()->GetChildren().size();
        UIElement* addBtn = UIDataContext::FindByName(ws.get(), "Add_Button");
        CHECK(addBtn != nullptr);
        clickAt(addBtn->GetBounds().Center());
        CHECK(ws->GetDocumentRoot()->GetChildren().size() == beforeChildren + 1);
        CHECK(dynamic_cast<UIButton*>(ws->GetSelected()) != nullptr);
        CHECK(undoBtn->IsEnabled() && !redoBtn->IsEnabled());
        // Selected UIButton MUST expose the Typography Font Family dropdown in Properties!
        CHECK(UIDataContext::FindByName(ws.get(), "FontDropdown") != nullptr);
        // Undo -> disables Undo & enables Redo; Redo -> restores button and re-enables Undo!
        ws->Undo();
        CHECK(!undoBtn->IsEnabled() && redoBtn->IsEnabled());
        ws->Redo();
        CHECK(undoBtn->IsEnabled() && !redoBtn->IsEnabled());
        pump();

        // 4. Click Properties HAlign_Center icon -> MUST change selected element HAlign!
        UIElement* hCenterBtn = UIDataContext::FindByName(ws.get(), "HAlign_Center");
        CHECK(hCenterBtn != nullptr);
        clickAt(hCenterBtn->GetBounds().Center());
        CHECK(ws->GetSelected()->HAlign == UIAlignment::Center);

        // 5. Resize Root Artboard right inside the Viewport via its SE handle!
        ws->SelectElement(ws->GetDocumentRoot().get());
        pump();
        const UIRect abBefore = ws->GetArtboardFrame()->GetBounds();
        const UIVec2 seRoot = abBefore.Max;
        dragBetween(seRoot, { seRoot.x + 40.0f, seRoot.y + 30.0f });
        const UIRect abAfter = ws->GetArtboardFrame()->GetBounds();
        CHECK(abAfter.Width() > abBefore.Width() + 30.0f);
        CHECK(abAfter.Height() > abBefore.Height() + 20.0f);

        // 6. Resize Child ("Header") right inside the Viewport via its SE handle!
        UIElement* header = UIDataContext::FindByName(ws->GetDocumentRoot().get(), "Header");
        CHECK(header != nullptr);
        ws->SelectElement(header);
        pump();
        const UIRect hdrBefore = header->GetBounds();
        const UIVec2 seHdr = hdrBefore.Max;
        dragBetween(seHdr, { seHdr.x - 100.0f, seHdr.y + 24.0f });
        const UIRect hdrAfter = header->GetBounds();
        CHECK(hdrAfter.Width() < hdrBefore.Width() - 70.0f);
        CHECK(hdrAfter.Height() > hdrBefore.Height() + 14.0f);

        // 7. Animation Timeline scrub updates Header Opacity & TranslateY live!
        ws->EvaluateStoryboardAt(0.0f);
        CHECK(header->Opacity < 0.25f);
        CHECK(header->RenderTransform.Translate.y < -10.0f);
        ws->EvaluateStoryboardAt(1.0f);
        CHECK(header->Opacity > 0.95f);
        CHECK(std::abs(header->RenderTransform.Translate.y) < 0.5f);

        // 8. Design-Time DataContext updates bound Title label live!
        ws->GetDataContext().Set("ScreenTitle", "Live Bound Settings");
        ws->ApplyDataContext();
        auto* titleLbl = dynamic_cast<UILabel*>(UIDataContext::FindByName(ws->GetDocumentRoot().get(), "Title"));
        CHECK(titleLbl != nullptr && titleLbl->Text == "Live Bound Settings");

        // 9. Viewport Zoom + Pan + Select + Resize with PaintCache Verify Mode ON (must NEVER compound or drift!)
        const UIVec2 stageCenter = ws->GetStageOverlay()->GetBounds().Center();
        ctx.OnPointerMove(stageCenter);
        for (int z = 0; z < 3; ++z)
        {
            ctx.OnScroll({ 0.0f, 1.0f }); // zoom in ~133%
            pump();
        }
        // Right-drag pan while zoomed
        ctx.OnPointerMove(stageCenter);
        ctx.OnPointerDown(stageCenter, UIMouseButton::Right);
        ctx.OnPointerMove({ stageCenter.x + 24.0f, stageCenter.y - 16.0f });
        ctx.OnPointerUp({ stageCenter.x + 24.0f, stageCenter.y - 16.0f }, UIMouseButton::Right);
        pump();
        // Click inside zoomed Viewport and zoom back out
        clickAt(stageCenter);
        for (int z = 0; z < 5; ++z)
        {
            ctx.OnScroll({ 0.0f, -1.0f }); // zoom out ~82%
            pump();
        }

        // 10. All built-in studio templates (Hytale HUD, Minecraft Launcher, Ombras Select, AAA Settings, Blank)
        // must load, resolve XML {Binding Key} & <Image>/<Path>, render cleanly under Verify Mode, and round-trip XML.
        for (int tpl = 0; tpl <= 4; ++tpl)
        {
            ws->LoadTemplate(tpl);
            pump();
            CHECK(ws->GetDocumentRoot() != nullptr);
            const std::string xml = UIMarkup::SaveXmlString(*ws->GetDocumentRoot());
            std::string err;
            Ref<UIElement> reloaded = UIMarkup::LoadXmlString(xml, &err);
            CHECK(reloaded != nullptr && err.empty());
        }
        // Verify declarative XML {Binding Key}, <Image>, <Path>, and Font round-trip
        {
            const char* nui = R"(<VStack>
                <Label Name="BoundLbl" Text="{Binding Greeting}" Font="Bold" />
                <Image Name="HeroImg" Src="assets/templates/mc_grass.png" Stretch="UniformToFill" />
                <Path Name="VecPath" Data="M 0 0 L 24 12 L 0 24 Z" ViewBox="0, 0, 24, 24" Stroke="#00FF88" StrokeWidth="2" />
            </VStack>)";
            std::string err;
            Ref<UIElement> parsed = UIMarkup::LoadXmlString(nui, &err);
            CHECK(parsed != nullptr && err.empty());
            UIDataContext dc;
            dc.Set("Greeting", "Hello NoxUI");
            dc.ApplyToTree(parsed.get());
            auto* bl = dynamic_cast<UILabel*>(UIDataContext::FindByName(parsed.get(), "BoundLbl"));
            auto* img = dynamic_cast<UIImage*>(UIDataContext::FindByName(parsed.get(), "HeroImg"));
            auto* path = dynamic_cast<UIPath*>(UIDataContext::FindByName(parsed.get(), "VecPath"));
            CHECK(bl != nullptr && bl->Text == "Hello NoxUI" && bl->FontName == "Bold");
            CHECK(img != nullptr && img->GetSource() == "assets/templates/mc_grass.png" && img->Stretch == UIImageStretch::UniformToFill);
            CHECK(path != nullptr && path->GetData() == "M 0 0 L 24 12 L 0 24 Z");
            const std::string saved = UIMarkup::SaveXmlString(*parsed);
            CHECK(saved.find("{Binding Greeting}") != std::string::npos);
        }

        // 11. Custom ToggleSwitch, Slider, HoverScale/HoverBg XML round-trip
        {
            const char* nui = R"(<VStack Interactive="true" HoverBg="#202530" HoverScale="1.05">
                <ToggleSwitch Name="ArchToggle" Checked="true" OnColor="#FF4655" OffColor="#1E232E" KnobColor="#FFFFFF" TrackRadius="2" ShowStateText="true" />
                <Slider Name="BladeSlider" Value="0.6" TrackHeight="6" ThumbSize="6, 18" ThumbRadius="1" TrackColor="#1E232E" ThumbColor="#FFFFFF" />
            </VStack>)";
            std::string err;
            Ref<UIElement> parsed = UIMarkup::LoadXmlString(nui, &err);
            CHECK(parsed != nullptr && err.empty());
            CHECK(parsed->Interactive && std::abs(parsed->HoverScale - 1.05f) < 0.001f);
            auto* sw = dynamic_cast<UIToggleSwitch*>(UIDataContext::FindByName(parsed.get(), "ArchToggle"));
            auto* sl = dynamic_cast<UISlider*>(UIDataContext::FindByName(parsed.get(), "BladeSlider"));
            CHECK(sw != nullptr && sw->ShowStateText && std::abs(sw->TrackRadius - 2.0f) < 0.01f);
            CHECK(sl != nullptr && std::abs(sl->TrackHeight - 6.0f) < 0.01f && std::abs(sl->ThumbSize.x - 6.0f) < 0.01f && std::abs(sl->ThumbSize.y - 18.0f) < 0.01f);
            const std::string saved = UIMarkup::SaveXmlString(*parsed);
            Ref<UIElement> rt = UIMarkup::LoadXmlString(saved, &err);
            CHECK(rt != nullptr && err.empty());
        }

        // 12. Zoomed / Panned Play Mode Hit-Testing on Ombras Select (regret vs greed MUST never mismatch!)
        {
            ws->LoadTemplate(2);
            ws->SetViewMode(Editor::EditorViewMode::Play);
            ws->GetStoryboard().Pause();
            ws->EvaluateStoryboardAt(1.0f);

            // Test at 748x492 @ 125% zoom + pan, AND at 58% zoom (1280x720 preset)
            for (const float zoom : { 1.0f, 1.25f, 0.58f })
            {
                ws->GetArtboardFrame()->RenderTransform.Scale = { zoom, zoom };
                ws->GetArtboardFrame()->RenderTransform.Translate = (zoom != 1.0f) ? UIVec2{ 24.0f, -14.0f } : UIVec2{ 0.0f, 0.0f };
                pump();

                UIElement* card3 = UIDataContext::FindByName(ws->GetDocumentRoot().get(), "Card3");
                UIElement* card4 = UIDataContext::FindByName(ws->GetDocumentRoot().get(), "Card4");
                CHECK(card3 != nullptr && card4 != nullptr);

                // Hover & click the right 75% point inside Card3 ("regret") -> MUST hit Card3, NOT Card4 ("greed")!
                const UIVec2 regretRightLocal{ card3->GetBounds().Min.x + card3->GetBounds().Width() * 0.80f, card3->GetBounds().Center().y };
                const UIVec2 regretScreen = card3->LocalToScreen(regretRightLocal);
                ctx.OnPointerMove(regretScreen);
                CHECK(ctx.GetHovered() == card3);
                clickAt(regretScreen);
                auto* clsLbl = dynamic_cast<UILabel*>(UIDataContext::FindByName(ws->GetDocumentRoot().get(), "SelectedClass"));
                CHECK(clsLbl != nullptr && clsLbl->Text.find("REGRET") != std::string::npos);

                // Hover & click Card4 ("greed") -> MUST hit Card4!
                const UIVec2 greedScreen = card4->LocalToScreen(card4->GetBounds().Center());
                ctx.OnPointerMove(greedScreen);
                CHECK(ctx.GetHovered() == card4);
                clickAt(greedScreen);
                CHECK(clsLbl != nullptr && clsLbl->Text.find("GREED") != std::string::npos);
            }
            ws->GetArtboardFrame()->RenderTransform = {};
            ws->SetViewMode(Editor::EditorViewMode::Design);
            pump();
        }

        // 13. Fullscreen Live Preview + Auto UI Scale at 1440p (2560x1440) + Live Interactivity + Minecraft Background Crossfade!
        {
            auto pumpAt = [&](UIVec2 vp) { ctx.UpdateAndRender(dl, vp, 1.0f / 60.0f); };
            auto clickElem = [&](UIElement* el, UIVec2 vp)
            {
                const UIVec2 sp = el->LocalToScreen(el->GetBounds().Center());
                ctx.OnPointerMove(sp);
                ctx.OnPointerDown(sp, UIMouseButton::Left);
                ctx.OnPointerUp(sp, UIMouseButton::Left);
                pumpAt(vp);
            };

            // Ombras Select in Fullscreen Preview at true 1440p (2560x1440) with Auto UI Scale
            const UIVec2 vp1440{ 2560.0f, 1440.0f };
            ws->LoadTemplate(2);
            ws->SetFullscreenPreview(true);
            CHECK(ws->IsFullscreenPreview());
            CHECK(ws->IsAnimating()); // Intro storyboard auto-plays on entering Fullscreen!
            ws->GetStoryboard().Pause();
            ws->EvaluateStoryboardAt(1.0f);
            pumpAt(vp1440);
            CHECK(ws->GetFullscreenScaleBox() != nullptr);
            CHECK(ws->GetFullscreenScaleBox()->GetActiveScale() > 2.3f); // Scales up cleanly for 1440p!

            UIElement* card2 = UIDataContext::FindByName(ws->GetDocumentRoot().get(), "Card2");
            CHECK(card2 != nullptr);
            clickElem(card2, vp1440);
            auto* clsLbl = dynamic_cast<UILabel*>(UIDataContext::FindByName(ws->GetDocumentRoot().get(), "SelectedClass"));
            CHECK(clsLbl != nullptr && clsLbl->Text.find("FEAR") != std::string::npos);

            // Switch to fixed 150% UI scale (Minecraft-style manual scale override)
            ws->SetPreviewScaleMode(false, 1.5f);
            pumpAt(vp1440);
            CHECK(std::abs(ws->GetFullscreenScaleBox()->GetActiveScale() - 1.5f) < 0.01f);
            ws->SetPreviewScaleMode(true, 1.0f);

            // AAA Settings in Fullscreen: click NavAudio -> switches visible settings page; click PresetLow -> updates QualityBar
            ws->LoadTemplate(3);
            pumpAt(vp1440);
            UIElement* navAudio = UIDataContext::FindByName(ws->GetDocumentRoot().get(), "NavAudio");
            UIElement* pageVideo = UIDataContext::FindByName(ws->GetDocumentRoot().get(), "PageVideo");
            UIElement* pageAudio = UIDataContext::FindByName(ws->GetDocumentRoot().get(), "PageAudio");
            CHECK(navAudio != nullptr && pageVideo != nullptr && pageAudio != nullptr);
            CHECK(pageVideo->Visibility == UIVisibility::Visible && pageAudio->Visibility == UIVisibility::Collapsed);
            clickElem(navAudio, vp1440);
            CHECK(pageVideo->Visibility == UIVisibility::Collapsed && pageAudio->Visibility == UIVisibility::Visible);
            UIElement* presetLow = UIDataContext::FindByName(ws->GetDocumentRoot().get(), "PresetLow");
            auto* qualBar = dynamic_cast<UIProgressBar*>(UIDataContext::FindByName(ws->GetDocumentRoot().get(), "QualityBar"));
            CHECK(presetLow != nullptr && qualBar != nullptr);
            clickElem(presetLow, vp1440);
            CHECK(std::abs(qualBar->GetFraction() - 0.65f) < 0.02f);

            // Minecraft Launcher in Fullscreen: click NavDungeons -> starts smooth HeroArt crossfade transition!
            ws->LoadTemplate(1);
            pumpAt(vp1440);
            UIElement* navDungeons = UIDataContext::FindByName(ws->GetDocumentRoot().get(), "NavDungeons");
            auto* heroImg = dynamic_cast<UIImage*>(UIDataContext::FindByName(ws->GetDocumentRoot().get(), "HeroArt"));
            auto* heroBack = dynamic_cast<UIImage*>(UIDataContext::FindByName(ws->GetDocumentRoot().get(), "HeroArtBack"));
            CHECK(navDungeons != nullptr && heroImg != nullptr && heroBack != nullptr);
            clickElem(navDungeons, vp1440);
            CHECK(heroImg->GetSource().find("fantasy_backdrop") != std::string::npos);
            CHECK(heroBack->GetSource().find("minecraft_keyart") != std::string::npos);
            CHECK(ws->IsAnimating());
            CHECK(heroImg->Opacity < 0.9f); // Mid-crossfade!
            for (int f = 0; f < 40; ++f) pumpAt(vp1440);
            CHECK(heroImg->Opacity > 0.99f); // Smoothly completed!

            // Exit Fullscreen Preview -> restores editor chrome cleanly!
            ws->SetFullscreenPreview(false);
            pump();
            CHECK(!ws->IsFullscreenPreview());
            CHECK(ws->GetDockSpace()->GetBounds().Width() > 1000.0f);
        }

        // 14. Global UIContext::SetUIScale / SetReferenceResolution + <ScaleBox> XML round-trip
        {
            UIContext scaledCtx;
            scaledCtx.SetTheme(UITheme::CreateDefault());
            scaledCtx.SetReferenceResolution({ 1280.0f, 720.0f });
            bool clicked = false;
            auto root = CreateRef<UICanvas>();
            auto btn = CreateRef<UIButton>("ScaleTest", [&]() { clicked = true; });
            btn->SetAnchorPreset(UIAnchorPreset::TopLeft, { 50.0f, 50.0f, 0.0f, 0.0f });
            btn->WidthMode = UISizeMode::Fixed; btn->HeightMode = UISizeMode::Fixed;
            btn->FixedSize = { 120.0f, 40.0f };
            root->AddChild(btn);
            scaledCtx.SetRoot(root);
            UIDrawList sdl;
            // At 2560x1440 with ref 1280x720 -> effective UI scale = 2.0x; button at logical (50..170, 50..90) sits at physical (100..340, 100..180)!
            scaledCtx.UpdateAndRender(sdl, { 2560.0f, 1440.0f }, 1.0f / 60.0f);
            CHECK(std::abs(scaledCtx.GetEffectiveUIScale() - 2.0f) < 0.01f);
            const UIVec2 physCenter{ 220.0f, 140.0f };
            scaledCtx.OnPointerMove(physCenter);
            scaledCtx.OnPointerDown(physCenter, UIMouseButton::Left);
            scaledCtx.OnPointerUp(physCenter, UIMouseButton::Left);
            CHECK(clicked);

            std::string err;
            Ref<UIElement> sb = UIMarkup::LoadXmlString(R"(<ScaleBox AutoScale="true" ReferenceSize="1280, 720" Scale="1.25"><Label Text="Hi" /></ScaleBox>)", &err);
            auto* sbPtr = dynamic_cast<UIScaleBox*>(sb.get());
            CHECK(sbPtr != nullptr && err.empty() && sbPtr->AutoScale && std::abs(sbPtr->ScaleMultiplier - 1.25f) < 0.01f);
            CHECK(std::abs(sbPtr->ReferenceSize.x - 1280.0f) < 0.1f && std::abs(sbPtr->ReferenceSize.y - 720.0f) < 0.1f);
            const std::string saved = UIMarkup::SaveXmlString(*sb);
            CHECK(UIMarkup::LoadXmlString(saved, &err) != nullptr && err.empty());
        }

        // 15. Clipped container border must paint AFTER full-bleed child Image so hover/selection borders are never covered!
        {
            UIContext bCtx;
            bCtx.SetTheme(UITheme::CreateDefault());
            bCtx.SetVerifyMode(true);
            auto card = CreateRef<UIOverlayBox>();
            card->WidthMode = UISizeMode::Fixed; card->HeightMode = UISizeMode::Fixed;
            card->FixedSize = { 160.0f, 280.0f };
            card->DrawBackground = true;
            card->ClipChildren = true;
            card->InlineStyle.FillColor = UIColor{ 0.1f, 0.1f, 0.15f, 1.0f };
            card->InlineStyle.BorderColor = UIColor{ 0.9f, 0.95f, 1.0f, 1.0f };
            card->InlineStyle.BorderThickness = 2.0f;
            auto img = CreateRef<UIImage>(1ull, UIVec2{ 160.0f, 280.0f });
            card->AddChild(img);
            bCtx.SetRoot(card);
            UIDrawList bdl;
            bCtx.UpdateAndRender(bdl, { 400.0f, 400.0f }, 1.0f / 60.0f);
            int imgIdx = -1, borderIdx = -1;
            const auto& prims = bdl.GetPrimitives();
            for (int i = 0; i < static_cast<int>(prims.size()); ++i)
            {
                if (prims[i].type == UI_PRIM_TEXTURED_QUAD) imgIdx = i;
                if (prims[i].type == UI_PRIM_ROUNDED_RECT && prims[i].borderThickness > 1.5f) borderIdx = i;
            }
            CHECK(imgIdx >= 0 && borderIdx > imgIdx);
            CHECK(bCtx.GetVerifyFailureCount() == 0);
        }
        CHECK(ctx.GetVerifyFailureCount() == 0);
    }
#endif
}

// Data-driven screens: {Binding} survives .nuib cooking, Command wires buttons, ItemsRepeater builds rows from list data
// (and is not saved with its generated children), JSON/YAML data loads, and storyboards round-trip through JSON.
static void TestDataContextCommandsRepeaterAndDocument()
{
    using namespace NoxUI;
    const char* xml = R"(<VStack Name="Root">
  <Label Name="Title" Text="{Binding Title}" />
  <Button Name="Go" Text="Go" Command="Start" CommandParameter="fast" />
  <ItemsRepeater Name="List" ItemsSource="Items" ItemTemplate="&lt;Button Text=&quot;{Binding Name}&quot; Command=&quot;Pick&quot; CommandParameter=&quot;{Binding Name}&quot; /&gt;" />
</VStack>)";
    std::string err;
    Ref<UIElement> root = UIMarkup::LoadXmlString(xml, &err);
    CHECK(root && err.empty());
    if (!root) return;

    // .nuib keeps {Binding} and Command.
    std::vector<uint8_t> bytes;
    CHECK(UIMarkup::CookToBinary(*root, bytes));
    Ref<UIElement> cooked = UIMarkup::LoadBinary(bytes.data(), bytes.size(), &err);
    CHECK(cooked != nullptr);
    if (cooked)
    {
        UIElement* t = UIMarkup::FindByName(*cooked, "Title");
        CHECK(t && t->PropertyBindings.size() == 1 && t->PropertyBindings[0].second == "Title");
        UIElement* go = UIMarkup::FindByName(*cooked, "Go");
        CHECK(go && go->Command == "Start" && go->CommandParameter == "fast");
    }

    UIDataContext data;
    CHECK(data.LoadFromString(R"({ "Title": "Hello", "Player": { "Hp": 42 }, "Items": [ { "Name": "Sword" }, { "Name": "Shield" } ] })", &err));
    CHECK(data.Get("Title") == "Hello" && data.Get("Player.Hp") == "42");
    CHECK(data.GetItems("Items") && data.GetItems("Items")->size() == 2);

    std::string started, picked;
    data.BindCommand("Start", [&](const std::string& p) { started = p; });
    data.BindCommand("Pick", [&](const std::string& p) { picked = p; });
    data.ApplyToTree(root.get());

    auto* title = UIMarkup::FindByName<UILabel>(*root, "Title");
    CHECK(title && title->Text == "Hello");
    auto* list = UIMarkup::FindByName<UIItemsRepeater>(*root, "List");
    CHECK(list && list->GetChildren().size() == 2);
    CHECK(list && list->Measure().y > 10.0f);
    auto* go = UIMarkup::FindByName<UIButton>(*root, "Go");
    CHECK(go && go->OnClick);
    if (go && go->OnClick) go->OnClick(); // (no UIContext current: runs at once)
    CHECK(started == "fast");
    if (list && list->GetChildren().size() == 2)
    {
        auto* second = dynamic_cast<UIButton*>(list->GetChildren()[1].get());
        CHECK(second && second->GetText() == "Shield");
        if (second && second->OnClick) second->OnClick();
        CHECK(picked == "Shield");
    }

    // Re-applying the same data keeps the rows; new rows rebuild them.
    UIElement* firstRow = list ? list->GetChildren()[0].get() : nullptr;
    data.ApplyToTree(root.get());
    CHECK(list && list->GetChildren()[0].get() == firstRow);
    data.SetItems("Items", { { { "Name", "A" } }, { { "Name", "B" } }, { { "Name", "C" } } });
    data.ApplyToTree(root.get());
    CHECK(list && list->GetChildren().size() == 3);

    // Generated rows are not saved; the template is.
    const std::string saved = UIMarkup::SaveXmlString(*root);
    CHECK(saved.find("ItemTemplate=") != std::string::npos && saved.find("Text=\"A\"") == std::string::npos);

    // JSON export -> import round trip.
    UIDataContext again;
    CHECK(again.LoadFromString(data.SaveToJsonString(), &err));
    CHECK(again.Get("Title") == "Hello" && again.GetItems("Items") && again.GetItems("Items")->size() == 3);

    // Storyboard JSON round trip + runtime evaluation through UIDocument.
    UIStoryboard sb;
    sb.Duration = 1.0f;
    sb.Loop = false;
    sb.FindOrAddTrack("Title", UIAnimProp::Opacity).SetKeyframe(0.0f, 0.0f);
    sb.FindOrAddTrack("Title", UIAnimProp::Opacity).SetKeyframe(1.0f, 1.0f, UIEasing::Linear);
    UIDocument doc;
    doc.Root = root;
    CHECK(LoadStoryboardJson(SaveStoryboardJson(sb), doc.Storyboard, &err));
    CHECK(doc.Storyboard.Tracks.size() == 1 && doc.Storyboard.Tracks[0].Keyframes.size() == 2 && !doc.Storyboard.Loop);
    doc.EvaluateStoryboardAt(0.5f);
    CHECK(title && std::abs(title->Opacity - 0.5f) < 0.01f);
}

// Pictures: a region of an atlas, nine-slices, hard texels; the attributes' text round trip; the scale in whole numbers.
static void TestImageRegionSliceAndWholeScale()
{
    std::string err;
    Ref<UIElement> root = UIMarkup::LoadXmlString(
        R"(<Element Name="Panel" FillImage="Panel.png" FillImageRegion="0, 0, 24, 24" FillImageSlice="8" FillImageFilter="Nearest"><Image Name="Icon" Region="16, 0, 16, 16" Slice="4, 4, 4, 4" Filter="Nearest" /></Element>)", &err);
    CHECK(root && err.empty());
    if (!root) return;
    std::vector<uint8_t> bytes;
    CHECK(UIMarkup::CookToBinary(*root, bytes));
    Ref<UIElement> cooked = UIMarkup::LoadBinary(bytes.data(), bytes.size(), &err);
    CHECK(cooked && cooked->FillImageNearest && cooked->FillImageRegion == glm::vec4(0, 0, 24, 24) && cooked->FillImageSlice.Left == 8.0f);
    auto* icon = cooked ? UIMarkup::FindByName<UIImage>(*cooked, "Icon") : nullptr;
    CHECK(icon && icon->Nearest && icon->Region == glm::vec4(16, 0, 16, 16) && icon->Slice.Bottom == 4.0f);

    UIDrawList list;
    list.Clear({ 100.0f, 100.0f });
    list.AddImage({ 0, 0 }, { 50, 50 }, 1, { 64, 64 }, { 0, 0, 24, 24 }, UIThickness::All(8.0f), true);
    CHECK(list.GetPrimitives().size() == 9);
    bool nearest = true, inside = true;
    for (const UIPrimitive& prim : list.GetPrimitives())
    {
        nearest = nearest && (prim.flags & UIPrimitiveFlags::Nearest) != 0u;
        inside = inside && prim.uvOrP0P1.z <= 24.0f / 64.0f + 1e-5f && prim.uvOrP0P1.w <= 24.0f / 64.0f + 1e-5f;
    }
    CHECK(nearest && inside);

    UIContext context;
    context.SetTheme(UITheme::CreateDefault());
    context.SetRoot(root);
    context.SetReferenceResolution({ 426.0f, 240.0f });
    context.SetWholeNumberScale(true);
    context.UpdateAndRender(list, { 1920.0f, 1080.0f }, 0.016f);
    CHECK(context.GetEffectiveUIScale() == 4.0f);

    // Half a unit at three pixels per unit is no pixel: a hard-texel picture goes to the nearest one, others stay where they are.
    list.Clear({ 100.0f, 100.0f });
    list.SetRasterScale(3.0f);
    list.SetPixelSnap(true);
    list.AddImage({ 0.5f, 0.0f }, { 16.5f, 16.0f }, 1, { 16, 16 }, {}, {}, true);
    list.AddImage({ 0.5f, 0.0f }, { 16.5f, 16.0f }, 1, { 16, 16 }, {}, {}, false);
    CHECK(list.GetPrimitives().size() == 2 && std::abs(list.GetPrimitives()[0].bounds.x * 3.0f - 2.0f) < 1e-4f && list.GetPrimitives()[1].bounds.x == 0.5f);
}

// A button shows what a document puts into it, over its whole area, and keeps its own text in the middle.
static void TestButtonContent()
{
    std::string err;
    Ref<UIElement> root = UIMarkup::LoadXmlString(
        R"(<Overlay><Button Name="Row" Text="Hi" Width="100" Height="20" HAlign="Start" VAlign="Start"><Label Name="Left" Text="Left" HAlign="Start" VAlign="Start" Margin="12, 6, 0, 0" /><Element Name="Mark" Width="10" Height="10" HAlign="End" VAlign="Center" /></Button></Overlay>)", &err);
    CHECK(root && err.empty());
    if (!root) return;
    UIDrawList list;
    UIContext context;
    context.SetTheme(UITheme::CreateDefault());
    context.SetRoot(root);
    context.UpdateAndRender(list, { 400.0f, 300.0f }, 0.016f);
    const UIElement* left = UIMarkup::FindByName<UIElement>(*root, "Left");
    const UIElement* mark = UIMarkup::FindByName<UIElement>(*root, "Mark");
    CHECK(left && left->GetBounds().Width() > 1.0f && std::abs(left->GetBounds().Min.x - 12.0f) < 0.01f);
    CHECK(mark && std::abs(mark->GetBounds().Max.x - 100.0f) < 0.01f && std::abs(mark->GetBounds().Min.y - 5.0f) < 0.01f);
}

static void TestNoesisStudio4ParityFeatures()
{
    using namespace NoxUI;

    // 1. Zero-dependency SVG parser & 4x supersampled rasterizer (<path M/C/Z>, <polygon>, <circle>, <rect>, evenodd)
    {
        const char* svg = R"(<svg viewBox="0 0 64 64">
            <rect x="4" y="4" width="56" height="56" fill="#2244AA" />
            <circle cx="32" cy="32" r="20" fill="#FF3344" />
            <path d="M16 32 C16 20, 48 20, 48 32 Z" fill="#FFFFFF" fill-rule="evenodd" />
            <polygon points="32,8 40,20 24,20" fill="#00FF88" />
        </svg>)";
        UISvgImage img;
        CHECK(UISvg::RasterizeString(svg, 64, img));
        CHECK(img.Width == 64 && img.Height == 64 && img.PixelsRGBA8.size() == 64u * 64u * 4u);
        size_t opaqueCount = 0;
        for (size_t i = 3; i < img.PixelsRGBA8.size(); i += 4)
            if (img.PixelsRGBA8[i] > 200) ++opaqueCount;
        CHECK(opaqueCount > 2000);
        // Center pixel (32, 32) should have red/white coverage (alpha == 255)
        const size_t centerIdx = (32u * 64u + 32u) * 4u;
        CHECK(img.PixelsRGBA8[centerIdx + 3] == 255);
        // Corner (0, 0) outside rect (4..60) should be transparent
        CHECK(img.PixelsRGBA8[3] == 0);
    }

    // 2. UIDrawList new primitives, BlendMode flags, angled/radial gradients, BlurRadius, Vignette, Noise, Rotation/Skew
    {
        UIDrawList dl;
        dl.Clear({ 800.0f, 600.0f });

        dl.PushBlendMode(UIBlendMode::Screen);
        dl.AddRoundedRectGradient({ 10.0f, 10.0f }, { 110.0f, 60.0f },
            { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f, 1.0f },
            glm::vec4(4.0f), 0.0f, glm::vec4(0.0f), glm::vec4(0.0f), glm::vec2(0.0f), 0.0f,
            45.0f, false);
        dl.AddRoundedRectGradient({ 120.0f, 10.0f }, { 220.0f, 60.0f },
            { 1.0f, 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f, 1.0f },
            glm::vec4(0.0f), 0.0f, glm::vec4(0.0f), glm::vec4(0.0f), glm::vec2(0.0f), 0.0f,
            0.0f, true);
        dl.AddTexturedQuad({ 10.0f, 80.0f }, { 110.0f, 180.0f }, 7ull, { 0.0f, 0.0f }, { 1.0f, 1.0f },
            glm::vec4(1.0f), glm::vec4(0.0f), 32.0f);
        dl.PopBlendMode();

        dl.PushBlendMode(UIBlendMode::Additive);
        dl.AddVignette({ 0.0f, 0.0f }, { 800.0f, 600.0f }, { 0.0f, 0.0f, 0.0f, 0.9f }, 64.0f, 0.25f);
        dl.PopBlendMode();

        dl.PushBlendMode(UIBlendMode::Multiply);
        dl.AddNoise({ 0.0f, 0.0f }, { 800.0f, 600.0f }, { 1.0f, 1.0f, 1.0f, 0.2f }, 0.42f, true, 1.5f);
        dl.PopBlendMode();

        const auto& prims = dl.GetPrimitives();
        CHECK(prims.size() == 5);
        CHECK(((prims[0].flags & UIPrimitiveFlags::BlendMask) >> UIPrimitiveFlags::BlendShift) == static_cast<uint32_t>(UIBlendMode::Screen));
        CHECK((prims[0].flags & UIPrimitiveFlags::LinearGradient) != 0);
        CHECK((prims[1].flags & UIPrimitiveFlags::RadialGradient) != 0);
        CHECK((prims[2].flags & UIPrimitiveFlags::BlurEffect) != 0);
        CHECK(prims[3].type == UI_PRIM_VIGNETTE);
        CHECK(((prims[3].flags & UIPrimitiveFlags::BlendMask) >> UIPrimitiveFlags::BlendShift) == static_cast<uint32_t>(UIBlendMode::Additive));
        CHECK(prims[4].type == UI_PRIM_NOISE);
        CHECK(((prims[4].flags & UIPrimitiveFlags::BlendMask) >> UIPrimitiveFlags::BlendShift) == static_cast<uint32_t>(UIBlendMode::Multiply));

        // 2D Rotation + Skew transform on a range
        const size_t firstP = dl.GetPrimitives().size();
        const size_t firstC = dl.GetClipRects().size();
        dl.AddRoundedRect({ 100.0f, 100.0f }, { 200.0f, 150.0f }, { 1.0f, 1.0f, 1.0f, 1.0f });
        dl.TransformRange(firstP, firstC, { 150.0f, 125.0f }, { 0.0f, 0.0f }, { 1.0f, 1.0f }, 1.0f, 45.0f, { 10.0f, 0.0f });
        const UIPrimitive& rp = dl.GetPrimitives()[firstP];
        CHECK(std::abs(rp.extraOrP2P3.y - (45.0f * 3.14159265f / 180.0f)) < 0.01f); // rotation rad packed
        CHECK(std::abs(rp.extraOrP2P3.z) > 0.1f); // skewX tan packed
    }

    // 3. VisualStateGroup + GoToVisualState + UITrigger (Click, MouseEnter, DataEquals) + XML round-trip
    {
        const char* xml = R"(<Canvas Name="Root">
  <VisualStateGroup Name="ScreenStates" ActiveState="Home">
    <VisualState Name="Home">
      <Setter Target="HomePanel" Property="Visibility" Value="Visible" />
      <Setter Target="DetailPanel" Property="Visibility" Value="Collapsed" />
    </VisualState>
    <VisualState Name="Detail" Storyboard="FadeIn">
      <Setter Target="HomePanel" Property="Visibility" Value="Collapsed" />
      <Setter Target="DetailPanel" Property="Visibility" Value="Visible" />
    </VisualState>
  </VisualStateGroup>
  <Box Name="HomePanel">
    <Trigger Event="Click">
      <Action Kind="GoToState" Target="Root" State="Detail" />
    </Trigger>
    <Trigger Event="DataEquals" Binding="Mode" Value="Alert">
      <Action Kind="SetProperty" Target="StatusLbl" Property="Text" Value="ALERT!" />
    </Trigger>
  </Box>
  <Box Name="DetailPanel" Visibility="Collapsed" />
  <Label Name="StatusLbl" Text="OK" />
</Canvas>)";
        std::string err;
        Ref<UIElement> root = UIMarkup::LoadXmlString(xml, &err);
        CHECK(root != nullptr && err.empty());
        if (root)
        {
            CHECK(root->VisualStateGroups.size() == 1 && root->VisualStateGroups[0].States.size() == 2);
            auto* home = UIMarkup::FindByName(*root, "HomePanel");
            auto* detail = UIMarkup::FindByName(*root, "DetailPanel");
            auto* status = UIMarkup::FindByName<UILabel>(*root, "StatusLbl");
            CHECK(home != nullptr && detail != nullptr && status != nullptr);
            CHECK(home->Triggers.size() == 2);

            std::string playedSb;
            SetGlobalStoryboardActionHandler([&](std::string_view sbName, bool play) {
                if (play) playedSb = std::string(sbName);
            });

            // Fire Click trigger -> transitions Root ScreenStates to Detail + fires Storyboard="FadeIn"
            home->FireTriggers(UITriggerEvent::Click);
            CHECK(root->VisualStateGroups[0].ActiveState == "Detail");
            CHECK(home->Visibility == UIVisibility::Collapsed);
            CHECK(detail->Visibility == UIVisibility::Visible);
            CHECK(playedSb == "FadeIn");
            SetGlobalStoryboardActionHandler(nullptr);

            // Evaluate DataEquals trigger through UIDataContext
            UIDataContext data;
            data.Set("Mode", "Alert");
            data.ApplyToTree(root.get());
            CHECK(status->Text == "ALERT!");

            // XML save & reload round-trip preserves VisualStateGroups and Triggers
            const std::string saved = UIMarkup::SaveXmlString(*root);
            CHECK(saved.find("<VisualStateGroup") != std::string::npos);
            CHECK(saved.find("<Trigger") != std::string::npos);
            Ref<UIElement> reloaded = UIMarkup::LoadXmlString(saved, &err);
            CHECK(reloaded != nullptr && err.empty());
            CHECK(reloaded && reloaded->VisualStateGroups.size() == 1 && reloaded->VisualStateGroups[0].States.size() == 2);
            auto* home2 = reloaded ? UIMarkup::FindByName(*reloaded, "HomePanel") : nullptr;
            CHECK(home2 != nullptr && home2->Triggers.size() == 2);
        }
    }

    // 4. Multi-Storyboard, AutoReverse, UIAnimProp::Rotation, EaseOutExpo & EaseInOutBounce
    {
        CHECK(Near(EvaluateEasing(UIEasing::EaseOutExpo, 0.0f), 0.0f));
        CHECK(Near(EvaluateEasing(UIEasing::EaseOutExpo, 1.0f), 1.0f));
        CHECK(EvaluateEasing(UIEasing::EaseOutExpo, 0.5f) > 0.9f);
        CHECK(Near(EvaluateEasing(UIEasing::EaseInOutBounce, 0.0f), 0.0f));
        CHECK(Near(EvaluateEasing(UIEasing::EaseInOutBounce, 1.0f), 1.0f));

        UIDocument doc;
        auto box = CreateRef<UIElement>();
        box->Name = "Spinner";
        doc.Root = box;

        UIStoryboard spin;
        spin.Name = "SpinLoop";
        spin.Duration = 1.0f;
        spin.Loop = true;
        spin.AutoReverse = true;
        spin.FindOrAddTrack("Spinner", UIAnimProp::Rotation).SetKeyframe(0.0f, 0.0f);
        spin.FindOrAddTrack("Spinner", UIAnimProp::Rotation).SetKeyframe(1.0f, 180.0f, UIEasing::Linear);
        doc.Storyboards.push_back(spin);

        CHECK(doc.FindStoryboard("SpinLoop") != nullptr);
        doc.PlayStoryboardByName("SpinLoop", true);
        doc.UpdateStoryboard(0.5f);
        CHECK(Near(box->RenderTransform.Rotation, 90.0f, 1.0f));
        doc.UpdateStoryboard(0.75f); // Past 1.0 -> auto-reverses back to ~0.75 -> ~135 deg
        CHECK(box->RenderTransform.Rotation < 160.0f && box->RenderTransform.Rotation > 100.0f);

        std::string err;
        UIStoryboard rt;
        CHECK(LoadStoryboardJson(SaveStoryboardJson(spin), rt, &err));
        CHECK(rt.AutoReverse && rt.Tracks.size() == 1 && rt.Tracks[0].Property == UIAnimProp::Rotation);
    }

    // 5. Selectable UIItemsRepeater populates Selected.* and fires SelectionCommand on click
    {
        const char* xml = R"(<VStack Name="Root">
  <Label Name="PickedName" Text="{Binding Selected.Name}" />
  <ItemsRepeater Name="Roster" ItemsSource="Heroes" Selectable="true" SelectedPrefix="Selected" SelectionCommand="HeroPicked"
    ItemTemplate="&lt;Box Name=&quot;{Binding Id}&quot; Interactive=&quot;true&quot; Width=&quot;120&quot; Height=&quot;40&quot;&gt;&lt;Label Text=&quot;{Binding Name}&quot; /&gt;&lt;/Box&gt;" />
</VStack>)";
        std::string err;
        Ref<UIElement> root = UIMarkup::LoadXmlString(xml, &err);
        CHECK(root != nullptr && err.empty());
        UIDataContext data;
        CHECK(data.LoadFromString(R"({ "Selected.Name": "None", "Heroes": [ { "Id": "H0", "Name": "Knight" }, { "Id": "H1", "Name": "Mage" } ] })", &err));
        std::string cmdParam;
        data.BindCommand("HeroPicked", [&](const std::string& p) { cmdParam = p; });
        data.ApplyToTree(root.get());

        auto* rep = UIMarkup::FindByName<UIItemsRepeater>(*root, "Roster");
        auto* pickedLbl = UIMarkup::FindByName<UILabel>(*root, "PickedName");
        CHECK(rep != nullptr && rep->Selectable && rep->GetChildren().size() == 2);
        CHECK(pickedLbl && pickedLbl->Text == "None");

        UIContext ctx;
        ctx.SetTheme(UITheme::CreateDefault());
        ctx.SetRoot(root);
        UIDrawList dl;
        ctx.UpdateAndRender(dl, { 400.0f, 400.0f }, 1.0f / 60.0f);

        UIElement* h1 = UIMarkup::FindByName(*root, "H1");
        CHECK(h1 != nullptr);
        if (h1)
        {
            const UIVec2 c = (h1->GetBounds().Min + h1->GetBounds().Max) * 0.5f;
            ctx.OnPointerMove(c);
            ctx.OnPointerDown(c, UIMouseButton::Left);
            ctx.OnPointerUp(c, UIMouseButton::Left);
            ctx.UpdateAndRender(dl, { 400.0f, 400.0f }, 1.0f / 60.0f);
            CHECK(rep->SelectedIndex == 1);
            CHECK(data.Get("Selected.Name") == "Mage");
            CHECK(pickedLbl->Text == "Mage");
            CHECK(cmdParam == "Mage");
        }
    }

    // 6. <Video> widget XML round-trip & ambient fallback rendering
    {
        std::string err;
        Ref<UIElement> v = UIMarkup::LoadXmlString(
            R"(<Video Name="Amb" Src="assets/smoke.mp4" Poster="assets/poster.png" Width="200" Height="120" Loop="true" Playing="true" />)", &err);
        auto* vid = dynamic_cast<UIVideo*>(v.get());
        CHECK(vid != nullptr && err.empty());
        if (vid)
        {
            CHECK(vid->GetSource() == "assets/smoke.mp4" && vid->GetPoster() == "assets/poster.png" && vid->Loop && vid->Playing);
            UIContext ctx;
            ctx.SetTheme(UITheme::CreateDefault());
            ctx.SetRoot(v);
            UIDrawList dl;
            ctx.UpdateAndRender(dl, { 400.0f, 300.0f }, 1.0f / 60.0f);
            CHECK(!dl.GetPrimitives().empty()); // Procedural ambient fallback renders mist primitives!
            const std::string saved = UIMarkup::SaveXmlString(*vid);
            CHECK(saved.find("<Video") != std::string::npos && saved.find("assets/smoke.mp4") != std::string::npos);
        }
    }

#ifdef NOXUI_HAS_EDITOR_TESTS
    // 7. Studio Interactivity panel (RailInteractivity, BtnAddCommonStates, BtnAddTrigger) & Locked canvas hit-test
    {
        UIContext ctx;
        ctx.SetTheme(Editor::CreateStudioTheme(false));
        auto ws = CreateRef<Editor::UIEditorWorkspace>();
        ctx.SetRoot(ws);
        const UIVec2 vp{ 1600.0f, 900.0f };
        UIDrawList dl;
        auto pump = [&]() { ctx.UpdateAndRender(dl, vp, 1.0f / 60.0f); };
        auto clickElem = [&](UIElement* el) {
            if (!el) return;
            const UIVec2 c = (el->GetBounds().Min + el->GetBounds().Max) * 0.5f;
            ctx.OnPointerMove(c);
            ctx.OnPointerDown(c, UIMouseButton::Left);
            ctx.OnPointerUp(c, UIMouseButton::Left);
            pump();
        };
        pump();

        UIElement* railInter = UIDataContext::FindByName(ws.get(), "RailInteractivity");
        CHECK(railInter != nullptr);
        clickElem(railInter);

        UIElement* sel = ws->GetSelected();
        CHECK(sel != nullptr);
        const size_t beforeGroups = sel ? sel->VisualStateGroups.size() : 0;
        const size_t beforeTriggers = sel ? sel->Triggers.size() : 0;

        UIElement* btnCommon = UIDataContext::FindByName(ws.get(), "BtnAddCommonStates");
        CHECK(btnCommon != nullptr);
        clickElem(btnCommon);
        CHECK(sel && sel->VisualStateGroups.size() == beforeGroups + 1);

        // Re-fetch after RebuildInteractivityPanel()
        UIElement* btnTrigger = UIDataContext::FindByName(ws.get(), "BtnAddTrigger");
        CHECK(btnTrigger != nullptr);
        clickElem(btnTrigger);
        CHECK(sel && sel->Triggers.size() == beforeTriggers + 1);

        // Locked element must be skipped by canvas click selection
        auto root = ws->GetDocumentRoot();
        CHECK(root != nullptr);
        if (root && !root->GetChildren().empty())
        {
            UIElement* child = root->GetChildren()[0].get();
            child->Locked = true;
            ws->SelectElement(root.get());
            pump();
            const UIVec2 childCenter = (child->GetBounds().Min + child->GetBounds().Max) * 0.5f;
            ctx.OnPointerMove(childCenter);
            ctx.OnPointerDown(childCenter, UIMouseButton::Left);
            ctx.OnPointerUp(childCenter, UIMouseButton::Left);
            pump();
            CHECK(ws->GetSelected() != child);
            child->Locked = false;
        }
    }
#endif
}

static void TestThorVGAndLottie()
{
    // 1. ThorVG SVG rasterization (gradients + compound shapes)
#ifdef NOXUI_HAS_THORVG
    CHECK(UISvg::IsThorVGEnabled());
#endif
    {
        const char* svg = R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="128" height="128" viewBox="0 0 128 128">
  <defs>
    <linearGradient id="g1" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0%" stop-color="#FF4488" />
      <stop offset="100%" stop-color="#4488FF" />
    </linearGradient>
  </defs>
  <rect x="8" y="8" width="112" height="112" rx="20" fill="url(#g1)" />
  <circle cx="64" cy="64" r="24" fill="#FFFFFF" />
</svg>)svg";
        UISvgImage img;
        CHECK(UISvg::RasterizeString(svg, 64, img));
        CHECK(img.Width == 64 && img.Height == 64 && img.PixelsRGBA8.size() == 64u * 64u * 4u);
        // Center pixel should be white (circle)
        const size_t cIdx = (32u * 64u + 32u) * 4u;
        CHECK(img.PixelsRGBA8[cIdx + 0] > 200 && img.PixelsRGBA8[cIdx + 3] > 200);
    }

    // 2. <Lottie> widget inline JSON load, playback advancement & XML round-trip
    {
        static const char* kMiniLottie = R"({
  "v": "5.7.4", "fr": 30, "ip": 0, "op": 60, "w": 64, "h": 64, "nm": "Dot", "ddd": 0, "assets": [],
  "layers": [{
    "ddd": 0, "ind": 1, "ty": 4, "nm": "Circle", "sr": 1,
    "ks": { "o": {"a":0,"k":100}, "r": {"a":0,"k":0}, "p": {"a":0,"k":[32,32,0]}, "a": {"a":0,"k":[0,0,0]}, "s": {"a":0,"k":[100,100,100]} },
    "ao": 0,
    "shapes": [
      { "ty": "el", "p": {"a":0,"k":[0,0]}, "s": {"a":0,"k":[32,32]}, "nm": "Ellipse" },
      { "ty": "fl", "c": {"a":0,"k":[0.9,0.2,0.4,1]}, "o": {"a":0,"k":100}, "nm": "Fill" }
    ],
    "ip": 0, "op": 60, "st": 0
  }]
})";
        auto lottie = MakeUI<UILottie>();
        const bool loaded = lottie->SetJsonString(kMiniLottie);
#ifdef NOXUI_HAS_THORVG
        CHECK(loaded);
        CHECK(lottie->IsLoaded());
        CHECK(lottie->GetTotalFrames() >= 59.0f);
        CHECK(lottie->GetDuration() >= 1.5f);

        UIContext ctx;
        ctx.SetTheme(UITheme::CreateDefault());
        ctx.SetRoot(lottie);
        UIDrawList dl;
        ctx.UpdateAndRender(dl, { 128.0f, 128.0f }, 0.5f);
        CHECK(lottie->GetCurrentFrame() > 10.0f);
        CHECK(lottie->GetProgress() > 0.15f);
#else
        (void)loaded;
#endif
        std::string err;
        Ref<UIElement> xmlEl = UIMarkup::LoadXmlString(
            R"(<Lottie Name="AnimBadge" Src="assets/anim.json" Playing="true" Loop="true" AutoReverse="true" Speed="1.5" RenderResolution="128" Stretch="Uniform" />)", &err);
        auto* xmlLot = dynamic_cast<UILottie*>(xmlEl.get());
        CHECK(xmlLot != nullptr && err.empty());
        if (xmlLot)
        {
            CHECK(xmlLot->GetSource() == "assets/anim.json");
            CHECK(xmlLot->Playing && xmlLot->Loop && xmlLot->AutoReverse);
            CHECK(Near(xmlLot->Speed, 1.5f) && xmlLot->RenderResolution == 128u);
            const std::string saved = UIMarkup::SaveXmlString(*xmlLot);
            CHECK(saved.find("<Lottie") != std::string::npos);
            CHECK(saved.find("AutoReverse=\"true\"") != std::string::npos);
            CHECK(saved.find("RenderResolution=\"128\"") != std::string::npos);
        }
    }

    // 3. LoadStoryboardJson accepts verbose Keyframes/Time/Value/Easing schema
    {
        const char* verboseJson = R"({
  "Name": "Details_In",
  "Duration": 1.5,
  "Loop": false,
  "AutoReverse": false,
  "Tracks": [
    {
      "Target": "Panel",
      "Property": "Opacity",
      "Keyframes": [
        { "Time": 0.0, "Value": 0.0, "Easing": "Linear" },
        { "Time": 0.4, "Value": 1.0, "Easing": "EaseOutExpo" }
      ]
    }
  ]
})";
        UIStoryboard sb;
        std::string err;
        CHECK(LoadStoryboardJson(verboseJson, sb, &err));
        CHECK(sb.Name == "Details_In" && sb.Tracks.size() == 1);
        CHECK(sb.Tracks[0].Keyframes.size() == 2);
        CHECK(Near(sb.Tracks[0].Keyframes[1].Time, 0.4f));
        CHECK(Near(sb.Tracks[0].Keyframes[1].Value, 1.0f));
        CHECK(sb.Tracks[0].Keyframes[1].Easing == UIEasing::EaseOutExpo);
    }
}

static void TestVideoStreamingAndFFmpeg()
{
    // 1. Reusable GPU texture streaming & zero-leak cleanup on UIVideo
    {
        struct MockDecoder final : IUIVideoDecoder
        {
            int Frame = 0;
            bool Open(const std::string&, bool) override { Frame = 0; return true; }
            bool Advance(float, std::vector<uint8_t>& outRgba8, uint32_t& outW, uint32_t& outH) override
            {
                outW = 16; outH = 16;
                outRgba8.assign(16u * 16u * 4u, static_cast<uint8_t>((++Frame * 37) & 0xFF));
                return true;
            }
            void Reset() override { Frame = 0; }
        };

        int uploadCount = 0;
        int updateCount = 0;
        int destroyCount = 0;
        UIImage::SetTextureUploader([&](uint32_t, uint32_t, const void*, bool) -> UITextureID {
            ++uploadCount;
            return static_cast<UITextureID>(100 + uploadCount);
        });
        UIImage::SetTextureUpdater([&](UITextureID, uint32_t, uint32_t, const void*) -> bool {
            ++updateCount;
            return true;
        });
        UIImage::SetTextureDestroyer([&](UITextureID) { ++destroyCount; });
        UIVideo::SetDecoderFactory([]() { return std::make_unique<MockDecoder>(); });

        {
            auto vid = MakeUI<UIVideo>("mock.mp4");
            vid->Playing = true;
            UIContext ctx;
            ctx.SetTheme(UITheme::CreateDefault());
            ctx.SetRoot(vid);
            UIDrawList dl;
            for (int i = 0; i < 5; ++i)
                ctx.UpdateAndRender(dl, { 320.0f, 180.0f }, 1.0f / 60.0f);
            CHECK(vid->IsDecoded());
            CHECK(vid->GetDecodedFrameCount() == 5u);
            CHECK(uploadCount == 1);  // Only 1 GPU texture allocated!
            CHECK(updateCount == 4);  // Subsequent 4 frames updated in-place!
            CHECK(destroyCount == 0);
        }
        CHECK(destroyCount == 1);     // Destroyed cleanly on ~UIVideo()!

        UIVideo::SetDecoderFactory({});
        UIImage::SetTextureUploader({});
        UIImage::SetTextureUpdater({});
        UIImage::SetTextureDestroyer({});
    }

#ifdef NOXUI_HAS_FFMPEG
    // 2. FFmpeg (LGPL) backend init & graceful missing-file handling
    {
        NoxUI_VideoFFmpeg_Init(512u);
        auto vid = MakeUI<UIVideo>("nonexistent_video_file_12345.mp4");
        CHECK(!vid->IsDecoded());
        NoxUI_VideoFFmpeg_Shutdown();
    }
#endif
}

static void TestUIDocumentV2BinaryBundleRoundTrip()
{
    using namespace NoxUI;
    const char* xml = R"(
        <VStack Name="HudRoot" Padding="16">
            <VisualStateGroup Name="CommonStates">
                <VisualState Name="Hover" Storyboard="PulseAnim">
                    <Setter Target="TitleLbl" Property="Opacity" Value="0.75" />
                </VisualState>
            </VisualStateGroup>
            <Trigger Event="DataEquals" Binding="Alert" Value="true">
                <Action Kind="PlayStoryboard" Value="PulseAnim" />
            </Trigger>
            <Label Name="TitleLbl" Text="{Binding PlayerName}" />
            <Button Name="PlayBtn" Text="Start" Command="StartGame" />
        </VStack>
    )";

    UIDocument src;
    std::string err;
    CHECK(src.LoadFromXmlAndSidecars(xml, {}, ".accent { border-width: 2px; }", R"({"PlayerName":"Aria","Scores":[{"Name":"A","Pts":"100"}]})", &err));
    CHECK(src.Root != nullptr);
    if (!src.Root) return;

    src.Storyboard.Name = "Intro";
    src.Storyboard.Duration = 1.5f;
    src.Storyboard.Loop = false;
    src.Storyboard.FindOrAddTrack("TitleLbl", UIAnimProp::Opacity).SetKeyframe(0.0f, 0.0f);
    src.Storyboard.FindOrAddTrack("TitleLbl", UIAnimProp::Opacity).SetKeyframe(1.5f, 1.0f, UIEasing::EaseOutCubic);

    UIStoryboard pulse;
    pulse.Name = "PulseAnim";
    pulse.Duration = 0.8f;
    pulse.Loop = true;
    pulse.AutoReverse = true;
    pulse.FindOrAddTrack("PlayBtn", UIAnimProp::ScaleX).SetKeyframe(0.0f, 1.0f);
    pulse.FindOrAddTrack("PlayBtn", UIAnimProp::ScaleX).SetKeyframe(0.4f, 1.1f);
    src.Storyboards.push_back(pulse);

    std::vector<uint8_t> bundle;
    CHECK(src.CookToBinary(bundle, true));
    CHECK(bundle.size() > 16);
    CHECK(bundle[0] == 'N' && bundle[1] == 'U' && bundle[2] == 'I' && bundle[3] == 'D');

    UIDocument dst;
    CHECK(dst.LoadFromBytes(bundle.data(), bundle.size(), &err));
    CHECK(dst.Root != nullptr && err.empty());
    if (!dst.Root) return;

    // VisualStateGroups & Triggers survived binary v2 cooking
    CHECK(dst.Root->VisualStateGroups.size() == 1);
    if (dst.Root->VisualStateGroups.size() == 1)
    {
        CHECK(dst.Root->VisualStateGroups[0].Name == "CommonStates");
        CHECK(dst.Root->VisualStateGroups[0].States.size() == 1);
        CHECK(dst.Root->VisualStateGroups[0].States[0].StoryboardName == "PulseAnim");
        CHECK(dst.Root->VisualStateGroups[0].States[0].Setters.size() == 1);
        CHECK(dst.Root->VisualStateGroups[0].States[0].Setters[0].TargetName == "TitleLbl");
    }
    CHECK(dst.Root->Triggers.size() == 1);
    if (dst.Root->Triggers.size() == 1)
    {
        CHECK(dst.Root->Triggers[0].Event == UITriggerEvent::DataEquals);
        CHECK(dst.Root->Triggers[0].BindingKey == "Alert");
        CHECK(dst.Root->Triggers[0].CompareValue == "true");
        CHECK(dst.Root->Triggers[0].Actions.size() == 1);
        CHECK(dst.Root->Triggers[0].Actions[0].Kind == UIActionKind::PlayStoryboard);
    }

    // Storyboards, CSS, and SampleData survived binary v2 cooking
    CHECK(dst.Storyboard.Name == "Intro" && dst.Storyboard.Tracks.size() == 1 && Near(dst.Storyboard.Duration, 1.5f));
    CHECK(dst.Storyboards.size() == 1 && dst.Storyboards[0].Name == "PulseAnim" && dst.Storyboards[0].Loop && dst.Storyboards[0].AutoReverse);
    CHECK(dst.Css == ".accent { border-width: 2px; }");
    CHECK(dst.SampleData.Get("PlayerName") == "Aria");
    CHECK(dst.SampleData.GetItems("Scores") != nullptr && dst.SampleData.GetItems("Scores")->size() == 1);

    // Verify bindings still work after binary load
    dst.SampleData.ApplyToTree(dst.Root.get());
    auto* lbl = UIMarkup::FindByName<UILabel>(*dst.Root, "TitleLbl");
    CHECK(lbl != nullptr && lbl->Text == "Aria");
}

// SVG line icons (UISvgIcons, Lucide-style files) and the built-in rasterizer's stroke caps / joins / rounded rects.
static void TestSvgIconsAndStrokeCaps()
{
    using namespace NoxUI;
    const auto alphaAt = [](const UISvgImage& img, uint32_t x, uint32_t y) { return img.PixelsRGBA8[(y * img.Width + x) * 4u + 3u]; };

    // Round caps reach half the stroke width past the end; butt caps stop at it.
    {
        const char* round = R"(<svg viewBox="0 0 24 24"><path d="M6 12 L18 12" stroke="#fff" stroke-width="4" stroke-linecap="round" fill="none"/></svg>)";
        const char* butt = R"(<svg viewBox="0 0 24 24"><path d="M6 12 L18 12" stroke="#fff" stroke-width="4" fill="none"/></svg>)";
        UISvgImage a, b;
        CHECK(UISvg::RasterizeString(round, 24, a) && a.Width == 24 && a.Height == 24);
        CHECK(UISvg::RasterizeString(butt, 24, b) && b.Width == 24 && b.Height == 24);
        CHECK(alphaAt(a, 4, 12) > 128); // 1.5 past the end, inside the round cap
        CHECK(alphaAt(b, 4, 12) == 0);
        CHECK(alphaAt(a, 12, 12) == 255 && alphaAt(b, 12, 12) == 255);
        // A zero-length round-capped line is a dot (Lucide's gamepad buttons).
        const char* dot = R"(<svg viewBox="0 0 24 24"><path d="M12 12h.01" stroke="#fff" stroke-width="4" stroke-linecap="round" fill="none"/></svg>)";
        UISvgImage d;
        CHECK(UISvg::RasterizeString(dot, 24, d) && alphaAt(d, 12, 12) > 200);
    }
    // <rect rx>: the corners are cut round.
    {
        const char* svg = R"(<svg viewBox="0 0 24 24"><rect x="0" y="0" width="24" height="24" rx="8" fill="#fff"/></svg>)";
        UISvgImage img;
        CHECK(UISvg::RasterizeString(svg, 24, img));
        CHECK(alphaAt(img, 0, 0) == 0 && alphaAt(img, 23, 23) == 0);
        CHECK(alphaAt(img, 12, 12) == 255 && alphaAt(img, 12, 0) == 255);
    }
    // PrepareSvg: currentColor turns white, the stroke width is replaced (and kept when 0).
    {
        const std::string src = R"(<svg stroke="currentColor" stroke-width="2"><path d="M1 1"/></svg>)";
        const std::string out = UISvgIcons::PrepareSvg(src, 1.5f);
        CHECK(out.find("currentColor") == std::string::npos && out.find("#ffffff") != std::string::npos);
        CHECK(out.find("stroke-width=\"1.5\"") != std::string::npos && out.find("stroke-width=\"2\"") == std::string::npos);
        CHECK(UISvgIcons::PrepareSvg(src, 0.0f).find("stroke-width=\"2\"") != std::string::npos);
    }
    // Icon sets: lookup, one texture per pixel size, a stroke change updates the same texture, fingerprint lists upload nothing.
    {
        const std::filesystem::path dir = std::filesystem::temp_directory_path() / "noxui_svgicons_test";
        std::filesystem::create_directories(dir);
        {
            std::ofstream f(dir / "minus.svg", std::ios::binary);
            f << R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M5 12h14"/></svg>)";
        }
        int uploads = 0, updates = 0;
        UIImage::SetTextureUploader([&](uint32_t, uint32_t, const void*, bool) { return static_cast<UITextureID>(100 + uploads++); });
        UIImage::SetTextureUpdater([&](UITextureID, uint32_t, uint32_t, const void*) { ++updates; return true; });

        UISvgIcons& icons = UISvgIcons::Get();
        CHECK(!icons.AddIconSet("testset", dir / "missing"));
        CHECK(icons.AddIconSet("testset", dir));
        CHECK(icons.Has("testset:minus"));
        CHECK(!icons.Has("testset:plus") && !icons.Has("minus") && !icons.Has("otherset:minus") && !icons.Has("testset:../minus"));

        const UISvgIcons::Image* a = icons.Find("testset:minus", 16);
        CHECK(a && a->Width == 16 && a->Height == 16 && a->Texture == 100 && uploads == 1);
        CHECK(icons.Find("testset:minus", 16) == a && uploads == 1);
        const UISvgIcons::Image* big = icons.Find("testset:minus", 32);
        CHECK(big && big->Texture == 101 && uploads == 2);
        const UISvgIcons::Image* thin = icons.Find("testset:minus", 16, 1.0f);
        CHECK(thin == a && thin->Texture == 100 && updates == 1 && uploads == 2);
        CHECK(icons.Find("testset:plus", 16) == nullptr);

        UIDrawList dl;
        dl.Clear({ 200.0f, 200.0f });
        dl.SetRasterScale(2.0f);
        CHECK(icons.Draw(dl, "testset:minus", { 10.0f, 10.0f }, { 26.0f, 26.0f }, { 1.0f, 1.0f, 1.0f, 1.0f }));
        CHECK(dl.GetPrimitives().size() == 1 && uploads == 2); // 16 units at raster scale 2: the 32-pixel image made above
        UIDrawList fp;
        fp.Clear({ 200.0f, 200.0f });
        fp.SetFingerprintOnly(true);
        const int before = uploads;
        CHECK(icons.Draw(fp, "testset:minus", { 0.0f, 0.0f }, { 48.0f, 48.0f }, { 1.0f, 1.0f, 1.0f, 1.0f }));
        CHECK(fp.GetPrimitives().size() == 1 && uploads == before);

        UIImage::SetTextureUploader({});
        UIImage::SetTextureUpdater({});
        icons.ClearImages();
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
}

// Theme settings (non-colour switches: "settings:" in YAML, "@settings" in the CSS-like syntax) and the OnAccent token.
static void TestButtonIcons()
{
    using namespace NoxUI;
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "noxui_buttonicons_test";
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "save.svg", std::ios::binary);
        f << R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M5 12h14"/></svg>)";
    }
    int uploads = 0;
    UIImage::SetTextureUploader([&](uint32_t, uint32_t, const void*, bool) { return static_cast<UITextureID>(500 + uploads++); });
    CHECK(UISvgIcons::Get().AddIconSet("btnset", dir));
    UIButton::SetDefaultIconResolver([](std::string_view text) { return text == "Save" ? std::string("btnset:save") : std::string(); });

    UIContext ctx;
    ctx.SetTheme(UITheme::CreateDefault());
    Ref<UIButton> autoIcon, plain, noAuto, iconOnly, explicitIcon, row;
    auto root = VStack(4.0f, {
        Button("Save").RefOut(autoIcon),
        Button("Other").RefOut(plain),
        Button("Save").NoAutoIcon().RefOut(noAuto),
        Button().Icon("btnset:save").RefOut(iconOnly),
        Button("Other").Icon("btnset:save").RefOut(explicitIcon),
        Button("Save").Style("MenuItem").RefOut(row) // only "Button" buttons ask the resolver
    }).Padding(10.0f).Get();
    ctx.SetRoot(root);
    UIDrawList dl;
    ctx.UpdateAndRender(dl, { 600.0f, 400.0f }, 1.0f / 60.0f);

    CHECK(autoIcon->ResolvedIcon() == "btnset:save");
    CHECK(plain->ResolvedIcon().empty());
    CHECK(noAuto->ResolvedIcon().empty());
    CHECK(iconOnly->ResolvedIcon() == "btnset:save");
    CHECK(explicitIcon->ResolvedIcon() == "btnset:save");
    CHECK(row->ResolvedIcon().empty());

    // The icon (a little larger than the text) and its gap widen the button by the same amount as for any text.
    const float fontSize = ctx.GetTheme()->Resolve("Button", {}, {}, UIState::Normal, nullptr).FontSize;
    const float iconPx = std::round(std::max(12.0f, fontSize) * 1.0625f);
    const float gap = std::round(std::max(12.0f, fontSize) * 0.5f);
    CHECK(std::abs(autoIcon->GetDesiredSize().x - noAuto->GetDesiredSize().x - (iconPx + gap)) < 0.01f);
    CHECK(std::abs(explicitIcon->GetDesiredSize().x - plain->GetDesiredSize().x - (iconPx + gap)) < 0.01f);
    CHECK(iconOnly->GetDesiredSize().x >= iconPx);

    // One icon quad per button with an icon (three of them), drawn from the uploaded icon texture.
    int iconQuads = 0;
    for (const UIPrimitive& p : dl.GetPrimitives())
        if (p.textureIndex >= 500 && p.textureIndex < 500u + static_cast<uint32_t>(uploads))
            ++iconQuads;
    CHECK(iconQuads == 3);

    // A symbol button: the icon replaces its text where the resolver knows the symbol, the text stays where it does not.
    {
        UIButton::SetDefaultIconResolver([](std::string_view text) { return text == "X" ? std::string("btnset:save") : std::string(); });
        UIContext symCtx;
        symCtx.SetTheme(UITheme::CreateDefault());
        Ref<UIButton> known, unknown, normal;
        auto symRoot = HStack(4.0f, {
            Button("X").FixedSize(24.0f, 24.0f).Style("Ghost").RefOut(known),
            Button("?").FixedSize(24.0f, 24.0f).RefOut(unknown),
            Button("X").RefOut(normal) // not a symbol button: no icon for "X" (a resolver could give one)
        }).Get();
        known->IconReplacesText = true;
        unknown->IconReplacesText = true;
        symCtx.SetRoot(symRoot);
        UIDrawList sdl;
        symCtx.UpdateAndRender(sdl, { 300.0f, 100.0f }, 1.0f / 60.0f);
        CHECK(known->ResolvedIcon() == "btnset:save" && unknown->ResolvedIcon().empty());
        CHECK(known->GetChildren().size() == 1 && !known->GetChildren()[0]->Visible);    // the "X" text is hidden
        CHECK(unknown->GetChildren().size() == 1 && unknown->GetChildren()[0]->Visible); // the "?" text stays
        CHECK(normal->ResolvedIcon() == "btnset:save" && normal->GetChildren()[0]->Visible);
        int quads = 0;
        for (const UIPrimitive& p : sdl.GetPrimitives())
            if (p.textureIndex >= 500 && p.textureIndex < 500u + static_cast<uint32_t>(uploads))
            {
                ++quads;
                CHECK(p.bounds.z - p.bounds.x <= 24.01f); // shrunk into the 24 px button
            }
        CHECK(quads == 2);
    }

    UIButton::SetDefaultIconResolver({});
    UIImage::SetTextureUploader({});
    UISvgIcons::Get().ClearImages();
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

static void TestKeyChipAndCategorySidebar()
{
    using namespace NoxUI;
    // Key chip: the remove mark takes room at the right end; a click on it removes, a click elsewhere picks.
    {
        UIContext ctx;
        ctx.SetTheme(UITheme::CreateDefault());
        int removed = 0, picked = 0;
        Ref<UIKeyChip> chip(new UIKeyChip("Space", [&]() { ++removed; }));
        chip->OnClick = [&]() { ++picked; };
        Ref<UIKeyChip> plain(new UIKeyChip("Space"));
        auto root = HStack(8.0f, { Ref<UIElement>(chip), Ref<UIElement>(plain) }).Padding(10.0f).Get();
        ctx.SetRoot(root);
        UIDrawList dl;
        ctx.UpdateAndRender(dl, { 400.0f, 100.0f }, 1.0f / 60.0f);
        CHECK(chip->StyleClass == "KeyChip" && chip->ResolvedIcon().empty());
        CHECK(chip->GetDesiredSize().x > plain->GetDesiredSize().x + 10.0f);
        const UIRect r = chip->GetRemoveRect();
        CHECK(r.Width() > 0.0f && r.Max.x <= chip->GetBounds().Max.x && plain->GetRemoveRect().Width() == 0.0f);
        const UIVec2 onRemove = r.Center();
        ctx.OnPointerMove(onRemove);
        ctx.OnPointerDown(onRemove, UIMouseButton::Left);
        ctx.OnPointerUp(onRemove, UIMouseButton::Left);
        CHECK(removed == 1 && picked == 0);
        const UIVec2 onText{ chip->GetBounds().Min.x + 8.0f, chip->GetBounds().Center().y };
        ctx.OnPointerMove(onText);
        ctx.OnPointerDown(onText, UIMouseButton::Left);
        ctx.OnPointerUp(onText, UIMouseButton::Left);
        CHECK(removed == 1 && picked == 1);
    }
    // Category sidebar: picking, searching by name / keywords / the page's matches, group labels.
    {
        UIContext ctx;
        ctx.SetTheme(UITheme::CreateDefault());
        std::string selectedNow;
        std::string searched = "-";
        Ref<UICategorySidebar> bar(new UICategorySidebar({
            { "general", "General", "", "Project", "name version icon" },
            { "maps", "Maps & Modes", "", "Project", "startup scene" },
            { "input", "Input", "", "Engine", "keys gamepad" },
            { "physics", "Physics", "", "Engine", "gravity" },
        }, {}, [&](const std::string& id) { selectedNow = id; }));
        bar->OnSearchChanged = [&](const std::string& q) { searched = q; };
        bar->MatchCount = [](const UICategorySidebar::Item& item, const std::string& q) { return item.Id == "physics" && q == "fps" ? 2 : 0; };
        ctx.SetRoot(bar);
        UIDrawList dl;
        ctx.UpdateAndRender(dl, { 300.0f, 600.0f }, 1.0f / 60.0f);
        CHECK(bar->GetSelected() == "general"); // the first one when none is given
        CHECK(bar->GetVisibleIds().size() == 4);
        bar->SetSelected("input", true);
        CHECK(bar->GetSelected() == "input" && selectedNow == "input");
        bar->SetQuery("GAMEPAD", true);
        CHECK(bar->GetVisibleIds() == std::vector<std::string>{ "input" } && searched == "GAMEPAD");
        bar->SetQuery("map");
        CHECK(bar->GetVisibleIds() == std::vector<std::string>{ "maps" });
        bar->SetQuery("fps");
        CHECK(bar->GetVisibleIds() == std::vector<std::string>{ "physics" });
        bar->SetQuery("nothing at all");
        CHECK(bar->GetVisibleIds().empty());
        bar->SetQuery("");
        CHECK(bar->GetVisibleIds().size() == 4);
        // A new item list keeps the pick when it is still there, else takes the first.
        bar->SetItems({ { "physics", "Physics" }, { "audio", "Audio" } });
        CHECK(bar->GetSelected() == "physics");
        bar->SetItems({ { "audio", "Audio" } });
        CHECK(bar->GetSelected() == "audio");
        ctx.UpdateAndRender(dl, { 300.0f, 600.0f }, 1.0f / 60.0f);
    }
}

template <typename T>
static T* FindFirst(NoxUI::UIElement* element)
{
    if (!element)
        return nullptr;
    if (auto* found = dynamic_cast<T*>(element))
        return found;
    for (const auto& child : element->GetChildren())
        if (T* found = FindFirst<T>(child.get()))
            return found;
    return nullptr;
}

// Settings view: pages per category, search hides rows (Visibility) without fighting ShowWhen (Visible); row styles.
static void TestSettingsView()
{
    using namespace NoxUI;
    UIContext ctx;
    ctx.SetTheme(UITheme::CreateDefault());
    Ref<UISettingsView> view(new UISettingsView());
    view->RowStyle.Switches = true;
    view->RowStyle.SliderWithField = true;
    bool on = false;
    float value = 0.25f;
    std::string picked;
    view->OnSelect = [&](const std::string& id) { picked = id; };
    UIPropertyRows view1 = view->AddPage({ "view", "View" }, "View", "What the viewport shows.", "Longer help", &ctx);
    Ref<UIElement> bloomRow = view1.Check("Bloom", [&]() { return on; }, [&](bool v) { on = v; });
    UIPropertyRows details = view1.Group();
    Ref<UIElement> radius = details.Slider("Bloom Radius", [&]() { return value; }, [&](float v) { value = v; }, 0.0f, 1.0f);
    view1.ShowWhen(details.GetBody(), [&]() { return on; });
    UIPropertyRows shadows = view->AddPage({ "shadows", "Shadows" }, "Shadows", "");
    shadows.Check("Contact Shadows", []() { return true; }, [](bool) {});
    shadows.Note("Cascades are under Shadow Maps.");
    view->Finish();
    ctx.SetRoot(view);
    UIDrawList dl;
    ctx.UpdateAndRender(dl, { 900.0f, 600.0f }, 1.0f / 60.0f);
    CHECK(view->GetSelected() == "view");
    CHECK(details.GetStyle().Switches && details.GetStyle().SliderWithField); // groups take the page's style
    CHECK(!details.GetBody()->Visible);                                       // ShowWhen: Bloom off
    CHECK(dynamic_cast<UIToggleSwitch*>(FindFirst<UIToggleSwitch>(bloomRow.get())) != nullptr);
    CHECK(FindFirst<UISlider>(radius.get()) != nullptr && FindFirst<UIDragScalar>(radius.get()) != nullptr);

    // A value changed elsewhere shows in both the track and the field.
    value = 0.75f;
    on = true;
    ctx.UpdateAndRender(dl, { 900.0f, 600.0f }, 1.0f / 60.0f);
    CHECK(details.GetBody()->Visible);
    CHECK(std::abs(FindFirst<UISlider>(radius.get())->Value - 0.75f) < 1e-5f);
    CHECK(std::abs(FindFirst<UIDragScalar>(radius.get())->Value - 0.75f) < 1e-5f);
    CHECK(FindFirst<UIToggleSwitch>(bloomRow.get())->IsChecked());

    // Search: "contact" leaves only the Shadows page; the picked page moves there; rows are collapsed, not made invisible.
    CHECK(view->CountMatches("shadows", "CONTACT") == 1 && view->CountMatches("view", "contact") == 0);
    CHECK(view->CountMatches("view", "radius") == 1);                     // a group row's labels count for the group
    view->GetSidebar()->SetQuery("contact", true);
    ctx.UpdateAndRender(dl, { 900.0f, 600.0f }, 1.0f / 60.0f);
    CHECK(view->GetSelected() == "shadows" && picked == "shadows");
    CHECK(bloomRow->Visibility == UIVisibility::Collapsed && bloomRow->Visible);
    CHECK(details.GetBody()->Visibility == UIVisibility::Collapsed && details.GetBody()->Visible); // ShowWhen still says shown
    view->GetSidebar()->SetQuery("", true);
    CHECK(bloomRow->Visibility == UIVisibility::Visible);

    // A page that does not apply now: its rows greyed out, the reason under its title; the rows' own reasons are left alone.
    bool pathTracing = true;
    view->EnablePageWhen("view", [&]() { return !pathTracing; }, "Not used while the path tracer runs.");
    view->SetSelected("view");
    ctx.UpdateAndRender(dl, { 900.0f, 600.0f }, 1.0f / 60.0f);
    CHECK(!view1.GetBody()->IsEnabled());
    pathTracing = false;
    ctx.UpdateAndRender(dl, { 900.0f, 600.0f }, 1.0f / 60.0f);
    CHECK(view1.GetBody()->IsEnabled());

    // Built again: the pick and the search stay.
    view->GetSidebar()->SetQuery("shadow", true);
    view->Clear();
    view->AddPage({ "view", "View" }, "View", "");
    UIPropertyRows again = view->AddPage({ "shadows", "Shadows" }, "Shadows", "");
    again.Check("Shadows", []() { return true; }, [](bool) {});
    view->Finish();
    CHECK(view->GetSelected() == "shadows" && view->GetQuery() == "shadow");
    CHECK(view->GetSidebar()->GetVisibleIds() == std::vector<std::string>{ "shadows" });
    ctx.UpdateAndRender(dl, { 900.0f, 600.0f }, 1.0f / 60.0f);
}

// U9c: a settings page is one centred column; cards of rows (title row, dividers, search by title or row); a group's label once;
// rows with several editors; pick-one rows and picture cards; a segmented control with none picked; suffixes in fields.
// A setting's details (Group) are indented, but their editors start at the same x as the setting's own (the indent comes out of
// the label column), with a label column of a ratio and with a fixed one (label_min = label_max, the settings pages); an empty
// status line (Text) takes no room and a non-empty one does.
// A horizontal stack laid out one under the other (narrower than StackBelowWidth) with StackedFullWidth: its children span the
// whole width, their max width (MaxSize or the style's max_width) aside; side by side, or without the flag, the cap holds.
// A UIBadge given a theme class of its own ("Pill") is drawn by the style: its padding, height, solid fill and text colour; an
// image with CornerRadiusFromStyle takes its class's corners.
static void TestStyledBadge()
{
    using namespace NoxUI;
    UIContext ctx;
    ctx.SetTheme(UITheme::CreateDefault());
    UIDrawList dl;
    Ref<UIStackBox> row(new UIStackBox(UIOrientation::Horizontal, 8.0f));
    Ref<UIBadge> pill(new UIBadge("Sample"));
    pill->StyleClass = "Pill";
    Ref<UIBadge> tint(new UIBadge("Old"));
    Ref<UIImage> image(new UIImage(kInvalidTextureID, { 96.0f, 54.0f }));
    image->StyleClass = "Pill";
    image->CornerRadiusFromStyle = true;
    row->AddChild(pill);
    row->AddChild(tint);
    row->AddChild(image);
    ctx.SetRoot(row);
    ctx.UpdateAndRender(dl, { 600.0f, 200.0f }, 1.0f / 60.0f);
    ctx.UpdateAndRender(dl, { 600.0f, 200.0f }, 1.0f / 60.0f);
    const UIStyleBox pillStyle = ctx.GetTheme()->Resolve("Pill", "", UIState::Normal);
    CHECK(std::abs(pill->Padding.Left - pillStyle.Padding.Left) < 0.01f && pill->DrawBackground);
    CHECK(std::abs(pill->GetBounds().Height() - 24.0f) < 0.5f);
    const auto* label = dynamic_cast<const UILabel*>(pill->GetChildren().at(0).get());
    CHECK(label && label->UseColorOverride && label->ColorOverride == pillStyle.TextColor);
    CHECK(!tint->DrawBackground); // (no class of its own: the tinted pill as before)
    bool solidFill = false;
    for (const auto& primitive : dl.GetPrimitives())
        if (primitive.color0 == glm::vec4(pillStyle.FillColor))
            solidFill = true;
    CHECK(solidFill);
}

static void TestStackedFullWidth()
{
    using namespace NoxUI;
    for (const bool flag : { false, true })
    {
        UIContext ctx;
        ctx.SetTheme(UITheme::CreateDefault());
        UIDrawList dl;
        Ref<UIStackBox> row(new UIStackBox(UIOrientation::Horizontal, 10.0f));
        row->WidthMode = UISizeMode::Fill;
        row->StackBelowWidth = 500.0f;
        row->StackedFullWidth = flag;
        Ref<UILabel> title(new UILabel("Projects"));
        Ref<UIElement> capped(new UIElement());
        capped->WidthMode = UISizeMode::Fill;
        capped->MaxSize.x = 200.0f;
        Ref<UIElement> styled(new UIElement());
        styled->WidthMode = UISizeMode::Fill;
        styled->InlineStyle.MaxWidth = 150.0f;
        row->AddChild(title);
        row->AddChild(capped);
        row->AddChild(styled);
        ctx.SetRoot(row);
        ctx.UpdateAndRender(dl, { 800.0f, 400.0f }, 1.0f / 60.0f);
        ctx.UpdateAndRender(dl, { 800.0f, 400.0f }, 1.0f / 60.0f);
        CHECK(capped->GetBounds().Width() <= 200.5f && styled->GetBounds().Width() <= 150.5f); // (side by side: capped either way)
        ctx.UpdateAndRender(dl, { 400.0f, 400.0f }, 1.0f / 60.0f);
        ctx.UpdateAndRender(dl, { 400.0f, 400.0f }, 1.0f / 60.0f);
        CHECK(capped->GetBounds().Min.y > title->GetBounds().Max.y - 0.5f); // (one under the other)
        if (flag)
            CHECK(std::abs(capped->GetBounds().Width() - 400.0f) < 0.5f && std::abs(styled->GetBounds().Width() - 400.0f) < 0.5f);
        else
            CHECK(capped->GetBounds().Width() <= 200.5f && styled->GetBounds().Width() <= 150.5f);
    }
}

// A wrap box takes its gaps from its style (gap, metric row_gap), and a one-value padding list ([8]) is 8 on every side.
static void TestWrapBoxStyleGap()
{
    using namespace NoxUI;
    const auto path = std::filesystem::temp_directory_path() / "noxui_wrap_gap_test.nstyle";
    {
        std::ofstream out(path);
        out << "styles:\n  Keys:\n    gap: 10\n    padding: [8]\n    metrics:\n      row_gap: 4\n";
    }
    Ref<UITheme> theme = UITheme::CreateDefault();
    CHECK(theme->LoadFromFile(path));
    std::filesystem::remove(path);
    const UIStyleBox keys = theme->Resolve("Keys", "", UIState::Normal);
    CHECK(keys.Padding.Left == 8.0f && keys.Padding.Top == 8.0f && keys.Padding.Right == 8.0f && keys.Padding.Bottom == 8.0f);

    UIContext ctx;
    ctx.SetTheme(theme);
    UIDrawList dl;
    Ref<UIWrapBox> box(new UIWrapBox(0.0f, 0.0f));
    box->StyleClass = "Keys";
    std::vector<Ref<UIElement>> chips;
    for (int i = 0; i < 3; ++i)
    {
        Ref<UIElement> chip(new UIElement());
        chip->WidthMode = UISizeMode::Fixed;
        chip->HeightMode = UISizeMode::Fixed;
        chip->FixedSize = { 100.0f, 20.0f };
        box->AddChild(chip);
        chips.push_back(chip);
    }
    ctx.SetRoot(box);
    ctx.UpdateAndRender(dl, { 230.0f, 200.0f }, 1.0f / 60.0f);
    ctx.UpdateAndRender(dl, { 230.0f, 200.0f }, 1.0f / 60.0f);
    CHECK(std::abs(chips[1]->GetBounds().Min.x - chips[0]->GetBounds().Max.x - 10.0f) < 0.5f); // (gap between chips)
    CHECK(std::abs(chips[2]->GetBounds().Min.y - chips[0]->GetBounds().Max.y - 4.0f) < 0.5f);  // (row_gap between lines)
}

static void TestIndentedRowsLineUp()
{
    using namespace NoxUI;
    for (const bool fixedLabel : { false, true })
    {
        UIContext ctx;
        ctx.SetTheme(UITheme::CreateDefault());
        UIDrawList dl;
        Ref<UIStackBox> body(new UIStackBox(UIOrientation::Vertical, 0.0f));
        body->WidthMode = UISizeMode::Fill;
        UIPropertyRows rows(body, &ctx);
        UIPropertyRows::Style style;
        if (fixedLabel)
            style.MinLabelWidth = style.MaxLabelWidth = 200.0f;
        rows.SetStyle(style);
        bool on = true;
        float bias = 0.5f;
        std::string status;
        Ref<UIElement> parent = rows.Check("Shadows", [&]() { return on; }, [&](bool v) { on = v; });
        UIPropertyRows details = rows.Group();
        Ref<UIElement> child = details.Slider("Depth Bias", [&]() { return bias; }, [&](float v) { bias = v; }, 0.0f, 2.0f);
        UIPropertyRows deeper = details.Group();
        Ref<UIElement> grandChild = deeper.Slider("Normal Bias", [&]() { return bias; }, [&](float v) { bias = v; }, 0.0f, 2.0f);
        Ref<UIElement> line = rows.Text([&]() { return status; });
        ctx.SetRoot(body);
        ctx.UpdateAndRender(dl, { 900.0f, 600.0f }, 1.0f / 60.0f);
        ctx.UpdateAndRender(dl, { 900.0f, 600.0f }, 1.0f / 60.0f);
        auto valueX = [](const Ref<UIElement>& row) { return row->GetChildren().at(1)->GetBounds().Min.x; };
        CHECK(std::abs(child->GetBounds().Min.x - parent->GetBounds().Min.x - 14.0f) < 0.5f); // (indented: the theme's PropertyGroup padding)
        CHECK(std::abs(grandChild->GetBounds().Min.x - parent->GetBounds().Min.x - 28.0f) < 0.5f);
        CHECK(std::abs(valueX(child) - valueX(parent)) < 0.5f);
        CHECK(std::abs(valueX(grandChild) - valueX(parent)) < 0.5f);
        CHECK(line->IsCollapsed());
        status = "Needs ray tracing.";
        ctx.UpdateAndRender(dl, { 900.0f, 600.0f }, 1.0f / 60.0f);
        ctx.UpdateAndRender(dl, { 900.0f, 600.0f }, 1.0f / 60.0f);
        CHECK(!line->IsCollapsed() && line->GetBounds().Height() > 10.0f);
    }
}

static void TestStackWhenCramped()
{
    // A row stacks its label above an editor whose MinimumWidth does not fit beside it (three number fields), never above one that
    // shrinks without losing anything (a button showing a name), and only with StackWhenCramped (stack_cramped) on.
    using namespace NoxUI;
    for (const bool cramped : { true, false })
    {
        UIContext ctx;
        ctx.SetTheme(UITheme::CreateDefault());
        UIDrawList dl;
        Ref<UIStackBox> body(new UIStackBox(UIOrientation::Vertical, 0.0f));
        body->WidthMode = UISizeMode::Fill;
        UIPropertyRows rows(body, &ctx);
        Ref<UIStackBox> xyz(new UIStackBox(UIOrientation::Horizontal, 4.0f));
        for (const char* axis : { "X", "Y", "Z" })
        {
            Ref<UIDragScalar> field(new UIDragScalar(35.5f));
            field->Prefix = axis;
            field->MinSize.x = 70.0f;
            xyz->AddChild(field);
        }
        Ref<UIButton> wide(new UIButton("bistro_LMBR_00_Glass_Wine_Long_Name.nmat")); // (a name: it elides in its middle)
        wide->TextElide = UITextElide::Middle;
        wide->AutoIcon = false;
        Ref<UIElement> vectorRow = rows.Row("Location", xyz);
        Ref<UIElement> buttonRow = rows.Row("Mode", wide);
        for (const Ref<UIElement>& row : { vectorRow, buttonRow })
            static_cast<UIPropertyRow*>(row.get())->StackWhenCramped = cramped;
        ctx.SetRoot(body);
        auto stacked = [](const Ref<UIElement>& row)
        {
            const auto& c = row->GetChildren();
            return c.at(1)->GetBounds().Min.y >= c.at(0)->GetBounds().Max.y - 0.5f;
        };
        for (const float width : { 300.0f, 900.0f })
        {
            ctx.UpdateAndRender(dl, { width, 600.0f }, 1.0f / 60.0f);
            ctx.UpdateAndRender(dl, { width, 600.0f }, 1.0f / 60.0f);
            CHECK(xyz->MinimumWidth() >= 3.0f * 70.0f + 8.0f - 0.5f);
            CHECK(stacked(vectorRow) == (cramped && width < 400.0f));
            CHECK(!stacked(buttonRow));
            CHECK(wide->MinimumWidth() < 1.0f);
        }
    }
}

static void TestButtonMinimumWidth()
{
    // An action button's minimum is its label and at most min_pad (6) of padding a side; its desired width keeps the full padding.
    using namespace NoxUI;
    UIContext ctx;
    ctx.SetTheme(UITheme::CreateDefault());
    UIDrawList dl;
    Ref<UIButton> edit(new UIButton("Edit"));
    edit->AutoIcon = false;
    Ref<UIStackBox> root(new UIStackBox(UIOrientation::Vertical, 0.0f));
    root->AddChild(edit);
    ctx.SetRoot(root);
    ctx.UpdateAndRender(dl, { 400.0f, 200.0f }, 1.0f / 60.0f);
    const float label = UILabel::MeasureText("Edit", nullptr, edit->GetStyle().FontSize).x;
    CHECK(edit->MinimumWidth() >= label - 0.5f);
    CHECK(edit->MinimumWidth() <= label + 12.5f);
    CHECK(edit->MinimumWidth() <= edit->GetDesiredSize().x + 0.5f);
}

static void TestSettingsCardsAndChoices()
{
    using namespace NoxUI;
    UIContext ctx;
    ctx.SetTheme(UITheme::CreateDefault());
    UIDrawList dl;
    auto click = [&](UIElement* element)
    {
        const UIVec2 at = element->GetBounds().Center();
        ctx.OnPointerMove(at);
        ctx.OnPointerDown(at, UIMouseButton::Left);
        ctx.OnPointerUp(at, UIMouseButton::Left);
        ctx.UpdateAndRender(dl, { 2000.0f, 900.0f }, 1.0f / 60.0f);
    };

    Ref<UISettingsView> view(new UISettingsView());
    std::string name = "Game", company = "Nox";
    int width = 1920, height = 1080;
    // Pages added out of their groups' order: each group's label shows once, its items together.
    UIPropertyRows description = view->AddPage({ "description", "Description", "", "Project" }, "Description", "What players see.");
    UIPropertyRows rendering = view->AddPage({ "rendering", "Rendering", "", "Engine" }, "Rendering", "");
    UIPropertyRows game = view->AddPage({ "game", "Packaged Game", "", "Project" }, "Packaged Game", "");
    UIPropertyRows gameCard = description.Card("Game", "lucide:gamepad-2", []() { return std::string("2 fields"); });
    Ref<UIElement> nameRow = gameCard.String("Display Name", &name);
    Ref<UIElement> companyRow = gameCard.String("Company", &company);
    UIPropertyRows iconCard = description.Card("Icon");
    Ref<UIElement> iconRow = iconCard.Note("No icon yet.");
    rendering.Note("Quality");
    UIPropertyRows window = game.Card("Window");
    Ref<UIDragScalar> w = UIPropertyRows::IntField([&]() { return width; }, [&](int v) { width = v; }, 320, 16384);
    Ref<UIDragScalar> h = UIPropertyRows::IntField([&]() { return height; }, [&](int v) { height = v; }, 240, 16384);
    w->Suffix = "width";
    Ref<UILabel> times(new UILabel("x"));
    Ref<UIElement> resolution = window.Row("Resolution", { w, times, h });
    view->Finish();
    ctx.SetRoot(view);
    ctx.UpdateAndRender(dl, { 2000.0f, 900.0f }, 1.0f / 60.0f);
    ctx.UpdateAndRender(dl, { 2000.0f, 900.0f }, 1.0f / 60.0f);

    CHECK(view->GetSidebar()->GetVisibleIds() == (std::vector<std::string>{ "description", "game", "rendering" }));
    int groupLabels = 0;
    std::function<void(UIElement*)> countLabels = [&](UIElement* e)
    {
        if (auto* label = dynamic_cast<UILabel*>(e); label && (label->Text == "PROJECT" || label->Text == "ENGINE"))
            ++groupLabels;
        for (const auto& child : e->GetChildren())
            countLabels(child.get());
    };
    countLabels(view->GetSidebar().get());
    CHECK(groupLabels == 2);

    // The page column: the theme's max_width, centred in the page area (the default theme: 880).
    UIElement* page = description.GetBody()->GetParent();
    CHECK(page && page->StyleClass == "SettingsPage");
    const UIRect& sidebar = view->GetSidebar()->GetBounds();
    const float areaMin = sidebar.Max.x, areaMax = 2000.0f;
    CHECK(std::abs(page->GetBounds().Width() - 880.0f) < 0.5f);
    const float left = page->GetBounds().Min.x - areaMin, right = areaMax - page->GetBounds().Max.x;
    CHECK(std::abs(left - right) < 30.0f && left > 300.0f); // (centred; the scroll bar's room aside)

    // A card: its padding from the style, a title row, the rows inside with the card's width.
    UIElement* card = gameCard.GetCard().get();
    CHECK(card->StyleClass == "SettingsCard" && card->GetChildren().size() == 3);
    CHECK(std::abs(card->Padding.Left - 16.0f) < 0.01f);          // (the default theme's SettingsCard padding)
    CHECK(std::abs(card->GetChildren().front()->GetBounds().Height() - 44.0f) < 0.5f); // title row height
    CHECK(nameRow->GetBounds().Min.x >= card->GetBounds().Min.x + 15.5f && nameRow->GetBounds().Max.x <= card->GetBounds().Max.x - 15.5f);
    CHECK(FindFirst<UILabel>(card->GetChildren().front().get()) != nullptr);

    // Two editors in a row share the value column.
    view->SetSelected("game");
    ctx.UpdateAndRender(dl, { 2000.0f, 900.0f }, 1.0f / 60.0f);
    CHECK(std::abs(w->GetBounds().Width() - h->GetBounds().Width()) < 1.0f && w->GetBounds().Width() > 100.0f);
    CHECK(h->GetBounds().Min.x > times->GetBounds().Max.x);
    // A suffix changes what the field draws (its key) and leaves its value alone.
    {
        UIStateHasher a, b;
        h->HashState(a);
        h->Suffix = "height";
        h->HashState(b);
        CHECK(a.Value() != b.Value());
    }

    view->SetSelected("description");
    ctx.UpdateAndRender(dl, { 2000.0f, 900.0f }, 1.0f / 60.0f);

    // Search: a row's label, a card's title, a card with nothing left hidden.
    CHECK(view->CountMatches("description", "company") == 1);
    CHECK(view->CountMatches("description", "game") == 2); // (the title matches: both rows)
    view->GetSidebar()->SetQuery("company", true);
    ctx.UpdateAndRender(dl, { 2000.0f, 900.0f }, 1.0f / 60.0f);
    CHECK(nameRow->Visibility == UIVisibility::Collapsed && companyRow->Visibility == UIVisibility::Visible);
    CHECK(card->Visibility == UIVisibility::Visible && iconCard.GetCard()->Visibility == UIVisibility::Collapsed);
    view->GetSidebar()->SetQuery("", true);
    ctx.UpdateAndRender(dl, { 2000.0f, 900.0f }, 1.0f / 60.0f);
    CHECK(nameRow->Visibility == UIVisibility::Visible && iconCard.GetCard()->Visibility == UIVisibility::Visible);
    (void)iconRow;
    (void)resolution;

    // Pick-one rows: a click picks, the picked row is "on".
    int pickedScene = -1;
    Ref<UIOptionList> scenes(new UIOptionList({ { "None", "An empty scene", "lucide:square-dashed" }, { "Level01", "Scenes/Level01.nox", "lucide:map" } },
                                              0, [&](int i) { pickedScene = i; }));
    Ref<UIPictureChoice> modes(new UIPictureChoice({ { "Windowed", "A window", {} }, { "Borderless", "", {} }, { "Fullscreen", "", {} } }, 1));
    Ref<UISegmentedControl> presets(new UISegmentedControl({ "1280 x 720", "1920 x 1080" }, 1));
    Ref<UIStackBox> column(new UIStackBox(UIOrientation::Vertical, 8.0f));
    column->WidthMode = UISizeMode::Fill;
    column->AddChild(scenes);
    column->AddChild(modes);
    column->AddChild(presets);
    ctx.SetRoot(column);
    ctx.UpdateAndRender(dl, { 2000.0f, 900.0f }, 1.0f / 60.0f);
    CHECK(scenes->GetChildren()[0]->StyleVariant == "on" && scenes->GetChildren()[1]->StyleVariant.empty());
    click(scenes->GetChildren()[1].get());
    CHECK(pickedScene == 1 && scenes->GetSelectedIndex() == 1 && scenes->GetChildren()[1]->StyleVariant == "on");
    scenes->SetSelectedIndex(-1);
    CHECK(scenes->GetChildren()[1]->StyleVariant.empty());

    // Picture cards: as wide as each other side by side, one under the other when narrow (stack_below).
    const auto& cards = modes->GetChildren();
    CHECK(cards.size() == 3 && cards[1]->StyleVariant == "on");
    CHECK(std::abs(cards[0]->GetBounds().Width() - cards[2]->GetBounds().Width()) < 1.0f);
    CHECK(std::abs(cards[0]->GetBounds().Min.y - cards[2]->GetBounds().Min.y) < 0.5f);
    CHECK(std::abs(cards[0]->GetChildren().front()->GetBounds().Height() - 84.0f) < 0.5f); // the picture's height (ChoicePicture)
    click(cards[2].get());
    CHECK(modes->GetSelectedIndex() == 2 && cards[2]->StyleVariant == "on" && cards[1]->StyleVariant.empty());
    ctx.UpdateAndRender(dl, { 380.0f, 900.0f }, 1.0f / 60.0f);
    CHECK(cards[2]->GetBounds().Min.y > cards[0]->GetBounds().Max.y);

    // A segmented control with none picked (a resolution that is no preset); its segments fill its well's height.
    presets->SetSelectedIndex(-1);
    CHECK(presets->GetSelectedIndex() == -1);
    for (const auto& segment : presets->GetChildren())
        CHECK(segment->StyleVariant == "segment");
    presets->SetSelectedIndex(0);
    CHECK(presets->GetChildren()[0]->StyleVariant == "on");
    ctx.UpdateAndRender(dl, { 2000.0f, 900.0f }, 1.0f / 60.0f);
    const UIRect well = presets->GetBounds().Inset(presets->Padding);
    CHECK(std::abs(presets->GetChildren()[0]->GetBounds().Height() - well.Height()) < 0.5f);
}

// Text is measured as it is drawn: one glyph per UTF-8 character. A degree sign ("\xC2\xB0", two bytes) measured as two bytes' glyphs
// was as wide as two letters, so "15\xC2\xB0" in a button left a gap before its chevron.
static void TestMeasureUtf8()
{
#ifdef NOXUI_SOURCE_DIR
    using namespace NoxUI;
    const std::string path = std::string(NOXUI_SOURCE_DIR) + "/assets/fonts/OpenSans-Regular.ttf";
    CHECK(std::filesystem::exists(path));
    UIFont::RegisterFontPath("MeasureTest", path);
    Ref<UIFont> font = UIFont::GetFont("MeasureTest");
    CHECK(font && font->IsValid());
    if (!font || !font->IsValid())
        return;
    const float digits = UILabel::MeasureText("15", font, 16.0f).x;
    const float degree = UILabel::MeasureText("15\xC2\xB0", font, 16.0f).x - digits;
    const float letterO = UILabel::MeasureText("15o", font, 16.0f).x - digits;
    CHECK(degree > 1.0f && degree < letterO); // (a degree sign is narrower than an "o"; two bytes' glyphs were wider)
#endif
}

// A menu button's chevron (UIButton::Chevron): the button is wider by the chevron's room, in its desired and its least width.
static void TestButtonChevron()
{
    using namespace NoxUI;
    UIContext ctx;
    ctx.SetTheme(UITheme::CreateDefault());
    UIDrawList dl;
    Ref<UIButton> plain(new UIButton("Perspective"));
    Ref<UIButton> menu(new UIButton("Perspective"));
    menu->Chevron = true;
    for (auto& b : { plain, menu })
    {
        b->WidthMode = UISizeMode::Auto;
        b->HeightMode = UISizeMode::Auto;
    }
    auto row = HStack(0.0f, { plain, menu }).Get();
    ctx.SetRoot(row);
    ctx.UpdateAndRender(dl, { 800.0f, 100.0f }, 1.0f / 60.0f);
    const float extra = menu->GetBounds().Width() - plain->GetBounds().Width();
    CHECK(extra >= 12.0f && extra <= 30.0f); // (chevron 12 + a gap 6 at the default 16 px text)
    CHECK(menu->MinimumWidth() - plain->MinimumWidth() >= 12.0f);
    // wider than it needs: the chevron stays next to the text (the pair centred), not at the far right end
    menu->WidthMode = UISizeMode::Fixed;
    menu->FixedSize = { menu->GetBounds().Width() + 100.0f, 0.0f };
    menu->HeightMode = UISizeMode::Auto;
    ctx.UpdateAndRender(dl, { 800.0f, 100.0f }, 1.0f / 60.0f);
    CHECK(menu->GetBounds().Max.x - menu->GetChevronRect().Max.x > 40.0f);
}

// CSS-like layout keys in the style (height, min/max width, align_self, gap, divider, metrics, YAML and CSS) and the display scale.
// A docked panel keeps the least width its content's style asks for (min_width): the dock moves the divider no further, and the
// ratio is kept, so the old layout comes back when the window is wide again.
static void TestDockPanelMinWidth()
{
    using namespace NoxUI;
    UIContext ctx;
    ctx.SetTheme(UITheme::CreateDefault());
    UIDrawList dl;
    auto dock = MakeUI<UIDockSpace>();
    dock->SetContext(&ctx);
    ctx.SetRoot(dock);
    Ref<UIStackBox> center(new UIStackBox(UIOrientation::Vertical, 0.0f));
    center->WidthMode = UISizeMode::Fill;
    center->HeightMode = UISizeMode::Fill;
    Ref<UIStackBox> side(new UIStackBox(UIOrientation::Vertical, 0.0f));
    side->WidthMode = UISizeMode::Fill;
    side->HeightMode = UISizeMode::Fill;
    side->MinSize = { 320.0f, 0.0f }; // (as the theme's min_width does)
    dock->AddPanel("Center", center, UIDockDropZone::Center);
    dock->AddPanel("Side", side, UIDockDropZone::Right, "Center", 0.1f);
    ctx.UpdateAndRender(dl, { 1000.0f, 600.0f }, 1.0f / 60.0f);
    CHECK(side->GetBounds().Width() >= 319.5f); // (10 % of 1000 would be 100)
    ctx.UpdateAndRender(dl, { 4000.0f, 600.0f }, 1.0f / 60.0f);
    const float sideNode = dock->GetRootNode()->Second->Bounds.Width();
    CHECK(sideNode >= 399.0f && sideNode <= 401.0f); // (the ratio again: 10 %)
    // too narrow for both: shared in proportion to their least widths (34 for the centre, 320 for the side)
    ctx.UpdateAndRender(dl, { 200.0f, 600.0f }, 1.0f / 60.0f);
    // (nodes: 34 and 320 + the content host's padding; 200 shared as 34 : 328)
    const float firstNode = dock->GetRootNode()->First->Bounds.Width(), secondNode = dock->GetRootNode()->Second->Bounds.Width();
    CHECK(firstNode > 15.0f && firstNode < 25.0f && secondNode > 170.0f);
}

// A tab bar takes its padding and gap from the theme (TabBar): with 0 the tabs sit edge to edge from the panel's corner.
static void TestTabBarFromTheme()
{
    using namespace NoxUI;
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "noxui_tabbar_test.nstyle";
    {
        std::ofstream f(file);
        f << "styles:\n"
             "  TabBar:\n    padding: 0\n    gap: 0\n"
             "  \"Tab.active\":\n    metrics:\n      underline_inset: 0\n      underline_height: 2\n";
    }
    Ref<UITheme> theme = UITheme::CreateDefault();
    CHECK(theme->LoadFromFile(file));
    UIContext ctx;
    ctx.SetTheme(theme);
    UIDrawList dl;
    Ref<UITabPanel> tabs(new UITabPanel());
    tabs->WidthMode = UISizeMode::Fill;
    tabs->HeightMode = UISizeMode::Fill;
    tabs->AddTab("One", MakeUI<UIStackBox>());
    tabs->AddTab("Two", MakeUI<UIStackBox>());
    ctx.SetRoot(tabs);
    ctx.UpdateAndRender(dl, { 600.0f, 400.0f }, 1.0f / 60.0f);
    ctx.UpdateAndRender(dl, { 600.0f, 400.0f }, 1.0f / 60.0f);
    const Ref<UIStackBox>& bar = tabs->GetTabBar();
    CHECK(bar->Padding.Left == 0.0f && bar->Padding.Top == 0.0f);
    const auto& kids = bar->GetChildren();
    CHECK(kids.size() >= 2);
    if (kids.size() >= 2)
    {
        CHECK(std::abs(kids[0]->GetBounds().Min.x - tabs->GetBounds().Min.x) < 0.5f);
        CHECK(std::abs(kids[1]->GetBounds().Min.x - kids[0]->GetBounds().Max.x) < 0.5f);
    }
    std::filesystem::remove(file);
}

// A docked panel's badge (a count after its tab title): the tab grows by it, and it stays when the panel is docked again.
static void TestDockPanelBadge()
{
    using namespace NoxUI;
    UIContext ctx;
    ctx.SetTheme(UITheme::CreateDefault());
    UIDrawList dl;
    auto dock = MakeUI<UIDockSpace>();
    dock->WidthMode = UISizeMode::Fill;
    dock->HeightMode = UISizeMode::Fill;
    dock->AddPanel("Scene Hierarchy", MakeUI<UIStackBox>());
    ctx.SetRoot(dock);
    auto tabWidth = [&]()
    {
        ctx.UpdateAndRender(dl, { 800.0f, 600.0f }, 1.0f / 60.0f);
        ctx.UpdateAndRender(dl, { 800.0f, 600.0f }, 1.0f / 60.0f);
        Ref<UIDockNode> node = dock->FindNodeByPanelTitle("Scene Hierarchy");
        if (!node || !node->TabPanel || node->TabPanel->GetTabBar()->GetChildren().empty())
            return 0.0f;
        return node->TabPanel->GetTabBar()->GetChildren()[0]->GetBounds().Width();
    };
    const float plain = tabWidth();
    dock->SetPanelBadge("Scene Hierarchy", "12");
    const float withBadge = tabWidth();
    CHECK(plain > 0.0f && withBadge > plain + 10.0f);
    // Docked again (a new tab button): the badge is kept by title.
    CHECK(dock->RemovePanel("Scene Hierarchy"));
    dock->AddPanel("Scene Hierarchy", MakeUI<UIStackBox>());
    CHECK(std::abs(tabWidth() - withBadge) < 0.5f);
    dock->SetPanelBadge("Scene Hierarchy", "");
    CHECK(std::abs(tabWidth() - plain) < 0.5f);
}

// Closable panels (an asset window's own dock space, as Unreal's asset editors): the X on a tab and a middle click close it, a right
// click offers Hide Tab; ReopenPanel puts it back where it was (its tab group at its place, or its side of the split at its
// size); the layout file keeps the closed ones closed, with where they were.
static void TestSplitterFixedPane()
{
    // A side panel keeps its width in pixels when the window grows; dragging the divider changes it and reports the end.
    using namespace NoxUI;
    UIContext ctx;
    ctx.SetTheme(UITheme::CreateDefault());
    UIDrawList dl;
    Ref<UISplitter> split(new UISplitter(UIOrientation::Horizontal));
    split->WidthMode = UISizeMode::Fill;
    split->HeightMode = UISizeMode::Fill;
    split->FixedPane = UISplitterFixedPane::Second;
    split->FixedPaneSize = 300.0f;
    split->DividerThickness = 6.0f;
    Ref<UIStackBox> left(new UIStackBox(UIOrientation::Vertical, 0.0f));
    Ref<UIStackBox> right(new UIStackBox(UIOrientation::Vertical, 0.0f));
    for (auto& pane : { left, right })
    {
        pane->WidthMode = UISizeMode::Fill;
        pane->HeightMode = UISizeMode::Fill;
    }
    split->SetPanes(left, right);
    ctx.SetRoot(split);
    auto frame = [&](float w) { ctx.UpdateAndRender(dl, { w, 600.0f }, 1.0f / 60.0f); ctx.UpdateAndRender(dl, { w, 600.0f }, 1.0f / 60.0f); };
    frame(1000.0f);
    CHECK(std::abs(right->GetBounds().Width() - 300.0f) < 1.5f);
    frame(1400.0f);
    CHECK(std::abs(right->GetBounds().Width() - 300.0f) < 1.5f); // (the growth went to the left pane)
    CHECK(left->GetBounds().Width() > 1000.0f);

    int ended = 0;
    split->OnResizeEnd = [&]() { ++ended; };
    const float dividerX = right->GetBounds().Min.x - 3.0f;
    CHECK(split->GetCursorShape({ dividerX, 300.0f }) == UICursorShape::ResizeEW);
    ctx.OnPointerMove({ dividerX, 300.0f });
    ctx.OnPointerDown({ dividerX, 300.0f }, UIMouseButton::Left);
    ctx.OnPointerMove({ dividerX - 100.0f, 300.0f });
    ctx.OnPointerUp({ dividerX - 100.0f, 300.0f }, UIMouseButton::Left);
    frame(1400.0f);
    CHECK(ended == 1);
    CHECK(std::abs(split->FixedPaneSize - 400.0f) < 2.0f);
    CHECK(std::abs(right->GetBounds().Width() - 400.0f) < 2.0f);
    frame(1100.0f);
    CHECK(std::abs(right->GetBounds().Width() - 400.0f) < 2.0f);
}

static void TestDockClosablePanels()
{
    using namespace NoxUI;
    UIContext ctx;
    ctx.SetTheme(UITheme::CreateDefault());
    UIDrawList dl;
    auto make = [](Ref<UIDockSpace>& dock, std::map<std::string, Ref<UIElement>>& content, UIContext& context)
    {
        dock = MakeUI<UIDockSpace>();
        dock->SetContext(&context);
        dock->SetTabsClosable(true);
        for (const char* title : { "Viewport", "Details", "Preview Scene Settings", "Skeleton Tree" })
        {
            Ref<UIStackBox> box(new UIStackBox(UIOrientation::Vertical, 0.0f));
            box->WidthMode = UISizeMode::Fill;
            box->HeightMode = UISizeMode::Fill;
            content[title] = box;
        }
        dock->AddPanel("Viewport", content["Viewport"]);
        dock->AddPanel("Details", content["Details"], UIDockDropZone::Right, "Viewport", 0.3f);
        dock->AddPanel("Preview Scene Settings", content["Preview Scene Settings"], UIDockDropZone::Center, "Details");
        dock->FindNodeByPanelTitle("Details")->TabPanel->SetActiveTab(0);
        dock->AddPanel("Skeleton Tree", content["Skeleton Tree"], UIDockDropZone::OuterLeft, {}, 0.2f);
    };
    Ref<UIDockSpace> dock;
    std::map<std::string, Ref<UIElement>> content;
    make(dock, content, ctx);
    ctx.SetRoot(dock);
    auto frame = [&]() { ctx.UpdateAndRender(dl, { 1200.0f, 700.0f }, 1.0f / 60.0f); ctx.UpdateAndRender(dl, { 1200.0f, 700.0f }, 1.0f / 60.0f); };
    frame();
    std::vector<std::string> closedSeen;
    dock->OnPanelClosed = [&](const std::string& title) { closedSeen.push_back(title); };

    // The open tab "Details" has its X at the right end: a click there closes it (no tear-out, no activation).
    Ref<UIDockNode> group = dock->FindNodeByPanelTitle("Details");
    CHECK(group && group->TabPanel && group->TabPanel->GetTabsClosable());
    const Ref<UIElement> detailsTab = group->TabPanel->GetTabBar()->GetChildren()[0];
    const UIRect tb = detailsTab->GetBounds();
    const UIVec2 xMark{ tb.Max.x - 14.0f, (tb.Min.y + tb.Max.y) * 0.5f };
    ctx.OnPointerMove(xMark);
    ctx.OnPointerDown(xMark, UIMouseButton::Left);
    ctx.OnPointerUp(xMark, UIMouseButton::Left);
    frame();
    CHECK(!dock->FindNodeByPanelTitle("Details") && dock->IsPanelClosed("Details"));
    CHECK(closedSeen.size() == 1 && closedSeen[0] == "Details");
    CHECK(dock->FindNodeByPanelTitle("Preview Scene Settings") != nullptr);
    // Back into its tab group, first again.
    CHECK(dock->ReopenPanel("Details"));
    frame();
    group = dock->FindNodeByPanelTitle("Details");
    CHECK(group && group == dock->FindNodeByPanelTitle("Preview Scene Settings") && group->TabPanel->GetTabTitle(0) == "Details");
    CHECK(content["Details"]->GetParent() != nullptr);

    // A middle click on the Skeleton Tree's tab closes it; reopened, it is the left side of the whole layout at its 20 %.
    Ref<UIDockNode> treeNode = dock->FindNodeByPanelTitle("Skeleton Tree");
    const UIRect treeTab = treeNode->TabPanel->GetTabBar()->GetChildren()[0]->GetBounds();
    const UIVec2 tabMid{ (treeTab.Min.x + treeTab.Max.x) * 0.5f - 10.0f, (treeTab.Min.y + treeTab.Max.y) * 0.5f };
    ctx.OnPointerMove(tabMid);
    ctx.OnPointerDown(tabMid, UIMouseButton::Middle);
    ctx.OnPointerUp(tabMid, UIMouseButton::Middle);
    frame();
    CHECK(dock->IsPanelClosed("Skeleton Tree"));
    CHECK(dock->ReopenPanel("Skeleton Tree"));
    frame();
    Ref<UIDockNode> root = dock->GetRootNode();
    CHECK(root && root->SplitDir == UIDockSplitDir::Horizontal && root->First && root->First->IsLeaf() &&
          root->First->TabPanel->GetTabTitle(0) == "Skeleton Tree" && std::abs(root->SplitRatio - 0.2f) < 0.01f);

    // A right click opens the tab's menu; Hide Tab closes it.
    treeNode = dock->FindNodeByPanelTitle("Viewport");
    const UIRect vpTab = treeNode->TabPanel->GetTabBar()->GetChildren()[0]->GetBounds();
    const UIVec2 vpMid{ vpTab.Min.x + 20.0f, (vpTab.Min.y + vpTab.Max.y) * 0.5f };
    ctx.OnPointerMove(vpMid);
    ctx.OnPointerDown(vpMid, UIMouseButton::Right);
    ctx.OnPointerUp(vpMid, UIMouseButton::Right);
    frame();
    CHECK(ctx.GetOverlayCount() == 1);
    // (the menu's one row: Hide Tab)
    std::function<UIElement*(UIElement*)> findRow = [&](UIElement* e) -> UIElement*
    {
        if (!e)
            return nullptr;
        if (e->Tooltip.find("Window menu") != std::string::npos)
            return e;
        for (const auto& c : e->GetChildren())
            if (UIElement* f = findRow(c.get()))
                return f;
        return nullptr;
    };
    UIElement* hideRow = findRow(ctx.GetOverlay().get());
    CHECK(hideRow != nullptr);
    if (hideRow)
    {
        const UIRect r = hideRow->GetBounds();
        const UIVec2 at{ (r.Min.x + r.Max.x) * 0.5f, (r.Min.y + r.Max.y) * 0.5f };
        ctx.OnPointerMove(at);
        ctx.OnPointerDown(at, UIMouseButton::Left);
        ctx.OnPointerUp(at, UIMouseButton::Left);
        frame();
    }
    CHECK(dock->IsPanelClosed("Viewport") && !dock->FindNodeByPanelTitle("Viewport"));

    // Saved with Viewport closed; a new dock space with every panel docked loads it: Viewport stays closed, and reopens beside
    // the Details group on its left.
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "noxui_closable_layout.yaml";
    CHECK(dock->SaveLayout(file));
    Ref<UIDockSpace> dock2;
    std::map<std::string, Ref<UIElement>> content2;
    UIContext ctx2;
    ctx2.SetTheme(UITheme::CreateDefault());
    make(dock2, content2, ctx2);
    ctx2.SetRoot(dock2);
    CHECK(dock2->LoadLayout(file));
    ctx2.UpdateAndRender(dl, { 1200.0f, 700.0f }, 1.0f / 60.0f);
    CHECK(dock2->IsPanelClosed("Viewport") && !dock2->FindNodeByPanelTitle("Viewport") && dock2->FindNodeByPanelTitle("Details"));
    CHECK(dock2->ReopenPanel("Viewport"));
    Ref<UIDockNode> vp = dock2->FindNodeByPanelTitle("Viewport");
    CHECK(vp && vp->TabPanel->GetTabContent(0) == content2["Viewport"]);
    Ref<UIDockNode> r2 = dock2->GetRootNode();
    CHECK(r2 && r2->Second && !r2->Second->IsLeaf() && r2->Second->First == vp);
    std::filesystem::remove(file);

    // The editor's main dock space (not closable): no close mark, nothing remembered.
    auto plain = MakeUI<UIDockSpace>();
    plain->AddPanel("A", MakeUI<UIStackBox>());
    CHECK(!plain->FindNodeByPanelTitle("A")->TabPanel->GetTabsClosable());
    CHECK(plain->ClosePanel("A") && !plain->IsPanelClosed("A") && !plain->ReopenPanel("A"));
}

// A divider dragged in a dock space is saved (on release) and comes back when a new dock space with the default layout loads the
// file (the asset windows: AssetWindowLayout builds the defaults, then loads the saved layout).
static void TestDockSplitRatioRoundTrip()
{
    using namespace NoxUI;
    UIDrawList dl;
    auto make = [](Ref<UIDockSpace>& dock, UIContext& ctx)
    {
        dock = MakeUI<UIDockSpace>();
        dock->SetContext(&ctx);
        dock->SetTabsClosable(true);
        for (const char* title : { "Viewport", "Notifies", "Timeline" })
        {
            Ref<UIStackBox> box(new UIStackBox(UIOrientation::Vertical, 0.0f));
            box->WidthMode = UISizeMode::Fill;
            box->HeightMode = UISizeMode::Fill;
            if (std::string(title) == "Viewport")
                dock->AddPanel(title, box, UIDockDropZone::Center);
            else if (std::string(title) == "Notifies")
                dock->AddPanel(title, box, UIDockDropZone::Right, "Viewport", 0.42f);
            else
                dock->AddPanel(title, box, UIDockDropZone::Bottom, "Viewport", 0.22f);
        }
        ctx.SetRoot(dock);
    };
    UIContext ctx;
    ctx.SetTheme(UITheme::CreateDefault());
    Ref<UIDockSpace> dock;
    make(dock, ctx);
    const UIVec2 size{ 1400.0f, 800.0f };
    ctx.UpdateAndRender(dl, size, 1.0f / 60.0f);
    ctx.UpdateAndRender(dl, size, 1.0f / 60.0f);
    Ref<UIDockNode> timeline = dock->FindNodeByPanelTitle("Timeline");
    // (root: [Viewport over Timeline] beside Notifies)
    Ref<UIDockNode> root = dock->GetRootNode();
    CHECK(timeline && root && root->First && !root->First->IsLeaf() && root->First->Second == timeline);
    if (!timeline || !root || !root->First || root->First->IsLeaf())
        return;
    UIDockNode* split = root->First.get();
    const float before = timeline->Bounds.Height();
    const UIRect bar = split->SplitterRect;
    const UIVec2 grab{ (bar.Min.x + bar.Max.x) * 0.5f, (bar.Min.y + bar.Max.y) * 0.5f };
    const uint64_t version = dock->GetLayoutVersion();
    ctx.OnPointerMove(grab);
    ctx.OnPointerDown(grab, UIMouseButton::Left);
    ctx.OnPointerMove({ grab.x, grab.y + 100.0f });
    ctx.OnPointerUp({ grab.x, grab.y + 100.0f }, UIMouseButton::Left);
    ctx.UpdateAndRender(dl, size, 1.0f / 60.0f);
    const float after = timeline->Bounds.Height();
    CHECK(std::abs(after - (before - 100.0f)) < 2.0f);
    CHECK(dock->GetLayoutVersion() != version); // (the release marks the layout changed: the window saves it)

    const std::filesystem::path file = std::filesystem::temp_directory_path() / "noxui_split_roundtrip.yaml";
    CHECK(dock->SaveLayout(file));
    UIContext ctx2;
    ctx2.SetTheme(UITheme::CreateDefault());
    Ref<UIDockSpace> dock2;
    make(dock2, ctx2);
    CHECK(dock2->LoadLayout(file));
    ctx2.UpdateAndRender(dl, size, 1.0f / 60.0f);
    ctx2.UpdateAndRender(dl, size, 1.0f / 60.0f);
    Ref<UIDockNode> timeline2 = dock2->FindNodeByPanelTitle("Timeline");
    CHECK(timeline2 && std::abs(timeline2->Bounds.Height() - after) < 2.0f);
    Ref<UIDockNode> notifies2 = dock2->FindNodeByPanelTitle("Notifies");
    CHECK(notifies2 && std::abs(notifies2->Bounds.Width() - dock->FindNodeByPanelTitle("Notifies")->Bounds.Width()) < 2.0f);
    std::filesystem::remove(file);
}

// A clipping element without a background clips square (a style's corner radius would cut the corners of what is inside, as
// it did with the open tab at the left end of the editor's tab row); one that draws its background clips to its corners.
static void TestClipRadiiFollowBackground()
{
    using namespace NoxUI;
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "noxui_clip_test.nstyle";
    {
        std::ofstream f(file);
        f << "styles:\n  Round:\n    corner_radius: 10\n    fill: \"#202020\"\n";
    }
    Ref<UITheme> theme = UITheme::CreateDefault();
    CHECK(theme->LoadFromFile(file));
    for (int withBackground = 0; withBackground < 2; ++withBackground)
    {
        UIContext ctx;
        ctx.SetTheme(theme);
        UIDrawList dl;
        Ref<UIStackBox> box(new UIStackBox(UIOrientation::Horizontal, 0.0f));
        box->StyleClass = "Round";
        box->ClipChildren = true;
        box->DrawBackground = withBackground != 0;
        box->WidthMode = UISizeMode::Fill;
        box->HeightMode = UISizeMode::Fill;
        Ref<UIElement> child = MakeUI<UIElement>();
        child->DrawBackground = true;
        child->InlineStyle.FillColor = UIColor(1.0f);
        box->AddChild(child);
        ctx.SetRoot(box);
        dl.Clear({ 200.0f, 100.0f });
        ctx.UpdateAndRender(dl, { 200.0f, 100.0f }, 1.0f / 60.0f);
        float largest = 0.0f;
        for (const UIClipRect& clip : dl.GetClipRects())
            largest = std::max({ largest, clip.cornerRadii.x, clip.cornerRadii.y, clip.cornerRadii.z, clip.cornerRadii.w });
        CHECK(withBackground ? largest == 10.0f : largest == 0.0f);
    }
    std::filesystem::remove(file);
}

static void TestHorizontalStackDivider()
{
    // A divider in a horizontal stack is a line from top to bottom in each gap (the Material window's preview | details).
    using namespace NoxUI;
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "noxui_hdivider_test.nstyle";
    {
        std::ofstream f(file);
        f << "styles:\n  Cols:\n    divider: \"#FF0000\"\n    gap: 1\n";
    }
    Ref<UITheme> theme = UITheme::CreateDefault();
    CHECK(theme->LoadFromFile(file));
    UIContext ctx;
    ctx.SetTheme(theme);
    UIDrawList dl;
    Ref<UIStackBox> box(new UIStackBox(UIOrientation::Horizontal, 1.0f));
    box->StyleClass = "Cols";
    box->WidthMode = UISizeMode::Fill;
    box->HeightMode = UISizeMode::Fill;
    for (int i = 0; i < 2; ++i)
    {
        Ref<UIElement> column = MakeUI<UIElement>();
        column->WidthMode = UISizeMode::Fixed;
        column->HeightMode = UISizeMode::Fill;
        column->FixedSize = { 50.0f, 10.0f };
        box->AddChild(column);
    }
    ctx.SetRoot(box);
    dl.Clear({ 200.0f, 100.0f });
    ctx.UpdateAndRender(dl, { 200.0f, 100.0f }, 1.0f / 60.0f);
    int lines = 0;
    for (const UIPrimitive& p : dl.GetPrimitives())
    {
        if (Near(p.bounds.z - p.bounds.x, 1.0f) && Near(p.bounds.w - p.bounds.y, 100.0f))
        {
            ++lines;
            CHECK(Near(p.bounds.x, 50.0f));
        }
    }
    CHECK(lines == 1);
    std::filesystem::remove(file);
}

static void TestStyleLayoutKeys()
{
    using namespace NoxUI;
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "noxui_layout_test.nstyle";
    {
        std::ofstream f(file);
        f << "styles:\n"
             "  Button:\n    padding: [18, 4]\n    height: 40\n    fill: \"#101010\"\n"
             "  \"Button:hover\":\n    fill: \"#202020\"\n"
             "  \"Button.compact\":\n    height: 34\n"
             "  \"Button.inset\":\n    fill: \"#303030\"\n"
             "  Column:\n    max_width: 960\n    align_self: center\n    gap: 16\n    divider: \"#FF000080\"\n"
             "    metrics:\n      label_width: 200\n      stack_below: 300\n"
             "  Narrow:\n    min_width: 250\n";
    }
    Ref<UITheme> theme = UITheme::CreateDefault();
    CHECK(theme->LoadFromFile(file));
    const UIStyleBox column = theme->Resolve("Column", "", UIState::Normal);
    CHECK(column.MaxWidth == 960.0f && column.AlignSelf == UIAlignment::Center && column.Gap == 16.0f);
    CHECK(column.Metric("label_width", 0.0f) == 200.0f && column.Metric("missing", 7.0f) == 7.0f && column.DividerColor.r > 0.99f);
    // the layout keys stay in every state, and a variant overrides only what it sets
    CHECK(theme->Resolve("Button", "", UIState::Hovered).Height == 40.0f);
    CHECK(theme->Resolve("Button", "compact", UIState::Normal).Height == 34.0f);
    // a size-only variant keeps the base hover fill; a variant with its own fill keeps it under the mouse (no rule of its own)
    const UIStyleBox compactHover = theme->Resolve("Button", "compact", UIState::Hovered);
    CHECK(compactHover.Height == 34.0f && std::abs(compactHover.FillColor.r - 0x20 / 255.0f) < 0.01f);
    CHECK(std::abs(theme->Resolve("Button", "inset", UIState::Hovered).FillColor.r - 0x30 / 255.0f) < 0.01f);
    Ref<UITheme> css = UITheme::CreateDefault();
    CHECK(css->LoadFromCssString("Page { max-width: 880; align-self: end; gap: 8; --label-width: 190; --stack-below: 420; }"));
    const UIStyleBox page = css->Resolve("Page", "", UIState::Normal);
    CHECK(page.MaxWidth == 880.0f && page.AlignSelf == UIAlignment::End && page.Gap == 8.0f);
    CHECK(page.Metric("label_width", 0.0f) == 190.0f && page.Metric("stack_below", 0.0f) == 420.0f);

    UIContext ctx;
    ctx.SetTheme(theme);
    UIDrawList dl;
    Ref<UIStackBox> root(new UIStackBox(UIOrientation::Vertical, 0.0f));
    root->WidthMode = UISizeMode::Fill;
    root->HeightMode = UISizeMode::Fill;
    Ref<UIStackBox> col(new UIStackBox(UIOrientation::Vertical, 2.0f));
    col->StyleClass = "Column";
    col->WidthMode = UISizeMode::Fill;
    Ref<UIButton> a(new UIButton("Save"));
    Ref<UIButton> b(new UIButton("Small"));
    b->StyleVariant = "compact";
    Ref<UIStackBox> row(new UIStackBox(UIOrientation::Horizontal, 8.0f));
    row->HeightMode = UISizeMode::Fixed;
    row->FixedSize = { 0.0f, 60.0f };
    Ref<UIButton> c(new UIButton("In a tall row"));
    row->AddChild(c);
    col->AddChild(a);
    col->AddChild(b);
    col->AddChild(row);
    root->AddChild(col);
    ctx.SetRoot(root);
    ctx.UpdateAndRender(dl, { 1400.0f, 600.0f }, 1.0f / 60.0f);
    // the column: 960 wide, centred in 1400; its gap from the style (16, not the 2 the code gave)
    CHECK(std::abs(col->GetBounds().Width() - 960.0f) < 0.5f && std::abs(col->GetBounds().Min.x - 220.0f) < 0.5f);
    CHECK(col->Spacing == 16.0f && col->StackBelowWidth == 300.0f);
    // buttons one height whatever their padding gives: 40, the compact variant 34, and 40 centred in a 60 px row
    CHECK(std::abs(a->GetBounds().Height() - 40.0f) < 0.5f && std::abs(b->GetBounds().Height() - 34.0f) < 0.5f);
    CHECK(std::abs(b->GetBounds().Min.y - (a->GetBounds().Max.y + 16.0f)) < 0.5f);
    CHECK(std::abs(c->GetBounds().Height() - 40.0f) < 0.5f && std::abs(c->GetBounds().Min.y - (row->GetBounds().Min.y + 10.0f)) < 0.5f);
    // a narrower window: the column fills it (max_width is a cap, not a size)
    ctx.UpdateAndRender(dl, { 700.0f, 600.0f }, 1.0f / 60.0f);
    CHECK(std::abs(col->GetBounds().Width() - 700.0f) < 0.5f && std::abs(col->GetBounds().Min.x) < 0.5f);

    // Property rows on a settings page: the theme gives the label column (200) and the gap; the editor fills the rest of the
    // row; a label too long for its column wraps onto a second line (the row grows) instead of ending in "...".
    {
        const std::filesystem::path rowsFile = std::filesystem::temp_directory_path() / "noxui_rows_test.nstyle";
        {
            std::ofstream f(rowsFile);
            f << "styles:\n  \"PropertyRow.page\":\n    gap: 20\n    min_height: 56\n    metrics:\n      label_min: 200\n      label_max: 200\n";
        }
        Ref<UITheme> rowsTheme = UITheme::CreateDefault();
        CHECK(rowsTheme->LoadFromFile(rowsFile));
        UIContext rc;
        rc.SetTheme(rowsTheme);
        Ref<UIStackBox> body(new UIStackBox(UIOrientation::Vertical, 0.0f));
        body->WidthMode = UISizeMode::Fill;
        body->HeightMode = UISizeMode::Fill;
        UIPropertyRows rows(body, &rc);
        UIPropertyRows::Style st;
        st.Variant = "page";
        rows.SetStyle(st);
        Ref<UIElement> quality = rows.Choice("Quality", { "Low", "High" }, []() { return 1; }, [](int) {});
        Ref<UIElement> longRow = rows.Drag("Screen space reflections maximum distance", []() { return 1.0f; }, [](float) {}, 0.1f);
        static std::string text = "Nox";
        Ref<UIElement> textRow = rows.String("Company", &text, "", {});
        static glm::vec3 tint(1.0f);
        Ref<UIElement> colorRow = rows.Color3("Tint", &tint);
        rc.SetRoot(body);
        rc.UpdateAndRender(dl, { 900.0f, 400.0f }, 1.0f / 60.0f);
        rc.UpdateAndRender(dl, { 900.0f, 400.0f }, 1.0f / 60.0f);
        const UIRect value = quality->GetChildren()[1]->GetBounds();
        CHECK(std::abs(value.Min.x - 220.0f) < 0.5f && std::abs(value.Max.x - 900.0f) < 0.5f);
        CHECK(std::abs(quality->GetBounds().Height() - 56.0f) < 0.5f);
        const UIRect label = longRow->GetChildren()[0]->GetBounds();
        CHECK(label.Width() <= 200.5f && label.Height() > 30.0f);
        // (no width caps by default: a text field and a colour fill the value column too)
        CHECK(std::abs(textRow->GetChildren()[1]->GetBounds().Max.x - 900.0f) < 0.5f && textRow->GetChildren()[1]->GetBounds().Width() > 600.0f);
        CHECK(colorRow->GetChildren()[1]->GetBounds().Width() > 600.0f);
        std::error_code rec;
        std::filesystem::remove(rowsFile, rec);
    }

    // The display scale (Windows 150 %): the same layout in UI units, drawn 1.5 times larger.
    ctx.SetDisplayScale(1.5f);
    ctx.UpdateAndRender(dl, { 2100.0f, 900.0f }, 1.0f / 60.0f);
    CHECK(std::abs(ctx.GetEffectiveUIScale() - 1.5f) < 1e-4f);
    CHECK(std::abs(col->GetBounds().Width() - 960.0f) < 0.5f && std::abs(col->GetBounds().Min.x - 220.0f) < 0.5f);
    ctx.SetUIScale(1.2f);
    ctx.UpdateAndRender(dl, { 2100.0f, 900.0f }, 1.0f / 60.0f);
    CHECK(std::abs(ctx.GetEffectiveUIScale() - 1.8f) < 1e-4f);
    // A reference resolution scales by the physical pixels alone (they already carry the density): 1920x1080 on a 3840x2160
    // screen at 200 % is 2 x the UI scale, not 4 x.
    ctx.SetUIScale(1.0f);
    ctx.SetDisplayScale(2.0f);
    ctx.SetReferenceResolution({ 1920.0f, 1080.0f });
    ctx.UpdateAndRender(dl, { 3840.0f, 2160.0f }, 1.0f / 60.0f);
    CHECK(std::abs(ctx.GetEffectiveUIScale() - 2.0f) < 1e-4f);
    ctx.SetReferenceResolution({ 0.0f, 0.0f });

    std::error_code ec;
    std::filesystem::remove(file, ec);
}

// A container's passed-down variant gives an element with its own variant its sizes: an "on" button in a panel is as high as the
// panel's other buttons and keeps its own fill; what the own variant sets itself wins.
static void TestContextVariantLayout()
{
    using namespace NoxUI;
    Ref<UITheme> theme = UITheme::CreateDefault();
    CHECK(theme->LoadFromCssString(
        "Button { height: 40; padding: 18 10; font-size: 16; background: #101010; }"
        "Button.panel { height: 34; padding: 14 6; font-size: 15; }"
        "Button.on { background: #505050; }"
        "Button.tall { height: 50; }"
        "Box { child-variant: panel; }"));
    // (a CSS rule for a class the default theme already styles goes on top of it)
    CHECK(theme->Resolve("Button", "", UIState::Normal).Height == 40.0f && theme->Resolve("Button", "on", UIState::Normal).Height == 40.0f);
    UIContext ctx;
    ctx.SetTheme(theme);
    UIDrawList dl;
    Ref<UIStackBox> box(new UIStackBox(UIOrientation::Horizontal, 4.0f));
    box->StyleClass = "Box";
    box->WidthMode = UISizeMode::Fill;
    Ref<UIButton> plain(new UIButton("Plain"));
    Ref<UIButton> on(new UIButton("On"));
    on->StyleVariant = "on";
    Ref<UIButton> tall(new UIButton("Tall"));
    tall->StyleVariant = "tall";
    box->AddChild(plain);
    box->AddChild(on);
    box->AddChild(tall);
    ctx.SetRoot(box);
    ctx.UpdateAndRender(dl, { 600.0f, 200.0f }, 1.0f / 60.0f);
    ctx.UpdateAndRender(dl, { 600.0f, 200.0f }, 1.0f / 60.0f);
    CHECK(plain->GetStyle().Height == 34.0f && on->GetStyle().Height == 34.0f && on->GetStyle().FontSize == 15.0f);
    CHECK(std::abs(on->GetStyle().FillColor.r - 0x50 / 255.0f) < 0.01f);
    CHECK(tall->GetStyle().Height == 50.0f);
    CHECK(std::abs(on->GetBounds().Height() - 34.0f) < 0.5f);
    // Moved out of the panel, it takes the base size again.
    box->RemoveChild(on);
    ctx.SetRoot(on);
    ctx.UpdateAndRender(dl, { 600.0f, 200.0f }, 1.0f / 60.0f);
    ctx.UpdateAndRender(dl, { 600.0f, 200.0f }, 1.0f / 60.0f);
    CHECK(on->GetStyle().Height == 40.0f);
}

// A style's `font` (YAML and CSS): kept in every state like font_size, given to a button's text, overridden by the element's own
// FontName; a stack keeps a Fill child within its MaxSize; a settings page stops at MaxPageWidth.
static void TestStyleFontAndMaxWidth()
{
    using namespace NoxUI;
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "noxui_font_test.nstyle";
    {
        std::ofstream f(file);
        f << "styles:\n  Button:\n    fill: \"#E6EAF217\"\n    font: SemiBold\n  \"Button:hover\":\n    fill: \"#E6EAF224\"\n"
             "  \"Button.dropdown\":\n    font: Regular\n";
    }
    Ref<UITheme> theme = UITheme::CreateDefault();
    CHECK(theme->LoadFromFile(file));
    CHECK(theme->Resolve("Button", "", UIState::Normal).Font == "SemiBold");
    const UIStyleBox hovered = theme->Resolve("Button", "", UIState::Hovered);
    CHECK(hovered.Font == "SemiBold" && std::abs(hovered.FillColor.a - 0x24 / 255.0f) < 0.01f);
    CHECK(theme->Resolve("Button", "dropdown", UIState::Normal).Font == "Regular");
    // A theme without a Dropdown style draws drop-downs as buttons.
    CHECK(theme->Resolve("Dropdown", "", UIState::Normal).Font == "SemiBold");
    CHECK(theme->Resolve("Label", "", UIState::Normal).Font.empty());
    Ref<UITheme> css = UITheme::CreateDefault();
    CHECK(css->LoadFromCssString("Tab.big { font: \"Medium\"; }"));
    CHECK(css->Resolve("Tab", "big", UIState::Normal).Font == "Medium");
    std::error_code ec;
    std::filesystem::remove(file, ec);

    UIContext ctx;
    ctx.SetTheme(theme);
    Ref<UIStackBox> column(new UIStackBox(UIOrientation::Vertical, 0.0f));
    column->WidthMode = UISizeMode::Fill;
    column->HeightMode = UISizeMode::Fill;
    Ref<UIButton> button(new UIButton("Save", {}));
    Ref<UIButton> own(new UIButton("Own", {}));
    own->FontName = "Bold";
    Ref<UIStackBox> capped(new UIStackBox(UIOrientation::Vertical, 0.0f));
    capped->WidthMode = UISizeMode::Fill;
    capped->FixedSize.y = 20.0f;
    capped->HeightMode = UISizeMode::Fixed;
    capped->MaxSize.x = 300.0f;
    Ref<UIStackBox> centred(new UIStackBox(UIOrientation::Vertical, 0.0f));
    centred->WidthMode = UISizeMode::Fill;
    centred->HeightMode = UISizeMode::Fixed;
    centred->FixedSize.y = 20.0f;
    centred->MaxSize.x = 200.0f;
    centred->HAlign = UIAlignment::Center;
    column->AddChild(button);
    column->AddChild(own);
    column->AddChild(capped);
    column->AddChild(centred);
    ctx.SetRoot(column);
    UIDrawList dl;
    ctx.UpdateAndRender(dl, { 1000.0f, 400.0f }, 1.0f / 60.0f);
    CHECK(button->GetFontName() == "SemiBold");
    CHECK(own->GetFontName() == "Bold");
    CHECK(std::abs(capped->GetBounds().Width() - 300.0f) < 0.5f && std::abs(capped->GetBounds().Min.x) < 0.5f);
    CHECK(std::abs(centred->GetBounds().Width() - 200.0f) < 0.5f && std::abs(centred->GetBounds().Min.x - 400.0f) < 0.5f);

    // A settings page in a wide window: its rows stop at MaxPageWidth.
    Ref<UISettingsView> view(new UISettingsView());
    view->MaxPageWidth = 600.0f;
    UIPropertyRows rows = view->AddPage({ "a", "A" }, "A", "");
    Ref<UIElement> row = rows.Check("On", []() { return true; }, [](bool) {});
    view->Finish();
    ctx.SetRoot(view);
    ctx.UpdateAndRender(dl, { 2000.0f, 600.0f }, 1.0f / 60.0f);
    CHECK(row->GetBounds().Width() <= 600.0f + 0.5f && row->GetBounds().Width() > 300.0f);
}

// U8: a bar that stacks in a narrow window, Fill children that stop at their MaxSize (the rest goes to the other Fill children),
// property rows whose editors stop at the style's widths and whose label goes above the editor when narrow, a page wider than the rest.
static void TestResponsiveLayout()
{
    using namespace NoxUI;
    UIContext ctx;
    ctx.SetTheme(UITheme::CreateDefault());
    UIDrawList dl;
    auto box = [](float w, float h, UISizeMode mode)
    {
        Ref<UIStackBox> b(new UIStackBox(UIOrientation::Vertical, 0.0f));
        b->WidthMode = mode;
        b->HeightMode = UISizeMode::Fixed;
        b->FixedSize = { w, h };
        return b;
    };
    Ref<UIStackBox> root(new UIStackBox(UIOrientation::Vertical, 0.0f));
    root->WidthMode = UISizeMode::Fill;
    root->HeightMode = UISizeMode::Fill;
    Ref<UIStackBox> bar(new UIStackBox(UIOrientation::Horizontal, 10.0f));
    bar->WidthMode = UISizeMode::Fill;
    bar->StackBelowWidth = 600.0f;
    bar->StackedSpacing = 4.0f;
    Ref<UIStackBox> field = box(0.0f, 30.0f, UISizeMode::Fill);
    Ref<UIStackBox> button = box(120.0f, 30.0f, UISizeMode::Fixed);
    bar->AddChild(field);
    bar->AddChild(button);
    // Two Fill children, the first capped at 100: it gets 100, the second the rest.
    Ref<UIStackBox> share(new UIStackBox(UIOrientation::Horizontal, 0.0f));
    share->WidthMode = UISizeMode::Fill;
    Ref<UIStackBox> cappedFill = box(0.0f, 10.0f, UISizeMode::Fill);
    cappedFill->MaxSize.x = 100.0f;
    Ref<UIStackBox> freeFill = box(0.0f, 10.0f, UISizeMode::Fill);
    share->AddChild(cappedFill);
    share->AddChild(freeFill);
    root->AddChild(bar);
    root->AddChild(share);
    ctx.SetRoot(root);

    ctx.UpdateAndRender(dl, { 800.0f, 400.0f }, 1.0f / 60.0f);
    CHECK(bar->IsHorizontalAt(800.0f));
    CHECK(std::abs(field->GetBounds().Width() - 670.0f) < 0.5f && std::abs(button->GetBounds().Min.x - 680.0f) < 0.5f);
    CHECK(std::abs(bar->GetBounds().Height() - 30.0f) < 0.5f);
    CHECK(std::abs(cappedFill->GetBounds().Width() - 100.0f) < 0.5f && std::abs(freeFill->GetBounds().Width() - 700.0f) < 0.5f);

    ctx.UpdateAndRender(dl, { 500.0f, 400.0f }, 1.0f / 60.0f);
    CHECK(!bar->IsHorizontalAt(500.0f));
    CHECK(std::abs(field->GetBounds().Width() - 500.0f) < 0.5f); // the field keeps the whole width instead of being squeezed away
    CHECK(std::abs(button->GetBounds().Min.y - 34.0f) < 0.5f && std::abs(button->GetBounds().Width() - 120.0f) < 0.5f);
    CHECK(std::abs(bar->GetBounds().Height() - 64.0f) < 0.5f);

    // Property rows: a drop-down stops at ChoiceWidth, a number at NumberWidth; below StackBelowWidth the label is above the editor.
    Ref<UIStackBox> body(new UIStackBox(UIOrientation::Vertical, 6.0f));
    body->WidthMode = UISizeMode::Fill;
    body->HeightMode = UISizeMode::Fill;
    UIPropertyRows rows(body, &ctx);
    UIPropertyRows::Style style;
    style.StackBelowWidth = 400.0f;
    style.ChoiceWidth = 320.0f; // (caps an application may set; the default is none: editors fill the value column)
    style.NumberWidth = 200.0f;
    rows.SetStyle(style);
    Ref<UIElement> choiceRow = rows.Choice("Quality", { "Low", "High" }, []() { return 1; }, [](int) {});
    Ref<UIElement> dragRow = rows.Drag("Speed", []() { return 1.0f; }, [](float) {}, 0.1f);
    UIPropertyRows inner = rows.Group();
    Ref<UIElement> innerRow = inner.Choice("Filter", { "Hard", "Soft" }, []() { return 0; }, [](int) {});
    Ref<UIElement> innerInnerRow = inner.Group().Choice("Taps", { "8", "16" }, []() { return 0; }, [](int) {});
    ctx.SetRoot(body);
    ctx.UpdateAndRender(dl, { 1400.0f, 400.0f }, 1.0f / 60.0f);
    auto widest = [](UIElement* row, auto&& self) -> float
    {
        float w = 0.0f;
        for (const auto& c : row->GetChildren())
        {
            if (dynamic_cast<UIDropdown*>(c.get()) || dynamic_cast<UIDragScalar*>(c.get()))
                w = std::max(w, c->GetBounds().Width());
            w = std::max(w, self(c.get(), self));
        }
        return w;
    };
    CHECK(std::abs(widest(choiceRow.get(), widest) - style.ChoiceWidth) < 0.5f);
    CHECK(std::abs(widest(dragRow.get(), widest) - style.NumberWidth) < 0.5f);
    // Rows in a Group (and a group in a group) sit in, but their editors start at the same x as their parent's.
    const float valueX = choiceRow->GetChildren()[1]->GetBounds().Min.x;
    CHECK(innerRow->GetChildren()[0]->GetBounds().Min.x > choiceRow->GetChildren()[0]->GetBounds().Min.x + 10.0f);
    CHECK(std::abs(innerRow->GetChildren()[1]->GetBounds().Min.x - valueX) < 0.5f);
    CHECK(std::abs(innerInnerRow->GetChildren()[1]->GetBounds().Min.x - valueX) < 0.5f);
    CHECK(std::abs(widest(innerInnerRow.get(), widest) - style.ChoiceWidth) < 0.5f);
    auto* line = dynamic_cast<UIPropertyRow*>(choiceRow.get());
    CHECK(line && !line->IsStacked(1400.0f) && line->IsStacked(300.0f));
    const float wideHeight = choiceRow->GetBounds().Height();
    ctx.UpdateAndRender(dl, { 300.0f, 400.0f }, 1.0f / 60.0f);
    CHECK(choiceRow->GetBounds().Height() > wideHeight + 10.0f);

    // A disabled group that fades (VeilWhenDisabled) draws its children at disabled_opacity and nothing over them: no see-through
    // box across the row's empty width.
    {
        UIContext fctx;
        fctx.SetTheme(UITheme::CreateDefault());
        Ref<UIStackBox> group(new UIStackBox(UIOrientation::Vertical, 0.0f));
        group->WidthMode = UISizeMode::Fill;
        group->VeilWhenDisabled = true;
        Ref<UIStackBox> chip = box(80.0f, 20.0f, UISizeMode::Fixed);
        chip->FixedSize = { 80.0f, 20.0f };
        chip->DrawBackground = true;
        chip->InlineStyle.FillColor = UIColor{ 1.0f, 1.0f, 1.0f, 1.0f };
        group->AddChild(chip);
        fctx.SetRoot(group);
        UIDrawList fdl;
        fctx.UpdateAndRender(fdl, { 600.0f, 100.0f }, 1.0f / 60.0f);
        const size_t enabledCount = fdl.GetPrimitives().size();
        const float enabledAlpha = enabledCount > 0 ? fdl.GetPrimitives().back().color0.a : 0.0f;
        group->SetEnabled(false);
        fctx.UpdateAndRender(fdl, { 600.0f, 100.0f }, 1.0f / 60.0f);
        CHECK(enabledCount > 0 && fdl.GetPrimitives().size() == enabledCount);
        CHECK(std::abs(fdl.GetPrimitives().back().color0.a - enabledAlpha * 0.45f) < 0.01f);
    }

    // A card's style gives the controls inside its variant (child_variant); a control's own variant wins; ChildStyleVariant on an
    // element does the same without a theme style.
    {
        Ref<UITheme> theme = UITheme::CreateDefault();
        CHECK(theme->LoadFromCssString("InsetBox { child_variant: inset; } TextInput.inset { font: \"Bold\"; } Dropdown.inset { font: \"Medium\"; }"));
        UIContext cardCtx;
        cardCtx.SetTheme(theme);
        Ref<UIStackBox> card(new UIStackBox(UIOrientation::Vertical, 4.0f));
        card->StyleClass = "InsetBox"; // (a CSS rule for a class CreateDefault already has, such as Card, is ignored: a class of its own)
        card->WidthMode = UISizeMode::Fill;
        card->HeightMode = UISizeMode::Fill;
        Ref<UITextInput> inside(new UITextInput("", ""));
        Ref<UITextInput> own(new UITextInput("", ""));
        own->StyleVariant = "other";
        Ref<UIDropdown> pick(new UIDropdown(&cardCtx, { "A", "B" }, 0, [](int) {}));
        card->AddChild(inside);
        card->AddChild(own);
        card->AddChild(pick);
        Ref<UIStackBox> plain(new UIStackBox(UIOrientation::Vertical, 0.0f));
        Ref<UITextInput> outside(new UITextInput("", ""));
        plain->AddChild(outside);
        plain->ChildStyleVariant = "inset";
        Ref<UIStackBox> both(new UIStackBox(UIOrientation::Vertical, 0.0f));
        both->WidthMode = UISizeMode::Fill;
        both->HeightMode = UISizeMode::Fill;
        both->AddChild(card);
        both->AddChild(plain);
        cardCtx.SetRoot(both);
        cardCtx.UpdateAndRender(dl, { 600.0f, 400.0f }, 1.0f / 60.0f);
        CHECK(inside->EffectiveStyleVariant() == "inset" && inside->GetFontName() == "Bold");
        CHECK(own->EffectiveStyleVariant() == "other");
        CHECK(pick->GetFontName() == "Medium");
        CHECK(outside->EffectiveStyleVariant() == "inset");
    }

    // A settings page wider than MaxPageWidth.
    Ref<UISettingsView> view(new UISettingsView());
    view->MaxPageWidth = 600.0f;
    UIPropertyRows a = view->AddPage({ "a", "A" }, "A", "");
    Ref<UIElement> aRow = a.Check("On", []() { return true; }, [](bool) {});
    UIPropertyRows b = view->AddPage({ "b", "B" }, "B", "");
    Ref<UIElement> bRow = b.Check("On", []() { return true; }, [](bool) {});
    view->SetPageMaxWidth("b", 1000.0f);
    view->SetSelected("b");
    view->Finish();
    ctx.SetRoot(view);
    ctx.UpdateAndRender(dl, { 2000.0f, 600.0f }, 1.0f / 60.0f);
    CHECK(bRow->GetBounds().Width() > 600.0f + 0.5f && bRow->GetBounds().Width() <= 1000.0f + 0.5f);
}

static void TestThemeSettings()
{
    using namespace NoxUI;
    Ref<UITheme> def = UITheme::CreateDefault();
    CHECK(def->GetSetting("category_icons", "mono") == "mono");
    CHECK(def->GetToken("OnAccent", { 0.0f, 0.0f, 0.0f, 0.0f }).a == 1.0f);

    const std::filesystem::path file = std::filesystem::temp_directory_path() / "noxui_settings_test.nstyle";
    {
        std::ofstream f(file);
        f << "tokens:\n  Accent: \"#EDEEF2\"\n  OnAccent: \"#111318\"\nsettings:\n  category_icons: color\n  icon_stroke_width: 1.5\n"
             "styles:\n  Label:\n    text_color: \"$Accent\"\n";
    }
    Ref<UITheme> theme = UITheme::CreateDefault();
    const uint64_t before = theme->GetVersion();
    CHECK(theme->LoadFromFile(file));
    CHECK(theme->GetVersion() != before);
    CHECK(theme->GetSetting("category_icons") == "color");
    CHECK(theme->GetSetting("icon_stroke_width") == "1.5");
    CHECK(theme->GetSetting("missing", "fallback") == "fallback");
    const UIColor onAccent = theme->GetToken("OnAccent");
    CHECK(std::abs(onAccent.r - 0x11 / 255.0f) < 0.01f);
    // A shared surface can be customized without forcing every consumer to use it.
    {
        std::ofstream f(file);
        f << "tokens:\n  Chrome: '#20252E'\n  Field: '$Chrome'\n  TabRow: '$Chrome'\n  Menu: '#445566'\n";
    }
    CHECK(theme->LoadFromFile(file));
    CHECK(theme->GetToken("Field") == theme->GetToken("Chrome"));
    CHECK(theme->GetToken("TabRow") == theme->GetToken("Chrome"));
    CHECK(theme->GetToken("Menu") != theme->GetToken("Chrome"));
    // A file that fails to parse keeps the settings it had.
    {
        std::ofstream f(file);
        f << "tokens: [\n  bad\n";
    }
    CHECK(!theme->LoadFromFile(file));
    CHECK(theme->GetSetting("category_icons") == "color");

    Ref<UITheme> css = UITheme::CreateDefault();
    CHECK(css->LoadFromCssString("@settings { category_icons: \"color\"; mode: flat; }\nButton { fill: #202020; }"));
    CHECK(css->GetSetting("category_icons") == "color" && css->GetSetting("mode") == "flat");
    css->SetSetting("mode", "soft");
    CHECK(css->GetSetting("mode") == "soft");
    std::error_code ec;
    std::filesystem::remove(file, ec);
}


#ifdef NOXUI_HAS_SDL3_TESTS
// Shortcuts follow what the key types, not where it sits: on a German QWERTZ keyboard the key labelled Z sends SDL_SCANCODE_Y with
// the keycode SDLK_Z (and Y the reverse), on a French AZERTY keyboard the key labelled A sends SDL_SCANCODE_Q with SDLK_A.
void TestSDL3KeyTranslationFollowsLayout()
{
    using NoxUI::Detail::TranslateSDLKey;
    // QWERTZ: Ctrl+Z (labelled) must be UIKey::Z, Ctrl+Y (labelled) UIKey::Y.
    CHECK(TranslateSDLKey(SDLK_Z, SDL_SCANCODE_Y) == UIKey::Z);
    CHECK(TranslateSDLKey(SDLK_Y, SDL_SCANCODE_Z) == UIKey::Y);
    // AZERTY: A/Q and Z/W swapped, M on the semicolon place.
    CHECK(TranslateSDLKey(SDLK_A, SDL_SCANCODE_Q) == UIKey::A);
    CHECK(TranslateSDLKey(SDLK_Q, SDL_SCANCODE_A) == UIKey::Q);
    CHECK(TranslateSDLKey(SDLK_W, SDL_SCANCODE_Z) == UIKey::W);
    CHECK(TranslateSDLKey(SDLK_M, SDL_SCANCODE_SEMICOLON) == UIKey::M);
    // US QWERTY is unchanged.
    CHECK(TranslateSDLKey(SDLK_Z, SDL_SCANCODE_Z) == UIKey::Z);
    CHECK(TranslateSDLKey(SDLK_C, SDL_SCANCODE_C) == UIKey::C);
    CHECK(TranslateSDLKey(SDLK_5, SDL_SCANCODE_5) == UIKey::D5);
    // Punctuation by keycode (QWERTZ types '-' on the US slash place) ...
    CHECK(TranslateSDLKey(SDLK_MINUS, SDL_SCANCODE_SLASH) == UIKey::Minus);
    // ... and by place when the layout types a non-ASCII character there (QWERTZ 'ö' on the semicolon place).
    CHECK(TranslateSDLKey(static_cast<SDL_Keycode>(0xF6u), SDL_SCANCODE_SEMICOLON) == UIKey::Semicolon);
    // A letter place that types no Latin letter is no letter key (it must not become the QWERTY letter of that place).
    CHECK(TranslateSDLKey(static_cast<SDL_Keycode>(0x0444u), SDL_SCANCODE_A) == UIKey::None);
    // Named keys keep their place: F-keys, arrows, Return, Delete, modifiers, keypad Enter.
    CHECK(TranslateSDLKey(SDLK_F5, SDL_SCANCODE_F5) == UIKey::F5);
    CHECK(TranslateSDLKey(SDLK_LEFT, SDL_SCANCODE_LEFT) == UIKey::Left);
    CHECK(TranslateSDLKey(SDLK_RETURN, SDL_SCANCODE_RETURN) == UIKey::Return);
    CHECK(TranslateSDLKey(SDLK_DELETE, SDL_SCANCODE_DELETE) == UIKey::Delete);
    CHECK(TranslateSDLKey(SDLK_LCTRL, SDL_SCANCODE_LCTRL) == UIKey::LeftCtrl);
    CHECK(TranslateSDLKey(SDLK_KP_ENTER, SDL_SCANCODE_KP_ENTER) == UIKey::KeypadEnter);
    CHECK(TranslateSDLKey(SDLK_SPACE, SDL_SCANCODE_SPACE) == UIKey::Space);
    // The place-based translation stays for keys that belong to a place (WASD).
    CHECK(NoxUI::Detail::TranslateSDLScancode(SDL_SCANCODE_Y) == UIKey::Y);

    // (DispatchSDLEventToContext calls SDL_GetModState, a library function, so the dispatch itself is not run here: it calls
    // TranslateSDLKey for SDL_EVENT_KEY_DOWN and SDL_EVENT_KEY_UP.)
}
#endif

int main()
{
    TestRefAndWeakRef();
    TestStateHasherEmptyView();
    TestVisibleToggleMeasureCache();
    TestStackBoxAndScrollViewMargins();
    TestGridBoxFixedColumnsHeightForWidth();
    TestFocusAndInputBehavior();
    TestTextInputBlinkIdleHash();
    TestThemeFixes();
    TestCommandListFixes();
    TestAssetPickerRows();
    TestMixedVectorAxis();
    TestVectorPrefixLayout();
    TestColorFieldSwatch();
    TestDragScalarBadFormat();
    TestPartialStyleCascadeAndInlineOverrides();
    TestVisibilityHiddenVsCollapsed();
    TestUIGridTracksAndSpans();
    TestUIDockPanelAndCanvasAndOverlayAndSpacer();
    TestOverlayStackAndFocusNavigation();
    TestDropdownInsideModalKeepsModal();
    TestRenderTransformOpacityAndTween();
    TestUtf8AndTextInputEditing();
    TestMarkupXmlAndNuibBinaryRoundTrip();
    TestCssStyleParser();
    TestObservableBindingsAndAutoPrune();
    TestLiveInspectorOverlay();
    TestFixedSizeUnderStretchAndCoreUpgrades();
    TestPaintCacheWithRenderTransformAndOpacity();
    TestDataContextCommandsRepeaterAndDocument();
    TestNoesisStudio4ParityFeatures();
    TestImageRegionSliceAndWholeScale();
    TestButtonContent();
    TestThorVGAndLottie();
    TestSvgIconsAndStrokeCaps();
    TestThemeSettings();
    TestButtonIcons();
    TestKeyChipAndCategorySidebar();
    TestSettingsView();
    TestSettingsCardsAndChoices();
    TestIndentedRowsLineUp();
    TestWrapBoxStyleGap();
    TestStackWhenCramped();
    TestButtonMinimumWidth();
    TestStackedFullWidth();
    TestStyledBadge();
    TestStyleFontAndMaxWidth();
    TestResponsiveLayout();
    TestStyleLayoutKeys();
    TestDockPanelMinWidth();
    TestButtonChevron();
    TestMeasureUtf8();
    TestTabBarFromTheme();
    TestDockPanelBadge();
    TestDockClosablePanels();
    TestDockSplitRatioRoundTrip();
    TestSplitterFixedPane();
    TestClipRadiiFollowBackground();
    TestHorizontalStackDivider();
    TestContextVariantLayout();
    TestVideoStreamingAndFFmpeg();
    TestUIDocumentV2BinaryBundleRoundTrip();
#ifdef NOXUI_HAS_SDL3_TESTS
    TestSDL3KeyTranslationFollowsLayout();
#endif
#ifdef NOXUI_HAS_EDITOR_TESTS
    TestEditorInteractiveClicksAndViewportResize();
#endif

    if (g_Failures == 0)
    {
        std::printf("[NoxUITests] All unit tests passed.\n");
        return 0;
    }
    std::fprintf(stderr, "[NoxUITests] %d test(s) failed.\n", g_Failures);
    return 1;
}
