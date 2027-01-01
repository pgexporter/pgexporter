/*
 * Copyright (C) 2027 The pgexporter community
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
#include <configuration.h>
#include <extension.h>
#include <message.h>
#include <network.h>
#include <pg_query_alts.h>
#include <prometheus.h>
#include <queries.h>
#include <security.h>
#include <shmem.h>
#include <tscommon.h>
#include <utils.h>
#include <yaml_configuration.h>

#include <mctf.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int get_connection(SSL** ssl, int* fd);
static char* query_value(SSL* ssl, int fd, char* sql, int nparams, char** values);

MCTF_TEST(test_database_connection)
{
   struct configuration* config;
   int connected_servers = 0;

   pgexporter_test_setup();

   config = (struct configuration*)shmem;

   pgexporter_open_connections();

   for (int i = 0; i < config->number_of_servers; i++)
   {
      if (config->servers[i].fd != -1)
      {
         connected_servers++;
      }
   }

   MCTF_ASSERT(connected_servers > 0, cleanup, "No servers connected. Expected at least 1 connected server, got %d/%d",
               connected_servers, config->number_of_servers);

cleanup:
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_authenticate_host)
{
   struct configuration* config;
   SSL* ssl = NULL;
   SSL* bad_ssl = NULL;
   int fd = -1;
   int bad_fd = -1;
   int server = -1;
   int user = -1;
   int status;
   char* result = NULL;

   pgexporter_test_setup();

   config = (struct configuration*)shmem;

   for (int i = 0; i < config->number_of_servers; i++)
   {
      if (config->servers[i].type == SERVER_TYPE_POSTGRESQL)
      {
         server = i;
         break;
      }
   }

   MCTF_ASSERT(server >= 0, cleanup, "No PostgreSQL server configured");

   for (int usr = 0; user == -1 && usr < config->number_of_users; usr++)
   {
      if (!strcmp(&config->users[usr].username[0], &config->servers[server].username[0]))
      {
         user = usr;
      }
   }

   MCTF_ASSERT(user >= 0, cleanup, "No user configured for server %s", config->servers[server].name);

   status = pgexporter_authenticate_host(config->servers[server].name,
                                         config->servers[server].host,
                                         config->servers[server].port,
                                         config->servers[server].tls_mode,
                                         config->servers[server].tls_cert_file,
                                         config->servers[server].tls_key_file,
                                         config->servers[server].tls_ca_file,
                                         "postgres",
                                         &config->users[user].username[0],
                                         &config->users[user].password[0],
                                         &ssl, &fd);
   MCTF_ASSERT_INT_EQ(status, AUTH_SUCCESS, cleanup, "authenticate_host failed");
   MCTF_ASSERT(fd != -1, cleanup, "No socket returned");

   result = query_value(ssl, fd, "SELECT 1", 0, NULL);
   MCTF_ASSERT_STR_EQ(result, "1", cleanup, "Query on the authenticated connection failed");

   status = pgexporter_authenticate_host(config->servers[server].name,
                                         config->servers[server].host,
                                         config->servers[server].port,
                                         config->servers[server].tls_mode,
                                         config->servers[server].tls_cert_file,
                                         config->servers[server].tls_key_file,
                                         config->servers[server].tls_ca_file,
                                         "postgres",
                                         &config->users[user].username[0],
                                         "not-the-password",
                                         &bad_ssl, &bad_fd);
   MCTF_ASSERT(status == AUTH_BAD_PASSWORD || status == AUTH_ERROR, cleanup, "Wrong password was not rejected");
   MCTF_ASSERT_INT_EQ(bad_fd, -1, cleanup, "Failed authentication returned a socket");

   status = pgexporter_authenticate_host(config->servers[server].name,
                                         config->servers[server].host,
                                         1,
                                         SERVER_TLS_OFF,
                                         "", "", "",
                                         "postgres",
                                         &config->users[user].username[0],
                                         &config->users[user].password[0],
                                         &bad_ssl, &bad_fd);
   MCTF_ASSERT_INT_EQ(status, AUTH_ERROR, cleanup, "Unreachable port was not reported");
   MCTF_ASSERT_INT_EQ(bad_fd, -1, cleanup, "Failed connection returned a socket");

cleanup:
   free(result);
   if (fd != -1)
   {
      pgexporter_write_terminate(ssl, fd);
      pgexporter_close_ssl(ssl);
      pgexporter_disconnect(fd);
   }
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_version_query)
{
   struct configuration* config;
   struct query* query = NULL;
   struct tuple* current = NULL;
   int ret;
   bool server_tested = false;

   pgexporter_test_setup();

   config = (struct configuration*)shmem;

   pgexporter_open_connections();

   for (int i = 0; i < config->number_of_servers && !server_tested; i++)
   {
      if (config->servers[i].fd != -1)
      {
         ret = pgexporter_query_version(i, &query);
         MCTF_ASSERT(ret == 0, cleanup, "Failed to execute version query on server %s", config->servers[i].name);
         MCTF_ASSERT_PTR_NONNULL(query, cleanup, "Version query returned NULL");

         current = query->tuples;
         MCTF_ASSERT_PTR_NONNULL(current, cleanup, "No version data returned from query");

         pgexporter_free_query(query);
         query = NULL;
         server_tested = true;
      }
   }

   MCTF_ASSERT(server_tested, cleanup, "No servers available for version query test");

cleanup:
   if (query != NULL)
   {
      pgexporter_free_query(query);
   }
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_extension_path)
{
   struct configuration* config;
   char* bin_path = NULL;
   char* program_path = NULL;
   char cwd[1024];
   int ret;
   char* cwd_result;

   pgexporter_test_setup();

   config = (struct configuration*)shmem;

   cwd_result = getcwd(cwd, sizeof(cwd));
   MCTF_ASSERT(cwd_result != NULL, cleanup, "Failed to get current directory");

   program_path = pgexporter_append(program_path, cwd);
   program_path = pgexporter_append(program_path, "/build/src/pgexporter");

   ret = pgexporter_setup_extensions_path(config, program_path, &bin_path);

   MCTF_ASSERT(ret == 0, cleanup, "Extension path setup failed");
   MCTF_ASSERT(bin_path != NULL && strlen(bin_path) > 0, cleanup, "Extension path is empty");

cleanup:
   if (program_path != NULL)
   {
      free(program_path);
      program_path = NULL;
   }
   if (bin_path != NULL)
   {
      free(bin_path);
      bin_path = NULL;
   }
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_message_bind)
{
   struct message* msg = NULL;
   char* values[] = {"a'b", NULL, ""};
   char* data = NULL;
   int offset;

   pgexporter_test_setup();

   MCTF_ASSERT_INT_EQ(pgexporter_create_bind_message("", "s1", 3, values, &msg), 0, cleanup, "Failed to create bind message");

   data = (char*)msg->data;

   MCTF_ASSERT_INT_EQ(pgexporter_read_byte(data), 'B', cleanup, "Wrong message type");
   MCTF_ASSERT_INT_EQ(pgexporter_read_int32(data + 1), msg->length - 1, cleanup, "Wrong message length");
   MCTF_ASSERT_STR_EQ(pgexporter_read_string(data + 5), "", cleanup, "Wrong portal name");
   MCTF_ASSERT_STR_EQ(pgexporter_read_string(data + 6), "s1", cleanup, "Wrong statement name");

   offset = 9;
   MCTF_ASSERT_INT_EQ(pgexporter_read_int16(data + offset), 0, cleanup, "Parameters should use the default text format");
   offset += 2;
   MCTF_ASSERT_INT_EQ(pgexporter_read_int16(data + offset), 3, cleanup, "Wrong number of parameters");
   offset += 2;

   MCTF_ASSERT_INT_EQ(pgexporter_read_int32(data + offset), 3, cleanup, "Wrong length for a'b");
   MCTF_ASSERT(!memcmp(data + offset + 4, "a'b", 3), cleanup, "Wrong value for a'b");
   offset += 4 + 3;
   MCTF_ASSERT_INT_EQ(pgexporter_read_int32(data + offset), -1, cleanup, "NULL should be sent with length -1");
   offset += 4;
   MCTF_ASSERT_INT_EQ(pgexporter_read_int32(data + offset), 0, cleanup, "Empty string should be sent with length 0");
   offset += 4;

   MCTF_ASSERT_INT_EQ(pgexporter_read_int16(data + offset), 0, cleanup, "Results should use the default text format");
   offset += 2;
   MCTF_ASSERT_INT_EQ(offset, msg->length, cleanup, "Unexpected data after the last field");

cleanup:
   pgexporter_free_message(msg);
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_message_invalid)
{
   struct message* msg = NULL;

   pgexporter_test_setup();

   MCTF_ASSERT_INT_EQ(pgexporter_create_describe_message('X', "", &msg), 1, cleanup, "Describe should only accept 'S' or 'P'");
   MCTF_ASSERT_INT_EQ(pgexporter_create_close_message('X', "", &msg), 1, cleanup, "Close should only accept 'S' or 'P'");
   MCTF_ASSERT_INT_EQ(pgexporter_create_parse_message("", "SELECT 1", 70000, &msg), 1, cleanup, "Parse should reject more than 65535 parameters");
   MCTF_ASSERT_INT_EQ(pgexporter_create_parse_message("", NULL, 0, &msg), 1, cleanup, "Parse should reject a NULL query");
   MCTF_ASSERT_INT_EQ(pgexporter_create_bind_message("", "", 1, NULL, &msg), 1, cleanup, "Bind should reject missing values");
   MCTF_ASSERT_PTR_NULL(msg, cleanup, "No message should be created for invalid input");

cleanup:
   pgexporter_free_message(msg);
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_query_params)
{
   SSL* ssl = NULL;
   int fd = -1;
   struct query* query = NULL;
   char* values[] = {"it's", "back\\slash", "$1"};

   pgexporter_test_setup();

   pgexporter_open_connections();
   MCTF_ASSERT_INT_EQ(get_connection(&ssl, &fd), 0, cleanup, "No connected server");

   MCTF_ASSERT_INT_EQ(pgexporter_query_execute_params(ssl, fd, "SELECT $1::text, $2::text, $3::text", 3, values, "test", &query), 0,
                      cleanup, "Failed to execute query");
   MCTF_ASSERT_PTR_NONNULL(query->tuples, cleanup, "Query returned no rows");
   MCTF_ASSERT_INT_EQ(query->tuples->server, -1, cleanup, "Rows are not tied to a monitored server");
   MCTF_ASSERT_INT_EQ(query->number_of_columns, 3, cleanup, "Expected 3 columns, got %d", query->number_of_columns);
   MCTF_ASSERT_STR_EQ(query->tuples->data[0], "it's", cleanup, "Quote was not preserved");
   MCTF_ASSERT_STR_EQ(query->tuples->data[1], "back\\slash", cleanup, "Backslash was not preserved");
   MCTF_ASSERT_STR_EQ(query->tuples->data[2], "$1", cleanup, "Placeholder text was not preserved");

cleanup:
   pgexporter_free_query(query);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_query_params_null)
{
   SSL* ssl = NULL;
   int fd = -1;
   char* result = NULL;
   char* values[] = {NULL};

   pgexporter_test_setup();

   pgexporter_open_connections();
   MCTF_ASSERT_INT_EQ(get_connection(&ssl, &fd), 0, cleanup, "No connected server");

   result = query_value(ssl, fd, "SELECT $1::text IS NULL", 1, values);
   MCTF_ASSERT_PTR_NONNULL(result, cleanup, "Failed to execute query");
   MCTF_ASSERT_STR_EQ(result, "t", cleanup, "NULL parameter was not sent as NULL");

cleanup:
   free(result);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_query_params_double)
{
   SSL* ssl = NULL;
   int fd = -1;
   struct query* query = NULL;
   char number[64];
   char* values[] = {number, "NaN", "Infinity"};
   double value;

   pgexporter_test_setup();

   pgexporter_snprintf(number, sizeof(number), "%.17g", 0.1 + 0.2);

   pgexporter_open_connections();
   MCTF_ASSERT_INT_EQ(get_connection(&ssl, &fd), 0, cleanup, "No connected server");

   MCTF_ASSERT_INT_EQ(pgexporter_query_execute_params(ssl, fd, "SELECT $1::float8, $2::float8, $3::float8", 3, values, "test", &query), 0,
                      cleanup, "Failed to execute query");
   MCTF_ASSERT_PTR_NONNULL(query->tuples, cleanup, "Query returned no rows");

   value = strtod(query->tuples->data[0], NULL);
   MCTF_ASSERT(value == 0.1 + 0.2, cleanup, "Double changed in transit: %s", query->tuples->data[0]);

   value = strtod(query->tuples->data[1], NULL);
   MCTF_ASSERT(isnan(value), cleanup, "Expected NaN, got %s", query->tuples->data[1]);

   value = strtod(query->tuples->data[2], NULL);
   MCTF_ASSERT(isinf(value) && value > 0, cleanup, "Expected Infinity, got %s", query->tuples->data[2]);

cleanup:
   pgexporter_free_query(query);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_query_params_none)
{
   SSL* ssl = NULL;
   int fd = -1;
   char* result = NULL;

   pgexporter_test_setup();

   pgexporter_open_connections();
   MCTF_ASSERT_INT_EQ(get_connection(&ssl, &fd), 0, cleanup, "No connected server");

   result = query_value(ssl, fd, "SELECT 42", 0, NULL);
   MCTF_ASSERT_PTR_NONNULL(result, cleanup, "Failed to execute query without parameters");
   MCTF_ASSERT_STR_EQ(result, "42", cleanup, "Expected 42, got %s", result);

cleanup:
   free(result);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_query_params_no_rows)
{
   SSL* ssl = NULL;
   int fd = -1;
   struct query* query = NULL;
   char* values[] = {"1"};

   pgexporter_test_setup();

   pgexporter_open_connections();
   MCTF_ASSERT_INT_EQ(get_connection(&ssl, &fd), 0, cleanup, "No connected server");

   MCTF_ASSERT_INT_EQ(pgexporter_query_execute_params(ssl, fd, "SELECT $1::int AS id WHERE false", 1, values, "test", &query), 0,
                      cleanup, "An empty result should not be an error");
   MCTF_ASSERT_INT_EQ(query->number_of_columns, 1, cleanup, "Expected 1 column, got %d", query->number_of_columns);
   MCTF_ASSERT_STR_EQ(query->names[0], "id", cleanup, "Wrong column name %s", query->names[0]);
   MCTF_ASSERT_PTR_NULL(query->tuples, cleanup, "Expected no rows");

cleanup:
   pgexporter_free_query(query);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_database_query_params_error)
{
   SSL* ssl = NULL;
   int fd = -1;
   struct query* query = NULL;
   char* result = NULL;

   pgexporter_test_setup();

   pgexporter_open_connections();
   MCTF_ASSERT_INT_EQ(get_connection(&ssl, &fd), 0, cleanup, "No connected server");

   MCTF_ASSERT_INT_EQ(pgexporter_query_execute_params(ssl, fd, "SELEC 1", 0, NULL, "test", &query), 1, cleanup, "Syntax error was not reported");
   MCTF_ASSERT_PTR_NULL(query, cleanup, "No query should be returned on error");

   result = query_value(ssl, fd, "SELECT 1", 0, NULL);
   MCTF_ASSERT_PTR_NONNULL(result, cleanup, "Connection is not usable after an error");

cleanup:
   free(result);
   pgexporter_free_query(query);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_command_params)
{
   SSL* ssl = NULL;
   int fd = -1;
   char* result = NULL;
   char* alice[] = {"1", "alice"};
   char* bob[] = {"2", "o'brien"};
   char* id[] = {"2"};

   pgexporter_test_setup();

   pgexporter_open_connections();
   MCTF_ASSERT_INT_EQ(get_connection(&ssl, &fd), 0, cleanup, "No connected server");

   MCTF_ASSERT_INT_EQ(pgexporter_command_execute_params(ssl, fd, "CREATE TEMP TABLE test_command (id int PRIMARY KEY, name text)", 0, NULL), 0,
                      cleanup, "Failed to create table");
   MCTF_ASSERT_INT_EQ(pgexporter_command_execute_params(ssl, fd, "INSERT INTO test_command VALUES ($1, $2)", 2, alice), 0,
                      cleanup, "Failed to insert first row");
   MCTF_ASSERT_INT_EQ(pgexporter_command_execute_params(ssl, fd, "INSERT INTO test_command VALUES ($1, $2)", 2, bob), 0,
                      cleanup, "Failed to insert second row");

   result = query_value(ssl, fd, "SELECT name FROM test_command WHERE id = $1", 1, id);
   MCTF_ASSERT_PTR_NONNULL(result, cleanup, "Inserted row not found");
   MCTF_ASSERT_STR_EQ(result, "o'brien", cleanup, "Expected o'brien, got %s", result);

cleanup:
   free(result);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_database_command_params_error)
{
   SSL* ssl = NULL;
   int fd = -1;
   char* result = NULL;
   char* values[] = {"1"};

   pgexporter_test_setup();

   pgexporter_open_connections();
   MCTF_ASSERT_INT_EQ(get_connection(&ssl, &fd), 0, cleanup, "No connected server");

   MCTF_ASSERT_INT_EQ(pgexporter_command_execute_params(ssl, fd, "INSERT INTO missing_table VALUES ($1)", 1, values), 1,
                      cleanup, "Insert into a missing table was not reported");

   result = query_value(ssl, fd, "SELECT 1", 0, NULL);
   MCTF_ASSERT_PTR_NONNULL(result, cleanup, "Connection is not usable after an error");

cleanup:
   free(result);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_pipeline)
{
   SSL* ssl = NULL;
   int fd = -1;
   struct query_pipeline* pipeline = NULL;
   char* result = NULL;
   char id[16];
   char name[32];
   char* values[] = {id, name};

   pgexporter_test_setup();

   pgexporter_open_connections();
   MCTF_ASSERT_INT_EQ(get_connection(&ssl, &fd), 0, cleanup, "No connected server");

   MCTF_ASSERT_INT_EQ(pgexporter_command_execute_params(ssl, fd, "CREATE TEMP TABLE test_pipeline (id int PRIMARY KEY, name text)", 0, NULL), 0,
                      cleanup, "Failed to create table");

   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_create(&pipeline), 0, cleanup, "Failed to create pipeline");
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_prepare(pipeline, "insert", "INSERT INTO test_pipeline VALUES ($1, $2)", 2), 0,
                      cleanup, "Failed to prepare insert");

   for (int i = 1; i <= 1000; i++)
   {
      pgexporter_snprintf(id, sizeof(id), "%d", i);
      pgexporter_snprintf(name, sizeof(name), "row %d", i);
      MCTF_ASSERT_INT_EQ(pgexporter_pipeline_execute(pipeline, "insert", 2, values), 0, cleanup, "Failed to queue row %d", i);
   }

   MCTF_ASSERT_INT_EQ(pipeline->count, 1000, cleanup, "Expected 1000 queued rows, got %d", pipeline->count);
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_sync(ssl, fd, pipeline), 0, cleanup, "Failed to send pipeline");
   MCTF_ASSERT_INT_EQ(pipeline->count, 0, cleanup, "Pipeline should be empty after sync");

   result = query_value(ssl, fd, "SELECT count(*) FROM test_pipeline", 0, NULL);
   MCTF_ASSERT_PTR_NONNULL(result, cleanup, "Failed to count rows");
   MCTF_ASSERT_STR_EQ(result, "1000", cleanup, "Expected 1000 rows, got %s", result);
   free(result);

   result = query_value(ssl, fd, "SELECT name FROM test_pipeline WHERE id = 500", 0, NULL);
   MCTF_ASSERT_PTR_NONNULL(result, cleanup, "Row 500 not found");
   MCTF_ASSERT_STR_EQ(result, "row 500", cleanup, "Expected 'row 500', got %s", result);

cleanup:
   free(result);
   pgexporter_pipeline_destroy(pipeline);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_pipeline_reuse)
{
   SSL* ssl = NULL;
   int fd = -1;
   struct query_pipeline* pipeline = NULL;
   char* result = NULL;
   char* first[] = {"1"};
   char* second[] = {"2"};

   pgexporter_test_setup();

   pgexporter_open_connections();
   MCTF_ASSERT_INT_EQ(get_connection(&ssl, &fd), 0, cleanup, "No connected server");

   MCTF_ASSERT_INT_EQ(pgexporter_command_execute_params(ssl, fd, "CREATE TEMP TABLE test_reuse (id int PRIMARY KEY)", 0, NULL), 0,
                      cleanup, "Failed to create table");
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_create(&pipeline), 0, cleanup, "Failed to create pipeline");

   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_prepare(pipeline, "insert", "INSERT INTO test_reuse VALUES ($1)", 1), 0, cleanup, "Failed to prepare insert");
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_execute(pipeline, "insert", 1, first), 0, cleanup, "Failed to queue first row");
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_sync(ssl, fd, pipeline), 0, cleanup, "Failed to send first batch");

   /* The statement name is still taken on the server */
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_prepare(pipeline, "insert", "INSERT INTO test_reuse VALUES ($1)", 1), 0, cleanup, "Failed to prepare insert again");
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_execute(pipeline, "insert", 1, second), 0, cleanup, "Failed to queue second row");
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_sync(ssl, fd, pipeline), 0, cleanup, "Failed to send second batch");

   result = query_value(ssl, fd, "SELECT count(*) FROM test_reuse", 0, NULL);
   MCTF_ASSERT_PTR_NONNULL(result, cleanup, "Failed to count rows");
   MCTF_ASSERT_STR_EQ(result, "2", cleanup, "Expected 2 rows, got %s", result);

