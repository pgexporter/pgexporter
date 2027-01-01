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
#include <ext_query_alts.h>
#include <extension.h>
#include <http.h>
#include <json.h>
#include <json_configuration.h>
#include <management.h>
#include <network.h>
#include <pg_query_alts.h>
#include <shmem.h>
#include <tsclient.h>
#include <tscommon.h>
#include <utils.h>
#include <yaml_configuration.h>

#include <mctf.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

MCTF_TEST(test_configuration_time_format_output)
{
   pgexporter_time_t t;
   char* str = NULL;
   int ret;

   t = PGEXPORTER_TIME_MS(500);
   ret = pgexporter_time_format(t, FORMAT_TIME_MS, &str);
   MCTF_ASSERT_INT_EQ(ret, 0, cleanup, "time_format failed for milliseconds");
   MCTF_ASSERT_STR_EQ(str, "500ms", cleanup, "time_format string mismatch for 500ms");
   free(str);
   str = NULL;

   t = PGEXPORTER_TIME_SEC(10);
   ret = pgexporter_time_format(t, FORMAT_TIME_S, &str);
   MCTF_ASSERT_INT_EQ(ret, 0, cleanup, "time_format failed for seconds");
   MCTF_ASSERT_STR_EQ(str, "10s", cleanup, "time_format string mismatch for 10s");
   free(str);
   str = NULL;

   t = PGEXPORTER_TIME_MIN(5);
   ret = pgexporter_time_format(t, FORMAT_TIME_MIN, &str);
   MCTF_ASSERT_INT_EQ(ret, 0, cleanup, "time_format failed for minutes");
   MCTF_ASSERT_STR_EQ(str, "5m", cleanup, "time_format string mismatch for 5m");
   free(str);
   str = NULL;

   t = PGEXPORTER_TIME_HOUR(2);
   ret = pgexporter_time_format(t, FORMAT_TIME_HOUR, &str);
   MCTF_ASSERT_INT_EQ(ret, 0, cleanup, "time_format failed for hours");
   MCTF_ASSERT_STR_EQ(str, "2h", cleanup, "time_format string mismatch for 2h");
   free(str);
   str = NULL;

   t = PGEXPORTER_TIME_DAY(1);
   ret = pgexporter_time_format(t, FORMAT_TIME_DAY, &str);
   MCTF_ASSERT_INT_EQ(ret, 0, cleanup, "time_format failed for days");
   MCTF_ASSERT_STR_EQ(str, "1d", cleanup, "time_format string mismatch for 1d");
   free(str);
   str = NULL;

   t = PGEXPORTER_TIME_MS(0);
   ret = pgexporter_time_format(t, FORMAT_TIME_TIMESTAMP, &str);
   MCTF_ASSERT_INT_EQ(ret, 0, cleanup, "time_format failed for timestamp epoch 0");
   MCTF_ASSERT_STR_EQ(str, "1970-01-01T00:00:00.000Z", cleanup, "time_format string mismatch for epoch 0");
   free(str);
   str = NULL;

   t = PGEXPORTER_TIME_MS(1000);
   ret = pgexporter_time_format(t, FORMAT_TIME_TIMESTAMP, &str);
   MCTF_ASSERT_INT_EQ(ret, 0, cleanup, "time_format failed for timestamp 1000ms");
   MCTF_ASSERT_STR_EQ(str, "1970-01-01T00:00:01.000Z", cleanup, "time_format string mismatch for 1000ms");
   free(str);
   str = NULL;

   t = PGEXPORTER_TIME_MS(1500);
   ret = pgexporter_time_format(t, FORMAT_TIME_TIMESTAMP, &str);
   MCTF_ASSERT_INT_EQ(ret, 0, cleanup, "time_format failed for timestamp 1500ms");
   MCTF_ASSERT_STR_EQ(str, "1970-01-01T00:00:01.500Z", cleanup, "time_format string mismatch for 1500ms");
   free(str);
   str = NULL;

   t = PGEXPORTER_TIME_MS(946684800000LL);
   ret = pgexporter_time_format(t, FORMAT_TIME_TIMESTAMP, &str);
   MCTF_ASSERT_INT_EQ(ret, 0, cleanup, "time_format failed for year 2000");
   MCTF_ASSERT_STR_EQ(str, "2000-01-01T00:00:00.000Z", cleanup, "time_format string mismatch for year 2000");
   free(str);
   str = NULL;

   ret = pgexporter_time_format(t, FORMAT_TIME_MS, NULL);
   MCTF_ASSERT_INT_EQ(ret, 1, cleanup, "expected error for NULL output");

cleanup:
   if (str != NULL)
   {
      free(str);
   }
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_accept_time)
{
   pgexporter_test_setup();

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "0", 0) == 0,
               cleanup, "conf set failed for metrics_cache_max_age=0");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "10s", 10) == 0,
               cleanup, "conf set failed for metrics_cache_max_age=10s");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "2m", 120) == 0,
               cleanup, "conf set failed for metrics_cache_max_age=2m");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "1h", 3600) == 0,
               cleanup, "conf set failed for metrics_cache_max_age=1h");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "1d", 86400) == 0,
               cleanup, "conf set failed for metrics_cache_max_age=1d");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "1w", 7 * 24 * 3600) == 0,
               cleanup, "conf set failed for metrics_cache_max_age=1w");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_QUERY_TIMEOUT, "5ms", 5) == 0,
               cleanup, "conf set failed for metrics_query_timeout=5ms");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_QUERY_TIMEOUT, "50MS", 50) == 0,
               cleanup, "conf set failed for metrics_query_timeout=50MS");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_QUERY_TIMEOUT, "1S", 1000) == 0,
               cleanup, "conf set failed for metrics_query_timeout=1S");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_QUERY_TIMEOUT, "2M", 120000) == 0,
               cleanup, "conf set failed for metrics_query_timeout=2M");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "1H", 3600) == 0,
               cleanup, "conf set failed for metrics_cache_max_age=1H");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "1D", 86400) == 0,
               cleanup, "conf set failed for metrics_cache_max_age=1D");

cleanup:
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_configuration_reject_invalid_time)
{
   pgexporter_test_setup();

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "10x") == 0,
               cleanup, "expected conf set to fail for invalid suffix 10x");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "-1s") == 0,
               cleanup, "expected conf set to fail for negative value -1s");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "1h5ms") == 0,
               cleanup, "expected conf set to fail for mixed units 1h5ms");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "1h 5ms") == 0,
               cleanup, "expected conf set to fail for mixed units 1h 5ms");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "10 s") == 0,
               cleanup, "expected conf set to fail for space between number and unit");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "abc") == 0,
               cleanup, "expected conf set to fail for non-numeric value abc");

