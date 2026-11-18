#ifndef SDR_READ_GUARD_H
#define SDR_READ_GUARD_H

/**
 * @file sdr_read_guard.hpp
 * GL-0182: a pure error budget for the stream read loop.
 *
 * A stream that returns no samples for a whole budget window is
 * declared lost - a dead device otherwise spins the loop at full CPU
 * while it holds m_lock, which is the hang this class exists to end.
 * A return that delivers samples resets the window. Kept pure (the
 * caller injects the time) so the test drives it with a fake clock.
 */

#include <cstdint>

class CSDRReadGuard
{
    public:

        /// budget_usec defaults to 2 s of consecutive sample-free
        /// returns before note() declares the stream lost.
        explicit CSDRReadGuard (const int64_t budget_usec = 2000000)
            : m_budget_usec(budget_usec) {}

        /// One call per read attempt. samples > 0 resets the budget;
        /// samples <= 0 starts or fills it. Returns false once the
        /// budget is spent - the caller must abort the frame.
        bool note (const int samples, const int64_t now_usec)
        {
            if (samples > 0)
            {
                m_first_bad_usec = -1;
                return true;
            }
            if (m_first_bad_usec < 0)
            {
                m_first_bad_usec = now_usec;
                return true;
            }
            return (now_usec - m_first_bad_usec) < m_budget_usec;
        }

    private:

        const int64_t m_budget_usec;
        int64_t m_first_bad_usec = -1;
};

#endif
