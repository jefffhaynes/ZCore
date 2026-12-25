#pragma once

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/fs/fs.h>
#include <zephyr/fs/littlefs.h>
#include <zephyr/storage/flash_map.h>

#include "ErrorConverter.h"
#include "CoreString.h"
#include "FilePath.h"

FS_LITTLEFS_DECLARE_DEFAULT_CONFIG(logging);

// The file system lives in the partition that the devicetree chooses as zcore,file-partition, or
// in storage_partition if it chooses none.
#if DT_HAS_CHOSEN(zcore_file_partition)
#define ZCORE_FILE_PARTITION DT_CHOSEN(zcore_file_partition)
#else
#define ZCORE_FILE_PARTITION DT_NODELABEL(storage_partition)
#endif

// Zephyr's settings go to the partition chosen as zephyr,settings-partition, or to storage_partition
// as well.
#if !defined(CONFIG_SETTINGS_NVS) && !defined(CONFIG_SETTINGS_ZMS) && !defined(CONFIG_SETTINGS_FCB)
#define ZCORE_FILES_SHARE_SETTINGS false
#elif DT_HAS_CHOSEN(zephyr_settings_partition)
#define ZCORE_FILES_SHARE_SETTINGS DT_SAME_NODE(DT_CHOSEN(zephyr_settings_partition), ZCORE_FILE_PARTITION)
#else
#define ZCORE_FILES_SHARE_SETTINGS DT_SAME_NODE(DT_NODELABEL(storage_partition), ZCORE_FILE_PARTITION)
#endif

class FileSystem
{
public: 
    // Formats the partition if it holds no file system. That would erase any settings kept there,
    // so an app that mounts this and has its settings in the same partition doesn't compile.
    template<bool SharesSettings = ZCORE_FILES_SHARE_SETTINGS>
    static ReturnCode Mount()
    {
        static_assert(!SharesSettings, "Mounting would erase the settings, which are in the same partition. "
            "Choose another for the files with zcore,file-partition in the devicetree's chosen node.");

        auto err = fs_mount(&_mount);
        return ErrorConverter::Convert(err);
    }

    static ReturnCode Unmount()
    {
        auto err = fs_unmount(&_mount);
        return ErrorConverter::Convert(err);
    }
    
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

private:
    static struct fs_mount_t _mount;

    static ReturnCode GetExists(const FilePath& path, bool& exists)
    {
        fs_dirent entry;
        auto err = fs_stat(path.GetData(), &entry);

        // Looked for before it's converted, as other errors become NotFound too, and a file that
        // couldn't be read isn't one that doesn't exist.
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

inline fs_mount_t FileSystem::_mount = {
            .type = FS_LITTLEFS,
            .mnt_point = "/logging",
            .fs_data = &logging,
            .storage_dev = (void *)DT_FIXED_PARTITION_ID(ZCORE_FILE_PARTITION)
        };
