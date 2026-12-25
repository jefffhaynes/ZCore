#pragma once

#include <zephyr/fs/fs.h>
#include <zephyr/storage/disk_access.h>
#include <ff.h>

#include "Debug.h"
#include "ErrorConverter.h"
#include "FilePath.h"
#include "FileSystemBase.h"

// A FAT file system on one of Zephyr's disks, such as an SD card. It needs
// CONFIG_FAT_FILESYSTEM_ELM and the disk's driver.
//
// FatFs names its volumes after the disks, so the mount point has to be the disk's name between
// '/' and ':'. A card whose devicetree node has disk-name = "SD" is mounted at "/SD:", and a file
// on it is "/SD:/log.txt".
//
// The disk is turned off whenever this isn't mounted, so a card can be changed then, and the next
// mount starts the one that's there. After a card was changed while this was mounted, unmount it
// and mount it again. Nothing else can be using the disk.
//
// File names are 8.3 unless CONFIG_FS_FATFS_LFN is set. Cards over 32 GB are sold formatted as
// exFAT, which needs CONFIG_FS_FATFS_EXFAT.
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

    // Never formats: a disk with no FAT file system on it may hold something else, and gets
    // NotFound. So does a mount point that names no disk. IoError if the disk can't be read, as
    // when there's no card, and Busy if the disk is mounted already.
    ReturnCode Mount()
    {
        // FatFs finds the disk by the mount point, so there's no storage to name.
        auto err = FileSystemBase::Mount(&_data, nullptr, FS_MOUNT_FLAG_NO_FORMAT);

        // Busy means the disk is mounted, and has to stay on.
        if(err < 0 && err != -EBUSY)
        {
            TurnDiskOff();
        }

        return Convert(err);
    }

    // Close the files on it first: one left open can't be used again, even once this is mounted
    // again.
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
    // Erases the disk and puts an empty FAT file system on it, with no partition table.
    // InvalidState while it's mounted.
    ReturnCode Format()
    {
        if(IsMounted())
        {
            return ReturnCode::InvalidState;
        }

        // FatFs takes the volume as the mount point is without its '/', and Zephyr passes on the
        // address of that text as a number. The text is a literal's, so it ends in a null.
        auto volume = GetMountPoint().Skip(1);
        auto err = fs_mkfs(FS_FATFS, reinterpret_cast<uintptr_t>(volume.GetData()), nullptr, 0);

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
        // ErrorConverter has no code of its own for "no such device", which is how FatFs reports
        // both a disk without a file system and a volume it doesn't have.
        if(err == -ENODEV)
        {
            return ReturnCode::NotFound;
        }

        return ErrorConverter::Convert(err);
    }

    // Zephyr counts those using a disk, and turns it off when the last one is done. FatFs is
    // still counted after a mount that failed, and after formatting, so the disk would stay on and
    // a card put in later would never be started. This turns it off whatever the count.
    void TurnDiskOff()
    {
        // The disk's name is the mount point without its '/' and ':'.
        auto volume = GetMountPoint().Skip(1);

        if(volume.IsEmpty())
        {
            return;
        }

        FilePath disk;

        if(disk.Set(volume.Take(volume.GetLength() - 1)) != ReturnCode::Success)
        {
            return;
        }

        // A disk that was never started has nothing to turn off, and not every driver takes
        // being told to.
        if(disk_access_status(disk.GetData()) != DISK_STATUS_OK)
        {
            return;
        }

        bool force = true;
        auto err = disk_access_ioctl(disk.GetData(), DISK_IOCTL_CTRL_DEINIT, &force);
        Debug::WriteIfError(ErrorConverter::Convert(err));
    }
};
