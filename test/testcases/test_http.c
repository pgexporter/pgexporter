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

#include <pgexporter.h>
#include <utils.h>
#include <configuration.h>
#include <http.h>
#include <http_server.h>
#include <json.h>
#include <management.h>
#include <network.h>
#include <shmem.h>
#include <tsclient.h>
#include <tscommon.h>
#include <utils.h>

#include <mctf.h>
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static int validate_metrics_response(char* response_body, const char* metric_pattern);

struct metrics_write_cb_context
{
   char* data;
   size_t data_size;
};

static size_t collect_metrics_write_cb(void* buffer, size_t size, void* userdata);

static size_t
collect_metrics_write_cb(void* buffer, size_t size, void* userdata)
{
   struct metrics_write_cb_context* context = (struct metrics_write_cb_context*)userdata;
   char* data;

   if (context == NULL)
   {
      return 0;
   }

   data = realloc(context->data, context->data_size + size + 1);
   if (data == NULL)
   {
      return 0;
   }

   memcpy(data + context->data_size, buffer, size);
   context->data = data;
   context->data_size += size;
   context->data[context->data_size] = '\0';

   return size;
}

MCTF_TEST(test_http_metrics)
{
   struct http* connection = NULL;
   struct http_request* request = NULL;
   struct http_response* response = NULL;
   struct configuration* config;
   char* response_body = NULL;
   int ret;

   pgexporter_test_setup();

   config = (struct configuration*)shmem;

   ret = pgexporter_http_create("localhost", config->metrics, false, NULL, NULL, NULL, &connection);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to connect to HTTP endpoint localhost:%d", config->metrics);

   ret = pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/metrics", &request);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to create HTTP request");

   ret = pgexporter_http_invoke(connection, request, &response);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to execute HTTP GET /metrics");

   MCTF_ASSERT_PTR_NONNULL(response->payload.data, cleanup, "HTTP response body is NULL");

   response_body = strdup((char*)response->payload.data);
   MCTF_ASSERT_PTR_NONNULL(response_body, cleanup, "Failed to duplicate response body");
   MCTF_ASSERT(strlen(response_body) > 0, cleanup, "Response body is empty");
   MCTF_ASSERT(strstr(response_body, "# HELP pgexporter_state The state of pgexporter\n") != NULL,
               cleanup, "Missing Prometheus HELP line");
   MCTF_ASSERT(strstr(response_body, "# TYPE pgexporter_state gauge\n") != NULL,
               cleanup, "Missing Prometheus TYPE line");

   ret = validate_metrics_response(response_body, "pgexporter_state 1");
   MCTF_ASSERT(ret == 0, cleanup, "HTTP metrics response validation failed");

   free(response_body);
   response_body = NULL;
   pgexporter_http_response_destroy(response);
   response = NULL;
   pgexporter_http_request_destroy(request);
   request = NULL;
   pgexporter_http_destroy(connection);
   connection = NULL;
cleanup:
   if (response_body)
      free(response_body);
   if (response)
      pgexporter_http_response_destroy(response);
   if (request)
      pgexporter_http_request_destroy(request);
   if (connection)
      pgexporter_http_destroy(connection);
   pgexporter_test_teardown();
   MCTF_FINISH();
}

static int
fetch_metrics_payload(char** body, size_t* body_size)
{
   struct configuration* config = (struct configuration*)shmem;
   struct http* connection = NULL;
   struct http_request* request = NULL;
   struct http_response* response = NULL;
   int ret = 1;

   *body = NULL;
   *body_size = 0;

   if (pgexporter_http_create("localhost", config->metrics, false, NULL, NULL, NULL, &connection) != 0)
   {
      goto done;
   }

   if (pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/metrics", &request) != 0)
   {
      goto done;
   }

   if (pgexporter_http_invoke(connection, request, &response) != PGEXPORTER_HTTP_STATUS_OK ||
       response == NULL || response->payload.data == NULL)
   {
      goto done;
   }

   *body = malloc(response->payload.data_size + 1);
   if (*body == NULL)
   {
      goto done;
   }

   memcpy(*body, response->payload.data, response->payload.data_size);
   (*body)[response->payload.data_size] = '\0';
   *body_size = response->payload.data_size;
   ret = 0;

done:
   pgexporter_http_response_destroy(response);
   pgexporter_http_request_destroy(request);
   pgexporter_http_destroy(connection);
   return ret;
}

MCTF_TEST(test_http_metrics_cache_reuse)
{
   struct configuration* config;
   char* first = NULL;
   char* second = NULL;
   size_t first_size = 0;
   size_t second_size = 0;

   pgexporter_test_setup();

   config = (struct configuration*)shmem;

   if (!pgexporter_time_is_valid(config->metrics_cache_max_age))
   {
      MCTF_SKIP("metrics cache is disabled; set metrics_cache_max_age to exercise the cache-hit path");
   }

   MCTF_ASSERT(config->metrics_cache_max_size > 0, cleanup, "metrics cache size is zero");

   MCTF_ASSERT(fetch_metrics_payload(&first, &first_size) == 0, cleanup, "first GET /metrics failed");
   MCTF_ASSERT(first_size > 0, cleanup, "first GET /metrics returned an empty body");
   MCTF_ASSERT(first_size < config->metrics_cache_max_size, cleanup,
               "metrics body (%zu bytes) must fit the cache (%zu bytes) so the second request is served from it",
               first_size, config->metrics_cache_max_size);

   MCTF_ASSERT(fetch_metrics_payload(&second, &second_size) == 0, cleanup, "second GET /metrics failed");

   MCTF_ASSERT(second_size == first_size, cleanup,
               "cached body size (%zu) differs from the fresh body size (%zu)", second_size, first_size);
   MCTF_ASSERT(memcmp(first, second, first_size) == 0, cleanup, "cached body differs from the fresh body");
   MCTF_ASSERT(strstr(second, "# HELP pgexporter_state The state of pgexporter\n") != NULL, cleanup,
               "cached body is missing the Prometheus HELP line");

cleanup:
   free(first);
   free(second);
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_http_bridge_endpoint)
{
   struct http* connection = NULL;
   struct http_request* request = NULL;
   struct http_response* response = NULL;
   struct configuration* config;
   struct metrics_write_cb_context write_context = {0};
   char* response_body = NULL;
   int ret;

   pgexporter_test_setup();

   config = (struct configuration*)shmem;

   MCTF_ASSERT(config->bridge > 0, cleanup, "Bridge port not configured");

   ret = pgexporter_http_create("localhost", config->bridge, false, NULL, NULL, NULL, &connection);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to connect to bridge endpoint localhost:%d", config->bridge);

   ret = pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/metrics", &request);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to create HTTP request");

   response = calloc(1, sizeof(struct http_response));
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "Failed to allocate HTTP response");
   response->write_cb = collect_metrics_write_cb;
   response->write_userdata = &write_context;

   ret = pgexporter_http_invoke(connection, request, &response);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to execute HTTP GET /metrics");

   MCTF_ASSERT_PTR_NONNULL(write_context.data, cleanup, "HTTP response body is NULL");

   response_body = strdup(write_context.data);
   MCTF_ASSERT_PTR_NONNULL(response_body, cleanup, "Failed to duplicate response body");
   MCTF_ASSERT(strlen(response_body) > 0, cleanup, "Response body is empty");
   MCTF_ASSERT(strstr(response_body, "# HELP pgexporter_state The state of pgexporter\n") != NULL,
               cleanup, "Missing Prometheus HELP line");
   MCTF_ASSERT(strstr(response_body, "# TYPE pgexporter_state gauge\n") != NULL,
               cleanup, "Missing Prometheus TYPE line");

   ret = validate_metrics_response(response_body, "pgexporter_state{endpoint=");
   MCTF_ASSERT(ret == 0, cleanup, "HTTP bridge metrics response validation failed");

   free(write_context.data);
   write_context.data = NULL;
   free(response_body);
   response_body = NULL;
   pgexporter_http_response_destroy(response);
   response = NULL;
   pgexporter_http_request_destroy(request);
   request = NULL;
   pgexporter_http_destroy(connection);
   connection = NULL;
