#include <new>
#include <zephyr/drivers/disk.h>
#include <zephyr/fs/fs.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/disk_access.h>
#include <zephyr/ztest.h>
#include "Array.h"
#include "FatFileSystem.h"
#include "FileSystem.h"

// Not used here: it's included because it has to compile in an app with no littlefs.
#include "Logging.h"

#include "Streams/StorageInputStream.h"
#include "Streams/StorageOutputStream.h"

namespace
{
    constexpr StringLiteral File = "/SD:/FILE.BIN";

    // An SD card and the driver for its slot. The card can be taken out and another put in, which
    // Zephyr's RAM disk can't have done to it.
    class Card
    {
    public:
        static constexpr uint32_t SectorLength = 512;
        static constexpr uint32_t SectorCount = 256;

        using Sectors = Array<uint8_t, SectorLength * SectorCount>;

        static inline bool IsPresent = false;

        // Whether the driver has started the card that's in, which reading and writing it need.
        static inline bool IsStarted = false;
        static inline uint32_t Writes = 0;

        // How many sectors can be read before the card is pulled out.
        static inline uint32_t ReadsUntilRemoved = UINT32_MAX;

        // What the driver answers when it's told to start a card that isn't there, which differs
        // between Zephyr's drivers, and when it's told to stop one.
        static inline int MissingResult = -ENODEV;
        static inline int StopResult = 0;

        static int Register()
        {
            _operations.init = [](struct disk_info*) { return Start(); };
            _operations.status = [](struct disk_info*)
            {
                return !IsPresent ? DISK_STATUS_NOMEDIA : IsStarted ? DISK_STATUS_OK : DISK_STATUS_UNINIT;
            };
            _operations.read = [](struct disk_info*, uint8_t* data, uint32_t sector, uint32_t count)
            {
                // Zephyr gives only a pointer. Its buffer is as long as the sectors it asks for.
                Span<uint8_t> destination(data, count * SectorLength);

                if(ReadsUntilRemoved < count)
                {
                    Remove();
                }

                ReadsUntilRemoved -= count;

                return IsStarted && GetSectors(sector, count).CopyTo(destination) == ReturnCode::Success ? 0 : -EIO;
            };
            _operations.write = [](struct disk_info*, const uint8_t* data, uint32_t sector, uint32_t count)
            {
                Span<const uint8_t> source(data, count * SectorLength);
                Writes++;
                return IsStarted && source.CopyTo(GetSectors(sector, count)) == ReturnCode::Success ? 0 : -EIO;
            };
            // Zephyr gives where an answer goes as a void pointer.
            _operations.ioctl = [](struct disk_info*, uint8_t command, void* value)
            {
                switch(command)
                {
                    case DISK_IOCTL_CTRL_INIT: return Start();
                    case DISK_IOCTL_CTRL_DEINIT: IsStarted = false; return StopResult;
                    case DISK_IOCTL_CTRL_SYNC: return 0;
                    case DISK_IOCTL_GET_SECTOR_COUNT: *static_cast<uint32_t*>(value) = SectorCount; return 0;
                    case DISK_IOCTL_GET_SECTOR_SIZE: *static_cast<uint32_t*>(value) = SectorLength; return 0;
                    case DISK_IOCTL_GET_ERASE_BLOCK_SZ: *static_cast<uint32_t*>(value) = 1; return 0;
                    default: return -EINVAL;
                }
            };

            _disk.name = "SD";
            _disk.ops = &_operations;
            return disk_access_register(&_disk);
        }

        // Takes the card out.
        static void Remove()
        {
            IsPresent = false;
            IsStarted = false;
        }

        // Puts in a card that holds the given sectors. It isn't started until the driver is told to.
        static void Insert(const Sectors& sectors)
        {
            Remove();
            zassert_equal(sectors.AsSpan().CopyTo(_sectors.AsSpan()), ReturnCode::Success);
            IsPresent = true;
            Writes = 0;
            ReadsUntilRemoved = UINT32_MAX;
        }

        static const Sectors& GetSectors()
        {
            return _sectors;
        }

