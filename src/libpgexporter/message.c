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
#include <logging.h>
#include <memory.h>
#include <message.h>
#include <network.h>
#include <tls.h>
#include <utils.h>

#include <assert.h>
#include <errno.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <shmem.h>
#include <sys/time.h>

static int read_message(int socket, bool block, int timeout, struct message** msg);
static bool wait_for_data(int socket, int timeout, time_t start_time);
static int write_message(int socket, struct message* msg);

static int read_message_from_buffer(struct io_watcher* watcher, struct message** msg);
static int write_message_from_buffer(struct io_watcher* watcher, struct message* msg);

static int ssl_read_message(SSL* ssl, int timeout, struct message** msg);
static int ssl_write_message(SSL* ssl, struct message* msg);

static int create_message(signed char kind, size_t size, struct message** msg);
static int create_target_message(signed char kind, char type, char* name, struct message** msg);

int
pgexporter_read_block_message(SSL* ssl, int socket, struct message** msg)
{
   if (ssl == NULL)
   {
      return read_message(socket, true, 0, msg);
   }

   return ssl_read_message(ssl, 0, msg);
}

static int
read_append(SSL* ssl, int socket, struct message* m, size_t needed, int timeout, time_t start_time)
{
   ssize_t numbytes;

   while ((size_t)m->length < needed)
   {
      if (ssl != NULL)
      {
         numbytes = SSL_read(ssl, (char*)m->data + m->length, DEFAULT_BUFFER_SIZE - m->length);

         if (numbytes <= 0)
         {
            int err = SSL_get_error(ssl, numbytes);
            ERR_clear_error();

            switch (err)
            {
               case SSL_ERROR_WANT_READ:
               case SSL_ERROR_WANT_WRITE:
                  continue;
               case SSL_ERROR_ZERO_RETURN:
                  return MESSAGE_STATUS_ZERO;
               default:
                  return MESSAGE_STATUS_ERROR;
            }
         }
      }
      else
      {
         numbytes = read(socket, (char*)m->data + m->length, DEFAULT_BUFFER_SIZE - m->length);

         if (numbytes == 0)
         {
            return MESSAGE_STATUS_ZERO;
         }
         else if (numbytes < 0)
         {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
            {
               errno = 0;
               if (!wait_for_data(socket, timeout, start_time))
               {
                  return MESSAGE_STATUS_ERROR;
               }
               continue;
            }

            pgexporter_log_error("read error: fd=%d errno=%d", socket, errno);
            errno = 0;
            return MESSAGE_STATUS_ERROR;
         }
      }

      m->length += numbytes;
   }

   return MESSAGE_STATUS_OK;
}

int
pgexporter_read_complete_message(SSL* ssl, int socket, struct message** msg)
{
   return pgexporter_read_complete_timeout_message(ssl, socket, 0, msg);
}

int
pgexporter_read_complete_timeout_message(SSL* ssl, int socket, int timeout, struct message** msg)
{
   int status;
   int32_t length;
   size_t total;
   time_t start_time;
   struct message* m = NULL;

   *msg = NULL;

   start_time = time(NULL);

   status = pgexporter_read_timeout_message(ssl, socket, timeout, &m);
   if (status != MESSAGE_STATUS_OK)
   {
      return status;
   }

   /* kind (1 byte) + length (4 bytes, includes itself) */
   status = read_append(ssl, socket, m, 5, timeout, start_time);
   if (status != MESSAGE_STATUS_OK)
   {
      return status;
   }

   length = pgexporter_read_int32((char*)m->data + 1);
   if (length < 4 || (size_t)length + 1 > DEFAULT_BUFFER_SIZE)
   {
      pgexporter_log_error("Invalid message length: fd=%d kind=%c length=%d", socket, m->kind, length);
      return MESSAGE_STATUS_ERROR;
   }

   total = (size_t)length + 1;

   status = read_append(ssl, socket, m, total, timeout, start_time);
   if (status != MESSAGE_STATUS_OK)
   {
      return status;
   }

   *msg = m;

   return MESSAGE_STATUS_OK;
}

int
pgexporter_read_timeout_message(SSL* ssl, int socket, int timeout, struct message** msg)
{
   if (ssl == NULL)
   {
      return read_message(socket, true, timeout, msg);
   }

   return ssl_read_message(ssl, timeout, msg);
}

int
pgexporter_write_message(SSL* ssl, int socket, struct message* msg)
{
   if (ssl == NULL)
   {
      return write_message(socket, msg);
   }

   return ssl_write_message(ssl, msg);
}

void
pgexporter_clear_message(void)
{
   pgexporter_memory_free();
}

