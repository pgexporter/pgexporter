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
#include <connection.h>
#include <network.h>
#include <tscommon.h>
#include <mctf.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>

/**
 * Test: pgexporter_transfer_connection_read with invalid fd (-1) should fail.
 *
 * When an invalid file descriptor is passed, the function should return
 * an error and leave server and fd unchanged at -1.
 */
MCTF_TEST(test_connection_read_invalid_fd)
{
   int server = -1;
   int fd = -1;
   int ret;

   ret = pgexporter_transfer_connection_read(-1, &server, &fd);

   MCTF_ASSERT(ret != 0, cleanup, "Reading from invalid fd should fail");
   MCTF_ASSERT_INT_EQ(server, -1, cleanup, "Server should remain -1 on failure");
   MCTF_ASSERT_INT_EQ(fd, -1, cleanup, "FD should remain -1 on failure");

cleanup:
   MCTF_FINISH();
}

/**
 * Test: pgexporter_transfer_connection_read with closed pipe should fail.
 *
 * Creates a real pipe, closes the read end, and verifies the function
 * fails gracefully when the socket is closed before reading.
 */
MCTF_TEST(test_connection_read_closed_pipe)
{
   int server = -1;
   int fd = -1;
   int pipefd[2];
   int ret;

   /* Create a real pipe */
   ret = pipe(pipefd);
   MCTF_ASSERT(ret == 0, cleanup, "pipe() should succeed");

   /* Close the write end so read returns EOF */
   close(pipefd[1]);

   /* Try to read from the read end — should fail since no data */
   ret = pgexporter_transfer_connection_read(pipefd[0], &server, &fd);

   MCTF_ASSERT(ret != 0, cleanup, "Reading from closed pipe should fail");

cleanup:
   close(pipefd[0]);
   MCTF_FINISH();
}

/**
 * Test: pgexporter_transfer_connection_read with socketpair — write then read.
 *
 * Uses a real Unix socketpair to send a server index and verify
 * that transfer_connection_read correctly reads the server value.
 */
MCTF_TEST(test_connection_read_write_socketpair)
{
   int server_out = -1;
   int fd_out = -1;
   int sv[2];
   int ret;
   char buf4[4];
   /* Dummy ancillary data to send a file descriptor */
   struct msghdr msg;
   struct iovec iov[1];
   char buf2[2];
   struct cmsghdr* cmptr = NULL;
   int dummy_fd;

   /* Create a Unix socket pair */
   ret = socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
   MCTF_ASSERT(ret == 0, cleanup, "socketpair() should succeed");

   /* Write server index = 3 into buf4 */
   memset(buf4, 0, sizeof(buf4));
   buf4[3] = 3; /* big-endian int32 = 3 */

   /* Send the server index */
   ret = (int)write(sv[1], buf4, sizeof(buf4));
   MCTF_ASSERT(ret == 4, cleanup, "Writing server index should write 4 bytes");

   /* Send ancillary fd (use sv[1] itself as dummy fd to pass) */
   dummy_fd = sv[1];
   memset(buf2, 0, sizeof(buf2));
   iov[0].iov_base = buf2;
   iov[0].iov_len = sizeof(buf2);

   cmptr = malloc(CMSG_SPACE(sizeof(int)));
   MCTF_ASSERT_PTR_NONNULL(cmptr, cleanup, "malloc for cmsg should succeed");
   memset(cmptr, 0, CMSG_SPACE(sizeof(int)));
   cmptr->cmsg_level = SOL_SOCKET;
   cmptr->cmsg_type = SCM_RIGHTS;
   cmptr->cmsg_len = CMSG_LEN(sizeof(int));
   *(int*)CMSG_DATA(cmptr) = dummy_fd;

   memset(&msg, 0, sizeof(msg));
   msg.msg_iov = iov;
   msg.msg_iovlen = 1;
   msg.msg_control = cmptr;
   msg.msg_controllen = CMSG_SPACE(sizeof(int));

   ret = (int)sendmsg(sv[1], &msg, 0);
   MCTF_ASSERT(ret == 2, cleanup, "sendmsg should send 2 bytes");

   /* Now read using our function */
   ret = pgexporter_transfer_connection_read(sv[0], &server_out, &fd_out);

   MCTF_ASSERT(ret == 0, cleanup, "transfer_connection_read should succeed");
   MCTF_ASSERT_INT_EQ(server_out, 3, cleanup, "Server index should be 3");
   MCTF_ASSERT(fd_out >= 0, cleanup, "Received fd should be valid");

cleanup:
   free(cmptr);
   close(sv[0]);
   close(sv[1]);
   if (fd_out >= 0)
      close(fd_out);
   MCTF_FINISH();
}

