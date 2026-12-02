#include "downloader.hpp"
#include "background.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <curl/curl.h>
#include <stdexcept>
#ifdef __SWITCH__
#include <switch.h>
#endif

namespace fret {
namespace fs = std::filesystem;
namespace {
constexpr int perPage = 25;
#ifndef SWITCH_HERO_VERSION
#define SWITCH_HERO_VERSION "dev"
#endif
const char *const userAgent = "switch-hero/" SWITCH_HERO_VERSION " (homebrew rhythm game)";

constexpr size_t artCacheSize = 32;
constexpr size_t artMaxBytes = 4u << 20;

#ifdef __SWITCH__
// Root certificates the console's own store may be missing. Chorus Encore's
// API moved to Let's Encrypt's newer ECDSA roots, which older firmware does
// not carry, so the handshake failed with "SSL peer certificate or SSH remote
// key was not OK". They are added to each connection on top of the console's
// roots, never instead of them, and still checked against the host name and
// the date.
const char *const extraRoots[] = {
    // ISRG Root X1 (Let's Encrypt, RSA)
    R"pem(-----BEGIN CERTIFICATE-----
MIIFazCCA1OgAwIBAgIRAIIQz7DSQONZRGPgu2OCiwAwDQYJKoZIhvcNAQELBQAw
TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh
cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMTUwNjA0MTEwNDM4
WhcNMzUwNjA0MTEwNDM4WjBPMQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJu
ZXQgU2VjdXJpdHkgUmVzZWFyY2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBY
MTCCAiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBAK3oJHP0FDfzm54rVygc
h77ct984kIxuPOZXoHj3dcKi/vVqbvYATyjb3miGbESTtrFj/RQSa78f0uoxmyF+
0TM8ukj13Xnfs7j/EvEhmkvBioZxaUpmZmyPfjxwv60pIgbz5MDmgK7iS4+3mX6U
A5/TR5d8mUgjU+g4rk8Kb4Mu0UlXjIB0ttov0DiNewNwIRt18jA8+o+u3dpjq+sW
T8KOEUt+zwvo/7V3LvSye0rgTBIlDHCNAymg4VMk7BPZ7hm/ELNKjD+Jo2FR3qyH
B5T0Y3HsLuJvW5iB4YlcNHlsdu87kGJ55tukmi8mxdAQ4Q7e2RCOFvu396j3x+UC
B5iPNgiV5+I3lg02dZ77DnKxHZu8A/lJBdiB3QW0KtZB6awBdpUKD9jf1b0SHzUv
KBds0pjBqAlkd25HN7rOrFleaJ1/ctaJxQZBKT5ZPt0m9STJEadao0xAH0ahmbWn
OlFuhjuefXKnEgV4We0+UXgVCwOPjdAvBbI+e0ocS3MFEvzG6uBQE3xDk3SzynTn
jh8BCNAw1FtxNrQHusEwMFxIt4I7mKZ9YIqioymCzLq9gwQbooMDQaHWBfEbwrbw
qHyGO0aoSCqI3Haadr8faqU9GY/rOPNk3sgrDQoo//fb4hVC1CLQJ13hef4Y53CI
rU7m2Ys6xt0nUW7/vGT1M0NPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNV
HRMBAf8EBTADAQH/MB0GA1UdDgQWBBR5tFnme7bl5AFzgAiIyBpY9umbbjANBgkq
hkiG9w0BAQsFAAOCAgEAVR9YqbyyqFDQDLHYGmkgJykIrGF1XIpu+ILlaS/V9lZL
ubhzEFnTIZd+50xx+7LSYK05qAvqFyFWhfFQDlnrzuBZ6brJFe+GnY+EgPbk6ZGQ
3BebYhtF8GaV0nxvwuo77x/Py9auJ/GpsMiu/X1+mvoiBOv/2X/qkSsisRcOj/KK
NFtY2PwByVS5uCbMiogziUwthDyC3+6WVwW6LLv3xLfHTjuCvjHIInNzktHCgKQ5
ORAzI4JMPJ+GslWYHb4phowim57iaztXOoJwTdwJx4nLCgdNbOhdjsnvzqvHu7Ur
TkXWStAmzOVyyghqpZXjFaH3pO3JLF+l+/+sKAIuvtd7u+Nxe5AW0wdeRlN8NwdC
jNPElpzVmbUq4JUagEiuTDkHzsxHpFKVK7q4+63SM1N95R1NbdWhscdCb+ZAJzVc
oyi3B43njTOQ5yOf+1CceWxG1bQVs5ZufpsMljq4Ui0/1lvh+wjChP4kqKOJ2qxq
4RgqsahDYVvTH9w7jXbyLeiNdd8XM2w9U/t7y0Ff/9yi0GE44Za4rF2LN9d11TPA
mRGunUHBcnWEvgJBQl9nJEiU0Zsnvgc/ubhPgXRR4Xq37Z0j4r7g1SgEEzwxA57d
emyPxgcYxn/eR44/KJ4EBs+lVDR3veyJm+kXQ99b21/+jh5Xos1AnX5iItreGCc=
-----END CERTIFICATE-----
)pem",
    // ISRG Root X2 (Let's Encrypt, ECDSA): api.enchor.us chains to it
    R"pem(-----BEGIN CERTIFICATE-----
MIICGzCCAaGgAwIBAgIQQdKd0XLq7qeAwSxs6S+HUjAKBggqhkjOPQQDAzBPMQsw
CQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJuZXQgU2VjdXJpdHkgUmVzZWFyY2gg
R3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBYMjAeFw0yMDA5MDQwMDAwMDBaFw00
MDA5MTcxNjAwMDBaME8xCzAJBgNVBAYTAlVTMSkwJwYDVQQKEyBJbnRlcm5ldCBT
ZWN1cml0eSBSZXNlYXJjaCBHcm91cDEVMBMGA1UEAxMMSVNSRyBSb290IFgyMHYw
EAYHKoZIzj0CAQYFK4EEACIDYgAEzZvVn4CDCuwJSvMWSj5cz3es3mcFDR0HttwW
+1qLFNvicWDEukWVEYmO6gbf9yoWHKS5xcUy4APgHoIYOIvXRdgKam7mAHf7AlF9
ItgKbppbd9/w+kHsOdx1ymgHDB/qo0IwQDAOBgNVHQ8BAf8EBAMCAQYwDwYDVR0T
AQH/BAUwAwEB/zAdBgNVHQ4EFgQUfEKWrt5LSDv6kviejM9ti6lyN5UwCgYIKoZI
zj0EAwMDaAAwZQIwe3lORlCEwkSHRhtFcP9Ymd70/aTSVaYgLXTWNLxBo1BfASdW
tL4ndQavEi51mI38AjEAi/V3bNTIZargCyzuFJ0nN6T5U6VR5CmD1/iQMVtCnwr1
/q4AaOeMSQ+2b1tbFfLn
-----END CERTIFICATE-----
)pem",
    // ISRG Root YE (Let's Encrypt Gen Y, ECDSA)
    R"pem(-----BEGIN CERTIFICATE-----
MIIB2TCCAWCgAwIBAgIRAKQCa6LvbHwg1AR+XmWmk4AwCgYIKoZIzj0EAwMwLjEL
MAkGA1UEBhMCVVMxDTALBgNVBAoTBElTUkcxEDAOBgNVBAMTB1Jvb3QgWUUwHhcN
MjUwOTAzMDAwMDAwWhcNNDUwOTAyMjM1OTU5WjAuMQswCQYDVQQGEwJVUzENMAsG
A1UEChMESVNSRzEQMA4GA1UEAxMHUm9vdCBZRTB2MBAGByqGSM49AgEGBSuBBAAi
A2IABDwS/6vhrcVqcbBo+wgdI3fwn9x7DNJJOY/lTOti0vkwuRN87RhEhTH17E7X
yFjWsPYhIPt/wzOqxTd2b+4ZJNy9ID04YywF9U5zasDVyGSNErVNtz8uSGh5izW8
7j77GaNCMEAwDgYDVR0PAQH/BAQDAgEGMA8GA1UdEwEB/wQFMAMBAf8wHQYDVR0O
BBYEFKPIJlqOoUzQNWP8myPIOq5W809WMAoGCCqGSM49BAMDA2cAMGQCMHhMr8N9
LdL1VQKs9BdV81r76eXRB6mtjuNjzk6/lBsPNToWLTDzGYgtQKO1jl63uAIwGV7m
onyF377c+MM1oqVNs17sgu7F9YKZwgLmVbeOMDbKAXHtKMDLbiGllCcs8f47
-----END CERTIFICATE-----
)pem",
    // ISRG Root YR (Let's Encrypt Gen Y, RSA)
    R"pem(-----BEGIN CERTIFICATE-----
