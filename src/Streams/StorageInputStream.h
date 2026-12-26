#pragma once

#include "StorageStreamBase.h"
#include "InputStream.h"
#include "Flags.h"

namespace ZCore
{

class StorageInputStream : public StorageStreamBase, public InputStream
{
public:
    StorageInputStream(String path, FileMode mode) : StorageStreamBase(path, mode)
    {
    }

    ReturnCode Read(Span<uint8_t> data, uint32_t& read) override
    {
        read = 0;

        auto rc = Open(FileAccess::Read);
        CHECK_RETURN_CODE(rc);

    	auto result = fs_read(GetFile(), data.GetData(), data.GetLength());
        rc = ErrorConverter::Convert(result);
        CHECK_RETURN_CODE(rc);

        read = result;

        _endOfStream = read == 0 && !data.IsEmpty();

        return ReturnCode::Success;
    }

    using InputStream::Read;

    // Counted from the start of the file. Past the end there's just nothing to read.
    ReturnCode Seek(uint32_t position)
    {
        auto rc = Open(FileAccess::Read);
        CHECK_RETURN_CODE(rc);

        auto err = fs_seek(GetFile(), static_cast<off_t>(position), FS_SEEK_SET);

        // FAT refuses to go past the end, where littlefs doesn't.
        if(err == -EINVAL)
        {
            err = fs_seek(GetFile(), 0, FS_SEEK_END);
        }

        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _endOfStream = false;

        return ReturnCode::Success;
    }

    bool IsEndOfStream() override
    {
        return _endOfStream;
    }

private:
    bool _endOfStream = false;
};

}
