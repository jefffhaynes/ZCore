#pragma once

#include <zephyr/kernel.h>
#include <zephyr/devicetree.h>
#include <zephyr/fs/fs.h>

#include "ErrorConverter.h"
#include "CoreString.h"
#include "FilePath.h"

// The default file system is littlefs, mounted at "/logging".
#if DT_HAS_CHOSEN(zcore_file_partition)
#define ZCORE_FILE_PARTITION DT_CHOSEN(zcore_file_partition)
#else
#define ZCORE_FILE_PARTITION DT_NODELABEL(storage_partition)
#endif

#if defined(CONFIG_FILE_SYSTEM_LITTLEFS) && DT_NODE_EXISTS(ZCORE_FILE_PARTITION)
#include "LittleFileSystem.h"
#define ZCORE_HAS_DEFAULT_FILE_SYSTEM 1
#endif

namespace ZCore
{

class FileSystem
{
public:
#if defined(ZCORE_HAS_DEFAULT_FILE_SYSTEM)
    // As LittleFileSystem::Mount: a new partition gives NotFound, and needs Format first.
    template<uint8_t PartitionId = DT_FIXED_PARTITION_ID(ZCORE_FILE_PARTITION)>
    static ReturnCode Mount()
    {
        static_assert(PartitionId != ZCORE_SETTINGS_PARTITION_ID, "The settings are in the same partition. Choose "
            "another for the files with zcore,file-partition in the devicetree's chosen node.");

        return _default<PartitionId>.Mount();
    }

    template<uint8_t PartitionId = DT_FIXED_PARTITION_ID(ZCORE_FILE_PARTITION)>
    static ReturnCode Unmount()
    {
        return _default<PartitionId>.Unmount();
    }

    // Erases every file in the partition.
    template<uint8_t PartitionId = DT_FIXED_PARTITION_ID(ZCORE_FILE_PARTITION)>
    static ReturnCode Format()
    {
        return _default<PartitionId>.Format();
    }
#else
    template<bool HasDefault = false>
    static ReturnCode Mount()
    {
        static_assert(HasDefault, "There's no default file system to mount. It needs CONFIG_FILE_SYSTEM_LITTLEFS, and "
            "a flash partition: storage_partition, or the one chosen as zcore,file-partition in the devicetree. "
            "Mount any other with FatFileSystem or LittleFileSystem.");

        return ReturnCode::NotSupported;
    }

    template<bool HasDefault = false>
    static ReturnCode Unmount()
    {
        static_assert(HasDefault, "There's no default file system to unmount.");

        return ReturnCode::NotSupported;
    }

    template<bool HasDefault = false>
    static ReturnCode Format()
    {
        static_assert(HasDefault, "There's no default file system to format.");

        return ReturnCode::NotSupported;
    }
#endif

    // Success if there's no such file.
    static ReturnCode Delete(String path)
    {
        FilePath file;
        auto rc = file.Set(path);
        CHECK_RETURN_CODE(rc);

        bool exists;
        rc = GetExists(file, exists);
        CHECK_RETURN_CODE(rc);

        if(!exists)
        {
            return ReturnCode::Success;
        }

        auto err = fs_unlink(file.GetData());
        return ErrorConverter::Convert(err);
    }

    static ReturnCode Exists(String path, bool& exists)
    {
        FilePath file;
        auto rc = file.Set(path);
        CHECK_RETURN_CODE(rc);

        return GetExists(file, exists);
    }

    // NotFound for a folder. What's been written to a file that's still open counts only once it's flushed.
    static ReturnCode GetLength(String path, uint32_t& length)
    {
        FilePath file;
        auto rc = file.Set(path);
        CHECK_RETURN_CODE(rc);

        fs_dirent entry;
        auto err = fs_stat(file.GetData(), &entry);
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        if(entry.type == FS_DIR_ENTRY_DIR)
        {
            return ReturnCode::NotFound;
        }

        length = static_cast<uint32_t>(entry.size);

        return ReturnCode::Success;
    }

private:
#if defined(ZCORE_HAS_DEFAULT_FILE_SYSTEM)
    // A template, so that only an app that mounts it pays for it, and is checked for settings in its partition.
    template<uint8_t PartitionId>
    static inline constinit LittleFileSystem<PartitionId> _default{"/logging"};
#endif

    static ReturnCode GetExists(const FilePath& path, bool& exists)
    {
        fs_dirent entry;
        auto err = fs_stat(path.GetData(), &entry);

        // Looked for before it's converted, as ESRCH becomes NotFound too.
        if(err == -ENOENT)
        {
            exists = false;
            return ReturnCode::Success;
        }

        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        exists = true;

        return ReturnCode::Success;
    }
};

}