MIIFKTCCAxGgAwIBAgIRAOxGNJNgz0sP+KmC2Tqpyj0wDQYJKoZIhvcNAQELBQAw
LjELMAkGA1UEBhMCVVMxDTALBgNVBAoTBElTUkcxEDAOBgNVBAMTB1Jvb3QgWVIw
HhcNMjUwOTAzMDAwMDAwWhcNNDUwOTAyMjM1OTU5WjAuMQswCQYDVQQGEwJVUzEN
MAsGA1UEChMESVNSRzEQMA4GA1UEAxMHUm9vdCBZUjCCAiIwDQYJKoZIhvcNAQEB
BQADggIPADCCAgoCggIBANvGJnN78CTJdWL3+eGfsLN5TrNBJs+VH9hRXqRbwxu9
sGNiB0BD1fcOxbSUQCJIM1xE13Db+5Cw1w0s0EBYsvuIP/6joF0w8cuImbgR1OGg
YbSQ4OpzI+DG8SGuTlcE873OCS+kh3srlo6vl43M5OJg4Aeo1sfHp6kTJDoIiFBN
JAY+OKfX/FUvYKuhjT+no49lmqmupSBI5PkBQiqrEGtWU5uxU/cQWHGu8jSjFBzn
ZqvbNPLMXMLFxCb3WTfrJBXXjqvWG+v4bjzxjjeAtOlU7qarRDvNOyAuQYLln904
M+faKx8hnLCpJ15ZqaEgcNlY+9MMWcC5yvL2A2j3l9+2buggZX+dOE91zYmIdawT
vSZuVvlbRrAlLxIB6pwMBjneXCjYQ8+3BCCjssbSNpZU3hTcBDdhfAlEDlYr6pEa
tnMdmDT5BqnKC92bd0EhM1fbLHioLccLCuievT8ZkPhZrq7Mii7gNXAcUEAR8+lz
Yal+9zTg7C5DALyVOeG/CqfRAMn1KSHCR0NSA6P8tn/mGRlnCct5rtVCLnVySVpU
6H1qGg3DgTOuskf8eahTMiYbI5ezPJmO5ertalskQ1utp74+eDy92PI4ftHKTbq9
IWhH4YZKh3WnJEIt+oQvlYZbY8tpEroKrFB6PFGzrJIDRyts4HqvuH52RFj2zv/B
AgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNVHRMBAf8EBTADAQH/MB0GA1Ud
DgQWBBTe51tg0CJtQCh9Pw0B/qS1UrRRlDANBgkqhkiG9w0BAQsFAAOCAgEAWHnf
713Bdkq7t5yN2dNIgQakUb94X9WuyhMEHHkgx4oDpSUlnG0w4g94MoqaEUE31ZjR
LU7L5LD1g9ujFHTQu8AD215AHMVQFbm6j8hQxdXHAzDajFNQnOlDJrLjzIx176oy
AjvUtejZx2NNmdb5fd0WGVGsCdoAJ3N8ozo7ajE8t6vfxStZb4BQ9WYJGHUDrv2N
i5tJF6CNiPnlzs3BUfECRbE4JSk+jvy8+VoGiFE8qsH/j78x2fjgQhAQFV7P7Zxy
dBTZ1wEkNpZNW2qnaK1SKBLa+xf6E06YRIq5uaI+HWH8SY1y5VbRgzq40EKg3yxP
06fz+uYAUIFJoLNfhwRCc3Q6pQVuMX3yAjHAes4gk4moGcLQ5p7HAh39yeylZc1J
41sx/jKwLIkPE6Rr1Nf4pxdsxf9SA4yOEiAkDgq04DVxn8hgYFdUtBCuiuVC2heA
EiqVEa+8QZjuw8Gj0EbHXcRd1nInvGqRS1o9Is7YBdQN57X1AYveGBNNqjICSb7c
awuw1EawTDrs13VUlJVEsbQ0/O/1aaV73mCdOQ8azqL2KTv1Ewu1xbquE2S+kdQU
To9TUwat3wUA6cwXh1EfpS/3fJ0aGah5hdpRyoCLDlsSn8tkrjMfFFX0viC+GxHc
sI1ANRYvqSFC2X1VRZfDg+wD6E21BccmifG4yWc=
-----END CERTIFICATE-----
)pem",
    // GTS Root R1 (Google Trust Services, RSA)
    R"pem(-----BEGIN CERTIFICATE-----
