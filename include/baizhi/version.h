// Windows resources and C++ UI share the same release strings.
#pragma once
#define BAIZHI_VERSION "0.9.3"
#define BAIZHI_FILE_VERSION 0,9,3,0
#ifdef __cplusplus
#define BAIZHI_WIDEN_LITERAL(s) L##s
#define BAIZHI_WIDEN(s) BAIZHI_WIDEN_LITERAL(s)
#define BAIZHI_VERSION_W BAIZHI_WIDEN(BAIZHI_VERSION)
#endif