cleanup:
   if (response_body)
      free(response_body);
   if (write_context.data)
      free(write_context.data);
   if (response)
      pgexporter_http_response_destroy(response);
   if (request)
      pgexporter_http_request_destroy(request);
   if (connection)
      pgexporter_http_destroy(connection);
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_http_extension_detection)
{
   struct configuration* config;
   bool found_pg_stat_statements = false;

   pgexporter_test_setup();

   config = (struct configuration*)shmem;

   MCTF_ASSERT(config->number_of_servers > 0, cleanup, "No servers configured");

   for (int i = 0; i < config->servers[0].number_of_extensions; i++)
   {
      if (strcmp(config->servers[0].extensions[i].name, "pg_stat_statements") == 0)
      {
         found_pg_stat_statements = true;
         break;
      }
   }

   if (!found_pg_stat_statements)
   {
      MCTF_SKIP("pg_stat_statements extension not found (not installed or not yet discovered)");
   }
cleanup:
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_http_metrics_no_empty_labels)
{
   struct http* connection = NULL;
   struct http_request* request = NULL;
   struct http_response* response = NULL;
   struct configuration* config;
   char* response_body = NULL;
   char* body_copy = NULL;
   char* line = NULL;
   char* saveptr = NULL;
   int ret;

   pgexporter_test_setup();

   config = (struct configuration*)shmem;

   ret = pgexporter_http_create("localhost", config->metrics, false, NULL, NULL, NULL, &connection);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to connect to HTTP endpoint localhost:%d", config->metrics);

   ret = pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/metrics", &request);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to create HTTP request");

   ret = pgexporter_http_invoke(connection, request, &response);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to execute HTTP GET /metrics");

   MCTF_ASSERT_PTR_NONNULL(response->payload.data, cleanup, "HTTP response body is NULL");

   response_body = strdup((char*)response->payload.data);
   MCTF_ASSERT_PTR_NONNULL(response_body, cleanup, "Failed to duplicate response body");

   body_copy = strdup(response_body);
   line = strtok_r(body_copy, "\n", &saveptr);
   while (line != NULL)
   {
      if (line[0] != '#' && strstr(line, "pgexporter_") != NULL)
      {
         MCTF_ASSERT(strstr(line, "=\"\"") == NULL, cleanup,
                     "Empty label value found: %s", line);
      }
      line = strtok_r(NULL, "\n", &saveptr);
   }

   free(body_copy);
   body_copy = NULL;
   free(response_body);
   response_body = NULL;
   pgexporter_http_response_destroy(response);
   response = NULL;
   pgexporter_http_request_destroy(request);
   request = NULL;
   pgexporter_http_destroy(connection);
   connection = NULL;
cleanup:
   if (body_copy)
      free(body_copy);
   if (response_body)
      free(response_body);
   if (response)
      pgexporter_http_response_destroy(response);
   if (request)
      pgexporter_http_request_destroy(request);
   if (connection)
      pgexporter_http_destroy(connection);
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_http_metrics_valid_values)
{
   struct http* connection = NULL;
   struct http_request* request = NULL;
   struct http_response* response = NULL;
   struct configuration* config;
   char* response_body = NULL;
   char* body_copy = NULL;
   char* line = NULL;
   char* saveptr = NULL;
   char* brace_close = NULL;
   char* value_str = NULL;
   char* endptr = NULL;
   int ret;

   pgexporter_test_setup();

   config = (struct configuration*)shmem;

   ret = pgexporter_http_create("localhost", config->metrics, false, NULL, NULL, NULL, &connection);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to connect to HTTP endpoint localhost:%d", config->metrics);

   ret = pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/metrics", &request);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to create HTTP request");

   ret = pgexporter_http_invoke(connection, request, &response);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to execute HTTP GET /metrics");

   MCTF_ASSERT_PTR_NONNULL(response->payload.data, cleanup, "HTTP response body is NULL");

   response_body = strdup((char*)response->payload.data);
   MCTF_ASSERT_PTR_NONNULL(response_body, cleanup, "Failed to duplicate response body");

   body_copy = strdup(response_body);
   line = strtok_r(body_copy, "\n", &saveptr);
   while (line != NULL)
   {
      if (line[0] != '#' && strstr(line, "pgexporter_") != NULL)
      {
         brace_close = strrchr(line, '}');
         if (brace_close != NULL)
         {
            value_str = brace_close + 1;
            while (*value_str == ' ')
            {
               value_str++;
            }
            if (*value_str != '\0')
            {
               endptr = NULL;
               strtod(value_str, &endptr);
               MCTF_ASSERT(endptr != value_str && (*endptr == '\0' || *endptr == ' ' || *endptr == '\n'), cleanup,
                           "Non-numeric metric value: '%s'", value_str);
            }
         }
      }
      line = strtok_r(NULL, "\n", &saveptr);
   }

   free(body_copy);
   body_copy = NULL;
   free(response_body);
   response_body = NULL;
   pgexporter_http_response_destroy(response);
   response = NULL;
   pgexporter_http_request_destroy(request);
   request = NULL;
   pgexporter_http_destroy(connection);
   connection = NULL;
