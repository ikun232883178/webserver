
#include"log.hpp"

int main()
{
    tulun::Log *plog = tulun::Log::get_instance();
    plog->init("yhping",0,8192,50000,500);

    for(int i = 0;i<100;++i)
    {
        LOG_DEBUG("main for :%d \n",i);
    }
    fprintf(stderr,"13 \n");
    return 0;
}