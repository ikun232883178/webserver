

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include <strings.h>
#include <getopt.h>
#include <unistd.h>
#include <signal.h>
#include <sys/socket.h>

#include"Logger.hpp"


extern int Socket(const char *host, int clientPort);

// values 数值
volatile int timerexpired = 0; // 定时器期满
int speed = 0;                 // 速度
int failed = 0;                // 失败
int bytes = 0;                 // 字节数

int http10 = 1; // 0 http/0.9 ; 1 http/1.0 ;  2http/1.1
//  Allow: GET, HEAD, OPTIONS, TRACE
//  允许   获取、头部、选项、追踪允许
#define METHOD_GET 0
#define METHOD_HEAD 1
#define METHOD_OPTIONS 2
#define METHOD_TRACE 3
#define PROGRAM_VERSION "1.5" // 程序版本
#define MAXHOSTNAMELEN 128
// globals 全局变量
int method = METHOD_GET;   // 方法;
int clients = 1;           // 客户
int force = 0;             // 强行
int force_reload = 0;      // 强制重新加载
int proxyport = 80;        // 代理端口
char *proxyhost = nullptr; // 代理主机
int benchtime = 30;        // 工作时间

// internal 机构内部
int mypipe[2]; //  管道
char host[MAXHOSTNAMELEN];
#define REQUEST_SIZE (1024 * 2) // 请求大小
char request[REQUEST_SIZE];

static const struct option long_options[] = // option 选项
    {
        {"force", no_argument, &force, 1}, // 无参数
        {"reload", no_argument, &force_reload, 1},
        {"time", required_argument, NULL, 't'}, //
        {"help", no_argument, NULL, '?'},
        {"http09", no_argument, NULL, '9'},
        {"http10", no_argument, NULL, '1'},
        {"http11", no_argument, NULL, '2'},
        {"get", no_argument, &method, METHOD_GET},
        {"head", no_argument, &method, METHOD_HEAD},
        {"options", no_argument, &method, METHOD_OPTIONS},
        {"trace", no_argument, &method, METHOD_TRACE},
        {"version", no_argument, NULL, 'V'},
        {"proxy", required_argument, NULL, 'p'}, // 必需参数
        {"clients", required_argument, NULL, 'c'},
        {NULL, 0, NULL, 0}};

static void benchcore(const char *host, const int port, const char *request);
static int bench();
// 生成请求
static void build_request(const char *url);

static void alarm_handler(int signal)
{
    timerexpired = signal;
}

static void usage(void)
{
    fprintf(stderr,
            "webbench [option]... URL\n"
            "  -f|--force               不要等待服务器的回复.\n"           //  Don't wait for reply from server 不要等待服务器的回复
            "  -r|--reload              发送重新加载请求 无缓存.\n"        // Send reload request - Pragma: no-cache重新加载 发送重新加载请求 无缓存
            "  -t|--time <sec>          运行基准测试<sec>秒。默认值30 .\n" // Run benchmark for <sec> seconds. Default 30运行基准测试<sec>秒。默认值30
            "  -p|--proxy <server:port> 使用代理服务器进行请求.\n"         // Use proxy server for request使用代理服务器进行请求。
            "  -c|--clients <n>         立即运行<n>HTTP客户端。默认1  .\n" // Run <n> HTTP clients at once. Default one立即运行<n>HTTP客户端。默认一个
            "  -9|--http09              使用HTTP/0.9样式的请求.\n"         // Use HTTP/0.9 style requests使用HTTP/0.9样式的请求
            "  -1|--http10              使用HTTP/1.0协议.\n"               // Use HTTP/1.0 protocol使用HTTP/1.0协议
            "  -2|--http11              使用HTTP/1.1协议.\n"               // Use HTTP/1.1 protocol使用HTTP/1.1协议
            "  --get                    使用get请求方法.\n"                //  Use GET request method使用get请求方法
            "  --head                   使用head请求方法.\n"               // Use HEAD request method使用head请求方法
            "  --options                使用options请求方法.\n"            // Use OPTIONS request method使用options请求方法
            "  --trace                  使用trace请求方法 .\n"             // Use TRACE request method 使用trace请求方法
            "  -?|-h|--help             信息.\n"                           // This information
            "  -V|--version             显示程序版本.\n"                   // Display program version显示程序版本
    );
}

