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

#include <pgexporter.h>
#include <json.h>
#include <json_configuration.h>
#include <value.h>
#include <mctf.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Basic item: put / get / contains_key                                */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_json_item_put_get)
{
   struct json* obj = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_json_create(&obj), 0, cleanup, "json_create failed");
   MCTF_ASSERT_PTR_NONNULL(obj, cleanup, "json object is NULL");

   MCTF_ASSERT_INT_EQ(pgexporter_json_put(obj, "key1", (uintptr_t)"value1", ValueString), 0, cleanup,
                      "put key1 failed");
   MCTF_ASSERT_INT_EQ(pgexporter_json_put(obj, "key2", (uintptr_t)99, ValueInt32), 0, cleanup,
                      "put key2 failed");

   MCTF_ASSERT_STR_EQ((char*)pgexporter_json_get(obj, "key1"), "value1", cleanup, "get key1 mismatch");
   MCTF_ASSERT_INT_EQ((int)pgexporter_json_get(obj, "key2"), 99, cleanup, "get key2 mismatch");
   MCTF_ASSERT_INT_EQ((int)pgexporter_json_get(obj, "missing"), 0, cleanup, "missing key should return 0");

cleanup:
   pgexporter_json_destroy(obj);
   MCTF_FINISH();
}

MCTF_TEST(test_json_contains_key)
{
   struct json* obj = NULL;

   pgexporter_json_create(&obj);
   pgexporter_json_put(obj, "present", (uintptr_t)1, ValueInt32);

   MCTF_ASSERT(pgexporter_json_contains_key(obj, "present"), cleanup, "should contain 'present'");
   MCTF_ASSERT(!pgexporter_json_contains_key(obj, "absent"), cleanup, "should not contain 'absent'");

cleanup:
   pgexporter_json_destroy(obj);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* put overwrites existing key                                         */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_json_put_overwrites)
{
   struct json* obj = NULL;

   pgexporter_json_create(&obj);
   pgexporter_json_put(obj, "k", (uintptr_t)1, ValueInt32);
   pgexporter_json_put(obj, "k", (uintptr_t)2, ValueInt32);

   MCTF_ASSERT_INT_EQ((int)pgexporter_json_get(obj, "k"), 2, cleanup, "overwrite should yield 2");

cleanup:
   pgexporter_json_destroy(obj);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* remove                                                              */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_json_remove)
{
   struct json* obj = NULL;

   pgexporter_json_create(&obj);
   pgexporter_json_put(obj, "a", (uintptr_t)10, ValueInt32);
   pgexporter_json_put(obj, "b", (uintptr_t)20, ValueInt32);

   MCTF_ASSERT_INT_EQ(pgexporter_json_remove(obj, "a"), 0, cleanup, "remove 'a' should succeed");
   MCTF_ASSERT(!pgexporter_json_contains_key(obj, "a"), cleanup, "'a' should be gone");
   MCTF_ASSERT(pgexporter_json_contains_key(obj, "b"), cleanup, "'b' should still exist");

   /* removing a missing key is a no-op */
   MCTF_ASSERT_INT_EQ(pgexporter_json_remove(obj, "a"), 0, cleanup, "remove missing key should be 0");

cleanup:
   pgexporter_json_destroy(obj);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* array: append / array_length / iterator                            */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_json_array_append_and_length)
{
   struct json* arr = NULL;

   pgexporter_json_create(&arr);

   MCTF_ASSERT_INT_EQ(pgexporter_json_append(arr, (uintptr_t)1, ValueInt32), 0, cleanup, "append 1 failed");
   MCTF_ASSERT_INT_EQ(pgexporter_json_append(arr, (uintptr_t)2, ValueInt32), 0, cleanup, "append 2 failed");
   MCTF_ASSERT_INT_EQ(pgexporter_json_append(arr, (uintptr_t)3, ValueInt32), 0, cleanup, "append 3 failed");

   MCTF_ASSERT_INT_EQ((int)pgexporter_json_array_length(arr), 3, cleanup, "array length should be 3");

cleanup:
   pgexporter_json_destroy(arr);
   MCTF_FINISH();
}

