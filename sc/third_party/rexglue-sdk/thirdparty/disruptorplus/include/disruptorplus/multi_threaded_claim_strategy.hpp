#ifndef DISRUPTORPLUS_MULTI_THREADED_CLAIM_STRATEGY_HPP_INCLUDED
#define DISRUPTORPLUS_MULTI_THREADED_CLAIM_STRATEGY_HPP_INCLUDED

#include "config.hpp"
#include "sequence_barrier.hpp"
#include "sequence_barrier_group.hpp"
#include "sequence_range.hpp"

#include <atomic>
#include <chrono>
#include <memory>

namespace disruptorplus
{
     






























    template<typename WaitStrategy>
    class multi_threaded_claim_strategy
    {
    public:
    
         









        multi_threaded_claim_strategy(
            size_t bufferSize,
            WaitStrategy& waitStrategy)
            : m_indexMask(bufferSize - 1)
            , m_bufferSize(bufferSize)
            , m_waitStrategy(waitStrategy)
            , m_claimBarrier(waitStrategy)
            , m_published(new std::atomic<sequence_t>[bufferSize])
            , m_nextClaimable(0)
        {
             
            assert(m_bufferSize > 0 && (m_bufferSize & (m_bufferSize - 1)) == 0);
            
             

            for (sequence_t i = 0; i < bufferSize; ++i)
            {
                m_published[i].store(static_cast<sequence_t>(i - bufferSize), std::memory_order_relaxed);
            }
        }
        
         



        size_t buffer_size() const { return m_bufferSize; }
        
         


















        void add_claim_barrier(sequence_barrier<WaitStrategy>& barrier)
        {
            m_claimBarrier.add(barrier);
        }
        
         



















        void add_claim_barrier(sequence_barrier_group<WaitStrategy>& barrier)
        {
            m_claimBarrier.add(barrier);
        }
        
         









        sequence_t claim_one()
        {
            sequence_t sequence = m_nextClaimable.fetch_add(1, std::memory_order_relaxed);
            m_claimBarrier.wait_until_published(
                static_cast<sequence_t>(sequence - m_bufferSize));
            return sequence;
        }
        
         














        sequence_range claim(size_t count)
        {
            count = std::min(count, m_bufferSize);
            sequence_t sequence = m_nextClaimable.fetch_add(count, std::memory_order_relaxed);
            sequence_range range(sequence, count);
            m_claimBarrier.wait_until_published(
                static_cast<sequence_t>(range.last() - m_bufferSize));
            return range;
        }
        
         


















        bool try_claim(size_t count, sequence_range& range)
        {
            sequence_t published =
                static_cast<sequence_t>(m_claimBarrier.last_published() + m_bufferSize);
            
            sequence_t sequence = m_nextClaimable.load(std::memory_order_relaxed);
            do
            {
                sequence_diff_t diff = difference(published, sequence);
                if (diff < 0)
                {
                    return false;
                }
                count = std::min(count, static_cast<size_t>(diff + 1));
            } while (!m_nextClaimable.compare_exchange_weak(
                sequence,
                static_cast<sequence_t>(sequence + count),
                std::memory_order_relaxed,
                std::memory_order_relaxed));
                
            range = sequence_range(sequence, count);
            return true;
        }
        
         

























        template<class Rep, class Period>
        bool try_claim_for(
            size_t count,
            sequence_range& range,
            const std::chrono::duration<Rep, Period>& timeout)
        {
            return try_claim_until(
                count,
                range,
                std::chrono::high_resolution_clock::now() + timeout);
        }
        
         


