int main(int argc, char *argv[])
{
    

    int opt = 0;           // 选项
    int options_index = 0; // 选项下标
    char *tmp = nullptr;
    if (argc == 1)
    {
        usage();
        return 2;
    }
    while ((opt = getopt_long(argc, argv, "912Vfrt:p:c:?h", long_options, &options_index)) != EOF)
    {
        switch (opt)
        {
        case 0:
            break;
        case 'f':
            force = 1;
            break;
        case 'r':
            force_reload = 1;
            break;
        case '9':
            http10 = 0;
            break;
        case '1':
            http10 = 1;
            break;
        case '2':
            http10 = 2;
            break;
        case 'V':
            printf(PROGRAM_VERSION "\n");
            exit(0);
        case 't':
            benchtime = atoi(optarg);
            break;
        case 'p':
            /* proxy server parsing server:port */
            tmp = strrchr(optarg, ':');
            proxyhost = optarg;
            if (tmp == NULL)
            {
                break;
            }
            if (tmp == optarg)
            {
                fprintf(stderr, "Error in option --proxy %s: Missing hostname.\n", optarg);
                return 2;
            }
            if (tmp == optarg + strlen(optarg) - 1)
            {
                fprintf(stderr, "Error in option --proxy %s Port number is missing.\n", optarg);
                return 2;
            }
            *tmp = '\0';
            proxyport = atoi(tmp + 1);
            break;
        case ':':
        case 'h':
        case '?':
            usage();
            return 2;
            break;
        case 'c':
            clients = atoi(optarg);
            break;
        }
    }
    if (optind == argc)
    {
        fprintf(stderr, "webbench : 缺少 URL!\n"); // Missing URL
        usage();
        return 2;
    }
    if (clients == 0)
    {
        clients = 1;
    }
    if (benchtime == 0)
    {
        benchtime = 60;
    }
    fprintf(stderr, "Webbench - 简单Web基准测试 \n"); // Simple Web Benchmark
    build_request(argv[optind]);

    printf("\n 基准化分析法. \n"); // Benchmarking

    switch (method)
    {
    case METHOD_GET:
    default:
        printf("GET");
        break;
    case METHOD_OPTIONS:
        printf("OPTIONS");
        break;
    case METHOD_HEAD:
        printf("HEAD");
        break;
    case METHOD_TRACE:
        printf("TRACE");
        break;
    }
    printf(" %s", argv[optind]);
    switch (http10)
    {
    case 0:
        printf(" (using HTTP/0.9)");
        break;
    case 1:
        printf(" (using HTTP/1.0)");
        break;
    case 2:
        printf(" (using HTTP/1.1)");
        break;
    }
    printf("\n");
    if (clients == 1)
    {
        printf("1 客户");
    }
    else
    {
        printf("%d 客户", clients);
    }

    printf(", 运行 %d 秒 ", benchtime);
    if (force)
    {
        printf(", 提前关闭网络套接字"); // early socket close
    }
    if (proxyhost != nullptr)
    {
        printf(", 通过代理服务器 %s : %d ", proxyhost, proxyport); // via proxy server
    }
    if (force_reload)
    {
        printf(", 强制重新加载"); // forcing reload
    }
    printf(".\n");
    return bench();
}
void build_request(const char *url)
{
    char tmp[128] = {};
    int i = 0;
    bzero(host, MAXHOSTNAMELEN);
    bzero(request, REQUEST_SIZE);
    if (force_reload && proxyhost != nullptr && http10 < 1)
    {
        http10 = 1;
    }
    if (method == METHOD_HEAD && http10 < 1)
    {
        http10 = 1;
    }
    if (method == METHOD_OPTIONS && http10 < 2)
    {
        http10 = 2;
    }
    if (method == METHOD_TRACE && http10 < 2)
    {
        http10 = 2;
    }

    switch (method)
    {
    default:
    case METHOD_GET:
        strcpy(request, "GET");
        break;
    case METHOD_HEAD:
        strcpy(request, "HEAD");
        break;
    case METHOD_OPTIONS:
        strcpy(request, "OPTIONS");
        break;
    case METHOD_TRACE:
        strcpy(request, "TRACE");
        break;
    }

    strcat(request, " ");
    if (nullptr == strstr(url, "://"))
    {
        fprintf(stderr, "\n%s: 不是有效的URL. \n", url); //is not a valid URL
        exit(2);
    }
    if (strlen(url) > 1500)
    {
        fprintf(stderr, "URL太长. \n"); // URL is too long
        exit(2);
    }

    if (proxyhost == nullptr)
    {
        if (0 != strncasecmp("http://", url, 7))
        {
            //Only HTTP protocol is directly supported set -- proxy for others
            fprintf(stderr, "直接支持HTTP协议\n, 设置其他代理. \n");
            exit(2);
        }
    }
    i = strstr(url, "://") - url + 3;
    if (strchr(url + i, '/') == nullptr)
    {
        //Invalid URL syntax hostname don't ends with
        fprintf(stderr, "\nURL语法无效  - 主机名不以'/' 结尾 .\n");
        exit(2);
    }

    if (proxyhost == nullptr)
    {
        if (index(url + i, ':') != nullptr && index(url + i, ':') < index(url + i, '/'))
        {
            strncpy(host, url + i, strchr(url + i, ':') - url - i);
            bzero(tmp, sizeof(tmp));
            strncpy(tmp, index(url + i, ':') + i, strchr(url + i, '/') - index(url + i, ':') - 1);
            proxyport = atoi(tmp);
            if (proxyport == 0)
            {
                proxyport = 80;
            }
        }
        else
        {
            strncpy(host, url + i, strcspn(url + i, "/"));
        }
        strcat(request + strlen(request), url + i + strcspn(url + i, "/"));
    }
    else
    {
        strcat(request, url);
    }

    if (http10 == 1)
    {
        strcat(request, " HTTP/1.0");
    }
    else if (http10 == 2)
    {
        strcat(request, " HTTP/1.1");
    }

    strcat(request, "\r\n");

    if (http10 > 0)
    {
        //User-Agent : WebBench 
        strcat(request, "用户代理 : Web工作台  \r\n");
    }

    if (proxyhost == nullptr && http10 > 0)
    {
        strcat(request, "Host: ");
        strcat(request, host);
        strcat(request, "\r\n");
    }

    if (force_reload && proxyhost != nullptr)
    {
        strcat(request, "Pragma : 无缓存(no-cache) \r\n");
    }

    if (http10 > 1)
    {
        //Connection : colse
        strcat(request, "连接 : 关闭  \r\n");
    }

    if (http10 > 0)
    {
        strcat(request, "\r\n");
    }
}

