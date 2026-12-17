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
 */

/* pgexporter */
#include <pgexporter.h>
#include <http.h>
#include <logging.h>
#include <network.h>
#include <security.h>
#include <tls.h>
#include <utils.h>

/* system */
#include <ctype.h>
#include <errno.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <openssl/err.h>

static int http_parse_header(char** header, struct http_response* http_response);
static int http_read_response_body(SSL* ssl, int socket, struct http_response* http_response);
static int http_read_response_header(SSL* ssl, int socket, char** header_text, struct http_response* http_response);
static int http_build_request(struct http* connection, struct http_request* request, char** full_request, size_t* full_request_size);
static char* http_method_to_string(int method);
static char* http_get_header(struct deque* headers, const char* name);
static int http_remove_header(struct deque* headers, const char* name);
static bool contains_ignore_case(const char* haystack, const char* needle);

int
pgexporter_http_create(char* hostname, int port, bool secure, char* key_file, char* cert_file, char* ca_file, struct http** result)
{
   struct http* connection = NULL;
   int socket_fd = -1;
   SSL* ssl = NULL;
   SSL_CTX* ctx = NULL;

   if (hostname == NULL || result == NULL)
   {
      pgexporter_log_error("Invalid parameters for HTTP connection");
      goto error;
   }

   pgexporter_log_debug("Creating HTTP connection to %s:%d (secure: %d)", hostname, port, secure);

   connection = (struct http*)malloc(sizeof(struct http));
   if (connection == NULL)
   {
      pgexporter_log_error("Failed to allocate HTTP connection structure");
      goto error;
   }

   memset(connection, 0, sizeof(struct http));

   if (pgexporter_connect(hostname, port, &socket_fd))
   {
      pgexporter_log_error("Failed to connect to %s:%d", hostname, port);
      goto error;
   }

   connection->socket = socket_fd;
   connection->hostname = strdup(hostname);
   connection->port = port;
   connection->secure = secure;

   if (secure)
   {
      if (pgexporter_create_ssl_ctx(true, &ctx))
      {
         pgexporter_log_error("Failed to create SSL context");
         goto error;
      }

      if (pgexporter_create_ssl_client(ctx, key_file, cert_file, ca_file, socket_fd, &ssl))
      {
         pgexporter_log_error("Failed to create SSL client for %s:%d", hostname, port);
         goto error;
      }

      int connect_result;
      do
      {
         connect_result = SSL_connect(ssl);

         if (connect_result != 1)
         {
            int err = SSL_get_error(ssl, connect_result);
            switch (err)
            {
               case SSL_ERROR_WANT_READ:
               case SSL_ERROR_WANT_WRITE:
                  continue;
               default:
                  pgexporter_log_error("SSL connection failed: %s", ERR_error_string(err, NULL));
                  goto error;
            }
         }
      }
      while (connect_result != 1);

      connection->ssl = ssl;
   }

   *result = connection;

   return PGEXPORTER_HTTP_STATUS_OK;

error:
   if (ssl != NULL)
   {
      SSL_free(ssl);
   }
   if (ctx != NULL)
   {
      SSL_CTX_free(ctx);
   }
   if (socket_fd != -1)
   {
      pgexporter_disconnect(socket_fd);
   }
   if (connection != NULL)
   {
      free(connection->hostname);
      free(connection);
   }

   return PGEXPORTER_HTTP_STATUS_ERROR;
}

int
pgexporter_http_request_create(int method, char* path, struct http_request** result)
{
   struct http_request* request = NULL;

   if (path == NULL || result == NULL)
   {
      pgexporter_log_error("Invalid parameters for HTTP request");
      goto error;
   }

   request = (struct http_request*)malloc(sizeof(struct http_request));
   if (request == NULL)
   {
      pgexporter_log_error("Failed to allocate HTTP request structure");
      goto error;
   }

   memset(request, 0, sizeof(struct http_request));

   request->method = method;
   request->path = strdup(path);
   if (request->path == NULL)
   {
      pgexporter_log_error("Failed to duplicate path string");
      goto error;
   }

   if (pgexporter_deque_create(false, &request->payload.headers))
   {
      pgexporter_log_error("Failed to create headers deque");
      goto error;
   }

   *result = request;

   return PGEXPORTER_HTTP_STATUS_OK;

error:
   if (request != NULL)
   {
      free(request->path);
      pgexporter_deque_destroy(request->payload.headers);
      free(request);
   }
   return PGEXPORTER_HTTP_STATUS_ERROR;
}