MCTF_TEST(test_json_array_iterator)
{
   struct json* arr = NULL;
   struct json_iterator* iter = NULL;
   int cnt = 0;

   pgexporter_json_create(&arr);
   pgexporter_json_append(arr, (uintptr_t)10, ValueInt32);
   pgexporter_json_append(arr, (uintptr_t)20, ValueInt32);
   pgexporter_json_append(arr, (uintptr_t)30, ValueInt32);

   MCTF_ASSERT_INT_EQ(pgexporter_json_iterator_create(arr, &iter), 0, cleanup, "iterator create failed");
   MCTF_ASSERT(pgexporter_json_iterator_has_next(iter), cleanup, "iterator should have next");

   while (pgexporter_json_iterator_next(iter))
   {
      cnt++;
   }
   MCTF_ASSERT_INT_EQ(cnt, 3, cleanup, "iterator should visit 3 elements");

cleanup:
   pgexporter_json_iterator_destroy(iter);
   pgexporter_json_destroy(arr);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* clear                                                               */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_json_clear)
{
   struct json* obj = NULL;

   pgexporter_json_create(&obj);
   pgexporter_json_put(obj, "x", (uintptr_t)1, ValueInt32);
   pgexporter_json_put(obj, "y", (uintptr_t)2, ValueInt32);

   MCTF_ASSERT_INT_EQ(pgexporter_json_clear(obj), 0, cleanup, "clear should succeed");
   MCTF_ASSERT(!pgexporter_json_contains_key(obj, "x"), cleanup, "'x' should be gone after clear");
   MCTF_ASSERT(!pgexporter_json_contains_key(obj, "y"), cleanup, "'y' should be gone after clear");

cleanup:
   pgexporter_json_destroy(obj);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* parse_string round-trip                                             */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_json_parse_string_item)
{
   struct json* obj = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_json_parse_string("{\"name\":\"pgexporter\",\"port\":5432}", &obj), 0,
                      cleanup, "parse_string failed");
   MCTF_ASSERT_PTR_NONNULL(obj, cleanup, "parsed object is NULL");
   MCTF_ASSERT_STR_EQ((char*)pgexporter_json_get(obj, "name"), "pgexporter", cleanup, "name mismatch");
   MCTF_ASSERT_INT_EQ((int)pgexporter_json_get(obj, "port"), 5432, cleanup, "port mismatch");

cleanup:
   pgexporter_json_destroy(obj);
   MCTF_FINISH();
}

MCTF_TEST(test_json_parse_string_array)
{
   struct json* arr = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_json_parse_string("[1,2,3]", &arr), 0, cleanup, "parse array failed");
   MCTF_ASSERT_PTR_NONNULL(arr, cleanup, "parsed array is NULL");
   MCTF_ASSERT_INT_EQ((int)pgexporter_json_array_length(arr), 3, cleanup, "array length should be 3");

cleanup:
   pgexporter_json_destroy(arr);
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_json_parse_string_invalid)
{
   struct json* obj = NULL;
   int ret = pgexporter_json_parse_string("{not valid json", &obj);

   MCTF_ASSERT(ret != 0, cleanup, "parsing invalid JSON should fail");
   MCTF_ASSERT_PTR_NULL(obj, cleanup, "obj should be NULL on parse failure");

cleanup:
   pgexporter_json_destroy(obj);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* clone independence                                                  */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_json_clone_independence)
{
   struct json* orig = NULL;
   struct json* copy = NULL;

   pgexporter_json_create(&orig);
   pgexporter_json_put(orig, "val", (uintptr_t)7, ValueInt32);

   MCTF_ASSERT_INT_EQ(pgexporter_json_clone(orig, &copy), 0, cleanup, "clone failed");
   MCTF_ASSERT_PTR_NONNULL(copy, cleanup, "clone is NULL");
   MCTF_ASSERT_INT_EQ((int)pgexporter_json_get(copy, "val"), 7, cleanup, "clone val mismatch");

   /* mutate original, clone must be unaffected */
   pgexporter_json_put(orig, "val", (uintptr_t)99, ValueInt32);
   MCTF_ASSERT_INT_EQ((int)pgexporter_json_get(copy, "val"), 7, cleanup,
                      "clone should be independent of original");

cleanup:
   pgexporter_json_destroy(orig);
   pgexporter_json_destroy(copy);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* NULL and length bounds                                             */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_json_parse_string_null_and_bounds)
{
   struct json* obj = (struct json*)0x1;

   MCTF_ASSERT_INT_EQ(pgexporter_json_parse_string("{}", NULL), 1, cleanup,
                      "NULL output pointer must return error");

   MCTF_ASSERT_INT_EQ(pgexporter_json_parse_string(NULL, &obj), 1, cleanup,
                      "NULL string must return error");
   MCTF_ASSERT_PTR_NULL(obj, cleanup, "obj must be NULL when input is NULL");

   obj = (struct json*)0x1;
   MCTF_ASSERT_INT_EQ(pgexporter_json_parse_string("", &obj), 1, cleanup,
                      "empty string must return error");
   MCTF_ASSERT_PTR_NULL(obj, cleanup, "obj must be NULL when input is empty");

   obj = (struct json*)0x1;
   MCTF_ASSERT_INT_EQ(pgexporter_json_parse_string("{", &obj), 1, cleanup,
                      "short string must return error");
   MCTF_ASSERT_PTR_NULL(obj, cleanup, "obj must be NULL when input is too short");

cleanup:
   MCTF_FINISH();
}