MIIFVzCCAz+gAwIBAgINAgPlk28xsBNJiGuiFzANBgkqhkiG9w0BAQwFADBHMQsw
CQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEU
MBIGA1UEAxMLR1RTIFJvb3QgUjEwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAw
MDAwWjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZp
Y2VzIExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjEwggIiMA0GCSqGSIb3DQEBAQUA
A4ICDwAwggIKAoICAQC2EQKLHuOhd5s73L+UPreVp0A8of2C+X0yBoJx9vaMf/vo
27xqLpeXo4xL+Sv2sfnOhB2x+cWX3u+58qPpvBKJXqeqUqv4IyfLpLGcY9vXmX7w
Cl7raKb0xlpHDU0QM+NOsROjyBhsS+z8CZDfnWQpJSMHobTSPS5g4M/SCYe7zUjw
TcLCeoiKu7rPWRnWr4+wB7CeMfGCwcDfLqZtbBkOtdh+JhpFAz2weaSUKK0Pfybl
qAj+lug8aJRT7oM6iCsVlgmy4HqMLnXWnOunVmSPlk9orj2XwoSPwLxAwAtcvfaH
szVsrBhQf4TgTM2S0yDpM7xSma8ytSmzJSq0SPly4cpk9+aCEI3oncKKiPo4Zor8
Y/kB+Xj9e1x3+naH+uzfsQ55lVe0vSbv1gHR6xYKu44LtcXFilWr06zqkUspzBmk
MiVOKvFlRNACzqrOSbTqn3yDsEB750Orp2yjj32JgfpMpf/VjsPOS+C12LOORc92
wO1AK/1TD7Cn1TsNsYqiA94xrcx36m97PtbfkSIS5r762DL8EGMUUXLeXdYWk70p
aDPvOmbsB4om3xPXV2V4J95eSRQAogB/mqghtqmxlbCluQ0WEdrHbEg8QOB+DVrN
VjzRlwW5y0vtOUucxD/SVRNuJLDWcfr0wbrM7Rv1/oFB2ACYPTrIrnqYNxgFlQID
AQABo0IwQDAOBgNVHQ8BAf8EBAMCAYYwDwYDVR0TAQH/BAUwAwEB/zAdBgNVHQ4E
FgQU5K8rJnEaK0gnhS9SZizv8IkTcT4wDQYJKoZIhvcNAQEMBQADggIBAJ+qQibb
C5u+/x6Wki4+omVKapi6Ist9wTrYggoGxval3sBOh2Z5ofmmWJyq+bXmYOfg6LEe
QkEzCzc9zolwFcq1JKjPa7XSQCGYzyI0zzvFIoTgxQ6KfF2I5DUkzps+GlQebtuy
h6f88/qBVRRiClmpIgUxPoLW7ttXNLwzldMXG+gnoot7TiYaelpkttGsN/H9oPM4
7HLwEXWdyzRSjeZ2axfG34arJ45JK3VmgRAhpuo+9K4l/3wV3s6MJT/KYnAK9y8J
ZgfIPxz88NtFMN9iiMG1D53Dn0reWVlHxYciNuaCp+0KueIHoI17eko8cdLiA6Ef
MgfdG+RCzgwARWGAtQsgWSl4vflVy2PFPEz0tv/bal8xa5meLMFrUKTX5hgUvYU/
Z6tGn6D/Qqc6f1zLXbBwHSs09dR2CQzreExZBfMzQsNhFRAbd03OIozUhfJFfbdT
6u9AWpQKXCBfTkBdYiJ23//OYb2MI3jSNwLgjt7RETeJ9r/tSQdirpLsQBqvFAnZ
0E6yove+7u7Y/9waLd64NnHi/Hm3lCXRSHNboTXns5lndcEZOitHTtNCjv0xyBZm
2tIMPNuzjsmhDYAPexZ3FL//2wmUspO8IFgV6dtxQ/PeEMMA3KgqlbbC1j+Qa3bb
bP6MvPJwNQzcmRk13NfIRmPVNnGuV/u3gm3c
-----END CERTIFICATE-----
)pem",
    // GTS Root R4 (Google Trust Services, ECDSA): files.enchor.us chains to it
    R"pem(-----BEGIN CERTIFICATE-----
