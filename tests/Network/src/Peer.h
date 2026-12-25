#pragma once

#include <functional>
#include "ReturnCode.h"
#include "Thread.h"

// The other end of a test's connection, in a thread of its own. There's one at a time. A failed zassert
// ends a test only from the test's own thread, so the work returns what the test is to check.
class Peer
{
public:
    explicit Peer(std::function<ReturnCode()> work) : _work(work)
    {
        _thread.Start(this);
    }

    ~Peer()
    {
        Join();
    }

    // What the work came to, once it has finished.
    ReturnCode Join()
    {
        _thread.Join();
        return _result;
    }

private:
    static constexpr uint32_t StackLength = 32768;

    static ReturnCode Run(Peer* peer)
    {
        peer->_result = peer->_work();
        return peer->_result;
    }

    static inline Thread<StackLength, Peer*> _thread{ Run };

    std::function<ReturnCode()> _work;
    ReturnCode _result = ReturnCode::Success;
};
