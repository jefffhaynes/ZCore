#pragma once

#include "Queue.h"
#include "Array.h"

namespace QueueTests
{
    // check initial state
    static_assert([] {
        Array<int, 11> buffer;
        Queue<int> queue(buffer);
        
        if(queue.GetCount() != 0)
        {
            return false;
        }

        if(!queue.IsEmpty())
        {
            return false;
        }

        if(queue.IsFull())
        {
            return false;
        }

        return true;
    }());

    static_assert([] {
        Array<int, 11> buffer;
        Queue<int> queue(buffer);
        
        return constexpr_for<0, 10, 1>([&](auto round)
        {
            int items[6] = {0, 1, 2, 3, 4, 5};
            auto rc = queue.Enqueue(items);
            
            if(rc != ReturnCode::Success)
            {
                return false;
            }

            if (queue.GetCount() != 6)
            {
                return false;
            }
            
            int result[6] = {0};
            rc = queue.Dequeue(result);
            
            if(rc != ReturnCode::Success)
            {
                return false;
            }
            
            for(int32_t i = 0; i < 6; i++)
            {
                if(result[i] != i)
                {
                    return false;
                }
            }
        
            return true;
        });
    }());

    // peek at and discard items, including ones that wrap around the end of the buffer
    static_assert([] {
        Array<int, 4> buffer;
        Queue<int> queue(buffer);

        return queue.Peek().IsEmpty()
            && queue.Discard(1) == ReturnCode::InvalidLength
            && queue.Discard(0) == ReturnCode::Success;
    }());

    static_assert([] {
        Array<int, 4> buffer;
        Queue<int> queue(buffer);

        if(queue.Enqueue(Array<int, 3>{1, 2, 3}) != ReturnCode::Success
            || !queue.Peek().SequenceEquals(Array<int, 3>{1, 2, 3})
            || queue.GetCount() != 3)
        {
            return false;
        }

        if(queue.Discard(2) != ReturnCode::Success || !queue.Peek().SequenceEquals(Array<int, 1>{3}))
        {
            return false;
        }

        // 3 and 4 are at the end of the buffer, and 5 and 6 at the start.
        if(queue.Enqueue(Array<int, 3>{4, 5, 6}) != ReturnCode::Success
            || !queue.Peek().SequenceEquals(Array<int, 2>{3, 4}))
        {
            return false;
        }

        // Up to the end of the buffer exactly.
        if(queue.Discard(2) != ReturnCode::Success || !queue.Peek().SequenceEquals(Array<int, 2>{5, 6}))
        {
            return false;
        }

        return queue.Discard(3) == ReturnCode::InvalidLength
            && queue.Discard(2) == ReturnCode::Success
            && queue.IsEmpty()
            && queue.Peek().IsEmpty();
    }());

    static_assert([] {
        Array<int, 4> buffer;
        Queue<int> queue(buffer);
        Array<int, 2> rest;

        // Discarding past the end of the buffer leaves the queue at the right item.
        return queue.Enqueue(Array<int, 3>{1, 2, 3}) == ReturnCode::Success
            && queue.Discard(3) == ReturnCode::Success
            && queue.Enqueue(Array<int, 4>{4, 5, 6, 7}) == ReturnCode::Success
            && queue.Discard(2) == ReturnCode::Success
            && queue.Dequeue(rest) == ReturnCode::Success
            && rest.SequenceEquals(Array<int, 2>{6, 7});
    }());

    // the room left goes down as items are queued and back up as they leave
    static_assert([] {
        Array<int, 4> buffer;
        Queue<int> queue(buffer);

        return queue.GetRoom() == 4
            && queue.Enqueue(Array<int, 3>{1, 2, 3}) == ReturnCode::Success
            && queue.GetRoom() == 1
            && queue.Discard(2) == ReturnCode::Success
            && queue.GetRoom() == 3
            && queue.Enqueue(Array<int, 3>{4, 5, 6}) == ReturnCode::Success
            && queue.GetRoom() == 0
            && queue.IsFull();
    }());
}