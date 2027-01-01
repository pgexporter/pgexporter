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
#include <json.h>
#include <management.h>
#include <network.h>
#include <shmem.h>
#include <tsclient.h>

#include <mctf.h>

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int
find_cli_binary(const char** path)
{
   if (access("./build/src/pgexporter-cli", X_OK) == 0)
   {
      *path = "./build/src/pgexporter-cli";
      return 0;
   }
   if (access("../src/pgexporter-cli", X_OK) == 0)
   {
      *path = "../src/pgexporter-cli";
      return 0;
   }
   if (access("./src/pgexporter-cli", X_OK) == 0)
   {
      *path = "./src/pgexporter-cli";
      return 0;
   }
   return 1;
}

static int
run_cli_capture_output(const char* cli_path, char* const argv[], int target_fd, char* buf, size_t buf_size)
{
   int pipefd[2];
   pid_t pid;
   int devnull;
   int other_fd;
   int status = 0;
   size_t total = 0;
   ssize_t n;

   if (pipe(pipefd) != 0)
   {
      return 1;
   }

   pid = fork();
   if (pid < 0)
   {
      close(pipefd[0]);
      close(pipefd[1]);
      return 1;
   }

   if (pid == 0)
   {
      close(pipefd[0]);
      if (dup2(pipefd[1], target_fd) < 0)
      {
         _exit(127);
      }
      close(pipefd[1]);

      other_fd = (target_fd == STDOUT_FILENO) ? STDERR_FILENO : STDOUT_FILENO;
      devnull = open("/dev/null", O_RDONLY);
      if (devnull >= 0)
      {
         dup2(devnull, STDIN_FILENO);
         close(devnull);
      }

      devnull = open("/dev/null", O_WRONLY);
      if (devnull >= 0)
      {
         dup2(devnull, other_fd);
         close(devnull);
      }

      execv(cli_path, argv);
      _exit(127);
   }

   close(pipefd[1]);
   while (total + 1 < buf_size)
   {
      n = read(pipefd[0], buf + total, buf_size - 1 - total);
      if (n <= 0)
      {
         break;
      }
      total += (size_t)n;
   }
   buf[total] = '\0';
   close(pipefd[0]);

   if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status))
   {
      return 1;
   }

   return 0;
}

MCTF_TEST(test_cli_ping)
{
   int socket = -1;
   int ret;

   socket = pgexporter_tsclient_get_connection();
   MCTF_ASSERT(pgexporter_socket_isvalid(socket), cleanup, "Failed to get connection to pgexporter");

   ret = pgexporter_management_request_ping(NULL, socket, MANAGEMENT_COMPRESSION_NONE,
                                            MANAGEMENT_ENCRYPTION_NONE, MANAGEMENT_OUTPUT_FORMAT_JSON);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to send ping request");

   ret = pgexporter_tsclient_check_outcome(socket);
   MCTF_ASSERT(ret == 0, cleanup, "Ping command returned unsuccessful outcome");

   pgexporter_disconnect(socket);
   socket = -1;
cleanup:
   if (socket >= 0)
   {
      pgexporter_disconnect(socket);
   }
   MCTF_FINISH();
}

MCTF_TEST(test_cli_status)
{
   int socket = -1;
   int ret;

   socket = pgexporter_tsclient_get_connection();
   MCTF_ASSERT(pgexporter_socket_isvalid(socket), cleanup, "Failed to get connection to pgexporter");

   ret = pgexporter_management_request_status(NULL, socket, MANAGEMENT_COMPRESSION_NONE,
                                              MANAGEMENT_ENCRYPTION_NONE, MANAGEMENT_OUTPUT_FORMAT_JSON);
   MCTF_ASSERT(ret == 0, cleanup, "Failed to send status request");

   ret = pgexporter_tsclient_check_outcome(socket);
   MCTF_ASSERT(ret == 0, cleanup, "Status command returned unsuccessful outcome");

   pgexporter_disconnect(socket);
   socket = -1;
cleanup:
   if (socket >= 0)
   {
      pgexporter_disconnect(socket);
   }
   MCTF_FINISH();
}

MCTF_TEST(test_cli_none_compression_encryption)
{
   const char* cli_path = NULL;
   char out[512];
   char* argv_compress[] = {(char*)"pgexporter-cli", (char*)"-C", (char*)"none", (char*)"-F", (char*)"invalid", NULL};
   char* argv_compress_override[] = {(char*)"pgexporter-cli", (char*)"-C", (char*)"gz", (char*)"-C", (char*)"none", (char*)"-F", (char*)"invalid", NULL};
   char* argv_encrypt[] = {(char*)"pgexporter-cli", (char*)"-E", (char*)"none", (char*)"-F", (char*)"invalid", NULL};
   char* argv_encrypt_override[] = {(char*)"pgexporter-cli", (char*)"-E", (char*)"aes", (char*)"-E", (char*)"none", (char*)"-F", (char*)"invalid", NULL};
   char* argv_encrypt_reset[] = {(char*)"pgexporter-cli", (char*)"-P", (char*)"dummy", (char*)"-E", (char*)"aes", (char*)"-E", (char*)"none",
                                 (char*)"encrypt", (char*)"/dev/null", (char*)"/dev/null", NULL};

   MCTF_ASSERT_INT_EQ(find_cli_binary(&cli_path), 0, cleanup, "pgexporter-cli binary not found");

   MCTF_ASSERT_INT_EQ(run_cli_capture_output(cli_path, argv_compress, STDERR_FILENO, out, sizeof(out)), 0,
                      cleanup, "Failed to run pgexporter-cli -C none -F invalid");
   MCTF_ASSERT(strstr(out, "Format type is not correct") != NULL, cleanup,
               "Expected format error after -C none, got: %s", out);

   MCTF_ASSERT_INT_EQ(run_cli_capture_output(cli_path, argv_compress_override, STDERR_FILENO, out, sizeof(out)), 0,
                      cleanup, "Failed to run pgexporter-cli -C gz -C none -F invalid");
   MCTF_ASSERT(strstr(out, "Format type is not correct") != NULL, cleanup,
               "Expected format error after -C gz -C none, got: %s", out);

   MCTF_ASSERT_INT_EQ(run_cli_capture_output(cli_path, argv_encrypt, STDERR_FILENO, out, sizeof(out)), 0,
                      cleanup, "Failed to run pgexporter-cli -E none -F invalid");
   MCTF_ASSERT(strstr(out, "Format type is not correct") != NULL, cleanup,
               "Expected format error after -E none, got: %s", out);

   MCTF_ASSERT_INT_EQ(run_cli_capture_output(cli_path, argv_encrypt_override, STDERR_FILENO, out, sizeof(out)), 0,
                      cleanup, "Failed to run pgexporter-cli -E aes -E none -F invalid");
   MCTF_ASSERT(strstr(out, "Format type is not correct") != NULL, cleanup,
               "Expected format error after -E aes -E none, got: %s", out);

   if (getuid() != 0)
   {
      MCTF_ASSERT_INT_EQ(run_cli_capture_output(cli_path, argv_encrypt_reset, STDERR_FILENO, out, sizeof(out)), 0,
                         cleanup, "Failed to run pgexporter-cli -P dummy -E aes -E none encrypt");
      MCTF_ASSERT(strstr(out, "Encryption mode 'none' is not supported") != NULL, cleanup,
                  "Expected encryption 'none' rejection after -E aes -E none, got: %s", out);
   }

cleanup:
   MCTF_FINISH();
}
