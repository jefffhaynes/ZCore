#pragma once

#include <zephyr/fs/fs.h>

#include "CoreString.h"

class DirectoryEntry
{
public:
    // Points into the entry, so reading another into it changes this too.
    constexpr String GetName() const
    {
        return String::FromNullTerminated(_entry.name);
    }

    constexpr bool IsDirectory() const
    {
        return _entry.type == FS_DIR_ENTRY_DIR;
    }

    // Zero for a directory.
    constexpr uint32_t GetLength() const
    {
        return static_cast<uint32_t>(_entry.size);
    }

private:
    friend class DirectoryReader;

    struct fs_dirent _entry = {};
};
