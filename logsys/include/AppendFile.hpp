
// C API
#include <stdio.h>
// C++ stl
#include <string>
#include<memory>
using namespace std;
#ifndef APPENDFILE_HPP
#define APPENDFILE_HPP

namespace tulun
{
    class AppendFile
    {
    private:
        static const size_t FILE_BUFF_SIZE = 128 * 1024; // 128k;//静态常量，定义缓冲区大小128K
        std::unique_ptr<char[]> buffer_;//智能指针，指向动态分配的字符数组作为内存缓冲区 
        FILE *fp_;//文件指针用于操作底层文件
        size_t writenBytes_;//记录已写入的总字节数
        size_t write(const char *msg, const size_t len);//将数据从缓冲区写入文件
    public:
        AppendFile(const std::string &filename);//接受一个文件名（filename），用于初始文件操作（如打开文件，准备写入）
        ~AppendFile();
        void append(const std::string &msg);//接受字符串msg,将其追加到缓冲区（或文件）
        void append(const char *msg, const size_t len);//接收字符指针msg和长度len,按指定长度追加数据（更灵活，避免字符串需以\0)
        void flush();//强制将缓冲区中的数据写入磁盘（类似fflush),确保数据不丢失（即使缓冲区未满）
        size_t getWriteBytes() const;//即当前已写入的总字节总数
    };
}

#endif