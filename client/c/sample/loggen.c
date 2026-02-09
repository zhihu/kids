#include <stdio.h>
#include <stdlib.h>
#include <getopt.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/time.h>

#include "hiredis/hiredis.h"

void Usage(const char *program_name) {
  printf("Usage: %s [options]\n"
      "options:\n"
      "  -s, --socket <file>   unix socket of kids\n"
      "  -h, --host <host>     host of kids (at least one of ip and socket must be specified)\n"
      "  -p, --port <port>     port of kids (default is 3388)\n"
      "  -t, --topic <topic>   topic of log send to kids (default is \"loggen\")\n"
      "  -f, --format <fmt>    output format: json or text (default is text)\n"
      "  -r, --rate <rate>     sending rate in msg/s (default is 0, no limit)\n"
      "  -n, --num <num>       number of logs send to kids (default is -1 means infinite)\n"
      "  -q, --quiet           don't print logs on screen\n"
      "  -H, --help            print help and quit\n\n",
      program_name);
  exit(0);
}

const char* const short_options = "s:h:p:t:f:r:n:qH";
const struct option long_options[] = {
  { "socket", required_argument, NULL, 's' },
  { "host", required_argument, NULL, 'h' },
  { "port", required_argument, NULL, 'p' },
  { "topic", required_argument, NULL, 't' },
  { "format", required_argument, NULL, 'f' },
  { "rate", required_argument, NULL, 'r' },
  { "num", required_argument, NULL, 'n' },
  { "quiet", no_argument, NULL, 'q' },
  { "help", no_argument, NULL, 'H' },
  { NULL, 0, NULL, 0 },
};

int main(int argc, char **argv) {
  redisContext *c;
  redisReply *reply;
  const char *socket = NULL;
  const char *ip = "127.0.0.1";
  int port = 3388;
  const char *topic = "loggen";
  const char *format = "text";
  int rate = 0;
  int num = -1;
  int i = 0;
  char logbuf[10240];
  char msgbuf[1024];
  int opt;
  int quiet = 0;
  struct timeval timeout = { 1, 500000 }; // 1.5 seconds
  struct timeval start, end;
  long interval_us = 0;

  while ((opt = getopt_long(argc, argv, short_options, long_options, NULL)) > 0) {
    switch (opt) {
      case 's':
        socket = optarg;
        break;
      case 'h':
        ip = optarg;
        break;
      case 'p':
        port = atoi(optarg);
        break;
      case 't':
        topic = optarg;
        break;
      case 'f':
        if (strcmp(optarg, "json") == 0 || strcmp(optarg, "text") == 0) {
            format = optarg;
        } else {
            fprintf(stderr, "Invalid format: %s. Must be 'json' or 'text'.\n", optarg);
            exit(1);
        }
        break;
      case 'r':
        rate = atoi(optarg);
        if (rate < 0) {
            fprintf(stderr, "Invalid rate: %s. Must be >= 0.\n", optarg);
            exit(1);
        }
        break;
      case 'n':
        num = atoi(optarg);
        break;
      case 'q':
        quiet = 1;
        break;
      case 'H':
      default:
        Usage(argv[0]);
    }
  }

  if (socket == NULL && ip == NULL) {
    Usage(argv[0]);
  }

  if (socket) {
    c = redisConnectUnixWithTimeout(socket, timeout);
  } else {
    c = redisConnectWithTimeout((char*)ip, port, timeout);
  }
  if (c->err) {
    printf("Connection error: %s\n", c->errstr);
    exit(1);
  }

  if (rate > 0) {
      interval_us = 1000000 / rate;
  }

  while (i < num || num == -1) {
    gettimeofday(&start, NULL);
    i++;
    
    /* Construct base message */
    snprintf(msgbuf, sizeof(msgbuf), "sn %6d", i);

    /* Format message */
    if (strcmp(format, "json") == 0) {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        long long timestamp = (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
        snprintf(logbuf, sizeof(logbuf), "{\"timestamp\": %lld, \"message\": \"%s\"}", timestamp, msgbuf);
    } else {
        strcpy(logbuf, msgbuf);
    }

    /* log to kids */
    reply = redisCommand(c, "PUBLISH %s %s", topic, logbuf);
    
    if (reply) {
      if (!quiet) printf("LOG %s : %s\n", logbuf, reply->str);
      freeReplyObject(reply);
    } else {
      printf("LOG %s : failed\n", logbuf);
      return -1;
    }

    if (interval_us > 0) {
        gettimeofday(&end, NULL);
        long elapsed = (end.tv_sec - start.tv_sec) * 1000000 + (end.tv_usec - start.tv_usec);
        if (elapsed < interval_us) {
            usleep(interval_us - elapsed);
        }
    }
  }

  redisFree(c);
  return 0;
}
