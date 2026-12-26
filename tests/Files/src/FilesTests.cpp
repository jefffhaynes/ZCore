#include <type_traits>
#include <zephyr/fs/fs.h>
#include <zephyr/fs/fs_sys.h>
#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>
#include "DirectoryReader.h"
#include "Logging.h"
#include "SpanWriter.h"
#include "Streams/BoundedInputStream.h"
#include "Streams/BufferedOutputStream.h"
#include "Streams/StorageInputStream.h"
#include "Streams/StorageOutputStream.h"
#include "Streams/StreamReader.h"
#include "Testing/BufferedOutputStreamTests.h"
#include "Testing/CrcInputStreamTests.h"
#include "Testing/CrcOutputStreamTests.h"
#include "Testing/InputStreamTests.h"

using namespace ZCore;

namespace
{
    // A copy would close the file, or write what's in the buffer, a second time.
    template<typename T>
    constexpr bool StaysInPlace =
        !std::is_copy_constructible_v<T> && !std::is_copy_assignable_v<T> &&
        !std::is_move_constructible_v<T> && !std::is_move_assignable_v<T>;

    static_assert(StaysInPlace<StorageInputStream>);
    static_assert(StaysInPlace<StorageOutputStream>);
    static_assert(StaysInPlace<BufferedOutputStream>);

    constexpr StringLiteral File = "/logging/file";
    constexpr StringLiteral Missing = "/logging/missing";
    constexpr StringLiteral LogFile = "/logging/log.txt";
    constexpr StringLiteral FaultyFile = "/faulty/file";
    constexpr StringLiteral OtherFile = "/other/file";

    constexpr StringLiteral Folder = "/logging/folder";
    constexpr StringLiteral FolderFile = "/logging/folder/file";
    constexpr StringLiteral Subfolder = "/logging/folder/more";
    constexpr StringLiteral NestedFile = "/logging/folder/more/nested";

    using OtherFileSystem = LittleFileSystem<DT_FIXED_PARTITION_ID(DT_NODELABEL(slot1_partition))>;
    constinit OtherFileSystem other("/other");

    // Starts where the other does, and is a block shorter.
    using ResizedFileSystem = LittleFileSystem<DT_FIXED_PARTITION_ID(DT_NODELABEL(resized_partition))>;
    constinit ResizedFileSystem resized("/resized");

    constexpr StringLiteral Setting = "files/value";
    constexpr uint32_t SettingValue = 42;

    // The kernel clock ticks slowly here, and a copy waits at least a tick for each byte.
    constexpr uint32_t SlowLength = 20;

    Array<char, 8192> printed;
    SpanWriter<char> printer(printed);

    K_THREAD_STACK_ARRAY_DEFINE(loggerStacks, 2, 4096);

    // A file system whose calls fail as they're told to, which littlefs can't be made to do.
    class FaultyFileSystem
    {
    public:
        static inline uint32_t Room = 0;
        static inline int StatResult = 0;
        static inline int SyncResult = 0;
        static inline int CloseResult = 0;
        static inline int ReadDirectoryResult = 0;
        static inline int CloseDirectoryResult = 0;
        static inline uint32_t OpenDirectories = 0;

        static int Mount()
        {
            _api.open = [](struct fs_file_t* file, const char*, fs_mode_t)
            {
                file->filep = file;
                return 0;
            };
            _api.write = [](struct fs_file_t*, const void*, size_t length) -> ssize_t
            {
                return length < Room ? length : Room;
            };
            _api.read = [](struct fs_file_t*, void*, size_t) -> ssize_t { return 0; };
            _api.sync = [](struct fs_file_t*) { return SyncResult; };
            // As littlefs does, this lets go of the file even when the close fails.
            _api.close = [](struct fs_file_t* file)
            {
                file->filep = nullptr;
                return CloseResult;
            };
            _api.stat = [](struct fs_mount_t*, const char*, struct fs_dirent*) { return StatResult; };
            _api.opendir = [](struct fs_dir_t*, const char*)
            {
                OpenDirectories++;
                return 0;
            };
            _api.readdir = [](struct fs_dir_t*, struct fs_dirent* entry)
            {
                *entry = {.type = FS_DIR_ENTRY_FILE, .name = "file", .size = 1};
                return ReadDirectoryResult;
            };
            // As the others do, this lets go of the directory even when the close fails.
            _api.closedir = [](struct fs_dir_t*)
            {
                OpenDirectories--;
                return CloseDirectoryResult;
            };
            _api.mount = [](struct fs_mount_t*) { return 0; };

            auto err = fs_register(FS_TYPE_EXTERNAL_BASE, &_api);

            if(err < 0)
            {
                return err;
            }

            _mount.type = FS_TYPE_EXTERNAL_BASE;
            _mount.mnt_point = "/faulty";
            return fs_mount(&_mount);
        }

