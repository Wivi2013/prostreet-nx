#ifndef DISRUPTORPLUS_SPIN_WAIT_HPP_INCLUDED
#define DISRUPTORPLUS_SPIN_WAIT_HPP_INCLUDED

#include <thread>

#if defined(_M_IX86) || defined(_M_AMD64) || defined(__i386__) || defined(__amd64__)
# define DISRUPTORPLUS_ARCH_X86
# include <immintrin.h>
#endif

#if defined(_M_ARM) || defined(_M_ARM64) || defined(__arm__) || defined(__aarch64__)
# define DISRUPTORPLUS_ARCH_ARM
# ifdef _MSC_VER
#  include <intrin.h>
# endif
#endif

namespace disruptorplus
{
     























    class spin_wait
    {
    public:
    
        spin_wait()
        {
            reset();
        }
        
         

        void reset()
        {
            m_value = std::thread::hardware_concurrency() > 1 ? 0 : 10;
        }
        
         



        void spin_once()
        {
             



            if (next_spin_will_yield())
            {
                uint32_t count = m_value - 10;
                if (count % 20 == 19)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
                else
                {
                    std::this_thread::yield();
                }
            }
            else
            {
                uint32_t count = 4 << m_value;
                while (count-- != 0)
                {
                    yield_processor();
                }
            }
            m_value = (m_value == 0xFFFFFFFF) ? 10 : m_value + 1;
        }
        
         









        bool next_spin_will_yield() const
        {
            return m_value >= 10;
        }
    
    private:

         





        static void yield_processor()
        {
             
#if defined(DISRUPTORPLUS_ARCH_X86)
            _mm_pause();
#elif defined(DISRUPTORPLUS_ARCH_ARM)
# if defined(_MSC_VER)
            __yield();
# else
            __asm__ volatile("yield" ::: "memory");
# endif
#endif
        }
    
        uint32_t m_value;
    
    };
}

#endif