int
pgexporter_http_request_add_header(struct http_request* request, char* name, char* value)
{
   if (request == NULL || name == NULL || value == NULL)
   {
      pgexporter_log_error("Invalid parameters for adding HTTP header");
      goto error;
   }

   if (request->payload.headers == NULL)
   {
      pgexporter_log_error("Headers deque is NULL");
      goto error;
   }

   if (pgexporter_deque_add(request->payload.headers, name, (uintptr_t)value, ValueString))
   {
      pgexporter_log_error("Failed to add header to deque");
      goto error;
   }

   return PGEXPORTER_HTTP_STATUS_OK;

error:
   return PGEXPORTER_HTTP_STATUS_ERROR;
}

static char*
http_get_header(struct deque* headers, const char* name)
{
   struct deque_iterator* iter = NULL;

   if (headers == NULL || name == NULL)
   {
      return NULL;
   }

   if (pgexporter_deque_iterator_create(headers, &iter) == 0)
   {
      while (pgexporter_deque_iterator_next(iter))
      {
         if (iter->tag != NULL && strcasecmp(iter->tag, name) == 0)
         {
            char* val = (char*)pgexporter_value_data(iter->value);
            pgexporter_deque_iterator_destroy(iter);
            return val;
         }
      }
      pgexporter_deque_iterator_destroy(iter);
   }

   return NULL;
}

static int
http_remove_header(struct deque* headers, const char* name)
{
   int cnt = 0;
   struct deque_iterator* iter = NULL;

   if (headers == NULL || name == NULL)
   {
      return 0;
   }

   if (pgexporter_deque_iterator_create(headers, &iter) == 0)
   {
      while (pgexporter_deque_iterator_next(iter))
      {
         if (iter->tag != NULL && strcasecmp(iter->tag, name) == 0)
         {
            pgexporter_deque_iterator_remove(iter);
            cnt++;
         }
      }
      pgexporter_deque_iterator_destroy(iter);
   }

   return cnt;
}

static bool
contains_ignore_case(const char* haystack, const char* needle)
{
   if (haystack == NULL || needle == NULL)
   {
      return false;
   }

   size_t nlen = strlen(needle);
   size_t hlen = strlen(haystack);

   if (nlen > hlen)
   {
      return false;
   }

   for (size_t i = 0; i <= hlen - nlen; i++)
   {
      if (strncasecmp(haystack + i, needle, nlen) == 0)
      {
         return true;
      }
   }

   return false;
}

char*
pgexporter_http_request_get_header(struct http_request* request, char* name)
{
   if (request == NULL || name == NULL)
   {
      return NULL;
   }

   if (request->payload.headers == NULL)
   {
      return NULL;
   }

   return http_get_header(request->payload.headers, name);
}

int
pgexporter_http_request_update_header(struct http_request* request, char* name, char* value)
{
   if (request == NULL || name == NULL || value == NULL)
   {
      pgexporter_log_error("Invalid parameters for updating HTTP header");
      goto error;
   }

   if (request->payload.headers == NULL)
   {
      pgexporter_log_error("Headers deque is NULL");
      goto error;
   }

   if (http_remove_header(request->payload.headers, name) > 0)
   {
      pgexporter_log_trace("Removed existing header: %s", name);
   }

   if (pgexporter_deque_add(request->payload.headers, name, (uintptr_t)value, ValueString))
   {
      pgexporter_log_error("Failed to add updated header to deque");
      goto error;
   }

   return PGEXPORTER_HTTP_STATUS_OK;

error:
   return PGEXPORTER_HTTP_STATUS_ERROR;
}

