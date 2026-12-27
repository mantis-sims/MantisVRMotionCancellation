// Passes the current movement figures from the game to the app for the Live graph.
#pragma once
#include <windows.h>

namespace live {
struct Data { DWORD tick; float head, seen; };
inline Data* data() {
    static HANDLE h = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Data), "Local\\MantisHT_Live");
    static Data* d = h ? (Data*)MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Data)) : nullptr;
    return d;
}
inline void publish(float head, float seen) {
    if (Data* d = data()) { d->head = head; d->seen = seen; d->tick = GetTickCount(); }
}
}  // namespace live
