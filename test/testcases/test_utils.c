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
#include <lz4_compression.h>
#include <management.h>
#include <mctf.h>
#include <message.h>
#include <utils.h>

#include <configuration.h>
#include <limits.h>
#include <memory.h>
#include <message.h>
#include <queries.h>
#include <shmem.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

MCTF_MODULE_SETUP(utils)
{
   pgexporter_memory_init();
}

MCTF_MODULE_TEARDOWN(utils)
{
   pgexporter_memory_destroy();
}

MCTF_TEST(test_utils_append_basic)
{
   char* s = NULL;

   s = pgexporter_append(s, "foo");
   MCTF_ASSERT_PTR_NONNULL(s, cleanup, "append to NULL should allocate a new buffer");
   MCTF_ASSERT_STR_EQ(s, "foo", cleanup, "expected 'foo'");

   s = pgexporter_append(s, "bar");
   MCTF_ASSERT_STR_EQ(s, "foobar", cleanup, "expected 'foobar' after second append");

cleanup:
   free(s);
   MCTF_FINISH();
}

MCTF_TEST(test_utils_append_int_and_char)
{
   char* s = NULL;

   s = pgexporter_append(s, "n=");
   s = pgexporter_append_int(s, 42);
   s = pgexporter_append_char(s, '!');
   MCTF_ASSERT_STR_EQ(s, "n=42!", cleanup, "expected 'n=42!'");

cleanup:
   free(s);
   MCTF_FINISH();
}

MCTF_TEST(test_utils_append_int_negative)
{
   char* s = NULL;

   s = pgexporter_append_int(s, -7);
   MCTF_ASSERT_STR_EQ(s, "-7", cleanup, "expected '-7'");

cleanup:
   free(s);
   MCTF_FINISH();
}

MCTF_TEST(test_utils_compare_string)
{
   MCTF_ASSERT(pgexporter_compare_string(NULL, NULL), cleanup,
               "two NULLs should compare equal");
   MCTF_ASSERT(!pgexporter_compare_string("a", NULL), cleanup,
               "non-NULL vs NULL should differ");
   MCTF_ASSERT(!pgexporter_compare_string(NULL, "a"), cleanup,
               "NULL vs non-NULL should differ");
   MCTF_ASSERT(pgexporter_compare_string("same", "same"), cleanup,
               "identical strings should compare equal");
   MCTF_ASSERT(!pgexporter_compare_string("a", "b"), cleanup,
               "different strings should not compare equal");

cleanup:
   MCTF_FINISH();
}

MCTF_TEST(test_utils_append_numbers)
{
   char* s = NULL;

   /* The largest value of each type is the corner case: it needs every digit
      the buffer can hold, so a size argument that is one short truncates it
      silently rather than overflowing. */
   s = pgexporter_append_int(NULL, INT_MIN);
   MCTF_ASSERT_PTR_NONNULL(s, cleanup, "append_int returned NULL");
   MCTF_ASSERT_STR_EQ(s, "-2147483648", cleanup, "append_int truncated INT_MIN");
   free(s);
   s = NULL;

   s = pgexporter_append_int(NULL, INT_MAX);
   MCTF_ASSERT_STR_EQ(s, "2147483647", cleanup, "append_int wrong for INT_MAX");
   free(s);
   s = NULL;

   s = pgexporter_append_ulong(NULL, ULONG_MAX);
   MCTF_ASSERT_PTR_NONNULL(s, cleanup, "append_ulong returned NULL");
   MCTF_ASSERT_STR_EQ(s, "18446744073709551615", cleanup, "append_ulong truncated ULONG_MAX");
   free(s);
   s = NULL;

   s = pgexporter_append_ullong(NULL, ULLONG_MAX);
   MCTF_ASSERT_PTR_NONNULL(s, cleanup, "append_ullong returned NULL");
   MCTF_ASSERT_STR_EQ(s, "18446744073709551615", cleanup, "append_ullong truncated ULLONG_MAX");
   free(s);
   s = NULL;

   /* Appending onto an existing string must concatenate, not replace */
   s = pgexporter_append(NULL, "n=");
   s = pgexporter_append_ulong(s, ULONG_MAX);
   MCTF_ASSERT_STR_EQ(s, "n=18446744073709551615", cleanup, "append_ulong did not concatenate");

cleanup:
   free(s);
   MCTF_FINISH();
}

MCTF_TEST(test_utils_append_double)
{
   char* s = NULL;

   /* %lf writes the whole integer part, so a large double needs far more
      room than a small fixed buffer: 1e19 alone is 20 digits before the
      six decimals. */
   s = pgexporter_append_double(NULL, 1e19);
   MCTF_ASSERT_PTR_NONNULL(s, cleanup, "append_double returned NULL");
   MCTF_ASSERT_STR_EQ(s, "10000000000000000000.000000", cleanup, "append_double truncated 1e19");
   free(s);
   s = NULL;

   s = pgexporter_append_double(NULL, 0.5);
   MCTF_ASSERT_STR_EQ(s, "0.500000", cleanup, "append_double wrong for 0.5");
   free(s);
   s = NULL;

   s = pgexporter_append_double_precision(NULL, 1e19, 2);
   MCTF_ASSERT_STR_EQ(s, "10000000000000000000.00", cleanup, "append_double_precision truncated 1e19");
   free(s);
   s = NULL;

   s = pgexporter_append_double_precision(NULL, 3.14159, 3);
   MCTF_ASSERT_STR_EQ(s, "3.142", cleanup, "append_double_precision wrong for 3.14159");

cleanup:
   free(s);
   MCTF_FINISH();
}

MCTF_TEST(test_utils_copy_string)
{
   char* dest = NULL;

   MCTF_ASSERT(pgexporter_copy_string("hello", &dest) == 0, cleanup, "copy_string basic failed");
   MCTF_ASSERT_PTR_NONNULL(dest, cleanup, "dest should not be NULL");
   MCTF_ASSERT_STR_EQ(dest, "hello", cleanup, "copy_string content mismatch");
   free(dest);
   dest = NULL;

   MCTF_ASSERT(pgexporter_copy_string("", &dest) == 0, cleanup, "copy_string empty failed");
   MCTF_ASSERT_PTR_NONNULL(dest, cleanup, "dest should not be NULL for empty string");
   MCTF_ASSERT_STR_EQ(dest, "", cleanup, "copy_string empty content mismatch");
   free(dest);
   dest = NULL;

   MCTF_ASSERT(pgexporter_copy_string(NULL, &dest) != 0, cleanup, "copy_string NULL should fail");
   MCTF_ASSERT_PTR_NULL(dest, cleanup, "dest should remain NULL for NULL input");

cleanup:
   if (dest != NULL)
   {
      free(dest);
      dest = NULL;
   }
   MCTF_FINISH();
}

