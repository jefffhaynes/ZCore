#pragma once

#include <zephyr/fs/fs.h>

#include "CoreString.h"

namespace ZCore
{

class DirectoryEntry
{
public:
    // Points into the entry, so reading another into it changes this too.
    // It can be too long to open or delete, as a path can have only FilePath::MaxLength characters.
    // In an app with FAT but not CONFIG_FS_FATFS_LFN, a littlefs name is cut to 12 characters.
    constexpr String GetName() const
    {
        String name(_entry.name);
        auto end = name.IndexOf('\0');
        return name.Take(end < 0 ? name.GetLength() : static_cast<uint32_t>(end));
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

}
