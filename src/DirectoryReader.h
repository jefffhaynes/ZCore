#pragma once

#include <zephyr/fs/fs.h>

#include "CoreString.h"
#include "Debug.h"
#include "DirectoryEntry.h"
#include "ErrorConverter.h"
#include "FilePath.h"

namespace ZCore
{

// Lists the files and directories in a directory, but not what's in those.
class DirectoryReader
{
public:
    // The path isn't copied, so its characters have to outlast the reader.
    explicit DirectoryReader(String path) : _path(path)
    {
    }

    ~DirectoryReader()
    {
        Debug::WriteIfError(Close());
    }

    DirectoryReader(const DirectoryReader&) = delete;
    DirectoryReader& operator=(const DirectoryReader&) = delete;
    DirectoryReader(DirectoryReader&&) = delete;
    DirectoryReader& operator=(DirectoryReader&&) = delete;

    // `read` is false once there are no more. They come in whatever order the file system keeps them.
    ReturnCode Read(DirectoryEntry& entry, bool& read)
    {
        read = false;

        auto rc = Open();
        CHECK_RETURN_CODE(rc);

        auto err = fs_readdir(&_directory, &entry._entry);
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        read = !entry.GetName().IsEmpty();

        return ReturnCode::Success;
    }

    // The next Read starts from the first entry again.
    ReturnCode Close()
    {
        if(!_isOpen)
        {
            return ReturnCode::Success;
        }

        // Even if it fails, as Zephyr has freed the directory by then and would free it twice.
        _isOpen = false;

        auto err = fs_closedir(&_directory);
        return ErrorConverter::Convert(err);
    }

private:
    String _path;
    struct fs_dir_t _directory = {};
    bool _isOpen = false;

    ReturnCode Open()
    {
        if(_isOpen)
        {
            return ReturnCode::Success;
        }

        FilePath path;
        auto rc = path.Set(_path);
        CHECK_RETURN_CODE(rc);

        // A close that failed leaves it looking open to Zephyr.
        fs_dir_t_init(&_directory);

        auto err = fs_opendir(&_directory, path.GetData());
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _isOpen = true;

        return ReturnCode::Success;
    }
};

}