MIICCTCCAY6gAwIBAgINAgPlwGjvYxqccpBQUjAKBggqhkjOPQQDAzBHMQswCQYD
VQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEUMBIG
A1UEAxMLR1RTIFJvb3QgUjQwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAwMDAw
WjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2Vz
IExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjQwdjAQBgcqhkjOPQIBBgUrgQQAIgNi
AATzdHOnaItgrkO4NcWBMHtLSZ37wWHO5t5GvWvVYRg1rkDdc/eJkTBa6zzuhXyi
QHY7qca4R9gq55KRanPpsXI5nymfopjTX15YhmUPoYRlBtHci8nHc8iMai/lxKvR
HYqjQjBAMA4GA1UdDwEB/wQEAwIBhjAPBgNVHRMBAf8EBTADAQH/MB0GA1UdDgQW
BBSATNbrdP9JNqPV2Py1PsVq8JQdjDAKBggqhkjOPQQDAwNpADBmAjEA6ED/g94D
9J+uHXqnLrmvT/aDHQ4thQEd0dlq7A/Cr8deVl5c1RxYIigL9zC2L7F8AjEA8GE8
p/SgguMh1YQdc4acLa/KNJvxn7kjNuK8YAOdgLOaVsjh4rsUecrNIdSUtUlD
-----END CERTIFICATE-----
)pem",
};
// curl's ssl-context hook. A root the firmware cannot import (old firmware
// and ECDSA) is skipped: the console's own roots still apply.
CURLcode addRoots(CURL *, void *context, void *) {
    for (const char *pem : extraRoots) {
        u64 id = 0;
        sslContextImportServerPki(static_cast<SslContext *>(context), pem, u32(std::strlen(pem)),
                                  SslCertificateFormat_Pem, &id);
    }
    return CURLE_OK;
}
#endif
} // namespace