struct message*
pgexporter_copy_message(struct message* msg)
{
   struct message* copy = NULL;

#ifdef DEBUG
   assert(msg != NULL);
   assert(msg->data != NULL);
   assert(msg->length > 0);
#endif

   copy = (struct message*)malloc(sizeof(struct message));
   copy->data = malloc(msg->length);

   copy->kind = msg->kind;
   copy->length = msg->length;
   memcpy(copy->data, msg->data, msg->length);

   return copy;
}

void
pgexporter_free_message(struct message* msg)
{
   if (msg)
   {
      if (msg->data)
      {
         free(msg->data);
         msg->data = NULL;
      }

      free(msg);
      msg = NULL;
   }
}

bool
pgexporter_connection_isvalid(SSL* ssl, int socket)
{
   int status;
   int size = 15;

   char valid[size];
   struct message msg;
   struct message* reply = NULL;

   memset(&msg, 0, sizeof(struct message));
   memset(&valid, 0, sizeof(valid));

   pgexporter_write_byte(&valid, 'Q');
   pgexporter_write_int32(&(valid[1]), size - 1);
   pgexporter_write_string(&(valid[5]), "SELECT 1;");

   msg.kind = 'Q';
   msg.length = size;
   msg.data = &valid;

   if (ssl != NULL)
   {
      status = ssl_write_message(ssl, &msg);
   }
   else
   {
      status = write_message(socket, &msg);
   }
   if (status != MESSAGE_STATUS_OK)
   {
      goto error;
   }

   if (ssl != NULL)
   {
      status = ssl_read_message(ssl, 0, &reply);
   }
   else
   {
      status = read_message(socket, true, 0, &reply);
   }
   if (status != MESSAGE_STATUS_OK)
   {
      goto error;
   }

   if (reply->kind == 'E')
   {
      goto error;
   }

   pgexporter_clear_message();

   return true;

error:
   if (reply)
   {
      pgexporter_clear_message();
   }

   return false;
}

void
pgexporter_log_message(struct message* msg)
{
   if (msg == NULL)
   {
      pgexporter_log_info("Message is NULL");
   }
   else if (msg->data == NULL)
   {
      pgexporter_log_info("Message DATA is NULL");
   }
   else
   {
      pgexporter_log_mem(msg->data, msg->length);
   }
}

int
pgexporter_write_empty(SSL* ssl, int socket)
{
   char zero[1];
   struct message msg;

   memset(&msg, 0, sizeof(struct message));
   memset(&zero, 0, sizeof(zero));

   msg.kind = 0;
   msg.length = 1;
   msg.data = &zero;

   if (ssl == NULL)
   {
      return write_message(socket, &msg);
   }

   return ssl_write_message(ssl, &msg);
}

int
pgexporter_write_notice(SSL* ssl, int socket)
{
   char notice[1];
   struct message msg;

   memset(&msg, 0, sizeof(struct message));
   memset(&notice, 0, sizeof(notice));

   notice[0] = 'N';

   msg.kind = 'N';
   msg.length = 1;
   msg.data = &notice;

   if (ssl == NULL)
   {
      return write_message(socket, &msg);
   }

   return ssl_write_message(ssl, &msg);
}

int
pgexporter_write_tls(SSL* ssl, int socket)
{
   char tls[1];
   struct message msg;

   memset(&msg, 0, sizeof(struct message));
   memset(&tls, 0, sizeof(tls));

   tls[0] = 'S';

   msg.kind = 'S';
   msg.length = 1;
   msg.data = &tls;

   if (ssl == NULL)
   {
      return write_message(socket, &msg);
   }

   return ssl_write_message(ssl, &msg);
}

int
pgexporter_write_terminate(SSL* ssl, int socket)
{
   char terminate[5];
   struct message msg;

   memset(&msg, 0, sizeof(struct message));
   memset(&terminate, 0, sizeof(terminate));

   pgexporter_write_byte(&terminate, 'X');
   pgexporter_write_int32(&(terminate[1]), 4);

   msg.kind = 'X';
   msg.length = 5;
   msg.data = &terminate;

   if (ssl == NULL)
   {
      return write_message(socket, &msg);
   }

   return ssl_write_message(ssl, &msg);
}

int
pgexporter_write_connection_refused(SSL* ssl, int socket)
{
   int size = 46;
   char connection_refused[size];
   struct message msg;

   memset(&msg, 0, sizeof(struct message));
   memset(&connection_refused, 0, sizeof(connection_refused));

   pgexporter_write_byte(&connection_refused, 'E');
   pgexporter_write_int32(&(connection_refused[1]), size - 1);
   pgexporter_write_string(&(connection_refused[5]), "SFATAL");
   pgexporter_write_string(&(connection_refused[12]), "VFATAL");
   pgexporter_write_string(&(connection_refused[19]), "C53300");
   pgexporter_write_string(&(connection_refused[26]), "Mconnection refused");

   msg.kind = 'E';
   msg.length = size;
   msg.data = &connection_refused;

   if (ssl == NULL)
   {
      return write_message(socket, &msg);
   }

   return ssl_write_message(ssl, &msg);
}