MCTF_TEST(test_utils_extract_username_database_normal)
{
   unsigned char* buf = NULL;
   size_t total = 4 + 4 + 5 + 6 + 9 + 5 + 1;
   struct message msg;
   char* username = NULL;
   char* database = NULL;
   char* appname = NULL;
   int rc = 1;

   buf = malloc(total);
   MCTF_ASSERT_PTR_NONNULL(buf, cleanup, "malloc failed for startup message");
   memset(buf, 0, total);
   buf[0] = (total >> 24) & 0xFF;
   buf[1] = (total >> 16) & 0xFF;
   buf[2] = (total >> 8) & 0xFF;
   buf[3] = total & 0xFF;
   buf[4] = 0x00;
   buf[5] = 0x03;
   buf[6] = 0x00;
   buf[7] = 0x00;
   memcpy(buf + 8, "user", 5);
   memcpy(buf + 8 + 5, "alice", 6);
   memcpy(buf + 8 + 5 + 6, "database", 9);
   memcpy(buf + 8 + 5 + 6 + 9, "mydb", 5);

   memset(&msg, 0, sizeof(msg));
   msg.kind = 0;
   msg.length = (ssize_t)total;
   msg.data = buf;

   rc = pgexporter_extract_username_database(&msg, &username, &database, &appname);
   MCTF_ASSERT_INT_EQ(rc, 0, cleanup, "extract normal should return 0");
   MCTF_ASSERT_PTR_NONNULL(username, cleanup, "username should not be NULL");
   MCTF_ASSERT_PTR_NONNULL(database, cleanup, "database should not be NULL");
   MCTF_ASSERT_STR_EQ(username, "alice", cleanup, "username should be alice");
   MCTF_ASSERT_STR_EQ(database, "mydb", cleanup, "database should be mydb");

cleanup:
   free(username);
   free(database);
   free(appname);
   free(buf);
   MCTF_FINISH();
}

MCTF_TEST(test_utils_extract_username_database_defaults)
{
   unsigned char* buf = NULL;
   const char* name = "alice";
   size_t namelen = strlen(name);
   size_t total = 4 + 4 + 5 + namelen + 1 + 1;
   struct message msg;
   char* username = NULL;
   char* database = NULL;
   char* appname = NULL;
   int rc = 1;

   buf = malloc(total);
   MCTF_ASSERT_PTR_NONNULL(buf, cleanup, "malloc failed for startup message");
   memset(buf, 0, total);
   buf[0] = (total >> 24) & 0xFF;
   buf[1] = (total >> 16) & 0xFF;
   buf[2] = (total >> 8) & 0xFF;
   buf[3] = total & 0xFF;
   buf[4] = 0x00;
   buf[5] = 0x03;
   buf[6] = 0x00;
   buf[7] = 0x00;
   memcpy(buf + 8, "user", 5);
   memcpy(buf + 8 + 5, name, namelen + 1);

   memset(&msg, 0, sizeof(msg));
   msg.kind = 0;
   msg.length = (ssize_t)total;
   msg.data = buf;

   rc = pgexporter_extract_username_database(&msg, &username, &database, &appname);
   MCTF_ASSERT_INT_EQ(rc, 0, cleanup, "extract defaults should return 0");
   MCTF_ASSERT_PTR_NONNULL(username, cleanup, "username should not be NULL");
   MCTF_ASSERT_PTR_NONNULL(database, cleanup, "database should default to non-NULL");
   MCTF_ASSERT_STR_EQ(database, username, cleanup, "database should equal username content");
   MCTF_ASSERT(username != database, cleanup, "database must be a copy, not aliased to username");

cleanup:
   free(username);
   free(database);
   free(appname);
   free(buf);
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_utils_extract_username_database_both_missing)
{
   unsigned char* buf = NULL;
   size_t total = 4 + 4 + 1;
   struct message msg;
   char* username = NULL;
   char* database = NULL;
   char* appname = NULL;
   int rc = 0;

   buf = malloc(total);
   MCTF_ASSERT_PTR_NONNULL(buf, cleanup, "malloc failed for startup message");
   memset(buf, 0, total);
   buf[0] = (total >> 24) & 0xFF;
   buf[1] = (total >> 16) & 0xFF;
   buf[2] = (total >> 8) & 0xFF;
   buf[3] = total & 0xFF;
   buf[4] = 0x00;
   buf[5] = 0x03;
   buf[6] = 0x00;
   buf[7] = 0x00;

   memset(&msg, 0, sizeof(msg));
   msg.kind = 0;
   msg.length = (ssize_t)total;
   msg.data = buf;

   rc = pgexporter_extract_username_database(&msg, &username, &database, &appname);
   MCTF_ASSERT(rc != 0, cleanup, "extract with both missing should fail");
   MCTF_ASSERT_PTR_NULL(username, cleanup, "username should be NULL on failure");
   MCTF_ASSERT_PTR_NULL(database, cleanup, "database should be NULL on failure");

cleanup:
   free(username);
   free(database);
   free(appname);
   free(buf);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* pgexporter_snprintf                                                 */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_utils_snprintf_basic)
{
   char buf[64];
   int ret;

   ret = pgexporter_snprintf(buf, sizeof(buf), "hello %s, port %d", "world", 5432);
   MCTF_ASSERT_STR_EQ(buf, "hello world, port 5432", cleanup, "snprintf basic mismatch");
   MCTF_ASSERT(ret > 0, cleanup, "snprintf should return positive length");

cleanup:
   MCTF_FINISH();
}

MCTF_TEST(test_utils_snprintf_truncation)
{
   char buf[8];

   pgexporter_snprintf(buf, sizeof(buf), "toolongstring");
   /* Buffer must be NUL-terminated and not overflow */
   MCTF_ASSERT_INT_EQ((int)buf[sizeof(buf) - 1], 0, cleanup, "last byte must be NUL");
   MCTF_ASSERT((int)strlen(buf) < (int)sizeof(buf), cleanup, "truncated string must fit in buffer");

cleanup:
   MCTF_FINISH();
}