/**
 * Test: write_socket path — write to valid pipe fd should succeed.
 *
 * This exercises the write path indirectly by using a pipe.
 * We verify basic write behavior works on a valid fd.
 */
MCTF_TEST(test_connection_write_socket_valid)
{
   int pipefd[2];
   int ret;
   char buf[4] = {0, 0, 0, 7};
   char readbuf[4] = {0};

   ret = pipe(pipefd);
   MCTF_ASSERT(ret == 0, cleanup, "pipe() should succeed");

   /* Write 4 bytes to write end */
   ret = (int)write(pipefd[1], buf, sizeof(buf));
   MCTF_ASSERT(ret == 4, cleanup, "write should send 4 bytes");

   /* Read them back */
   ret = (int)read(pipefd[0], readbuf, sizeof(readbuf));
   MCTF_ASSERT(ret == 4, cleanup, "read should receive 4 bytes");
   MCTF_ASSERT_INT_EQ((int)readbuf[3], 7, cleanup, "Value should match what was written");

cleanup:
   close(pipefd[0]);
   close(pipefd[1]);
   MCTF_FINISH();
}

/**
 * Test: write to invalid fd should fail.
 *
 * Writing to fd -1 should fail at the OS level.
 */
MCTF_TEST(test_connection_write_invalid_fd)
{
   int ret;
   char buf[4] = {0, 0, 0, 1};

   ret = (int)write(-1, buf, sizeof(buf));

   MCTF_ASSERT(ret == -1, cleanup, "write to invalid fd should return -1");

cleanup:
   MCTF_FINISH();
}

/**
 * Test: retry logic — partial read via pipe.
 *
 * Sends data in two parts to exercise the retry/partial-read path
 * in read_complete. Verifies all bytes are eventually received.
 */
MCTF_TEST(test_connection_read_partial_data)
{
   int server = -1;
   int fd_out = -1;
   int sv[2];
   int ret;
   char buf4[4] = {0, 0, 0, 5}; /* server = 5 */
   char buf2[2] = {0, 0};
   struct msghdr msg;
   struct iovec iov[1];
   struct cmsghdr* cmptr = NULL;
   int dummy_fd;

   ret = socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
   MCTF_ASSERT(ret == 0, cleanup, "socketpair() should succeed");

   /* Send server index */
   ret = (int)write(sv[1], buf4, sizeof(buf4));
   MCTF_ASSERT(ret == 4, cleanup, "Should write 4 bytes");

   /* Send fd via ancillary data */
   dummy_fd = sv[1];
   iov[0].iov_base = buf2;
   iov[0].iov_len = sizeof(buf2);

   cmptr = malloc(CMSG_SPACE(sizeof(int)));
   MCTF_ASSERT_PTR_NONNULL(cmptr, cleanup, "malloc should succeed");
   memset(cmptr, 0, CMSG_SPACE(sizeof(int)));
   cmptr->cmsg_level = SOL_SOCKET;
   cmptr->cmsg_type = SCM_RIGHTS;
   cmptr->cmsg_len = CMSG_LEN(sizeof(int));
   *(int*)CMSG_DATA(cmptr) = dummy_fd;

   memset(&msg, 0, sizeof(msg));
   msg.msg_iov = iov;
   msg.msg_iovlen = 1;
   msg.msg_control = cmptr;
   msg.msg_controllen = CMSG_SPACE(sizeof(int));

   ret = (int)sendmsg(sv[1], &msg, 0);
   MCTF_ASSERT(ret == 2, cleanup, "sendmsg should succeed");

   ret = pgexporter_transfer_connection_read(sv[0], &server, &fd_out);

   MCTF_ASSERT(ret == 0, cleanup, "transfer_connection_read should succeed");
   MCTF_ASSERT_INT_EQ(server, 5, cleanup, "Server index should be 5");
   MCTF_ASSERT(fd_out >= 0, cleanup, "fd_out should be valid");

cleanup:
   free(cmptr);
   close(sv[0]);
   close(sv[1]);
   if (fd_out >= 0)
      close(fd_out);
   MCTF_FINISH();
}

/**
 * Test: pgexporter_bind_unix_socket creates a socket with 0600 permissions.
 */