int
pgexporter_write_connection_refused_old(SSL* ssl, int socket)
{
   int size = 20;
   char connection_refused[size];
   struct message msg;

   memset(&msg, 0, sizeof(struct message));
   memset(&connection_refused, 0, sizeof(connection_refused));

   pgexporter_write_byte(&connection_refused, 'E');
   pgexporter_write_string(&(connection_refused[1]), "connection refused");

   msg.kind = 'E';
   msg.length = size;
   msg.data = &connection_refused;

   if (ssl == NULL)
   {
      return write_message(socket, &msg);
   }

   return ssl_write_message(ssl, &msg);
}

int
pgexporter_create_auth_password_response(char* password, struct message** msg)
{
   struct message* m = NULL;
   size_t size;

   size = 6 + strlen(password);

   m = (struct message*)malloc(sizeof(struct message));
   m->data = malloc(size);

   memset(m->data, 0, size);

   m->kind = 'p';
   m->length = size;

   pgexporter_write_byte(m->data, 'p');
   pgexporter_write_int32(m->data + 1, size - 1);
   pgexporter_write_string(m->data + 5, password);

   *msg = m;

   return MESSAGE_STATUS_OK;
}

int
pgexporter_write_auth_scram256(SSL* ssl, int socket)
{
   char scram[24];
   struct message msg;

   memset(&msg, 0, sizeof(struct message));
   memset(&scram, 0, sizeof(scram));

   scram[0] = 'R';
   pgexporter_write_int32(&(scram[1]), 23);
   pgexporter_write_int32(&(scram[5]), 10);
   pgexporter_write_string(&(scram[9]), "SCRAM-SHA-256");

   msg.kind = 'R';
   msg.length = 24;
   msg.data = &scram;

   if (ssl == NULL)
   {
      return write_message(socket, &msg);
   }

   return ssl_write_message(ssl, &msg);
}

int
pgexporter_create_auth_scram256_response(char* nounce, struct message** msg)
{
   struct message* m = NULL;
   size_t size;

   size = 1 + 4 + 13 + 4 + 9 + strlen(nounce);

   m = (struct message*)malloc(sizeof(struct message));
   m->data = malloc(size);

   memset(m->data, 0, size);

   m->kind = 'p';
   m->length = size;

   pgexporter_write_byte(m->data, 'p');
   pgexporter_write_int32(m->data + 1, size - 1);
   pgexporter_write_string(m->data + 5, "SCRAM-SHA-256");
   pgexporter_write_string(m->data + 22, " n,,n=,r=");
   pgexporter_write_string(m->data + 31, nounce);

   *msg = m;

   return MESSAGE_STATUS_OK;
}

int
pgexporter_create_auth_scram256_continue(char* cn, char* sn, char* salt, struct message** msg)
{
   struct message* m = NULL;
   size_t size;

   size = 1 + 4 + 4 + 2 + strlen(cn) + strlen(sn) + 3 + strlen(salt) + 7;

   m = (struct message*)malloc(sizeof(struct message));
   m->data = malloc(size);

   memset(m->data, 0, size);

   m->kind = 'R';
   m->length = size;

   pgexporter_write_byte(m->data, 'R');
   pgexporter_write_int32(m->data + 1, size - 1);
   pgexporter_write_int32(m->data + 5, 11);
   pgexporter_write_string(m->data + 9, "r=");
   pgexporter_write_string(m->data + 11, cn);
   pgexporter_write_string(m->data + 11 + strlen(cn), sn);
   pgexporter_write_string(m->data + 11 + strlen(cn) + strlen(sn), ",s=");
   pgexporter_write_string(m->data + 11 + strlen(cn) + strlen(sn) + 3, salt);
   pgexporter_write_string(m->data + 11 + strlen(cn) + strlen(sn) + 3 + strlen(salt), ",i=4096");

   *msg = m;

   return MESSAGE_STATUS_OK;
}

