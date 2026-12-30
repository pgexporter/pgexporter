/*
 * Copyright (C) 2026 The pgexporter community
 *
 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this list
 * of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice, this
 * list of conditions and the following disclaimer in the documentation and/or other
 * materials provided with the distribution.
 *
 * 3. Neither the name of the copyright holder nor the names of its contributors may
 * be used to endorse or promote products derived from this software without specific
 * prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL
 * THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT
 * OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
 * TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 */

/*
 * Exercises pgexporter_local_history_http() end-to-end (path routing, query-param
 * parsing, SQLite lookup, JSON encoding) without a live daemon: each test
 * binds an ephemeral loopback TCP listener, forks a child that accepts the
 * one connection and calls pgexporter_local_history_http(NULL, fd) directly on it,
 * while the parent drives the request with the same HTTP client library
 * test_http.c uses (pgexporter_http_create/pgexporter_http_invoke). This
 * mirrors how main.c invokes the same function from a forked per-connection
 * worker, just without main.c's own accept loop around it, and lets us reuse
 * the client's request building/response parsing instead of hand-rolling it.
 */

#include <pgexporter.h>
#include <bridge.h>
#include <bridge_history.h>
#include <console.h>
#include <history.h>
#include <local_history.h>
#include <http.h>
#include <http_server.h>
#include <memory.h>
#include <shmem.h>
#include <utils.h>

#include <mctf.h>
#include <tscommon.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char db_path[MAX_PATH];

static void
unlink_db(const char* path)
{
   char sibling[MAX_PATH];

   if (path == NULL || path[0] == '\0')
   {
      return;
   }

   unlink(path);

   pgexporter_snprintf(sibling, MAX_PATH, "%s-wal", path);
   unlink(sibling);
   pgexporter_snprintf(sibling, MAX_PATH, "%s-shm", path);
   unlink(sibling);
   pgexporter_snprintf(sibling, MAX_PATH, "%s-journal", path);
   unlink(sibling);
}

static void
make_record(struct history_record* r, time_t ts, const char* server,
            const char* metric, const char* labels, double value)
{
   memset(r, 0, sizeof(*r));
   r->ts = ts;
   if (server)
   {
      pgexporter_snprintf(r->server, MISC_LENGTH, "%s", server);
   }
   if (metric)
   {
      pgexporter_snprintf(r->metric, PROMETHEUS_LENGTH, "%s", metric);
   }
   r->labels = (char*)labels;
   r->value = value;
}