    private:
        static inline struct fs_file_system_t _api = {};
        static inline struct fs_mount_t _mount = {};
    };

    // A byte at a time with nothing to read in between, as a UART might.
    class SlowInputStream : public InputStream
    {
    public:
        SlowInputStream(uint32_t length, bool ends) : _remaining(length), _ends(ends)
        {
        }

        ReturnCode Read(Span<uint8_t> data, uint32_t& read) override
        {
            _isReady = !_isReady;
            read = _isReady && _remaining > 0 && data.TrySet(0, 0xA5) ? 1 : 0;
            _remaining -= read;
            return ReturnCode::Success;
        }

        using InputStream::Read;

        bool IsEndOfStream() override
        {
            return _ends && _remaining == 0;
        }

    private:
        uint32_t _remaining;
        bool _ends;
        bool _isReady = false;
    };

    class CountingOutputStream : public OutputStream
    {
    public:
        uint32_t Count = 0;

        ReturnCode Write(Span<const uint8_t> data) override
        {
            Count += data.GetLength();
            return ReturnCode::Success;
        }
    };

    Array<uint8_t, 4> Numbers()
    {
        return {1, 2, 3, 4};
    }

    // What a reset now would leave of the file.
    int GetCommittedLength(StringLiteral path)
    {
        struct fs_dirent entry;
        auto err = fs_stat(path.GetData(), &entry);
        return err < 0 ? err : static_cast<int>(entry.size);
    }

    void WriteFile(StringLiteral path)
    {
        StorageOutputStream stream(path, FileMode::Create);
        zassert_equal(stream.Write(Numbers()), ReturnCode::Success);
    }

    void MakeFolder(StringLiteral path)
    {
        zassert_ok(fs_mkdir(path.GetData()));
    }

    uint32_t CountEntries(String path)
    {
        DirectoryReader reader(path);
        DirectoryEntry entry;
        uint32_t count = 0;

        while(true)
        {
            bool read = false;
            zassert_equal(reader.Read(entry, read), ReturnCode::Success);

            if(!read)
            {
                return count;
            }

            count++;
        }
    }

    // Leaves `entry` as the one with this name.
    bool FindEntry(String path, String name, DirectoryEntry& entry)
    {
        DirectoryReader reader(path);
        bool read = false;

        do
        {
            zassert_equal(reader.Read(entry, read), ReturnCode::Success);
        }
        while(read && entry.GetName() != name);

        return read;
    }

    void ExpectNext(StorageInputStream& stream, uint8_t expected)
    {
        Array<uint8_t, 1> data;
        zassert_equal(stream.Read(data), ReturnCode::Success);
        zassert_equal(data.Get<0>(), expected);
    }

    String GetPrinted()
    {
        return printer.GetWrittenSpan();
    }

    String PrintLog()
    {
        printer.Reset();
        zassert_equal(Logging::PrintAll(), ReturnCode::Success);
        return GetPrinted();
    }

    // The simulated flash is a file that outlives the run.
    void Erase(uint8_t partitionId)
    {
        const struct flash_area* partition;
        zassert_ok(flash_area_open(partitionId, &partition));
        zassert_ok(flash_area_flatten(partition, 0, partition->fa_size));
        flash_area_close(partition);
    }

    void* Setup()
    {
        Erase(DT_FIXED_PARTITION_ID(ZCORE_FILE_PARTITION));
        Erase(DT_FIXED_PARTITION_ID(DT_NODELABEL(storage_partition)));
        Erase(DT_FIXED_PARTITION_ID(DT_NODELABEL(slot1_partition)));

        zassert_ok(settings_subsys_init());
        zassert_ok(settings_save_one(Setting.GetData(), &SettingValue, sizeof(SettingValue)));

        zassert_equal(FileSystem::Mount(), ReturnCode::NotFound);
        zassert_equal(FileSystem::Format(), ReturnCode::Success);
        zassert_equal(FileSystem::Mount(), ReturnCode::Success);

        zassert_equal(FileSystem::Unmount(), ReturnCode::Success);
        zassert_equal(FileSystem::Mount(), ReturnCode::Success);

        zassert_equal(other.Mount(), ReturnCode::NotFound);
        zassert_false(other.IsMounted());
        zassert_equal(other.Format(), ReturnCode::Success);

        zassert_ok(FaultyFileSystem::Mount());
        return nullptr;
    }

