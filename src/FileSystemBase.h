#pragma once

#include <errno.h>
#include <zephyr/fs/fs.h>

#include "CoreString.h"

// A file system that Zephyr mounts at a path of its own. The paths of its files start with that
// mount point: one mounted at "/files" holds "/files/log.txt". Any number can be mounted at once,
// each at its own mount point. FatFileSystem and LittleFileSystem are the kinds there are, and
// they do the mounting.
class FileSystemBase
{
public:
    // Zephyr's list of mounted file systems points at this object.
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
    // `type` is one of Zephyr's, such as FS_FATFS. The mount point starts with '/', and its
    // characters have to outlast this object.
    constexpr FileSystemBase(int type, StringLiteral mountPoint) : _mountPoint(mountPoint)
    {
        _mount.type = type;
        _mount.mnt_point = mountPoint.GetData();
    }

    // Not virtual, and not public: nothing is deleted through this class.
    ~FileSystemBase() = default;

    // `data` and `storage` are what Zephyr's fs_mount_t takes as fs_data and storage_dev for this
    // type of file system, and `flags` are its FS_MOUNT_FLAGs. Zephyr's error, or 0.
    int Mount(void* data, void* storage, uint8_t flags)
    {
        // Zephyr refuses too, but not before the settings of the mounted file system were changed.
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

    // Zephyr's error, or 0.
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
