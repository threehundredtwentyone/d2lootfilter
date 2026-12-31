#pragma once
#include "D2Ptrs.h"

// Optional 1.13c adapter. D2GL owns the renderer and all its settings.
namespace D2GLCompat {
    using Query = BOOL (__stdcall*)(int);
    inline Query query = nullptr;
    inline bool HDText() {
        constexpr int hdText = 3; // D2GL_CONFIG_HD_TEXT in the public d2gl.h
        return query && query(hdText);
    }

    // The client keeps up to 32 entries. Use its actual hit rectangle and
    // item pointer, never match by name (two identical labels can coexist).
    struct GroundLabel {
        LONG left, top, right, bottom;
        Unit* item;
        wchar_t text[128];
        uint32_t background, mode, color;
    };
    static_assert(sizeof(GroundLabel) == 0x120);
    static_assert(offsetof(GroundLabel, text) == 0x14);

    using Frame = void (__fastcall*)(const wchar_t*, int, int, uint32_t, uint32_t);
    using HealthFrame = void (__fastcall*)(const wchar_t*, int, int, uint32_t, uint32_t, uint32_t);
    inline Frame originalFrame = nullptr;
    inline HealthFrame originalHealthFrame = nullptr;
    void __fastcall DrawFrame(const wchar_t* text, int x, int y, uint32_t color, uint32_t centered);
    void __fastcall DrawHealthFrame(const wchar_t* text, int x, int y, uint32_t color, uint32_t centered, uint32_t hp);
    bool DrawStyledLabel(const GroundLabel& label);
    void Initialize();
}