/* Bind an ephemeral loopback TCP listener and report the port the kernel picked. */
static int
create_loopback_listener(int* out_port)
{
   int fd;
   struct sockaddr_in addr;
   socklen_t addr_len = sizeof(addr);

   fd = socket(AF_INET, SOCK_STREAM, 0);
   if (fd < 0)
   {
      return -1;
   }

   memset(&addr, 0, sizeof(addr));
   addr.sin_family = AF_INET;
   addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
   addr.sin_port = 0;

   if (bind(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 || listen(fd, 1) != 0)
   {
      close(fd);
      return -1;
   }

   if (getsockname(fd, (struct sockaddr*)&addr, &addr_len) != 0)
   {
      close(fd);
      return -1;
   }

   *out_port = ntohs(addr.sin_port);
   return fd;
}

/* Fork a child that accepts the single incoming connection and serves it via
 * pgexporter_local_history_http(NULL, fd), while the parent issues `path` as a GET
 * through the real HTTP client and returns the response (caller destroys via
 * pgexporter_http_response_destroy). Returns PGEXPORTER_HTTP_STATUS_OK/ERROR. */
static int
do_http_get_with(void (*serve_fn)(SSL* ssl, int fd), const char* path, struct http_response** out_response)
{
   int listen_fd = -1;
   int port = 0;
   pid_t pid;
   int ret = PGEXPORTER_HTTP_STATUS_ERROR;
   struct http* connection = NULL;
   struct http_request* request = NULL;

   listen_fd = create_loopback_listener(&port);
   if (listen_fd < 0)
   {
      return PGEXPORTER_HTTP_STATUS_ERROR;
   }

   pid = fork();
   if (pid < 0)
   {
      close(listen_fd);
      return PGEXPORTER_HTTP_STATUS_ERROR;
   }

   if (pid == 0)
   {
      int client_fd = accept(listen_fd, NULL, NULL);

      close(listen_fd);
      if (client_fd < 0)
      {
         _exit(1);
      }
      serve_fn(NULL, client_fd);
      _exit(1);
   }

   close(listen_fd);

   if (pgexporter_http_create("127.0.0.1", port, false, NULL, NULL, NULL, &connection) != PGEXPORTER_HTTP_STATUS_OK)
   {
      waitpid(pid, NULL, 0);
      return PGEXPORTER_HTTP_STATUS_ERROR;
   }

   if (pgexporter_http_request_create(PGEXPORTER_HTTP_GET, (char*)path, &request) != PGEXPORTER_HTTP_STATUS_OK)
   {
      pgexporter_http_destroy(connection);
      waitpid(pid, NULL, 0);
      return PGEXPORTER_HTTP_STATUS_ERROR;
   }

   ret = pgexporter_http_invoke(connection, request, out_response);

   pgexporter_http_request_destroy(request);
   pgexporter_http_destroy(connection);
   waitpid(pid, NULL, 0);

   return ret;
}

static int
do_http_get(const char* path, struct http_response** out_response)
{
   return do_http_get_with(pgexporter_local_history_http, path, out_response);
}

MCTF_TEST_SETUP(history_http)
{
   struct configuration* config;

   pgexporter_test_config_save();
   pgexporter_memory_init();

   config = (struct configuration*)shmem;
   config->history_backend = HISTORY_BACKEND_SQLITE;

   pgexporter_snprintf(db_path, MAX_PATH, "/tmp/pgexporter-test/history-http-%d.db", (int)getpid());
   unlink_db(db_path);
   pgexporter_snprintf(config->history_path, MAX_PATH, "%s", db_path);

   pgexporter_history_create(pgexporter_local_history_store());
}

MCTF_TEST_TEARDOWN(history_http)
{
   pgexporter_history_shutdown();
   unlink_db(db_path);
   db_path[0] = '\0';
   pgexporter_memory_destroy();
   pgexporter_test_config_restore();
}

MCTF_TEST(test_history_http_valid_query_returns_200_json)
{
   struct history_record in[2];
   struct http_response* response = NULL;
   char path[256];
   char* body = NULL;
   time_t now = time(NULL);

   MCTF_ASSERT_INT_EQ(pgexporter_history_init(pgexporter_local_history_store()), 0, cleanup, "init failed");
   make_record(&in[0], now, "srv1", "pg_up", "server=\"srv1\"", 1.0);
   make_record(&in[1], now, "srv1", "pg_up", "server=\"srv1\"", 1.0);
   MCTF_ASSERT_INT_EQ(pgexporter_history_write_batch(in, 2), 0, cleanup, "write_batch failed");
   MCTF_ASSERT_INT_EQ(pgexporter_history_shutdown(), 0, cleanup, "shutdown before request failed");

   pgexporter_snprintf(path, sizeof(path), "/history/pg_up?timestamp=%ld&duration=10", (long)now);

   MCTF_ASSERT_INT_EQ(do_http_get(path, &response), PGEXPORTER_HTTP_STATUS_OK, cleanup,
                      "HTTP request failed at the transport layer");
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "no response object returned");
   MCTF_ASSERT_INT_EQ(response->status_code, 200, cleanup, "expected 200, got %d", response->status_code);

   body = (char*)response->payload.data;
   MCTF_ASSERT_PTR_NONNULL(body, cleanup, "expected a response body");
   MCTF_ASSERT_PTR_NONNULL(strstr(body, "\"metric\": \"pg_up\""), cleanup,
                           "expected metric field in body: %s", body);
   MCTF_ASSERT_PTR_NONNULL(strstr(body, "\"server\": \"srv1\""), cleanup,
                           "expected server field in body: %s", body);
   MCTF_ASSERT_PTR_NONNULL(strchr(body, '['), cleanup, "expected a JSON array body");

cleanup:
   pgexporter_http_response_destroy(response);
   MCTF_FINISH();
}

MCTF_TEST(test_history_http_no_matching_rows_returns_empty_array)
{
   struct http_response* response = NULL;
   char* body = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_history_init(pgexporter_local_history_store()), 0, cleanup, "init failed");
   MCTF_ASSERT_INT_EQ(pgexporter_history_shutdown(), 0, cleanup, "shutdown before request failed");

   MCTF_ASSERT_INT_EQ(do_http_get("/history/does_not_exist", &response), PGEXPORTER_HTTP_STATUS_OK, cleanup,
                      "HTTP request failed at the transport layer");
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "no response object returned");
   MCTF_ASSERT_INT_EQ(response->status_code, 200, cleanup, "expected 200, got %d", response->status_code);

   body = (char*)response->payload.data;
   MCTF_ASSERT_PTR_NONNULL(body, cleanup, "expected a response body");
   MCTF_ASSERT_PTR_NONNULL(strstr(body, "[]"), cleanup, "expected an empty JSON array, got: %s", body);
   MCTF_ASSERT(strstr(body, "\"metric\"") == NULL, cleanup, "expected no records for an unknown metric");