int
pgexporter_http_request_remove_header(struct http_request* request, char* name)
{
   if (request == NULL || name == NULL)
   {
      pgexporter_log_error("Invalid parameters for removing HTTP header");
      goto error;
   }

   if (request->payload.headers == NULL)
   {
      pgexporter_log_error("Headers deque is NULL");
      goto error;
   }

   int removed = http_remove_header(request->payload.headers, name);
   if (removed == 0)
   {
      pgexporter_log_debug("Header not found for removal: %s", name);
   }

   return PGEXPORTER_HTTP_STATUS_OK;

error:
   return PGEXPORTER_HTTP_STATUS_ERROR;
}

int
pgexporter_http_set_data(struct http_request* request, void* data, size_t size)
{
   if (request == NULL)
   {
      pgexporter_log_error("Invalid request parameter");
      goto error;
   }

   if (request->payload.data != NULL)
   {
      free(request->payload.data);
      request->payload.data = NULL;
      request->payload.data_size = 0;
   }

   if (data != NULL && size > 0)
   {
      request->payload.data = malloc(size);
      if (request->payload.data == NULL)
      {
         pgexporter_log_error("Failed to allocate memory for request data");
         goto error;
      }

      memcpy(request->payload.data, data, size);
      request->payload.data_size = size;
   }

   return PGEXPORTER_HTTP_STATUS_OK;

error:
   return PGEXPORTER_HTTP_STATUS_ERROR;
}

char*
pgexporter_http_get_response_header(struct http_response* response, char* name)
{
   if (response == NULL || name == NULL)
   {
      return NULL;
   }

   if (response->payload.headers == NULL)
   {
      return NULL;
   }

   return http_get_header(response->payload.headers, name);
}

int
pgexporter_http_invoke(struct http* connection, struct http_request* request, struct http_response** response)
{
   struct message* msg_request = NULL;
   char* full_request = NULL;
   size_t full_request_size = 0;
   char* header_text = NULL;
   struct http_response* http_response = NULL;
   int error = 0;
   int status;

   if (connection == NULL || request == NULL || response == NULL)
   {
      pgexporter_log_error("Invalid parameters for HTTP invoke");
      goto error;
   }

   bool response_owned = false;
   pgexporter_log_trace("Invoking HTTP request");

   if (*response != NULL)
   {
      http_response = *response;
   }
   else
   {
      http_response = (struct http_response*)malloc(sizeof(struct http_response));
      if (http_response == NULL)
      {
         pgexporter_log_error("Failed to allocate HTTP response structure");
         goto error;
      }
      memset(http_response, 0, sizeof(struct http_response));
      response_owned = true;
   }

   if (http_build_request(connection, request, &full_request, &full_request_size))
   {
      pgexporter_log_error("Failed to build HTTP request");
      goto error;
   }

   msg_request = (struct message*)malloc(sizeof(struct message));
   if (msg_request == NULL)
   {
      pgexporter_log_error("Failed to allocate message structure");
      goto error;
   }

   memset(msg_request, 0, sizeof(struct message));
   msg_request->data = full_request;
   msg_request->length = full_request_size;

   error = 0;
   if (request->read_cb != NULL)
   {
      char stream_buffer[8192];
      struct message stream_msg;
      ssize_t n;

      memset(&stream_msg, 0, sizeof(struct message));
      if (pgexporter_write_message(connection->ssl, connection->socket, msg_request) != MESSAGE_STATUS_OK)
      {
         pgexporter_log_error("Failed to send HTTP headers for streaming request");
         goto error;
      }
      while ((n = (ssize_t)request->read_cb(stream_buffer, sizeof(stream_buffer), request->read_userdata)) > 0)
      {
         stream_msg.data = stream_buffer;
         stream_msg.length = n;
         if (pgexporter_write_message(connection->ssl, connection->socket, &stream_msg) != MESSAGE_STATUS_OK)
         {
            pgexporter_log_error("Failed to stream HTTP request body");
            goto error;
         }
      }
      goto response;
   }
req:
   if (error < 5)
   {
      status = pgexporter_write_message(connection->ssl, connection->socket, msg_request);
      if (status != MESSAGE_STATUS_OK)
      {
         error++;
         pgexporter_log_debug("Write failed, retrying (%d/5)", error);
         goto req;
      }
   }
   else
   {
      pgexporter_log_error("Failed to write after 5 attempts");
      goto error;
   }

response:
   status = http_read_response_header(connection->ssl, connection->socket, &header_text, http_response);
   if (status != MESSAGE_STATUS_OK)
   {
      pgexporter_log_error("Failed to read HTTP response header");
      goto error;
   }
   status = http_parse_header(&header_text, http_response);
   if (status != PGEXPORTER_HTTP_STATUS_OK)
   {
      pgexporter_log_error("Failed to parse HTTP response header");
      goto error;
   }
   status = http_read_response_body(connection->ssl, connection->socket, http_response);
   if (status != MESSAGE_STATUS_OK)
   {
      pgexporter_log_error("Failed to read HTTP response body");
      goto error;
   }

   *response = http_response;

   free(full_request);
   free(header_text);
   free(msg_request);

   return PGEXPORTER_HTTP_STATUS_OK;

error:
   free(full_request);
   free(header_text);
   free(msg_request);
   if (http_response != NULL && response_owned)
   {
      pgexporter_http_response_destroy(http_response);
   }

   return PGEXPORTER_HTTP_STATUS_ERROR;
}