int
pgexporter_create_auth_scram256_continue_response(char* wp, char* p, struct message** msg)
{
   struct message* m = NULL;
   size_t size;

   size = 1 + 4 + strlen(wp) + 3 + strlen(p);

   m = (struct message*)malloc(sizeof(struct message));
   m->data = malloc(size);

   memset(m->data, 0, size);

   m->kind = 'p';
   m->length = size;

   pgexporter_write_byte(m->data, 'p');
   pgexporter_write_int32(m->data + 1, size - 1);
   pgexporter_write_string(m->data + 5, wp);
   pgexporter_write_string(m->data + 5 + strlen(wp), ",p=");
   pgexporter_write_string(m->data + 5 + strlen(wp) + 3, p);

   *msg = m;

   return MESSAGE_STATUS_OK;
}

int
pgexporter_create_auth_scram256_final(char* ss, struct message** msg)
{
   struct message* m = NULL;
   size_t size;

   size = 1 + 4 + 4 + 2 + strlen(ss);

   m = (struct message*)malloc(sizeof(struct message));
   m->data = malloc(size);

   memset(m->data, 0, size);

   m->kind = 'R';
   m->length = size;

   pgexporter_write_byte(m->data, 'R');
   pgexporter_write_int32(m->data + 1, size - 1);
   pgexporter_write_int32(m->data + 5, 12);
   pgexporter_write_string(m->data + 9, "v=");
   pgexporter_write_string(m->data + 11, ss);

   *msg = m;

   return MESSAGE_STATUS_OK;
}

int
pgexporter_write_auth_success(SSL* ssl, int socket)
{
   char success[9];
   struct message msg;

   memset(&msg, 0, sizeof(struct message));
   memset(&success, 0, sizeof(success));

   success[0] = 'R';
   pgexporter_write_int32(&(success[1]), 8);
   pgexporter_write_int32(&(success[5]), 0);

   msg.kind = 'R';
   msg.length = 9;
   msg.data = &success;

   if (ssl == NULL)
   {
      return write_message(socket, &msg);
   }

   return ssl_write_message(ssl, &msg);
}

int
pgexporter_create_ssl_message(struct message** msg)
{
   struct message* m = NULL;
   size_t size;

   size = 8;

   m = (struct message*)malloc(sizeof(struct message));
   m->data = malloc(size);

   memset(m->data, 0, size);

   m->kind = 0;
   m->length = size;

   pgexporter_write_int32(m->data, size);
   pgexporter_write_int32(m->data + 4, 80877103);

   *msg = m;

   return MESSAGE_STATUS_OK;
}

int
pgexporter_create_startup_message(char* username, char* database, struct message** msg)
{
   struct message* m = NULL;
   size_t size;
   size_t us;
   size_t ds;

   us = strlen(username);
   ds = strlen(database);
   size = 4 + 4 + 4 + 1 + us + 1 + 8 + 1 + ds + 1 + 17 + 11 + 1;

   m = (struct message*)malloc(sizeof(struct message));
   m->data = malloc(size);

   memset(m->data, 0, size);

   m->kind = 0;
   m->length = size;

   pgexporter_write_int32(m->data, size);
   pgexporter_write_int32(m->data + 4, 196608);
   pgexporter_write_string(m->data + 8, "user");
   pgexporter_write_string(m->data + 13, username);
   pgexporter_write_string(m->data + 13 + us + 1, "database");
   pgexporter_write_string(m->data + 13 + us + 1 + 9, database);
   pgexporter_write_string(m->data + 13 + us + 1 + 9 + ds + 1, "application_name");
   pgexporter_write_string(m->data + 13 + us + 1 + 9 + ds + 1 + 17, "pgexporter");

   *msg = m;

   return MESSAGE_STATUS_OK;
}

int
pgexporter_create_query_message(char* sql, struct message** msg)
{
   struct message* m = NULL;

   *msg = NULL;

   if (sql == NULL)
   {
      goto error;
   }

   if (create_message('Q', 1 + 4 + strlen(sql) + 1, &m))
   {
      goto error;
   }

   pgexporter_write_string(m->data + 5, sql);

   *msg = m;

   return 0;

error:

   return 1;
}

int
pgexporter_create_parse_message(char* stmt, char* sql, int nparams, struct message** msg)
{
   struct message* m = NULL;
   size_t offset;

   *msg = NULL;

   if (stmt == NULL || sql == NULL || nparams < 0 || nparams > UINT16_MAX)
   {
      goto error;
   }

   if (create_message('P', 1 + 4 + strlen(stmt) + 1 + strlen(sql) + 1 + 2 + (4 * (size_t)nparams), &m))
   {
      goto error;
   }

   offset = 5;
   pgexporter_write_string(m->data + offset, stmt);
   offset += strlen(stmt) + 1;
   pgexporter_write_string(m->data + offset, sql);
   offset += strlen(sql) + 1;
   pgexporter_write_uint16(m->data + offset, (uint16_t)nparams);

   /* Parameter type OIDs stay 0 from the zeroed buffer */

   *msg = m;

   return 0;

error:

   return 1;
}

