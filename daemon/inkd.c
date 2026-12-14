/*
 * inkd —— 自研 root 守护进程 v0.1
 *
 * 设计要点：
 *   1. 不提供 /system/bin/su 之类的常驻可执行文件，客户端通过抽象 socket 请求提权；
 *   2. socket 使用 abstract namespace（@inksu），文件系统里没有路径，无法被 ls 发现；
 *   3. 用 SO_PEERCRED 校验调用者 uid，不信任客户端自报；
 *   4. 策略文件 /data/adb/inksu/policy：<uid> <allow|deny|ask>
 *   5. ask 模式写入 /data/adb/inksu/pending，管理器写入 .res 决定放行或拒绝。
 *
 * 协议（行协议，命令与输出均 base64，避免转义问题）：
 *   客户端 -> REQ <uid 可忽略> <b64cmd>\n
 *   服务端 -> OK <b64out>\n | DENY\n | ERR <msg>\n
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/types.h>

#define SOCK_NAME "@inksu"
#define BASE_DIR  "/data/adb/inksu"
#define POLICY    BASE_DIR "/policy"
#define PEND_DIR  BASE_DIR "/pending"
#define LOG_FILE  BASE_DIR "/inkd.log"
#define MAX_CMD   8192
#define ASK_WAIT  25

static FILE *g_log;

static void logf_(const char *fmt, ...) {
    if (!g_log) return;
    va_list ap;
    va_start(ap, fmt);
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    fprintf(g_log, "%02d:%02d:%02d ", tm.tm_hour, tm.tm_min, tm.tm_sec);
    vfprintf(g_log, fmt, ap);
    fputc('\n', g_log);
    fflush(g_log);
    va_end(ap);
}

/* ---------- base64 ---------- */
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static char *b64enc(const unsigned char *in, size_t len) {
    size_t olen = 4 * ((len + 2) / 3);
    char *out = malloc(olen + 1);
    if (!out) return NULL;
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

static unsigned char *b64dec(const char *in, size_t *outlen) {
    size_t len = strlen(in), o = 0;
    unsigned char *out = malloc(len / 4 * 3 + 4);
    if (!out) return NULL;
    for (size_t i = 0; i + 3 < len; i += 4) {
        int a = b64val(in[i]), b = b64val(in[i + 1]);
        int c = in[i + 2] == '=' ? -2 : b64val(in[i + 2]);
        int d = in[i + 3] == '=' ? -2 : b64val(in[i + 3]);
        if (a < 0 || b < 0) break;
        out[o++] = (a << 2) | (b >> 4);
        if (c >= 0) out[o++] = ((b & 15) << 4) | (c >> 2);
        if (d >= 0 && c >= 0) out[o++] = ((c & 3) << 6) | d;
    }
    *outlen = o;
    return out;
}

/* ---------- 策略 ---------- */
static int policy_for(uid_t uid) {
    FILE *f = fopen(POLICY, "r");
    char line[128];
    int mode = -1; /* -1 未知 -> ask */
    if (!f) return 2;
    while (fgets(line, sizeof line, f)) {
        unsigned u;
        char m[16];
        if (sscanf(line, "%u %15s", &u, m) == 2 && u == (unsigned)uid) {
            if (!strcmp(m, "allow")) mode = 1;
            else if (!strcmp(m, "deny")) mode = 0;
            else mode = 2;
            break;
        }
    }
    fclose(f);
    return mode;
}

static int wait_decision(const char *id) {
    char path[256];
    snprintf(path, sizeof path, "%s/%s.res", PEND_DIR, id);
    for (int i = 0; i < ASK_WAIT * 4; i++) {
        FILE *f = fopen(path, "r");
        if (f) {
            char buf[16] = {0};
            fgets(buf, sizeof buf, f);
            fclose(f);
            unlink(path);
            return strncmp(buf, "allow", 5) == 0;
        }
        usleep(250000);
    }
    return 0;
}

/* ---------- 执行 ---------- */
static char *run_cmd(const char *cmd, size_t *outlen) {
    int pfd[2];
    if (pipe(pfd) < 0) return NULL;
    pid_t pid = fork();
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], 1);
        dup2(pfd[1], 2);
        close(pfd[1]);
        setgroups(0, NULL);
        setgid(0);
        setuid(0);
        execl("/system/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    close(pfd[1]);
    size_t cap = 4096, len = 0;
    char *buf = malloc(cap);
    for (;;) {
        if (len + 1024 > cap) {
            cap *= 2;
            buf = realloc(buf, cap);
        }
        ssize_t n = read(pfd[0], buf + len, cap - len - 1);
        if (n <= 0) break;
        len += n;
        if (len > 65536) break;
    }
    close(pfd[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    buf[len] = 0;
    *outlen = len;
    return buf;
}

/* ---------- 请求处理 ---------- */
static void serve_client(int fd, uid_t peer) {
    char line[MAX_CMD + 64];
    size_t used = 0;
    while (used < sizeof(line) - 1) {
        ssize_t n = read(fd, line + used, sizeof(line) - 1 - used);
        if (n <= 0) break;
        used += n;
        if (memchr(line, '\n', used)) break;
    }
    line[used] = 0;
    char *nl = strchr(line, '\n');
    if (nl) *nl = 0;

    if (strncmp(line, "REQ ", 4) != 0) {
        dprintf(fd, "ERR bad request\n");
        return;
    }
    char *b64 = strchr(line + 4, ' ');
    if (!b64) {
        dprintf(fd, "ERR missing arg\n");
        return;
    }
    b64++;

    size_t clen = 0;
    unsigned char *cmd = b64dec(b64, &clen);
    if (!cmd) {
        dprintf(fd, "ERR bad b64\n");
        return;
    }
    cmd[clen] = 0;

    int mode = policy_for(peer);
    logf_("req uid=%u mode=%d cmd=%s", (unsigned)peer, mode, (char *)cmd);

    if (mode == 0) {
        dprintf(fd, "DENY\n");
        free(cmd);
        return;
    }
    if (mode == 2) {
        char id[64];
        snprintf(id, sizeof id, "%ld-%u", (long)time(NULL), (unsigned)peer);
        char path[256];
        snprintf(path, sizeof path, "%s/%s.req", PEND_DIR, id);
        FILE *f = fopen(path, "w");
        if (f) {
            fprintf(f, "%s\n", (char *)cmd);
            fclose(f);
        }
        logf_("ask pending id=%s", id);
        if (!wait_decision(id)) {
            dprintf(fd, "DENY\n");
            free(cmd);
            return;
        }
        logf_("ask approved id=%s", id);
    }

    char *out = run_cmd((char *)cmd, &clen);
    char *eo = out ? b64enc((unsigned char *)out, clen) : NULL;
    dprintf(fd, "OK %s\n", eo ? eo : "");
    free(eo);
    free(out);
    free(cmd);
}

int main(void) {
    mkdir(BASE_DIR, 0700);
    mkdir(PEND_DIR, 0700);
    chown(BASE_DIR, 0, 0);
    chmod(BASE_DIR, 0700);
    g_log = fopen(LOG_FILE, "a");

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return 1;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    /* abstract namespace：首字节为 0，长度手工给 */
    strcpy(addr.sun_path + 1, "inksu");
    socklen_t alen = offsetof(struct sockaddr_un, sun_path) + 1 + strlen("inksu");

    unlink("/tmp/inksu");
    if (bind(fd, (struct sockaddr *)&addr, alen) < 0) {
        logf_("bind failed: %s", strerror(errno));
        return 1;
    }
    listen(fd, 8);
    chmod(POLICY, 0600);
    logf_("inkd started, base=%s", BASE_DIR);

    for (;;) {
        int c = accept(fd, NULL, NULL);
        if (c < 0) continue;
        struct ucred cred;
        socklen_t cl = sizeof cred;
        uid_t peer = (getsockopt(c, SOL_SOCKET, SO_PEERCRED, &cred, &cl) == 0) ? cred.uid : 99999;
        serve_client(c, peer);
        close(c);
    }
}
