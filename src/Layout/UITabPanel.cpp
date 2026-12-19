#include "NoxUI/Layout/UITabPanel.h"

#include <algorithm>

#include "NoxUI/Core/UIContext.h"
#include "NoxUI/Layout/UIWindow.h"
#include "NoxUI/Rendering/UIDrawList.h"
#include "NoxUI/Rendering/UIIcons.h"
#include "NoxUI/Widgets/UIButton.h"

namespace NoxUI
{
    namespace
    {
        class UITabButton final : public UIButton
        {
        public:
            void HashState(UIStateHasher& h) const override
            {
                UIButton::HashState(h);
                h(m_Pressed, m_DraggedOut, m_PressPos, static_cast<bool>(OnClose), static_cast<bool>(OnContextMenu), m_OverClose, m_ClosePressed);
            }
            const std::type_info& StateHashClass() const override { return typeid(UITabButton); }
            explicit UITabButton(std::string text)
                : UIButton(std::move(text), {})
            {
            }

            std::function<void()> OnActivate;
            std::function<void(UIVec2)> OnDragOut;
            // Set: the tab has a close mark and closes on a middle click (UITabPanel::SetTabsClosable).
            std::function<void()> OnClose;
            // Set: a right click asks for the tab's menu (UITabPanel::OnTabContextMenu).
            std::function<void()> OnContextMenu;

            // The close mark: a square close_size wide (theme "Tab" metric, 16) at the tab's right end, inside its padding.
            UIRect GetCloseRect() const
            {
                if (!OnClose)
                    return {};
                const UIRect& b = GetBounds();
                const float size = CloseSize();
                const float right = b.Max.x - std::max(6.0f, GetResolvedStyle().Padding.Right * 0.5f);
                const float midY = (b.Min.y + b.Max.y) * 0.5f;
                return { { right - size, midY - size * 0.5f }, { right, midY + size * 0.5f } };
            }

            bool OnPointerDown(const UIPointerEvent& e) override
            {
                if (!IsEnabled())
                    return false;
                if (e.Button == 3 && OnContextMenu)
                {
                    if (OnActivate)
                        OnActivate();
                    auto menu = OnContextMenu; // (the menu may change the tab bar)
                    menu();
                    return true;
                }
                if (e.Button == 2 && OnClose)
                {
                    m_ClosePressed = true;
                    return true;
                }
                if (e.Button != 1)
                    return false;
                if (OnClose && GetCloseRect().Inset(UIThickness::All(-3.0f)).Contains(e.Position))
                {
                    m_ClosePressed = true; // (closes on release over the mark; no activation, no tear-out)
                    return true;
                }
                m_Pressed = true;
                m_DraggedOut = false;
                m_PressPos = e.Position;
                if (OnActivate)
                    OnActivate();
                return true;
            }

            bool OnPointerMove(const UIPointerEvent& e) override
            {
                m_OverClose = OnClose && GetCloseRect().Inset(UIThickness::All(-3.0f)).Contains(e.Position);
                if (m_Pressed && !m_DraggedOut)
                {
                    const float dx = e.Position.x - m_PressPos.x;
                    const float dy = e.Position.y - m_PressPos.y;
                    if (dx * dx + dy * dy > 64.0f) // > 8px drag threshold
                    {
                        m_DraggedOut = true;
                        m_Pressed = false;
                        auto cb = OnDragOut;
                        if (cb)
                            cb(e.Position);
                        return true;
                    }
                }
                return UIButton::OnPointerMove(e);
            }

            bool OnPointerUp(const UIPointerEvent& e) override
            {
                if (m_ClosePressed && (e.Button == 1 || e.Button == 2))
                {
                    m_ClosePressed = false;
                    m_Pressed = false;
                    const bool inside = e.Button == 2 ? GetBounds().Contains(e.Position)
                                                      : GetCloseRect().Inset(UIThickness::All(-3.0f)).Contains(e.Position);
                    if (inside && OnClose)
                    {
                        auto close = OnClose; // (closing removes this tab)
                        close();
                    }
                    return true;
                }
                if (e.Button == 1)
                {
                    m_Pressed = false;
                    m_DraggedOut = false;
                }
                return UIButton::OnPointerUp(e);
            }

            bool OnPointerLeave(const UIPointerEvent& e) override
            {
                m_OverClose = false;
                return UIButton::OnPointerLeave(e);
            }