    void Before(void*)
    {
        FaultyFileSystem::Room = UINT32_MAX;
        FaultyFileSystem::StatResult = 0;
        FaultyFileSystem::SyncResult = 0;
        FaultyFileSystem::CloseResult = 0;
        FaultyFileSystem::ReadDirectoryResult = 0;
        FaultyFileSystem::CloseDirectoryResult = 0;
        FaultyFileSystem::OpenDirectories = 0;

        printer.Reset();

        zassert_equal(FileSystem::Delete(File), ReturnCode::Success);
        zassert_equal(FileSystem::Delete(Missing), ReturnCode::Success);
        zassert_equal(FileSystem::Delete(NestedFile), ReturnCode::Success);
        zassert_equal(FileSystem::Delete(Subfolder), ReturnCode::Success);
        zassert_equal(FileSystem::Delete(FolderFile), ReturnCode::Success);
        zassert_equal(FileSystem::Delete(Folder), ReturnCode::Success);

        if(other.IsMounted())
        {
            zassert_equal(FileSystem::Delete(OtherFile), ReturnCode::Success);
            zassert_equal(other.Unmount(), ReturnCode::Success);
        }
    }
}

extern "C" unsigned SEGGER_RTT_Write(unsigned, const void* data, unsigned length)
{
    auto rc = printer.Write(Span<const char>(static_cast<const char*>(data), length));
    return rc == ReturnCode::Success ? length : 0;
}

ZTEST_SUITE(files, nullptr, Setup, Before, nullptr, nullptr);

ZTEST(files, test_exists_tells_whether_there_is_a_file)
{
    bool exists = true;
    zassert_equal(FileSystem::Exists(File, exists), ReturnCode::Success);
    zassert_false(exists);

    WriteFile(File);

    zassert_equal(FileSystem::Exists(File, exists), ReturnCode::Success);
    zassert_true(exists);

    zassert_equal(FileSystem::Delete(File), ReturnCode::Success);
    zassert_equal(FileSystem::Exists(File, exists), ReturnCode::Success);
    zassert_false(exists);
}

ZTEST(files, test_exists_reports_a_file_it_cant_read)
{
    FaultyFileSystem::StatResult = -EIO;

    bool exists = false;
    zassert_not_equal(FileSystem::Exists(FaultyFile, exists), ReturnCode::Success);
}