int
pgexporter_create_bind_message(char* portal, char* stmt, int nparams, char** values, struct message** msg)
{
   struct message* m = NULL;
   size_t size;
   size_t offset;
   size_t length;

   *msg = NULL;

   if (portal == NULL || stmt == NULL || nparams < 0 || nparams > UINT16_MAX || (nparams > 0 && values == NULL))
   {
      goto error;
   }

   size = 1 + 4 + strlen(portal) + 1 + strlen(stmt) + 1 + 2 + 2 + 2;
   for (int i = 0; i < nparams; i++)
   {
      size += 4;
      if (values[i] != NULL)
      {
         size += strlen(values[i]);
      }
   }

   if (create_message('B', size, &m))
   {
      goto error;
   }

   offset = 5;
   pgexporter_write_string(m->data + offset, portal);
   offset += strlen(portal) + 1;
   pgexporter_write_string(m->data + offset, stmt);
   offset += strlen(stmt) + 1;

   /* No parameter format codes: all text */
   pgexporter_write_uint16(m->data + offset, 0);
   offset += 2;

   pgexporter_write_uint16(m->data + offset, (uint16_t)nparams);
   offset += 2;

   for (int i = 0; i < nparams; i++)
   {
      if (values[i] == NULL)
      {
         pgexporter_write_int32(m->data + offset, -1);
         offset += 4;
         continue;
      }

      length = strlen(values[i]);
      pgexporter_write_int32(m->data + offset, (int32_t)length);
      offset += 4;
      memcpy(m->data + offset, values[i], length);
      offset += length;
   }

   /* No result format codes: all text */
   pgexporter_write_uint16(m->data + offset, 0);

   *msg = m;

   return 0;

error:

   return 1;
}

int
pgexporter_create_describe_message(char type, char* name, struct message** msg)
{
   return create_target_message('D', type, name, msg);
}

int
pgexporter_create_execute_message(char* portal, int max_rows, struct message** msg)
{
   struct message* m = NULL;

   *msg = NULL;

   if (portal == NULL || max_rows < 0)
   {
      goto error;
   }

   if (create_message('E', 1 + 4 + strlen(portal) + 1 + 4, &m))
   {
      goto error;
   }

   pgexporter_write_string(m->data + 5, portal);
   pgexporter_write_int32(m->data + 5 + strlen(portal) + 1, max_rows);

   *msg = m;

   return 0;

error:

   return 1;
}

int
pgexporter_create_sync_message(struct message** msg)
{
   return create_message('S', 1 + 4, msg);
}

int
pgexporter_create_close_message(char type, char* name, struct message** msg)
{
   return create_target_message('C', type, name, msg);
}

static int
read_message(int socket, bool block, int timeout, struct message** msg)
{
   bool keep_read = false;
   ssize_t numbytes;
   time_t start_time;
   struct timeval tv;
   struct message* m = NULL;

   start_time = time(NULL);

   if (unlikely(timeout > 0))
   {
      tv.tv_sec = timeout;
      tv.tv_usec = 0;
      setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
   }

   do
   {
      m = pgexporter_memory_message();

      numbytes = read(socket, m->data, DEFAULT_BUFFER_SIZE);

      if (likely(numbytes > 0))
      {
         m->kind = (signed char)(*((char*)m->data));
         m->length = numbytes;
         *msg = m;

         if (unlikely(timeout > 0))
         {
            tv.tv_sec = 0;
            tv.tv_usec = 0;
            setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
         }

         return MESSAGE_STATUS_OK;
      }
      else if (numbytes == 0)
      {
         pgexporter_memory_free();

         if ((errno == EAGAIN || errno == EWOULDBLOCK) && block)
         {
            keep_read = true;
            errno = 0;
         }
         else
         {
            if (unlikely(timeout > 0))
            {
               tv.tv_sec = 0;
               tv.tv_usec = 0;
               setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
            }

            return MESSAGE_STATUS_ZERO;
         }
      }
      else
      {
         pgexporter_memory_free();

         if ((errno == EAGAIN || errno == EWOULDBLOCK) && block)
         {
            errno = 0;
            keep_read = wait_for_data(socket, timeout, start_time);
         }
         else
         {
            keep_read = false;
         }
      }
   }
   while (keep_read);

   if (unlikely(timeout > 0))
   {
      tv.tv_sec = 0;
      tv.tv_usec = 0;
      setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));

      pgexporter_memory_free();
   }

   return MESSAGE_STATUS_ERROR;
}

