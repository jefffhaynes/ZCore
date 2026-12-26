#include <new>
#include <zephyr/drivers/disk.h>
#include <zephyr/fs/fs.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/disk_access.h>
#include <zephyr/ztest.h>
#include "Array.h"
#include "DirectoryReader.h"
#include "FatFileSystem.h"
#include "FileSystem.h"
#include "SpanWriter.h"

// Only because it has to compile in an app with no littlefs.
#include "Logging.h"

#include "Streams/StorageInputStream.h"
#include "Streams/StorageOutputStream.h"

using namespace ZCore;

namespace
{
    constexpr StringLiteral File = "/SD:/FILE.BIN";

    // An SD card that can be taken out and another put in, which Zephyr's RAM disk can't.
    class Card
    {
    public:
        static constexpr uint32_t SectorLength = 512;
        static constexpr uint32_t SectorCount = 256;

        using Sectors = Array<uint8_t, SectorLength * SectorCount>;

        static inline bool IsPresent = false;

        static inline bool IsStarted = false;
        static inline uint32_t Writes = 0;

        static inline uint32_t ReadsUntilRemoved = UINT32_MAX;

        // What the driver answers when it's told to start a card that isn't there, which differs between drivers.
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

        static void Remove()
        {
            IsPresent = false;
            IsStarted = false;
        }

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

    const Card::Sectors Blank;
    Card::Sectors Formatted;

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

