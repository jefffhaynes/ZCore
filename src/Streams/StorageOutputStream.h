#pragma once

#include "StorageStreamBase.h"
#include "OutputStream.h"
#include "Flags.h"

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
        CHECK_RETURN_CODE(rc);

        // Zephyr counts a write that ran out of room as one that worked.
        if(static_cast<uint32_t>(written) < data.GetLength())
        {
            return ErrorConverter::Convert(-ENOSPC);
        }

        return ReturnCode::Success;
    }

    // Commits what's been written, which a reset would otherwise lose.
    ReturnCode Flush() override
    {
        if(!IsOpen())
        {
            return ReturnCode::Success;
        }

        auto err = fs_sync(GetFile());
        return ErrorConverter::Convert(err);
    }
};
