#pragma once

#include <zephyr/net/net_pkt.h>
#include "NetworkInterface.h"

using namespace ZCore;

// Leaves the stack no buffers to send from.
class BufferShortage
{
public:
    BufferShortage() : _packet(net_pkt_alloc_on_iface(NetworkInterface::GetDefault().GetInterface(), K_NO_WAIT))
    {
        while(_packet != nullptr && net_pkt_alloc_buffer_raw(_packet, 1, K_NO_WAIT) == 0)
        {
        }
    }

    ~BufferShortage()
    {
        End();
    }

    void End()
    {
        if(_packet != nullptr)
        {
            net_pkt_unref(_packet);
            _packet = nullptr;
        }
    }

private:
    struct net_pkt* _packet;
};
