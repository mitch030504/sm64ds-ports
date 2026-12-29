// port/ios/phone/sign.cpp: signs the game that was made on this iPhone with the player's own certificate (zsign, MIT, github.com/zhlynn/zsign), or iOS does not load it.
// p12, password: the certificate and its key, from SideStore. prov: the app's own embedded.mobileprovision, which says who may sign for this device. 0: done; else what was wrong is in `said`.
#include "common.h"
#include "openssl.h"
#include "macho.h"

extern "C" int sign_library(const char *path, const char *p12, const char *password, const char *prov, char *said, int room)
{
    ZSignAsset who; ZMachO lib; const char *no = NULL;
    if (!who.Init("", p12, prov, "", password, false, false, true)) no = "The certificate does not belong to this app.";
    else if (!lib.Init(path)) no = "The game that was made is not whole.";
    else if (!lib.Sign(&who, true, "", "", "", "")) no = "The game could not be signed.";
    if (no) snprintf(said, room, "%s", no);
    return no != NULL;
}