cleanup:
   free(result);
   pgexporter_pipeline_destroy(pipeline);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_pipeline_empty)
{
   SSL* ssl = NULL;
   int fd = -1;
   struct query_pipeline* pipeline = NULL;
   char* result = NULL;

   pgexporter_test_setup();

   pgexporter_open_connections();
   MCTF_ASSERT_INT_EQ(get_connection(&ssl, &fd), 0, cleanup, "No connected server");

   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_create(&pipeline), 0, cleanup, "Failed to create pipeline");
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_sync(ssl, fd, pipeline), 0, cleanup, "Syncing an empty pipeline should succeed");

   result = query_value(ssl, fd, "SELECT 1", 0, NULL);
   MCTF_ASSERT_PTR_NONNULL(result, cleanup, "Connection is not usable after an empty sync");

cleanup:
   free(result);
   pgexporter_pipeline_destroy(pipeline);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_database_pipeline_rollback)
{
   SSL* ssl = NULL;
   int fd = -1;
   struct query_pipeline* pipeline = NULL;
   char* result = NULL;
   char* ids[] = {"1", "2", "3", "1"};

   pgexporter_test_setup();

   pgexporter_open_connections();
   MCTF_ASSERT_INT_EQ(get_connection(&ssl, &fd), 0, cleanup, "No connected server");

   MCTF_ASSERT_INT_EQ(pgexporter_command_execute_params(ssl, fd, "CREATE TEMP TABLE test_rollback (id int PRIMARY KEY)", 0, NULL), 0,
                      cleanup, "Failed to create table");
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_create(&pipeline), 0, cleanup, "Failed to create pipeline");
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_prepare(pipeline, "insert", "INSERT INTO test_rollback VALUES ($1)", 1), 0, cleanup, "Failed to prepare insert");

   for (int i = 0; i < 4; i++)
   {
      MCTF_ASSERT_INT_EQ(pgexporter_pipeline_execute(pipeline, "insert", 1, &ids[i]), 0, cleanup, "Failed to queue id %s", ids[i]);
   }

   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_sync(ssl, fd, pipeline), 1, cleanup, "Duplicate key was not reported");

   result = query_value(ssl, fd, "SELECT count(*) FROM test_rollback", 0, NULL);
   MCTF_ASSERT_PTR_NONNULL(result, cleanup, "Failed to count rows");
   MCTF_ASSERT_STR_EQ(result, "0", cleanup, "Batch was not rolled back, %s rows left", result);

   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_prepare(pipeline, "insert", "INSERT INTO test_rollback VALUES ($1)", 1), 0, cleanup, "Failed to prepare insert again");
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_execute(pipeline, "insert", 1, &ids[0]), 0, cleanup, "Failed to queue row");
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_sync(ssl, fd, pipeline), 0, cleanup, "Pipeline did not recover after a failed batch");

