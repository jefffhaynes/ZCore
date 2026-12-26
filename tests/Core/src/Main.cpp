#include <limits>
#include <zephyr/ztest.h>
#include "Averager.h"
#include "CoreMath.h"
#include "FixedAverager.h"
#include "OneEuroFilter.h"
#include "PidController.h"
#include "Span2D.h"
#include "Units/Angle.h"
#include "RunTimeAssert.h"

using namespace ZCore;

namespace
{
    constexpr auto Infinity = std::numeric_limits<float>::infinity();
}

ZTEST_SUITE(core, NULL, NULL, NULL, NULL, NULL);

// The tests in src/Testing are static_asserts, so they've passed if this builds.
ZTEST(core, test_static_asserts_compiled)
{
}

ZTEST(core, test_static_asserts_hold_at_run_time)
{
    zassert_true(RunTimeAssert::CheckAll());
}

// Here rather than in src/Testing, as taking infinity from itself isn't a constant expression.
ZTEST(core, test_infinity_doesnt_stay_in_a_filter)
{
    zassert_true(!CoreMath::IsFinite(Infinity) && !CoreMath::IsFinite(-Infinity));
    zassert_false(CoreMath::IsFinite(Angle::FromRadians(Infinity)));

    Averager<float> averager;
    averager.Update(1, TimeSpan::Zero());
    zassert_equal(averager.Update(Infinity, TimeSpan::FromSeconds(1)), Infinity);
    zassert_equal(averager.Update(1, TimeSpan::FromSeconds(2)), 1);

    FixedAverager<> fixed;
    fixed.Update(1);
    zassert_equal(fixed.Update(-Infinity), -Infinity);
    zassert_equal(fixed.Update(1), 1);

    OneEuroFilter<float> filter;
    filter.Update(1, TimeSpan::Zero());
    zassert_equal(filter.Update(Infinity, TimeSpan::FromSeconds(1)), Infinity);
    zassert_equal(filter.Update(1, TimeSpan::FromSeconds(2)), 1);

    PidController controller(0, 1, 0, 0);
    controller.Update(Infinity, TimeSpan::FromSeconds(1));
    controller.Update(0, TimeSpan::FromSeconds(2));
    zassert_equal(controller.Update(-1, TimeSpan::FromSeconds(3)), 1);
}

ZTEST(core, test_rows_move_down_within_an_image)
{
    int pixels[] = { 1, 2,  3, 4,  5, 6,  0, 0 };
    const int expected[] = { 1, 2,  1, 2,  3, 4,  5, 6 };
    auto image = Span2D<int>(pixels, 2, 4);

    zassert_equal(image.Slice(0, 0, 2, 3).CopyTo(image.Slice(0, 1, 2, 3)), ReturnCode::Success);
    zassert_true(Span<int>(pixels).SequenceEquals(expected));
}

ZTEST(core, test_rows_move_up_within_an_image)
{
    int pixels[] = { 0, 0,  1, 2,  3, 4,  5, 6 };
    const int expected[] = { 1, 2,  3, 4,  5, 6,  5, 6 };
    auto image = Span2D<int>(pixels, 2, 4);

    zassert_equal(image.Slice(0, 1, 2, 3).CopyTo(image.Slice(0, 0, 2, 3)), ReturnCode::Success);
    zassert_true(Span<int>(pixels).SequenceEquals(expected));
}
