#pragma once
#include "base.h"
#include <optional>

enum class RecycleStatus { Moved, Missing, Changed, Unavailable, Cancelled, Failed };
struct RecycleSource {
    std::wstring fullPath;
    BY_HANDLE_FILE_INFORMATION identity{};
};

// Resolve exactly one local audio file and remember its identity for the confirmation.
std::optional<RecycleSource> findRecycleSource(const std::wstring& path,RecycleStatus& failure);
RecycleStatus recycleFile(HWND owner,const RecycleSource& source);