static bool
wait_for_data(int socket, int timeout, time_t start_time)
{
   int wait_ms = -1;
   double remaining;
   struct pollfd pfd;

   if (timeout > 0)
   {
      remaining = timeout - difftime(time(NULL), start_time);
      if (remaining <= 0)
      {
         return false;
      }
      wait_ms = (int)(remaining * 1000);
   }

   pfd.fd = socket;
   pfd.events = POLLIN;
   pfd.revents = 0;

   return poll(&pfd, 1, wait_ms) != 0;
}

static int
write_message(int socket, struct message* msg)
{
   bool keep_write = false;
   ssize_t numbytes;
   int offset;
   ssize_t totalbytes;
   ssize_t remaining;
   ssize_t write_size;

#ifdef DEBUG
   assert(msg != NULL);
#endif

   numbytes = 0;
   offset = 0;
   totalbytes = 0;
   remaining = msg->length;

   do
   {
      keep_write = false;

      write_size = MIN(remaining, DEFAULT_BUFFER_SIZE);

      numbytes = write(socket, msg->data + offset, write_size);

      if (numbytes >= 0)
      {
         totalbytes += numbytes;
      }

      if (likely(totalbytes == msg->length))
      {
         return MESSAGE_STATUS_OK;
      }
      else if (numbytes != -1)
      {
         offset += numbytes;
         remaining -= numbytes;

         if (totalbytes == msg->length)
         {
            return MESSAGE_STATUS_OK;
         }

         keep_write = true;
         errno = 0;
      }
      else
      {
         pgexporter_log_debug("Error %d - %zd/%zd (%zd) - %d/%s",
                              socket,
                              numbytes, totalbytes, msg->length,
                              errno, strerror(errno));

         switch (errno)
         {
            case EAGAIN:
               keep_write = true;
               break;
            default:
               keep_write = false;
               break;
         }
         errno = 0;
      }
   }
   while (keep_write);

   return MESSAGE_STATUS_ERROR;
}