        protected:
            float CloseSize() const { return GetResolvedStyle().Metric("close_size", 16.0f); }
            float CloseRoom() const { return OnClose ? CloseSize() + GetResolvedStyle().Metric("close_gap", 6.0f) : 0.0f; }

            UIVec2 ComputeDesiredSize() override
            {
                UIVec2 size = UIButton::ComputeDesiredSize();
                size.x += CloseRoom();
                return size;
            }

            void ArrangeChildren(const UIRect& contentRect) override
            {
                m_ReserveRight = CloseRoom(); // (the text keeps clear of the close mark)
                UIButton::ArrangeChildren(contentRect);
            }

            // A theme with the setting "tab_indicator: underline" marks the open tab with a line under its text in the Accent
            // colour (underline tabs); without it the "Tab.active" style alone shows which tab is open.
            void OnPaint(UIDrawList& drawList, const UITheme& theme) override
            {
                UIButton::OnPaint(drawList, theme);
                PaintCloseMark(drawList, theme);
                if (StyleClass != "Tab.active" || theme.GetSetting("tab_indicator") != "underline")
                    return;
                // The line's inset from the tab's sides and its height come from the theme ("Tab.active" metrics underline_inset,
                // underline_height), its colour from the token TabUnderline (else Accent).
                const UIRect& b = GetBounds();
                const UIStyleBox& style = GetResolvedStyle();
                const float inset = std::min(style.Metric("underline_inset", 10.0f), b.Width() * 0.2f);
                const float thickness = std::max(style.Metric("underline_height", 2.0f), 1.0f);
                const UIColor accent = theme.GetToken("Accent", { 1.0f, 1.0f, 1.0f, 1.0f });
                drawList.AddRoundedRect({ b.Min.x + inset, b.Max.y - thickness }, { b.Max.x - inset, b.Max.y },
                                        theme.GetToken("TabUnderline", accent), glm::vec4(style.Metric("underline_radius", 0.0f)));
            }

            // The X on the open tab and on a tab under the mouse (Unreal's tabs): muted, Text under the mouse with a ControlHover square
            // behind it.
            void PaintCloseMark(UIDrawList& drawList, const UITheme& theme)
            {
                if (!OnClose)
                    return;
                const bool show = StyleClass == "Tab.active" || HasState(GetState(), UIState::Hovered) || m_OverClose;
                if (!show)
                    return;
                const UIRect r = GetCloseRect();
                if (m_OverClose)
                    drawList.AddRoundedRect(r.Min, r.Max, theme.GetToken("ControlHover", { 1.0f, 1.0f, 1.0f, 0.1f }), glm::vec4(3.0f));
                const UIColor color = theme.GetToken(m_OverClose ? "Text" : "TextMuted", { 0.8f, 0.8f, 0.8f, 1.0f });
                const float inset = std::round(r.Width() * 0.28f);
                Icons::DrawSegment(drawList, { r.Min.x + inset, r.Min.y + inset }, { r.Max.x - inset, r.Max.y - inset }, 1.5f, color);
                Icons::DrawSegment(drawList, { r.Max.x - inset, r.Min.y + inset }, { r.Min.x + inset, r.Max.y - inset }, 1.5f, color);
            }

        private:
            bool m_Pressed = false;
            bool m_DraggedOut = false;
            UIVec2 m_PressPos{ 0.0f, 0.0f };
            bool m_OverClose = false;
            bool m_ClosePressed = false;
        };

        // ImGui-style top-left corner triangle handle shown only on docked NoTabBar panels that allow undocking.
        class UICornerUndockHandle final : public UIElement
        {
        public:
            void HashState(UIStateHasher& h) const override
            {
                UIElement::HashState(h);
                h(static_cast<const void*>(&m_Owner), m_Pressed, m_DraggedOut, m_PressPos); // (the owner's state: its own HashState)
            }
            const std::type_info& StateHashClass() const override { return typeid(UICornerUndockHandle); }
            explicit UICornerUndockHandle(UITabPanel& owner) : m_Owner(owner)
            {
                HitTestMode = UIHitTestMode::Self;
                DrawBackground = false;
                WidthMode = UISizeMode::Fixed;
                HeightMode = UISizeMode::Fixed;
                FixedSize = { 0.0f, 0.0f };
                Visible = false;
                Tooltip = "Drag corner to move / undock";
            }

