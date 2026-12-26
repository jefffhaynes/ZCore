#pragma once

#include <zephyr/fs/fs.h>
#include <zephyr/storage/disk_access.h>
#include <ff.h>

#include "Debug.h"
#include "ErrorConverter.h"
#include "FilePath.h"
#include "FileSystemBase.h"

namespace ZCore
{

// FAT on one of Zephyr's disks, such as an SD card. FatFs names its volumes after the disks, so a card whose devicetree
// node has disk-name = "SD" is mounted at "/SD:".
class FatFileSystem : public FileSystemBase
{
public:
    constexpr explicit FatFileSystem(StringLiteral mountPoint) : FileSystemBase(FS_FATFS, mountPoint)
    {
    }

    ~FatFileSystem()
    {
        if(IsMounted())
        {
            Debug::WriteIfError(Unmount());
        }
    }

    // Never formats: a disk without a FAT file system may hold something else.
    ReturnCode Mount()
    {
        if(IsMountPointUsed())
        {
            return ReturnCode::Busy;
        }

        auto rc = TurnDiskOn();
        CHECK_RETURN_CODE(rc);

        auto err = FileSystemBase::Mount(&_data, nullptr, FS_MOUNT_FLAG_NO_FORMAT);

        if(err < 0)
        {
            // FatFs keeps its pointer to _data even so, and would write there later. Zephyr has no call to drop it.
            static_cast<void>(f_mount(nullptr, GetVolume().GetData(), 0));

            TurnDiskOff();
        }

        return Convert(err);
    }

    // Close the files on it first: one left open can't be used again, even once this is mounted again.
    ReturnCode Unmount()
    {
        auto err = FileSystemBase::Unmount();

        if(err == 0)
        {
            TurnDiskOff();
        }

        return Convert(err);
    }

#if defined(CONFIG_FILE_SYSTEM_MKFS)
    ReturnCode Format()
    {
        if(IsMountPointUsed())
        {
            return ReturnCode::InvalidState;
        }

        auto rc = TurnDiskOn();
        CHECK_RETURN_CODE(rc);

        // Zephyr passes on the address of the volume's name as a number.
        auto err = fs_mkfs(FS_FATFS, reinterpret_cast<uintptr_t>(GetVolume().GetData()), nullptr, 0);

        TurnDiskOff();

        return Convert(err);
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
    FATFS _data = {};

    static constexpr ReturnCode Convert(int err)
    {
        // How FatFs reports a disk without a file system, and a volume it doesn't have.
        if(err == -ENODEV)
        {
            return ReturnCode::NotFound;
        }

        return ErrorConverter::Convert(err);
    }

    // The end of a literal, so it's null-terminated.
    String GetVolume() const
    {
        return GetMountPoint().Skip(1);
    }

    bool IsMountPointUsed() const
    {
        int index = 0;
        const char* used = nullptr;

        while(fs_readmount(&index, &used) == 0)
        {
            if(GetMountPoint().SequenceEquals(String::FromNullTerminated(used)))
            {
                return true;
            }
        }

        return false;
    }

    // Zephyr stops a disk once nobody uses it, but FatFs counts itself again each time it finds the card gone, and is
    // discounted at most once. The next card put in would then never be started, so this starts the disk before FatFs
    // does, and TurnDiskOff stops it whatever the count.
    ReturnCode TurnDiskOn()
    {
        FilePath disk;
        auto rc = GetDisk(disk);
        CHECK_RETURN_CODE(rc);

        // Some drivers give a positive status rather than an error when there's no card.
        if(disk_access_ioctl(disk.GetData(), DISK_IOCTL_CTRL_INIT, nullptr) == 0)
        {
            return ReturnCode::Success;
        }

        // Every disk has a status, on or off, so it's an error only if there's no such disk.
        return disk_access_status(disk.GetData()) < 0 ? ReturnCode::NotFound : ReturnCode::IoError;
    }

    // Only after TurnDiskOn succeeded: not every driver can stop a disk that it never started.
    void TurnDiskOff()
    {
        FilePath disk;

        if(GetDisk(disk) != ReturnCode::Success)
        {
            return;
        }

        // So that it succeeds even if the driver fails, as it may when the card is gone.
        bool force = true;
        auto err = disk_access_ioctl(disk.GetData(), DISK_IOCTL_CTRL_DEINIT, &force);
        Debug::WriteIfError(ErrorConverter::Convert(err));
    }

    ReturnCode GetDisk(FilePath& disk) const
    {
        auto volume = GetVolume();
        auto end = volume.IndexOf(':');

        if(end < 0)
        {
            return ReturnCode::NotFound;
        }

        return disk.Set(volume.Take(static_cast<uint32_t>(end)));
    }
};

}