cleanup:
   pgexporter_http_response_destroy(response);
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_history_http_missing_metric_returns_400)
{
   struct http_response* response = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_history_init(pgexporter_local_history_store()), 0, cleanup, "init failed");
   MCTF_ASSERT_INT_EQ(pgexporter_history_shutdown(), 0, cleanup, "shutdown before request failed");

   MCTF_ASSERT_INT_EQ(do_http_get("/history/", &response), PGEXPORTER_HTTP_STATUS_OK, cleanup,
                      "HTTP request failed at the transport layer");
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "no response object returned");
   MCTF_ASSERT_INT_EQ(response->status_code, 400, cleanup, "expected 400, got %d", response->status_code);

cleanup:
   pgexporter_http_response_destroy(response);
   MCTF_FINISH();
}

MCTF_TEST(test_history_http_unknown_path_returns_404)
{
   struct http_response* response = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_history_init(pgexporter_local_history_store()), 0, cleanup, "init failed");
   MCTF_ASSERT_INT_EQ(pgexporter_history_shutdown(), 0, cleanup, "shutdown before request failed");

   MCTF_ASSERT_INT_EQ(do_http_get("/not-history", &response), PGEXPORTER_HTTP_STATUS_OK, cleanup,
                      "HTTP request failed at the transport layer");
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "no response object returned");
   MCTF_ASSERT_INT_EQ(response->status_code, 404, cleanup, "expected 404, got %d", response->status_code);

cleanup:
   pgexporter_http_response_destroy(response);
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_history_http_non_numeric_timestamp_returns_400)
{
   struct http_response* response = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_history_init(pgexporter_local_history_store()), 0, cleanup, "init failed");
   MCTF_ASSERT_INT_EQ(pgexporter_history_shutdown(), 0, cleanup, "shutdown before request failed");

   MCTF_ASSERT_INT_EQ(do_http_get("/history/pg_up?timestamp=not-a-number", &response), PGEXPORTER_HTTP_STATUS_OK,
                      cleanup, "HTTP request failed at the transport layer");
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "no response object returned");
   MCTF_ASSERT_INT_EQ(response->status_code, 400, cleanup, "expected 400, got %d", response->status_code);

cleanup:
   pgexporter_http_response_destroy(response);
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_history_http_non_numeric_duration_returns_400)
{
   struct http_response* response = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_history_init(pgexporter_local_history_store()), 0, cleanup, "init failed");
   MCTF_ASSERT_INT_EQ(pgexporter_history_shutdown(), 0, cleanup, "shutdown before request failed");

   MCTF_ASSERT_INT_EQ(do_http_get("/history/pg_up?duration=not-a-number", &response), PGEXPORTER_HTTP_STATUS_OK,
                      cleanup, "HTTP request failed at the transport layer");
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "no response object returned");
   MCTF_ASSERT_INT_EQ(response->status_code, 400, cleanup, "expected 400, got %d", response->status_code);

cleanup:
   pgexporter_http_response_destroy(response);
   MCTF_FINISH();
}

MCTF_TEST(test_history_http_zero_duration_zero_width_window)
{
   struct history_record in[2];
   struct http_response* response = NULL;
   char path[256];
   char* body = NULL;
   time_t now = time(NULL);

   MCTF_ASSERT_INT_EQ(pgexporter_history_init(pgexporter_local_history_store()), 0, cleanup, "init failed");
   /* One row exactly at `now`, one a second before it: with duration=0 the
    * query window collapses to [now, now], so only the exact-match row should
    * come back. */
   make_record(&in[0], now, "s", "zero_window_metric", "", 1.0);
   make_record(&in[1], now - 1, "s", "zero_window_metric", "", 2.0);
   MCTF_ASSERT_INT_EQ(pgexporter_history_write_batch(in, 2), 0, cleanup, "write_batch failed");
   MCTF_ASSERT_INT_EQ(pgexporter_history_shutdown(), 0, cleanup, "shutdown before request failed");

   pgexporter_snprintf(path, sizeof(path), "/history/zero_window_metric?timestamp=%ld&duration=0", (long)now);

   MCTF_ASSERT_INT_EQ(do_http_get(path, &response), PGEXPORTER_HTTP_STATUS_OK, cleanup,
                      "HTTP request failed at the transport layer");
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "no response object returned");
   MCTF_ASSERT_INT_EQ(response->status_code, 200, cleanup, "expected 200, got %d", response->status_code);

   body = (char*)response->payload.data;
   MCTF_ASSERT_PTR_NONNULL(body, cleanup, "expected a response body");
   MCTF_ASSERT_PTR_NONNULL(strstr(body, "\"value\": 1.000000"), cleanup,
                           "expected only the exact-timestamp row in a zero-width window: %s", body);
   MCTF_ASSERT(strstr(body, "\"value\": 2.000000") == NULL, cleanup,
               "row outside a zero-width window should not be returned: %s", body);