            UIElement* HitTest(const UIVec2& pos) override
            {
                if (!Visible || !IsEnabled())
                    return nullptr;
                const UIRect& b = GetBounds();
                if (!b.Contains(pos))
                    return nullptr;
                const float lx = pos.x - b.Min.x;
                const float ly = pos.y - b.Min.y;
                return (lx + ly <= kHandleExtent + 2.0f) ? this : nullptr;
            }

            bool OnPointerDown(const UIPointerEvent& e) override
            {
                if (e.Button != 1 || !IsEnabled())
                    return false;
                m_Pressed = true;
                m_DraggedOut = false;
                m_PressPos = e.Position;
                return true;
            }

            bool OnPointerMove(const UIPointerEvent& e) override
            {
                if (m_Pressed && !m_DraggedOut)
                {
                    const float dx = e.Position.x - m_PressPos.x;
                    const float dy = e.Position.y - m_PressPos.y;
                    if (dx * dx + dy * dy > 36.0f)
                    {
                        m_DraggedOut = true;
                        m_Pressed = false;
                        if (m_Owner.OnTabDragOut && m_Owner.GetActiveTab() < m_Owner.GetTabCount())
                            m_Owner.OnTabDragOut(m_Owner.GetActiveTab(), e.Position);
                        return true;
                    }
                }
                return false;
            }

            bool OnPointerUp(const UIPointerEvent& e) override
            {
                if (e.Button == 1)
                {
                    m_Pressed = false;
                    m_DraggedOut = false;
                }
                return true;
            }

        protected:
            void OnPaint(UIDrawList& drawList, const UITheme& theme) override
            {
                const UIRect& b = GetBounds();
                const bool hovered = HasState(GetState(), UIState::Hovered) || m_Pressed;
                const UIColor col = hovered
                    ? theme.GetToken("Accent", { 0.35f, 0.62f, 0.98f, 0.92f })
                    : theme.GetToken("TextFaint", { 0.48f, 0.54f, 0.64f, 0.55f });

                // Solid upper-left right-triangle drawn cleanly in 1px horizontal strips.
                constexpr int kSteps = 10;
                for (int i = 0; i < kSteps; ++i)
                {
                    const float w = static_cast<float>(kSteps - i);
                    const float y = b.Min.y + static_cast<float>(i);
                    drawList.AddRoundedRect({ b.Min.x, y }, { b.Min.x + w, y + 1.0f }, col);
                }
            }

        private:
            static constexpr float kHandleExtent = 12.0f;
            UITabPanel& m_Owner;
            bool m_Pressed = false;
            bool m_DraggedOut = false;
            UIVec2 m_PressPos{ 0.0f, 0.0f };
        };
    }

    UITabPanel::UITabPanel()
        : UIStackBox(UIOrientation::Vertical, 0.0f)
    {
        StyleClass = "Panel";
        DrawBackground = true;
        Padding = UIThickness::All(0.0f);

        m_TabBar = Ref<UIStackBox>(new UIStackBox(UIOrientation::Horizontal, 2.0f));
        m_TabBar->StyleClass = "TabBar";
        m_TabBar->DrawBackground = true;
        m_TabBar->HeightMode = UISizeMode::Auto;
        m_TabBar->Padding = { 6.0f, 4.0f, 6.0f, 0.0f };
        m_TabBar->PaddingFromStyle = true; // (the theme's TabBar padding; both built-in themes give 6, 4, 6, 0)

        m_ContentHost = Ref<UIStackBox>(new UIStackBox(UIOrientation::Vertical, 0.0f));
        m_ContentHost->WidthMode = UISizeMode::Fill;
        m_ContentHost->HeightMode = UISizeMode::Fill;
        m_ContentHost->Padding = UIThickness::All(10.0f);

        m_CornerHandle = Ref<UIElement>(new UICornerUndockHandle(*this));

        AddChild(m_TabBar);
        AddChild(m_ContentHost);
        AddChild(m_CornerHandle);
    }

    size_t UITabPanel::FindTabIndex(const UIButton* btn) const
    {
        for (size_t i = 0; i < m_Tabs.size(); ++i)
        {
            if (m_Tabs[i].Button.get() == btn)
                return i;
        }
        return m_Tabs.size();
    }

    size_t UITabPanel::AddTab(const std::string& title, const Ref<UIElement>& content)
    {
        return InsertTab(m_Tabs.size(), title, content);
    }

