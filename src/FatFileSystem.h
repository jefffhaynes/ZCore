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
// The disk is on only while this is mounted, so a card can be changed when it isn't. After one was
// changed while this was mounted, unmount and mount again. Nothing else can be using the disk.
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
    // when there's no card, and Busy if it's mounted already, by this or another object.
    ReturnCode Mount()
    {
        if(IsMountPointUsed())
        {
            return ReturnCode::Busy;
        }

        auto rc = TurnDiskOn();
        CHECK_RETURN_CODE(rc);

        // FatFs finds the disk by the mount point, so there's no storage to name.
        auto err = FileSystemBase::Mount(&_data, nullptr, FS_MOUNT_FLAG_NO_FORMAT);

        if(err < 0)
        {
            // FatFs keeps its pointer to _data even so, and would write there at the next mount or
            // format, when this may be gone. Zephyr has no call for letting go of it, as there's
            // nothing mounted for it to unmount. The error is for a volume FatFs doesn't have.
            static_cast<void>(f_mount(nullptr, GetVolume().GetData(), 0));

            TurnDiskOff();
        }

        return Convert(err);
    }

    // Close the files on it first: one left open can't be used again, even once this is mounted
    // again. This works without the card too.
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
    // InvalidState while it's mounted, by this or another object.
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
        // ErrorConverter has no code of its own for "no such device", which is how FatFs reports
        // both a disk without a file system and a volume it doesn't have.
        if(err == -ENODEV)
        {
            return ReturnCode::NotFound;
        }

        return ErrorConverter::Convert(err);
    }

    // What FatFs calls the volume: the mount point without its '/'. It's the end of a literal, so
    // there's a null after it, and its data can be given to a C API.
    String GetVolume() const
    {
        return GetMountPoint().Skip(1);
    }

    // Whether Zephyr has a file system mounted here, whichever object it was mounted through.
    bool IsMountPointUsed() const
    {
        int index = 0;
        const char* used = nullptr;

        // Steps the index each time, and fails after the last.
        while(fs_readmount(&index, &used) == 0)
        {
            if(GetMountPoint().SequenceEquals(String::FromNullTerminated(used)))
            {
                return true;
            }
        }

        return false;
    }

    // Zephyr counts those using a disk, starts it for the first and stops it after the last. FatFs
    // can't be left to do that alone. It counts itself again each time it finds the card gone, but
    // is discounted once, when it's unmounted. After a mount that failed, or after formatting, it
    // isn't discounted at all. The count then never gets back to 0, and the next card put in is
    // never started.
    //
    // So this starts the disk before FatFs uses it, and stops it afterwards whatever the count.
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

        // Succeeds even if the driver reports a failure, as it may when the card is gone.
        bool force = true;
        auto err = disk_access_ioctl(disk.GetData(), DISK_IOCTL_CTRL_DEINIT, &force);
        Debug::WriteIfError(ErrorConverter::Convert(err));
    }

    // The disk's name is the volume's without its ':'.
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
