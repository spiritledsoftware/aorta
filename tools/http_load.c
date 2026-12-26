/*
 * tools/http_load.c — Zero-dependency POSIX multi-threaded HTTP/1.1 keep-alive load generator
 *
 * Used by tools/bench_release.py to measure apples-to-apples sustained HTTP/1.1 server throughput
 * (req/s, p50/p99 latency in ms, error count) without requiring external tools like oha or wrk.
 *
 * Compile: cc -O3 -pthread tools/http_load.c -o target/http_load
 * Usage:   ./target/http_load <port> [connections=16] [duration_sec=3.0] [path=/]
 * Output:  <req_per_sec> <elapsed_ms> <ok_reqs> <errors> <p50_ms> <p99_ms>
 */

#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define MAX_SAMPLES_PER_THREAD 32768

typedef struct {
  int port;
  const char *path;
  double duration_s;
  uint64_t ok_reqs;
  uint64_t errors;
  double *lat_us;
  size_t lat_count;
} WorkerArg;

static double now_sec(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static int connect_local(int port) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return -1;
  int one = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_port = htons((uint16_t)port);
  inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
  if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
    close(fd);
    return -1;
  }
  return fd;
}

static char *find_ci(char *hay, char *end, const char *needle) {
  size_t nlen = strlen(needle);
  for (char *p = hay; p + nlen <= end; p++) {
    if (strncasecmp(p, needle, nlen) == 0) return p;
  }
  return NULL;
}

static void *worker_fn(void *argp) {
  WorkerArg *w = (WorkerArg *)argp;
  char req[512];
  int req_len = snprintf(
      req, sizeof(req),
      "GET %s HTTP/1.1\r\n"
      "Host: 127.0.0.1:%d\r\n"
      "Connection: keep-alive\r\n"
      "Accept-Encoding: identity\r\n"
      "\r\n",
      w->path, w->port);

  char buf[16384];
  int fd = connect_local(w->port);
  double end_t = now_sec() + w->duration_s;

  while (now_sec() < end_t) {
    if (fd < 0) {
      fd = connect_local(w->port);
      if (fd < 0) {
        w->errors++;
        usleep(1000);
        continue;
      }
    }
    double t_req = now_sec();
    ssize_t s = send(fd, req, (size_t)req_len, 0);
    if (s != req_len) {
      close(fd);
      fd = -1;
      w->errors++;
      continue;
    }

    size_t got = 0;
    int header_end = -1;
    long content_len = -1;
    int is_chunked = 0;
    int close_conn = 0;
    int status_ok = 0;

    while (1) {
      ssize_t r = recv(fd, buf + got, sizeof(buf) - 1 - got, 0);
      if (r <= 0) {
        close(fd);
        fd = -1;
        w->errors++;
        break;
      }
      got += (size_t)r;
      buf[got] = '\0';

      if (header_end < 0) {
        char *hend = strstr(buf, "\r\n\r\n");
        if (hend) {
          header_end = (int)(hend - buf) + 4;
          status_ok = (strncmp(buf, "HTTP/1.1 200", 12) == 0 ||
                       strncmp(buf, "HTTP/1.0 200", 12) == 0);
          char *cl = find_ci(buf, hend, "content-length:");
          if (cl) content_len = strtol(cl + 15, NULL, 10);
          char *te = find_ci(buf, hend, "transfer-encoding:");
          if (te && find_ci(te, hend, "chunked")) is_chunked = 1;
          char *cn = find_ci(buf, hend, "connection:");
          if (cn && find_ci(cn, hend, "close")) close_conn = 1;
        }
      }

      if (header_end >= 0) {
        int done = 0;
        if (content_len >= 0 && (long)(got - (size_t)header_end) >= content_len) {
          done = 1;
        } else if (is_chunked && strstr(buf + header_end, "0\r\n\r\n")) {
          done = 1;
        }
        if (done) {
          if (status_ok) {
            w->ok_reqs++;
            if (w->lat_count < MAX_SAMPLES_PER_THREAD) {
              w->lat_us[w->lat_count++] = (now_sec() - t_req) * 1e6;
            }
          } else {
            w->errors++;
          }
          if (close_conn) {
            close(fd);
            fd = -1;
          }
          break;
        }
      }

      if (got >= sizeof(buf) - 1) {
        close(fd);
        fd = -1;
        w->errors++;
        break;
      }
    }
  }
  if (fd >= 0) close(fd);
  return NULL;
}

static int cmp_double(const void *a, const void *b) {
  double da = *(const double *)a;
  double db = *(const double *)b;
  return (da > db) - (da < db);
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "Usage: %s <port> [conns] [duration_s] [path]\n", argv[0]);
    return 1;
  }
  int port = atoi(argv[1]);
  int conns = argc > 2 ? atoi(argv[2]) : 16;
  double dur = argc > 3 ? atof(argv[3]) : 3.0;
  const char *path = argc > 4 ? argv[4] : "/";

  pthread_t *th = calloc((size_t)conns, sizeof(pthread_t));
  WorkerArg *args = calloc((size_t)conns, sizeof(WorkerArg));
  for (int i = 0; i < conns; i++) {
    args[i].port = port;
    args[i].path = path;
    args[i].duration_s = dur;
    args[i].lat_us = malloc(MAX_SAMPLES_PER_THREAD * sizeof(double));
  }

  double t0 = now_sec();
  for (int i = 0; i < conns; i++) {
    pthread_create(&th[i], NULL, worker_fn, &args[i]);
  }

  uint64_t total_ok = 0, total_err = 0;
  size_t total_lat = 0;
  for (int i = 0; i < conns; i++) {
    pthread_join(th[i], NULL);
    total_ok += args[i].ok_reqs;
    total_err += args[i].errors;
    total_lat += args[i].lat_count;
  }
  double elapsed = now_sec() - t0;

  double p50_ms = 0.0, p99_ms = 0.0;
  if (total_lat > 0) {
    double *all = malloc(total_lat * sizeof(double));
    size_t off = 0;
    for (int i = 0; i < conns; i++) {
      memcpy(all + off, args[i].lat_us, args[i].lat_count * sizeof(double));
      off += args[i].lat_count;
    }
    qsort(all, total_lat, sizeof(double), cmp_double);
    p50_ms = all[(size_t)(total_lat * 0.50)] / 1000.0;
    p99_ms = all[(size_t)(total_lat * 0.99)] / 1000.0;
    free(all);
  }

  for (int i = 0; i < conns; i++) free(args[i].lat_us);
  free(args);
  free(th);

  printf("%.1f %.1f %llu %llu %.3f %.3f\n",
         (double)total_ok / elapsed,
         elapsed * 1000.0,
         (unsigned long long)total_ok,
         (unsigned long long)total_err,
         p50_ms,
         p99_ms);
  return 0;
}
