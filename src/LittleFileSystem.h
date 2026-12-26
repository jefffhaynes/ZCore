#pragma once

#include <zephyr/devicetree.h>
#include <zephyr/fs/fs.h>
#include <zephyr/fs/littlefs.h>
#include <zephyr/storage/flash_map.h>

#include "Debug.h"
#include "ErrorConverter.h"
#include "FileSystemBase.h"

// The partition that holds Zephyr's settings, or -1 if they aren't kept in flash.
#if !defined(CONFIG_SETTINGS_NVS) && !defined(CONFIG_SETTINGS_ZMS) && !defined(CONFIG_SETTINGS_FCB)
#define ZCORE_SETTINGS_PARTITION_ID -1
#elif DT_HAS_CHOSEN(zephyr_settings_partition)
#define ZCORE_SETTINGS_PARTITION_ID DT_FIXED_PARTITION_ID(DT_CHOSEN(zephyr_settings_partition))
#else
#define ZCORE_SETTINGS_PARTITION_ID DT_FIXED_PARTITION_ID(DT_NODELABEL(storage_partition))
#endif

namespace ZCore
{

// littlefs in the flash partition with this id, such as DT_FIXED_PARTITION_ID(DT_NODELABEL(files_partition)).
template<uint8_t PartitionId>
class LittleFileSystem : public FileSystemBase
{
    static_assert(PartitionId != ZCORE_SETTINGS_PARTITION_ID,
        "Formatting would erase the settings, which are in the same partition. Use another for the files.");

public:
    constexpr explicit LittleFileSystem(StringLiteral mountPoint) : FileSystemBase(FS_LITTLEFS, mountPoint)
    {
    }

    ~LittleFileSystem()
    {
        if(IsMounted())
        {
            Debug::WriteIfError(Unmount());
        }
    }

    // Never formats. NotFound if the partition holds no file system, as when it's new, or one too damaged to find.
    // InvalidArgument if it holds one of another size, whose files are still there.
    ReturnCode Mount()
    {
        if(_isPartitionMounted)
        {
            return ReturnCode::Busy;
        }

        // Zephyr's littlefs takes the partition's id in the place of a pointer.
        auto* storage = reinterpret_cast<void*>(static_cast<uintptr_t>(PartitionId));

        auto err = FileSystemBase::Mount(&GetData(), storage, FS_MOUNT_FLAG_NO_FORMAT);
        auto rc = err == -EFAULT ? ReturnCode::NotFound : ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _isPartitionMounted = true;

        return ReturnCode::Success;
    }

    // Close the files on it first: one left open can't be used again, even once this is mounted again.
    ReturnCode Unmount()
    {
        auto err = FileSystemBase::Unmount();
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _isPartitionMounted = false;

        return ReturnCode::Success;
    }

#if defined(CONFIG_FILE_SYSTEM_MKFS)
    // Erases every file in the partition.
    ReturnCode Format()
    {
        if(_isPartitionMounted)
        {
            return ReturnCode::InvalidState;
        }

        auto err = fs_mkfs(FS_LITTLEFS, PartitionId, &GetData(), 0);
        return ErrorConverter::Convert(err);
    }
#else
    template<bool CanFormat = false>
    ReturnCode Format()
    {
        static_assert(CanFormat, "Formatting needs CONFIG_FILE_SYSTEM_MKFS.");

        return ReturnCode::NotSupported;
    }
#endif

private:
    // Zephyr refuses a second mount once, but then forgets that the partition is in use, and takes the next.
    static inline bool _isPartitionMounted = false;

    // Zephyr's macro declares the buffers as statics, which a function can hold and a class can't.
    static struct fs_littlefs& GetData()
    {
        FS_LITTLEFS_DECLARE_DEFAULT_CONFIG(data);
        return data;
    }
};

}