    size_t UITabPanel::InsertTab(size_t index, const std::string& title, const Ref<UIElement>& content)
    {
        const size_t insertIdx = std::min(index, m_Tabs.size());
        Ref<UITabButton> btn(new UITabButton(title));
        UITabButton* rawBtn = btn.get();
        btn->OnActivate = [this, rawBtn]()
        {
            const size_t currentIdx = FindTabIndex(rawBtn);
            if (currentIdx < m_Tabs.size())
                SetActiveTab(currentIdx);
        };
        btn->OnDragOut = [this, rawBtn](UIVec2 pos)
        {
            const size_t currentIdx = FindTabIndex(rawBtn);
            auto cb = OnTabDragOut;
            if (cb && currentIdx < m_Tabs.size())
                cb(currentIdx, pos);
        };
        btn->StyleClass = "Tab";
        btn->VAlign = UIAlignment::Center;
        if (TabBadgeFor)
            btn->Badge = TabBadgeFor(title);

        if (content)
        {
            content->WidthMode = UISizeMode::Fill;
            content->HeightMode = UISizeMode::Fill;
            m_ContentHost->AddChild(content);
        }

        m_Tabs.insert(m_Tabs.begin() + static_cast<ptrdiff_t>(insertIdx), { title, btn, content });
        HookTabButtonClose(m_Tabs[insertIdx]);
        m_TabBar->ClearChildren();
        for (const auto& t : m_Tabs)
        {
            if (t.Button)
                m_TabBar->AddChild(t.Button);
        }

        if (m_Tabs.size() == 1)
            m_ActiveIndex = 0;
        else if (insertIdx <= m_ActiveIndex && m_ActiveIndex + 1 < m_Tabs.size())
            ++m_ActiveIndex;
        RefreshTabStyles();
        return insertIdx;
    }

    size_t UITabPanel::ComputeTabInsertIndex(float pointerX, float& outInsertX) const
    {
        const UIRect& barBounds = m_TabBar->GetBounds();
        if (m_Tabs.empty())
        {
            outInsertX = barBounds.Min.x + 8.0f;
            return 0;
        }

        for (size_t i = 0; i < m_Tabs.size(); ++i)
        {
            if (!m_Tabs[i].Button)
                continue;
            const UIRect& tb = m_Tabs[i].Button->GetBounds();
            const float midX = (tb.Min.x + tb.Max.x) * 0.5f;
            if (pointerX < midX)
            {
                outInsertX = (i == 0) ? (tb.Min.x - 2.0f) : (tb.Min.x - 2.0f);
                return i;
            }
        }

        const UIRect& lastB = m_Tabs.back().Button ? m_Tabs.back().Button->GetBounds() : barBounds;
        outInsertX = lastB.Max.x + 2.0f;
        return m_Tabs.size();
    }

    void UITabPanel::SetActiveTab(size_t index)
    {
        if (index >= m_Tabs.size())
            return;
        const bool changed = (m_ActiveIndex != index);
        m_ActiveIndex = index;
        RefreshTabStyles();
        if (changed && OnActiveTabChanged)
            OnActiveTabChanged(m_ActiveIndex);
    }

    const std::string& UITabPanel::GetTabTitle(size_t index) const
    {
        static const std::string kEmpty;
        return index < m_Tabs.size() ? m_Tabs[index].Title : kEmpty;
    }

    void UITabPanel::SetTabTitle(size_t index, const std::string& title)
    {
        if (index >= m_Tabs.size())
            return;
        m_Tabs[index].Title = title;
        if (m_Tabs[index].Button)
            m_Tabs[index].Button->SetText(title);
    }

    void UITabPanel::SetTabBadge(size_t index, const std::string& badge)
    {
        if (index < m_Tabs.size() && m_Tabs[index].Button)
            m_Tabs[index].Button->Badge = badge;
    }

    Ref<UIElement> UITabPanel::GetTabContent(size_t index) const
    {
        return index < m_Tabs.size() ? m_Tabs[index].Content : nullptr;
    }