int
pgexporter_http_request_destroy(struct http_request* request)
{
   if (request != NULL)
   {
      free(request->path);
      pgexporter_deque_destroy(request->payload.headers);
      free(request->payload.data);
      free(request);
   }

   return PGEXPORTER_HTTP_STATUS_OK;
}

int
pgexporter_http_response_destroy(struct http_response* response)
{
   if (response != NULL)
   {
      pgexporter_deque_destroy(response->payload.headers);
      free(response->payload.data);
      free(response);
   }

   return PGEXPORTER_HTTP_STATUS_OK;
}

int
pgexporter_http_destroy(struct http* connection)
{
   if (connection != NULL)
   {
      if (connection->ssl != NULL)
      {
         pgexporter_close_ssl(connection->ssl);
      }

      if (connection->socket != -1)
      {
         pgexporter_disconnect(connection->socket);
      }

      free(connection->hostname);
      free(connection);
   }

   return PGEXPORTER_HTTP_STATUS_OK;
}
static ssize_t
http_read_bytes(SSL* ssl, int socket, char* buffer, size_t size)
{
   ssize_t bytes_read;

   while (1)
   {
      if (ssl)
      {
         bytes_read = SSL_read(ssl, buffer, size);
         if (bytes_read <= 0)
         {
            int err = SSL_get_error(ssl, bytes_read);
            if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE)
               continue;
            if (err == SSL_ERROR_ZERO_RETURN)
               break;
            goto error;
         }
      }
      else
      {
         bytes_read = read(socket, buffer, size);
         if (bytes_read == 0)
            break;
         if (bytes_read < 0)
         {
            if (bytes_read < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
               continue;
            goto error;
         }
      }
      return bytes_read;
   }
   return 0;
error:
   return -1;
}

static int
http_read_response_header(SSL* ssl, int socket,
                          char** header_text,
                          struct http_response* http_response)
{
   char buffer[8192];
   ssize_t bytes_read;
   size_t total = 0;
   char* end = NULL;

   *header_text = NULL;

