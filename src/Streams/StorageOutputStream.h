#pragma once

#include "StorageStreamBase.h"
#include "OutputStream.h"
#include "Flags.h"

namespace ZCore
{

class StorageOutputStream : public StorageStreamBase, public OutputStream
{
public:
    StorageOutputStream(String path, FileMode mode) : StorageStreamBase(path, mode)
    {
    }

    ReturnCode Write(Span<const uint8_t> data) override
    {
        auto rc = Open(FileAccess::Write);
        CHECK_RETURN_CODE(rc);

        auto written = fs_write(GetFile(), data.GetData(), data.GetLength());
        rc = ErrorConverter::Convert(static_cast<int>(written));

        // Zephyr counts a write that ran out of room as one that worked.
        if(rc == ReturnCode::Success && static_cast<uint32_t>(written) < data.GetLength())
        {
            rc = ReturnCode::NoSpace;
        }

        KeepWriteError(rc);
        return rc;
    }

    // Fails if a write did, as what was written since the last flush may be lost.
    ReturnCode Flush() override
    {
        if(!IsOpen())
        {
            return ReturnCode::Success;
        }

        auto err = fs_sync(GetFile());
        KeepWriteError(ErrorConverter::Convert(err));

        return GetWriteError();
    }

    // Cuts the file off there, or fills it up with zeros. The next write goes at the end.
    ReturnCode SetLength(uint32_t length)
    {
        auto rc = Open(FileAccess::Write);
        CHECK_RETURN_CODE(rc);

        auto err = fs_truncate(GetFile(), static_cast<off_t>(length));

        if(err >= 0)
        {
            err = fs_seek(GetFile(), 0, FS_SEEK_END);
        }

        rc = ErrorConverter::Convert(err);
        KeepWriteError(rc);

        return rc;
    }
};

}
