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

// littlefs in the flash partition with this id, such as DT_FIXED_PARTITION_ID(DT_NODELABEL(files_partition)).
template<uint8_t PartitionId>
class LittleFileSystem : public FileSystemBase
{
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

    // Formats the partition if it holds no file system.
    ReturnCode Mount()
    {
        static_assert(PartitionId != ZCORE_SETTINGS_PARTITION_ID,
            "Mounting would erase the settings, which are in the same partition. Use another for the files.");

        if(_isPartitionMounted)
        {
            return ReturnCode::Busy;
        }

        // Zephyr's littlefs takes the partition's id in the place of a pointer.
        auto* storage = reinterpret_cast<void*>(static_cast<uintptr_t>(PartitionId));

        auto err = FileSystemBase::Mount(&GetData(), storage, 0);
        auto rc = ErrorConverter::Convert(err);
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