        template<class Clock, class Duration>
        bool try_claim_until(
            size_t count,
            sequence_range& range,
            const std::chrono::time_point<Clock, Duration>& timeoutTime)
        {
            sequence_t published =
                static_cast<sequence_t>(m_claimBarrier.last_published() + m_bufferSize);
            
            sequence_t sequence = m_nextClaimable.load(std::memory_order_relaxed);
            size_t reducedCount;
            do
            {
                sequence_diff_t diff = difference(published, sequence);
                if (diff < 0)
                {
                    published = static_cast<sequence_t>(
                        m_claimBarrier.wait_until_published(
                            static_cast<sequence_t>(sequence - m_bufferSize),
                            timeoutTime) + m_bufferSize);
                    diff = difference(published, sequence);
                    if (diff < 0)
                    {
                         
                        return false;
                    }
                }
                reducedCount = std::min(count, static_cast<size_t>(diff + 1));
            } while (!m_nextClaimable.compare_exchange_weak(
                sequence,
                static_cast<sequence_t>(sequence + reducedCount),
                std::memory_order_relaxed,
                std::memory_order_relaxed));
                
            range = sequence_range(sequence, reducedCount);
            
            return true;
        }
        
         



























        void publish(sequence_t sequence)
        {
            set_published(sequence);
            m_waitStrategy.signal_all_when_blocking();
        }
        
         



















        void publish(const sequence_range& range)
        {
            for (size_t i = 0, j = range.size(); i < j; ++i)
            {
                set_published(range[i]);
            }
            m_waitStrategy.signal_all_when_blocking();
        }
        
         











        sequence_t last_published_after(sequence_t lastKnownPublished) const
        {
            sequence_t seq = lastKnownPublished + 1;
            while (is_published(seq))
            {
                lastKnownPublished = seq;
                ++seq;
            }
            return lastKnownPublished;
        }
        
         




















        sequence_t wait_until_published(
            sequence_t sequence,
            sequence_t lastKnownPublished) const
        {
            assert(difference(sequence, lastKnownPublished) > 0);
            
            for (sequence_t seq = lastKnownPublished + 1;
                 difference(seq, sequence) <= 0;
                 ++seq)
            {
                if (!is_published(seq))
                {
                    const std::atomic<sequence_t>* const sequences[1] =
                        { &m_published[seq & m_indexMask] };
                    m_waitStrategy.wait_until_published(seq, 1, sequences);
                }
            }
            return last_published_after(sequence);
        }
        
         





















        template<typename Rep, typename Period>
        sequence_t wait_until_published(
            sequence_t sequence,
            sequence_t lastKnownPublished,
            const std::chrono::duration<Rep, Period>& timeout) const
        {
            return wait_until_published(
                sequence,
                lastKnownPublished,
                std::chrono::high_resolution_clock::now() + timeout);
        }
        
         






















        template<typename Clock, typename Duration>
        sequence_t wait_until_published(
            sequence_t sequence,
            sequence_t lastKnownPublished,
            const std::chrono::time_point<Clock, Duration>& timeoutTime) const
        {
            assert(difference(sequence, lastKnownPublished) > 0);
            
            for (sequence_t seq = lastKnownPublished + 1;
                 difference(seq, sequence) <= 0;
                 ++seq)
            {
                if (!is_published(seq))
                {
                    const std::atomic<sequence_t>* const sequences[1] =
                        { &m_published[seq & m_indexMask] };
                    sequence_t result =
                        m_waitStrategy.wait_until_published(seq, 1, sequences, timeoutTime);
                    if (difference(result, seq) < 0)
                    {
                         
                        return seq - 1;
                    }
                }
            }
            return last_published_after(sequence);
        }
        
    private:
    
        bool is_published(sequence_t sequence) const
        {
            return m_published[sequence & m_indexMask].load(std::memory_order_acquire) == sequence;
        }
        
        void set_published(sequence_t sequence)
        {
            auto& entry = m_published[sequence & m_indexMask];
            assert(entry.load(std::memory_order_relaxed) == static_cast<sequence_t>(sequence - m_bufferSize));
            entry.store(sequence, std::memory_order_release);
        }
    
        const sequence_t m_indexMask;
        const size_t m_bufferSize;
        
        WaitStrategy& m_waitStrategy;
        
        sequence_barrier_group<WaitStrategy> m_claimBarrier;
        
        const std::unique_ptr<std::atomic<sequence_t>[]> m_published;

         


        uint8_t m_pad0[CacheLineSize - sizeof(sequence_t)];
        std::atomic<sequence_t> m_nextClaimable;
        uint8_t m_pad1[CacheLineSize - sizeof(sequence_t)];
        
    };
}

#endif
