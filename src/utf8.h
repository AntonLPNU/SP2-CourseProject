// Курсовий проєкт з системного програмування. Транслятор V07.
// Волос Антон Володимирович, КІ-304. Версія від 01.12.2026.

#pragma once

#include <cstdint>
#include <string_view>

struct Utf8Char
{
    std::uint32_t value = 0;
    std::size_t bytes = 0;
};

// Нульова довжина означає пошкоджену або обірвану послідовність.
inline Utf8Char decodeUtf8(std::string_view source, std::size_t pos)
{
    if (pos >= source.size())
        return {};
    const auto first = static_cast<unsigned char>(source[pos]);
    if (first < 0x80)
        return {first, 1};
    if (first < 0xC2 || first > 0xF4)
        return {};

    const std::size_t bytes = first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
    const std::uint32_t minimum = bytes == 2 ? 0x80 : bytes == 3 ? 0x800 : 0x10000;
    if (source.size() - pos < bytes)
        return {};
    std::uint32_t value = first & (0x7F >> bytes);
    for (std::size_t i = 1; i < bytes; ++i)
    {
        const auto next = static_cast<unsigned char>(source[pos + i]);
        if ((next & 0xC0) != 0x80)
            return {};
        value = (value << 6) | (next & 0x3F);
    }
    if (value < minimum || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF))
        return {};
    return {value, bytes};
}
