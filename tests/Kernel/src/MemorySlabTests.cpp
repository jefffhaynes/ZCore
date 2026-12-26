#include <zephyr/ztest.h>
#include "MemorySlab.h"

using namespace ZCore;

ZTEST_SUITE(memory_slab, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(memory_slab, test_gives_each_block_aligned_for_a_pointer)
{
    static MemorySlab<16, 3> slab;
    void* block;

    for(int i = 0; i < 3; i++)
    {
        zassert_ok(k_mem_slab_alloc(slab.GetSlab(), &block, K_NO_WAIT));
        zassert_true(IS_PTR_ALIGNED(block, void*));
    }

    void* extra;
    zassert_not_ok(k_mem_slab_alloc(slab.GetSlab(), &extra, K_NO_WAIT));

    slab.Free(block);
    zassert_ok(k_mem_slab_alloc(slab.GetSlab(), &extra, K_NO_WAIT));
    zassert_equal_ptr(extra, block);
}
