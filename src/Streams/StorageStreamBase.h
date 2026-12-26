#pragma once

#include <utility>
#include "Debug.h"
#include "FileSystem.h"
#include "FilePath.h"
#include "CoreString.h"
#include "FileMode.h"
#include "FileAccess.h"
#include "Flags.h"

namespace ZCore
{

class StorageStreamBase
{
public:
    StorageStreamBase(const StorageStreamBase&) = delete;
    StorageStreamBase& operator=(const StorageStreamBase&) = delete;
    StorageStreamBase(StorageStreamBase&&) = delete;
    StorageStreamBase& operator=(StorageStreamBase&&) = delete;

    // A failure is only reported in the debug output, so call Close first where it matters.
    virtual ~StorageStreamBase()
    {
        Debug::WriteIfError(Close());
    }

    // Fails if a write or a flush did, as what was written since the last flush may be lost. A file that's been closed
    // can be read again, but writing it takes another stream.
    ReturnCode Close()
    {
        auto error = std::exchange(_writeError, ReturnCode::Success);
        auto rc = CloseFile();

        return error == ReturnCode::Success ? rc : error;
    }

    ReturnCode Delete()
    {
        auto rc = CloseFile();
        CHECK_RETURN_CODE(rc);

        _writeError = ReturnCode::Success;

        return FileSystem::Delete(_path);
    }

protected:
    // The path isn't copied, so its characters have to outlast the stream.
    StorageStreamBase(String path, FileMode mode) : _path(path), _mode(mode)
    {
        Initialize();
    }

    fs_file_t* GetFile()
    {
        return &_file;
    }

    ReturnCode Open(FileAccess access)
    {
        if(IsOpen())
        {
            return ReturnCode::Success;
        }

        // It would write over the start of the file.
        if(_wasOpened && Flags::HasFlag(access, FileAccess::Write))
        {
            return ReturnCode::InvalidState;
        }

        if(_mode == FileMode::Create && !_wasOpened)
        {
            auto rc = Delete();
            CHECK_RETURN_CODE(rc);
        }

        FilePath path;
        auto rc = path.Set(_path);
        CHECK_RETURN_CODE(rc);

        // A close that failed can leave the file neither open nor ready to be opened.
        Initialize();

        fs_mode_t mode = 0;

        // Reading a file that doesn't exist fails, rather than leaving an empty one behind.
        if(_mode == FileMode::Create || Flags::HasFlag(access, FileAccess::Write))
        {
            mode |= FS_O_CREATE;
        }

        if(Flags::HasFlag(access, FileAccess::Read))
        {
            mode |= FS_O_READ;
        }

        if(Flags::HasFlag(access, FileAccess::Write))
        {
            mode |= FS_O_WRITE;
        }
        
        auto err = fs_open(&_file, path.GetData(), mode);
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _wasOpened = true;

        return ReturnCode::Success;
    }

    // The first one, which says the most, is kept until the file is closed.
    void KeepWriteError(ReturnCode error)
    {
        _writeError = _writeError == ReturnCode::Success ? error : _writeError;
    }

    ReturnCode GetWriteError() const
    {
        return _writeError;
    }

    bool IsOpen()
    {
        return _file.filep != nullptr;
    }

private:
    String _path;
    FileMode _mode;
    fs_file_t _file;
    bool _wasOpened = false;
    ReturnCode _writeError = ReturnCode::Success;

    ReturnCode CloseFile()
    {
        if(!IsOpen())
        {
            return ReturnCode::Success;
        }

        auto err = fs_close(&_file);
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        Initialize();

        return ReturnCode::Success;
    }

    void Initialize()
    {
	    fs_file_t_init(&_file);
    }
};

}