// Sockets are only brought up once the download screen is first opened, so
// players who never use it pay nothing for them.
struct Downloader::Network {
    Network() {
#ifdef __SWITCH__
        if (R_FAILED(socketInitializeDefault()))
            throw std::runtime_error("Could not start networking");
#endif
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
#ifdef __SWITCH__
            socketExit();
#endif
            throw std::runtime_error("Could not start networking");
        }
    }
    ~Network() {
        curl_global_cleanup();
#ifdef __SWITCH__
        socketExit();
#endif
    }
};

namespace {
struct Handle {
    CURL *curl = curl_easy_init();
    curl_slist *headers = nullptr;
    char error[CURL_ERROR_SIZE] = {};
    Handle() {
        if (!curl)
            throw std::runtime_error("Could not start networking");
        curl_easy_setopt(curl, CURLOPT_USERAGENT, userAgent);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, error);
        // Give up on a transfer that stalls for 30 s rather than hanging forever.
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
#ifdef __SWITCH__
        curl_easy_setopt(curl, CURLOPT_SSL_CTX_FUNCTION, addRoots);
#endif
    }
    ~Handle() {
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
    }
    // Runs the transfer and turns every failure into a readable message.
    void perform() {
        const CURLcode code = curl_easy_perform(curl);
        if (code == CURLE_ABORTED_BY_CALLBACK)
            throw std::runtime_error("Cancelled");
        if (code == CURLE_COULDNT_RESOLVE_HOST || code == CURLE_COULDNT_CONNECT)
            throw std::runtime_error("No connection - is the console online?");
        // A certificate the console will not accept is nearly always a wrong
        // clock (certificates are checked against the date), so say that
        // instead of curl's own wording.
        if (code == CURLE_PEER_FAILED_VERIFICATION || code == CURLE_SSL_CONNECT_ERROR ||
            code == CURLE_SSL_CACERT_BADFILE || code == CURLE_SSL_CERTPROBLEM)
            throw std::runtime_error("Secure connection refused - check the console's date and time "
                                     "(System Settings > System), then try again");
        if (code != CURLE_OK)
            throw std::runtime_error(std::string("Network error: ") + (error[0] ? error : curl_easy_strerror(code)));
        long status = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        // The search endpoint answers 201 Created on success.
        if (status < 200 || status >= 300)
            throw std::runtime_error("Server said " + std::to_string(status));
    }
};

size_t toString(char *data, size_t size, size_t count, void *out) {
    static_cast<std::string *>(out)->append(data, size * count);
    return size * count;
}
size_t toFile(char *data, size_t size, size_t count, void *out) {
    return std::fwrite(data, size, count, static_cast<FILE *>(out)) * size;
}
} // namespace

