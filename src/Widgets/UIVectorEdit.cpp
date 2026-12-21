#include "NoxUI/Widgets/UIVectorEdit.h"

#include <algorithm>

#include "NoxUI/Widgets/UIDragScalar.h"

namespace NoxUI
{
    UIVectorEdit::UIVectorEdit(
        int components,
        const glm::vec4& initialValue,
        float speed,
        std::function<void(const glm::vec4&)> onChanged)
        : UIStackBox(UIOrientation::Horizontal, 4.0f)
        , OnChanged(std::move(onChanged))
        , m_Components(std::clamp(components, 2, 4))
    {
        WidthMode = UISizeMode::Fill;
        StyleClasses.emplace_back("VectorFields");

        static const char* kPrefixes[4] = { "X", "Y", "Z", "W" };
        static const char* kColorTokens[4] = { "AxisX", "AxisY", "AxisZ", "AxisW" };
        static constexpr UIColor kColors[4] = {
            { 0.85f, 0.28f, 0.28f, 1.0f },
            { 0.26f, 0.72f, 0.36f, 1.0f },
            { 0.24f, 0.54f, 0.90f, 1.0f },
            { 0.68f, 0.42f, 0.88f, 1.0f }
        };

        for (int i = 0; i < m_Components; ++i)
        {
            auto scalar = Ref<UIDragScalar>(new UIDragScalar(initialValue[i], speed));
            scalar->StyleClasses.emplace_back("VectorAxis");
            scalar->Prefix = kPrefixes[i];
            scalar->PrefixColor = kColors[i];
            scalar->PrefixColorToken = kColorTokens[i]; // the theme's axis colours (the editor's gizmo colours)
            scalar->DefaultValue = 0.0f;
            scalar->ResetOnPrefixClick = true;
            scalar->Tooltip = std::string(kPrefixes[i]) + ": drag to scrub, click to type, click " + kPrefixes[i] + " to reset";
            scalar->FontSize = 15.0f;
            scalar->Format = "{:.3f}";
            scalar->TrimZeros = true;
            scalar->MinSize.x = 0.0f;
            scalar->WidthMode = UISizeMode::Fill;
            scalar->OnChanged = [this, i](float value)
            {
                if (OnAxisChanged)
                    OnAxisChanged(i, value);
                if (OnChanged)
                    OnChanged(GetValue());
            };
            m_Axes[i] = scalar;
            AddChild(scalar);
        }
    }

    void UIVectorEdit::SetDefaultValue(const glm::vec4& defaults)
    {
        for (int i = 0; i < m_Components; ++i)
        {
            if (m_Axes[i])
                m_Axes[i]->DefaultValue = defaults[i];
        }
    }

    void UIVectorEdit::SetValue(const glm::vec4& value, bool notify)
    {
        for (int i = 0; i < m_Components; ++i)
        {
            if (m_Axes[i])
                m_Axes[i]->Value = value[i];
        }
        if (notify && OnChanged)
            OnChanged(GetValue());
    }

    void UIVectorEdit::SetSpeed(float speed)
    {
        for (int i = 0; i < m_Components; ++i)
        {
            if (m_Axes[i])
                m_Axes[i]->Speed = speed;
        }
    }

    void UIVectorEdit::SetFormat(const std::string& format)
    {
        for (int i = 0; i < m_Components; ++i)
        {
            if (m_Axes[i])
                m_Axes[i]->Format = format;
        }
    }

    glm::vec4 UIVectorEdit::GetValue() const
    {
        glm::vec4 v(0.0f);
        for (int i = 0; i < m_Components; ++i)
        {
            if (m_Axes[i])
                v[i] = m_Axes[i]->Value;
        }
        return v;
    }

    bool UIVectorEdit::IsEditing() const
    {
        for (int i = 0; i < m_Components; ++i)
        {
            if (m_Axes[i] && m_Axes[i]->IsInteracting())
                return true;
        }
        return false;
    }

    void UIVectorEdit::HashState(UIStateHasher& h) const
    {
        UIStackBox::HashState(h);
        h(m_Components, m_Axes[0], m_Axes[1], m_Axes[2], m_Axes[3]);
    }
}