   // read to the buffer
   while (!end)
   {
      bytes_read = http_read_bytes(ssl, socket, buffer, sizeof(buffer) - 1);
      if (bytes_read <= 0)
      {
         goto error;
      }

      char* appended = pgexporter_append_bytes(*header_text, buffer, (size_t)bytes_read, total);
      if (appended == NULL)
      {
         *header_text = NULL;
         goto error;
      }
      *header_text = appended;
      total += (size_t)bytes_read;

      end = strstr(*header_text, "\r\n\r\n");
      if (end != NULL)
      {
         if ((size_t)((end - *header_text) + 4) > MAX_HEADER_SIZE)
         {
            goto error;
         }
      }
      else if (total > MAX_HEADER_SIZE)
      {
         goto error;
      }
   }

   // store the rest as body/data of the http request
   // add 4 bytes for the \r\n\r\n CLRF
   size_t header_len = (end - *header_text) + 4;
   size_t extra = total - header_len;

   if (extra > 0)
   {
      http_response->payload.data = malloc(extra + 1);
      if (!http_response->payload.data)
      {
         goto error;
      }

      memcpy(http_response->payload.data, *header_text + header_len, extra);
      ((char*)http_response->payload.data)[extra] = '\0';
      http_response->payload.data_size = extra;
   }

   (*header_text)[header_len] = '\0';
   return MESSAGE_STATUS_OK;
error:
   free(*header_text);
   *header_text = NULL;
   return MESSAGE_STATUS_ERROR;
}

static int
http_read_chunked_trailing(SSL* ssl, int socket, const char* prefetched, size_t prefetched_size,
                           size_t* prefetched_pos, char trailing[2])
{
   for (int i = 0; i < 2; i++)
   {
      if (*prefetched_pos < prefetched_size)
      {
         trailing[i] = prefetched[(*prefetched_pos)++];
      }
      else if (http_read_bytes(ssl, socket, &trailing[i], 1) != 1)
      {
         return 1;
      }
   }

   return 0;
}

static int
http_read_chunked_body(SSL* ssl, int socket, struct http_response* http_response)
{
   char buffer[8192];
   ssize_t bytes_read;
   char* prefetched = (char*)http_response->payload.data;
   size_t prefetched_size = http_response->payload.data_size;
   size_t prefetched_pos = 0;

   // body bytes may already be buffered while reading headers; chunk decode
   // from those bytes first, then continue reading from the socket.
   http_response->payload.data = NULL;
   http_response->payload.data_size = 0;

   while (1)
   {
      // read chunk size line
      char chunk_size_line[32] = {0};
      int line_pos = 0;
      bool saw_lf = false;

      while (line_pos < (int)sizeof(chunk_size_line) - 1)
      {
         char c;
         // check the prefetched bytes for ordering them
         if (prefetched_pos < prefetched_size)
         {
            c = prefetched[prefetched_pos++];
            bytes_read = 1;
         }
         else
         {
            bytes_read = http_read_bytes(ssl, socket, &c, 1);
         }
         if (bytes_read <= 0)
            goto error;

         if (c == '\n')
         {
            saw_lf = true;
            break;
         }
         if (c != '\r')
            chunk_size_line[line_pos++] = c;
      }

      if (!saw_lf || !isxdigit((unsigned char)chunk_size_line[0]))
      {
         goto error;
      }

      char* endptr = NULL;
      errno = 0;
      unsigned long parsed_size = strtoul(chunk_size_line, &endptr, 16);
      if (errno == ERANGE || endptr == chunk_size_line)
      {
         goto error;
      }
      while (*endptr == ' ' || *endptr == '\t')
      {
         endptr++;
      }
      if (*endptr != '\0' && *endptr != ';')
      {
         goto error;
      }
      size_t chunk_size = (size_t)parsed_size;

      // last chunk
      // we read 2 bytes here cause the \r\n
      if (chunk_size == 0)
      {
         char trailing[2];
         if (http_read_chunked_trailing(ssl, socket, prefetched, prefetched_size, &prefetched_pos, trailing))
         {
            goto error;
         }
         break;
      }

      // read chucnk data
      size_t chunk_read = 0;
      while (chunk_read < chunk_size)
      {
         size_t to_read = chunk_size - chunk_read;
         if (to_read > sizeof(buffer) - 1)
            to_read = sizeof(buffer) - 1;

         // check if the prefetched bytes are available
         if (prefetched_pos < prefetched_size)
         {
            size_t remaining_prefetched = prefetched_size - prefetched_pos;
            size_t from_prefetched = to_read < remaining_prefetched ? to_read : remaining_prefetched;
            memcpy(buffer, prefetched + prefetched_pos, from_prefetched);
            prefetched_pos += from_prefetched;
            bytes_read = (ssize_t)from_prefetched;
         }
         else
         {
            bytes_read = http_read_bytes(ssl, socket, buffer, to_read);
         }
         if (bytes_read <= 0)
            goto error;

         if (http_response->write_cb != NULL)
         {
            if (http_response->write_cb(buffer, bytes_read, http_response->write_userdata) != (size_t)bytes_read)
               goto error;
         }
         else
         {
            char* appended = pgexporter_append_bytes(http_response->payload.data, buffer, (size_t)bytes_read, http_response->payload.data_size);
            if (appended == NULL)
            {
               http_response->payload.data = NULL;
               http_response->payload.data_size = 0;
               goto error;
            }
            http_response->payload.data = appended;
            http_response->payload.data_size += bytes_read;
         }
         chunk_read += bytes_read;
      }
      // the chunk size must match
      // notice it does not include the \r\n
      if (chunk_read != chunk_size)
         goto error;

      // read the trailing CLF or \r\n
      char trailing[2];
      if (http_read_chunked_trailing(ssl, socket, prefetched, prefetched_size, &prefetched_pos, trailing))
      {
         goto error;
      }

      if (trailing[0] != '\r' || trailing[1] != '\n')
         goto error;
   }

   free(prefetched);
   return MESSAGE_STATUS_OK;
error:
   free(prefetched);
   return MESSAGE_STATUS_ERROR;
}

