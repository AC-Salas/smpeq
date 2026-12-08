#include <cstdio>
#include <cstdlib>
#include <string>

extern "C" {
#pragma pack(packed)
#define _Packed
#include <gimhc370.h>
#undef _Packed
#pragma pack(reset)
typedef void cfunc();
}

extern "OS" {
typedef void APIPGM(char *cmd, void *parms, void **output, char *lang,
                    long *rc, long *cc, ITEM_LIST **msgbuff);
}

int main() {
    APIPGM *gimapi = reinterpret_cast<APIPGM *>(fetch("GIMAPI  "));
    if (!gimapi) {
        std::fprintf(stderr, "Failed to fetch GIMAPI\n");
        return 16;
    }

    char cmd_ver[]  = "VERSION ";
    char cmd_free[] = "FREE    ";
    char lang[]     = "ENU";

    API_VERSION *apiversion = nullptr;
    ITEM_LIST *msgbuff = nullptr;
    long rc = 0, cc = 0;

    gimapi(cmd_ver, nullptr, reinterpret_cast<void **>(&apiversion), lang, &rc, &cc, &msgbuff);
    if (rc == 0 && apiversion != nullptr) {
        std::printf("C++ GIMAPI Version: %.2s.%.2s.%.2s (PTF: %.2s, EPTF: %.3s)\n",
                    apiversion->apiver, apiversion->apirel, apiversion->apimod,
                    apiversion->apiptf, apiversion->apieptf);
        gimapi(cmd_free, nullptr, nullptr, lang, &rc, &cc, &msgbuff);
    } else {
        std::fprintf(stderr, "GIMAPI VERSION failed: RC=%ld CC=%ld\n", rc, cc);
    }

    release(reinterpret_cast<cfunc *>(gimapi));
    return 0;
}