cleanup:
   free(result);
   pgexporter_pipeline_destroy(pipeline);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_pipeline_invalid)
{
   char* values[] = {"1"};

   pgexporter_test_setup();

   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_prepare(NULL, "insert", "SELECT 1", 0), 1, cleanup, "Prepare should fail without a pipeline");
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_execute(NULL, "insert", 1, values), 1, cleanup, "Execute should fail without a pipeline");
   MCTF_ASSERT_INT_EQ(pgexporter_pipeline_sync(NULL, -1, NULL), 1, cleanup, "Sync should fail without a pipeline");

   pgexporter_pipeline_destroy(NULL);

cleanup:
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_custom_query_no_names)
{
   struct configuration* config;
   struct query* query = NULL;
   char* stale_names[] = {"wrong"};
   char* partial_names[] = {"first", NULL};
   bool server_tested = false;

   pgexporter_test_setup();

   config = (struct configuration*)shmem;

   pgexporter_open_connections();

   for (int i = 0; i < config->number_of_servers && !server_tested; i++)
   {
      if (config->servers[i].fd != -1)
      {
         MCTF_ASSERT_INT_EQ(pgexporter_custom_query(i, "SELECT 1 AS a, 2 AS b", "test_custom_zero_cols", 0, stale_names, &query), 0,
                            cleanup, "custom query with columns=0 and stale names failed");
         MCTF_ASSERT_PTR_NONNULL(query, cleanup, "Query returned NULL");
         MCTF_ASSERT_INT_EQ(query->number_of_columns, 2, cleanup, "Expected 2 columns, got %d", query->number_of_columns);
         MCTF_ASSERT_STR_EQ(query->names[0], "a", cleanup, "Expected column name 'a', got '%s'", query->names[0]);
         MCTF_ASSERT_STR_EQ(query->names[1], "b", cleanup, "Expected column name 'b', got '%s'", query->names[1]);

         pgexporter_free_query(query);
         query = NULL;

         MCTF_ASSERT_INT_EQ(pgexporter_custom_query(i, "SELECT 1 AS a, 2 AS b", "test_custom_partial_names", 2, partial_names, &query), 0,
                            cleanup, "custom query with NULL entry in names failed");
         MCTF_ASSERT_PTR_NONNULL(query, cleanup, "Query returned NULL");
         MCTF_ASSERT_INT_EQ(query->number_of_columns, 2, cleanup, "Expected 2 columns, got %d", query->number_of_columns);
         MCTF_ASSERT_STR_EQ(query->names[0], "first", cleanup, "Expected column name 'first', got '%s'", query->names[0]);
         MCTF_ASSERT_STR_EQ(query->names[1], "b", cleanup, "Expected column name 'b', got '%s'", query->names[1]);

         pgexporter_free_query(query);
         query = NULL;

         server_tested = true;
      }
   }

   MCTF_ASSERT(server_tested, cleanup, "No servers available for custom query test");

cleanup:
   pgexporter_free_query(query);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_database_yaml_metric_no_columns)
{
   char path[] = "/tmp/pgexporter_yaml_no_cols_XXXXXX";
   FILE* file = NULL;
   int fd = -1;
   bool path_created = false;
   struct configuration* config = NULL;
   int base_metrics = 0;
   struct query* query = NULL;
   char** names = NULL;
   bool server_tested = false;

   pgexporter_test_config_save();
   pgexporter_test_setup();

   config = (struct configuration*)shmem;
   base_metrics = config->number_of_metrics;

   fd = mkstemp(path);
   MCTF_ASSERT(fd != -1, cleanup, "mkstemp failed for scratch metrics YAML");
   path_created = true;
   file = fdopen(fd, "w");
   MCTF_ASSERT_PTR_NONNULL(file, cleanup, "fdopen failed for scratch metrics YAML");

   fprintf(file, "version: 15\n");
   fprintf(file, "metrics:\n");
   fprintf(file, "- tag: custom_no_cols\n");
   fprintf(file, "  collector: custom_no_cols\n");
   fprintf(file, "  queries:\n");
   fprintf(file, "  - query: SELECT 1 AS srv_col_a, 2 AS srv_col_b;\n");
   fprintf(file, "    version: 15\n");
   fclose(file);
   file = NULL;
   fd = -1;

   pgexporter_snprintf(config->metrics_path, MAX_PATH, "%s", path);
   MCTF_ASSERT_INT_EQ(pgexporter_read_metrics_configuration(shmem), 0,
                      cleanup, "failed to load YAML metric without columns");
   MCTF_ASSERT_INT_EQ(config->number_of_metrics, base_metrics + 1,
                      cleanup, "expected 1 loaded custom metric");

   pgexporter_open_connections();

   for (int i = 0; i < config->number_of_servers && !server_tested; i++)
   {
      if (config->servers[i].fd != -1)
      {
         struct prometheus* prom = &config->prometheus[base_metrics];
         struct pg_query_alts* query_alt = pgexporter_get_pg_query_alt(prom->pg_root, i);

         MCTF_ASSERT_PTR_NONNULL(query_alt, cleanup, "query alternative not found for loaded YAML metric");
         MCTF_ASSERT_INT_EQ(query_alt->node.n_columns, 0, cleanup, "expected n_columns == 0");

         names = pgexporter_alloc_column_names(&query_alt->node);
         MCTF_ASSERT_PTR_NULL(names, cleanup, "pgexporter_alloc_column_names should return NULL when n_columns == 0");

         MCTF_ASSERT_INT_EQ(pgexporter_custom_query(i, query_alt->node.query, prom->tag,
                                                    query_alt->node.n_columns, names, &query),
                            0, cleanup, "custom query from YAML without columns failed");
         MCTF_ASSERT_PTR_NONNULL(query, cleanup, "Query returned NULL");
         MCTF_ASSERT_INT_EQ(query->number_of_columns, 2, cleanup, "Expected 2 columns, got %d", query->number_of_columns);
         MCTF_ASSERT_STR_EQ(query->names[0], "srv_col_a", cleanup, "Expected column name 'srv_col_a', got '%s'", query->names[0]);
         MCTF_ASSERT_STR_EQ(query->names[1], "srv_col_b", cleanup, "Expected column name 'srv_col_b', got '%s'", query->names[1]);

         pgexporter_free_query(query);
         query = NULL;
         server_tested = true;
      }
   }

   MCTF_ASSERT(server_tested, cleanup, "No servers available for YAML no-columns test");

cleanup:
   free(names);
   pgexporter_free_query(query);
   if (file != NULL)
   {
      fclose(file);
   }
   else if (fd != -1)
   {
      close(fd);
   }
   if (path_created)
   {
      unlink(path);
   }
   if (config != NULL)
   {
      for (int m = base_metrics; m < config->number_of_metrics; m++)
      {
         pgexporter_free_pg_node_avl(&config->prometheus[m].pg_root);
      }
   }
   pgexporter_close_connections();
   pgexporter_test_teardown();
   pgexporter_test_config_restore();
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_prometheus_scrape_offline_first_server)
{
   struct configuration* config = NULL;
   struct server real_srv;
   int src_idx = -1;
   prometheus_metrics_container_t* container = NULL;
   struct art_iterator* iter = NULL;
   char expected_label[MISC_LENGTH + 16];
   const char* offline_name = "pgexporter_test_offline_server";
   const char* unexpected_label = "server=\"pgexporter_test_offline_server\"";

   pgexporter_test_config_save();
   pgexporter_test_setup();

   config = (struct configuration*)shmem;

   for (int i = 0; i < config->number_of_servers; i++)
   {
      if (config->servers[i].type == SERVER_TYPE_POSTGRESQL)
      {
         src_idx = i;
         break;
      }
   }

   MCTF_ASSERT(src_idx >= 0, cleanup, "No PostgreSQL server configured");
   MCTF_ASSERT(NUMBER_OF_SERVERS >= 2, cleanup, "NUMBER_OF_SERVERS must be at least 2");

   memcpy(&real_srv, &config->servers[src_idx], sizeof(struct server));
   real_srv.fd = -1;
   real_srv.ssl = NULL;

   memset(&config->servers[0], 0, sizeof(struct server));
   pgexporter_snprintf(config->servers[0].name, MISC_LENGTH, "%s", offline_name);
   pgexporter_snprintf(config->servers[0].host, MISC_LENGTH, "%s", "127.0.0.1");
   config->servers[0].port = 1;
   config->servers[0].type = SERVER_TYPE_POSTGRESQL;
   config->servers[0].fd = -1;
   config->servers[0].fips_enabled = SERVER_FIPS_UNKNOWN;

   config->servers[1] = real_srv;
   config->number_of_servers = 2;

   pgexporter_snprintf(expected_label, sizeof(expected_label), "server=\"%s\"", real_srv.name);

   MCTF_ASSERT_INT_EQ(pgexporter_prometheus_scrape(&container), 0, cleanup,
                      "pgexporter_prometheus_scrape failed");
   MCTF_ASSERT_PTR_NONNULL(container, cleanup, "metrics container is NULL");

   struct art* trees[] = {
      container->version_metrics,
      container->uptime_metrics,
      container->primary_metrics};

   for (size_t t = 0; t < sizeof(trees) / sizeof(trees[0]); t++)
   {
      bool saw_metric = false;

      MCTF_ASSERT_PTR_NONNULL(trees[t], cleanup, "metric ART tree %zu is NULL", t);
      MCTF_ASSERT_INT_EQ(pgexporter_art_iterator_create(trees[t], &iter), 0, cleanup,
                         "failed to create iterator for metric tree %zu", t);

      while (pgexporter_art_iterator_next(iter))
      {
         char* val = NULL;
         if (pgexporter_prometheus_iterator_value(iter, &val) && val != NULL)
         {
            saw_metric = true;
            MCTF_ASSERT(strstr(val, expected_label) != NULL, cleanup,
                        "expected %s in scraped metric output, got:\n%s", expected_label, val);
            MCTF_ASSERT(strstr(val, unexpected_label) == NULL, cleanup,
                        "unexpected %s in scraped metric output, got:\n%s", unexpected_label, val);
         }
      }

      pgexporter_art_iterator_destroy(iter);
      iter = NULL;

      MCTF_ASSERT(saw_metric, cleanup, "expected non-empty metric output in tree %zu", t);
   }

cleanup:
   pgexporter_art_iterator_destroy(iter);
   pgexporter_prometheus_destroy_container(container);
   pgexporter_close_connections();
   pgexporter_test_teardown();
   pgexporter_test_config_restore();
   MCTF_FINISH();
}