MCTF_TEST(test_utils_snprintf_percent_escape)
{
   char buf[16];

   pgexporter_snprintf(buf, sizeof(buf), "100%%");
   MCTF_ASSERT_STR_EQ(buf, "100%", cleanup, "%%%% should produce a single %%");

cleanup:
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* pgexporter_starts_with / pgexporter_ends_with                      */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_utils_starts_with)
{
   MCTF_ASSERT(pgexporter_starts_with("pgexporter_metric", "pgexporter"), cleanup,
               "should start with 'pgexporter'");
   MCTF_ASSERT(!pgexporter_starts_with("metric_pgexporter", "pgexporter"), cleanup,
               "should not start with 'pgexporter'");
   MCTF_ASSERT(pgexporter_starts_with("abc", ""), cleanup, "every string starts with empty prefix");
   MCTF_ASSERT(pgexporter_starts_with("abc", "abc"), cleanup, "string starts with itself");
   MCTF_ASSERT(!pgexporter_starts_with("ab", "abc"), cleanup, "shorter string cannot start with longer prefix");
   MCTF_ASSERT(!pgexporter_starts_with(NULL, "abc"), cleanup, "NULL string should return false");
   MCTF_ASSERT(!pgexporter_starts_with("abc", NULL), cleanup, "NULL prefix should return false");

cleanup:
   MCTF_FINISH();
}

MCTF_TEST(test_utils_ends_with)
{
   MCTF_ASSERT(pgexporter_ends_with("file.conf", ".conf"), cleanup, "should end with '.conf'");
   MCTF_ASSERT(!pgexporter_ends_with("file.conf", ".yaml"), cleanup, "should not end with '.yaml'");
   MCTF_ASSERT(pgexporter_ends_with("abc", ""), cleanup, "every string ends with empty suffix");
   MCTF_ASSERT(pgexporter_ends_with("abc", "abc"), cleanup, "string ends with itself");
   MCTF_ASSERT(!pgexporter_ends_with("ab", "abc"), cleanup, "shorter string cannot end with longer suffix");
   MCTF_ASSERT(!pgexporter_ends_with(NULL, ".conf"), cleanup, "NULL string should return false");
   MCTF_ASSERT(!pgexporter_ends_with("file.conf", NULL), cleanup, "NULL suffix should return false");

cleanup:
   MCTF_FINISH();
}

MCTF_TEST(test_utils_remove_prefix_and_suffix)
{
   char* res = NULL;

   MCTF_ASSERT_PTR_NULL(pgexporter_remove_prefix(NULL, "http://"), cleanup, "NULL input should return NULL");
   MCTF_ASSERT_PTR_NULL(pgexporter_remove_suffix(NULL, ".conf"), cleanup, "NULL input should return NULL");

   res = pgexporter_remove_prefix("https://example.com", NULL);
   MCTF_ASSERT_PTR_NONNULL(res, cleanup, "NULL prefix should return copy");
   MCTF_ASSERT_STR_EQ(res, "https://example.com", cleanup, "NULL prefix mismatch");
   free(res);
   res = NULL;

   res = pgexporter_remove_prefix("https://example.com", "https://");
   MCTF_ASSERT_PTR_NONNULL(res, cleanup, "matching prefix should return suffix");
   MCTF_ASSERT_STR_EQ(res, "example.com", cleanup, "prefix removal mismatch");
   free(res);
   res = NULL;

   res = pgexporter_remove_prefix("https://", "https://");
   MCTF_ASSERT_PTR_NONNULL(res, cleanup, "exact prefix match should return empty string");
   MCTF_ASSERT_STR_EQ(res, "", cleanup, "exact prefix match mismatch");
   free(res);
   res = NULL;

   res = pgexporter_remove_prefix("example.com", "https://");
   MCTF_ASSERT_PTR_NONNULL(res, cleanup, "non-matching prefix should return copy");
   MCTF_ASSERT_STR_EQ(res, "example.com", cleanup, "non-matching prefix mismatch");
   free(res);
   res = NULL;

   res = pgexporter_remove_suffix("file.conf", NULL);
   MCTF_ASSERT_PTR_NONNULL(res, cleanup, "NULL suffix should return copy");
   MCTF_ASSERT_STR_EQ(res, "file.conf", cleanup, "NULL suffix mismatch");
   free(res);
   res = NULL;

   res = pgexporter_remove_suffix("file.conf", ".conf");
   MCTF_ASSERT_PTR_NONNULL(res, cleanup, "matching suffix should return prefix");
   MCTF_ASSERT_STR_EQ(res, "file", cleanup, "suffix removal mismatch");
   free(res);
   res = NULL;

cleanup:
   free(res);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* pgexporter_append_bool / pgexporter_append_ulong                   */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_utils_append_bool)
{
   char* s = NULL;

   /* pgexporter_append_bool() renders booleans numerically as "1"/"0". */
   s = pgexporter_append_bool(s, true);
   MCTF_ASSERT_STR_EQ(s, "1", cleanup, "expected '1'");
   free(s);
   s = NULL;

   s = pgexporter_append_bool(s, false);
   MCTF_ASSERT_STR_EQ(s, "0", cleanup, "expected '0'");

cleanup:
   free(s);
   MCTF_FINISH();
}