MCTF_TEST(test_json_parse_string_null_value)
{
   struct json* obj = NULL;
   struct json* list = NULL;
   char* str = NULL;
   char* raw = "{\"a\":null,\"b\":[null]}";

   MCTF_ASSERT_INT_EQ(pgexporter_json_parse_string(raw, &obj), 0, cleanup, "parse_string with null failed");
   MCTF_ASSERT_PTR_NONNULL(obj, cleanup, "parsed object is NULL");

   MCTF_ASSERT(pgexporter_json_contains_key(obj, "a"), cleanup, "should contain 'a'");
   MCTF_ASSERT_PTR_NULL((void*)pgexporter_json_get(obj, "a"), cleanup, "null value should be NULL");

   list = (struct json*)pgexporter_json_get(obj, "b");
   MCTF_ASSERT_PTR_NONNULL(list, cleanup, "array is NULL");
   MCTF_ASSERT_INT_EQ((int)pgexporter_json_array_length(list), 1, cleanup, "array length mismatch");

   str = pgexporter_json_to_string(obj, FORMAT_JSON_COMPACT, NULL, 0);
   MCTF_ASSERT_STR_EQ(str, raw, cleanup, "null should be written back as null");

cleanup:
   free(str);
   pgexporter_json_destroy(obj);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* nested objects and arrays                                          */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_json_parse_string_nested)
{
   struct json* obj = NULL;
   struct json* server = NULL;
   struct json* tags = NULL;
   char* raw = "{\"server\":{\"name\":\"primary\",\"port\":5432,\"tags\":[\"prod\",\"db\"]}}";

   MCTF_ASSERT_INT_EQ(pgexporter_json_parse_string(raw, &obj), 0, cleanup, "parse_string nested failed");
   MCTF_ASSERT_PTR_NONNULL(obj, cleanup, "parsed object is NULL");

   server = (struct json*)pgexporter_json_get(obj, "server");
   MCTF_ASSERT_PTR_NONNULL(server, cleanup, "server object is NULL");
   MCTF_ASSERT_STR_EQ((char*)pgexporter_json_get(server, "name"), "primary", cleanup, "name mismatch");
   MCTF_ASSERT_INT_EQ((int)pgexporter_json_get(server, "port"), 5432, cleanup, "port mismatch");

   tags = (struct json*)pgexporter_json_get(server, "tags");
   MCTF_ASSERT_PTR_NONNULL(tags, cleanup, "tags array is NULL");
   MCTF_ASSERT_INT_EQ((int)pgexporter_json_array_length(tags), 2, cleanup, "tags length mismatch");

cleanup:
   pgexporter_json_destroy(obj);
   MCTF_FINISH();
}

