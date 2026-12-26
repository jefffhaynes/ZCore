#pragma once

#include <errno.h>
#include <zephyr/fs/fs.h>

#include "CoreString.h"

namespace ZCore
{

class FileSystemBase
{
public:
    FileSystemBase(const FileSystemBase&) = delete;
    FileSystemBase& operator=(const FileSystemBase&) = delete;
    FileSystemBase(FileSystemBase&&) = delete;
    FileSystemBase& operator=(FileSystemBase&&) = delete;

    constexpr bool IsMounted() const
    {
        return _mounted;
    }

    constexpr StringLiteral GetMountPoint() const
    {
        return _mountPoint;
    }

protected:
    // `type` is one of Zephyr's, such as FS_FATFS.
    constexpr FileSystemBase(int type, StringLiteral mountPoint) : _mountPoint(mountPoint)
    {
        _mount.type = type;
        _mount.mnt_point = mountPoint.GetData();
    }

    ~FileSystemBase() = default;

    // `data` and `storage` are fs_mount_t's fs_data and storage_dev.
    int Mount(void* data, void* storage, uint8_t flags)
    {
        // Zephyr refuses too, but only after the mounted file system's settings have changed.
        if(_mounted)
        {
            return -EBUSY;
        }

        _mount.fs_data = data;
        _mount.storage_dev = storage;
        _mount.flags = flags;

        auto err = fs_mount(&_mount);

        if(err < 0)
        {
            return err;
        }

        _mounted = true;

        return 0;
    }

    int Unmount()
    {
        auto err = fs_unmount(&_mount);

        if(err < 0)
        {
            return err;
        }

        _mounted = false;

        return 0;
    }

private:
    StringLiteral _mountPoint;
    struct fs_mount_t _mount = {};
    bool _mounted = false;
};

}
