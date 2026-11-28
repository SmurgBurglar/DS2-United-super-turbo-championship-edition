#include <winsock2.h>
#include <windows.h>
#include <exception>
#include <mutex>
#include <thread>
#undef __try
#define __try if (1)
#define __except(x) else if ((x))