cleanup:
   if (body_copy)
      free(body_copy);
   if (response_body)
      free(response_body);
   if (response)
      pgexporter_http_response_destroy(response);
   if (request)
      pgexporter_http_request_destroy(request);
   if (connection)
      pgexporter_http_destroy(connection);
   pgexporter_test_teardown();
   MCTF_FINISH();
}

struct echo_server
{
   int socket_fd;
   int port;
   pthread_t thread;
   bool running;
   char* response;
   size_t response_len;
};

struct write_cb_context
{
   char data[64];
   size_t data_size;
};

static struct echo_server* test_server = NULL;

static size_t
collect_write_cb(void* buffer, size_t size, void* userdata)
{
   struct write_cb_context* context = (struct write_cb_context*)userdata;

   if (context == NULL || context->data_size + size > sizeof(context->data))
   {
      return 0;
   }

   memcpy(context->data + context->data_size, buffer, size);
   context->data_size += size;

   return size;
}

static void*
echo_server_thread(void* arg)
{
   struct echo_server* server = (struct echo_server*)arg;

   while (server->running)
   {
      fd_set read_fds;
      struct timeval timeout;

      FD_ZERO(&read_fds);
      FD_SET(server->socket_fd, &read_fds);

      timeout.tv_sec = 1;
      timeout.tv_usec = 0;

      int result = select(server->socket_fd + 1, &read_fds, NULL, NULL, &timeout);

      if (result <= 0)
      {
         continue;
      }

      if (FD_ISSET(server->socket_fd, &read_fds))
      {
         struct sockaddr_in client_addr;
         socklen_t client_len = sizeof(client_addr);
         int client_fd = accept(server->socket_fd, (struct sockaddr*)&client_addr, &client_len);

         if (client_fd < 0)
         {
            continue;
         }

         char buffer[4096];
         ssize_t bytes_read = recv(client_fd, buffer, sizeof(buffer) - 1, 0);

         if (bytes_read > 0)
         {
            send(client_fd, server->response, server->response_len, 0);
         }

         close(client_fd);
      }
   }

   return NULL;
}

