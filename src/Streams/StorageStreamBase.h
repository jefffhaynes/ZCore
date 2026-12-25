#pragma once

#include "Debug.h"
#include "FileSystem.h"
#include "FilePath.h"
#include "CoreString.h"
#include "FileMode.h"
#include "FileAccess.h"
#include "Flags.h"

class StorageStreamBase
{
public:
    // Closing can be what writes the last of the file. A failure is only reported in the debug output, so call
    // Close first where it matters.
    virtual ~StorageStreamBase()
    {
        Debug::WriteIfError(Close());
    }

    ReturnCode Close()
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

    ReturnCode Delete()
    {
        auto rc = Close();
        CHECK_RETURN_CODE(rc);

        return FileSystem::Delete(_path);
    }

protected:
    // The path is kept as a view, not copied, so its characters have to outlast the stream.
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

        if(_mode == FileMode::Create)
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
        return ErrorConverter::Convert(err);
    }

    bool IsOpen()
    {
        return _file.filep != nullptr;
    }

private:
    String _path;
    FileMode _mode;
    fs_file_t _file;
    
    void Initialize()
    {
	    fs_file_t_init(&_file);
    }
};