    // What a reset now would leave of the file.
    struct fs_dirent entry;
    zassert_ok(fs_stat(File.GetData(), &entry));
    zassert_equal(entry.size, 4);
}

ZTEST(fat, test_a_files_length_counts_what_was_flushed)
{
    zassert_equal(card.Mount(), ReturnCode::Success);

    uint32_t length = 0;
    zassert_equal(FileSystem::GetLength(File, length), ReturnCode::NotFound);

    StorageOutputStream stream(File, FileMode::Create);
    zassert_equal(stream.Write(Numbers()), ReturnCode::Success);
    zassert_equal(stream.Flush(), ReturnCode::Success);
    zassert_equal(stream.Write(Numbers()), ReturnCode::Success);

    zassert_equal(FileSystem::GetLength(File, length), ReturnCode::Success);
    zassert_equal(length, 4);

    zassert_equal(stream.Close(), ReturnCode::Success);
    zassert_equal(FileSystem::GetLength(File, length), ReturnCode::Success);
    zassert_equal(length, 8);
}

ZTEST(fat, test_reading_starts_where_its_told_to)
{
    zassert_equal(card.Mount(), ReturnCode::Success);

    // Long enough to be in several clusters.
    static Array<uint8_t, 10000> written;

    for(uint32_t i = 0; auto& item : written)
    {
        item = static_cast<uint8_t>(i++ * 7 >> 3);
    }

    {
        StorageOutputStream stream(File, FileMode::Create);
        zassert_equal(stream.Write(written), ReturnCode::Success);
    }

    StorageInputStream stream(File, FileMode::Open);
    const Array<uint32_t, 5> positions = {5000, 511, 9990, 0, 4096};

    for(auto position : positions)
    {
        Array<uint8_t, 10> read;
        zassert_equal(stream.Seek(position), ReturnCode::Success);
        zassert_equal(stream.Read(read), ReturnCode::Success);
        zassert_true(read.AsSpan().SequenceEquals(written.AsSpan().Skip(position).Take(10)));
    }
}

ZTEST(fat, test_theres_nothing_to_read_past_the_end)
{
    zassert_equal(card.Mount(), ReturnCode::Success);
    WriteFile();

    Array<uint8_t, 4> data;
    uint32_t read = 1;
    StorageInputStream stream(File, FileMode::Open);
    const Array<uint32_t, 3> positions = {4, 5, UINT32_MAX};

    for(auto position : positions)
    {
        zassert_equal(stream.Seek(position), ReturnCode::Success);
        zassert_equal(stream.Read(data, read), ReturnCode::Success);
        zassert_equal(read, 0);
        zassert_true(stream.IsEndOfStream());
    }

    zassert_equal(stream.Seek(0), ReturnCode::Success);
    zassert_false(stream.IsEndOfStream());
    zassert_equal(stream.Read(data), ReturnCode::Success);
    zassert_true(data.AsSpan().SequenceEquals(Numbers().AsSpan()));
}

ZTEST(fat, test_a_folder_lists_its_files_and_folders)
{
    zassert_equal(card.Mount(), ReturnCode::Success);

    DirectoryReader reader("/SD:");
    DirectoryEntry entry;
    bool read = true;
    zassert_equal(reader.Read(entry, read), ReturnCode::Success);
    zassert_false(read);
    zassert_equal(reader.Close(), ReturnCode::Success);

    WriteFile();
    zassert_ok(fs_mkdir("/SD:/MORE"));

    zassert_equal(reader.Read(entry, read), ReturnCode::Success);
    zassert_true(read);
    zassert_true(entry.GetName() == "FILE.BIN");
    zassert_false(entry.IsDirectory());
    zassert_equal(entry.GetLength(), 4);

    zassert_equal(reader.Read(entry, read), ReturnCode::Success);
    zassert_true(read);
    zassert_true(entry.GetName() == "MORE");
    zassert_true(entry.IsDirectory());
    zassert_equal(entry.GetLength(), 0);

    zassert_equal(reader.Read(entry, read), ReturnCode::Success);
    zassert_false(read);

    // On the card this one holds "." and "..".
    DirectoryReader more("/SD:/MORE");
    zassert_equal(more.Read(entry, read), ReturnCode::Success);
    zassert_false(read);

    DirectoryReader root("/SD:/");
    zassert_equal(root.Read(entry, read), ReturnCode::Success);
    zassert_true(read);
    zassert_true(entry.GetName() == "FILE.BIN");
}

ZTEST(fat, test_files_can_be_deleted_while_theyre_listed)
{
    zassert_equal(card.Mount(), ReturnCode::Success);
    zassert_ok(fs_mkdir("/SD:/MORE"));

    Array<char, 16> buffer;
    SpanWriter<char> path(buffer);

    // Enough that the folder takes several clusters.
    for(uint32_t i = 0; i < 70; i++)
    {
        path.Reset();
        zassert_equal(path.Write(StringLiteral("/SD:/MORE/")), ReturnCode::Success);
        zassert_equal(path.Write(static_cast<char>('A' + i % 26)), ReturnCode::Success);
        zassert_equal(path.Write(static_cast<char>('A' + i / 26)), ReturnCode::Success);

        StorageOutputStream file(path.GetWrittenSpan(), FileMode::Create);
        zassert_equal(file.Write(Numbers()), ReturnCode::Success);
        zassert_equal(file.Close(), ReturnCode::Success);
    }

    DirectoryReader reader("/SD:/MORE");
    DirectoryEntry entry;
    bool read = true;
    uint32_t deleted = 0;

    while(true)
    {
        zassert_equal(reader.Read(entry, read), ReturnCode::Success);

        if(!read)
        {
            break;
        }

        path.Reset();
        zassert_equal(path.Write(StringLiteral("/SD:/MORE/")), ReturnCode::Success);
        zassert_equal(path.Write(entry.GetName()), ReturnCode::Success);
        zassert_equal(FileSystem::Delete(path.GetWrittenSpan()), ReturnCode::Success);
        deleted++;
    }

    zassert_equal(deleted, 70);
    zassert_equal(reader.Close(), ReturnCode::Success);
    zassert_equal(reader.Read(entry, read), ReturnCode::Success);
    zassert_false(read);
}

ZTEST(fat, test_a_folder_that_isnt_there_cant_be_listed)
{
    zassert_equal(card.Mount(), ReturnCode::Success);

    DirectoryReader reader("/SD:/MORE");
    DirectoryEntry entry;
    bool read = true;
    zassert_equal(reader.Read(entry, read), ReturnCode::NotFound);
    zassert_false(read);
}

ZTEST(fat, test_a_card_changed_while_its_listed_is_listed_again)
{
    // More times than there can be folders open at once.
    for(uint32_t i = 0; i < 2 * CONFIG_FS_FATFS_NUM_DIRS; i++)
    {
        zassert_equal(card.Mount(), ReturnCode::Success);
        WriteFile();

        DirectoryReader reader("/SD:");
        DirectoryEntry entry;
        bool read = false;
        zassert_equal(reader.Read(entry, read), ReturnCode::Success);
        zassert_true(read);

        Card::Remove();
        zassert_not_equal(reader.Read(entry, read), ReturnCode::Success);
        zassert_false(read);

        // Left open, so closing it fails.
        zassert_equal(card.Unmount(), ReturnCode::Success);
        zassert_not_equal(reader.Close(), ReturnCode::Success);

        Card::Insert(Formatted);
        zassert_equal(card.Mount(), ReturnCode::Success);
        zassert_equal(reader.Read(entry, read), ReturnCode::Success);
        zassert_false(read);

        zassert_equal(reader.Close(), ReturnCode::Success);
        zassert_equal(card.Unmount(), ReturnCode::Success);
    }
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

    for(uint32_t written = 0; written < 2 * Card::SectorLength * Card::SectorCount && rc == ReturnCode::Success; written += block.GetLength())
    {
        rc = stream.Write(block);
    }

    zassert_equal(rc, ReturnCode::NoSpace);
    zassert_equal(stream.Flush(), ReturnCode::NoSpace);
    zassert_equal(stream.Close(), ReturnCode::NoSpace);

    // FAT keeps what was written.
    uint32_t length = 0;
    zassert_equal(FileSystem::GetLength(File, length), ReturnCode::Success);
    zassert_true(length > 0);
}

ZTEST(fat, test_a_file_can_be_cut_off_or_filled_up)
{
    zassert_equal(card.Mount(), ReturnCode::Success);
    WriteFile();

    {
        StorageOutputStream stream(File, FileMode::Open);
        zassert_equal(stream.SetLength(2), ReturnCode::Success);
        zassert_equal(stream.Write(Numbers().Take(1)), ReturnCode::Success);
        zassert_equal(stream.SetLength(5), ReturnCode::Success);
        zassert_equal(stream.Write(Numbers().Take(1)), ReturnCode::Success);
        zassert_equal(stream.Close(), ReturnCode::Success);
    }

    const Array<uint8_t, 6> expected = {1, 2, 1, 0, 0, 1};
    Array<uint8_t, 6> data;
    StorageInputStream stream(File, FileMode::Open);
    zassert_equal(stream.Read(data), ReturnCode::Success);
    zassert_true(data.SequenceEquals(expected.AsSpan()));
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
    // Holds the object, so that its memory can be looked at afterwards.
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