cleanup:
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_configuration_reject_long_key_and_value)
{
   char digits[MISC_LENGTH + 80];
   char boundary[MISC_LENGTH + 1];
   char long_key[MISC_LENGTH + 80];
   char long_section[MISC_LENGTH + 80];
   char boundary_key[MISC_LENGTH + 1];
   char boundary_section[MISC_LENGTH + 6];

   memset(digits, '1', sizeof(digits) - 1);
   digits[sizeof(digits) - 1] = '\0';

   memset(boundary, '1', sizeof(boundary) - 1);
   boundary[sizeof(boundary) - 1] = '\0';

   memset(long_key, 'k', sizeof(long_key) - 1);
   long_key[sizeof(long_key) - 1] = '\0';

   memset(long_section, 's', sizeof(long_section) - 1);
   memcpy(&long_section[sizeof(long_section) - 6], ".host", 6);

   memset(boundary_key, 'k', sizeof(boundary_key) - 1);
   boundary_key[sizeof(boundary_key) - 1] = '\0';

   memset(boundary_section, 's', sizeof(boundary_section) - 6);
   memcpy(&boundary_section[sizeof(boundary_section) - 6], ".host", 6);

   pgexporter_test_setup();

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, digits) == 0,
               cleanup, "expected conf set to fail for a too long time value");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, boundary) == 0,
               cleanup, "expected conf set to fail for a time value of MISC_LENGTH digits");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, digits) == 0,
               cleanup, "expected conf set to fail for a too long size value");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(long_key, "1") == 0,
               cleanup, "expected conf set to fail for a too long key");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(long_section, "localhost") == 0,
               cleanup, "expected conf set to fail for a too long server name");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, boundary) == 0,
               cleanup, "expected conf set to fail for a size value of MISC_LENGTH digits");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(boundary_key, "1") == 0,
               cleanup, "expected conf set to fail for a key of MISC_LENGTH characters");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(boundary_section, "localhost") == 0,
               cleanup, "expected conf set to fail for a server name of MISC_LENGTH characters");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail("", "1") == 0,
               cleanup, "expected conf set to fail for an empty key");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(".host", "localhost") == 0,
               cleanup, "expected conf set to fail for an empty server name");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail("primary.", "1") == 0,
               cleanup, "expected conf set to fail for an empty key after the server name");

cleanup:
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_accept_bytes)
{
   pgexporter_test_setup();

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "0", 0) == 0,
               cleanup, "conf set failed for metrics_cache_max_size=0");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "512", 512) == 0,
               cleanup, "conf set failed for metrics_cache_max_size=512");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "512b", 512) == 0,
               cleanup, "conf set failed for metrics_cache_max_size=512b");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "2k", 2 * 1024) == 0,
               cleanup, "conf set failed for metrics_cache_max_size=2k");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "2KB", 2 * 1024) == 0,
               cleanup, "conf set failed for metrics_cache_max_size=2KB");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "4M", 4 * 1024 * 1024) == 0,
               cleanup, "conf set failed for metrics_cache_max_size=4M");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "4mb", 4 * 1024 * 1024) == 0,
               cleanup, "conf set failed for metrics_cache_max_size=4mb");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "1G", 1024LL * 1024 * 1024) == 0,
               cleanup, "conf set failed for metrics_cache_max_size=1G");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "1GB", 1024LL * 1024 * 1024) == 0,
               cleanup, "conf set failed for metrics_cache_max_size=1GB");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "0", 0) == 0,
               cleanup, "conf set failed to reset metrics_cache_max_size=0");

cleanup:
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_configuration_reject_invalid_bytes)
{
   pgexporter_test_setup();

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "10x") == 0,
               cleanup, "expected conf set to fail for invalid suffix 10x");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "10TB") == 0,
               cleanup, "expected conf set to fail for unsupported suffix 10TB");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "10foo") == 0,
               cleanup, "expected conf set to fail for invalid suffix 10foo");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "10MBB") == 0,
               cleanup, "expected conf set to fail for repeated byte suffix 10MBB");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "10BB") == 0,
               cleanup, "expected conf set to fail for repeated byte suffix 10BB");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "10M5") == 0,
               cleanup, "expected conf set to fail for digits after suffix 10M5");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "M10") == 0,
               cleanup, "expected conf set to fail for leading suffix M10");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "-1M") == 0,
               cleanup, "expected conf set to fail for negative value -1M");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "10 M") == 0,
               cleanup, "expected conf set to fail for space between number and unit");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, "abc") == 0,
               cleanup, "expected conf set to fail for non-numeric value abc");

   {
      char overflow_g[32];
      snprintf(overflow_g, sizeof(overflow_g), "%ldG", LONG_MAX / (1024L * 1024L * 1024L) + 1);
      MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_SIZE, overflow_g) == 0,
                  cleanup, "expected conf set to fail for l_value * multiplier > LONG_MAX");
   }

cleanup:
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_get_returns_set_values)
{
   pgexporter_test_setup();

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_BLOCKING_TIMEOUT, "45s", 45) == 0,
               cleanup, "conf set failed for blocking_timeout=45s");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "2m", 120) == 0,
               cleanup, "conf set failed for metrics_cache_max_age=2m");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_QUERY_TIMEOUT, "500ms", 500) == 0,
               cleanup, "conf set failed for metrics_query_timeout=500ms");

   MCTF_ASSERT(pgexporter_test_assert_conf_get_ok(CONFIGURATION_ARGUMENT_BLOCKING_TIMEOUT, 45) == 0,
               cleanup, "conf get failed for blocking_timeout");

   MCTF_ASSERT(pgexporter_test_assert_conf_get_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, 120) == 0,
               cleanup, "conf get failed for metrics_cache_max_age");

   MCTF_ASSERT(pgexporter_test_assert_conf_get_ok(CONFIGURATION_ARGUMENT_METRICS_QUERY_TIMEOUT, 500) == 0,
               cleanup, "conf get failed for metrics_query_timeout");

cleanup:
   pgexporter_test_teardown();
   MCTF_FINISH();
}

static int
test_enum_to_str(char* where, int value)
{
   if (!where)
   {
      return 1;
   }

   switch (value)
   {
      case 0:
         snprintf(where, MISC_LENGTH, "%s", "off");
         break;
      case 1:
         snprintf(where, MISC_LENGTH, "%s", "foreground");
         break;
      case 2:
         snprintf(where, MISC_LENGTH, "%s", "background");
         break;
      default:
         return 1;
   }

   return 0;
}

