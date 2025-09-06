
#include"LogCommon.hpp"
#include"Logger.hpp"

#include"webserver.hpp"
#include "webconfig.hpp"

#include<string>
using namespace std;

int main(int argc, char *argv[])
{
    tulun::Logger::SetLogLevel(tulun::LOG_LEVEL::TRACE);
    //需要修改的数据库信息,登录名,密码,库名
    std::string user = "root";
    std::string passwd = "123456";
    std::string databasename = "yourdb";

    //命令行解析
    tulun::Config config;
    config.parse_arg(argc, argv);


    tulun::WebServer server;

    LOG_TRACE<<"call server.init";
    LOG_INFO<<" init : "<<"Port: "<<config.PORT<<" \nuser: "<<user<< " \npasswd: "<<passwd
                        <<"\ndatabasename: "<<databasename<< "\nLOGWrite: "<<config.LOGWrite
                        <<"\nOPT_LINGER: "<<config.OPT_LINGER<<"\nTRIGMode: "<<config.TRIGMode
                        <<"\nsql_num: "<<config.sql_num<<"\nthread_num: "<<config.thread_num
                        <<"\nclose_log : "<<config.close_log<<"\nactor_model: "<<config.actor_model;

    server.init(config.PORT, user, passwd, databasename, config.LOGWrite, 
                config.OPT_LINGER, config.TRIGMode,  config.sql_num,  config.thread_num, 
                config.close_log, config.actor_model);
    

    
    //日志
    server.log_write();
   
    //数据库
    server.sql_pool();
    LOG_TRACE<<"call sever.sql_pool  finish";
    //线程池
    server.thread_pool();

    //触发模式
    server.trig_mode();

    //监听
    server.eventListen();

    //运行
    server.eventLoop();

    return 0;
}