MCTF_TEST(test_utils_append_ulong)
{
   char* s = NULL;

   s = pgexporter_append_ulong(s, 123456789UL);
   MCTF_ASSERT_STR_EQ(s, "123456789", cleanup, "expected '123456789'");

cleanup:
   free(s);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* pgexporter_vappend                                                  */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_utils_vappend)
{
   char* s = NULL;

   s = pgexporter_vappend(s, 3, "foo", "bar", "baz");
   MCTF_ASSERT_STR_EQ(s, "foobarbaz", cleanup, "vappend of 3 strings mismatch");

cleanup:
   free(s);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* pgexporter_is_number                                                */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_utils_is_number)
{
   MCTF_ASSERT(pgexporter_is_number("42", 10), cleanup, "'42' is a base-10 number");
   MCTF_ASSERT(pgexporter_is_number("0", 10), cleanup, "'0' is a base-10 number");
   MCTF_ASSERT(!pgexporter_is_number("12abc", 10), cleanup, "'12abc' is not a number");
   MCTF_ASSERT(!pgexporter_is_number("", 10), cleanup, "empty string is not a number");
   MCTF_ASSERT(pgexporter_is_number("ff", 16), cleanup, "'ff' is a base-16 number");
   MCTF_ASSERT(pgexporter_is_number("FF", 16), cleanup, "'FF' is a base-16 number");
   MCTF_ASSERT(!pgexporter_is_number("gg", 16), cleanup, "'gg' is not a base-16 number");
   MCTF_ASSERT(!pgexporter_is_number(NULL, 10), cleanup, "NULL should not be a number");
   MCTF_ASSERT(!pgexporter_is_number("\n", 10), cleanup, "newline alone should not be a number");
   MCTF_ASSERT(!pgexporter_is_number("\r\n", 16), cleanup, "CRLF alone should not be a hex number");
   MCTF_ASSERT(pgexporter_is_number("123\n", 10), cleanup, "digits with trailing newline should be valid");
   MCTF_ASSERT(pgexporter_is_number("1aF\r\n", 16), cleanup, "hex digits with CRLF should be valid");
   MCTF_ASSERT(!pgexporter_is_number("12a", 10), cleanup, "hex digit in base 10 should fail");

cleanup:
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* pgexporter_version_as_number / pgexporter_version_ge               */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_utils_version_as_number)
{
   MCTF_ASSERT_INT_EQ((int)pgexporter_version_as_number(1, 5, 0), 10500, cleanup,
                      "1.5.0 should be 10500");
   MCTF_ASSERT_INT_EQ((int)pgexporter_version_as_number(0, 0, 1), 1, cleanup,
                      "0.0.1 should be 1");
   MCTF_ASSERT_INT_EQ((int)pgexporter_version_as_number(2, 0, 0), 20000, cleanup,
                      "2.0.0 should be 20000");

cleanup:
   MCTF_FINISH();
}

MCTF_TEST(test_utils_version_ge)
{
   unsigned int major, minor, patch;

   /* Get current version components from the compiled-in number */
   unsigned int cur = pgexporter_version_number();
   major = cur / 10000;
   minor = (cur % 10000) / 100;
   patch = cur % 100;

   MCTF_ASSERT(pgexporter_version_ge(major, minor, patch), cleanup,
               "current version should be >= itself");
   MCTF_ASSERT(pgexporter_version_ge(0, 0, 0), cleanup,
               "any version should be >= 0.0.0");
   MCTF_ASSERT(!pgexporter_version_ge(major + 1, 0, 0), cleanup,
               "current version should not be >= next major");

cleanup:
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* pgexporter_base64 round-trip                                        */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_utils_base64_roundtrip)
{
   const char* original = "pgexporter-base64-test";
   char* encoded = NULL;
   size_t encoded_len = 0;
   void* decoded = NULL;
   size_t decoded_len = 0;

   MCTF_ASSERT_INT_EQ(
      pgexporter_base64_encode((void*)original, strlen(original), &encoded, &encoded_len),
      0, cleanup, "base64 encode failed");
   MCTF_ASSERT_PTR_NONNULL(encoded, cleanup, "encoded is NULL");
   MCTF_ASSERT(encoded_len > 0, cleanup, "encoded length should be > 0");

   MCTF_ASSERT_INT_EQ(
      pgexporter_base64_decode(encoded, encoded_len, &decoded, &decoded_len),
      0, cleanup, "base64 decode failed");
   MCTF_ASSERT_PTR_NONNULL(decoded, cleanup, "decoded is NULL");
   MCTF_ASSERT_INT_EQ((int)decoded_len, (int)strlen(original), cleanup, "decoded length mismatch");
   MCTF_ASSERT_INT_EQ(memcmp(decoded, original, decoded_len), 0, cleanup, "decoded content mismatch");

cleanup:
   free(encoded);
   free(decoded);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* pgexporter_is_valid_metric_name                                     */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_utils_is_valid_metric_name)
{
   MCTF_ASSERT(pgexporter_is_valid_metric_name("pg_up"), cleanup, "pg_up should be valid");
   MCTF_ASSERT(pgexporter_is_valid_metric_name("pgexporter_connections_total"), cleanup,
               "snake_case should be valid");
   /*
    * pgexporter_is_valid_metric_name() validates the character set only; it does
    * not constrain the first character. A leading digit is therefore accepted,
    * even though Prometheus itself requires [a-zA-Z_:][a-zA-Z0-9_:]*. Asserted
    * here to pin the current behaviour rather than the desired one.
    */
   MCTF_ASSERT(pgexporter_is_valid_metric_name("1starts_with_digit"), cleanup,
               "leading digit is currently accepted (charset-only validation)");
   MCTF_ASSERT(!pgexporter_is_valid_metric_name("has-hyphen"), cleanup,
               "hyphen should be invalid");
   MCTF_ASSERT(!pgexporter_is_valid_metric_name(""), cleanup, "empty name should be invalid");

cleanup:
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* binary read/write round-trips                                       */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_utils_readwrite_int32)
{
   char buf[4];

   pgexporter_write_int32(buf, 0x12345678);
   MCTF_ASSERT_INT_EQ((int)pgexporter_read_int32(buf), (int)0x12345678, cleanup,
                      "int32 round-trip mismatch");

   pgexporter_write_int32(buf, -1);
   MCTF_ASSERT_INT_EQ((int)pgexporter_read_int32(buf), -1, cleanup, "int32 -1 round-trip mismatch");

   pgexporter_write_int32(buf, 0);
   MCTF_ASSERT_INT_EQ((int)pgexporter_read_int32(buf), 0, cleanup, "int32 0 round-trip mismatch");

cleanup:
   MCTF_FINISH();
}

MCTF_TEST(test_utils_readwrite_int64)
{
   char buf[8];
   int64_t val = 0x0102030405060708LL;

   pgexporter_write_int64(buf, val);
   MCTF_ASSERT(pgexporter_read_int64(buf) == val, cleanup, "int64 round-trip mismatch");

   pgexporter_write_int64(buf, -1LL);
   MCTF_ASSERT(pgexporter_read_int64(buf) == -1LL, cleanup, "int64 -1 round-trip mismatch");

cleanup:
   MCTF_FINISH();
}

MCTF_TEST(test_utils_readwrite_byte)
{
   char buf[1];

   pgexporter_write_byte(buf, 0x42);
   MCTF_ASSERT_INT_EQ((int)pgexporter_read_byte(buf), (int)(signed char)0x42, cleanup,
                      "byte round-trip mismatch");

   pgexporter_write_byte(buf, -1);
   MCTF_ASSERT_INT_EQ((int)pgexporter_read_byte(buf), -1, cleanup, "byte -1 round-trip mismatch");

cleanup:
   MCTF_FINISH();
}