static int
assert_server_tls_mode(char* key, char* value, int expected_mode, char* expected_string)
{
   int socket = -1;
   struct json* read = NULL;
   struct json* outcome = NULL;
   struct json* response = NULL;
   struct json* server = NULL;
   struct json* tls = NULL;

   socket = pgexporter_tsclient_get_connection();
   if (!pgexporter_socket_isvalid(socket))
   {
      goto fail;
   }

   if (pgexporter_management_request_conf_set(NULL, socket, key, value,
                                              MANAGEMENT_COMPRESSION_NONE, MANAGEMENT_ENCRYPTION_NONE,
                                              MANAGEMENT_OUTPUT_FORMAT_JSON) != 0)
   {
      goto fail;
   }

   if (pgexporter_management_read_json(NULL, socket, NULL, NULL, &read) != 0)
   {
      goto fail;
   }

   outcome = (struct json*)pgexporter_json_get(read, MANAGEMENT_CATEGORY_OUTCOME);
   if (!(bool)pgexporter_json_get(outcome, MANAGEMENT_ARGUMENT_STATUS))
   {
      goto fail;
   }

   response = (struct json*)pgexporter_json_get(read, MANAGEMENT_CATEGORY_RESPONSE);
   server = (struct json*)pgexporter_json_get(response, "primary");
   if (server == NULL)
   {
      goto fail;
   }

   tls = (struct json*)pgexporter_json_get(server, CONFIGURATION_ARGUMENT_TLS);
   if (tls == NULL)
   {
      goto fail;
   }

   if ((int)pgexporter_json_get(tls, "value") != expected_mode)
   {
      goto fail;
   }

   if (strcmp((char*)pgexporter_json_get(tls, "string_value"), expected_string))
   {
      goto fail;
   }

   pgexporter_json_destroy(read);
   pgexporter_disconnect(socket);
   socket = -1;
   read = NULL;

   socket = pgexporter_tsclient_get_connection();
   if (!pgexporter_socket_isvalid(socket))
   {
      goto fail;
   }

   if (pgexporter_management_request_conf_get(NULL, socket,
                                              MANAGEMENT_COMPRESSION_NONE, MANAGEMENT_ENCRYPTION_NONE,
                                              MANAGEMENT_OUTPUT_FORMAT_JSON) != 0)
   {
      goto fail;
   }

   if (pgexporter_management_read_json(NULL, socket, NULL, NULL, &read) != 0)
   {
      goto fail;
   }

   outcome = (struct json*)pgexporter_json_get(read, MANAGEMENT_CATEGORY_OUTCOME);
   if (!(bool)pgexporter_json_get(outcome, MANAGEMENT_ARGUMENT_STATUS))
   {
      goto fail;
   }

   response = (struct json*)pgexporter_json_get(read, MANAGEMENT_CATEGORY_RESPONSE);
   response = (struct json*)pgexporter_json_get(response, "server");
   if (response == NULL)
   {
      goto fail;
   }

   server = (struct json*)pgexporter_json_get(response, "primary");
   if (server == NULL)
   {
      goto fail;
   }

   tls = (struct json*)pgexporter_json_get(server, CONFIGURATION_ARGUMENT_TLS);
   if (tls == NULL)
   {
      goto fail;
   }

   if ((int)pgexporter_json_get(tls, "value") != expected_mode)
   {
      goto fail;
   }

   if (strcmp((char*)pgexporter_json_get(tls, "string_value"), expected_string))
   {
      goto fail;
   }

   pgexporter_json_destroy(read);
   pgexporter_disconnect(socket);
   return 0;

fail:
   if (read)
   {
      pgexporter_json_destroy(read);
   }
   if (socket >= 0)
   {
      pgexporter_disconnect(socket);
   }
   return -1;
}

MCTF_TEST(test_configuration_json_put_enum_value)
{
   struct json* res = NULL;
   struct json* nested = NULL;

   pgexporter_json_create(&res);

   pgexporter_json_put_enum_value(res, "validation", 1, test_enum_to_str);

   nested = (struct json*)pgexporter_json_get(res, "validation");
   MCTF_ASSERT_PTR_NONNULL(nested, cleanup, "nested object should exist");
   MCTF_ASSERT(pgexporter_json_contains_key(nested, "value"), cleanup, "should contain 'value' key");
   MCTF_ASSERT(pgexporter_json_contains_key(nested, "string_value"), cleanup, "should contain 'string_value' key");
   MCTF_ASSERT_INT_EQ((int)pgexporter_json_get(nested, "value"), 1, cleanup, "value should be 1");
   MCTF_ASSERT_STR_EQ((char*)pgexporter_json_get(nested, "string_value"), "foreground", cleanup, "string_value should be 'foreground'");

cleanup:
   pgexporter_json_destroy(res);
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_server_tls_mode_roundtrip)
{
   pgexporter_test_setup();
   pgexporter_test_config_save();

   MCTF_ASSERT(assert_server_tls_mode("primary.tls", "off", SERVER_TLS_OFF, "off") == 0,
               cleanup, "server tls mode roundtrip failed for off");
   MCTF_ASSERT(assert_server_tls_mode("primary.tls", "try", SERVER_TLS_TRY, "try") == 0,
               cleanup, "server tls mode roundtrip failed for try");
   MCTF_ASSERT(assert_server_tls_mode("primary.tls", "on", SERVER_TLS_ON, "on") == 0,
               cleanup, "server tls mode roundtrip failed for on");

cleanup:
   /* pgexporter_test_config_restore only reverts the test's local shmem copy; the daemon's
    * in-memory config is unaffected by that call. Push the default back over the management
    * API so subsequent tests don't inherit tls_mode=on (which would fail auth without a CA). */
   (void)assert_server_tls_mode("primary.tls", "try", SERVER_TLS_TRY, "try");
   pgexporter_test_config_restore();
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_configuration_server_tls_mode_reject_invalid)
{
   pgexporter_test_setup();

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail("primary.tls", "invalid") == 0,
               cleanup, "expected server tls mode to reject invalid value");

