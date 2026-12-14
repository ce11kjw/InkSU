/*
 * inksu —— 客户端。通过抽象 socket 把命令交给 inkd 以 root 执行。
 * 用法：inksu "id"
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static char *b64enc(const unsigned char *in, size_t len) {
    size_t olen = 4 * ((len + 2) / 3);
    char *out = malloc(olen + 1);
    size_t i, o = 0;
    for (i = 0; i + 2 < len; i += 3) {
        unsigned v = (in[i] << 16) | (in[i + 1] << 8) | in[i + 2];
        out[o++] = B64[(v >> 18) & 63];
        out[o++] = B64[(v >> 12) & 63];
        out[o++] = B64[(v >> 6) & 63];
        out[o++] = B64[v & 63];
    }
    if (i < len) {
        unsigned v = in[i] << 16;
        int rem = (int)(len - i);
        if (rem == 2) v |= in[i + 1] << 8;
        out[o++] = B64[(v >> 18) & 63];
        out[o++] = B64[(v >> 12) & 63];
        out[o++] = rem == 2 ? B64[(v >> 6) & 63] : '=';
        out[o++] = '=';
    }
    out[o] = 0;
    return out;
}

static int b64val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "用法: inksu \"<命令>\"\n");
        return 2;
    }
    const char *cmd = argv[1];
    char *enc = b64enc((const unsigned char *)cmd, strlen(cmd));

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) { perror("socket"); return 1; }

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    strcpy(addr.sun_path + 1, "inksu");
    socklen_t alen = offsetof(struct sockaddr_un, sun_path) + 1 + strlen("inksu");

    if (connect(fd, (struct sockaddr *)&addr, alen) < 0) {
        fprintf(stderr, "连不上 inkd（守护进程未运行？）\n");
        return 1;
    }

    dprintf(fd, "REQ %u %s\n", (unsigned)getuid(), enc);
    free(enc);

    char *resp = NULL;
    size_t cap = 0;
    FILE *f = fdopen(fd, "r");
    ssize_t n = getline(&resp, &cap, f);
    if (n <= 0) {
        fprintf(stderr, "无响应\n");
        return 1;
    }

    if (!strncmp(resp, "DENY", 4)) {
        fprintf(stderr, "权限被拒绝\n");
        return 1;
    }
    if (!strncmp(resp, "ERR", 3)) {
        fprintf(stderr, "%s", resp);
        return 1;
    }
    if (strncmp(resp, "OK ", 3) == 0) {
        char *p = resp + 3;
        size_t len = strlen(p);
        int rem = 0;
        for (size_t i = 0; i < len; i += 4) {
            int a = b64val(p[i]), b = b64val(p[i + 1]);
            int c = p[i + 2] == '=' ? -2 : b64val(p[i + 2]);
            int d = p[i + 3] == '=' ? -2 : b64val(p[i + 3]);
            if (a < 0 || b < 0) break;
            putchar((a << 2) | (b >> 4));
            if (c >= 0) putchar(((b & 15) << 4) | (c >> 2));
            if (d >= 0 && c >= 0) putchar(((c & 3) << 6) | d);
            rem++;
        }
        (void)rem;
    }
    return 0;
}