MCTF_TEST(test_utils_get_symlink)
{
   char target[1024];
   char* link_target = NULL;

   pgexporter_delete_directory("test_get_symlink");
   pgexporter_mkdir("test_get_symlink");

   MCTF_ASSERT_INT_EQ(symlink("target.txt", "test_get_symlink/short"), 0, cleanup, "could not create symlink");
   link_target = pgexporter_get_symlink("test_get_symlink/short");
   MCTF_ASSERT_PTR_NONNULL(link_target, cleanup, "get_symlink returned null");
   MCTF_ASSERT_STR_EQ(link_target, "target.txt", cleanup, "short symlink target mismatch");
   free(link_target);
   link_target = NULL;

   /* The longest target a 1024-byte buffer can hold with its terminator */
   memset(target, 'a', sizeof(target) - 1);
   target[sizeof(target) - 1] = '\0';
   MCTF_ASSERT_INT_EQ(symlink(target, "test_get_symlink/long"), 0, cleanup, "could not create symlink");
   link_target = pgexporter_get_symlink("test_get_symlink/long");
   MCTF_ASSERT_PTR_NONNULL(link_target, cleanup, "get_symlink returned null");
   MCTF_ASSERT_STR_EQ(link_target, target, cleanup, "long symlink target mismatch");
   free(link_target);
   link_target = NULL;

   /* Not a symlink */
   link_target = pgexporter_get_symlink("test_get_symlink");
   MCTF_ASSERT_PTR_NULL(link_target, cleanup, "get_symlink of a directory should return null");

cleanup:
   free(link_target);
   link_target = NULL;
   pgexporter_delete_directory("test_get_symlink");
   MCTF_FINISH();
}

MCTF_TEST(test_utils_resolve_path)
{
   char* resolved = NULL;

   setenv("PGEXPORTER_TEST_DIR", "/var/lib/pgexporter", 1);

   MCTF_ASSERT_INT_EQ(pgexporter_resolve_path("$PGEXPORTER_TEST_DIR", &resolved), 0, cleanup,
                      "bare env var path should resolve");
   MCTF_ASSERT_STR_EQ(resolved, "/var/lib/pgexporter", cleanup, "bare env var mismatch");
   free(resolved);
   resolved = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_resolve_path("/prefix/$PGEXPORTER_TEST_DIR", &resolved), 0, cleanup,
                      "trailing env var path should resolve");
   MCTF_ASSERT_STR_EQ(resolved, "/prefix//var/lib/pgexporter", cleanup, "trailing env var mismatch");
   free(resolved);
   resolved = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_resolve_path("$PGEXPORTER_TEST_DIR/sub", &resolved), 0, cleanup,
                      "leading env var path should resolve");
   MCTF_ASSERT_STR_EQ(resolved, "/var/lib/pgexporter/sub", cleanup, "leading env var mismatch");
   free(resolved);
   resolved = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_resolve_path("'$PGEXPORTER_TEST_DIR'", &resolved), 0, cleanup,
                      "single-quoted env var should remain literal");
   MCTF_ASSERT_STR_EQ(resolved, "$PGEXPORTER_TEST_DIR", cleanup, "single-quoted env var mismatch");
   free(resolved);
   resolved = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_resolve_path("\"\"", &resolved), 0, cleanup,
                      "empty quoted path should resolve to empty string");
   MCTF_ASSERT_STR_EQ(resolved, "", cleanup, "empty quoted path mismatch");
   free(resolved);
   resolved = NULL;

   MCTF_ASSERT(pgexporter_resolve_path(NULL, &resolved) != 0, cleanup, "NULL path should fail");
   MCTF_ASSERT_PTR_NULL(resolved, cleanup, "failed NULL path should keep output NULL");

   MCTF_ASSERT(pgexporter_resolve_path("/tmp/$PGEXPORTER_NONEXISTENT_VAR_XYZ", &resolved) != 0, cleanup,
               "missing trailing env var should fail");
   MCTF_ASSERT_PTR_NULL(resolved, cleanup, "failed env lookup should keep output NULL");

cleanup:
   unsetenv("PGEXPORTER_TEST_DIR");
   free(resolved);
   MCTF_FINISH();
}

MCTF_TEST(test_lz4d_exact_4x_ratio)
{
   /* 11-byte LZ4 block decoding to 44 'A's (decompressed_size == compressed_size * 4) */
   unsigned char compressed[11] = {0x1F, 'A', 0x01, 0x00, 19, 0x50, 'A', 'A', 'A', 'A', 'A'};
   char expected[45];
   char* output = NULL;
   int rc = 1;

   memset(expected, 'A', 44);
   expected[44] = '\0';

   rc = pgexporter_lz4d_string(compressed, sizeof(compressed), &output);
   MCTF_ASSERT_INT_EQ(rc, 0, cleanup, "lz4d failed on valid 4x block");
   MCTF_ASSERT_PTR_NONNULL(output, cleanup, "output is NULL");
   MCTF_ASSERT_STR_EQ(output, expected, cleanup, "decompressed content mismatch");

cleanup:
   free(output);
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_lz4d_invalid_inputs)
{
   unsigned char dummy[4] = {0xFF, 0xFF, 0xFF, 0xFF};
   char* output = (char*)dummy;

   MCTF_ASSERT(pgexporter_lz4d_string(NULL, 4, &output) != 0, cleanup, "NULL buffer must fail");
   MCTF_ASSERT_PTR_NULL(output, cleanup, "output must be reset to NULL on NULL buffer");

   output = (char*)dummy;
   MCTF_ASSERT(pgexporter_lz4d_string(dummy, 0, &output) != 0, cleanup, "zero compressed_size must fail");
   MCTF_ASSERT_PTR_NULL(output, cleanup, "output must be reset to NULL on zero size");

   output = (char*)dummy;
   MCTF_ASSERT(pgexporter_lz4d_string(dummy, sizeof(dummy), &output) != 0, cleanup, "corrupt LZ4 block must fail");
   MCTF_ASSERT_PTR_NULL(output, cleanup, "output must be reset to NULL on decompress failure");

cleanup:
   MCTF_FINISH();
}