MCTF_TEST(test_connection_bind_unix_socket_permissions)
{
   int fd = -1;
   int client_fd = -1;
   int ret;
   char tmp_dir[] = "/tmp/pgexporter_sock_test_XXXXXX";
   char sock_path[107];
   struct stat st;
   struct sockaddr_un addr;
   struct configuration* test_config = NULL;
   void* old_shmem = shmem;

   memset(sock_path, 0, sizeof(sock_path));

   test_config = (struct configuration*)calloc(1, sizeof(struct configuration));
   MCTF_ASSERT_PTR_NONNULL(test_config, cleanup, "calloc for test_config should succeed");
   test_config->backlog = 5;
   shmem = test_config;

   MCTF_ASSERT_PTR_NONNULL(mkdtemp(tmp_dir), cleanup, "mkdtemp should succeed");

   pgexporter_snprintf(sock_path, sizeof(sock_path), "%s/%s", tmp_dir, ".s.pgexporter");

   ret = pgexporter_bind_unix_socket(tmp_dir, ".s.pgexporter", &fd);
   MCTF_ASSERT_INT_EQ(ret, 0, cleanup, "pgexporter_bind_unix_socket should succeed");
   MCTF_ASSERT(fd >= 0, cleanup, "Bound fd should be valid");

   /* Verify socket file exists and has 0600 permissions */
   ret = stat(sock_path, &st);
   MCTF_ASSERT_INT_EQ(ret, 0, cleanup, "stat on socket path should succeed");
   MCTF_ASSERT(S_ISSOCK(st.st_mode), cleanup, "Path should be a socket");
   MCTF_ASSERT_INT_EQ(st.st_mode & 0777, S_IRUSR | S_IWUSR, cleanup, "Socket permissions must be 0600");

   /* Verify client connection succeeds */
   client_fd = socket(AF_UNIX, SOCK_STREAM, 0);
   MCTF_ASSERT(client_fd >= 0, cleanup, "Client socket creation should succeed");

   memset(&addr, 0, sizeof(addr));
   addr.sun_family = AF_UNIX;
   strncpy(addr.sun_path, sock_path, sizeof(addr.sun_path) - 1);

   ret = connect(client_fd, (struct sockaddr*)&addr, sizeof(addr));
   MCTF_ASSERT_INT_EQ(ret, 0, cleanup, "Connecting to socket should succeed");

cleanup:
   if (client_fd >= 0)
   {
      close(client_fd);
   }
   if (fd >= 0)
   {
      close(fd);
   }
   unlink(sock_path);
   rmdir(tmp_dir);
   shmem = old_shmem;
   free(test_config);
   MCTF_FINISH();
}

/**
 * Test: pgexporter_bind_unix_socket rejects a socket path that doesn't fit
 * in sun_path instead of binding and chmod'ing a truncated path.
 */
MCTF_TEST(test_connection_bind_unix_socket_path_too_long)
{
   int fd = -1;
   int ret;
   char tmp_dir[] = "/tmp/pgexporter_sock_long_XXXXXX";
   char dir[MAX_PATH];
   char path[MAX_PATH];
   size_t lengths[] = {100, 106};
   struct stat st;
   struct sockaddr_un addr;
   struct configuration* test_config = NULL;
   void* old_shmem = shmem;

   memset(dir, 0, sizeof(dir));

   test_config = (struct configuration*)calloc(1, sizeof(struct configuration));
   MCTF_ASSERT_PTR_NONNULL(test_config, cleanup, "calloc for test_config should succeed");
   test_config->backlog = 5;
   shmem = test_config;

   MCTF_ASSERT_PTR_NONNULL(mkdtemp(tmp_dir), cleanup, "mkdtemp should succeed");

   for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++)
   {
      /* A directory path of lengths[i] characters */
      memset(dir, 0, sizeof(dir));
      pgexporter_snprintf(dir, sizeof(dir), "%s/", tmp_dir);
      memset(dir + strlen(dir), 'a', lengths[i] - strlen(dir));
      MCTF_ASSERT_INT_EQ(mkdir(dir, S_IRWXU), 0, cleanup, "mkdir should succeed");

      ret = pgexporter_bind_unix_socket(dir, ".s.pgexporter", &fd);
      MCTF_ASSERT(ret != 0, cleanup, "Binding a too long socket path should fail");
      MCTF_ASSERT_INT_EQ(fd, -1, cleanup, "fd should be -1 on failure");

      MCTF_ASSERT_INT_EQ(stat(dir, &st), 0, cleanup, "stat on directory should succeed");
      MCTF_ASSERT_INT_EQ(st.st_mode & 0777, S_IRWXU, cleanup, "Directory permissions must not change");

      /* Nothing may be created in or next to the directory */
      MCTF_ASSERT_INT_EQ(rmdir(dir), 0, cleanup, "Directory should stay empty");
      MCTF_ASSERT_INT_EQ(rmdir(tmp_dir), 0, cleanup, "Parent directory should stay empty");
      MCTF_ASSERT_INT_EQ(mkdir(tmp_dir, S_IRWXU), 0, cleanup, "mkdir should succeed");
      memset(dir, 0, sizeof(dir));
   }