MCTF_TEST(test_prometheus_label_newline_escaped)
{
   char path[] = "/tmp/pgexporter_yaml_newline_XXXXXX";
   FILE* file = NULL;
   int fd = -1;
   bool path_created = false;
   struct configuration* config = NULL;
   int base_metrics = 0;
   prometheus_metrics_container_t* container = NULL;
   struct art_iterator* iter = NULL;
   bool saw_metric = false;
   const char* expected = "query=\"line1\\nline2\\\\end\\\"q\"";

   pgexporter_test_config_save();
   pgexporter_test_setup();

   config = (struct configuration*)shmem;
   base_metrics = config->number_of_metrics;

   fd = mkstemp(path);
   MCTF_ASSERT(fd != -1, cleanup, "mkstemp failed for scratch metrics YAML");
   path_created = true;
   file = fdopen(fd, "w");
   MCTF_ASSERT_PTR_NONNULL(file, cleanup, "fdopen failed for scratch metrics YAML");

   fprintf(file, "version: 15\n");
   fprintf(file, "metrics:\n");
   fprintf(file, "- tag: test_newline_label\n");
   fprintf(file, "  collector: test_newline_label\n");
   fprintf(file, "  queries:\n");
   fprintf(file, "  - query: SELECT E'line1\\nline2\\\\end\"q' AS query, 1 AS val;\n");
   fprintf(file, "    version: 15\n");
   fprintf(file, "    columns:\n");
   fprintf(file, "    - name: query\n");
   fprintf(file, "      type: label\n");
   fprintf(file, "    - name: val\n");
   fprintf(file, "      type: gauge\n");
   fclose(file);
   file = NULL;
   fd = -1;

   pgexporter_snprintf(config->metrics_path, MAX_PATH, "%s", path);
   MCTF_ASSERT_INT_EQ(pgexporter_read_metrics_configuration(shmem), 0,
                      cleanup, "failed to load YAML metric with newline label");
   MCTF_ASSERT_INT_EQ(config->number_of_metrics, base_metrics + 1,
                      cleanup, "expected 1 loaded custom metric");

   MCTF_ASSERT_INT_EQ(pgexporter_prometheus_scrape(&container), 0, cleanup,
                      "pgexporter_prometheus_scrape failed");
   MCTF_ASSERT_PTR_NONNULL(container, cleanup, "metrics container is NULL");
   MCTF_ASSERT_PTR_NONNULL(container->custom_metrics, cleanup, "custom_metrics ART tree is NULL");
   MCTF_ASSERT_INT_EQ(pgexporter_art_iterator_create(container->custom_metrics, &iter), 0, cleanup,
                      "failed to create iterator for custom_metrics");

   while (pgexporter_art_iterator_next(iter))
   {
      char* val = NULL;
      if (pgexporter_prometheus_iterator_value(iter, &val) && val != NULL &&
          strstr(val, "pgexporter_test_newline_label_val{") != NULL)
      {
         char* line = strstr(val, "pgexporter_test_newline_label_val{");
         char* end = strchr(line, '\n');

         saw_metric = true;
         MCTF_ASSERT_PTR_NONNULL(end, cleanup, "expected trailing newline after metric line, got:\n%s", line);
         MCTF_ASSERT(strstr(line, expected) != NULL && strstr(line, expected) < end, cleanup,
                     "expected escaped label %s on a single line, got:\n%s", expected, line);
      }
   }

   MCTF_ASSERT(saw_metric, cleanup, "expected pgexporter_test_newline_label_val in custom_metrics");

cleanup:
   pgexporter_art_iterator_destroy(iter);
   pgexporter_prometheus_destroy_container(container);
   if (file != NULL)
   {
      fclose(file);
   }
   else if (fd != -1)
   {
      close(fd);
   }
   if (path_created)
   {
      unlink(path);
   }
   if (config != NULL)
   {
      for (int m = base_metrics; m < config->number_of_metrics; m++)
      {
         pgexporter_free_pg_node_avl(&config->prometheus[m].pg_root);
      }
   }
   pgexporter_close_connections();
   pgexporter_test_teardown();
   pgexporter_test_config_restore();
   MCTF_FINISH();
}

static int
get_connection(SSL** ssl, int* fd)
{
   struct configuration* config;

   config = (struct configuration*)shmem;

   for (int i = 0; i < config->number_of_servers; i++)
   {
      if (config->servers[i].fd != -1)
      {
         *ssl = config->servers[i].ssl;
         *fd = config->servers[i].fd;
         return 0;
      }
   }

   return 1;
}

static char*
query_value(SSL* ssl, int fd, char* sql, int nparams, char** values)
{
   struct query* q = NULL;
   char* result = NULL;

   if (!pgexporter_query_execute_params(ssl, fd, sql, nparams, values, "test", &q) &&
       q != NULL && q->tuples != NULL && q->tuples->data[0] != NULL)
   {
      result = pgexporter_append(NULL, q->tuples->data[0]);
   }

   pgexporter_free_query(q);

   return result;
}
