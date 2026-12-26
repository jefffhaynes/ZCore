#pragma once

#include <functional>
#include "ReturnCode.h"
#include "Thread.h"

using namespace ZCore;

// The other end of a test's connection. A failed zassert ends a test only from the test's own thread, so the work
// returns what the test is to check.
class Peer
{
public:
    explicit Peer(std::function<ReturnCode()> work) : _work(work), _started(_thread.Start(this))
    {
    }

    ~Peer()
    {
        // A test that minds how the work went has asked already.
        (void) Join();
    }

    // InvalidState if the Peer before is still at its own work.
    ReturnCode Join()
    {
        return _started == ReturnCode::Success ? _thread.Join() : _started;
    }

private:
    static constexpr uint32_t StackLength = 32768;

    static ReturnCode Run(Peer* peer)
    {
        return peer->_work();
    }

    static inline Thread<StackLength, Peer*> _thread{ Run };

    // The work first: its thread may run before the constructor returns.
    std::function<ReturnCode()> _work;
    ReturnCode _started;
};
