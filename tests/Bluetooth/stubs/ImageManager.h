#pragma once

// What ZCore uses of an app's own.
class ImageManager
{
public:
    static inline bool IsRunning = false;

    static bool IsUpdating()
    {
        return IsRunning;
    }
};
