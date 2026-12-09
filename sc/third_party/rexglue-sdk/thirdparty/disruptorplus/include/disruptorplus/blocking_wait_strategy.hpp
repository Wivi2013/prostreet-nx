#ifndef DISRUPTORPLUS_BLOCKING_WAIT_STRATEGY_HPP_INCLUDED
#define DISRUPTORPLUS_BLOCKING_WAIT_STRATEGY_HPP_INCLUDED

#include "sequence.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <mutex>

namespace disruptorplus
{
     












    class blocking_wait_strategy
    {
    public:
    
         




        blocking_wait_strategy()
        {}
        
         





















        sequence_t wait_until_published(
            sequence_t sequence,
            size_t count,
            const std::atomic<sequence_t>* const sequences[])
        {
            assert(count > 0);
            sequence_t result;
            {
                std::unique_lock<std::mutex> lock(m_mutex);
                m_cv.wait(lock, [&]() -> bool {
                    result = minimum_sequence_after(sequence, count, sequences);
                    return difference(result, sequence) >= 0;
                    });
            }
            return result;
        }
        
         





























        template<typename Rep, typename Period>
        sequence_t wait_until_published(
            sequence_t sequence,
            size_t count,
            const std::atomic<sequence_t>* const sequences[],
            const std::chrono::duration<Rep, Period>& timeout)
        {
            assert(count > 0);
            sequence_t result;
            {
                std::unique_lock<std::mutex> lock(m_mutex);
                m_cv.wait_for(
                    lock,
                    [&]() -> bool {
                        result = minimum_sequence_after(sequence, count, sequences);
                        return difference(result, sequence) >= 0;
                    },
                    timeout);
            }
            return result;
        }

         






























        template<typename Clock, typename Duration>
        sequence_t wait_until_published(
            sequence_t sequence,
            size_t count,
            const std::atomic<sequence_t>* const sequences[],
            const std::chrono::time_point<Clock, Duration>& timeoutTime)
        {
            assert(count > 0);
            sequence_t result;
            {
                std::unique_lock<std::mutex> lock(m_mutex);
                m_cv.wait_until(
                    lock,
                    [&]() -> bool {
                        result = minimum_sequence_after(sequence, count, sequences);
                        return difference(result, sequence) >= 0;
                    },
                    timeoutTime);
            }
            return result;
        }

         




        void signal_all_when_blocking()
        {
             


            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.notify_all();
        }
        
    private:
    
        std::mutex m_mutex;
        std::condition_variable m_cv;
    
    };
}

#endif