static int
http_read_content_length_body(SSL* ssl, int socket, struct http_response* http_response, size_t content_length)
{
   char buffer[8192];
   ssize_t bytes_read;
   char* prefetched = (char*)http_response->payload.data;
   size_t prefetched_size = http_response->payload.data_size;
   size_t remaining;

   if (prefetched_size > content_length)
   {
      goto error;
   }

   if (http_response->write_cb != NULL && prefetched_size > 0)
   {
      if (http_response->write_cb(prefetched, prefetched_size, http_response->write_userdata) != prefetched_size)
      {
         free(prefetched);
         http_response->payload.data = NULL;
         http_response->payload.data_size = 0;
         goto error;
      }
      free(prefetched);
      http_response->payload.data = NULL;
      http_response->payload.data_size = 0;
   }

   remaining = content_length - prefetched_size;

   while (remaining > 0)
   {
      size_t to_read = remaining > sizeof(buffer) - 1 ? sizeof(buffer) - 1 : remaining;

      bytes_read = http_read_bytes(ssl, socket, buffer, to_read);
      if (bytes_read <= 0)
         goto error;

      if (http_response->write_cb != NULL)
      {
         if (http_response->write_cb(buffer, bytes_read, http_response->write_userdata) != (size_t)bytes_read)
            goto error;
      }
      else
      {
         char* appended = pgexporter_append_bytes(http_response->payload.data, buffer, (size_t)bytes_read, http_response->payload.data_size);
         if (appended == NULL)
         {
            http_response->payload.data = NULL;
            http_response->payload.data_size = 0;
            goto error;
         }
         http_response->payload.data = appended;
         http_response->payload.data_size += bytes_read;
      }
      remaining -= bytes_read;
   }

   return MESSAGE_STATUS_OK;
error:
   return MESSAGE_STATUS_ERROR;
}
static int
http_read_EOF_body(SSL* ssl, int socket, struct http_response* http_response)
{
   char buffer[8192];
   ssize_t bytes_read;

   if (http_response->write_cb != NULL && http_response->payload.data_size > 0)
   {
      if (http_response->write_cb(http_response->payload.data, http_response->payload.data_size, http_response->write_userdata) != http_response->payload.data_size)
      {
         free(http_response->payload.data);
         http_response->payload.data = NULL;
         http_response->payload.data_size = 0;
         goto error;
      }
      free(http_response->payload.data);
      http_response->payload.data = NULL;
      http_response->payload.data_size = 0;
   }

   while (1)
   {
      size_t to_read = sizeof(buffer) - 1;

      bytes_read = http_read_bytes(ssl, socket, buffer, to_read);
      if (bytes_read < 0)
         goto error;
      if (bytes_read == 0)
         break;

      if (http_response->write_cb != NULL)
      {
         if (http_response->write_cb(buffer, bytes_read, http_response->write_userdata) != (size_t)bytes_read)
            goto error;
      }
      else
      {
         char* appended = pgexporter_append_bytes(http_response->payload.data, buffer, (size_t)bytes_read, http_response->payload.data_size);
         if (appended == NULL)
         {
            http_response->payload.data = NULL;
            http_response->payload.data_size = 0;
            goto error;
         }
         http_response->payload.data = appended;
         http_response->payload.data_size += bytes_read;
      }
   }

   return MESSAGE_STATUS_OK;
error:
   return MESSAGE_STATUS_ERROR;
}