cleanup:
   pgexporter_http_response_destroy(response);
   MCTF_FINISH();
}

/* #857: the console may scrape the local listener, but must never register it. */
MCTF_TEST(test_console_preserves_empty_bridge)
{
   struct configuration* config = (struct configuration*)shmem;
   struct http_response* response = NULL;
   struct endpoint original;
   int listener = -1;
   pid_t pid = -1;

   /* The regular HTTP suite may already have stopped the test daemon. */
   listener = create_loopback_listener(&config->metrics);
   MCTF_ASSERT(listener >= 0, cleanup, "failed to bind metrics listener");
   pgexporter_snprintf(config->host, sizeof(config->host), "127.0.0.1");
   config->number_of_endpoints = 0;
   memcpy(&original, &config->endpoints[0], sizeof(original));

   pid = fork();
   MCTF_ASSERT(pid >= 0, cleanup, "failed to fork metrics listener");
   if (pid == 0)
   {
      const char metrics[] = "# HELP pgexporter_state State\n# TYPE pgexporter_state gauge\npgexporter_state 1\n";
      struct http_server_request* request = NULL;
      int fd;

      alarm(5);
      fd = accept(listener, NULL, NULL);
      if (fd < 0 || pgexporter_http_server_parse(NULL, fd, &request) != MESSAGE_STATUS_OK)
      {
         _exit(1);
      }
      pgexporter_http_server_request_destroy(request);
      pgexporter_http_respond_ok(NULL, fd, "text/plain", metrics, sizeof(metrics) - 1);
      close(fd);
      _exit(0);
   }

   MCTF_ASSERT_INT_EQ(do_http_get_with(pgexporter_console, "/", &response), PGEXPORTER_HTTP_STATUS_OK,
                      cleanup, "console request failed");
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "missing console response");
   MCTF_ASSERT_INT_EQ(response->status_code, 200, cleanup, "expected console to use local metrics");
   MCTF_ASSERT_INT_EQ(config->number_of_endpoints, 0, cleanup, "console registered a bridge endpoint");
   MCTF_ASSERT_INT_EQ(memcmp(&original, &config->endpoints[0], sizeof(original)), 0, cleanup,
                      "console overwrote endpoint zero");

cleanup:
   if (listener >= 0)
   {
      close(listener);
   }
   if (pid > 0)
   {
      waitpid(pid, NULL, 0);
   }
   pgexporter_http_response_destroy(response);
   MCTF_FINISH();
}

MCTF_TEST(test_unconfigured_bridge_returns_404)
{
   struct configuration* config = (struct configuration*)shmem;
   struct http_response* response = NULL;
   void (*listeners[])(SSL*, int) = {pgexporter_bridge, pgexporter_bridge_json};
   const char* paths[] = {"/", "/index.html", "/metrics"};

   config->number_of_endpoints = 0;
   for (size_t i = 0; i < sizeof(listeners) / sizeof(listeners[0]); i++)
   {
      for (size_t j = 0; j < sizeof(paths) / sizeof(paths[0]); j++)
      {
         MCTF_ASSERT_INT_EQ(do_http_get_with(listeners[i], paths[j], &response), PGEXPORTER_HTTP_STATUS_OK,
                            cleanup, "bridge request failed for %s", paths[j]);
         MCTF_ASSERT_PTR_NONNULL(response, cleanup, "missing bridge response");
         MCTF_ASSERT_INT_EQ(response->status_code, 404, cleanup, "expected 404 for %s, got %d",
                            paths[j], response->status_code);
         pgexporter_http_response_destroy(response);
         response = NULL;
      }
   }

cleanup:
   pgexporter_http_response_destroy(response);
   MCTF_FINISH();
}

