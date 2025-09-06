

// C++ STL;
#include <string>
//using namespace std;
// C API
#include<stdint.h>

#ifndef TIMESTAMP_HPP
#define TIMESTAMP_HPP

namespace tulun
{
    class Timestamp
    {
    private:
        uint64_t micr_;
    public:
        Timestamp();
        Timestamp(uint64_t m);
        ~Timestamp();
        void swap(Timestamp &other);
        std::string toString() const;
        // 123456543.3454;
        std::string toFormattedString(bool showmicro = true) const;
        // 2024/07/01 08:20:20.34567Z
        std::string toFormattedFile() const;
        // 20240701082020
        bool valid() const;
        uint64_t getMicro() const;
        uint64_t getSecond() const;
        const Timestamp &now();
        operator uint64_t() const;
    public:
        static Timestamp Now();
        static Timestamp Invalid();
        static const int kMinPerSec = 1000 * 1000;
    };

    inline time_t diffSecond(const Timestamp &a,const Timestamp &b)
    {
        return a.getSecond() - b.getSecond();
    }
    inline time_t diffMicro(const Timestamp &a, const Timestamp &b)
    {
        return a.getMicro() - b.getMicro();
    }
    inline Timestamp addTime(const Timestamp &timestamp,double seconds)
    {
        int64_t delta = static_cast<int64_t>(Timestamp::kMinPerSec * seconds);
        return Timestamp(timestamp.getMicro() + delta);
    }

}
#endif 