MCTF_TEST(test_json_invalid_put_append_preserves_unknown)
{
   struct json* obj = NULL;
   struct json* obj_null = NULL;
   struct json* arr = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_json_create(&obj), 0, cleanup, "json_create obj failed");
   MCTF_ASSERT_INT_EQ(pgexporter_json_put(obj, "", (uintptr_t)1, ValueInt32), 1, cleanup,
                      "empty key must fail");
   MCTF_ASSERT_INT_EQ(obj->type, JSONUnknown, cleanup, "obj type must remain JSONUnknown");
   MCTF_ASSERT_PTR_NULL(obj->elements, cleanup, "obj elements must remain NULL");
   MCTF_ASSERT_INT_EQ(pgexporter_json_append(obj, (uintptr_t)42, ValueInt32), 0, cleanup,
                      "append after failed put must succeed");

   MCTF_ASSERT_INT_EQ(pgexporter_json_create(&obj_null), 0, cleanup, "json_create obj_null failed");
   MCTF_ASSERT_INT_EQ(pgexporter_json_put(obj_null, NULL, (uintptr_t)1, ValueInt32), 1, cleanup,
                      "NULL key must fail");
   MCTF_ASSERT_INT_EQ(obj_null->type, JSONUnknown, cleanup, "obj_null type must remain JSONUnknown");
   MCTF_ASSERT_PTR_NULL(obj_null->elements, cleanup, "obj_null elements must remain NULL");

   MCTF_ASSERT_INT_EQ(pgexporter_json_create(&arr), 0, cleanup, "json_create arr failed");
   MCTF_ASSERT_INT_EQ(pgexporter_json_append(arr, (uintptr_t)0, ValueMem), 1, cleanup,
                      "disallowed type must fail");
   MCTF_ASSERT_INT_EQ(arr->type, JSONUnknown, cleanup, "arr type must remain JSONUnknown");
   MCTF_ASSERT_PTR_NULL(arr->elements, cleanup, "arr elements must remain NULL");
   MCTF_ASSERT_INT_EQ(pgexporter_json_put(arr, "k", (uintptr_t)1, ValueInt32), 0, cleanup,
                      "put after failed append must succeed");

cleanup:
   pgexporter_json_destroy(obj);
   pgexporter_json_destroy(obj_null);
   pgexporter_json_destroy(arr);
   MCTF_FINISH();
}

MCTF_TEST(test_json_parse_rejects_unclosed)
{
   struct json* obj = NULL;

   MCTF_ASSERT(pgexporter_json_parse_string("{\"a\":1", &obj) != 0, cleanup, "unclosed object must fail");
   MCTF_ASSERT_PTR_NULL(obj, cleanup, "obj must remain NULL on unclosed object");

   MCTF_ASSERT(pgexporter_json_parse_string("[1,2", &obj) != 0, cleanup, "unclosed array must fail");
   MCTF_ASSERT_PTR_NULL(obj, cleanup, "obj must remain NULL on unclosed array");

   MCTF_ASSERT(pgexporter_json_parse_string("{\"nested\":[1,2", &obj) != 0, cleanup, "unclosed nested array must fail");
   MCTF_ASSERT_PTR_NULL(obj, cleanup, "obj must remain NULL on unclosed nested array");

cleanup:
   pgexporter_json_destroy(obj);
   MCTF_FINISH();
}

/* ------------------------------------------------------------------ */
/* empty objects and arrays                                           */
/* ------------------------------------------------------------------ */