ZTEST(files, test_a_files_length_counts_what_was_flushed)
{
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

ZTEST(files, test_a_folder_has_no_length)
{
    MakeFolder(Folder);

    uint32_t length = 1;
    zassert_equal(FileSystem::GetLength(Folder, length), ReturnCode::NotFound);
    zassert_equal(FileSystem::GetLength("/logging", length), ReturnCode::NotFound);
    zassert_equal(length, 1);
}

ZTEST(files, test_reading_starts_where_its_told_to)
{
    WriteFile(File);

    // Before anything is read, which is what opens the file.
    StorageInputStream stream(File, FileMode::Open);
    zassert_equal(stream.Seek(2), ReturnCode::Success);
    ExpectNext(stream, 3);
    ExpectNext(stream, 4);

    zassert_equal(stream.Seek(0), ReturnCode::Success);
    ExpectNext(stream, 1);

    zassert_equal(stream.Seek(3), ReturnCode::Success);
    ExpectNext(stream, 4);
}

ZTEST(files, test_seeking_leaves_the_end_of_the_file)
{
    WriteFile(File);

    Array<uint8_t, 4> data;
    uint32_t read = 0;
    StorageInputStream stream(File, FileMode::Open);
    zassert_equal(stream.Read(data), ReturnCode::Success);
    zassert_equal(stream.Read(data, read), ReturnCode::Success);
    zassert_true(stream.IsEndOfStream());

    zassert_equal(stream.Seek(1), ReturnCode::Success);
    zassert_false(stream.IsEndOfStream());
    ExpectNext(stream, 2);
}

ZTEST(files, test_theres_nothing_to_read_past_the_end)
{
    WriteFile(File);

    StorageInputStream stream(File, FileMode::Open);
    const Array<uint32_t, 3> positions = {4, 5, UINT32_MAX};

    for(auto position : positions)
    {
        Array<uint8_t, 4> data;
        uint32_t read = 1;
        zassert_equal(stream.Seek(position), ReturnCode::Success);
        zassert_equal(stream.Read(data, read), ReturnCode::Success);
        zassert_equal(read, 0);
        zassert_true(stream.IsEndOfStream());
    }
}

ZTEST(files, test_part_of_a_file_can_be_copied)
{
    WriteFile(File);

    StorageInputStream file(File, FileMode::Open);
    zassert_equal(file.Seek(1), ReturnCode::Success);

    BoundedInputStream part(file, 2);
    CountingOutputStream destination;
    zassert_equal(part.CopyTo(destination), ReturnCode::Success);
    zassert_equal(destination.Count, 2);
    ExpectNext(file, 4);
}

ZTEST(files, test_seeking_in_a_missing_file_doesnt_create_it)
{
    StorageInputStream stream(Missing, FileMode::Open);

    zassert_equal(stream.Seek(1), ReturnCode::NotFound);
    zassert_equal(GetCommittedLength(Missing), -ENOENT);
}

ZTEST(files, test_a_folder_lists_its_files_and_folders)
{
    MakeFolder(Folder);
    zassert_equal(CountEntries(Folder), 0);

    WriteFile(FolderFile);
    MakeFolder(Subfolder);
    WriteFile(NestedFile);
    zassert_equal(CountEntries(Folder), 2);

    DirectoryEntry entry;
    zassert_true(entry.GetName().IsEmpty());

    zassert_true(FindEntry(Folder, "file", entry));
    zassert_false(entry.IsDirectory());
    zassert_equal(entry.GetLength(), 4);

    zassert_true(FindEntry(Folder, "more", entry));
    zassert_true(entry.IsDirectory());
    zassert_equal(entry.GetLength(), 0);

    zassert_true(FindEntry(Subfolder, "nested", entry));
}

ZTEST(files, test_the_root_lists_the_file_systems)
{
    DirectoryEntry entry;
    zassert_true(FindEntry("/", "logging", entry));
    zassert_true(entry.IsDirectory());

    zassert_false(FindEntry("/logging", "folder", entry));
    MakeFolder(Folder);
    zassert_true(FindEntry("/logging", "folder", entry));
    zassert_true(FindEntry("/logging/", "folder", entry));
}

ZTEST(files, test_a_folder_that_isnt_there_cant_be_listed)
{
    WriteFile(File);

    DirectoryEntry entry;
    bool read = true;

    DirectoryReader missing(Folder);
    zassert_equal(missing.Read(entry, read), ReturnCode::NotFound);
    zassert_false(read);

    DirectoryReader file(File);
    zassert_not_equal(file.Read(entry, read), ReturnCode::Success);

    MakeFolder(Folder);
    zassert_equal(missing.Read(entry, read), ReturnCode::Success);
}

ZTEST(files, test_a_closed_folder_is_listed_from_the_start)
{
    MakeFolder(Folder);
    WriteFile(FolderFile);

    DirectoryReader reader(Folder);
    DirectoryEntry entry;
    bool read = false;

    // More times than there can be folders open at once.
    for(uint32_t i = 0; i < 2 * CONFIG_FS_LITTLEFS_NUM_DIRS; i++)
    {
        zassert_equal(reader.Read(entry, read), ReturnCode::Success);
        zassert_true(read);
        zassert_equal(reader.Read(entry, read), ReturnCode::Success);
        zassert_false(read);
        zassert_equal(reader.Read(entry, read), ReturnCode::Success);
        zassert_false(read);
        zassert_equal(reader.Close(), ReturnCode::Success);
    }
}

ZTEST(files, test_files_can_be_deleted_while_theyre_listed)
{
    MakeFolder(Folder);

    Array<char, 32> buffer;
    SpanWriter<char> path(buffer);

    // Enough that littlefs needs a second block for the folder.
    for(uint32_t i = 0; i < 200; i++)
    {
        path.Reset();
        zassert_equal(path.Write(Folder), ReturnCode::Success);
        zassert_equal(path.Write(StringLiteral("/")), ReturnCode::Success);
        zassert_equal(path.Write(static_cast<char>('a' + i % 20)), ReturnCode::Success);
        zassert_equal(path.Write(static_cast<char>('a' + i / 20)), ReturnCode::Success);

        StorageOutputStream file(path.GetWrittenSpan(), FileMode::Create);
        zassert_equal(file.Write(Numbers()), ReturnCode::Success);
    }

    zassert_equal(CountEntries(Folder), 200);

    DirectoryReader reader(Folder);
    DirectoryEntry entry;
    bool read = true;

    while(true)
    {
        zassert_equal(reader.Read(entry, read), ReturnCode::Success);

        if(!read)
        {
            break;
        }

        path.Reset();
        zassert_equal(path.Write(Folder), ReturnCode::Success);
        zassert_equal(path.Write(StringLiteral("/")), ReturnCode::Success);
        zassert_equal(path.Write(entry.GetName()), ReturnCode::Success);
        zassert_equal(FileSystem::Delete(path.GetWrittenSpan()), ReturnCode::Success);
    }

    zassert_equal(CountEntries(Folder), 0);
}

ZTEST(files, test_a_listing_that_fails_gives_no_entry)
{
    FaultyFileSystem::ReadDirectoryResult = -EIO;

    DirectoryReader reader("/faulty");
    DirectoryEntry entry;
    bool read = true;
    zassert_equal(reader.Read(entry, read), ReturnCode::IoError);
    zassert_false(read);
}

ZTEST(files, test_a_folder_that_fails_to_close_is_closed_once)
{
    {
        DirectoryReader reader("/faulty");
        DirectoryEntry entry;
        bool read = false;
        zassert_equal(reader.Read(entry, read), ReturnCode::Success);
        zassert_true(read);

        FaultyFileSystem::CloseDirectoryResult = -EIO;
        zassert_equal(reader.Close(), ReturnCode::IoError);
        zassert_equal(reader.Close(), ReturnCode::Success);

        FaultyFileSystem::CloseDirectoryResult = 0;
        zassert_equal(reader.Read(entry, read), ReturnCode::Success);
        zassert_true(read);
    }

    zassert_equal(FaultyFileSystem::OpenDirectories, 0);
}

ZTEST(files, test_create_starts_a_file_over)
{
    WriteFile(File);
    zassert_equal(GetCommittedLength(File), 4);

    StorageOutputStream stream(File, FileMode::Create);
    zassert_equal(stream.Write(Numbers().Take(1)), ReturnCode::Success);
    zassert_equal(stream.Close(), ReturnCode::Success);
    zassert_equal(GetCommittedLength(File), 1);
}

ZTEST(files, test_flush_commits_an_open_file)
{
    StorageOutputStream stream(File, FileMode::Create);

    zassert_equal(stream.Flush(), ReturnCode::Success);
    zassert_equal(GetCommittedLength(File), -ENOENT);

    zassert_equal(stream.Write(Numbers()), ReturnCode::Success);
    zassert_equal(GetCommittedLength(File), 0);

    zassert_equal(stream.Flush(), ReturnCode::Success);
    zassert_equal(GetCommittedLength(File), 4);
}

ZTEST(files, test_flush_reaches_a_file_through_a_buffer)
{
    Array<uint8_t, 16> buffer;
    StorageOutputStream file(File, FileMode::Create);
    BufferedOutputStream stream(file, buffer);

    zassert_equal(stream.Write(Numbers()), ReturnCode::Success);
    zassert_equal(stream.Flush(), ReturnCode::Success);
    zassert_equal(GetCommittedLength(File), 4);
}

ZTEST(files, test_an_empty_buffer_leaves_a_closed_file_alone)
{
    StorageOutputStream file(File, FileMode::Create);

    {
        Array<uint8_t, 16> buffer;
        BufferedOutputStream stream(file, buffer);
        zassert_equal(stream.Write(Numbers()), ReturnCode::Success);
        zassert_equal(stream.Flush(), ReturnCode::Success);
        zassert_equal(file.Close(), ReturnCode::Success);
    }

    zassert_equal(file.Close(), ReturnCode::Success);
    zassert_equal(GetCommittedLength(File), 4);
}

ZTEST(files, test_reading_a_missing_file_doesnt_create_it)
{
    Array<uint8_t, 4> data;
    uint32_t read = 1;
    StorageInputStream stream(Missing, FileMode::Open);

    zassert_equal(stream.Read(data, read), ReturnCode::NotFound);
    zassert_equal(read, 0);
    zassert_equal(GetCommittedLength(Missing), -ENOENT);
}

ZTEST(files, test_a_write_that_runs_out_of_room_fails)
{
    FaultyFileSystem::Room = 2;

    StorageOutputStream stream(FaultyFile, FileMode::Open);
    zassert_equal(stream.Write(Numbers()), ReturnCode::NoSpace);
    zassert_equal(stream.Write(Numbers().Take(2)), ReturnCode::Success);

    // What was lost still is.
    zassert_equal(stream.Flush(), ReturnCode::NoSpace);
    zassert_equal(stream.Close(), ReturnCode::NoSpace);
    zassert_equal(stream.Close(), ReturnCode::Success);
}

ZTEST(files, test_a_file_that_failed_to_flush_fails_to_close)
{
    StorageOutputStream stream(FaultyFile, FileMode::Open);
    zassert_equal(stream.Write(Numbers()), ReturnCode::Success);

    FaultyFileSystem::SyncResult = -EIO;
    zassert_equal(stream.Flush(), ReturnCode::IoError);

    FaultyFileSystem::SyncResult = 0;
    zassert_equal(stream.Close(), ReturnCode::IoError);
}

ZTEST(files, test_a_file_that_ran_out_of_room_fails_to_close)
{
    static Array<uint8_t, 1000> block;
    StorageOutputStream stream(File, FileMode::Create);
    zassert_equal(stream.Write(block), ReturnCode::Success);
    zassert_equal(stream.Flush(), ReturnCode::Success);

    auto rc = ReturnCode::Success;

    while(rc == ReturnCode::Success)
    {
        rc = stream.Write(block);
    }

    zassert_equal(rc, ReturnCode::NoSpace);
    zassert_equal(stream.Close(), ReturnCode::NoSpace);
    zassert_equal(static_cast<uint32_t>(GetCommittedLength(File)), block.GetLength());
}

ZTEST(files, test_a_file_that_ran_out_of_room_can_be_deleted)
{
    FaultyFileSystem::Room = 2;

    StorageOutputStream stream(FaultyFile, FileMode::Open);
    zassert_equal(stream.Write(Numbers()), ReturnCode::NoSpace);

    FaultyFileSystem::StatResult = -ENOENT;
    zassert_equal(stream.Delete(), ReturnCode::Success);
    zassert_equal(stream.Close(), ReturnCode::Success);
}

ZTEST(files, test_a_closed_file_isnt_written_again)
{
    for(auto mode : { FileMode::Create, FileMode::Open })
    {
        StorageOutputStream file(File, mode);

        {
            Array<uint8_t, 3> buffer;
            BufferedOutputStream stream(file, buffer);

            // The buffer still has the last one when the file is closed.
            zassert_equal(stream.Write(Numbers()), ReturnCode::Success);
            zassert_equal(file.Close(), ReturnCode::Success);
        }

        zassert_equal(file.Write(Numbers()), ReturnCode::InvalidState);
        zassert_equal(file.Close(), ReturnCode::Success);

        StorageInputStream written(File, FileMode::Open);
        ExpectNext(written, 1);
        zassert_equal(GetCommittedLength(File), 3);
    }
}

ZTEST(files, test_a_closed_file_is_read_from_the_start)
{
    WriteFile(File);

    StorageInputStream stream(File, FileMode::Open);
    ExpectNext(stream, 1);
    zassert_equal(stream.Close(), ReturnCode::Success);
    ExpectNext(stream, 1);
}

ZTEST(files, test_a_stream_opens_again_after_a_failed_close)
{
    Array<uint8_t, 1> data;
    uint32_t read = 1;
    StorageInputStream stream(FaultyFile, FileMode::Open);
    zassert_equal(stream.Read(data, read), ReturnCode::Success);

    FaultyFileSystem::CloseResult = -EIO;
    zassert_equal(stream.Close(), ReturnCode::IoError);

    FaultyFileSystem::CloseResult = 0;
    zassert_equal(stream.Read(data, read), ReturnCode::Success);
}

ZTEST(files, test_a_file_can_be_cut_off_or_filled_up)
{
    WriteFile(File);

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
    zassert_equal(GetCommittedLength(File), 6);
}

ZTEST(files, test_a_path_neednt_be_null_terminated)
{
    auto path = String("/logging/file.old").Take(File.GetLength());

    StorageOutputStream stream(path, FileMode::Create);
    zassert_equal(stream.Write(Numbers()), ReturnCode::Success);
    zassert_equal(stream.Close(), ReturnCode::Success);
    zassert_equal(GetCommittedLength(File), 4);

    zassert_equal(FileSystem::Delete(path), ReturnCode::Success);
    zassert_equal(GetCommittedLength(File), -ENOENT);
}

ZTEST(files, test_a_path_can_be_shorter_than_its_buffer)
{
    char path[200] = "/logging/file";

    StorageOutputStream stream(path, FileMode::Create);
    zassert_equal(stream.Write(Numbers()), ReturnCode::Success);
    zassert_equal(stream.Close(), ReturnCode::Success);
    zassert_equal(GetCommittedLength(File), 4);
}

ZTEST(files, test_a_path_too_long_is_refused)
{
    Array<char, FilePath::MaxLength + 1> path;
    path.Fill('/');

    bool exists;
    zassert_equal(FileSystem::Exists(String(path.AsSpan()), exists), ReturnCode::InvalidLength);
}

ZTEST(files, test_a_second_file_system_has_files_of_its_own)
{
    zassert_true(other.GetMountPoint().SequenceEquals(StringLiteral("/other")));
    zassert_false(other.IsMounted());

    zassert_equal(other.Mount(), ReturnCode::Success);
    zassert_true(other.IsMounted());

    WriteFile(OtherFile);
    zassert_equal(GetCommittedLength(OtherFile), 4);
    zassert_equal(GetCommittedLength(File), -ENOENT);

    WriteFile(File);
    zassert_equal(FileSystem::Delete(OtherFile), ReturnCode::Success);
    zassert_equal(GetCommittedLength(File), 4);
}

ZTEST(files, test_a_file_system_keeps_its_files_while_unmounted)
{
    zassert_equal(other.Mount(), ReturnCode::Success);
    WriteFile(OtherFile);

    zassert_equal(other.Unmount(), ReturnCode::Success);
    zassert_false(other.IsMounted());
    zassert_equal(GetCommittedLength(OtherFile), -ENOENT);

    zassert_equal(other.Mount(), ReturnCode::Success);
    zassert_equal(GetCommittedLength(OtherFile), 4);
}

ZTEST(files, test_a_resized_partition_keeps_its_files)
{
    zassert_equal(other.Mount(), ReturnCode::Success);
    WriteFile(OtherFile);
    zassert_equal(other.Unmount(), ReturnCode::Success);

    zassert_equal(resized.Mount(), ReturnCode::InvalidArgument);
    zassert_false(resized.IsMounted());

    zassert_equal(other.Mount(), ReturnCode::Success);
    zassert_equal(GetCommittedLength(OtherFile), 4);
}

ZTEST(files, test_formatting_erases_the_partition)
{
    zassert_equal(other.Mount(), ReturnCode::Success);
    WriteFile(OtherFile);

    zassert_equal(other.Format(), ReturnCode::InvalidState);
    zassert_equal(GetCommittedLength(OtherFile), 4);

    zassert_equal(other.Unmount(), ReturnCode::Success);
    zassert_equal(other.Format(), ReturnCode::Success);

    zassert_equal(other.Mount(), ReturnCode::Success);
    zassert_equal(GetCommittedLength(OtherFile), -ENOENT);
}

ZTEST(files, test_mounting_twice_is_refused)
{
    zassert_equal(other.Mount(), ReturnCode::Success);
    WriteFile(OtherFile);

    zassert_equal(other.Mount(), ReturnCode::Busy);
    zassert_equal(FileSystem::Mount(), ReturnCode::Busy);

    // Zephyr refuses this once, and then forgets that the partition is in use.
    OtherFileSystem elsewhere("/elsewhere");
    zassert_equal(elsewhere.Mount(), ReturnCode::Busy);
    zassert_equal(elsewhere.Mount(), ReturnCode::Busy);
    zassert_false(elsewhere.IsMounted());

    zassert_equal(GetCommittedLength(OtherFile), 4);
}

ZTEST(files, test_a_file_system_unmounts_when_its_destroyed)
{
    {
        OtherFileSystem local("/other");
        zassert_equal(local.Mount(), ReturnCode::Success);
    }

    zassert_equal(other.Mount(), ReturnCode::Success);
}

ZTEST(files, test_formatting_leaves_the_settings_alone)
{
    uint32_t stored = 0;
    zassert_equal(settings_load_one(Setting.GetData(), &stored, sizeof(stored)), sizeof(stored));
    zassert_equal(stored, SettingValue);
}

ZTEST(files, test_a_log_prints_every_line)
{
    zassert_equal(Logging::PrintAll(), ReturnCode::Success, "No log yet");
    zassert_true(GetPrinted().IsEmpty());

    Array<char, 300> longLine;
    longLine.Fill('x');

    zassert_equal(Logging::WriteLine("First"), ReturnCode::Success);
    zassert_equal(Logging::WriteLine(""), ReturnCode::Success);
    zassert_equal(Logging::WriteLine(String(longLine.AsSpan())), ReturnCode::Success);
    zassert_equal(Logging::WriteLine("100% done"), ReturnCode::Success);

    auto committed = GetCommittedLength(LogFile);
    zassert_equal(committed, 5 + 0 + 300 + 9 + 4 * 2 * static_cast<int>(sizeof(uint16_t)));

    zassert_equal(Logging::PrintAll(), ReturnCode::Success);

    String lines = GetPrinted();
    zassert_true(lines.StartsWith(String("First\r\n\r\nx")));
    lines = lines.Substring(9);
    zassert_true(lines.Take(300).SequenceEquals(longLine.AsSpan()));
    zassert_true(lines.Substring(300) == String("\r\n100% done\r\n"));
}

ZTEST(files, test_the_log_goes_on_after_a_line_that_failed)
{
    zassert_equal(Logging::WriteLine("Before"), ReturnCode::Success);
    auto length = PrintLog().GetLength();

    static Array<uint8_t, 1000> block;
    StorageOutputStream filler(File, FileMode::Create);

    while(filler.Write(block) == ReturnCode::Success && filler.Flush() == ReturnCode::Success)
    {
    }

    static Array<char, 6000> longLine;
    longLine.Fill('x');
    zassert_equal(Logging::WriteLine(String(longLine.AsSpan())), ReturnCode::NoSpace);

    zassert_equal(filler.Delete(), ReturnCode::Success);
    zassert_equal(Logging::WriteLine("After"), ReturnCode::Success);

    auto printed = PrintLog();
    zassert_true(printed.Substring(length - 8) == String("Before\r\nAfter\r\n"));
}

ZTEST(files, test_threads_dont_mix_up_their_lines)
{
    constexpr uint32_t LinesEach = 20;
    static constexpr String Lines[] = { "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbb" };

    auto length = PrintLog().GetLength();

    auto write = [](void* line, void*, void*)
    {
        for(uint32_t i = 0; i < LinesEach; i++)
        {
            zassert_equal(Logging::WriteLine(*static_cast<const String*>(line)), ReturnCode::Success);
        }
    };

    k_sched_time_slice_set(1, 0);
    static struct k_thread threads[2];

    for(uint32_t i = 0; i < 2; i++)
    {
        k_thread_create(&threads[i], loggerStacks[i], K_THREAD_STACK_SIZEOF(loggerStacks[i]), write,
            const_cast<String*>(&Lines[i]), nullptr, nullptr, K_LOWEST_APPLICATION_THREAD_PRIO, 0, K_NO_WAIT);
    }

    for(auto& thread : threads)
    {
        zassert_ok(k_thread_join(&thread, K_SECONDS(20)));
    }

    k_sched_time_slice_set(0, 0);

    String log = PrintLog().Substring(length);
    uint32_t count = 0;

    for(; !log.IsEmpty(); count++)
    {
        zassert_true(log.StartsWith(Lines[0]) || log.StartsWith(Lines[1]));
        log = log.Substring(Lines[0].GetLength());
        zassert_true(log.StartsWith(String("\r\n")));
        log = log.Substring(2);
    }

    zassert_equal(count, 2 * LinesEach);
}

ZTEST(files, test_a_line_too_long_to_log_is_refused)
{
    static Array<char, UINT16_MAX + 1> line;
    auto committed = GetCommittedLength(LogFile);

    zassert_equal(Logging::WriteLine(String(line.AsSpan())), ReturnCode::InvalidLength);
    zassert_equal(GetCommittedLength(LogFile), committed);
}

ZTEST(files, test_a_copy_waits_for_the_end_of_the_stream)
{
    SlowInputStream source(SlowLength, true);
    CountingOutputStream destination;

    zassert_equal(source.CopyTo(destination), ReturnCode::Success);
    zassert_equal(destination.Count, SlowLength);
}

ZTEST(files, test_a_copy_of_a_live_stream_times_out)
{
    SlowInputStream source(SlowLength, false);
    CountingOutputStream destination;

    zassert_equal(source.CopyTo(destination, TimeSpan::FromMilliseconds(50)), ReturnCode::Timeout);
    zassert_equal(destination.Count, SlowLength);
}

ZTEST(files, test_advancing_by_nothing_succeeds)
{
    SlowInputStream source(1, true);
    StreamReader reader(source);

    zassert_equal(reader.Advance(0, TimeSpan::FromSeconds(1)), ReturnCode::Success);
}