static int bench(void)
{
    int i = 0, j = 0, k = 0;
    pid_t pid = 0;
    FILE *fp = nullptr;
    i = Socket((proxyhost == nullptr ? host : proxyhost), proxyport);
    if (i < 0)
    {
        fprintf(stderr, "\n 连接到服务器失败。中止基准测试. \n");
        return 1;
    }
    close(i);

    if (pipe(mypipe))
    {
        perror("管道失败");
        return 3;
    }

    for (i = 0; i < clients; ++i)
    {
        pid = fork();
        if (pid <= (pid_t)0)
        {
            sleep(1);
            break;
        }
    }

    if (pid < (pid_t)0)
    {
        fprintf(stderr, " 创建工作进程时出现问题 no:%d\n", i);
        perror("进程失败");
        return 3;
    }
    if (pid == (pid_t)0)
    {
        if (proxyhost == nullptr)
        {
            benchcore(host, proxyport, request);
        }
        else
        {
            benchcore(proxyhost, proxyport, request);
        }

        fp = fdopen(mypipe[1], "w");
        if (fp == nullptr)
        {
            perror("打开写入管道失败 \n");
            return 3;
        }
        fprintf(fp, "%d %d %d \n", speed, failed, bytes);
        fclose(fp);
        fp = nullptr;
        return 0;
    }
    else
    {
        fp = fdopen(mypipe[0], "r");
        if (nullptr == fp)
        {
            perror("打开读取管道失败 \n");
            return 3;
        }
        setvbuf(fp, nullptr, _IONBF, 0);
        speed = 0;
        failed = 0;
        bytes = 0;
        for (;;)
        {
            pid = fscanf(fp, "%d %d %d", &i, &j, &k);
            if (pid < 2)
            {
                fprintf(stderr, "有些子进程结束了 \n");
                break;
            }
            speed += i;
            failed += j;
            bytes += k;
            if (--clients == 0)
            {
                break;
            }
        }
        fclose(fp);
        fp = nullptr;
        //  Speed = %d pages /min, %d bytes /sec. \n Requests: %d susceed, %d failed.
        printf("\n 速度 = %d pages /min, %d bytes /sec. \n 请求: %d susceed, %d failed.\n",
               (int)((speed + failed) / (benchtime / 60.0f)),
               (int)(bytes / (float)benchtime),
               speed, failed);
    }
    return i;
}
void benchcore(const char *host, const int port, const char *req)
{
    int rlen = 0;
    const int bufSize = 2048;
    char buf[bufSize] = {0};
    int s = 0, i = 0;
    struct sigaction sa = {};
    sa.sa_handler = alarm_handler;
    sa.sa_flags = 0;
    //// 注册信号处理函数
    if (sigaction(SIGALRM, &sa, nullptr))
    {
        exit(3);
    }
    //设置定时器
    alarm(benchtime);
    rlen = strlen(req);

nexttry:
    for (;;)
    {
        if (timerexpired)
        {
            if (failed > 0)
            {
                failed--;
            }
            return;
        }
        s = Socket(host, port);
        if (s < 0)
        {
            failed++;
            continue;
        }
        if (rlen != write(s, req, rlen))
        {
            failed++;
            close(s);
            continue;
        }
        if (http10 == 0)
        {
            if (shutdown(s, 1))
            {
                failed++;
                close(s);
                continue;
            }
        }
        if (force == 0)
        {
            // 从套接字读取所有可用数据
            for (;;)
            {
                if (timerexpired)
                    break;
                i = read(s, buf, bufSize);
                if (i < 0)
                {
                    failed++;
                    close(s);
                    goto nexttry;
                }
                else if (i == 0)
                {
                    break;
                }
                else
                {
                    bytes += i;
                }
            }
        }
        if (close(s))
        {
            failed++;
            continue;
        }
        speed++;
    }
}
/*

在 C 语言编程里，struct option 是一个十分重要的结构体，它主要用于处理命令行参数。该结构体在 GNU C 库的 <getopt.h> 头文件中被定义，是 getopt_long() 函数的关键组成部分，其主要作用是支持长选项（形如 --option 这样的参数）。下面将对 struct option 进行详细解析：
结构体定义
c
struct option {
    const char *name;       // 长选项的名称，是一个字符串
    int         has_arg;    // 该选项是否需要参数
    int        *flag;       // 用于控制如何返回选项值的指针
    int         val;        // 当选项被匹配时返回的值
};
成员说明
const char *name
此成员代表长选项的名称，使用字符串来表示。例如，对于长选项 --help，其 name 就是 "help"。
int has_arg
该成员用于表明选项是否需要参数，有以下几种取值：
no_argument（或者值为 0）：表示该选项不需要参数，例如 --help。
required_argument（或者值为 1）：意味着该选项必须带有参数，例如 --file filename。
optional_argument（或者值为 2）：表示参数是可选的，例如 --timeout 后面可以跟也可以不跟时间值。
int *flag
这是一个指针，它控制着选项匹配时的返回方式：
若 flag 为 NULL，getopt_long() 会直接返回 val 的值。
若 flag 不为 NULL，getopt_long() 会将 val 的值存入 flag 所指向的变量中，并且返回 0。
int val
当选项被成功匹配时，val 的值会被返回或者存入 flag 所指向的变量。通常情况下，它是一个短选项字符（如 'h' 代表 --help）。

index() 是 C 标准库提供的一个字符串处理函数，其功能是在字符串里查找某个字符首次出现的位置。下面为你详细介绍该函数：
函数原型
c
#include <string.h>

char *index(const char *s, int c);


功能说明
index() 函数会在字符串 s 中查找字符 c（这里的 c 会被转换为 char 类型）首次出现的位置。
若找到了该字符，函数会返回一个指向该位置的指针；若未找到，则返回 NULL。

struct sigaction 是一个关键的数据结构，它在信号处理机制里发挥着重要作用。下面为你详细解读这个数据结构：
数据结构定义
c
struct sigaction {
    void     (*sa_handler)(int);          // 信号处理函数指针
    void     (*sa_sigaction)(int, siginfo_t *, void *); // 带额外信息的处理函数
    sigset_t   sa_mask;                   // 处理信号时要阻塞的信号集
    int        sa_flags;                  // 控制信号处理行为的标志
    void     (*sa_restorer)(void);        // 已过时，请勿使用
};

核心成员解析
sa_handler
它是一个函数指针，其作用是指向常规的信号处理函数。该函数的原型为 void handler(int signum)。当 sa_flags 没有设置 SA_SIGINFO 标志时，就会使用这个处理函数。
sa_sigaction
同样是函数指针，不过它指向的是带有额外信息的信号处理函数。其函数原型为 void handler(int signum, siginfo_t *info, void *ctx)。只有当 sa_flags 设置了 SA_SIGINFO 标志时，才会使用这个处理函数。
sa_mask
这是一个信号集，在信号处理函数执行期间，系统会阻塞该信号集中的所有信号，以此避免信号嵌套处理的情况发生。
sa_flags
这是一组用于控制信号处理行为的标志，下面是一些常用的标志：
SA_SIGINFO：启用 sa_sigaction 作为信号处理函数。
SA_RESTART：让被信号中断的系统调用能够自动重启。
SA_NODEFER：在信号处理函数执行期间，不阻塞当前正在处理的信号。
SA_NOCLDSTOP：当子进程停止时，不产生 SIGCHLD 信号。
*/