MCTF_TEST(test_utils_normalize_path_empty_dir)
{
   char buf[MAX_PATH];
   char* empty_dir = strdup("");

   MCTF_ASSERT_PTR_NONNULL(empty_dir, cleanup, "strdup failed");

   MCTF_ASSERT_INT_EQ(pgexporter_normalize_path(empty_dir, "pgexporter.conf", NULL, buf, sizeof(buf)), 1,
                      cleanup, "empty directory_path with NULL default_path should fail");

   MCTF_ASSERT_INT_EQ(pgexporter_normalize_path(empty_dir, "pgexporter.conf", "/nonexistent_pgexporter_default/pgexporter.conf", buf, sizeof(buf)), 0,
                      cleanup, "empty directory_path should fall back to default_path");
   MCTF_ASSERT_STR_EQ(buf, "", cleanup, "nonexistent default_path should leave buf empty");

cleanup:
   free(empty_dir);
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_utils_extract_username_database_bounds)
{
   unsigned char trailing_key[] = {0, 0, 0, 14, 0, 3, 0, 0, 'u', 's', 'e', 'r', 0, 0};
   unsigned char value_as_key[] = {0, 0, 0, 23, 0, 3, 0, 0, 'u', 's', 'e', 'r', 0, 'd', 'a', 't', 'a', 'b', 'a', 's', 'e', 0, 0};
   struct message msg = {0};
   char* username = NULL;
   char* database = NULL;
   char* appname = NULL;

   msg.data = trailing_key;
   msg.length = sizeof(trailing_key);
   MCTF_ASSERT(pgexporter_extract_username_database(&msg, &username, &database, &appname) != 0, cleanup,
               "trailing key without value should fail");
   MCTF_ASSERT_PTR_NULL(username, cleanup, "username must remain NULL on trailing key");
   MCTF_ASSERT_PTR_NULL(database, cleanup, "database must remain NULL on trailing key");
   MCTF_ASSERT_PTR_NULL(appname, cleanup, "appname must remain NULL on trailing key");

   msg.data = value_as_key;
   msg.length = sizeof(value_as_key);
   MCTF_ASSERT_INT_EQ(pgexporter_extract_username_database(&msg, &username, &database, &appname), 0, cleanup,
                      "username equal to 'database' should succeed");
   MCTF_ASSERT_STR_EQ(username, "database", cleanup, "username mismatch");
   MCTF_ASSERT_STR_EQ(database, "database", cleanup, "database should default to username");
   MCTF_ASSERT_PTR_NULL(appname, cleanup, "appname should be NULL when omitted");

cleanup:
   free(username);
   free(database);
   free(appname);
   MCTF_FINISH();
}

static struct query*
make_test_query(const char* col0)
{
   struct query* q = calloc(1, sizeof(struct query));

   if (q == NULL)
   {
      return NULL;
   }

   q->number_of_columns = 1;

   if (col0 != NULL)
   {
      struct tuple* t = calloc(1, sizeof(struct tuple));
      if (t == NULL)
      {
         free(q);
         return NULL;
      }
      t->data = calloc(1, sizeof(char*));
      if (t->data == NULL)
      {
         free(t);
         free(q);
         return NULL;
      }
      t->data[0] = strdup(col0);
      if (t->data[0] == NULL)
      {
         free(t->data);
         free(t);
         free(q);
         return NULL;
      }
      q->tuples = t;
   }

   return q;
}

MCTF_TEST(test_queries_merge_empty_lhs)
{
   struct query* q1 = NULL;
   struct query* q2 = NULL;
   struct query* merged = NULL;

   /* SORT_NAME with empty q1->tuples */
   q1 = make_test_query(NULL);
   q2 = make_test_query("srv1");
   MCTF_ASSERT_PTR_NONNULL(q1, cleanup, "q1 allocation failed");
   MCTF_ASSERT_PTR_NONNULL(q2, cleanup, "q2 allocation failed");

   merged = pgexporter_merge_queries(q1, q2, SORT_NAME);
   q1 = NULL;
   q2 = NULL;
   MCTF_ASSERT_PTR_NONNULL(merged, cleanup, "merged query should not be NULL for SORT_NAME");
   MCTF_ASSERT_PTR_NONNULL(merged->tuples, cleanup, "merged tuples should not be NULL for SORT_NAME");
   MCTF_ASSERT_STR_EQ(merged->tuples->data[0], "srv1", cleanup, "SORT_NAME tuple value mismatch");
   pgexporter_free_query(merged);
   merged = NULL;

   /* SORT_DATA0 with empty q1->tuples */
   q1 = make_test_query(NULL);
   q2 = make_test_query("srv2");
   MCTF_ASSERT_PTR_NONNULL(q1, cleanup, "q1 allocation failed");
   MCTF_ASSERT_PTR_NONNULL(q2, cleanup, "q2 allocation failed");

   merged = pgexporter_merge_queries(q1, q2, SORT_DATA0);
   q1 = NULL;
   q2 = NULL;
   MCTF_ASSERT_PTR_NONNULL(merged, cleanup, "merged query should not be NULL for SORT_DATA0");
   MCTF_ASSERT_PTR_NONNULL(merged->tuples, cleanup, "merged tuples should not be NULL for SORT_DATA0");
   MCTF_ASSERT_STR_EQ(merged->tuples->data[0], "srv2", cleanup, "SORT_DATA0 tuple value mismatch");

cleanup:
   pgexporter_free_query(q1);
   pgexporter_free_query(q2);
   pgexporter_free_query(merged);
   MCTF_FINISH();
}

MCTF_TEST(test_utils_has_message_bounds)
{
   unsigned char truncated_short[1] = {'E'};
   unsigned char neg_len[5] = {'Z', 0xFF, 0xFF, 0xFF, 0xFF};
   unsigned char truncated_len[5] = {'E', 0x00, 0x00, 0x00, 0x64};
   unsigned char valid[15] = {'R', 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 'Z', 0x00, 0x00, 0x00, 0x05, 'I'};

   MCTF_ASSERT(!pgexporter_has_message('E', NULL, 5), cleanup, "NULL data must return false");
   MCTF_ASSERT(!pgexporter_has_message('E', truncated_short, sizeof(truncated_short)), cleanup, "1-byte buffer must return false");
   MCTF_ASSERT(!pgexporter_has_message('E', neg_len, sizeof(neg_len)), cleanup, "negative length must not loop or match");
   MCTF_ASSERT(!pgexporter_has_message('E', truncated_len, sizeof(truncated_len)), cleanup, "truncated payload must return false");
   MCTF_ASSERT(pgexporter_has_message('Z', valid, sizeof(valid)), cleanup, "valid second message must be found");
   MCTF_ASSERT(!pgexporter_has_message('E', valid, sizeof(valid)), cleanup, "missing message type must return false");

cleanup:
   MCTF_FINISH();
}