static int
http_read_response_body(SSL* ssl, int socket, struct http_response* http_response)
{
   if (!http_response)
      return MESSAGE_STATUS_ERROR;

   char* transfer_encoding = http_get_header(http_response->payload.headers, "Transfer-Encoding");
   char* cl_str = http_get_header(http_response->payload.headers, "Content-Length");

   // handle chunked transfer_encoding
   if (transfer_encoding && contains_ignore_case(transfer_encoding, "chunked"))
   {
      return http_read_chunked_body(ssl, socket, http_response);
   }

   // handle content length
   if (cl_str)
   {
      size_t content_length = strtoul(cl_str, NULL, 10);
      return http_read_content_length_body(ssl, socket, http_response, content_length);
   }

   return http_read_EOF_body(ssl, socket, http_response);
}
static int
http_parse_header(char** header_text, struct http_response* http_response)
{
   char* p = NULL;
   char* original = NULL;
   int result = PGEXPORTER_HTTP_STATUS_ERROR;

   if (!header_text || !*header_text || !http_response)
   {
      pgexporter_log_error("Invalid parameters for parsing HTTP header");
      goto error;
   }

   if (pgexporter_deque_create(false, &http_response->payload.headers))
   {
      pgexporter_log_error("Failed to create headers deque for response");
      goto error;
   }

   // make a copy to work on
   original = p = strdup(*header_text);
   if (!p)
   {
      pgexporter_log_error("Failed to duplicate header text");
      goto error;
   }

   // parse the status line
   char* line_end = strstr(p, "\r\n");
   if (!line_end)
      goto cleanup;

   *line_end = '\0';

   if (sscanf(p, "HTTP/%*s %d", &http_response->status_code) != 1)
      goto cleanup;

   p = line_end + 2;
   //parse headers
   while (1)
   {
      line_end = strstr(p, "\r\n");
      if (!line_end)
         goto cleanup;

      if (line_end == p)
      {
         result = PGEXPORTER_HTTP_STATUS_OK;
         break;
      }

      *line_end = '\0';

      char* colon = strchr(p, ':');
      if (!colon)
         goto cleanup;

      *colon = '\0';

      char* key = p;
      char* value = colon + 1;

      while (*value == ' ' || *value == '\t')
         value++;

      if (pgexporter_deque_add(http_response->payload.headers, key, (uintptr_t)value, ValueString))
      {
         pgexporter_log_warn("Failed to add header key %s with value %s", key, value);
      }

      p = line_end + 2;
   }

cleanup:
   free(original);

   if (result != PGEXPORTER_HTTP_STATUS_OK)
   {
      pgexporter_deque_destroy(http_response->payload.headers);
      http_response->payload.headers = NULL;
   }

   return result;
error:
   pgexporter_deque_destroy(http_response->payload.headers);
   return PGEXPORTER_HTTP_STATUS_ERROR;
}