    private:
        static inline Sectors _sectors;
        static inline struct disk_operations _operations = {};
        static inline struct disk_info _disk = {};

        static int Start()
        {
            if(!IsPresent)
            {
                return MissingResult;
            }

            IsStarted = true;
            return 0;
        }

        static Span<uint8_t> GetSectors(uint32_t sector, uint32_t count)
        {
            return _sectors.AsSpan().Skip(sector * SectorLength).Take(count * SectorLength);
        }
    };

    // Cards as they'd be put in: one that was never formatted, and one with an empty file system.
    const Card::Sectors Blank;
    Card::Sectors Formatted;

    // Constant-initialized, so it's ready before any constructor has run.
    constinit FatFileSystem card("/SD:");

    Array<uint8_t, 4> Numbers()
    {
        return {1, 2, 3, 4};
    }

    void WriteFile()
    {
        StorageOutputStream stream(File, FileMode::Create);
        zassert_equal(stream.Write(Numbers()), ReturnCode::Success);
        zassert_equal(stream.Close(), ReturnCode::Success);
    }

    bool HasFile()
    {
        bool exists = false;
        zassert_equal(FileSystem::Exists(File, exists), ReturnCode::Success);
        return exists;
    }

    void* Setup()
    {
        zassert_ok(Card::Register());

        Card::Insert(Blank);
        zassert_equal(card.Format(), ReturnCode::Success);
        zassert_equal(Card::GetSectors().AsSpan().CopyTo(Formatted.AsSpan()), ReturnCode::Success);

        return nullptr;
    }

    void Before(void*)
    {
        Card::MissingResult = -ENODEV;
        Card::StopResult = 0;

        if(card.IsMounted())
        {
            zassert_equal(card.Unmount(), ReturnCode::Success);
        }

        Card::Insert(Formatted);
    }
}

ZTEST_SUITE(fat, nullptr, Setup, Before, nullptr, nullptr);

ZTEST(fat, test_a_card_keeps_its_files)
{
    zassert_equal(card.Mount(), ReturnCode::Success);
    zassert_true(card.IsMounted());
    zassert_false(HasFile());

    WriteFile();
    zassert_true(HasFile());

    zassert_equal(card.Unmount(), ReturnCode::Success);
    zassert_false(card.IsMounted());
    zassert_equal(card.Mount(), ReturnCode::Success);

    Array<uint8_t, 4> read;
    StorageInputStream stream(File, FileMode::Open);
    zassert_equal(stream.Read(read), ReturnCode::Success);
    zassert_true(read.AsSpan().SequenceEquals(Numbers().AsSpan()));
}

ZTEST(fat, test_a_file_can_be_deleted)
{
    zassert_equal(card.Mount(), ReturnCode::Success);
    WriteFile();

    zassert_equal(FileSystem::Delete(File), ReturnCode::Success);
    zassert_false(HasFile());
}

ZTEST(fat, test_flush_commits_an_open_file)
{
    zassert_equal(card.Mount(), ReturnCode::Success);

    StorageOutputStream stream(File, FileMode::Create);
    zassert_equal(stream.Write(Numbers()), ReturnCode::Success);
    zassert_equal(stream.Flush(), ReturnCode::Success);

    // What the card holds of the file while it's still open: a reset now would leave this much.
    struct fs_dirent entry;
    zassert_ok(fs_stat(File.GetData(), &entry));
    zassert_equal(entry.size, 4);
}

ZTEST(fat, test_a_card_with_no_file_system_is_left_alone)
{
    Card::Insert(Blank);

    zassert_equal(card.Mount(), ReturnCode::NotFound);
    zassert_false(card.IsMounted());
    zassert_equal(Card::Writes, 0);
}

ZTEST(fat, test_an_exfat_card_is_left_alone)
{
    // The start of an exFAT card, which FatFs is built without support for here.
    static Card::Sectors sectors;
    const Array<uint8_t, 11> start = {0xEB, 0x76, 0x90, 'E', 'X', 'F', 'A', 'T', ' ', ' ', ' '};
    zassert_equal(start.AsSpan().CopyTo(sectors.AsSpan()), ReturnCode::Success);
    sectors.Set<510>(0x55);
    sectors.Set<511>(0xAA);
    Card::Insert(sectors);

    zassert_equal(card.Mount(), ReturnCode::NotFound);
    zassert_equal(Card::Writes, 0);
}