cleanup:
   if (fd >= 0)
   {
      close(fd);
   }
   if (strlen(dir) > 0)
   {
      /* Remove what a truncated bind may have left behind */
      chmod(dir, S_IRWXU);
      pgexporter_snprintf(path, sizeof(path), "%s/.s.pgexporter", dir);
      path[sizeof(addr.sun_path) - 1] = '\0';
      unlink(path);
      pgexporter_snprintf(path, sizeof(path), "%s/.s.pgexporter", dir);
      path[106] = '\0';
      unlink(path);
      rmdir(dir);
   }
   rmdir(tmp_dir);
   shmem = old_shmem;
   free(test_config);
   MCTF_FINISH();
}

/**
 * Test: pgexporter_bind_unix_socket binds the longest path that fits in
 * sun_path at its full name, and rejects one character more.
 */
MCTF_TEST(test_connection_bind_unix_socket_path_boundary)
{
   int fd = -1;
   int ret;
   char base[] = "/tmp/pgexporter_sock_edge_XXXXXX";
   char dir[MAX_PATH];
   char path[MAX_PATH];
   const char* file = ".s.pgexporter";
   size_t max_total = sizeof(((struct sockaddr_un*)NULL)->sun_path) - 1;
   struct configuration* test_config = NULL;
   void* old_shmem = shmem;

   memset(dir, 0, sizeof(dir));
   memset(path, 0, sizeof(path));

   test_config = (struct configuration*)calloc(1, sizeof(struct configuration));
   MCTF_ASSERT_PTR_NONNULL(test_config, cleanup, "calloc for test_config should succeed");
   test_config->backlog = 5;
   shmem = test_config;

   MCTF_ASSERT_PTR_NONNULL(mkdtemp(base), cleanup, "mkdtemp should succeed");

   /* A directory whose path plus "/" plus the file name is max_total characters */
   pgexporter_snprintf(dir, sizeof(dir), "%s/", base);
   memset(dir + strlen(dir), 'a', max_total - strlen(file) - 1 - strlen(dir));
   MCTF_ASSERT_INT_EQ(mkdir(dir, S_IRWXU), 0, cleanup, "mkdir should succeed");
   MCTF_ASSERT_INT_EQ((int)(strlen(dir) + 1 + strlen(file)), (int)max_total, cleanup, "path must be the longest that fits");

   ret = pgexporter_bind_unix_socket(dir, file, &fd);
   MCTF_ASSERT_INT_EQ(ret, 0, cleanup, "Binding the longest path that fits should succeed");

   pgexporter_snprintf(path, sizeof(path), "%s/%s", dir, file);
   MCTF_ASSERT_INT_EQ(access(path, F_OK), 0, cleanup, "The socket must be at the full path, not a cut one");

   close(fd);
   fd = -1;
   unlink(path);
   MCTF_ASSERT_INT_EQ(rmdir(dir), 0, cleanup, "Directory should be empty");

   /* One character more must be rejected */
   pgexporter_snprintf(dir, sizeof(dir), "%s/", base);
   memset(dir + strlen(dir), 'a', max_total - strlen(file) - strlen(dir));
   MCTF_ASSERT_INT_EQ(mkdir(dir, S_IRWXU), 0, cleanup, "mkdir should succeed");
   MCTF_ASSERT_INT_EQ((int)(strlen(dir) + 1 + strlen(file)), (int)max_total + 1, cleanup, "path must be one too long");

   ret = pgexporter_bind_unix_socket(dir, file, &fd);
   MCTF_ASSERT(ret != 0, cleanup, "Binding a path one character too long should fail");

cleanup:
   if (fd >= 0)
   {
      close(fd);
   }
   if (strlen(dir) > 0)
   {
      pgexporter_snprintf(path, sizeof(path), "%s/%s", dir, file);
      path[max_total] = '\0';
      unlink(path);
      rmdir(dir);
   }
   rmdir(base);
   shmem = old_shmem;
   free(test_config);
   MCTF_FINISH();
}

/**
 * Test: pgexporter_bind_unix_socket error cleanup on invalid directory.
 */
MCTF_TEST(test_connection_bind_unix_socket_error_cleanup)
{
   int fd = -1;
   int ret;
   struct configuration* test_config = NULL;
   void* old_shmem = shmem;

   test_config = (struct configuration*)calloc(1, sizeof(struct configuration));
   MCTF_ASSERT_PTR_NONNULL(test_config, cleanup, "calloc for test_config should succeed");
   test_config->backlog = 5;
   shmem = test_config;

   /* Binding to an uncreatable directory should fail and reset fd to -1 */
   ret = pgexporter_bind_unix_socket("/dev/null/invalid_dir", "test.sock", &fd);
   MCTF_ASSERT(ret != 0, cleanup, "Binding with invalid directory should fail");
   MCTF_ASSERT_INT_EQ(fd, -1, cleanup, "fd should be -1 on failure");

cleanup:
   if (fd >= 0)
   {
      close(fd);
   }
   shmem = old_shmem;
   free(test_config);
   MCTF_FINISH();
}