static int
start_echo_server(int port, char* response)
{
   struct sockaddr_in addr;

   test_server = malloc(sizeof(struct echo_server));
   if (test_server == NULL)
   {
      return 1;
   }

   test_server->port = port;
   test_server->running = false;
   test_server->response = response;
   test_server->response_len = strlen(response);

   test_server->socket_fd = socket(AF_INET, SOCK_STREAM, 0);
   if (test_server->socket_fd < 0)
   {
      free(test_server);
      test_server = NULL;
      return 1;
   }

   int opt = 1;
   setsockopt(test_server->socket_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

   memset(&addr, 0, sizeof(addr));
   addr.sin_family = AF_INET;
   addr.sin_addr.s_addr = INADDR_ANY;
   addr.sin_port = htons(port);

   if (bind(test_server->socket_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0)
   {
      close(test_server->socket_fd);
      free(test_server);
      test_server = NULL;
      return 1;
   }

   if (listen(test_server->socket_fd, 5) < 0)
   {
      close(test_server->socket_fd);
      free(test_server);
      test_server = NULL;
      return 1;
   }

   test_server->running = true;

   if (pthread_create(&test_server->thread, NULL, echo_server_thread, test_server) != 0)
   {
      test_server->running = false;
      close(test_server->socket_fd);
      free(test_server);
      test_server = NULL;
      return 1;
   }

   usleep(100000);

   return 0;
}

static void
stop_echo_server(void)
{
   if (test_server == NULL)
   {
      return;
   }

   test_server->running = false;
   usleep(1100000);

   if (test_server->socket_fd >= 0)
   {
      close(test_server->socket_fd);
   }

   pthread_detach(test_server->thread);
   free(test_server);
   test_server = NULL;
}

MCTF_TEST(test_http_write_cb_content_length)
{
   int status;
   struct http* connection = NULL;
   struct http_request* request = NULL;
   struct http_response* response = NULL;
   struct write_cb_context write_context = {0};

   char* response_text =
      "HTTP/1.1 200 OK\r\n"
      "Content-Length: 13\r\n"
      "\r\n"
      "Hello, World!";

   MCTF_ASSERT(start_echo_server(9999, response_text) == 0, cleanup, "failed to start echo server");

   response = calloc(1, sizeof(struct http_response));
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "failed to allocate response");

   response->write_cb = collect_write_cb;
   response->write_userdata = &write_context;

   MCTF_ASSERT(pgexporter_http_create("localhost", 9999, false, NULL, NULL, NULL, &connection) == 0, cleanup, "failed to establish connection");
   MCTF_ASSERT(pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/test", &request) == 0, cleanup, "failed to create request");

   status = pgexporter_http_invoke(connection, request, &response);
   MCTF_ASSERT(status == PGEXPORTER_HTTP_STATUS_OK, cleanup, "HTTP request failed");
   MCTF_ASSERT(write_context.data_size == 13, cleanup, "write_cb should receive content-length body");
   MCTF_ASSERT(strcmp(write_context.data, "Hello, World!") == 0, cleanup, "write_cb content-length body mismatch");
   MCTF_ASSERT(response->payload.data_size == 0, cleanup, "write_cb should prevent buffering in payload");

cleanup:
   pgexporter_http_request_destroy(request);
   pgexporter_http_response_destroy(response);
   pgexporter_http_destroy(connection);
   stop_echo_server();
   MCTF_FINISH();
}

MCTF_TEST(test_http_write_cb_chunked)
{
   int status;
   struct http* connection = NULL;
   struct http_request* request = NULL;
   struct http_response* response = NULL;
   struct write_cb_context write_context = {0};

   char* response_text =
      "HTTP/1.1 200 OK\r\n"
      "Transfer-Encoding: chunked\r\n"
      "\r\n"
      "5\r\n"
      "Hello\r\n"
      "8\r\n"
      ", World!\r\n"
      "0\r\n"
      "\r\n";

   MCTF_ASSERT(start_echo_server(9999, response_text) == 0, cleanup, "failed to start echo server");

   response = calloc(1, sizeof(struct http_response));
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "failed to allocate response");

   response->write_cb = collect_write_cb;
   response->write_userdata = &write_context;

   MCTF_ASSERT(pgexporter_http_create("localhost", 9999, false, NULL, NULL, NULL, &connection) == 0, cleanup, "failed to establish connection");
   MCTF_ASSERT(pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/test", &request) == 0, cleanup, "failed to create request");

   status = pgexporter_http_invoke(connection, request, &response);
   MCTF_ASSERT(status == PGEXPORTER_HTTP_STATUS_OK, cleanup, "HTTP chunked request failed");
   MCTF_ASSERT(write_context.data_size == 13, cleanup, "write_cb should receive chunked body");
   MCTF_ASSERT(strcmp(write_context.data, "Hello, World!") == 0, cleanup, "write_cb chunked body mismatch");
   MCTF_ASSERT(response->payload.data_size == 0, cleanup, "write_cb should prevent buffering for chunked response");

cleanup:
   pgexporter_http_request_destroy(request);
   pgexporter_http_response_destroy(response);
   pgexporter_http_destroy(connection);
   stop_echo_server();
   MCTF_FINISH();
}

MCTF_TEST(test_http_headers_case_insensitivity)
{
   struct http_request* request = NULL;

   MCTF_ASSERT(pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/test", &request) == 0, cleanup, "failed to create request");

   MCTF_ASSERT(pgexporter_http_request_add_header(request, "Content-Type", "application/json") == 0, cleanup, "failed to add header");
   MCTF_ASSERT(pgexporter_http_request_add_header(request, "X-Custom-Header", "custom-value") == 0, cleanup, "failed to add header");

   /* Case-insensitive lookup */
   MCTF_ASSERT(pgexporter_http_request_get_header(request, "Content-Type") != NULL, cleanup, "failed to get header exact case");
   MCTF_ASSERT(strcmp(pgexporter_http_request_get_header(request, "Content-Type"), "application/json") == 0, cleanup, "header value mismatch");
   MCTF_ASSERT(pgexporter_http_request_get_header(request, "content-type") != NULL, cleanup, "failed to get header lowercase");
   MCTF_ASSERT(strcmp(pgexporter_http_request_get_header(request, "content-type"), "application/json") == 0, cleanup, "header value mismatch");
   MCTF_ASSERT(pgexporter_http_request_get_header(request, "CONTENT-TYPE") != NULL, cleanup, "failed to get header uppercase");
   MCTF_ASSERT(strcmp(pgexporter_http_request_get_header(request, "CONTENT-TYPE"), "application/json") == 0, cleanup, "header value mismatch");
   MCTF_ASSERT(pgexporter_http_request_get_header(request, "x-custom-header") != NULL, cleanup, "failed to get custom header lowercase");
   MCTF_ASSERT(pgexporter_http_request_get_header(request, "Non-Existent") == NULL, cleanup, "non-existent header should return NULL");

   /* Case-insensitive update */
   MCTF_ASSERT(pgexporter_http_request_update_header(request, "content-type", "text/plain") == 0, cleanup, "failed to update header");
   MCTF_ASSERT(strcmp(pgexporter_http_request_get_header(request, "Content-Type"), "text/plain") == 0, cleanup, "updated header value mismatch");
   MCTF_ASSERT(strcmp(pgexporter_http_request_get_header(request, "CONTENT-TYPE"), "text/plain") == 0, cleanup, "updated header value mismatch");

   /* Case-insensitive removal */
   MCTF_ASSERT(pgexporter_http_request_remove_header(request, "x-custom-header") == 0, cleanup, "failed to remove header");
   MCTF_ASSERT(pgexporter_http_request_get_header(request, "X-Custom-Header") == NULL, cleanup, "removed header should return NULL");

cleanup:
   pgexporter_http_request_destroy(request);
   MCTF_FINISH();
}

MCTF_TEST(test_http_response_headers_case_insensitivity)
{
   int status;
   struct http* connection = NULL;
   struct http_request* request = NULL;
   struct http_response* response = NULL;

   char* response_text =
      "HTTP/1.1 200 OK\r\n"
      "content-type: application/json\r\n"
      "transfer-encoding: Chunked\r\n"
      "\r\n"
      "4\r\n"
      "Wiki\r\n"
      "5\r\n"
      "pedia\r\n"
      "0\r\n"
      "\r\n";

   MCTF_ASSERT(start_echo_server(9999, response_text) == 0, cleanup, "failed to start echo server");

   response = calloc(1, sizeof(struct http_response));
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "failed to allocate response");

   MCTF_ASSERT(pgexporter_http_create("localhost", 9999, false, NULL, NULL, NULL, &connection) == 0, cleanup, "failed to establish connection");
   MCTF_ASSERT(pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/test", &request) == 0, cleanup, "failed to create request");

   status = pgexporter_http_invoke(connection, request, &response);
   MCTF_ASSERT(status == PGEXPORTER_HTTP_STATUS_OK, cleanup, "HTTP request failed");
   MCTF_ASSERT(pgexporter_http_get_response_header(response, "Content-Type") != NULL, cleanup, "failed to get response header exact case");
   MCTF_ASSERT(strcmp(pgexporter_http_get_response_header(response, "Content-Type"), "application/json") == 0, cleanup, "response header value mismatch");
   MCTF_ASSERT(pgexporter_http_get_response_header(response, "content-type") != NULL, cleanup, "failed to get response header lowercase");
   MCTF_ASSERT(strcmp(pgexporter_http_get_response_header(response, "content-type"), "application/json") == 0, cleanup, "response header value mismatch");
   MCTF_ASSERT(pgexporter_http_get_response_header(response, "CONTENT-TYPE") != NULL, cleanup, "failed to get response header uppercase");
   MCTF_ASSERT(strcmp(pgexporter_http_get_response_header(response, "CONTENT-TYPE"), "application/json") == 0, cleanup, "response header value mismatch");
   MCTF_ASSERT(pgexporter_http_get_response_header(response, "Transfer-Encoding") != NULL, cleanup, "failed to get transfer-encoding header");
   MCTF_ASSERT(response->payload.data != NULL, cleanup, "response body should not be NULL");
   MCTF_ASSERT(response->payload.data_size == 9, cleanup, "chunked body size mismatch");
   MCTF_ASSERT(strcmp((char*)response->payload.data, "Wikipedia") == 0, cleanup, "chunked body content mismatch");

cleanup:
   pgexporter_http_request_destroy(request);
   pgexporter_http_response_destroy(response);
   pgexporter_http_destroy(connection);
   stop_echo_server();
   MCTF_FINISH();
}

MCTF_TEST(test_http_response_content_length_case_insensitivity)
{
   int status;
   struct http* connection = NULL;
   struct http_request* request = NULL;
   struct http_response* response = NULL;

   char* response_text =
      "HTTP/1.1 200 OK\r\n"
      "content-length: 13\r\n"
      "x-custom-metric: test\r\n"
      "\r\n"
      "Hello, World!";

   MCTF_ASSERT(start_echo_server(9999, response_text) == 0, cleanup, "failed to start echo server");

   response = calloc(1, sizeof(struct http_response));
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "failed to allocate response");

   MCTF_ASSERT(pgexporter_http_create("localhost", 9999, false, NULL, NULL, NULL, &connection) == 0, cleanup, "failed to establish connection");
   MCTF_ASSERT(pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/test", &request) == 0, cleanup, "failed to create request");

   status = pgexporter_http_invoke(connection, request, &response);
   MCTF_ASSERT(status == PGEXPORTER_HTTP_STATUS_OK, cleanup, "HTTP request failed");
   MCTF_ASSERT(pgexporter_http_get_response_header(response, "Content-Length") != NULL, cleanup, "failed to get content-length header");
   MCTF_ASSERT(strcmp(pgexporter_http_get_response_header(response, "Content-Length"), "13") == 0, cleanup, "content-length mismatch");
   MCTF_ASSERT(pgexporter_http_get_response_header(response, "X-CUSTOM-METRIC") != NULL, cleanup, "failed to get custom header uppercase");
   MCTF_ASSERT(strcmp(pgexporter_http_get_response_header(response, "X-CUSTOM-METRIC"), "test") == 0, cleanup, "custom header mismatch");
   MCTF_ASSERT(response->payload.data != NULL, cleanup, "response body should not be NULL");
   MCTF_ASSERT(response->payload.data_size == 13, cleanup, "content-length body size mismatch");
   MCTF_ASSERT(strcmp((char*)response->payload.data, "Hello, World!") == 0, cleanup, "content-length body content mismatch");

cleanup:
   pgexporter_http_request_destroy(request);
   pgexporter_http_response_destroy(response);
   pgexporter_http_destroy(connection);
   stop_echo_server();
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_http_response_content_length_truncated)
{
   int status;
   struct http* connection = NULL;
   struct http_request* request = NULL;
   struct http_response* response = NULL;

   char* response_text =
      "HTTP/1.1 200 OK\r\n"
      "content-length: 20\r\n"
      "\r\n"
      "Hello, World!";

   MCTF_ASSERT(start_echo_server(9999, response_text) == 0, cleanup, "failed to start echo server");

   response = calloc(1, sizeof(struct http_response));
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "failed to allocate response");

   MCTF_ASSERT(pgexporter_http_create("localhost", 9999, false, NULL, NULL, NULL, &connection) == 0, cleanup, "failed to establish connection");
   MCTF_ASSERT(pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/test", &request) == 0, cleanup, "failed to create request");

   status = pgexporter_http_invoke(connection, request, &response);
   MCTF_ASSERT(status != PGEXPORTER_HTTP_STATUS_OK, cleanup, "truncated content-length response should fail");

cleanup:
   pgexporter_http_request_destroy(request);
   pgexporter_http_response_destroy(response);
   pgexporter_http_destroy(connection);
   stop_echo_server();
   MCTF_FINISH();
}

struct split_chunk_server
{
   int listen_fd;
   atomic_bool running;
   const char* part1;
   const char* part2;
   const char* part3;
};

static void*
split_chunk_server_thread(void* arg)
{
   struct split_chunk_server* server = (struct split_chunk_server*)arg;
   int client_fd = -1;

   while (atomic_load(&server->running))
   {
      fd_set read_fds;
      struct timeval timeout;
      int ready;

      FD_ZERO(&read_fds);
      FD_SET(server->listen_fd, &read_fds);

      timeout.tv_sec = 0;
      timeout.tv_usec = 50000;

      ready = select(server->listen_fd + 1, &read_fds, NULL, NULL, &timeout);
      if (ready < 0)
      {
         if (errno == EINTR)
         {
            continue;
         }
         break;
      }
      if (ready == 0)
      {
         continue;
      }

      if (FD_ISSET(server->listen_fd, &read_fds))
      {
         struct sockaddr_in client_addr;
         socklen_t client_len = sizeof(client_addr);
         client_fd = accept(server->listen_fd, (struct sockaddr*)&client_addr, &client_len);
         break;
      }
   }

   if (client_fd >= 0)
   {
      char buffer[4096];
      ssize_t bytes_read = recv(client_fd, buffer, sizeof(buffer) - 1, 0);

      if (bytes_read > 0)
      {
         send(client_fd, server->part1, strlen(server->part1), 0);
         usleep(50000);
         send(client_fd, server->part2, strlen(server->part2), 0);
         if (server->part3 != NULL)
         {
            usleep(50000);
            send(client_fd, server->part3, strlen(server->part3), 0);
         }
      }

      close(client_fd);
   }

   return NULL;
}

static int
run_split_chunk_case(const char* part1, const char* part2, const char* part3, struct http_response** out_response)
{
   int listen_fd = -1;
   struct sockaddr_in addr;
   socklen_t addr_len = sizeof(addr);
   struct split_chunk_server server;
   pthread_t thread;
   bool started = false;
   struct http* connection = NULL;
   struct http_request* request = NULL;
   int status = PGEXPORTER_HTTP_STATUS_ERROR;

   *out_response = NULL;

   listen_fd = socket(AF_INET, SOCK_STREAM, 0);
   if (listen_fd < 0)
   {
      goto done;
   }

   memset(&addr, 0, sizeof(addr));
   addr.sin_family = AF_INET;
   addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
   addr.sin_port = 0;

   if (bind(listen_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0 ||
       listen(listen_fd, 1) < 0 ||
       getsockname(listen_fd, (struct sockaddr*)&addr, &addr_len) < 0)
   {
      goto done;
   }

   if (pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/chunked", &request) != 0)
   {
      goto done;
   }

   server.listen_fd = listen_fd;
   atomic_init(&server.running, true);
   server.part1 = part1;
   server.part2 = part2;
   server.part3 = part3;

   if (pthread_create(&thread, NULL, split_chunk_server_thread, &server) != 0)
   {
      goto done;
   }
   started = true;

   if (pgexporter_http_create("127.0.0.1", ntohs(addr.sin_port), false, NULL, NULL, NULL, &connection) != 0)
   {
      goto done;
   }

   status = pgexporter_http_invoke(connection, request, out_response);

done:
   if (started)
   {
      atomic_store(&server.running, false);
      pthread_join(thread, NULL);
   }
   if (listen_fd >= 0)
   {
      close(listen_fd);
   }
   pgexporter_http_request_destroy(request);
   pgexporter_http_destroy(connection);
   return status;
}

MCTF_TEST(test_http_chunked_split_crlf)
{
   struct
   {
      const char* part1;
      const char* part2;
      const char* part3;
   } cases[] = {
      /* Data chunk trailing CRLF split: '\r' prefetched, '\n' arrives in next read */
      {
         "HTTP/1.1 200 OK\r\n"
         "Transfer-Encoding: chunked\r\n"
         "Connection: close\r\n"
         "\r\n"
         "5\r\n"
         "Hello\r",
         "\n0\r\n\r\n",
         NULL,
      },
      /* Data chunk trailing CRLF split: nothing prefetched, '\r' and '\n' in separate reads */
      {
         "HTTP/1.1 200 OK\r\n"
         "Transfer-Encoding: chunked\r\n"
         "Connection: close\r\n"
         "\r\n"
         "5\r\n"
         "Hello",
         "\r",
         "\n0\r\n\r\n",
      },
      /* Terminating chunk trailing CRLF split: '\r' prefetched, '\n' arrives in next read */
      {
         "HTTP/1.1 200 OK\r\n"
         "Transfer-Encoding: chunked\r\n"
         "Connection: close\r\n"
         "\r\n"
         "5\r\n"
         "Hello\r\n"
         "0\r\n"
         "\r",
         "\n",
         NULL,
      },
      /* Terminating chunk trailing CRLF split: nothing prefetched, '\r' and '\n' in separate reads */
      {
         "HTTP/1.1 200 OK\r\n"
         "Transfer-Encoding: chunked\r\n"
         "Connection: close\r\n"
         "\r\n"
         "5\r\n"
         "Hello\r\n"
         "0\r\n",
         "\r",
         "\n",
      },
   };
   struct http_response* response = NULL;
   int status;

   for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
   {
      status = run_split_chunk_case(cases[i].part1, cases[i].part2, cases[i].part3, &response);
      MCTF_ASSERT_INT_EQ(status, PGEXPORTER_HTTP_STATUS_OK, cleanup, "split chunked CRLF case failed");
      MCTF_ASSERT_PTR_NONNULL(response, cleanup, "response is null for split chunked CRLF case");
      MCTF_ASSERT_INT_EQ((int)response->payload.data_size, 5, cleanup, "payload size mismatch for split chunked CRLF case");
      MCTF_ASSERT(!memcmp(response->payload.data, "Hello", 5), cleanup, "payload body mismatch for split chunked CRLF case");
      pgexporter_http_response_destroy(response);
      response = NULL;
   }

cleanup:
   pgexporter_http_response_destroy(response);
   MCTF_FINISH();
}

/*
 * The server closes the connection right after the last chunk, without the
 * final CRLF of the trailer. EOF while reading the trailer must be treated as
 * a protocol error and not as a successfully completed response.
 */
MCTF_TEST_NEGATIVE(test_http_chunked_missing_last_trailer_eof)
{
   struct http_response* response = NULL;
   int status;

   status = run_split_chunk_case(
      "HTTP/1.1 200 OK\r\n"
      "Transfer-Encoding: chunked\r\n"
      "Connection: close\r\n"
      "\r\n"
      "5\r\n"
      "Hello\r\n"
      "0\r\n",
      "",
      NULL,
      &response);

   MCTF_ASSERT_INT_EQ(status, PGEXPORTER_HTTP_STATUS_ERROR, cleanup,
                      "EOF after the last chunk must be reported as an error");

cleanup:
   pgexporter_http_response_destroy(response);
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_http_chunked_invalid_chunk_size)
{
   struct http_response* response = NULL;
   const char* invalid_responses[] = {
      "HTTP/1.1 200 OK\r\n"
      "Transfer-Encoding: chunked\r\n"
      "Connection: close\r\n"
      "\r\n"
      "xyz\r\n"
      "0\r\n"
      "\r\n",
      "HTTP/1.1 200 OK\r\n"
      "Transfer-Encoding: chunked\r\n"
      "Connection: close\r\n"
      "\r\n"
      "\r\n"
      "0\r\n"
      "\r\n",
      "HTTP/1.1 200 OK\r\n"
      "Transfer-Encoding: chunked\r\n"
      "Connection: close\r\n"
      "\r\n"
      "5xyz\r\n"
      "Hello\r\n"
      "0\r\n"
      "\r\n",
      "HTTP/1.1 200 OK\r\n"
      "Transfer-Encoding: chunked\r\n"
      "Connection: close\r\n"
      "\r\n"
      "5 xyz\r\n"
      "Hello\r\n"
      "0\r\n"
      "\r\n",
   };

   for (size_t i = 0; i < sizeof(invalid_responses) / sizeof(invalid_responses[0]); i++)
   {
      int status = run_split_chunk_case(invalid_responses[i], "", NULL, &response);
      MCTF_ASSERT_INT_EQ(status, PGEXPORTER_HTTP_STATUS_ERROR, cleanup,
                         "invalid chunk size must be reported as an error");
      pgexporter_http_response_destroy(response);
      response = NULL;
   }

cleanup:
   pgexporter_http_response_destroy(response);
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_http_header_read_failure_no_double_free)
{
   int status;
   struct http* connection = NULL;
   struct http_request* request = NULL;
   struct http_response* response = NULL;
   char oversized[MAX_HEADER_SIZE + 64];

   /* Case 1: peer closes mid-header without \r\n\r\n */
   MCTF_ASSERT(start_echo_server(9999, "HTTP/1.1 200 OK\r\n") == 0, cleanup, "failed to start echo server");
   MCTF_ASSERT(pgexporter_http_create("localhost", 9999, false, NULL, NULL, NULL, &connection) == 0, cleanup, "failed to establish connection");
   MCTF_ASSERT(pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/test", &request) == 0, cleanup, "failed to create request");

   status = pgexporter_http_invoke(connection, request, &response);
   MCTF_ASSERT(status == PGEXPORTER_HTTP_STATUS_ERROR, cleanup, "truncated header should fail cleanly");
   MCTF_ASSERT_PTR_NULL(response, cleanup, "response should remain NULL on truncated header");

   pgexporter_http_request_destroy(request);
   request = NULL;
   pgexporter_http_destroy(connection);
   connection = NULL;
   stop_echo_server();

   /* Case 2: header exceeds MAX_HEADER_SIZE (must not double-free header_text) */
   memset(oversized, 'A', sizeof(oversized) - 1);
   oversized[sizeof(oversized) - 1] = '\0';

   MCTF_ASSERT(start_echo_server(9999, oversized) == 0, cleanup, "failed to start echo server for oversized header");
   MCTF_ASSERT(pgexporter_http_create("localhost", 9999, false, NULL, NULL, NULL, &connection) == 0, cleanup, "failed to establish connection");
   MCTF_ASSERT(pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/test", &request) == 0, cleanup, "failed to create request");

   status = pgexporter_http_invoke(connection, request, &response);
   MCTF_ASSERT(status == PGEXPORTER_HTTP_STATUS_ERROR, cleanup, "oversized header should fail cleanly");
   MCTF_ASSERT_PTR_NULL(response, cleanup, "response should remain NULL on oversized header");

cleanup:
   pgexporter_http_request_destroy(request);
   pgexporter_http_response_destroy(response);
   pgexporter_http_destroy(connection);
   stop_echo_server();
   MCTF_FINISH();
}

MCTF_TEST(test_http_header_with_large_coalesced_body)
{
   int status;
   struct http* connection = NULL;
   struct http_request* request = NULL;
   struct http_response* response = NULL;
   const char* header = "HTTP/1.1 200 OK\r\nContent-Length: 4200\r\n\r\n";
   size_t header_len = strlen(header);
   size_t body_len = 4200;
   char* full_response = NULL;

   full_response = malloc(header_len + body_len + 1);
   MCTF_ASSERT_PTR_NONNULL(full_response, cleanup, "failed to allocate response buffer");
   memcpy(full_response, header, header_len);
   memset(full_response + header_len, 'a', body_len);
   full_response[header_len + body_len] = '\0';

   MCTF_ASSERT(start_echo_server(9999, full_response) == 0, cleanup, "failed to start echo server");
   MCTF_ASSERT(pgexporter_http_create("localhost", 9999, false, NULL, NULL, NULL, &connection) == 0,
               cleanup, "failed to establish connection");
   MCTF_ASSERT(pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/test", &request) == 0,
               cleanup, "failed to create request");

   status = pgexporter_http_invoke(connection, request, &response);
   MCTF_ASSERT_INT_EQ(status, PGEXPORTER_HTTP_STATUS_OK, cleanup,
                      "valid response with coalesced body > MAX_HEADER_SIZE should succeed");
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "response should not be NULL");
   MCTF_ASSERT_INT_EQ((int)response->payload.data_size, (int)body_len, cleanup,
                      "response body size should match Content-Length");
   MCTF_ASSERT_PTR_NONNULL(response->payload.data, cleanup, "response payload data should not be NULL");
   MCTF_ASSERT(((char*)response->payload.data)[0] == 'a' && ((char*)response->payload.data)[body_len - 1] == 'a',
               cleanup, "response payload contents should match");

cleanup:
   free(full_response);
   pgexporter_http_request_destroy(request);
   pgexporter_http_response_destroy(response);
   pgexporter_http_destroy(connection);
   stop_echo_server();
   MCTF_FINISH();
}

/* Must run last: shuts down the daemon. Defined last so it registers last and runs last. */
MCTF_TEST(test_http_shutdown)
{
   int socket = -1;
   int ret;

   socket = pgexporter_tsclient_get_connection();
   MCTF_ASSERT(pgexporter_socket_isvalid(socket), cleanup, "Failed to get connection to pgexporter");

   ret = pgexporter_management_request_shutdown(NULL, socket, MANAGEMENT_COMPRESSION_NONE,
                                                MANAGEMENT_ENCRYPTION_NONE, MANAGEMENT_OUTPUT_FORMAT_JSON);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to send shutdown request");

   ret = pgexporter_tsclient_check_outcome(socket);
   MCTF_ASSERT(ret == 0, cleanup, "Shutdown command returned unsuccessful outcome");

   pgexporter_disconnect(socket);
   socket = -1;
cleanup:
   if (socket >= 0)
   {
      pgexporter_disconnect(socket);
   }
   MCTF_FINISH();
}

static int
validate_metrics_response(char* response_body, const char* metric_pattern)
{
   char* line = NULL;
   char* saveptr = NULL;
   bool found_core_metric = false;
   bool found_version_metric = false;
   int postgresql_version = 0;
   char* body_copy = strdup(response_body);

   if (body_copy == NULL)
   {
      if (mctf_errmsg)
         free(mctf_errmsg);
      mctf_errmsg = strdup("Failed to copy response body for parsing");
      return -1;
   }

   line = strtok_r(body_copy, "\n", &saveptr);
   while (line != NULL)
   {
      if (pgexporter_starts_with(line, (char*)metric_pattern))
      {
         found_core_metric = true;
      }

      if (pgexporter_starts_with(line, "pgexporter_postgresql_version"))
      {
         char* version_start = strstr(line, "version=\"");
         if (version_start != NULL)
         {
            version_start += 9;
            char* version_end = strchr(version_start, '"');
            if (version_end != NULL)
            {
               *version_end = '\0';
               postgresql_version = atoi(version_start);
               found_version_metric = true;
            }
         }
      }

      line = strtok_r(NULL, "\n", &saveptr);
   }

   free(body_copy);

   if (!found_core_metric)
   {
      if (mctf_errmsg)
         free(mctf_errmsg);
      mctf_errmsg = malloc(128);
      if (mctf_errmsg)
         snprintf(mctf_errmsg, 128, "Failed to find core metric matching pattern: %s", metric_pattern);
      return -1;
   }
   if (!found_version_metric)
   {
      if (mctf_errmsg)
         free(mctf_errmsg);
      mctf_errmsg = strdup("Failed to find PostgreSQL version metric");
      return -1;
   }
   int expected_version = 19;
   char* env_pg_version = getenv("TEST_PG_VERSION");
   if (env_pg_version != NULL && env_pg_version[0] != '\0')
   {
      int parsed = atoi(env_pg_version);
      if (parsed > 0)
      {
         expected_version = parsed;
      }
   }
   if (postgresql_version != expected_version)
   {
      if (mctf_errmsg)
         free(mctf_errmsg);
      mctf_errmsg = malloc(64);
      if (mctf_errmsg)
         snprintf(mctf_errmsg, 64, "Expected PostgreSQL version %d, got %d", expected_version, postgresql_version);
      return -1;
   }
   return 0;
}

static int
parse_raw_http_request(const char* raw, size_t raw_len, struct http_server_request** req)
{
   int sv[2] = {-1, -1};
   ssize_t written;
   int status;

   if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0)
   {
      return MESSAGE_STATUS_ERROR;
   }

   written = write(sv[0], raw, raw_len);
   shutdown(sv[0], SHUT_WR);
   close(sv[0]);

   if (written != (ssize_t)raw_len)
   {
      close(sv[1]);
      return MESSAGE_STATUS_ERROR;
   }

   status = pgexporter_http_server_parse(NULL, sv[1], req);
   close(sv[1]);
   return status;
}

MCTF_TEST(test_http_server_parse_get_prefix)
{
   struct http_server_request* req = NULL;

   pgexporter_test_setup();

   MCTF_ASSERT_INT_EQ(parse_raw_http_request("GET", 3, &req), MESSAGE_STATUS_ERROR, cleanup,
                      "short 3-byte 'GET' must be rejected");
   MCTF_ASSERT_PTR_NULL(req, cleanup, "rejected request must leave req NULL");

   MCTF_ASSERT_INT_EQ(parse_raw_http_request("GETX/metrics HTTP/1.1\r\n\r\n", 25, &req), MESSAGE_STATUS_ERROR, cleanup,
                      "non-GET method with 'GET' prefix must be rejected");
   MCTF_ASSERT_PTR_NULL(req, cleanup, "rejected GETX request must leave req NULL");

   MCTF_ASSERT_INT_EQ(parse_raw_http_request("GET /metrics HTTP/1.1\r\n\r\n", 25, &req), MESSAGE_STATUS_OK, cleanup,
                      "valid GET request should succeed");
   MCTF_ASSERT_PTR_NONNULL(req, cleanup, "valid request must populate req");
   MCTF_ASSERT_STR_EQ(req->path, "/metrics", cleanup, "parsed path mismatch");

cleanup:
   pgexporter_http_server_request_destroy(req);
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_http_chunked_write_empty_noop)
{
   int sv[2] = {-1, -1};
   char buf[1024];
   size_t total = 0;
   ssize_t n;

   pgexporter_test_setup();

   MCTF_ASSERT_INT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0, cleanup, "socketpair failed");

   MCTF_ASSERT_INT_EQ(pgexporter_http_respond_chunked_start(NULL, sv[0], "text/plain"), MESSAGE_STATUS_OK,
                      cleanup, "chunked_start failed");
   MCTF_ASSERT_INT_EQ(pgexporter_http_respond_chunked_write(NULL, sv[0], ""), MESSAGE_STATUS_OK,
                      cleanup, "chunked_write with empty string should succeed as a no-op");
   MCTF_ASSERT_INT_EQ(pgexporter_http_respond_chunked_write(NULL, sv[0], "hello\n"), MESSAGE_STATUS_OK,
                      cleanup, "chunked_write failed");
   MCTF_ASSERT_INT_EQ(pgexporter_http_respond_chunked_end(NULL, sv[0]), MESSAGE_STATUS_OK,
                      cleanup, "chunked_end failed");

   shutdown(sv[0], SHUT_WR);
   close(sv[0]);
   sv[0] = -1;

   while (total < sizeof(buf) - 1)
   {
      n = read(sv[1], buf + total, sizeof(buf) - 1 - total);
      if (n <= 0)
      {
         break;
      }
      total += (size_t)n;
   }
   buf[total] = '\0';

   MCTF_ASSERT(strstr(buf, "\r\nTransfer-Encoding: chunked\r\n\r\n6\r\nhello\n\r\n0\r\n\r\n") != NULL,
               cleanup, "empty chunked write emitted unexpected data:\n%s", buf);

cleanup:
   if (sv[0] >= 0)
   {
      close(sv[0]);
   }
   if (sv[1] >= 0)
   {
      close(sv[1]);
   }
   pgexporter_test_teardown();
   MCTF_FINISH();
}