static int
http_build_request(struct http* connection, struct http_request* request, char** full_request, size_t* full_request_size)
{
   char* method_str = NULL;
   char* request_line = NULL;
   char* headers = NULL;
   char* user_agent = NULL;
   char content_length[32];
   size_t header_len = 0;
   size_t total_len = 0;

   if (connection == NULL || request == NULL || full_request == NULL || full_request_size == NULL)
   {
      pgexporter_log_error("Invalid parameters for HTTP build request");
      goto error;
   }

   method_str = http_method_to_string(request->method);
   if (method_str == NULL)
   {
      pgexporter_log_error("Invalid HTTP method: %d", request->method);
      goto error;
   }

   request_line = pgexporter_append(request_line, method_str);
   request_line = pgexporter_append(request_line, " ");
   request_line = pgexporter_append(request_line, request->path);
   request_line = pgexporter_append(request_line, " HTTP/1.1\r\n");

   headers = pgexporter_append(headers, "Host: ");
   headers = pgexporter_append(headers, connection->hostname);
   headers = pgexporter_append(headers, "\r\n");

   user_agent = pgexporter_append(user_agent, "pgexporter/");
   user_agent = pgexporter_append(user_agent, VERSION);
   headers = pgexporter_append(headers, "User-Agent: ");
   headers = pgexporter_append(headers, user_agent);
   headers = pgexporter_append(headers, "\r\n");

   headers = pgexporter_append(headers, "Connection: close\r\n");

   if (request->read_cb == NULL)
   {
      sprintf(content_length, "%zu", request->payload.data_size);
      headers = pgexporter_append(headers, "Content-Length: ");
      headers = pgexporter_append(headers, content_length);
      headers = pgexporter_append(headers, "\r\n");
   }

   if (request->payload.headers != NULL && !pgexporter_deque_empty(request->payload.headers))
   {
      struct deque_iterator* iter = NULL;
      if (pgexporter_deque_iterator_create(request->payload.headers, &iter) == 0)
      {
         while (pgexporter_deque_iterator_next(iter))
         {
            headers = pgexporter_append(headers, iter->tag);
            headers = pgexporter_append(headers, ": ");
            headers = pgexporter_append(headers, (char*)pgexporter_value_data(iter->value));
            headers = pgexporter_append(headers, "\r\n");
         }
         pgexporter_deque_iterator_destroy(iter);
      }
   }

   headers = pgexporter_append(headers, "\r\n");

   header_len = strlen(request_line) + strlen(headers);
   total_len = header_len + (request->read_cb == NULL ? request->payload.data_size : 0);

   *full_request = malloc(total_len + 1);
   if (*full_request == NULL)
   {
      pgexporter_log_error("Failed to allocate memory for full request");
      goto error;
   }

   memcpy(*full_request, request_line, strlen(request_line));
   memcpy(*full_request + strlen(request_line), headers, strlen(headers));

   if (request->read_cb == NULL && request->payload.data_size > 0)
   {
      memcpy(*full_request + header_len, request->payload.data, request->payload.data_size);
   }

   (*full_request)[total_len] = '\0';
   *full_request_size = total_len;

   free(request_line);
   free(headers);
   free(user_agent);

   return PGEXPORTER_HTTP_STATUS_OK;

error:
   free(request_line);
   free(headers);
   free(user_agent);

   return PGEXPORTER_HTTP_STATUS_ERROR;
}

static char*
http_method_to_string(int method)
{
   switch (method)
   {
      case PGEXPORTER_HTTP_GET:
         return "GET";
      case PGEXPORTER_HTTP_POST:
         return "POST";
      case PGEXPORTER_HTTP_PUT:
         return "PUT";
      default:
         return NULL;
   }
}
