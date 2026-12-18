#pragma once
#define NOMINMAX
#include <windows.h>
#undef GetCurrentTime
#include <xamlom.h>

inline constexpr GUID siteId{0xed038819,0x4d18,0x4022,{0x9b,0x18,0x35,0xe9,0xb9,0x80,0xe7,0x38}};
inline constexpr wchar_t channel[]=L"Local\\TaskbarIconFix.Request.2";
inline constexpr wchar_t watchChannel[]=L"Local\\TaskbarIconFix.Session.5";
inline constexpr wchar_t wakeName[]=L"Local\\TaskbarIconFix.Wake.5";
inline constexpr wchar_t doneName[]=L"Local\\TaskbarIconFix.Done.5";
constexpr int maxIcons=64;
struct Request {
    DWORD pid;
    int count;
    POINT centers[maxIcons];
    LONG matched, restored, errors;
    bool soft;
    DWORD owner;
    LONG state, sequence, inspected, changed, micros;
    LONG ticket, completed, verified, pending, covered;
    ULONGLONG selected;
    LONG guard, layouts, parked, suppressed, returned, peakUs;
    LONG recycled, early, resetDone;
    alignas(8) LONG64 switchAt;
    LONG candidates, rowSlides, iconSlides, otherSlides, motionErrors;
};