Downloader::Downloader(std::filesystem::path root) : library(std::move(root)) {
    clearPreviews(); // left by a run that quit mid-preview
    worker = std::thread([this] { run(); });
    artWorker = std::thread([this] { runArt(); });
    previewWorker = std::thread([this] { runPreview(); });
}
Downloader::~Downloader() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopping = true;
        cancelled = true;
    }
    previewStop = true;
    wake.notify_all();
    artWake.notify_all();
    previewWake.notify_all();
    worker.join();
    artWorker.join();
    previewWorker.join();
    clearPreviews();
}
void Downloader::startNetwork() {
    std::lock_guard<std::mutex> lock(networkMutex);
    if (!network)
        network = std::make_unique<Network>();
}

void Downloader::wantArt(const std::string &url) {
    std::lock_guard<std::mutex> lock(mutex);
    if (url.empty())
        return;
    for (const auto &entry : artCache)
        if (entry.first == url)
            return;
    artWanted = url;
    artWake.notify_all();
}
std::shared_ptr<const std::string> Downloader::art(const std::string &url) const {
    std::lock_guard<std::mutex> lock(mutex);
    for (const auto &entry : artCache)
        if (entry.first == url)
            return entry.second;
    return nullptr;
}
void Downloader::runArt() {
    runInBackground();
    while (true) {
        std::string url;
        {
            std::unique_lock<std::mutex> lock(mutex);
            artWake.wait(lock, [&] { return stopping || !artWanted.empty(); });
            if (stopping)
                return;
            url = std::move(artWanted);
            artWanted.clear();
        }
        std::string bytes;
        try {
            startNetwork();
            Handle h;
            curl_easy_setopt(h.curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(h.curl, CURLOPT_TIMEOUT, 20L);
            curl_easy_setopt(h.curl, CURLOPT_WRITEFUNCTION, toString);
            curl_easy_setopt(h.curl, CURLOPT_WRITEDATA, &bytes);
            // Abort covers that are unreasonably large, and quit on shutdown.
            curl_easy_setopt(h.curl, CURLOPT_NOPROGRESS, 0L);
            curl_easy_setopt(h.curl, CURLOPT_XFERINFODATA, this);
            curl_easy_setopt(
                h.curl, CURLOPT_XFERINFOFUNCTION,
                +[](void *data, curl_off_t, curl_off_t now, curl_off_t, curl_off_t) -> int {
                    return static_cast<Downloader *>(data)->stopping || now > curl_off_t(artMaxBytes) ? 1 : 0;
                });
            h.perform();
        } catch (const std::exception &) {
            bytes.clear(); // no cover is shown; the chart details still are
        }
        std::lock_guard<std::mutex> lock(mutex);
        artCache.emplace_back(url, std::make_shared<const std::string>(std::move(bytes)));
        if (artCache.size() > artCacheSize)
            artCache.erase(artCache.begin());
    }
}

void Downloader::search(const std::string &query) {
    std::lock_guard<std::mutex> lock(mutex);
    pending = {Job::Kind::Search, query, 1, {}};
    state.query = query;
    state.results.clear();
    state.found = 0, state.page = 0;
    state.error.clear();
    wake.notify_all();
}
void Downloader::nextPage() {
    std::lock_guard<std::mutex> lock(mutex);
    // Browsing carries on while the queue downloads: the page is fetched
    // before the next queued chart starts.
    if (state.state == State::Searching || pending.kind != Job::Kind::None || !state.more())
        return;
    pending = {Job::Kind::Search, state.query, state.page + 1, {}};
    wake.notify_all();
}
void Downloader::download(const enchor::Chart &chart) {
    std::lock_guard<std::mutex> lock(mutex);
    if (chart.md5 == state.current ||
        std::find(state.queued.begin(), state.queued.end(), chart.md5) != state.queued.end())
        return;
    queue.push_back(chart);
    state.queued.push_back(chart.md5);
    state.error.clear();
    wake.notify_all();
}
void Downloader::unqueue(const std::string &md5) {
    std::lock_guard<std::mutex> lock(mutex);
    queue.erase(std::remove_if(queue.begin(), queue.end(), [&](const enchor::Chart &c) { return c.md5 == md5; }),
                queue.end());
    state.queued.erase(std::remove(state.queued.begin(), state.queued.end(), md5), state.queued.end());
}
void Downloader::preview(const enchor::Chart &chart) {
    std::lock_guard<std::mutex> lock(mutex);
    if (state.previewMd5 == chart.md5 && state.preview != View::Preview::Failed)
        return;
    previewWanted = chart, previewPending = true;
    previewStop = true; // abandon the one in flight
    state.previewMd5 = chart.md5, state.preview = View::Preview::Fetching;
    state.previewError.clear(), state.previewFolder.clear(), state.previewProgress = 0;
    previewWake.notify_all();
}
void Downloader::stopPreview() {
    std::lock_guard<std::mutex> lock(mutex);
    previewPending = false;
    previewStop = true;
    state.preview = View::Preview::None;
    state.previewMd5.clear(), state.previewError.clear(), state.previewFolder.clear();
}
void Downloader::cancel() { cancelled = true; }
void Downloader::cancelAll() {
    std::lock_guard<std::mutex> lock(mutex);
    queue.clear();
    state.queued.clear();
    cancelled = true;
}
Downloader::View Downloader::view() const {
    std::lock_guard<std::mutex> lock(mutex);
    return state;
}
int Downloader::completed() const {
    std::lock_guard<std::mutex> lock(mutex);
    return state.downloads;
}
bool Downloader::busy() const {
    std::lock_guard<std::mutex> lock(mutex);
    return !state.current.empty() || !queue.empty();
}
bool Downloader::inLibrary(const enchor::Chart &chart) const {
    std::error_code ec;
    return fs::is_directory(library / enchor::folderName(chart), ec);
}

void Downloader::run() {
    runInBackground(); // parsing results and unpacking charts is real work
    while (true) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(mutex);
            wake.wait(lock, [&] { return stopping || pending.kind != Job::Kind::None || !queue.empty(); });
            if (stopping)
                return;
            if (pending.kind != Job::Kind::None) {
                job = std::move(pending);
                pending = {};
            } else {
                job = {Job::Kind::Download, {}, 0, std::move(queue.front())};
                queue.pop_front();
                state.queued.erase(state.queued.begin());
                state.current = job.chart.md5, state.currentName = job.chart.name;
                cancelled = false;
            }
            state.state = job.kind == Job::Kind::Search ? State::Searching : State::Downloading;
            state.status = job.kind == Job::Kind::Search ? "searching" : "connecting";
            state.progress = 0, state.megabytes = 0;
        }
        try {
            startNetwork();
            if (job.kind == Job::Kind::Search)
                runSearch(job);
            else
                runDownload(job);
        } catch (const std::exception &e) {
            std::lock_guard<std::mutex> lock(mutex);
            state.error = cancelled && job.kind == Job::Kind::Download ? "Download cancelled" : e.what();
        }
        std::lock_guard<std::mutex> lock(mutex);
        state.state = State::Idle;
        state.status.clear();
        if (job.kind == Job::Kind::Download)
            state.current.clear(), state.currentName.clear();
    }
}