cleanup:
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_json_put_time_value)
{
   struct json* res = NULL;
   struct json* nested = NULL;

   pgexporter_json_create(&res);

   // Seconds
   pgexporter_json_put_time_value(res, "idle_timeout", PGEXPORTER_TIME_SEC(30), FORMAT_TIME_S);

   nested = (struct json*)pgexporter_json_get(res, "idle_timeout");
   MCTF_ASSERT_PTR_NONNULL(nested, cleanup, "seconds: nested object should exist");

   MCTF_ASSERT(pgexporter_json_contains_key(nested, "value"), cleanup, "seconds: should contain 'value' key");
   MCTF_ASSERT(pgexporter_json_contains_key(nested, "string_value"), cleanup, "seconds: should contain 'string_value' key");

   MCTF_ASSERT_INT_EQ((int)pgexporter_json_get(nested, "value"), 30, cleanup, "seconds: value should be 30");
   MCTF_ASSERT_STR_EQ((char*)pgexporter_json_get(nested, "string_value"), "30s", cleanup, "seconds: string_value should be '30s'");

   // Minutes
   pgexporter_json_put_time_value(res, "blocking_timeout", PGEXPORTER_TIME_MIN(5), FORMAT_TIME_MIN);

   nested = (struct json*)pgexporter_json_get(res, "blocking_timeout");
   MCTF_ASSERT_PTR_NONNULL(nested, cleanup, "minutes: nested object should exist");

   MCTF_ASSERT(pgexporter_json_contains_key(nested, "value"), cleanup, "minutes: should contain 'value' key");
   MCTF_ASSERT(pgexporter_json_contains_key(nested, "string_value"), cleanup, "minutes: should contain 'string_value' key");

   MCTF_ASSERT_INT_EQ((int)pgexporter_json_get(nested, "value"), 5, cleanup, "minutes: value should be 5");
   MCTF_ASSERT_STR_EQ((char*)pgexporter_json_get(nested, "string_value"), "5m", cleanup, "minutes: string_value should be '5m'");

cleanup:
   pgexporter_json_destroy(res);
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_json_put_size_value)
{
   struct json* res = NULL;
   struct json* nested = NULL;

   pgexporter_json_create(&res);

   pgexporter_json_put_size_value(res, "buffer_size", 1048576);

   nested = (struct json*)pgexporter_json_get(res, "buffer_size");
   MCTF_ASSERT_PTR_NONNULL(nested, cleanup, "nested object should exist");
   MCTF_ASSERT(pgexporter_json_contains_key(nested, "value"), cleanup, "should contain 'value' key");
   MCTF_ASSERT(pgexporter_json_contains_key(nested, "string_value"), cleanup, "should contain 'string_value' key");
   MCTF_ASSERT_INT_EQ((int)pgexporter_json_get(nested, "value"), 1048576, cleanup, "value should be 1048576");
   MCTF_ASSERT_STR_EQ((char*)pgexporter_json_get(nested, "string_value"), "1 MB", cleanup, "string_value should be '1 MB'");

cleanup:
   pgexporter_json_destroy(res);
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_read_bounds_long_key_and_value)
{
   /* Regression test for a stack-buffer-overflow in extract_key_value():
    * left[] and right[] are MISC_LENGTH bytes, but a configuration line can
    * be up to LINE_LENGTH bytes, so a key or a value longer than
    * MISC_LENGTH - 1 characters used to write past the end of the buffer.
    * Confirmed with AddressSanitizer before the fix; this proves it no
    * longer crashes and that the recognized 'host' field is truncated
    * rather than corrupted. */
   FILE* file = NULL;
   char path[] = "/tmp/pgexporter_test_long_value_XXXXXX";
   int fd = -1;
   void* shmem = NULL;
   struct configuration* config = NULL;
   char long_value[MISC_LENGTH + 80];
   char long_key[MISC_LENGTH + 80];

   memset(long_value, 'a', sizeof(long_value) - 1);
   long_value[sizeof(long_value) - 1] = '\0';

   memset(long_key, 'k', sizeof(long_key) - 1);
   long_key[sizeof(long_key) - 1] = '\0';

   fd = mkstemp(path);
   MCTF_ASSERT(fd != -1, cleanup, "mkstemp failed for the scratch config file");

   file = fdopen(fd, "w");
   MCTF_ASSERT_PTR_NONNULL(file, cleanup, "fdopen failed for the scratch config file");

   fprintf(file, "[pgexporter]\n");
   fprintf(file, "host = %s\n", long_value);
   fprintf(file, "%s = 1\n", long_key);
   fprintf(file, "metrics = 5002\n");
   fprintf(file, "\n");
   fprintf(file, "[primary]\n");
   fprintf(file, "host = localhost\n");
   fprintf(file, "port = 5432\n");
   fclose(file);
   file = NULL;

   MCTF_ASSERT(pgexporter_create_shared_memory(sizeof(struct configuration), HUGEPAGE_OFF, &shmem) == 0,
               cleanup, "failed to create shared memory for the test configuration");
   MCTF_ASSERT_PTR_NONNULL(shmem, cleanup, "shared memory pointer is NULL");

   pgexporter_init_configuration(shmem);
   config = (struct configuration*)shmem;

   /* The assertion that matters: this call must return, not crash. */
   MCTF_ASSERT_INT_EQ(pgexporter_read_configuration(shmem, path), 0,
                      cleanup, "pgexporter_read_configuration should parse a config with an over-long key/value without failing");

   MCTF_ASSERT(strlen(config->host) < MISC_LENGTH, cleanup,
               "config->host must be truncated to fit within MISC_LENGTH, not left unset or overrun");
   MCTF_ASSERT(strlen(config->host) > 0, cleanup, "config->host should still hold the truncated value, not be empty");

cleanup:
   if (file != NULL)
   {
      fclose(file);
   }
   if (shmem != NULL)
   {
      pgexporter_destroy_shared_memory(shmem, sizeof(struct configuration));
   }
   unlink(path);
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_json_optional_bool)
{
   FILE* file = NULL;
   char path[] = "/tmp/pgexporter_test_json_optional_XXXXXX";
   int fd = -1;
   void* shmem = NULL;
   struct configuration* config = NULL;
   int number_of_metrics = 0;

   fd = mkstemp(path);
   MCTF_ASSERT(fd != -1, cleanup, "mkstemp failed for the scratch JSON file");

   file = fdopen(fd, "w");
   MCTF_ASSERT_PTR_NONNULL(file, cleanup, "fdopen failed for the scratch JSON file");

   fprintf(file, "{\"metrics\": [\n");
   fprintf(file, "  {\"tag\": \"optional_bool\", \"collector\": \"test\", \"optional\": true,\n");
   fprintf(file, "   \"queries\": [{\"query\": \"SELECT 1;\", \"version\": 10, \"columns\": [{\"type\": \"gauge\"}]}]},\n");
   fprintf(file, "  {\"tag\": \"optional_string\", \"collector\": \"test\", \"optional\": \"true\",\n");
   fprintf(file, "   \"queries\": [{\"query\": \"SELECT 1;\", \"version\": 10, \"columns\": [{\"type\": \"gauge\"}]}]},\n");
   fprintf(file, "  {\"tag\": \"optional_false\", \"collector\": \"test\", \"optional\": false,\n");
   fprintf(file, "   \"queries\": [{\"query\": \"SELECT 1;\", \"version\": 10, \"columns\": [{\"type\": \"gauge\"}]}]}\n");
   fprintf(file, "]}\n");
   fclose(file);
   file = NULL;

   MCTF_ASSERT(pgexporter_create_shared_memory(sizeof(struct configuration), HUGEPAGE_OFF, &shmem) == 0,
               cleanup, "failed to create shared memory for the test configuration");
   MCTF_ASSERT_PTR_NONNULL(shmem, cleanup, "shared memory pointer is NULL");

   pgexporter_init_configuration(shmem);
   config = (struct configuration*)shmem;

   MCTF_ASSERT_INT_EQ(pgexporter_read_json(config, config->prometheus, 0, path, &number_of_metrics), 0,
                      cleanup, "pgexporter_read_json should load metrics with a bool optional");
   MCTF_ASSERT_INT_EQ(number_of_metrics, 3, cleanup, "expected 3 metrics");
   MCTF_ASSERT(config->prometheus[0].optional, cleanup, "\"optional\": true should mark the metric optional");
   MCTF_ASSERT(config->prometheus[1].optional, cleanup, "\"optional\": \"true\" should mark the metric optional");
   MCTF_ASSERT(!config->prometheus[2].optional, cleanup, "\"optional\": false should not mark the metric optional");

cleanup:
   if (file != NULL)
   {
      fclose(file);
   }
   if (shmem != NULL)
   {
      pgexporter_destroy_shared_memory(shmem, sizeof(struct configuration));
   }
   unlink(path);
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_as_int_rejects_unrepresentable)
{
   /* Regression test for as_int() accepting values outside the int range.
    * The ERANGE check only covers long, so a value such as 4294967296 was
    * narrowed to 0 and -2147483649 to 2147483647, defeating the negative
    * validation used by the port and size settings. Out-of-range values must
    * now be rejected so the initialized defaults stay in place. */
   char path[] = "/tmp/pgexporter_as_int_XXXXXX";
   void* shmem = NULL;
   struct configuration* config = NULL;
   FILE* file = NULL;
   int fd = -1;

   fd = mkstemp(path);
   MCTF_ASSERT(fd != -1, cleanup, "mkstemp failed for the scratch config file");
   file = fdopen(fd, "w");
   MCTF_ASSERT_PTR_NONNULL(file, cleanup, "fdopen failed for the scratch config file");

   fprintf(file, "[pgexporter]\n");
   fprintf(file, "host = localhost\n");
   fprintf(file, "unix_socket_dir = /tmp/\n");
   fprintf(file, "metrics = 2147483648\n");
   fprintf(file, "console = -2147483649\n");
   fprintf(file, "backlog = 4294967296\n");
   fprintf(file, "history = 5003\n");
   fprintf(file, "\n");
   fprintf(file, "[primary]\n");
   fprintf(file, "host = localhost\n");
   fprintf(file, "port = 5432\n");
   fclose(file);
   file = NULL;

   MCTF_ASSERT(pgexporter_create_shared_memory(sizeof(struct configuration), HUGEPAGE_OFF, &shmem) == 0,
               cleanup, "failed to create shared memory for the test configuration");
   MCTF_ASSERT_PTR_NONNULL(shmem, cleanup, "shared memory pointer is NULL");

   pgexporter_init_configuration(shmem);
   config = (struct configuration*)shmem;

   MCTF_ASSERT_INT_EQ(pgexporter_read_configuration(shmem, path), 0,
                      cleanup, "an unrepresentable integer must not fail the whole parse");

   MCTF_ASSERT_INT_EQ(config->metrics, -1, cleanup,
                      "a value above INT_MAX must leave the default in place");
   MCTF_ASSERT_INT_EQ(config->console, -1, cleanup,
                      "a value below INT_MIN must leave the default in place");
   MCTF_ASSERT_INT_EQ(config->backlog, 16, cleanup,
                      "an out-of-range value must not be truncated into the backlog");
   MCTF_ASSERT_INT_EQ(config->history, 5003, cleanup,
                      "a representable value must still parse");

cleanup:
   if (file != NULL)
   {
      fclose(file);
   }
   if (shmem != NULL)
   {
      pgexporter_destroy_shared_memory(shmem, sizeof(struct configuration));
   }
   unlink(path);
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_as_int_accepts_int_bounds)
{
   /* The exact INT_MIN and INT_MAX boundaries are representable, so they
    * must be accepted; only values outside the int range are rejected. */
   char path[] = "/tmp/pgexporter_as_int_bounds_XXXXXX";
   void* shmem = NULL;
   struct configuration* config = NULL;
   FILE* file = NULL;
   int fd = -1;

   fd = mkstemp(path);
   MCTF_ASSERT(fd != -1, cleanup, "mkstemp failed for the scratch config file");
   file = fdopen(fd, "w");
   MCTF_ASSERT_PTR_NONNULL(file, cleanup, "fdopen failed for the scratch config file");

   fprintf(file, "[pgexporter]\n");
   fprintf(file, "host = localhost\n");
   fprintf(file, "unix_socket_dir = /tmp/\n");
   fprintf(file, "console = -2147483648\n");
   fprintf(file, "history = 2147483647\n");
   fprintf(file, "\n");
   fprintf(file, "[primary]\n");
   fprintf(file, "host = localhost\n");
   fprintf(file, "port = 5432\n");
   fclose(file);
   file = NULL;

   MCTF_ASSERT(pgexporter_create_shared_memory(sizeof(struct configuration), HUGEPAGE_OFF, &shmem) == 0,
               cleanup, "failed to create shared memory for the test configuration");
   MCTF_ASSERT_PTR_NONNULL(shmem, cleanup, "shared memory pointer is NULL");

   pgexporter_init_configuration(shmem);
   config = (struct configuration*)shmem;

   MCTF_ASSERT_INT_EQ(pgexporter_read_configuration(shmem, path), 0,
                      cleanup, "a configuration at the int boundaries must parse");

   MCTF_ASSERT_INT_EQ(config->console, INT_MIN, cleanup,
                      "INT_MIN must be accepted for console");
   MCTF_ASSERT_INT_EQ(config->history, INT_MAX, cleanup,
                      "INT_MAX must be accepted for history");

cleanup:
   if (file != NULL)
   {
      fclose(file);
   }
   if (shmem != NULL)
   {
      pgexporter_destroy_shared_memory(shmem, sizeof(struct configuration));
   }
   unlink(path);
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_internal_metrics_subscription)
{
   struct configuration* config = (struct configuration*)shmem;
   bool found = false;

   MCTF_ASSERT_PTR_NONNULL(config, cleanup, "configuration is not initialized");

   pgexporter_test_config_save();

   MCTF_ASSERT_INT_EQ(pgexporter_read_internal_yaml_metrics(config, true), 0,
                      cleanup, "failed to load the internal metrics YAML");
   MCTF_ASSERT(config->number_of_metrics > 0, cleanup, "no internal metrics were loaded");

   for (int i = 0; i < config->number_of_metrics; i++)
   {
      if (!strcmp(config->prometheus[i].tag, "pg_stat_subscription"))
      {
         found = true;
         MCTF_ASSERT_STR_EQ(config->prometheus[i].collector, "subscription", cleanup,
                            "pg_stat_subscription collector mismatch");
         break;
      }
   }

   MCTF_ASSERT(found, cleanup, "pg_stat_subscription is missing from the internal metrics");

cleanup:
   pgexporter_test_config_restore();
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_configuration_json_parse_error_no_leak)
{
   struct configuration* config = (struct configuration*)shmem;
   char tmp_path[] = "/tmp/pgexporter_json_leak_XXXXXX";
   int fd = -1;
   FILE* f = NULL;
   int n = 0;
   const char* payloads[] = {
      "{\"metrics\":[{\"tag\":\"m1\",\"collector\":\"c1\",\"queries\":[{\"query\":\"SELECT 1\",\"columns\":[{\"type\":\"gauge\",\"name\":\"v\"}]}]},{\"tag\":\"m2\"}]}",
      "{\"metrics\":[{\"tag\":\"m1\",\"collector\":\"c1\",\"queries\":[{}]}]}",
      "{\"metrics\":[{\"tag\":\"m1\",\"collector\":\"c1\",\"queries\":[{\"query\":\"SELECT 1\",\"columns\":[{}]}]}]}"};

   MCTF_ASSERT_PTR_NONNULL(config, cleanup, "configuration is not initialized");
   pgexporter_test_config_save();

   fd = mkstemp(tmp_path);
   MCTF_ASSERT(fd >= 0, cleanup, "mkstemp failed");
   close(fd);
   fd = -1;

   for (size_t i = 0; i < sizeof(payloads) / sizeof(payloads[0]); i++)
   {
      f = fopen(tmp_path, "w");
      MCTF_ASSERT_PTR_NONNULL(f, cleanup, "fopen failed");
      fputs(payloads[i], f);
      fclose(f);
      f = NULL;

      n = 0;
      MCTF_ASSERT_INT_EQ(pgexporter_read_json(config, config->prometheus, 0, tmp_path, &n), 1, cleanup,
                         "invalid JSON metrics config %zu must fail cleanly", i);
   }

cleanup:
   if (f != NULL)
   {
      fclose(f);
   }
   if (fd >= 0)
   {
      close(fd);
   }
   unlink(tmp_path);
   pgexporter_test_config_restore();
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_extension_pg_stat_statements)
{
   void* local_shmem = NULL;
   struct configuration* config = NULL;
   const char* ext_dirs[] = {"extensions", "../extensions", "../../extensions"};
   const char* ext_dir = NULL;
   struct version v1_8 = {0};
   struct version v1_10 = {0};
   struct version v1_11 = {0};
   bool found_io_timing = false;
   bool found_detailed_io_timing = false;

   for (size_t i = 0; i < sizeof(ext_dirs) / sizeof(ext_dirs[0]); i++)
   {
      char probe[MAX_PATH];
      pgexporter_snprintf(probe, sizeof(probe), "%s/pg_stat_statements.yaml", ext_dirs[i]);
      if (access(probe, R_OK) == 0)
      {
         ext_dir = ext_dirs[i];
         break;
      }
   }

   MCTF_ASSERT_PTR_NONNULL(ext_dir, cleanup, "extensions/pg_stat_statements.yaml not found");

   MCTF_ASSERT_INT_EQ(pgexporter_create_shared_memory(sizeof(struct configuration), HUGEPAGE_OFF, &local_shmem), 0,
                      cleanup, "failed to create shared memory for extension test");
   MCTF_ASSERT_PTR_NONNULL(local_shmem, cleanup, "shared memory pointer is NULL");

   pgexporter_init_configuration(local_shmem);
   config = (struct configuration*)local_shmem;

   MCTF_ASSERT_INT_EQ(pgexporter_load_single_extension_yaml((char*)ext_dir, "pg_stat_statements", config), 0,
                      cleanup, "failed to load pg_stat_statements extension YAML");
   MCTF_ASSERT_INT_EQ(config->number_of_extensions, 1, cleanup, "expected 1 loaded extension");

   MCTF_ASSERT_INT_EQ(pgexporter_parse_extension_version("1.8", &v1_8), 0, cleanup, "failed to parse 1.8");
   MCTF_ASSERT_INT_EQ(pgexporter_parse_extension_version("1.10", &v1_10), 0, cleanup, "failed to parse 1.10");
   MCTF_ASSERT_INT_EQ(pgexporter_parse_extension_version("1.11", &v1_11), 0, cleanup, "failed to parse 1.11");

   for (int i = 0; i < config->extensions[0].number_of_metrics; i++)
   {
      struct prometheus* prom = &config->extensions[0].metrics[i];
      if (!strcmp(prom->tag, "pg_stat_statements_io_timing"))
      {
         struct ext_query_alts* q18 = pgexporter_get_extension_query_alt(prom->ext_root, &v1_8);
         struct ext_query_alts* q111 = pgexporter_get_extension_query_alt(prom->ext_root, &v1_11);

         found_io_timing = true;
         MCTF_ASSERT_PTR_NONNULL(q18, cleanup, "io_timing missing for 1.8");
         MCTF_ASSERT_PTR_NONNULL(q111, cleanup, "io_timing missing for 1.11");
         MCTF_ASSERT_INT_EQ(q18->node.n_columns, 5, cleanup, "io_timing 1.8 must define 5 columns");
         MCTF_ASSERT_INT_EQ(q111->node.n_columns, 5, cleanup, "io_timing 1.11 must define 5 columns");
      }
      else if (!strcmp(prom->tag, "pg_stat_statements_detailed_io_timing"))
      {
         struct ext_query_alts* q110 = pgexporter_get_extension_query_alt(prom->ext_root, &v1_10);
         struct ext_query_alts* q111 = pgexporter_get_extension_query_alt(prom->ext_root, &v1_11);

         found_detailed_io_timing = true;
         MCTF_ASSERT_PTR_NONNULL(q110, cleanup, "detailed_io_timing missing for 1.10");
         MCTF_ASSERT_PTR_NONNULL(q111, cleanup, "detailed_io_timing missing for 1.11");
         MCTF_ASSERT_INT_EQ(q110->node.n_columns, 7, cleanup, "detailed_io_timing 1.10 must define 7 columns");
         MCTF_ASSERT_INT_EQ(q111->node.n_columns, 7, cleanup, "detailed_io_timing 1.11 must define 7 columns");
      }
   }

   MCTF_ASSERT(found_io_timing, cleanup, "pg_stat_statements_io_timing not found");
   MCTF_ASSERT(found_detailed_io_timing, cleanup, "pg_stat_statements_detailed_io_timing not found");

cleanup:
   if (config != NULL)
   {
      pgexporter_free_extension_query_alts(config);
   }
   if (local_shmem != NULL)
   {
      pgexporter_destroy_shared_memory(local_shmem, sizeof(struct configuration));
   }
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_conf_set_repeated_updates)
{
   struct http* connection = NULL;
   struct http_request* request = NULL;
   struct http_response* response = NULL;
   struct configuration* config = NULL;
   char* response_body = NULL;
   char* saved_max_age_str = NULL;
   int64_t saved_max_age_sec = 0;
   int ret;

   pgexporter_test_setup();

   config = (struct configuration*)shmem;
   if (pgexporter_time_is_valid(config->metrics_cache_max_age))
   {
      saved_max_age_sec = pgexporter_time_convert(config->metrics_cache_max_age, FORMAT_TIME_S);
      pgexporter_time_format(config->metrics_cache_max_age, FORMAT_TIME_S, &saved_max_age_str);
   }

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "15s", 15) == 0,
               cleanup, "first conf set failed for metrics_cache_max_age=15s");
   MCTF_ASSERT(pgexporter_test_assert_conf_get_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, 15) == 0,
               cleanup, "first conf get failed for metrics_cache_max_age");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "30s", 30) == 0,
               cleanup, "second conf set failed for metrics_cache_max_age=30s");
   MCTF_ASSERT(pgexporter_test_assert_conf_get_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, 30) == 0,
               cleanup, "second conf get failed for metrics_cache_max_age");

   MCTF_ASSERT(pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "0", 0) == 0,
               cleanup, "third conf set failed for metrics_cache_max_age=0");
   MCTF_ASSERT(pgexporter_test_assert_conf_get_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, 0) == 0,
               cleanup, "third conf get failed for metrics_cache_max_age");

   ret = pgexporter_http_create("localhost", config->metrics, false, NULL, NULL, NULL, &connection);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to connect to HTTP endpoint localhost:%d", config->metrics);

   ret = pgexporter_http_request_create(PGEXPORTER_HTTP_GET, "/metrics", &request);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to create HTTP request");

   ret = pgexporter_http_invoke(connection, request, &response);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to execute HTTP GET /metrics");
   MCTF_ASSERT_PTR_NONNULL(response, cleanup, "HTTP response is NULL");
   MCTF_ASSERT_PTR_NONNULL(response->payload.data, cleanup, "HTTP response body is NULL");
   MCTF_ASSERT(response->payload.data_size > 0, cleanup, "HTTP response body is empty");

   response_body = malloc(response->payload.data_size + 1);
   MCTF_ASSERT_PTR_NONNULL(response_body, cleanup, "Failed to allocate HTTP response buffer");
   memcpy(response_body, response->payload.data, response->payload.data_size);
   response_body[response->payload.data_size] = '\0';

   MCTF_ASSERT(strstr(response_body, "pgexporter_state 1") != NULL,
               cleanup, "Expected pgexporter_state metric after conf set");
   MCTF_ASSERT(strstr(response_body, "pgexporter_pg_database_size{") != NULL,
               cleanup, "Expected pgexporter_pg_database_size YAML metric after conf set");
   MCTF_ASSERT(strstr(response_body, "pgexporter_postgresql_primary{") != NULL,
               cleanup, "Expected pgexporter_postgresql_primary YAML metric after conf set");