MCTF_TEST(test_history_http_bridge_serves_bridge_store)
{
   struct configuration* config = (struct configuration*)shmem;
   struct history_record in[1];
   struct http_response* response = NULL;
   char bridge_db[MAX_PATH];
   char path[256];
   char* body = NULL;
   time_t now = time(NULL);

   pgexporter_snprintf(bridge_db, sizeof(bridge_db), "/tmp/pgexporter-test/history-http-bridge-%d.db", (int)getpid());
   unlink_db(bridge_db);
   config->bridge_history_backend = HISTORY_BACKEND_SQLITE;
   pgexporter_snprintf(config->bridge_history_path, MAX_PATH, "%s", bridge_db);

   MCTF_ASSERT_INT_EQ(pgexporter_history_create(pgexporter_bridge_history_store()), 0, cleanup, "bridge create failed");
   MCTF_ASSERT_INT_EQ(pgexporter_history_init(pgexporter_bridge_history_store()), 0, cleanup, "bridge init failed");
   make_record(&in[0], now, "primary", "pg_up", "endpoint=\"node:5001\",server=\"primary\"", 1.0);
   MCTF_ASSERT_INT_EQ(pgexporter_history_write_batch(in, 1), 0, cleanup, "bridge write failed");
   MCTF_ASSERT_INT_EQ(pgexporter_history_shutdown(), 0, cleanup, "shutdown before request failed");

   pgexporter_snprintf(path, sizeof(path), "/history/pg_up?timestamp=%ld&duration=10", (long)now);

   MCTF_ASSERT_INT_EQ(do_http_get_with(pgexporter_bridge_history_http, path, &response), PGEXPORTER_HTTP_STATUS_OK,
                      cleanup, "HTTP request failed at the transport layer");
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "no response object returned");
   MCTF_ASSERT_INT_EQ(response->status_code, 200, cleanup, "expected 200, got %d", response->status_code);

   body = (char*)response->payload.data;
   MCTF_ASSERT_PTR_NONNULL(body, cleanup, "expected a response body");
   MCTF_ASSERT_PTR_NONNULL(strstr(body, "node:5001"), cleanup, "expected the bridge row: %s", body);

   pgexporter_http_response_destroy(response);
   response = NULL;

   MCTF_ASSERT_INT_EQ(do_http_get(path, &response), PGEXPORTER_HTTP_STATUS_OK, cleanup,
                      "HTTP request failed at the transport layer");
   body = (char*)response->payload.data;
   MCTF_ASSERT(body == NULL || strstr(body, "node:5001") == NULL, cleanup,
               "the local history API must not serve bridge rows: %s", body);

cleanup:
   pgexporter_http_response_destroy(response);
   unlink_db(bridge_db);
   MCTF_FINISH();
}

static void
serve_chunked_nul_response(SSL* ssl, int fd)
{
   static const char resp[] = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHe\0lo\r\n0\r\n\r\n";
   ssize_t off = 0;
   ssize_t len = (ssize_t)(sizeof(resp) - 1);

   (void)ssl;
   while (off < len)
   {
      ssize_t n = write(fd, resp + off, (size_t)(len - off));
      if (n <= 0)
      {
         break;
      }
      off += n;
   }
   close(fd);
}

MCTF_TEST(test_http_response_body_with_nul_byte)
{
   struct http_response* response = NULL;
   static const char expected[] = {'H', 'e', '\0', 'l', 'o'};

   MCTF_ASSERT_INT_EQ(do_http_get_with(serve_chunked_nul_response, "/nul", &response), PGEXPORTER_HTTP_STATUS_OK,
                      cleanup, "HTTP request with NUL byte in chunked body failed");
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "no response object returned");
   MCTF_ASSERT_INT_EQ(response->status_code, 200, cleanup, "expected 200, got %d", response->status_code);
   MCTF_ASSERT_INT_EQ((int)response->payload.data_size, (int)sizeof(expected), cleanup,
                      "expected payload size %zu, got %zu", sizeof(expected), response->payload.data_size);
   MCTF_ASSERT_PTR_NONNULL(response->payload.data, cleanup, "expected payload data");
   MCTF_ASSERT(memcmp(response->payload.data, expected, sizeof(expected)) == 0, cleanup,
               "payload bytes mismatch");

cleanup:
   pgexporter_http_response_destroy(response);
   MCTF_FINISH();
}
