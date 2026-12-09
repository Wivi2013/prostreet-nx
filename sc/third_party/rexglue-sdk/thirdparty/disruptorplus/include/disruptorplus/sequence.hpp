#ifndef DISRUPTORPLUS_SEQUENCE_HPP_INCLUDED
#define DISRUPTORPLUS_SEQUENCE_HPP_INCLUDED

#include <atomic>
#include <algorithm>
#include <cstdint>
#include <cassert>

 











 


namespace disruptorplus
{
     






    typedef uint64_t sequence_t;
    
     



    typedef int64_t sequence_diff_t;

     












    inline sequence_diff_t difference(sequence_t a, sequence_t b)
    {
        return static_cast<sequence_diff_t>(a - b);
    }
    
     























    inline sequence_t minimum_sequence(
        size_t count,
        const std::atomic<sequence_t>* const sequences[])
    {
        assert(count > 0);
        sequence_t minimum = sequences[0]->load(std::memory_order_acquire);
        for (size_t i = 1; i < count; ++i)
        {
            sequence_t seq = sequences[i]->load(std::memory_order_acquire);
            if (difference(seq, minimum) < 0)
            {
                minimum = seq;
            }
        }
        return minimum;
    }
    
     























    inline sequence_t minimum_sequence_after(
        sequence_t minimum,
        size_t count,
        const std::atomic<sequence_t>* const sequences[])
    {
        assert(count > 0);
        sequence_diff_t minDelta = difference(sequences[0]->load(std::memory_order_acquire), minimum);
        for (size_t i = 1; i < count && minDelta >= 0; ++i)
        {
            sequence_t seq = sequences[i]->load(std::memory_order_acquire);
            minDelta = std::min(minDelta, difference(seq, minimum));
        }
        return static_cast<sequence_t>(minDelta + minimum);
    }
}

#endif