cleanup:
   if (saved_max_age_str != NULL)
   {
      pgexporter_test_assert_conf_set_ok(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, saved_max_age_str, (int)saved_max_age_sec);
      free(saved_max_age_str);
   }
   free(response_body);
   if (response != NULL)
   {
      pgexporter_http_response_destroy(response);
   }
   if (request != NULL)
   {
      pgexporter_http_request_destroy(request);
   }
   if (connection != NULL)
   {
      pgexporter_http_destroy(connection);
   }
   pgexporter_test_teardown();
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_configuration_conf_set_invalid_value)
{
   pgexporter_test_setup();

   MCTF_ASSERT(pgexporter_test_assert_conf_set_fail(CONFIGURATION_ARGUMENT_METRICS_CACHE_MAX_AGE, "invalid") == 0,
               cleanup, "expected invalid conf set to fail");

cleanup:
   pgexporter_test_teardown();
   MCTF_FINISH();
}

static int
write_metrics_file(char* path, const char* content)
{
   int fd = -1;
   FILE* file = NULL;

   fd = mkstemp(path);
   if (fd == -1)
   {
      return 1;
   }

   file = fdopen(fd, "w");
   if (file == NULL)
   {
      close(fd);
      return 1;
   }

   fputs(content, file);
   fclose(file);

   return 0;
}