ZTEST(fat, test_formatting_makes_a_card_mountable)
{
    Card::Insert(Blank);

    zassert_equal(card.Format(), ReturnCode::Success);
    zassert_equal(card.Mount(), ReturnCode::Success);

    WriteFile();
    zassert_true(HasFile());
}

ZTEST(fat, test_formatting_erases_the_card)
{
    zassert_equal(card.Mount(), ReturnCode::Success);
    WriteFile();
    zassert_equal(card.Unmount(), ReturnCode::Success);

    zassert_equal(card.Format(), ReturnCode::Success);
    zassert_equal(card.Mount(), ReturnCode::Success);
    zassert_false(HasFile());
}

ZTEST(fat, test_a_mounted_card_isnt_formatted)
{
    zassert_equal(card.Mount(), ReturnCode::Success);
    WriteFile();

    zassert_equal(card.Format(), ReturnCode::InvalidState);
    zassert_true(HasFile());
}

ZTEST(fat, test_no_card_is_an_io_error)
{
    Card::Remove();

    zassert_equal(card.Mount(), ReturnCode::IoError);
    zassert_false(card.IsMounted());
    zassert_equal(card.Format(), ReturnCode::IoError);

    Card::MissingResult = DISK_STATUS_NOMEDIA;

    zassert_equal(card.Mount(), ReturnCode::IoError);
    zassert_false(card.IsMounted());
    zassert_equal(card.Format(), ReturnCode::IoError);
}

ZTEST(fat, test_a_card_is_off_while_it_isnt_mounted)
{
    zassert_equal(card.Mount(), ReturnCode::Success);
    zassert_true(Card::IsStarted);

    zassert_equal(card.Unmount(), ReturnCode::Success);
    zassert_false(Card::IsStarted);

    zassert_equal(card.Format(), ReturnCode::Success);
    zassert_false(Card::IsStarted);

    Card::Insert(Blank);
    zassert_equal(card.Mount(), ReturnCode::NotFound);
    zassert_false(Card::IsStarted);
}

ZTEST(fat, test_a_card_put_in_after_a_failed_mount_is_mounted)
{
    Card::Insert(Blank);
    zassert_equal(card.Mount(), ReturnCode::NotFound);

    Card::Insert(Formatted);
    zassert_equal(card.Mount(), ReturnCode::Success);
    zassert_equal(card.Unmount(), ReturnCode::Success);

    Card::Remove();
    zassert_equal(card.Mount(), ReturnCode::IoError);

    Card::Insert(Formatted);
    zassert_equal(card.Mount(), ReturnCode::Success);
}

ZTEST(fat, test_a_card_put_in_after_formatting_is_mounted)
{
    Card::Insert(Blank);
    zassert_equal(card.Format(), ReturnCode::Success);
    zassert_equal(card.Mount(), ReturnCode::Success);
    WriteFile();
    zassert_equal(card.Unmount(), ReturnCode::Success);

    Card::Insert(Formatted);
    zassert_equal(card.Mount(), ReturnCode::Success);
    zassert_false(HasFile());
}

ZTEST(fat, test_a_card_changed_while_mounted_is_mounted_again)
{
    zassert_equal(card.Mount(), ReturnCode::Success);
    WriteFile();

    Card::Remove();

    // FatFs tries to start the card again each time.
    bool exists = false;
    zassert_equal(FileSystem::Exists(File, exists), ReturnCode::IoError);
    zassert_equal(FileSystem::Exists(File, exists), ReturnCode::IoError);

    Card::Insert(Formatted);
    zassert_equal(card.Unmount(), ReturnCode::Success);
    zassert_equal(card.Mount(), ReturnCode::Success);
    zassert_false(HasFile());
}

ZTEST(fat, test_a_card_pulled_out_during_a_mount_can_be_put_back)
{
    Card::ReadsUntilRemoved = 0;
    zassert_equal(card.Mount(), ReturnCode::IoError);

    Card::Insert(Formatted);
    zassert_equal(card.Mount(), ReturnCode::Success);
}

