#include <zephyr/fs/fs.h>
#include <zephyr/fs/fs_sys.h>
#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>
#include "Logging.h"
#include "SpanWriter.h"
#include "Streams/BufferedOutputStream.h"
#include "Streams/StorageInputStream.h"
#include "Streams/StorageOutputStream.h"
#include "Streams/StreamReader.h"
#include "Testing/BufferedOutputStreamTests.h"
#include "Testing/CrcInputStreamTests.h"
#include "Testing/CrcOutputStreamTests.h"
#include "Testing/InputStreamTests.h"

namespace
{
    constexpr StringLiteral File = "/logging/file";
    constexpr StringLiteral Missing = "/logging/missing";
    constexpr StringLiteral LogFile = "/logging/log.txt";
    constexpr StringLiteral FaultyFile = "/faulty/file";
    constexpr StringLiteral OtherFile = "/other/file";

    // A second littlefs, in a partition and at a mount point of its own. Constant-initialized, so
    // it's ready before any constructor has run.
    using OtherFileSystem = LittleFileSystem<DT_FIXED_PARTITION_ID(DT_NODELABEL(slot1_partition))>;
    constinit OtherFileSystem other("/other");

    constexpr StringLiteral Setting = "files/value";
    constexpr uint32_t SettingValue = 42;

    // The kernel clock ticks slowly here, and a copy waits at least a tick for each byte.
    constexpr uint32_t SlowLength = 20;

    Array<char, 1024> printed;
    SpanWriter<char> printer(printed);

    // A file system whose calls fail as they're told to, which littlefs can't be made to do.
    class FaultyFileSystem
    {
    public:
        static inline uint32_t Room = 0;
        static inline int StatResult = 0;
        static inline int CloseResult = 0;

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
            // As littlefs does, this lets go of the file even when the close fails.
            _api.close = [](struct fs_file_t* file)
            {
                file->filep = nullptr;
                return CloseResult;
            };
            _api.stat = [](struct fs_mount_t*, const char*, struct fs_dirent*) { return StatResult; };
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

    // Gives what it has a byte at a time, with nothing to read in between, as a UART might.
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

    // What the flash holds of a file, whether or not it's open: a reset now would leave this much.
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

    String GetPrinted()
    {
        return printer.GetWrittenSpan();
    }

    // The simulated flash is a file that outlives the run, and would still hold what the last one
    // left, or what some other program did.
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

        // The first mount, so it formats the partition.
        zassert_equal(FileSystem::Mount(), ReturnCode::Success);

        // Unmounted here, before any test has a file open on it.
        zassert_equal(FileSystem::Unmount(), ReturnCode::Success);
        zassert_equal(FileSystem::Mount(), ReturnCode::Success);

        zassert_ok(FaultyFileSystem::Mount());
        return nullptr;
    }

    void Before(void*)
    {
        FaultyFileSystem::Room = UINT32_MAX;
        FaultyFileSystem::StatResult = 0;
        FaultyFileSystem::CloseResult = 0;

        printer.Reset();

        zassert_equal(FileSystem::Delete(File), ReturnCode::Success);
        zassert_equal(FileSystem::Delete(Missing), ReturnCode::Success);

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

    // Nothing to flush yet.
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
}

ZTEST(files, test_a_stream_opens_again_after_a_failed_close)
{
    StorageOutputStream stream(FaultyFile, FileMode::Open);
    zassert_equal(stream.Write(Numbers()), ReturnCode::Success);

    FaultyFileSystem::CloseResult = -EIO;
    zassert_not_equal(stream.Close(), ReturnCode::Success);

    FaultyFileSystem::CloseResult = 0;
    zassert_equal(stream.Write(Numbers()), ReturnCode::Success);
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

    // The first mount, so it formats the partition.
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

ZTEST(files, test_mounting_twice_is_refused)
{
    zassert_equal(other.Mount(), ReturnCode::Success);
    WriteFile(OtherFile);

    zassert_equal(other.Mount(), ReturnCode::Busy);
    zassert_equal(FileSystem::Mount(), ReturnCode::Busy);

    // The same partition at another mount point. Zephyr refuses that once, and then forgets that
    // the partition is in use.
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

    // Longer than what's printed at once.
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