static int
read_metrics_file(bool json, struct configuration* config, int idx, char* path, int* number_of_metrics)
{
   int ret;
   FILE* file = NULL;

   if (json)
   {
      return pgexporter_read_json(config, config->prometheus, idx, path, number_of_metrics);
   }

   file = fopen(path, "r");
   if (file == NULL)
   {
      return 1;
   }

   ret = pgexporter_read_yaml_from_file_pointer(config, config->prometheus, idx, number_of_metrics, file);
   fclose(file);

   return ret;
}

static int
duplicate_metric_names(bool json)
{
   const char* yaml = "metrics:\n"
                      "- tag: duplicate_metric\n"
                      "  collector: test\n"
                      "  queries:\n"
                      "  - query: SELECT 1;\n"
                      "    version: 10\n"
                      "    columns:\n"
                      "    - description: duplicate metric\n"
                      "      type: gauge\n";
   const char* json_content = "{\"metrics\": [{\"tag\": \"duplicate_metric\", \"collector\": \"test\", "
                              "\"queries\": [{\"query\": \"SELECT 1;\", \"version\": 10, "
                              "\"columns\": [{\"description\": \"duplicate metric\", \"type\": \"gauge\"}]}]}]}\n";
   char first[] = "/tmp/pgexporter_test_duplicate_XXXXXX";
   char second[] = "/tmp/pgexporter_test_duplicate_XXXXXX";
   void* old_shmem = shmem;
   void* running = NULL;
   void* loading = NULL;
   struct configuration* running_config = NULL;
   struct configuration* loading_config = NULL;
   int idx = 0;
   int number_of_metrics = 0;

   MCTF_ASSERT_INT_EQ(write_metrics_file(first, json ? json_content : yaml), 0, cleanup, "failed to write the first metrics file");
   MCTF_ASSERT_INT_EQ(write_metrics_file(second, json ? json_content : yaml), 0, cleanup, "failed to write the second metrics file");

   MCTF_ASSERT_INT_EQ(pgexporter_create_shared_memory(sizeof(struct configuration), HUGEPAGE_OFF, &running), 0,
                      cleanup, "failed to create shared memory for the running configuration");
   MCTF_ASSERT_INT_EQ(pgexporter_create_shared_memory(sizeof(struct configuration), HUGEPAGE_OFF, &loading), 0,
                      cleanup, "failed to create shared memory for the loaded configuration");

   pgexporter_init_configuration(running);
   pgexporter_init_configuration(loading);
   running_config = (struct configuration*)running;
   loading_config = (struct configuration*)loading;
   shmem = running;

   MCTF_ASSERT_INT_EQ(read_metrics_file(json, loading_config, 0, first, &number_of_metrics), 0,
                      cleanup, "the first metrics file should load");
   idx = number_of_metrics;
   number_of_metrics = 0;

   MCTF_ASSERT(read_metrics_file(json, loading_config, idx, second, &number_of_metrics) != 0,
               cleanup, "a second file with the same metric should be refused");
   MCTF_ASSERT_INT_EQ(running_config->number_of_metric_names, 0,
                      cleanup, "loading a configuration should not change the running configuration");

cleanup:
   shmem = old_shmem;
   if (loading_config != NULL)
   {
      loading_config->number_of_metrics = idx + number_of_metrics;
      pgexporter_free_pg_query_alts(loading_config);
   }
   if (loading != NULL)
   {
      pgexporter_destroy_shared_memory(loading, sizeof(struct configuration));
   }
   if (running != NULL)
   {
      pgexporter_destroy_shared_memory(running, sizeof(struct configuration));
   }
   unlink(first);
   unlink(second);
   MCTF_FINISH();
}