ZTEST(fat, test_a_card_that_wont_stop_is_unmounted)
{
    zassert_equal(card.Mount(), ReturnCode::Success);

    // As it might when the card is gone.
    Card::StopResult = -EIO;
    zassert_equal(card.Unmount(), ReturnCode::Success);
    zassert_false(card.IsMounted());

    Card::StopResult = 0;
    zassert_equal(card.Mount(), ReturnCode::Success);
}

ZTEST(fat, test_a_card_mounted_by_another_isnt_formatted)
{
    zassert_equal(card.Mount(), ReturnCode::Success);
    WriteFile();

    FatFileSystem second("/SD:");
    zassert_equal(second.Format(), ReturnCode::InvalidState);
    zassert_true(HasFile());
}

ZTEST(fat, test_a_full_card_gives_no_space)
{
    zassert_equal(card.Mount(), ReturnCode::Success);

    static Array<uint8_t, 1024> block;
    StorageOutputStream stream(File, FileMode::Create);
    auto rc = ReturnCode::Success;

    // More than the card holds.
    for(uint32_t written = 0; written < 2 * Card::SectorLength * Card::SectorCount && rc == ReturnCode::Success; written += block.GetLength())
    {
        rc = stream.Write(block);
    }

    zassert_equal(rc, ReturnCode::NoSpace);
}

ZTEST(fat, test_mounting_twice_is_refused)
{
    zassert_equal(card.Mount(), ReturnCode::Success);
    WriteFile();

    zassert_equal(card.Mount(), ReturnCode::Busy);
    zassert_true(card.IsMounted());

    FatFileSystem second("/SD:");
    zassert_equal(second.Mount(), ReturnCode::Busy);
    zassert_false(second.IsMounted());

    // Neither turned the card off under the file system that is mounted.
    zassert_true(Card::IsStarted);
    zassert_true(HasFile());
}

ZTEST(fat, test_a_mount_point_that_names_no_disk_isnt_found)
{
    FatFileSystem other("/USB:");

    zassert_equal(other.Mount(), ReturnCode::NotFound);
    zassert_false(other.IsMounted());
    zassert_equal(other.Format(), ReturnCode::NotFound);

    // The ':' is missing.
    FatFileSystem unnamed("/SD");

    zassert_equal(unnamed.Mount(), ReturnCode::NotFound);
}

ZTEST(fat, test_a_file_system_unmounts_when_its_destroyed)
{
    {
        FatFileSystem local("/SD:");
        zassert_equal(local.Mount(), ReturnCode::Success);
    }

    zassert_false(Card::IsStarted);
    zassert_equal(card.Mount(), ReturnCode::Success);
}

ZTEST(fat, test_a_file_system_that_failed_to_mount_can_be_destroyed)
{
    // Holds the object, so that what becomes of its memory afterwards can be seen.
    alignas(FatFileSystem) static Array<uint8_t, sizeof(FatFileSystem)> memory;
    auto* local = new(memory.GetData()) FatFileSystem("/SD:");

    Card::Insert(Blank);
    zassert_equal(local->Mount(), ReturnCode::NotFound);

    local->~FatFileSystem();
    memory.Fill(0xA5);

    Card::Insert(Formatted);
    zassert_equal(card.Mount(), ReturnCode::Success);

    for(auto item : memory)
    {
        zassert_equal(item, 0xA5, "FatFs wrote to a file system that's gone");
    }
}

ZTEST(fat, test_files_are_gone_while_the_card_is_unmounted)
{
    zassert_equal(card.Mount(), ReturnCode::Success);
    WriteFile();
    zassert_equal(card.Unmount(), ReturnCode::Success);

    zassert_false(HasFile());

    Array<uint8_t, 4> read;
    StorageInputStream stream(File, FileMode::Open);
    zassert_equal(stream.Read(read), ReturnCode::NotFound);
}

ZTEST(fat, test_the_mount_point_is_kept)
{
    zassert_true(card.GetMountPoint().SequenceEquals(StringLiteral("/SD:")));
}