    bool UITabPanel::RemoveTab(size_t index)
    {
        if (index >= m_Tabs.size())
            return false;

        if (m_Tabs[index].Button)
            m_TabBar->RemoveChild(m_Tabs[index].Button);
        if (m_Tabs[index].Content)
            m_ContentHost->RemoveChild(m_Tabs[index].Content);

        m_Tabs.erase(m_Tabs.begin() + static_cast<ptrdiff_t>(index));
        if (!m_Tabs.empty())
            m_ActiveIndex = std::min(m_ActiveIndex, m_Tabs.size() - 1);
        else
            m_ActiveIndex = 0;
        RefreshTabStyles();
        return true;
    }

    bool UITabPanel::DetachTabToWindow(size_t index, UIContext& context)
    {
        if (index >= m_Tabs.size())
            return false;

        std::string title = m_Tabs[index].Title;
        Ref<UIElement> content = m_Tabs[index].Content;
        if (!RemoveTab(index))
            return false;

        Ref<UIAnchorBox> host(new UIAnchorBox());
        host->HitTestMode = UIHitTestMode::PassThrough;

        Ref<UIWindow> win(new UIWindow(title, [this, &context, title, content]()
        {
            UITabPanel* self = this;
            UIContext& ctx = context;
            std::string tabTitle = title;
            Ref<UIElement> tabContent = content;
            ctx.ClearOverlay();
            if (tabContent)
                self->AddTab(tabTitle, tabContent);
        }));
        win->FixedSize = { 460.0f, 320.0f };
        if (content)
        {
            content->Visible = true;
            win->AddContent(content);
        }
        host->AddChild(win);
        context.SetOverlay(host);
        return true;
    }

    void UITabPanel::HookTabButtonClose(TabEntry& entry)
    {
        auto* btn = static_cast<UITabButton*>(entry.Button.get());
        if (!btn)
            return;
        if (!m_TabsClosable)
        {
            btn->OnClose = nullptr;
            btn->OnContextMenu = nullptr;
            return;
        }
        btn->OnClose = [this, btn]()
        {
            const size_t index = FindTabIndex(btn);
            auto cb = OnTabClose;
            if (cb && index < m_Tabs.size())
                cb(index);
        };
        btn->OnContextMenu = [this, btn]()
        {
            const size_t index = FindTabIndex(btn);
            auto cb = OnTabContextMenu;
            if (cb && index < m_Tabs.size())
                cb(index, btn->GetBounds());
        };
    }

    void UITabPanel::SetTabsClosable(bool closable)
    {
        if (m_TabsClosable == closable)
            return;
        m_TabsClosable = closable;
        for (TabEntry& entry : m_Tabs)
            HookTabButtonClose(entry);
    }

    void UITabPanel::SetTabBarVisible(bool visible)
    {
        if (m_TabBar)
            m_TabBar->Visible = visible;
        RefreshCornerHandleVisibility();
    }

    void UITabPanel::SetShowUndockCornerHandle(bool show)
    {
        m_ShowUndockCornerHandle = show;
        RefreshCornerHandleVisibility();
    }

    void UITabPanel::RefreshCornerHandleVisibility()
    {
        if (m_CornerHandle)
            m_CornerHandle->Visible = m_ShowUndockCornerHandle && (!m_TabBar || !m_TabBar->Visible) && !m_Tabs.empty();
    }

    void UITabPanel::ArrangeChildren(const UIRect& contentRect)
    {
        UIStackBox::ArrangeChildren(contentRect);
        if (m_CornerHandle && m_CornerHandle->Visible)
        {
            const UIRect& b = GetBounds();
            m_CornerHandle->Arrange({ b.Min, { b.Min.x + 13.0f, b.Min.y + 13.0f } });
        }
    }

    void UITabPanel::RefreshTabStyles()
    {
        for (size_t i = 0; i < m_Tabs.size(); ++i)
        {
            const bool active = (i == m_ActiveIndex);
            if (m_Tabs[i].Button)
                m_Tabs[i].Button->StyleClass = active ? "Tab.active" : "Tab";
            if (m_Tabs[i].Content)
                m_Tabs[i].Content->Visible = active;
        }
        RefreshCornerHandleVisibility();
    }

    void UITabPanel::HashState(UIStateHasher& h) const
    {
        UIStackBox::HashState(h);
        h(m_TabBar, m_ContentHost, m_CornerHandle, m_ActiveIndex, m_ShowUndockCornerHandle, m_TabsClosable);
        h.Add(m_Tabs.size());
        for (const TabEntry& tab : m_Tabs)
            h(tab.Title, tab.Button, tab.Content);
    }
}