static int
ssl_read_message(SSL* ssl, int timeout, struct message** msg)
{
   bool keep_read = false;
   ssize_t numbytes;
   time_t start_time;
   struct message* m = NULL;
   unsigned long err;
   struct tls* t = pgexporter_tls_from_ssl(ssl);

   /* Socket-decoupled wrapper: pump ciphertext via the socket shim. */
   if (t != NULL)
   {
      struct timeval tv;
      size_t nread = 0;
      int rc;

      if (unlikely(timeout > 0))
      {
         tv.tv_sec = timeout;
         tv.tv_usec = 0;
         setsockopt(t->fd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
      }

      m = pgexporter_memory_message();
      rc = pgexporter_tls_socket_read(t, t->fd, m->data, DEFAULT_BUFFER_SIZE, &nread);

      if (unlikely(timeout > 0))
      {
         tv.tv_sec = 0;
         tv.tv_usec = 0;
         setsockopt(t->fd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
      }

      if (rc == PGEXPORTER_TLS_OK && nread > 0)
      {
         m->kind = (signed char)(*((char*)m->data));
         m->length = (ssize_t)nread;
         *msg = m;
         return MESSAGE_STATUS_OK;
      }
      if (rc == PGEXPORTER_TLS_CLOSED)
      {
         return MESSAGE_STATUS_ZERO;
      }
      return MESSAGE_STATUS_ERROR;
   }

   if (unlikely(timeout > 0))
   {
      start_time = time(NULL);
   }

   do
   {
      m = pgexporter_memory_message();

      numbytes = SSL_read(ssl, m->data, DEFAULT_BUFFER_SIZE);

      if (likely(numbytes > 0))
      {
         m->kind = (signed char)(*((char*)m->data));
         m->length = numbytes;
         *msg = m;

         return MESSAGE_STATUS_OK;
      }
      else
      {
         pgexporter_memory_free();

         err = SSL_get_error(ssl, numbytes);
         switch (err)
         {
            case SSL_ERROR_ZERO_RETURN:
               if (timeout > 0)
               {
                  if (difftime(time(NULL), start_time) >= timeout)
                  {
                     return MESSAGE_STATUS_ZERO;
                  }

                  /* Sleep for 100ms */
                  SLEEP(100000000L);
               }
               __attribute__((fallthrough));
            case SSL_ERROR_WANT_READ:
            case SSL_ERROR_WANT_WRITE:
            case SSL_ERROR_WANT_CONNECT:
            case SSL_ERROR_WANT_ACCEPT:
            case SSL_ERROR_WANT_X509_LOOKUP:
#ifndef HAVE_OPENBSD
            case SSL_ERROR_WANT_ASYNC:
            case SSL_ERROR_WANT_ASYNC_JOB:
            case SSL_ERROR_WANT_CLIENT_HELLO_CB:
#endif
               keep_read = true;
               break;
            case SSL_ERROR_SYSCALL:
               err = ERR_get_error();
               pgexporter_log_error("SSL_ERROR_SYSCALL: %s (%d)", strerror(errno), SSL_get_fd(ssl));
               pgexporter_log_error("Reason: %s", ERR_reason_error_string(err));
               errno = 0;
               keep_read = false;
               break;
            case SSL_ERROR_SSL:
               err = ERR_get_error();
               pgexporter_log_error("SSL_ERROR_SSL: %s (%d)", strerror(errno), SSL_get_fd(ssl));
               pgexporter_log_error("Reason: %s", ERR_reason_error_string(err));
               keep_read = false;
               break;
         }
         ERR_clear_error();
      }
   }
   while (keep_read);

   return MESSAGE_STATUS_ERROR;
}

static int
ssl_write_message(SSL* ssl, struct message* msg)
{
   bool keep_write = false;
   ssize_t numbytes;
   int offset;
   ssize_t totalbytes;
   ssize_t remaining;
   int err;
   struct tls* t = pgexporter_tls_from_ssl(ssl);

#ifdef DEBUG
   assert(msg != NULL);
#endif

   /* Socket-decoupled wrapper: encrypt and drain via the socket shim. */
   if (t != NULL)
   {
      if (pgexporter_tls_socket_write(t, t->fd, msg->data, (size_t)msg->length) == PGEXPORTER_TLS_OK)
      {
         return MESSAGE_STATUS_OK;
      }
      return MESSAGE_STATUS_ERROR;
   }

   numbytes = 0;
   offset = 0;
   totalbytes = 0;
   remaining = msg->length;

   do
   {
      numbytes = SSL_write(ssl, msg->data + offset, remaining);

      if (likely(numbytes == msg->length))
      {
         return MESSAGE_STATUS_OK;
      }
      else if (numbytes > 0)
      {
         offset += numbytes;
         totalbytes += numbytes;
         remaining -= numbytes;

         if (totalbytes == msg->length)
         {
            return MESSAGE_STATUS_OK;
         }

         pgexporter_log_debug("SSL/Write %d - %zd/%zd vs %zd", SSL_get_fd(ssl), numbytes, totalbytes, msg->length);
         keep_write = true;
         errno = 0;
      }
      else
      {
         err = SSL_get_error(ssl, numbytes);

         switch (err)
         {
            case SSL_ERROR_ZERO_RETURN:
            case SSL_ERROR_WANT_READ:
            case SSL_ERROR_WANT_WRITE:
            case SSL_ERROR_WANT_CONNECT:
            case SSL_ERROR_WANT_ACCEPT:
            case SSL_ERROR_WANT_X509_LOOKUP:
#ifndef HAVE_OPENBSD
            case SSL_ERROR_WANT_ASYNC:
            case SSL_ERROR_WANT_ASYNC_JOB:
            case SSL_ERROR_WANT_CLIENT_HELLO_CB:
#endif
               errno = 0;
               keep_write = true;
               break;
            case SSL_ERROR_SYSCALL:
               err = ERR_get_error();
               pgexporter_log_error("SSL_ERROR_SYSCALL: %s (%d)", strerror(errno), SSL_get_fd(ssl));
               pgexporter_log_error("Reason: %s", ERR_reason_error_string(err));
               errno = 0;
               keep_write = false;
               break;
            case SSL_ERROR_SSL:
               err = ERR_get_error();
               pgexporter_log_error("SSL_ERROR_SSL: %s (%d)", strerror(errno), SSL_get_fd(ssl));
               pgexporter_log_error("Reason: %s", ERR_reason_error_string(err));
               errno = 0;
               keep_write = false;
               break;
         }
         ERR_clear_error();

         if (!keep_write)
         {
            return MESSAGE_STATUS_ERROR;
         }
      }
   }
   while (keep_write);

   return MESSAGE_STATUS_ERROR;
}

/**
 * Get the message buffer from a watcher
 * @param watcher The I/O watcher
 * @return The message buffer
 */
struct message*
pgexporter_get_watcher_message(struct io_watcher* watcher)
{
   if (watcher != NULL && watcher->msg != NULL)
   {
      return watcher->msg;
   }

   return pgexporter_memory_message();
}

/**
 * Receive a message using a watcher (event loop path)
 * 
 * NOTE: This function is currently UNUSED in pgexporter.
 * pgexporter uses the event loop only for accepting connections on listening sockets.
 * All PostgreSQL I/O uses pgexporter_read_block_message() with traditional blocking I/O.
 * 
 * This function is kept for potential future use if pgexporter implements
 * asynchronous PostgreSQL query execution through the event loop.
 * 
 * To use this with SSL, io_watcher would need to be extended to store SSL* pointers
 * (similar to pgagroal's worker_io structure which has client_ssl and server_ssl).
 * Currently, watcher->ssl is just a bool flag, not an SSL context pointer.
 */
int
pgexporter_recv_message(struct io_watcher* watcher, struct message** msg)
{
   struct configuration* config = (struct configuration*)shmem;
   int rfd = watcher->fds.worker.rcv_fd;

   /* watcher->ssl is just a bool flag indicating SSL is used.
    * To actually use SSL here, we'd need to store SSL* in the watcher
    * (like pgagroal's worker_io which extends io_watcher with client_ssl/server_ssl).
    * For now, fall back to traditional blocking read. */
   if (watcher->ssl)
   {
      return read_message(rfd, false, 0, msg);
   }

   if (config->ev_backend != PGEXPORTER_EVENT_BACKEND_IO_URING)
   {
      return read_message(rfd, false, 0, msg);
   }

   return read_message_from_buffer(watcher, msg);
}

/**
 * Send a message using a watcher (event loop path)
 * 
 * NOTE: This function is currently UNUSED in pgexporter.
 * pgexporter uses the event loop only for accepting connections on listening sockets.
 * All PostgreSQL I/O uses pgexporter_write_message() with traditional blocking I/O.
 * 
 * This function is kept for potential future use if pgexporter implements
 * asynchronous PostgreSQL query execution through the event loop.
 * 
 * To use this with SSL, io_watcher would need to be extended to store SSL* pointers
 * (similar to pgagroal's worker_io structure which has client_ssl and server_ssl).
 * Currently, watcher->ssl is just a bool flag, not an SSL context pointer.
 */
int
pgexporter_send_message(struct io_watcher* watcher, struct message* msg)
{
   struct configuration* config = (struct configuration*)shmem;
   int sfd = watcher->fds.worker.snd_fd;

   /* watcher->ssl is just a bool flag indicating SSL is used.
    * To actually use SSL here, we'd need to store SSL* in the watcher
    * (like pgagroal's worker_io which extends io_watcher with client_ssl/server_ssl).
    * For now, fall back to traditional blocking write. */
   if (watcher->ssl)
   {
      return write_message(sfd, msg);
   }

   if (config->ev_backend != PGEXPORTER_EVENT_BACKEND_IO_URING)
   {
      return write_message(sfd, msg);
   }

   return write_message_from_buffer(watcher, msg);
}

static int
read_message_from_buffer(struct io_watcher* watcher, struct message** msg_p)
{
   struct message* msg = pgexporter_get_watcher_message(watcher);

   if (msg->length == 0)
   {
      return MESSAGE_STATUS_ZERO;
   }

   if (msg->length < 0)
   {
      return MESSAGE_STATUS_ERROR;
   }

   msg->kind = (signed char)(*((char*)msg->data));
   *msg_p = msg;
   return MESSAGE_STATUS_OK;
}

static int
write_message_from_buffer(struct io_watcher* watcher, struct message* msg)
{
   int sent_bytes = pgexporter_event_prep_submit_send(watcher, msg);

   if (msg->length == 0)
   {
      return MESSAGE_STATUS_ZERO;
   }
   if (sent_bytes < msg->length)
   {
      return MESSAGE_STATUS_ERROR;
   }
   return MESSAGE_STATUS_OK;
}

static int
create_message(signed char kind, size_t size, struct message** msg)
{
   struct message* m = NULL;

   *msg = NULL;

   if (size < 5 || size - 1 > INT32_MAX)
   {
      goto error;
   }

   m = (struct message*)malloc(sizeof(struct message));
   if (m == NULL)
   {
      goto error;
   }

   m->data = malloc(size);
   if (m->data == NULL)
   {
      goto error;
   }

   memset(m->data, 0, size);

   m->kind = kind;
   m->length = size;

   pgexporter_write_byte(m->data, kind);
   pgexporter_write_int32(m->data + 1, (int32_t)(size - 1));

   *msg = m;

   return 0;

error:

   free(m);

   return 1;
}

static int
create_target_message(signed char kind, char type, char* name, struct message** msg)
{
   struct message* m = NULL;

   *msg = NULL;

   if ((type != 'S' && type != 'P') || name == NULL)
   {
      goto error;
   }

   if (create_message(kind, 1 + 4 + 1 + strlen(name) + 1, &m))
   {
      goto error;
   }

   pgexporter_write_byte(m->data + 5, type);
   pgexporter_write_string(m->data + 6, name);

   *msg = m;

   return 0;

error:

   return 1;
}