MCTF_TEST(test_json_parse_empty_containers)
{
   struct json* arr = NULL;
   struct json* obj = NULL;
   struct json* nested = NULL;
   struct json* empty_tags = NULL;
   struct json* resp = NULL;
   struct json_iterator* iter = NULL;
   char* arr_str = NULL;
   char* obj_str = NULL;
   char* nested_str = NULL;
   char* text_str = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_json_parse_string("[]", &arr), 0, cleanup, "parse_string empty array failed");
   MCTF_ASSERT_PTR_NONNULL(arr, cleanup, "parsed empty array is NULL");
   MCTF_ASSERT_INT_EQ(arr->type, JSONArray, cleanup, "empty array must have type JSONArray");
   MCTF_ASSERT_INT_EQ((int)pgexporter_json_array_length(arr), 0, cleanup, "empty array length must be 0");

   arr_str = pgexporter_json_to_string(arr, FORMAT_JSON_COMPACT, NULL, 0);
   MCTF_ASSERT_PTR_NONNULL(arr_str, cleanup, "empty array to_string returned NULL");
   MCTF_ASSERT_STR_EQ(arr_str, "[]", cleanup, "empty array must serialize to []");

   MCTF_ASSERT_INT_EQ(pgexporter_json_iterator_create(arr, &iter), 0, cleanup, "iterator create on empty array failed");
   MCTF_ASSERT(!pgexporter_json_iterator_next(iter), cleanup, "empty array iterator must have no elements");
   pgexporter_json_iterator_destroy(iter);
   iter = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_json_parse_string("{}", &obj), 0, cleanup, "parse_string empty object failed");
   MCTF_ASSERT_PTR_NONNULL(obj, cleanup, "parsed empty object is NULL");
   MCTF_ASSERT_INT_EQ(obj->type, JSONItem, cleanup, "empty object must have type JSONItem");

   obj_str = pgexporter_json_to_string(obj, FORMAT_JSON_COMPACT, NULL, 0);
   MCTF_ASSERT_PTR_NONNULL(obj_str, cleanup, "empty object to_string returned NULL");
   MCTF_ASSERT_STR_EQ(obj_str, "{}", cleanup, "empty object must serialize to {}");

   MCTF_ASSERT_INT_EQ(pgexporter_json_iterator_create(obj, &iter), 0, cleanup, "iterator create on empty object failed");
   MCTF_ASSERT(!pgexporter_json_iterator_next(iter), cleanup, "empty object iterator must have no elements");
   pgexporter_json_iterator_destroy(iter);
   iter = NULL;

   MCTF_ASSERT_INT_EQ(pgexporter_json_parse_string("{\"tags\":[]}", &nested), 0, cleanup, "parse_string nested empty array failed");
   empty_tags = (struct json*)pgexporter_json_get(nested, "tags");
   MCTF_ASSERT_PTR_NONNULL(empty_tags, cleanup, "nested empty array is NULL");
   MCTF_ASSERT_INT_EQ(empty_tags->type, JSONArray, cleanup, "nested empty array must have type JSONArray");

   nested_str = pgexporter_json_to_string(nested, FORMAT_JSON_COMPACT, NULL, 0);
   MCTF_ASSERT_PTR_NONNULL(nested_str, cleanup, "nested empty array to_string returned NULL");
   MCTF_ASSERT_STR_EQ(nested_str, "{\"tags\":[]}", cleanup, "nested empty array must serialize to {\"tags\":[]}");

   /* FORMAT_TEXT must keep empty objects/arrays on the same line as their key */
   MCTF_ASSERT_INT_EQ(pgexporter_json_parse_string("{\"Request\":{},\"tags\":[]}", &resp), 0, cleanup,
                      "failed to parse empty containers for FORMAT_TEXT");
   text_str = pgexporter_json_to_string(resp, FORMAT_TEXT, NULL, 0);
   MCTF_ASSERT_PTR_NONNULL(text_str, cleanup, "FORMAT_TEXT to_string returned NULL");
   MCTF_ASSERT_PTR_NONNULL(strstr(text_str, "Request: {}"), cleanup, "empty object should stay on key line in FORMAT_TEXT");
   MCTF_ASSERT_PTR_NONNULL(strstr(text_str, "tags: []"), cleanup, "empty array should stay on key line in FORMAT_TEXT");
   MCTF_ASSERT_PTR_NULL(strstr(text_str, "Request:\n"), cleanup, "empty object must not wrap to next line in FORMAT_TEXT");
   MCTF_ASSERT_PTR_NULL(strstr(text_str, "tags:\n"), cleanup, "empty array must not wrap to next line in FORMAT_TEXT");

cleanup:
   pgexporter_json_iterator_destroy(iter);
   free(arr_str);
   free(obj_str);
   free(nested_str);
   free(text_str);
   pgexporter_json_destroy(arr);
   pgexporter_json_destroy(obj);
   pgexporter_json_destroy(nested);
   pgexporter_json_destroy(resp);
   MCTF_FINISH();
}

MCTF_TEST_NEGATIVE(test_json_config_rejects_non_array_metrics)
{
   char tmpl[] = "/tmp/pgexporter_json_cfg_XXXXXX";
   int fd = -1;
   FILE* fp = NULL;
   struct configuration* cfg = NULL;
   struct prometheus* prom = NULL;
   int num_metrics = 0;

   cfg = calloc(1, sizeof(struct configuration));
   MCTF_ASSERT_PTR_NONNULL(cfg, cleanup, "calloc configuration failed");
   prom = calloc(1, sizeof(struct prometheus));
   MCTF_ASSERT_PTR_NONNULL(prom, cleanup, "calloc prometheus failed");

   fd = mkstemp(tmpl);
   MCTF_ASSERT(fd >= 0, cleanup, "mkstemp failed");
   fp = fdopen(fd, "w");
   MCTF_ASSERT_PTR_NONNULL(fp, cleanup, "fdopen failed");
   fd = -1;
   fputs("{\"metrics\":{}}", fp);
   fclose(fp);
   fp = NULL;

   MCTF_ASSERT(pgexporter_read_json(cfg, prom, 0, tmpl, &num_metrics) != 0, cleanup,
               "non-array metrics object must be rejected");

cleanup:
   if (fp != NULL)
   {
      fclose(fp);
   }
   if (fd >= 0)
   {
      close(fd);
   }
   free(prom);
   free(cfg);
   unlink(tmpl);
   MCTF_FINISH();
}
