#pragma once

// Every app has its own, with this much for ZCore.
class ImageManager
{
public:
    static inline bool IsRunning = false;

    static bool IsUpdating()
    {
        return IsRunning;
    }
};
