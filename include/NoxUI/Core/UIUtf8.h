#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace NoxUI
{
    // Decodes one UTF-8 codepoint starting at `index` and advances `index`.
    // Fast-paths ASCII (< 0x80) and returns 0xFFFD on malformed byte sequences.
    inline uint32_t DecodeUtf8(std::string_view text, size_t& index)
    {
        if (index >= text.size())
            return 0;
        const uint8_t b0 = static_cast<uint8_t>(text[index]);
        if (b0 < 0x80u)
        {
            ++index;
            return b0;
        }
        if ((b0 & 0xE0u) == 0xC0u && index + 1 < text.size())
        {
            const uint8_t b1 = static_cast<uint8_t>(text[index + 1]);
            if ((b1 & 0xC0u) == 0x80u)
            {
                const uint32_t cp = ((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu);
                if (cp >= 0x80u)
                {
                    index += 2;
                    return cp;
                }
            }
        }
        else if ((b0 & 0xF0u) == 0xE0u && index + 2 < text.size())
        {
            const uint8_t b1 = static_cast<uint8_t>(text[index + 1]);
            const uint8_t b2 = static_cast<uint8_t>(text[index + 2]);
            if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u)
            {
                const uint32_t cp = ((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
                if (cp >= 0x800u && (cp < 0xD800u || cp > 0xDFFFu))
                {
                    index += 3;
                    return cp;
                }
            }
        }
        else if ((b0 & 0xF8u) == 0xF0u && index + 3 < text.size())
        {
            const uint8_t b1 = static_cast<uint8_t>(text[index + 1]);
            const uint8_t b2 = static_cast<uint8_t>(text[index + 2]);
            const uint8_t b3 = static_cast<uint8_t>(text[index + 3]);
            if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u)
            {
                const uint32_t cp = ((b0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
                if (cp >= 0x10000u && cp <= 0x10FFFFu)
                {
                    index += 4;
                    return cp;
                }
            }
        }
        ++index;
        return 0xFFFDu;
    }

    inline bool IsUtf8Continuation(uint8_t b) { return (b & 0xC0u) == 0x80u; }

    inline size_t PrevUtf8Char(std::string_view text, size_t bytePos)
    {
        if (bytePos == 0 || text.empty())
            return 0;
        size_t pos = bytePos > text.size() ? text.size() : bytePos;
        --pos;
        while (pos > 0 && IsUtf8Continuation(static_cast<uint8_t>(text[pos])))
            --pos;
        return pos;
    }

    inline size_t NextUtf8Char(std::string_view text, size_t bytePos)
    {
        if (bytePos >= text.size())
            return text.size();
        size_t pos = bytePos + 1;
        while (pos < text.size() && IsUtf8Continuation(static_cast<uint8_t>(text[pos])))
            ++pos;
        return pos;
    }

    inline bool IsWordChar(uint32_t cp)
    {
        if (cp < 0x80u)
            return std::isalnum(static_cast<int>(cp)) != 0 || cp == '_';
        return cp > 0x7Fu;
    }

    inline size_t PrevUtf8Word(std::string_view text, size_t bytePos)
    {
        size_t pos = bytePos > text.size() ? text.size() : bytePos;
        while (pos > 0)
        {
            const size_t prev = PrevUtf8Char(text, pos);
            size_t tmp = prev;
            if (IsWordChar(DecodeUtf8(text, tmp)))
                break;
            pos = prev;
        }
        while (pos > 0)
        {
            const size_t prev = PrevUtf8Char(text, pos);
            size_t tmp = prev;
            if (!IsWordChar(DecodeUtf8(text, tmp)))
                break;
            pos = prev;
        }
        return pos;
    }

    inline size_t NextUtf8Word(std::string_view text, size_t bytePos)
    {
        size_t pos = bytePos > text.size() ? text.size() : bytePos;
        while (pos < text.size())
        {
            size_t tmp = pos;
            if (!IsWordChar(DecodeUtf8(text, tmp)))
                break;
            pos = tmp;
        }
        while (pos < text.size())
        {
            size_t tmp = pos;
            if (IsWordChar(DecodeUtf8(text, tmp)))
                break;
            pos = tmp;
        }
        return pos;
    }
}