MCTF_TEST(test_configuration_yaml_duplicate_metric_names)
{
   return duplicate_metric_names(false);
}

MCTF_TEST(test_configuration_json_duplicate_metric_names)
{
   return duplicate_metric_names(true);
}

MCTF_TEST_NEGATIVE(test_extension_version_and_list_validation)
{
   struct version v;
   struct configuration* config = NULL;
   void* local_shmem = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_parse_extension_version("1.2.1-rc.2", &v), 0, cleanup,
                      "valid version with hyphen suffix should parse");
   MCTF_ASSERT_INT_EQ(v.major, 1, cleanup, "major mismatch");
   MCTF_ASSERT_INT_EQ(v.minor, 2, cleanup, "minor mismatch");
   MCTF_ASSERT_INT_EQ(v.patch, 1, cleanup, "patch mismatch");

   MCTF_ASSERT_INT_EQ(pgexporter_parse_extension_version("3.8.0dev", &v), 0, cleanup,
                      "valid version with dev suffix should parse");
   MCTF_ASSERT_INT_EQ(v.major, 3, cleanup, "major mismatch for dev");
   MCTF_ASSERT_INT_EQ(v.minor, 8, cleanup, "minor mismatch for dev");
   MCTF_ASSERT_INT_EQ(v.patch, 0, cleanup, "patch mismatch for dev");

   MCTF_ASSERT_INT_EQ(pgexporter_parse_extension_version("3.5.0rc1", &v), 0, cleanup,
                      "valid version with rc suffix should parse");
   MCTF_ASSERT_INT_EQ(v.major, 3, cleanup, "major mismatch for rc");
   MCTF_ASSERT_INT_EQ(v.minor, 5, cleanup, "minor mismatch for rc");
   MCTF_ASSERT_INT_EQ(v.patch, 0, cleanup, "patch mismatch for rc");

   MCTF_ASSERT_INT_EQ(pgexporter_parse_extension_version("1.+2", &v), 1, cleanup,
                      "leading sign in version component must be rejected");
   MCTF_ASSERT_INT_EQ(pgexporter_parse_extension_version("1.-2", &v), 1, cleanup,
                      "negative sign in version component must be rejected");
   MCTF_ASSERT_INT_EQ(pgexporter_parse_extension_version("2147483648.0", &v), 1, cleanup,
                      "component overflowing INT_MAX must be rejected");
   MCTF_ASSERT_INT_EQ(pgexporter_parse_extension_version("99999999999999999999.0", &v), 1, cleanup,
                      "component overflowing long must be rejected");

   MCTF_ASSERT_INT_EQ(pgexporter_create_shared_memory(sizeof(struct configuration), HUGEPAGE_OFF, &local_shmem), 0,
                      cleanup, "failed to create shared memory");
   pgexporter_init_configuration(local_shmem);
   config = (struct configuration*)local_shmem;

   snprintf(config->global_extensions, sizeof(config->global_extensions), " , pg_stat_statements , ");
   MCTF_ASSERT(pgexporter_extension_is_enabled(config, 0, "pg_stat_statements"), cleanup,
               "enabled extension surrounded by whitespace/empty entries should be found");
   MCTF_ASSERT(!pgexporter_extension_is_enabled(config, 0, "pgcrypto"), cleanup,
               "unlisted extension must not be enabled");

cleanup:
   if (local_shmem != NULL)
   {
      pgexporter_destroy_shared_memory(local_shmem, sizeof(struct configuration));
   }
   MCTF_FINISH();
}