void Downloader::runSearch(const Job &job) {
    Handle h;
    const std::string body = enchor::searchBody(job.query, job.page, perPage);
    std::string response;
    h.headers = curl_slist_append(h.headers, "Content-Type: application/json");
    curl_easy_setopt(h.curl, CURLOPT_URL, enchor::searchUrl);
    curl_easy_setopt(h.curl, CURLOPT_HTTPHEADER, h.headers);
    curl_easy_setopt(h.curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(h.curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(h.curl, CURLOPT_WRITEFUNCTION, toString);
    curl_easy_setopt(h.curl, CURLOPT_WRITEDATA, &response);
    try {
        h.perform();
    } catch (const std::runtime_error &) {
        // A rejected query still explains itself in the body.
        if (!response.empty())
            enchor::parseSearch(response);
        throw;
    }
    auto page = enchor::parseSearch(response);
    std::lock_guard<std::mutex> lock(mutex);
    // A newer search may have started while this one was in flight.
    if (state.query != job.query)
        return;
    if (job.page == 1)
        state.results.clear();
    state.results.insert(state.results.end(), page.charts.begin(), page.charts.end());
    state.found = page.found;
    state.page = job.page;
}

namespace {
// Hidden folders, so the song list never shows them (findSongs skips dot folders).
const char *const previewPrefix = ".switch-hero-preview-";
} // namespace

void Downloader::fetchSng(const enchor::Chart &chart, const fs::path &temp,
                          const std::function<bool(double, double)> &progress) {
    std::error_code ec;
    fs::create_directories(library, ec);
    FILE *file = std::fopen(temp.string().c_str(), "wb");
    if (!file)
        throw std::runtime_error("Cannot write to the songs folder");
    try {
        Handle h;
        const std::string url = enchor::downloadUrl(chart);
        curl_easy_setopt(h.curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(h.curl, CURLOPT_WRITEFUNCTION, toFile);
        curl_easy_setopt(h.curl, CURLOPT_WRITEDATA, file);
        curl_easy_setopt(h.curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(h.curl, CURLOPT_XFERINFODATA, &progress);
        curl_easy_setopt(
            h.curl, CURLOPT_XFERINFOFUNCTION,
            +[](void *data, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t) -> int {
                const auto &report = *static_cast<const std::function<bool(double, double)> *>(data);
                return report(double(now), double(total)) ? 0 : 1;
            });
        h.perform();
        if (std::fclose(file) != 0) {
            file = nullptr;
            throw std::runtime_error("Could not write to the SD card");
        }
    } catch (...) {
        if (file)
            std::fclose(file);
        fs::remove(temp, ec);
        throw;
    }
}

void Downloader::runDownload(const Job &job) {
    const auto name = enchor::folderName(job.chart);
    {
        // Already heard as a preview: move that folder in rather than fetch
        // the chart again. If the move fails (a file still open), download.
        std::unique_lock<std::mutex> lock(mutex);
        if (state.preview == View::Preview::Ready && state.previewMd5 == job.chart.md5) {
            const fs::path from = state.previewFolder;
            state.preview = View::Preview::None;
            state.previewMd5.clear(), state.previewFolder.clear();
            lock.unlock();
            std::error_code ec;
            fs::rename(from, library / name, ec);
            if (!ec) {
                std::lock_guard<std::mutex> relock(mutex);
                ++state.downloads;
                state.lastFolder = name;
                return;
            }
        }
    }
    const fs::path temp = library / ".switch-hero-download.sng";
    fetchSng(job.chart, temp, [this](double now, double total) {
        std::lock_guard<std::mutex> lock(mutex);
        state.status = "downloading";
        state.megabytes = now / (1024 * 1024);
        state.progress = total > 0 ? float(now / total) : 0;
        return !cancelled;
    });
    std::error_code ec;
    try {
        {
            std::lock_guard<std::mutex> lock(mutex);
            state.status = "unpacking";
            state.progress = 1;
        }
        enchor::unpackSng(temp, library / name);
        fs::remove(temp, ec);
    } catch (...) {
        fs::remove(temp, ec);
        throw;
    }
    std::lock_guard<std::mutex> lock(mutex);
    ++state.downloads;
    state.lastFolder = name;
}

void Downloader::clearPreviews(const fs::path &keep) {
    std::error_code ec;
    for (fs::directory_iterator it(library, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string n = it->path().filename().string();
        if (n.rfind(previewPrefix, 0) == 0 && it->path() != keep) {
            std::error_code ignored;
            fs::remove_all(it->path(), ignored);
        }
    }
}

void Downloader::runPreview() {
    runInBackground();
    while (true) {
        enchor::Chart chart;
        {
            std::unique_lock<std::mutex> lock(mutex);
            previewWake.wait(lock, [&] { return stopping || previewPending; });
            if (stopping)
                return;
            chart = previewWanted;
            previewPending = false;
            previewStop = false;
        }
        // One folder per chart: the last one may still be open in the mixer,
        // and the console cannot delete open files.
        const fs::path folder = library / (previewPrefix + chart.md5.substr(0, 12));
        const fs::path temp = library / (previewPrefix + chart.md5.substr(0, 12) + ".sng");
        try {
            startNetwork();
            clearPreviews();
            fetchSng(chart, temp, [&](double now, double total) {
                std::lock_guard<std::mutex> lock(mutex);
                if (state.previewMd5 == chart.md5)
                    state.previewProgress = total > 0 ? float(now / total) : 0;
                return !previewStop;
            });
            std::error_code ec;
            try {
                enchor::unpackSng(temp, folder);
            } catch (...) {
                fs::remove(temp, ec);
                throw;
            }
            fs::remove(temp, ec);
            std::lock_guard<std::mutex> lock(mutex);
            if (state.previewMd5 == chart.md5 && !previewPending) {
                state.preview = View::Preview::Ready;
                state.previewFolder = folder;
            }
        } catch (const std::exception &e) {
            std::lock_guard<std::mutex> lock(mutex);
            if (state.previewMd5 == chart.md5 && !previewPending) {
                state.preview = View::Preview::Failed;
                state.previewError = e.what();
            }
        }
    }
}
} // namespace fret