MCTF_TEST(test_utils_extract_message_from_data_bounds)
{
   unsigned char truncated_short[1] = {'E'};
   unsigned char truncated_len[5] = {'E', 0x00, 0x00, 0x00, 0x64};
   unsigned char small_len[5] = {'E', 0x00, 0x00, 0x00, 0x02};
   unsigned char neg_len_prefix[10] = {'Z', 0xFF, 0xFF, 0xFF, 0xFF, 'E', 0x00, 0x00, 0x00, 0x04};
   unsigned char valid[15] = {'R', 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 'Z', 0x00, 0x00, 0x00, 0x05, 'I'};
   struct message* extracted = NULL;

   MCTF_ASSERT(pgexporter_extract_message_from_data('E', NULL, 5, &extracted) != 0, cleanup, "NULL data must fail");
   MCTF_ASSERT_PTR_NULL(extracted, cleanup, "extracted must be NULL on NULL data");

   MCTF_ASSERT(pgexporter_extract_message_from_data('E', truncated_short, sizeof(truncated_short), &extracted) != 0, cleanup, "1-byte message must fail");
   MCTF_ASSERT_PTR_NULL(extracted, cleanup, "extracted must be NULL on 1-byte buffer");

   MCTF_ASSERT(pgexporter_extract_message_from_data('E', truncated_len, sizeof(truncated_len), &extracted) != 0, cleanup, "truncated payload must fail");
   MCTF_ASSERT_PTR_NULL(extracted, cleanup, "extracted must be NULL on truncated payload");

   MCTF_ASSERT(pgexporter_extract_message_from_data('E', small_len, sizeof(small_len), &extracted) != 0, cleanup, "m_length < 4 must fail");
   MCTF_ASSERT_PTR_NULL(extracted, cleanup, "extracted must be NULL on m_length < 4");

   MCTF_ASSERT(pgexporter_extract_message_from_data('E', neg_len_prefix, sizeof(neg_len_prefix), &extracted) != 0, cleanup, "negative m_length prefix must fail");
   MCTF_ASSERT_PTR_NULL(extracted, cleanup, "extracted must be NULL on negative m_length prefix");

   MCTF_ASSERT_INT_EQ(pgexporter_extract_message_from_data('Z', valid, sizeof(valid), &extracted), 0, cleanup, "valid message extraction failed");
   MCTF_ASSERT_PTR_NONNULL(extracted, cleanup, "extracted must be non-NULL");
   MCTF_ASSERT_INT_EQ(extracted->kind, 'Z', cleanup, "extracted kind mismatch");
   MCTF_ASSERT_INT_EQ(extracted->length, 6, cleanup, "extracted length mismatch");

cleanup:
   pgexporter_free_message(extracted);
   MCTF_FINISH();
}

MCTF_TEST(test_pgexporter_time_format_timestamp)
{
   char* output = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_time_format((pgexporter_time_t){.ms = 0}, FORMAT_TIME_TIMESTAMP, &output), 0, cleanup,
                      "epoch timestamp format failed");
   MCTF_ASSERT_STR_EQ(output, "1970-01-01T00:00:00.000Z", cleanup, "epoch timestamp mismatch");
   free(output);
   output = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_time_format((pgexporter_time_t){.ms = -500}, FORMAT_TIME_TIMESTAMP, &output), 0, cleanup,
                      "sub-second pre-epoch timestamp format failed");
   MCTF_ASSERT_STR_EQ(output, "1969-12-31T23:59:59.500Z", cleanup, "sub-second pre-epoch timestamp mismatch");
   free(output);
   output = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_time_format((pgexporter_time_t){.ms = -1500}, FORMAT_TIME_TIMESTAMP, &output), 0, cleanup,
                      "pre-epoch timestamp format failed");
   MCTF_ASSERT_STR_EQ(output, "1969-12-31T23:59:58.500Z", cleanup, "pre-epoch timestamp mismatch");
   free(output);
   output = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_time_format((pgexporter_time_t){.ms = -30610224000001LL}, FORMAT_TIME_TIMESTAMP, &output), 0, cleanup,
                      "pre-1000 timestamp format failed");
   MCTF_ASSERT_STR_EQ(output, "0999-12-31T23:59:59.999Z", cleanup, "pre-1000 timestamp mismatch");

cleanup:
   free(output);
   MCTF_FINISH();
}

MCTF_TEST(test_utils_copy_file_preserves_mode)
{
   static const mode_t modes[] = {
      S_IRUSR | S_IWUSR,           /* 0600 */
      S_IRUSR | S_IWUSR | S_IRGRP, /* 0640 */
      S_IRUSR | S_IWUSR | S_IROTH, /* 0604 */
   };
   char src[] = "/tmp/pgexporter_copy_src_XXXXXX";
   char dst[] = "/tmp/pgexporter_copy_dst_XXXXXX";
   int fd = -1;
   struct stat st;
   int rc = 1;
   mode_t old_umask;

   /* Use a restrictive umask so open() alone cannot create the file with
    * the requested mode; otherwise the test would pass without fchmod(). */
   old_umask = umask(077);

   for (int i = 0; i < (int)(sizeof(modes) / sizeof(modes[0])); i++)
   {
      strcpy(src, "/tmp/pgexporter_copy_src_XXXXXX");
      strcpy(dst, "/tmp/pgexporter_copy_dst_XXXXXX");

      fd = mkstemp(src);
      MCTF_ASSERT(fd >= 0, cleanup, "mkstemp failed for source");
      close(fd);
      fd = -1;

      MCTF_ASSERT(chmod(src, modes[i]) == 0, cleanup, "chmod source failed");

      fd = mkstemp(dst);
      MCTF_ASSERT(fd >= 0, cleanup, "mkstemp failed for destination");
      close(fd);
      fd = -1;
      unlink(dst);

      rc = pgexporter_copy_file(src, dst);
      MCTF_ASSERT(rc == 0, cleanup, "copy_file failed");

      MCTF_ASSERT(stat(dst, &st) == 0, cleanup, "stat destination failed");
      MCTF_ASSERT((st.st_mode & 0777) == modes[i], cleanup,
                  "destination mode %03o, expected %03o",
                  (unsigned int)(st.st_mode & 0777),
                  (unsigned int)modes[i]);

      unlink(src);
      unlink(dst);
   }

cleanup:
   if (fd >= 0)
   {
      close(fd);
   }
   unlink(src);
   unlink(dst);
   umask(old_umask);
   MCTF_FINISH();
}

MCTF_TEST(test_utils_set_proc_title_strict)
{
#ifdef __linux__
   struct configuration* config = NULL;
   unsigned int original = UPDATE_PROCESS_TITLE_VERBOSE;
   char area[512];
   char* argv[2];
   char* title = "pgexporter: test/strict";
   int nonzero = 0;

   config = (struct configuration*)shmem;
   MCTF_ASSERT_PTR_NONNULL(config, cleanup, "configuration is null");
   original = config->update_process_title;

   /* The command line is longer than the buffer for the title (256 bytes) */
   memset(area, 'x', sizeof(area) - 1);
   area[sizeof(area) - 1] = '\0';
   argv[0] = area;
   argv[1] = NULL;

   config->update_process_title = UPDATE_PROCESS_TITLE_STRICT;
   pgexporter_set_proc_title(1, argv, "test", "strict");

   MCTF_ASSERT_STR_EQ(area, title, cleanup, "process title mismatch");
   for (size_t i = strlen(title); i < sizeof(area); i++)
   {
      if (area[i] != '\0')
      {
         nonzero++;
      }
   }
   MCTF_ASSERT_INT_EQ(nonzero, 0, cleanup, "bytes after the process title are not cleared");

cleanup:
   if (config != NULL)
   {
      config->update_process_title = original;
   }
   MCTF_FINISH();
#else
   MCTF_SKIP("the process title is only written over argv on Linux");
#endif
}

MCTF_TEST(test_utils_set_proc_title_verbose)
{
#ifdef __linux__
   struct configuration* config = NULL;
   unsigned int original = UPDATE_PROCESS_TITLE_VERBOSE;
   char area[512];
   char* argv[2];
   char* title = "pgexporter: test/verbose";
   int nonzero = 0;

   config = (struct configuration*)shmem;
   MCTF_ASSERT_PTR_NONNULL(config, cleanup, "configuration is null");
   original = config->update_process_title;

   /* Same size as in test_utils_set_proc_title_strict, because the length
    * of the command line is only measured once per process */
   memset(area, 'x', sizeof(area) - 1);
   area[sizeof(area) - 1] = '\0';
   argv[0] = area;
   argv[1] = NULL;

   config->update_process_title = UPDATE_PROCESS_TITLE_VERBOSE;

   pgexporter_set_proc_title(1, argv, "test", NULL);
   MCTF_ASSERT_STR_EQ(area, "pgexporter: test", cleanup, "first process title mismatch");

   /* The short title must not become the limit for the next one */
   memset(area, 'x', sizeof(area) - 1);
   pgexporter_set_proc_title(1, argv, "test", "verbose");

   MCTF_ASSERT_STR_EQ(area, title, cleanup, "second process title mismatch");
   for (size_t i = strlen(title); i < sizeof(area); i++)
   {
      if (area[i] != '\0')
      {
         nonzero++;
      }
   }
   MCTF_ASSERT_INT_EQ(nonzero, 0, cleanup, "bytes after the process title are not cleared");

cleanup:
   if (config != NULL)
   {
      config->update_process_title = original;
   }
   MCTF_FINISH();
#else
   MCTF_SKIP("the process title is only written over argv on Linux");
#endif
}

MCTF_TEST_NEGATIVE(test_management_read_json_bounds)
{
   int sv[2] = {-1, -1};
   uint8_t compression = 0;
   uint8_t encryption = 0;
   struct json* json = NULL;
   unsigned char wrap_payload[8] = {
      MANAGEMENT_COMPRESSION_NONE,
      MANAGEMENT_ENCRYPTION_NONE,
      0xFF, 0xFF, 0xFF, 0xFF,
      '{', '}'};
   unsigned char oversize_payload[8] = {
      MANAGEMENT_COMPRESSION_NONE,
      MANAGEMENT_ENCRYPTION_NONE,
      0xFE, 0xFF, 0xFF, 0xFF,
      '{', '}'};
   unsigned char empty_comp_payload[6] = {
      MANAGEMENT_COMPRESSION_GZIP,
      MANAGEMENT_ENCRYPTION_NONE,
      0x00, 0x00, 0x00, 0x00};

   MCTF_ASSERT(pgexporter_management_read_json(NULL, -1, NULL, NULL, NULL) != 0, cleanup, "NULL json pointer must fail");

   MCTF_ASSERT(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0, cleanup, "socketpair failed");
   MCTF_ASSERT(write(sv[1], wrap_payload, sizeof(wrap_payload)) == (ssize_t)sizeof(wrap_payload), cleanup, "write wrap_payload failed");
   MCTF_ASSERT(pgexporter_management_read_json(NULL, sv[0], &compression, &encryption, &json) != 0, cleanup, "UINT32_MAX string length must fail");
   MCTF_ASSERT_PTR_NULL(json, cleanup, "json must remain NULL on UINT32_MAX length error");

   close(sv[0]);
   close(sv[1]);
   sv[0] = -1;
   sv[1] = -1;

   MCTF_ASSERT(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0, cleanup, "oversize socketpair failed");
   MCTF_ASSERT(write(sv[1], oversize_payload, sizeof(oversize_payload)) == (ssize_t)sizeof(oversize_payload), cleanup, "write oversize_payload failed");
   MCTF_ASSERT(pgexporter_management_read_json(NULL, sv[0], &compression, &encryption, &json) != 0, cleanup, "oversized string length must fail");
   MCTF_ASSERT_PTR_NULL(json, cleanup, "json must remain NULL on oversized length error");

   close(sv[0]);
   close(sv[1]);
   sv[0] = -1;
   sv[1] = -1;

   MCTF_ASSERT(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0, cleanup, "second socketpair failed");
   MCTF_ASSERT(write(sv[1], empty_comp_payload, sizeof(empty_comp_payload)) == (ssize_t)sizeof(empty_comp_payload), cleanup, "write empty_comp_payload failed");
   MCTF_ASSERT(pgexporter_management_read_json(NULL, sv[0], &compression, &encryption, &json) != 0, cleanup, "empty compressed payload must fail");
   MCTF_ASSERT_PTR_NULL(json, cleanup, "json must remain NULL on empty compressed payload");

cleanup:
   if (sv[0] >= 0)
   {
      close(sv[0]);
   }
   if (sv[1] >= 0)
   {
      close(sv[1]);
   }
   pgexporter_json_destroy(json);
   MCTF_FINISH();
}
